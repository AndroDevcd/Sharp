//
// SHA-256, SHA-1 and MD5: one block of 64 bytes stirred into the state, many blocks at a time
// (sharp_native.h). The recipes are the standards' (FIPS 180-4, RFC 1321), written the plain way;
// SHA-256 also with the processor's own SHA instructions, used when the processor has them.
//
#include "sharp_native.h"
#include <cstring>

#if (defined(__x86_64__) || defined(_M_X64)) && (defined(__GNUC__) || defined(__clang__))
#define SN_SHA_INSTRUCTIONS 1
#include <immintrin.h>
#include <cpuid.h>
#else
#define SN_SHA_INSTRUCTIONS 0
#endif

static inline uint32_t rotl(uint32_t x, int n) { return (x << n) | (x >> (32 - n)); }
static inline uint32_t rotr(uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
static inline uint32_t big_end(const uint8_t *p) {
    return ((uint32_t) p[0] << 24) | ((uint32_t) p[1] << 16) | ((uint32_t) p[2] << 8) | (uint32_t) p[3];
}
static inline uint32_t little_end(const uint8_t *p) {
    return ((uint32_t) p[3] << 24) | ((uint32_t) p[2] << 16) | ((uint32_t) p[1] << 8) | (uint32_t) p[0];
}

// ---------------------------------------------------------------------------------- SHA-256

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

static void sha256_plain(uint32_t s[8], const uint8_t *data, size_t blocks) {
    uint32_t w[64];
    for(; blocks > 0; blocks--, data += 64) {
        for(int i = 0; i < 16; i++) w[i] = big_end(data + 4 * i);
        for(int i = 16; i < 64; i++) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
        for(int i = 0; i < 64; i++) {
            uint32_t t1 = h + (rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
            uint32_t t2 = (rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
            h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e; s[5] += f; s[6] += g; s[7] += h;
    }
}

#if SN_SHA_INSTRUCTIONS
// With the processor's SHA instructions: four rounds at a time, the state kept as two halves in
// the order the instructions want (Intel, "Intel SHA Extensions", 2013).
__attribute__((target("sha,sse4.1,ssse3")))
static void sha256_with_instructions(uint32_t s[8], const uint8_t *data, size_t blocks) {
    const __m128i swap = _mm_set_epi64x(0x0c0d0e0f08090a0bULL, 0x0405060700010203ULL);
    __m128i tmp = _mm_loadu_si128((const __m128i*) &s[0]);
    __m128i state1 = _mm_loadu_si128((const __m128i*) &s[4]);
    tmp = _mm_shuffle_epi32(tmp, 0xB1);
    state1 = _mm_shuffle_epi32(state1, 0x1B);
    __m128i state0 = _mm_alignr_epi8(tmp, state1, 8);
    state1 = _mm_blend_epi16(state1, tmp, 0xF0);

    for(; blocks > 0; blocks--, data += 64) {
        const __m128i save0 = state0, save1 = state1;
        __m128i m[4];
        for(int i = 0; i < 4; i++)
            m[i] = _mm_shuffle_epi8(_mm_loadu_si128((const __m128i*) (data + 16 * i)), swap);
        for(int r = 0; r < 16; r++) {
            if(r >= 4) {
                // the next four words of the message schedule, from the sixteen before them
                __m128i x = _mm_sha256msg1_epu32(m[r & 3], m[(r + 1) & 3]);
                x = _mm_add_epi32(x, _mm_alignr_epi8(m[(r + 3) & 3], m[(r + 2) & 3], 4));
                m[r & 3] = _mm_sha256msg2_epu32(x, m[(r + 3) & 3]);
            }
            __m128i with_constants = _mm_add_epi32(m[r & 3], _mm_loadu_si128((const __m128i*) &K256[4 * r]));
            state1 = _mm_sha256rnds2_epu32(state1, state0, with_constants);
            with_constants = _mm_shuffle_epi32(with_constants, 0x0E);
            state0 = _mm_sha256rnds2_epu32(state0, state1, with_constants);
        }
        state0 = _mm_add_epi32(state0, save0);
        state1 = _mm_add_epi32(state1, save1);
    }

    tmp = _mm_shuffle_epi32(state0, 0x1B);
    state1 = _mm_shuffle_epi32(state1, 0xB1);
    state0 = _mm_blend_epi16(tmp, state1, 0xF0);
    state1 = _mm_alignr_epi8(state1, tmp, 8);
    _mm_storeu_si128((__m128i*) &s[0], state0);
    _mm_storeu_si128((__m128i*) &s[4], state1);
}

/** does this processor have the SHA instructions (and the SSE ones the code above uses)? */
static bool has_sha_instructions() {
    static const bool has = [] {
        unsigned a = 0, b = 0, c = 0, d = 0;
        if(!__get_cpuid(1, &a, &b, &c, &d)) return false;
        const bool sse = (c & (1u << 9)) != 0 && (c & (1u << 19)) != 0;       // SSSE3, SSE4.1
        if(!__get_cpuid_count(7, 0, &a, &b, &c, &d)) return false;
        return sse && (b & (1u << 29)) != 0;                                  // SHA
    }();
    return has;
}
#endif

void sn_sha256_blocks(int64_t *state, const uint8_t *data, size_t blocks) {
    uint32_t s[8];
    for(int i = 0; i < 8; i++) s[i] = (uint32_t) state[i];
#if SN_SHA_INSTRUCTIONS
    if(has_sha_instructions()) sha256_with_instructions(s, data, blocks);
    else
#endif
    sha256_plain(s, data, blocks);
    for(int i = 0; i < 8; i++) state[i] = (int64_t) s[i];
}

// ---------------------------------------------------------------------------------- SHA-1

void sn_sha1_blocks(int64_t *state, const uint8_t *data, size_t blocks) {
    uint32_t s[5], w[80];
    for(int i = 0; i < 5; i++) s[i] = (uint32_t) state[i];
    for(; blocks > 0; blocks--, data += 64) {
        for(int i = 0; i < 16; i++) w[i] = big_end(data + 4 * i);
        for(int i = 16; i < 80; i++) w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4];
        for(int i = 0; i < 80; i++) {
            uint32_t f, k;
            if(i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if(i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if(i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t t = rotl(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rotl(b, 30); b = a; a = t;
        }
        s[0] += a; s[1] += b; s[2] += c; s[3] += d; s[4] += e;
    }
    for(int i = 0; i < 5; i++) state[i] = (int64_t) s[i];
}

// ---------------------------------------------------------------------------------- MD5

static const uint32_t K5[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
};
static const int TURNS5[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21
};

void sn_md5_blocks(int64_t *state, const uint8_t *data, size_t blocks) {
    uint32_t s[4], w[16];
    for(int i = 0; i < 4; i++) s[i] = (uint32_t) state[i];
    for(; blocks > 0; blocks--, data += 64) {
        for(int i = 0; i < 16; i++) w[i] = little_end(data + 4 * i);
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3];
        for(int i = 0; i < 64; i++) {
            uint32_t f;
            int g;
            if(i < 16) { f = (b & c) | (~b & d); g = i; }
            else if(i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
            else if(i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
            else { f = c ^ (b | ~d); g = (7 * i) & 15; }
            uint32_t t = d;
            d = c; c = b;
            b = b + rotl(a + f + K5[i] + w[g], TURNS5[i]);
            a = t;
        }
        s[0] += a; s[1] += b; s[2] += c; s[3] += d;
    }
    for(int i = 0; i < 4; i++) state[i] = (int64_t) s[i];
}
