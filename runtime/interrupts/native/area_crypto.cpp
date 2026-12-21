//
// Native library area `crypto` (hashes of the SHA-2, SHA-3 and BLAKE2 families, AES and ChaCha20 ciphers, key agreement, signatures,
// password hashing): the numbers 100 to 199 of `which` (runtime/interrupts/native_areas.h).
//
// The cores are libraries of others (runtime/third_party, each with its licence): BearSSL (SHA-1/2, HMAC, AES, GCM, ECDSA, RSA - MIT),
// Monocypher (ChaCha20-Poly1305, XChaCha20, BLAKE2b, X25519, Ed25519, Argon2 - BSD-2-Clause / CC0), tiny_sha3 (SHA-3, SHAKE - MIT),
// crypt_blowfish (bcrypt - public domain). Written here: BLAKE2s (RFC 7693), scrypt (RFC 7914), the SHA-512/t starting values, the
// glue. The standard library (stdlib/std/crypto) does the rest - the API, nonces, keys, DER and PEM, the password strings.
//
// Every call takes up to four arrays (pushed a, b, c, d - arrays that are not used are null) and two numbers (ecx, egx), and answers
// a number (ebx) and one object (an _int8[] or null): see stdlib/platform/kernel/native/door_crypto.sharp, which has what each takes.
// All the functions are pure (no static state): the VM runs many threads. Secrets on the stack and in buffers are wiped when done.
//
#include "../native_areas.h"
#include "../../memory/tracing_collector.h"
#include "../../native_library/sharp_native.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <new>

extern "C" {
#include "../../third_party/bearssl/bearssl.h"
#include "../../third_party/monocypher/monocypher.h"
#include "../../third_party/monocypher/monocypher-ed25519.h"
#include "../../third_party/tiny_sha3/sha3.h"
#include "../../third_party/crypt_blowfish/crypt_blowfish.h"
}

namespace {

typedef std::vector<uint8_t> bytes_t;

struct buf {
    const uint8_t *p;
    size_t n;
};

/** the bytes of an array of 1-byte numbers and how many (null: none) */
buf bytes_in(sharp_object *data) {
    buf b = { nullptr, 0 };
    if(data == nullptr) return b;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the crypto library works on an array of bytes (an _int8[])");
    b.n = data->length();
    b.p = data->elements<uint8_t>();
    return b;
}

/** a new _int8[] holding these bytes, pushed (null for no bytes) */
void push_made(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

/** answers: the number and the bytes (the bytes are wiped: they may be secrets) */
void reply(int64_t answer, bytes_t &made) {
    registers[EBX].i = answer;
    push_made(made.data(), made.size());
    if(!made.empty()) crypto_wipe(made.data(), made.size());
}

void reply_none(int64_t answer) {
    registers[EBX].i = answer;
    push_made(nullptr, 0);
}

[[noreturn]] void fail(const char *message) {
    throw vm_exception(vm.ill_state_except, message);
}

void wipe(void *p, size_t n) { if(n > 0) crypto_wipe(p, n); }

/**
 * The bytes of an array, COPIED out of it - for the functions that are slow on purpose (bcrypt, scrypt, Argon2,
 * PBKDF2: tens of milliseconds to seconds). Such a function works on the copy inside a gc_safe_region, so the
 * collector does not wait for it: without that, every collection of a program that checks a password at that
 * moment waited for the whole of the hash, and with it every thread of the program. (The copy is wiped: it may
 * be a password.)
 */
struct held_bytes {
    bytes_t bytes;
    explicit held_bytes(const buf &from) : bytes(from.p, from.p + from.n) {}
    ~held_bytes() { wipe(bytes.data(), bytes.size()); }
    buf view() const { buf b = { bytes.empty() ? nullptr : bytes.data(), bytes.size() }; return b; }
};

// ---------------------------------------------------------------- hash kinds
// 1 sha1, 2 sha224, 3 sha256, 4 sha384, 5 sha512, 6 sha512/224, 7 sha512/256, 8-11 sha3-224/256/384/512, 12 shake128, 13 shake256, 14 blake2b, 15 blake2s

const br_hash_class* bear_hash(int64_t kind) {
    switch(kind) {
        case 1: return &br_sha1_vtable;
        case 2: return &br_sha224_vtable;
        case 3: return &br_sha256_vtable;
        case 4: return &br_sha384_vtable;
        case 5: return &br_sha512_vtable;
    }
    fail("this hash is not one of sha1, sha224, sha256, sha384, sha512 (the ones signatures and HMAC use)");
}

size_t bear_hash_size(int64_t kind) {
    switch(kind) {
        case 1: return 20;
        case 2: return 28;
        case 3: return 32;
        case 4: return 48;
        case 5: return 64;
    }
    fail("this hash is not one of sha1, sha224, sha256, sha384, sha512");
}

const unsigned char* bear_oid(int64_t kind) {
    switch(kind) {
        case 1: return BR_HASH_OID_SHA1;
        case 2: return BR_HASH_OID_SHA224;
        case 3: return BR_HASH_OID_SHA256;
        case 4: return BR_HASH_OID_SHA384;
        default: return BR_HASH_OID_SHA512;
    }
}

// ---------------------------------------------------------------- BLAKE2s (RFC 7693)

struct blake2s_state {
    uint32_t h[8];
    uint32_t t[2];
    uint8_t buf[64];
    uint64_t filled;
    uint64_t outlen;
};

const uint32_t B2S_IV[8] = { 0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19 };
const uint8_t B2_SIGMA[10][16] = {
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 }, { 14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3 },
    { 11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4 }, { 7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8 },
    { 9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13 }, { 2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9 },
    { 12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11 }, { 13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10 },
    { 6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5 }, { 10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0 } };

inline uint32_t rotr32(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }

void b2s_compress(blake2s_state *s, bool last) {
    uint32_t v[16], m[16];
    for(int i = 0; i < 8; i++) { v[i] = s->h[i]; v[i + 8] = B2S_IV[i]; }
    v[12] ^= s->t[0];
    v[13] ^= s->t[1];
    if(last) v[14] = ~v[14];
    for(int i = 0; i < 16; i++)
        m[i] = (uint32_t) s->buf[4 * i] | ((uint32_t) s->buf[4 * i + 1] << 8) | ((uint32_t) s->buf[4 * i + 2] << 16) | ((uint32_t) s->buf[4 * i + 3] << 24);
    #define B2S_G(a, b, c, d, x, y) \
        v[a] = v[a] + v[b] + (x); v[d] = rotr32(v[d] ^ v[a], 16); v[c] = v[c] + v[d]; v[b] = rotr32(v[b] ^ v[c], 12); \
        v[a] = v[a] + v[b] + (y); v[d] = rotr32(v[d] ^ v[a], 8);  v[c] = v[c] + v[d]; v[b] = rotr32(v[b] ^ v[c], 7);
    for(int r = 0; r < 10; r++) {
        const uint8_t *sg = B2_SIGMA[r];
        B2S_G(0, 4, 8, 12, m[sg[0]], m[sg[1]]) B2S_G(1, 5, 9, 13, m[sg[2]], m[sg[3]])
        B2S_G(2, 6, 10, 14, m[sg[4]], m[sg[5]]) B2S_G(3, 7, 11, 15, m[sg[6]], m[sg[7]])
        B2S_G(0, 5, 10, 15, m[sg[8]], m[sg[9]]) B2S_G(1, 6, 11, 12, m[sg[10]], m[sg[11]])
        B2S_G(2, 7, 8, 13, m[sg[12]], m[sg[13]]) B2S_G(3, 4, 9, 14, m[sg[14]], m[sg[15]])
    }
    #undef B2S_G
    for(int i = 0; i < 8; i++) s->h[i] ^= v[i] ^ v[i + 8];
}

void b2s_update(blake2s_state *s, const uint8_t *data, size_t n) {
    for(size_t i = 0; i < n; i++) {
        if(s->filled == 64) {
            s->t[0] += 64;
            if(s->t[0] < 64) s->t[1]++;
            b2s_compress(s, false);
            s->filled = 0;
        }
        s->buf[s->filled++] = data[i];
    }
}

void b2s_init(blake2s_state *s, size_t outlen, const uint8_t *key, size_t keylen) {
    memset(s, 0, sizeof(*s));
    for(int i = 0; i < 8; i++) s->h[i] = B2S_IV[i];
    s->h[0] ^= 0x01010000u ^ ((uint32_t) keylen << 8) ^ (uint32_t) outlen;
    s->outlen = outlen;
    if(keylen > 0) {
        uint8_t block[64];
        memset(block, 0, 64);
        memcpy(block, key, keylen);
        b2s_update(s, block, 64);
        wipe(block, 64);
    }
}

void b2s_final(blake2s_state *s, uint8_t *out) {
    s->t[0] += (uint32_t) s->filled;
    if(s->t[0] < s->filled) s->t[1]++;
    while(s->filled < 64) s->buf[s->filled++] = 0;
    b2s_compress(s, true);
    uint8_t full[32];
    for(int i = 0; i < 8; i++) { full[4 * i] = s->h[i]; full[4 * i + 1] = s->h[i] >> 8; full[4 * i + 2] = s->h[i] >> 16; full[4 * i + 3] = s->h[i] >> 24; }
    memcpy(out, full, (size_t) s->outlen);
}

// ---------------------------------------------------------------- the running state of a hash, kept by the caller as an _int8[]

struct hash_state {
    int64_t kind;
    int64_t outlen;
    int64_t finished;
    union {
        br_hash_compat_context bear;
        sha3_ctx_t sha3;
        crypto_blake2b_ctx b2b;
        blake2s_state b2s;
    } u;
};

const uint64_t SHA512_224_IV[8] = { 0x8C3D37C819544DA2ull, 0x73E1996689DCD4D6ull, 0x1DFAB7AE32FF9C82ull, 0x679DD514582F9FCFull,
                                    0x0F6D2B697BD44DA8ull, 0x77E36F7304C48942ull, 0x3F9D85A86A1D36C8ull, 0x1112E6AD91D692A1ull };
const uint64_t SHA512_256_IV[8] = { 0x22312194FC2BF72Cull, 0x9F555FA3C84C64C2ull, 0x2393B86B6F53B151ull, 0x963877195940EABDull,
                                    0x96283EE2A88EFFE3ull, 0xBE5E1E2553863992ull, 0x2B0199FC2C85B8AAull, 0x0EB72DDC81C52CA2ull };

/** how many bytes the digest of a kind has (0: any length wanted, an extendable-output function) */
size_t digest_size(int64_t kind, int64_t asked) {
    switch(kind) {
        case 1: return 20;
        case 2: return 28;
        case 3: return 32;
        case 4: return 48;
        case 5: return 64;
        case 6: return 28;
        case 7: return 32;
        case 8: return 28;
        case 9: return 32;
        case 10: return 48;
        case 11: return 64;
        case 12: case 13: return 0;
        case 14: return (size_t) asked;
        case 15: return (size_t) asked;
    }
    fail("unknown hash");
}

void hash_start(hash_state &st, int64_t kind, int64_t outlen, const buf &key) {
    memset(&st, 0, sizeof(st));
    st.kind = kind;
    st.outlen = outlen;
    switch(kind) {
        case 1: case 2: case 3: case 4: case 5: {
            const br_hash_class *vt = bear_hash(kind);
            vt->init(&st.u.bear.vtable);
            break;
        }
        case 6: case 7: {
            br_sha512_init(&st.u.bear.sha512);
            const uint64_t *iv = kind == 6 ? SHA512_224_IV : SHA512_256_IV;
            for(int i = 0; i < 8; i++) st.u.bear.sha512.val[i] = iv[i];
            break;
        }
        case 8: sha3_init(&st.u.sha3, 28); break;
        case 9: sha3_init(&st.u.sha3, 32); break;
        case 10: sha3_init(&st.u.sha3, 48); break;
        case 11: sha3_init(&st.u.sha3, 64); break;
        case 12: shake128_init(&st.u.sha3); break;
        case 13: shake256_init(&st.u.sha3); break;
        case 14:
            if(outlen < 1 || outlen > 64 || key.n > 64) fail("blake2b makes 1 to 64 bytes, and takes a key of at most 64 bytes");
            if(key.n > 0) crypto_blake2b_keyed_init(&st.u.b2b, (size_t) outlen, key.p, key.n);
            else crypto_blake2b_init(&st.u.b2b, (size_t) outlen);
            break;
        case 15:
            if(outlen < 1 || outlen > 32 || key.n > 32) fail("blake2s makes 1 to 32 bytes, and takes a key of at most 32 bytes");
            b2s_init(&st.u.b2s, (size_t) outlen, key.p, key.n);
            break;
        default: fail("unknown hash");
    }
}

void hash_add(hash_state &st, const uint8_t *data, size_t n) {
    if(n == 0) return;
    switch(st.kind) {
        case 1: case 2: case 3: case 4: case 5: bear_hash(st.kind)->update(&st.u.bear.vtable, data, n); break;
        case 6: case 7: br_sha512_update(&st.u.bear.sha512, data, n); break;
        case 8: case 9: case 10: case 11: case 12: case 13: sha3_update(&st.u.sha3, data, n); break;
        case 14: crypto_blake2b_update(&st.u.b2b, data, n); break;
        case 15: b2s_update(&st.u.b2s, data, n); break;
    }
}

/** the digest; for the extendable-output functions `want` bytes */
void hash_end(hash_state &st, size_t want, bytes_t &out) {
    switch(st.kind) {
        case 1: case 2: case 3: case 4: case 5: {
            const br_hash_class *vt = bear_hash(st.kind);
            out.resize(bear_hash_size(st.kind));
            vt->out(&st.u.bear.vtable, out.data());
            break;
        }
        case 6: case 7: {
            uint8_t full[64];
            br_sha512_out(&st.u.bear.sha512, full);
            out.assign(full, full + (st.kind == 6 ? 28 : 32));
            break;
        }
        case 8: case 9: case 10: case 11:
            out.resize(st.u.sha3.mdlen);
            sha3_final(out.data(), &st.u.sha3);
            break;
        case 12: case 13:
            out.resize(want);
            shake_xof(&st.u.sha3);
            if(want > 0) shake_out(&st.u.sha3, out.data(), want);
            break;
        case 14:
            out.resize((size_t) st.outlen);
            crypto_blake2b_final(&st.u.b2b, out.data());
            break;
        case 15:
            out.resize((size_t) st.outlen);
            b2s_final(&st.u.b2s, out.data());
            break;
    }
}

// ---------------------------------------------------------------- HMAC and PBKDF2 through BearSSL

void pbkdf2(int64_t kind, const buf &password, const buf &salt, uint64_t iterations, size_t dklen, bytes_t &out) {
    const br_hash_class *vt = bear_hash(kind);
    size_t hlen = bear_hash_size(kind);
    br_hmac_key_context kc;
    br_hmac_key_init(&kc, vt, password.p, password.n);
    out.assign(dklen, 0);
    uint8_t u[64], t[64];
    for(uint32_t block = 1; (size_t) (block - 1) * hlen < dklen; block++) {
        br_hmac_context hc;
        br_hmac_init(&hc, &kc, 0);
        br_hmac_update(&hc, salt.p, salt.n);
        uint8_t counter[4] = { (uint8_t) (block >> 24), (uint8_t) (block >> 16), (uint8_t) (block >> 8), (uint8_t) block };
        br_hmac_update(&hc, counter, 4);
        br_hmac_out(&hc, u);
        memcpy(t, u, hlen);
        for(uint64_t i = 1; i < iterations; i++) {
            br_hmac_init(&hc, &kc, 0);
            br_hmac_update(&hc, u, hlen);
            br_hmac_out(&hc, u);
            for(size_t j = 0; j < hlen; j++) t[j] ^= u[j];
        }
        size_t at = (size_t) (block - 1) * hlen, take = dklen - at < hlen ? dklen - at : hlen;
        memcpy(out.data() + at, t, take);
    }
    wipe(u, sizeof u);
    wipe(t, sizeof t);
}

// ---------------------------------------------------------------- scrypt (RFC 7914)

inline uint32_t rotl32(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }

void salsa20_8(uint32_t b[16]) {
    uint32_t x[16];
    memcpy(x, b, 64);
    for(int i = 0; i < 8; i += 2) {
        x[4] ^= rotl32(x[0] + x[12], 7);  x[8] ^= rotl32(x[4] + x[0], 9);
        x[12] ^= rotl32(x[8] + x[4], 13); x[0] ^= rotl32(x[12] + x[8], 18);
        x[9] ^= rotl32(x[5] + x[1], 7);   x[13] ^= rotl32(x[9] + x[5], 9);
        x[1] ^= rotl32(x[13] + x[9], 13); x[5] ^= rotl32(x[1] + x[13], 18);
        x[14] ^= rotl32(x[10] + x[6], 7); x[2] ^= rotl32(x[14] + x[10], 9);
        x[6] ^= rotl32(x[2] + x[14], 13); x[10] ^= rotl32(x[6] + x[2], 18);
        x[3] ^= rotl32(x[15] + x[11], 7); x[7] ^= rotl32(x[3] + x[15], 9);
        x[11] ^= rotl32(x[7] + x[3], 13); x[15] ^= rotl32(x[11] + x[7], 18);
        x[1] ^= rotl32(x[0] + x[3], 7);   x[2] ^= rotl32(x[1] + x[0], 9);
        x[3] ^= rotl32(x[2] + x[1], 13);  x[0] ^= rotl32(x[3] + x[2], 18);
        x[6] ^= rotl32(x[5] + x[4], 7);   x[7] ^= rotl32(x[6] + x[5], 9);
        x[4] ^= rotl32(x[7] + x[6], 13);  x[5] ^= rotl32(x[4] + x[7], 18);
        x[11] ^= rotl32(x[10] + x[9], 7); x[8] ^= rotl32(x[11] + x[10], 9);
        x[9] ^= rotl32(x[8] + x[11], 13); x[10] ^= rotl32(x[9] + x[8], 18);
        x[12] ^= rotl32(x[15] + x[14], 7); x[13] ^= rotl32(x[12] + x[15], 9);
        x[14] ^= rotl32(x[13] + x[12], 13); x[15] ^= rotl32(x[14] + x[13], 18);
    }
    for(int i = 0; i < 16; i++) b[i] += x[i];
}

/** B (32*r words) is mixed in place; y is scratch of the same size */
void block_mix(uint32_t *b, uint32_t *y, size_t r) {
    uint32_t x[16];
    memcpy(x, &b[(2 * r - 1) * 16], 64);
    for(size_t i = 0; i < 2 * r; i++) {
        for(int j = 0; j < 16; j++) x[j] ^= b[i * 16 + j];
        salsa20_8(x);
        memcpy(&y[i * 16], x, 64);
    }
    for(size_t i = 0; i < r; i++) memcpy(&b[i * 16], &y[2 * i * 16], 64);
    for(size_t i = 0; i < r; i++) memcpy(&b[(i + r) * 16], &y[(2 * i + 1) * 16], 64);
}

void ro_mix(uint8_t *block, size_t r, uint64_t n, uint32_t *v, uint32_t *x, uint32_t *y) {
    size_t words = 32 * r;
    for(size_t i = 0; i < words; i++)
        x[i] = (uint32_t) block[4 * i] | ((uint32_t) block[4 * i + 1] << 8) | ((uint32_t) block[4 * i + 2] << 16) | ((uint32_t) block[4 * i + 3] << 24);
    for(uint64_t i = 0; i < n; i++) {
        memcpy(&v[i * words], x, words * 4);
        block_mix(x, y, r);
    }
    for(uint64_t i = 0; i < n; i++) {
        uint64_t j = ((uint64_t) x[(2 * r - 1) * 16] | ((uint64_t) x[(2 * r - 1) * 16 + 1] << 32)) & (n - 1);
        for(size_t k = 0; k < words; k++) x[k] ^= v[j * words + k];
        block_mix(x, y, r);
    }
    for(size_t i = 0; i < words; i++) {
        block[4 * i] = (uint8_t) x[i]; block[4 * i + 1] = (uint8_t) (x[i] >> 8);
        block[4 * i + 2] = (uint8_t) (x[i] >> 16); block[4 * i + 3] = (uint8_t) (x[i] >> 24);
    }
}

void scrypt(const buf &password, const buf &salt, uint64_t n, uint64_t r, uint64_t p, size_t dklen, bytes_t &out) {
    if(n < 2 || (n & (n - 1)) != 0 || r < 1 || p < 1 || n > (1ull << 31) || r > 1024 || p > 1024 || (uint64_t) 128 * r * p > (1ull << 30) || r * p >= (1ull << 30))
        fail("scrypt: n must be a power of two of at least 2 (at most 2^31), r and p at least 1");
    if((uint64_t) 128 * r * (n + 2) > (4ull << 30)) fail("scrypt: the memory asked for (128 * r * n bytes) is more than 4 GiB");
    bytes_t b;
    pbkdf2(3, password, salt, 1, (size_t) (128 * r * p), b);
    size_t words = (size_t) (32 * r);
    if((uint64_t) n * words * 4 > (uint64_t) SIZE_MAX / 2) fail("scrypt: the memory asked for does not fit this system's address space");
    uint32_t *v = (uint32_t*) malloc((size_t) (n * words * 4));
    uint32_t *x = (uint32_t*) malloc(words * 4);
    uint32_t *y = (uint32_t*) malloc(words * 4);
    if(v == nullptr || x == nullptr || y == nullptr) {
        free(v); free(x); free(y);
        fail("scrypt: out of memory for the parameters asked for");
    }
    for(uint64_t i = 0; i < p; i++) ro_mix(b.data() + i * 128 * r, (size_t) r, n, v, x, y);
    wipe(v, (size_t) (n * words * 4));
    wipe(x, words * 4);
    free(v); free(x); free(y);
    buf bb = { b.data(), b.size() };
    pbkdf2(3, password, bb, 1, dklen, out);
    wipe(b.data(), b.size());
}

// ---------------------------------------------------------------- a source of random bytes for BearSSL: HMAC-DRBG seeded by the caller

struct drbg {
    br_hmac_drbg_context ctx;
    const br_prng_class **rng() { return (const br_prng_class**) &ctx.vtable; }
    drbg(const buf &seed) {
        if(seed.n < 32) fail("a random seed of at least 32 bytes is needed");
        br_hmac_drbg_init(&ctx, &br_sha256_vtable, seed.p, seed.n);
    }
};

// ---------------------------------------------------------------- elliptic curves (BearSSL: P-256 m31, P-256/384/521 i31)

struct curve_info {
    const br_ec_impl *impl;
    int id;
    size_t scalar;   // bytes of a private scalar / a coordinate
};

curve_info curve_of(int64_t c) {
    curve_info ci;
    switch(c) {
        case 1: ci.impl = &br_ec_p256_m31; ci.id = BR_EC_secp256r1; ci.scalar = 32; break;
        case 2: ci.impl = &br_ec_prime_i31; ci.id = BR_EC_secp384r1; ci.scalar = 48; break;
        case 3: ci.impl = &br_ec_prime_i31; ci.id = BR_EC_secp521r1; ci.scalar = 66; break;
        default: fail("unknown curve (1 P-256, 2 P-384, 3 P-521)");
    }
    return ci;
}

/** a private scalar must be of the right size, not zero and below the order of the curve */
bool scalar_ok(const curve_info &ci, const buf &x) {
    if(x.n != ci.scalar) return false;
    size_t olen;
    const uint8_t *order = ci.impl->order(ci.id, &olen);
    bool zero = true;
    for(size_t i = 0; i < x.n; i++) if(x.p[i] != 0) zero = false;
    if(zero) return false;
    // x < order, compared from the top (order has the same size; not secret)
    if(olen != x.n) return false;
    for(size_t i = 0; i < olen; i++) {
        if(x.p[i] < order[i]) return true;
        if(x.p[i] > order[i]) return false;
    }
    return false;
}

// ---------------------------------------------------------------- RSA keys passed as fields: 4 bytes of length (big end), the bytes, ...

struct fields_t {
    std::vector<buf> f;
};

bool read_fields(const buf &in, size_t count, fields_t &out) {
    size_t at = 0;
    for(size_t i = 0; i < count; i++) {
        if(at + 4 > in.n) return false;
        size_t len = ((size_t) in.p[at] << 24) | ((size_t) in.p[at + 1] << 16) | ((size_t) in.p[at + 2] << 8) | in.p[at + 3];
        at += 4;
        if(len > in.n - at) return false;
        buf b = { in.p + at, len };
        while(b.n > 0 && b.p[0] == 0) { b.p++; b.n--; }
        out.f.push_back(b);
        at += len;
    }
    return at == in.n;
}

void put_field(bytes_t &out, const uint8_t *p, size_t n) {
    out.push_back((uint8_t) (n >> 24)); out.push_back((uint8_t) (n >> 16)); out.push_back((uint8_t) (n >> 8)); out.push_back((uint8_t) n);
    out.insert(out.end(), p, p + n);
}

uint32_t bit_length(const buf &b) {
    if(b.n == 0) return 0;
    uint32_t top = b.p[0], bits = 0;
    while(top) { bits++; top >>= 1; }
    return (uint32_t) ((b.n - 1) * 8) + bits;
}

struct rsa_private {
    fields_t fields;   // n, e, p, q, dp, dq, iq
    br_rsa_private_key sk;
    br_rsa_public_key pk;
    rsa_private(const buf &blob) {
        if(!read_fields(blob, 7, fields)) fail("the RSA private key is not well formed");
        for(size_t i = 0; i < 7; i++) if(fields.f[i].n == 0) fail("the RSA private key has an empty part");
        sk.n_bitlen = bit_length(fields.f[0]);
        sk.p = (unsigned char*) fields.f[2].p;  sk.plen = fields.f[2].n;
        sk.q = (unsigned char*) fields.f[3].p;  sk.qlen = fields.f[3].n;
        sk.dp = (unsigned char*) fields.f[4].p; sk.dplen = fields.f[4].n;
        sk.dq = (unsigned char*) fields.f[5].p; sk.dqlen = fields.f[5].n;
        sk.iq = (unsigned char*) fields.f[6].p; sk.iqlen = fields.f[6].n;
        pk.n = (unsigned char*) fields.f[0].p; pk.nlen = fields.f[0].n;
        pk.e = (unsigned char*) fields.f[1].p; pk.elen = fields.f[1].n;
        if(sk.n_bitlen < 512 || sk.n_bitlen > 16384) fail("the RSA modulus must have 512 to 16384 bits");
        if((fields.f[2].p[fields.f[2].n - 1] & 1) == 0 || (fields.f[3].p[fields.f[3].n - 1] & 1) == 0) fail("the RSA primes must be odd");
    }
};

struct rsa_public {
    fields_t fields;   // n, e
    br_rsa_public_key pk;
    rsa_public(const buf &blob) {
        if(!read_fields(blob, 2, fields)) fail("the RSA public key is not well formed");
        if(fields.f[0].n == 0 || fields.f[1].n == 0) fail("the RSA public key has an empty part");
        pk.n = (unsigned char*) fields.f[0].p; pk.nlen = fields.f[0].n;
        pk.e = (unsigned char*) fields.f[1].p; pk.elen = fields.f[1].n;
    }
    size_t size() const { return (bit_length(fields.f[0]) + 7) / 8; }
};

}  // namespace

// ---------------------------------------------------------------- the handlers

void op_native_area_crypto(Int which) {
    if(which == 100) {
        registers[EBX].i = 1;
        return;
    }
    auto task = thread_self->task;
    // the four arrays pushed (a first, d last), in the order they come out
    buf d = bytes_in(pop_stack_object.o);
    buf c = bytes_in(pop_stack_object.o);
    buf b = bytes_in(pop_stack_object.o);
    buf a = bytes_in(pop_stack_object.o);
    const int64_t n1 = registers[ECX].i, n2 = registers[EGX].i;

    switch(which) {
    // 101: hash_start(kind = n1, outlen = n2, key = a) -> the state
    case 101: {
        hash_state st;
        hash_start(st, n1, n2, a);
        bytes_t made((uint8_t*) &st, (uint8_t*) &st + sizeof(st));
        reply(1, made);
        wipe(&st, sizeof st);
        return;
    }
    // 102: hash_add(state = a, data = b, from = n1, count = n2): the state is changed in place
    case 102: {
        if(a.n != sizeof(hash_state)) fail("this is not the state of a hash");
        if(n1 < 0 || n2 < 0 || (size_t) n1 + (size_t) n2 > b.n) fail("the bytes to hash reach past the end of the data");
        hash_state st;
        memcpy(&st, a.p, sizeof st);
        if(st.finished) fail("the hash was finished already: make a new one");
        hash_add(st, b.p + n1, (size_t) n2);
        memcpy((void*) a.p, &st, sizeof st);
        wipe(&st, sizeof st);
        reply_none(1);
        return;
    }
    // 103: hash_end(state = a, wanted bytes = n1 for shake)
    case 103: {
        if(a.n != sizeof(hash_state)) fail("this is not the state of a hash");
        hash_state st;
        memcpy(&st, a.p, sizeof st);
        if(st.finished) fail("the hash was finished already: make a new one");
        if(n1 < 0 || n1 > (1 << 28)) fail("a shake makes at most 256 MiB at a time");
        bytes_t out;
        hash_end(st, (size_t) n1, out);
        st.finished = 1;
        memcpy((void*) a.p, &st, sizeof st);
        wipe(&st, sizeof st);
        reply(1, out);
        return;
    }
    // 104: pbkdf2(kind = n1 (1 sha1, 3 sha256, 4 sha384, 5 sha512), iterations = n2 low 32 bits, dklen = n2 high bits; password = a, salt = b)
    case 104: {
        uint64_t iterations = (uint64_t) n2 & 0xFFFFFFFFull, dklen = (uint64_t) n2 >> 32;
        if(iterations < 1 || dklen < 1 || dklen > (1u << 26)) fail("pbkdf2: iterations at least 1, key length 1 to 64 MiB");
        bytes_t out;
        {
            held_bytes password(a), salt(b);
            gc_safe_region computing;
            pbkdf2(n1, password.view(), salt.view(), iterations, (size_t) dklen, out);
        }
        reply(1, out);
        return;
    }
    // 105: hmac(kind = n1; key = a, data = b)
    case 105: {
        const br_hash_class *vt = bear_hash(n1);
        br_hmac_key_context kc;
        br_hmac_key_init(&kc, vt, a.p, a.n);
        br_hmac_context hc;
        br_hmac_init(&hc, &kc, 0);
        br_hmac_update(&hc, b.p, b.n);
        bytes_t out(bear_hash_size(n1));
        br_hmac_out(&hc, out.data());
        reply(1, out);
        return;
    }

    // 110: AES-GCM seal (key = a, nonce = b, aad = c, plaintext = d) -> ciphertext || 16 byte tag
    case 110: {
        if(a.n != 16 && a.n != 24 && a.n != 32) fail("an AES key is 16, 24 or 32 bytes");
        if(b.n != 12) fail("an AES-GCM nonce is 12 bytes");
        if(d.n > (size_t) 0x7fffffff - 16) fail("the data is too long");
        br_aes_ct64_ctr_keys ks;
        br_aes_ct64_ctr_init(&ks, a.p, a.n);
        br_gcm_context gc;
        br_gcm_init(&gc, &ks.vtable, br_ghash_ctmul64);
        br_gcm_reset(&gc, b.p, b.n);
        br_gcm_aad_inject(&gc, c.p, c.n);
        br_gcm_flip(&gc);
        bytes_t out(d.n + 16);
        if(d.n > 0) memcpy(out.data(), d.p, d.n);
        br_gcm_run(&gc, 1, out.data(), d.n);
        br_gcm_get_tag(&gc, out.data() + d.n);
        wipe(&ks, sizeof ks);
        wipe(&gc, sizeof gc);
        out.shrink_to_fit();
        registers[EBX].i = 1;
        push_made(out.data(), out.size());
        return;
    }
    // 111: AES-GCM open (key = a, nonce = b, aad = c, ciphertext || tag = d): the plaintext, only when the tag is right (answer -1 and no bytes otherwise)
    case 111: {
        if(a.n != 16 && a.n != 24 && a.n != 32) fail("an AES key is 16, 24 or 32 bytes");
        if(b.n != 12) fail("an AES-GCM nonce is 12 bytes");
        if(d.n < 16) { reply_none(-1); return; }
        size_t n = d.n - 16;
        br_aes_ct64_ctr_keys ks;
        br_aes_ct64_ctr_init(&ks, a.p, a.n);
        br_gcm_context gc;
        br_gcm_init(&gc, &ks.vtable, br_ghash_ctmul64);
        br_gcm_reset(&gc, b.p, b.n);
        br_gcm_aad_inject(&gc, c.p, c.n);
        br_gcm_flip(&gc);
        // decrypt into a buffer of ours; it is handed over only when the tag is right
        bytes_t out(n);
        if(n > 0) memcpy(out.data(), d.p, n);
        br_gcm_run(&gc, 0, out.data(), n);
        uint32_t good = br_gcm_check_tag(&gc, d.p + n);
        wipe(&ks, sizeof ks);
        wipe(&gc, sizeof gc);
        if(!good) { wipe(out.data(), out.size()); reply_none(-1); return; }
        reply(1, out);
        return;
    }
    // 112: ChaCha20-Poly1305 seal (key = a, nonce = b: 12 bytes (RFC 8439) or 24 (XChaCha20), aad = c, plaintext = d) -> ciphertext || tag
    case 112: {
        if(a.n != 32) fail("a ChaCha20 key is 32 bytes");
        if(b.n != 12 && b.n != 24) fail("a ChaCha20-Poly1305 nonce is 12 bytes, an XChaCha20-Poly1305 nonce 24");
        if(d.n > (size_t) 0x7fffffff - 16) fail("the data is too long");
        crypto_aead_ctx ctx;
        if(b.n == 12) crypto_aead_init_ietf(&ctx, a.p, b.p); else crypto_aead_init_x(&ctx, a.p, b.p);
        bytes_t out(d.n + 16);
        crypto_aead_write(&ctx, out.data(), out.data() + d.n, c.p, c.n, d.p, d.n);
        wipe(&ctx, sizeof ctx);
        registers[EBX].i = 1;
        push_made(out.data(), out.size());
        return;
    }
    // 113: ChaCha20-Poly1305 open: the plaintext, only when the tag is right (answer -1 otherwise)
    case 113: {
        if(a.n != 32) fail("a ChaCha20 key is 32 bytes");
        if(b.n != 12 && b.n != 24) fail("a ChaCha20-Poly1305 nonce is 12 bytes, an XChaCha20-Poly1305 nonce 24");
        if(d.n < 16) { reply_none(-1); return; }
        size_t n = d.n - 16;
        crypto_aead_ctx ctx;
        if(b.n == 12) crypto_aead_init_ietf(&ctx, a.p, b.p); else crypto_aead_init_x(&ctx, a.p, b.p);
        bytes_t out(n);
        int bad = crypto_aead_read(&ctx, out.data(), d.p + n, c.p, c.n, d.p, n);
        wipe(&ctx, sizeof ctx);
        if(bad) { wipe(out.data(), out.size()); reply_none(-1); return; }
        reply(1, out);
        return;
    }
    // 114: AES-CTR (key = a, counter block of 16 bytes = b, data = c): the 128 bits of the counter count up as one number
    case 114: {
        if(a.n != 16 && a.n != 24 && a.n != 32) fail("an AES key is 16, 24 or 32 bytes");
        if(b.n != 16) fail("the counter block of AES-CTR is 16 bytes");
        br_aes_ct64_ctr_keys ks;
        br_aes_ct64_ctr_init(&ks, a.p, a.n);
        uint8_t iv[16];
        memcpy(iv, b.p, 16);
        bytes_t out(c.n);
        if(c.n > 0) memcpy(out.data(), c.p, c.n);
        size_t done = 0;
        uint32_t counter = ((uint32_t) iv[12] << 24) | ((uint32_t) iv[13] << 16) | ((uint32_t) iv[14] << 8) | iv[15];
        while(done < out.size()) {
            // blocks until the low 32 bits of the counter wrap; then the carry goes into the upper 96 bits
            uint64_t room = ((uint64_t) 1 << 32) - counter;
            size_t take = out.size() - done;
            if((uint64_t) take > room * 16) take = (size_t) (room * 16);
            uint32_t next = br_aes_ct64_ctr_run(&ks, iv, counter, out.data() + done, take);
            done += take;
            if(done < out.size() || next < counter) {
                if(next == 0 || next < counter) {
                    for(int i = 11; i >= 0; i--) { if(++iv[i] != 0) break; }
                }
            }
            counter = next;
        }
        wipe(&ks, sizeof ks);
        wipe(iv, 16);
        reply(1, out);
        return;
    }
    // 115 / 116: AES-CBC (key = a, iv = b, data = c, a whole number of 16 byte blocks): no padding and no authentication here
    case 115: case 116: {
        if(a.n != 16 && a.n != 24 && a.n != 32) fail("an AES key is 16, 24 or 32 bytes");
        if(b.n != 16) fail("the iv of AES-CBC is 16 bytes");
        if(c.n % 16 != 0) fail("AES-CBC works on whole blocks of 16 bytes");
        uint8_t iv[16];
        memcpy(iv, b.p, 16);
        bytes_t out(c.n);
        if(c.n > 0) memcpy(out.data(), c.p, c.n);
        if(which == 115) {
            br_aes_ct64_cbcenc_keys ks;
            br_aes_ct64_cbcenc_init(&ks, a.p, a.n);
            br_aes_ct64_cbcenc_run(&ks, iv, out.data(), out.size());
            wipe(&ks, sizeof ks);
        } else {
            br_aes_ct64_cbcdec_keys ks;
            br_aes_ct64_cbcdec_init(&ks, a.p, a.n);
            br_aes_ct64_cbcdec_run(&ks, iv, out.data(), out.size());
            wipe(&ks, sizeof ks);
        }
        reply(1, out);
        return;
    }

    // 120: X25519 (secret = a, point = b): the shared secret; answer -1 (and no bytes) when it is all zero (a point of small order)
    case 120: {
        if(a.n != 32 || b.n != 32) fail("X25519 works on 32 byte keys");
        uint8_t out[32];
        crypto_x25519(out, a.p, b.p);
        uint8_t any = 0;
        for(int i = 0; i < 32; i++) any |= out[i];
        bytes_t made(out, out + 32);
        wipe(out, 32);
        if(any == 0) { reply_none(-1); return; }
        reply(1, made);
        return;
    }
    // 121: X25519 public key of a secret (a)
    case 121: {
        if(a.n != 32) fail("an X25519 secret key is 32 bytes");
        bytes_t out(32);
        crypto_x25519_public_key(out.data(), a.p);
        reply(1, out);
        return;
    }
    // 122: Ed25519 public key of a seed (a)
    case 122: {
        if(a.n != 32) fail("an Ed25519 seed is 32 bytes");
        uint8_t seed[32], secret[64];
        memcpy(seed, a.p, 32);
        bytes_t pub(32);
        crypto_ed25519_key_pair(secret, pub.data(), seed);
        wipe(secret, 64);
        wipe(seed, 32);
        reply(1, pub);
        return;
    }
    // 123: Ed25519 signature (seed = a, message = b): 64 bytes
    case 123: {
        if(a.n != 32) fail("an Ed25519 seed is 32 bytes");
        uint8_t seed[32], secret[64], pub[32];
        memcpy(seed, a.p, 32);
        crypto_ed25519_key_pair(secret, pub, seed);
        bytes_t sig(64);
        crypto_ed25519_sign(sig.data(), secret, b.p, b.n);
        wipe(secret, 64);
        wipe(seed, 32);
        reply(1, sig);
        return;
    }
    // 124: Ed25519 verify (public key = a, signature = b, message = c): answer 1 when right, 0 when not
    case 124: {
        if(a.n != 32 || b.n != 64) { reply_none(0); return; }
        int bad = crypto_ed25519_check(b.p, a.p, c.p, c.n);
        reply_none(bad ? 0 : 1);
        return;
    }

    // 130: Argon2 (password = a, salt = b, secret = c, associated data = d; memory in KiB = n1;
    //      n2 = passes | lanes << 16 | tag length << 32 | kind << 56 (0 argon2d, 1 argon2i, 2 argon2id))
    case 130: {
        uint32_t passes = (uint32_t) (n2 & 0xFFFF), lanes = (uint32_t) ((n2 >> 16) & 0xFFFF), taglen = (uint32_t) ((n2 >> 32) & 0xFFFFFF);
        uint32_t kind = (uint32_t) ((n2 >> 56) & 0xFF);
        if(kind > 2) fail("argon2: kind 0 (d), 1 (i) or 2 (id)");
        if(passes < 1 || lanes < 1 || taglen < 4) fail("argon2: at least 1 pass, 1 lane and a tag of 4 bytes");
        if(n1 < 8 * (int64_t) lanes || n1 > (1ll << 22)) fail("argon2: memory of at least 8 KiB per lane and at most 4 GiB");
        if(b.n < 8) fail("argon2: the salt is at least 8 bytes");
        if(a.n > 0xFFFFFFF0u || b.n > 0xFFFFFFF0u) fail("argon2: input too long");
        if((uint64_t) n1 * 1024 > (uint64_t) SIZE_MAX / 2) fail("argon2: the memory asked for does not fit this system's address space");
        void *work = malloc((size_t) n1 * 1024);
        if(work == nullptr) fail("argon2: out of memory for the memory size asked for");
        crypto_argon2_config cfg = { kind, (uint32_t) n1, passes, lanes };
        bytes_t out(taglen);
        {
            held_bytes password(a), salt(b), secret(c), associated(d);
            crypto_argon2_inputs in = { password.view().p, salt.view().p, (uint32_t) a.n, (uint32_t) b.n };
            crypto_argon2_extras ex = { secret.view().p, associated.view().p, (uint32_t) c.n, (uint32_t) d.n };
            gc_safe_region computing;
            crypto_argon2(out.data(), taglen, work, cfg, in, ex);
        }
        // (the work area is wiped by Monocypher itself)
        free(work);
        reply(1, out);
        return;
    }
    // 131: bcrypt (password = a, setting = b: "$2b$12$" and 22 characters of salt, or a whole hash): the 60 characters of the hash; -1 when the setting is bad
    case 131: {
        if(a.n > 72) fail("bcrypt takes passwords of at most 72 bytes");
        for(size_t i = 0; i < a.n; i++) if(a.p[i] == 0) fail("a bcrypt password has no zero byte in it");
        if(b.n < 29 || b.n > 80) { reply_none(-1); return; }
        std::vector<char> pass(a.p, a.p + a.n);
        pass.push_back(0);
        std::vector<char> setting(b.p, b.p + b.n);
        setting.push_back(0);
        char output[64];
        char *r = nullptr;
        {
            // (works on the two copies made above: the collector does not wait for it)
            gc_safe_region computing;
            r = _crypt_blowfish_rn(pass.data(), setting.data(), output, sizeof output);
        }
        wipe(pass.data(), pass.size());
        if(r == nullptr || strlen(output) != 60) { reply_none(-1); return; }
        bytes_t out(output, output + 60);
        reply(1, out);
        return;
    }
    // 132: bcrypt setting from a cost (n1, 4 to 31) and 16 random bytes (a): "$2b$12$" + 22 characters
    case 132: {
        if(a.n != 16) fail("a bcrypt salt is made of 16 random bytes");
        if(n1 < 4 || n1 > 31) fail("the bcrypt cost is 4 to 31");
        char output[40];
        char *r = _crypt_gensalt_blowfish_rn("$2b$", (unsigned long) n1, (const char*) a.p, 16, output, sizeof output);
        if(r == nullptr) { reply_none(-1); return; }
        bytes_t out(output, output + strlen(output));
        reply(1, out);
        return;
    }
    // 133: scrypt (password = a, salt = b; N = n1; n2 = r | p << 16 | key length << 32)
    case 133: {
        uint64_t r = (uint64_t) (n2 & 0xFFFF), p = (uint64_t) ((n2 >> 16) & 0xFFFF), dklen = (uint64_t) n2 >> 32;
        if(dklen < 1 || dklen > (1u << 26)) fail("scrypt: the key is 1 byte to 64 MiB");
        if(n1 < 2) fail("scrypt: N is at least 2");
        bytes_t out;
        {
            held_bytes password(a), salt(b);
            gc_safe_region computing;
            scrypt(password.view(), salt.view(), (uint64_t) n1, r, p, (size_t) dklen, out);
        }
        reply(1, out);
        return;
    }

    // 140: EC public point (curve = n1; private scalar = a): 04 || x || y
    case 140: {
        curve_info ci = curve_of(n1);
        if(!scalar_ok(ci, a)) fail("this is not a private key of the curve (the wrong size, zero, or not below the order)");
        br_ec_private_key sk = { ci.id, (unsigned char*) a.p, a.n };
        br_ec_public_key pk;
        uint8_t kbuf[BR_EC_KBUF_PUB_MAX_SIZE];
        size_t len = br_ec_compute_pub(ci.impl, &pk, kbuf, &sk);
        if(len == 0) fail("the public key could not be computed");
        bytes_t out(pk.q, pk.q + pk.qlen);
        reply(1, out);
        return;
    }
    // 141: EC private key made (curve = n1; random seed of at least 32 bytes = a): the scalar
    case 141: {
        curve_info ci = curve_of(n1);
        drbg rng(a);
        br_ec_private_key sk;
        uint8_t kbuf[BR_EC_KBUF_PRIV_MAX_SIZE];
        size_t len = br_ec_keygen(rng.rng(), ci.impl, &sk, kbuf, ci.id);
        if(len == 0) fail("no key could be made");
        bytes_t out(sk.x, sk.x + sk.xlen);
        wipe(kbuf, sizeof kbuf);
        wipe(&rng, sizeof rng);
        reply(1, out);
        return;
    }
    // 142: ECDH (curve = n1; private scalar = a, the other's point (04 || x || y) = b): the x coordinate; -1 when the point is not on the curve
    case 142: {
        curve_info ci = curve_of(n1);
        if(!scalar_ok(ci, a)) fail("this is not a private key of the curve");
        if(b.n != 1 + 2 * ci.scalar || b.p[0] != 4) { reply_none(-1); return; }
        bytes_t point(b.p, b.p + b.n);
        uint32_t ok = ci.impl->mul(point.data(), point.size(), a.p, a.n, ci.id);
        if(!ok) { reply_none(-1); return; }
        size_t xlen;
        size_t off = ci.impl->xoff(ci.id, &xlen);
        bytes_t out(point.begin() + off, point.begin() + off + xlen);
        wipe(point.data(), point.size());
        reply(1, out);
        return;
    }
    // 143: ECDSA sign (curve = n1, hash kind = n2; private scalar = a, hash = b): r || s (deterministic, RFC 6979)
    case 143: {
        curve_info ci = curve_of(n1);
        if(!scalar_ok(ci, a)) fail("this is not a private key of the curve");
        if(b.n != bear_hash_size(n2)) fail("the hash to sign is not as long as the hash function says");
        br_ec_private_key sk = { ci.id, (unsigned char*) a.p, a.n };
        bytes_t out(2 * ci.scalar);
        size_t len = br_ecdsa_i31_sign_raw(ci.impl, bear_hash(n2), b.p, &sk, out.data());
        if(len != 2 * ci.scalar) fail("the signing failed");
        reply(1, out);
        return;
    }
    // 144: ECDSA verify (curve = n1; public point = a, hash = b, signature r || s = c): 1 or 0
    case 144: {
        curve_info ci = curve_of(n1);
        if(a.n != 1 + 2 * ci.scalar || a.p[0] != 4 || c.n != 2 * ci.scalar) { reply_none(0); return; }
        br_ec_public_key pk = { ci.id, (unsigned char*) a.p, a.n };
        uint32_t ok = br_ecdsa_i31_vrfy_raw(ci.impl, b.p, b.n, &pk, c.p, c.n);
        reply_none(ok ? 1 : 0);
        return;
    }

    // 150: RSA key generation (bits = n1, public exponent = n2, random seed = a): the key as fields n, e, p, q, dp, dq, iq
    case 150: {
        if(n1 < 1024 || n1 > 8192 || n1 % 8 != 0) fail("an RSA key is 1024 to 8192 bits, a multiple of 8");
        if(n2 < 3 || (n2 & 1) == 0 || n2 > 0x7fffffff) fail("the public exponent is odd, 3 or more");
        drbg rng(a);
        br_rsa_private_key sk;
        br_rsa_public_key pk;
        std::vector<uint8_t> kp(BR_RSA_KBUF_PRIV_SIZE((unsigned) n1)), ku(BR_RSA_KBUF_PUB_SIZE((unsigned) n1));
        if(!br_rsa_i31_keygen(rng.rng(), &sk, kp.data(), &pk, ku.data(), (unsigned) n1, (uint32_t) n2)) fail("the key could not be made");
        bytes_t out;
        put_field(out, pk.n, pk.nlen);
        put_field(out, pk.e, pk.elen);
        put_field(out, sk.p, sk.plen);
        put_field(out, sk.q, sk.qlen);
        put_field(out, sk.dp, sk.dplen);
        put_field(out, sk.dq, sk.dqlen);
        put_field(out, sk.iq, sk.iqlen);
        wipe(kp.data(), kp.size());
        wipe(&rng, sizeof rng);
        reply(1, out);
        return;
    }
    // 151: the private exponent d of an RSA private key (fields n, e, p, q, dp, dq, iq = a; the public exponent as a number = n1): for the formats that carry it (PKCS#1)
    case 151: {
        rsa_private key(a);
        if(n1 < 3 || n1 > 0x7fffffff) fail("the public exponent is odd, 3 or more");
        std::vector<uint8_t> big((key.sk.n_bitlen + 7) / 8 + 8);
        size_t len = br_rsa_i31_compute_privexp(big.data(), &key.sk, (uint32_t) n1);
        if(len == 0) fail("the private exponent could not be computed (the key is not a consistent RSA key)");
        bytes_t out(big.begin(), big.begin() + len);
        wipe(big.data(), big.size());
        reply(1, out);
        return;
    }
    // 152: RSA PKCS#1 v1.5 sign (hash kind = n1; key = a, hash = b): the signature
    case 152: {
        rsa_private key(a);
        if(b.n != bear_hash_size(n1)) fail("the hash to sign is not as long as the hash function says");
        bytes_t out((key.sk.n_bitlen + 7) / 8);
        if(!br_rsa_i31_pkcs1_sign(bear_oid(n1), b.p, b.n, &key.sk, out.data())) fail("the signing failed (the key does not fit the hash)");
        // a fault in the computation must not give out a bad signature that reveals the key: check it with the public key
        bytes_t again(b.n);
        if(!br_rsa_i31_pkcs1_vrfy(out.data(), out.size(), bear_oid(n1), b.n, &key.pk, again.data()) || memcmp(again.data(), b.p, b.n) != 0)
            fail("the signing failed (the key is not a consistent RSA key)");
        reply(1, out);
        return;
    }
    // 153: RSA PKCS#1 v1.5 verify (hash kind = n1; public key = a, hash = b, signature = c): 1 or 0
    case 153: {
        rsa_public key(a);
        if(b.n != bear_hash_size(n1) || c.n != key.size()) { reply_none(0); return; }
        bytes_t again(b.n);
        uint32_t ok = br_rsa_i31_pkcs1_vrfy(c.p, c.n, bear_oid(n1), b.n, &key.pk, again.data());
        bool same = ok && b.n == again.size() && memcmp(again.data(), b.p, b.n) == 0;
        reply_none(same ? 1 : 0);
        return;
    }
    // 154: RSA-PSS sign (hash kind = n1, salt length = n2; key = a, hash = b, random seed = c): the signature
    case 154: {
        rsa_private key(a);
        if(b.n != bear_hash_size(n1)) fail("the hash to sign is not as long as the hash function says");
        if(n2 < 0 || n2 > 1024) fail("the PSS salt length is 0 to 1024");
        drbg rng(c);
        bytes_t out((key.sk.n_bitlen + 7) / 8);
        if(!br_rsa_i31_pss_sign(rng.rng(), bear_hash(n1), bear_hash(n1), b.p, (size_t) n2, &key.sk, out.data()))
            fail("the signing failed (the key is too small for this hash and salt)");
        uint32_t ok = br_rsa_i31_pss_vrfy(out.data(), out.size(), bear_hash(n1), bear_hash(n1), b.p, (size_t) n2, &key.pk);
        if(!ok) fail("the signing failed (the key is not a consistent RSA key)");
        wipe(&rng, sizeof rng);
        reply(1, out);
        return;
    }
    // 155: RSA-PSS verify (hash kind = n1, salt length = n2; public key = a, hash = b, signature = c): 1 or 0
    case 155: {
        rsa_public key(a);
        if(b.n != bear_hash_size(n1) || c.n != key.size() || n2 < 0 || n2 > 1024) { reply_none(0); return; }
        uint32_t ok = br_rsa_i31_pss_vrfy(c.p, c.n, bear_hash(n1), bear_hash(n1), b.p, (size_t) n2, &key.pk);
        reply_none(ok ? 1 : 0);
        return;
    }
    // 156: RSA-OAEP encrypt (hash kind = n1; public key = a, message = b, label = c, random seed = d)
    case 156: {
        rsa_public key(a);
        drbg rng(d);
        bytes_t out(key.size());
        size_t len = br_rsa_i31_oaep_encrypt(rng.rng(), bear_hash(n1), c.p, c.n, &key.pk, out.data(), out.size(), b.p, b.n);
        wipe(&rng, sizeof rng);
        if(len == 0) fail("the message is too long for this key and hash");
        out.resize(len);
        reply(1, out);
        return;
    }
    // 157: RSA-OAEP decrypt (hash kind = n1; key = a, ciphertext = b, label = c): the message, or -1
    case 157: {
        rsa_private key(a);
        size_t k = (key.sk.n_bitlen + 7) / 8;
        if(b.n != k) { reply_none(-1); return; }
        bytes_t work(b.p, b.p + b.n);
        size_t len = work.size();
        uint32_t ok = br_rsa_i31_oaep_decrypt(bear_hash(n1), c.p, c.n, &key.sk, work.data(), &len);
        if(!ok) { wipe(work.data(), work.size()); reply_none(-1); return; }
        work.resize(len);
        reply(1, work);
        return;
    }
    }
    registers[EBX].i = -1;
    push_made(nullptr, 0);
}
