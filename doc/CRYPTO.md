# Cryptography (std.crypto)

What Go's `crypto/...` and `golang.org/x/crypto` give a server, in Sharp: hashes, message authentication, key derivation,
authenticated encryption, signatures and key agreement on modern curves, RSA, and password hashing - with the API, the keys and
their files (PEM / DER), the nonce handling and the password strings written in Sharp, and the cipher, curve and hash cores in
C libraries inside the VM.

Everything here is in the module `std.crypto` (`import ( std.crypto )`). The older `sha256`, `sha1`, `md5`, `hmac`, `pbkdf2`,
`secure_random` and `crypto.same` (hashes.sharp, hmac.sharp, secure_random.sharp) are unchanged and keep their Sharp code for a VM
without the native library; the new parts need the VM's crypto area and throw a `crypto_exception` that says so without it.

## What is there

| need | classes | files (`stdlib/std/crypto/`) |
|------|---------|------------------------------|
| more hashes | `sha224 sha384 sha512 sha512_224 sha512_256`, `sha3_224/256/384/512`, `shake128 shake256`, `blake2b blake2s` (all with the streaming style of `sha256`) | digests.sharp |
| MAC, key derivation | `mac` (HMAC with any SHA-2), `hkdf` (RFC 5869), `pbkdf2_hmac` (any SHA, native) | kdf.sharp |
| encrypt and authenticate | `aead.xchacha20_poly1305`, `aead.chacha20_poly1305` (RFC 8439), `aead.aes_gcm` (128/192/256) | aead.sharp |
| plain ciphers (legacy, no authentication) | `aes_ctr`, `aes_cbc` (PKCS#7) | aead.sharp |
| key agreement | `x25519_private_key` (RFC 7748), `ec_private_key.agree` (ECDH on P-256, P-384, P-521) | curve25519_keys.sharp, ec_keys.sharp |
| signatures | `ed25519_*` (RFC 8032), ECDSA (`ec_private_key.sign*`, RFC 6979 deterministic), RSA PKCS#1 v1.5 and PSS | |
| public-key encryption | RSA-OAEP (`rsa_public_key.encrypt_oaep`, `rsa_private_key.decrypt_oaep`) | rsa_keys.sharp |
| keys and key files | `public_key`, `private_key`, `verifier`, `signer` (interfaces), `keys` (loaders), `ec_curve`, `ecdsa_signature`; PEM / DER of PKCS#8, SPKI, PKCS#1, SEC1 | keys.sharp, asn1.sharp |
| passwords | `password` (`hash`, `verify`, `needs_rehash`, `derive`), `argon2`, `bcrypt`, `scrypt` | password.sharp |
| helpers | `hash_kind`, `der`, `der_reader`, `pem`, `crypto_exception`, `authentication_exception` | crypto_core.sharp, asn1.sharp |

## How to use it

```sharp
import ( std.crypto )

// hashes: the same style as sha256
sha512.hex("hello");   sha3_256.bytes("hello");   blake2b.keyed("key", "message", 32);   shake256.hex("x", 64);

// encrypt: the default box, a random 24 byte nonce in front of the sealed data
key := aead.generate_key(aead.XCHACHA20_POLY1305);
box := aead.xchacha20_poly1305(key);
sealed := box.seal("the plan".data, "user=42".data);       // nonce + ciphertext + tag
plain := box.open(sealed, "user=42".data);                 // authentication_exception when anything was changed

// sign
key := ed25519_private_key.generate();
sig := key.sign(message);
ok := key.public_part().verify(message, sig);            // false for a wrong signature, never an exception
store(key.to_pem());                                     // PKCS#8 "PRIVATE KEY"
pub := keys.public_key_from_pem(text);                   // RSA, EC P-256/384/521, Ed25519 or X25519: read from the file

// agree on a key
mine := x25519_private_key.generate();
shared := mine.agree(their_public);                      // then:
session := hkdf.sha256(shared, null, "my app v1".data, 32);

// passwords
stored := password.hash(typed);                          // "$argon2id$v=19$m=65536,t=3,p=1$salt$hash"
if(password.verify(typed, stored) && password.needs_rehash(stored)) { stored = password.hash(typed); }
```

Each class and function has its examples, rules and limits in the doc block at the top of its file; this manual gives the decisions
and the overview.

## Decisions

**The API makes the mistakes hard.**
* `aead.seal` / `open` choose the nonce (random, in front of the sealed data) and check its size; `seal_with` / `open_with` take
  one for protocols that fix it and say in their doc what a repeated nonce costs. XChaCha20-Poly1305 (24 byte nonces, never repeating
  at random) is the default; an AES-GCM or ChaCha20 box counts its random-nonce seals and refuses the 2^32'nd.
* The tag is checked inside the VM before any plaintext is given back. `open` throws `authentication_exception` (a `crypto_exception`);
  `try_open` gives `null`, `is_authentic` a bool. (In Sharp an empty array is `null`, so an empty plaintext cannot be told from a
  failure by `try_open`: use `open` or `is_authentic` where empty messages are possible.)
* A wrong signature, a malformed signature and a wrong-sized signature are `false`, never exceptions. Keys that cannot work (wrong size,
  point not on the curve, inconsistent RSA key) throw `crypto_exception` when made or used.
* AES-CTR and AES-CBC are there for formats that need them, marked legacy with their warnings (no authentication, padding oracle,
  counter reuse) in their docs.
* ECDSA is deterministic (RFC 6979, in BearSSL): a failing random generator cannot leak the key. RSA signing checks its own result
  with the public key before returning it (a fault in the CRT computation would give the key away).
* A comparison of secrets is `crypto.same` (constant time), used by `mac.verify`, `password.verify` and the password texts.

**Keys are values.** `rsa_public_key`, `rsa_private_key`, `ec_public_key`, `ec_private_key`, `ed25519_*`, `x25519_*` hold their numbers in
arrays and never change after they are made, so they can be shared between threads. All implement `public_key` or `private_key`
(`algorithm()`, `to_der()`, `to_pem()`, `public_part()`); keys that sign also implement `signer` (`sign`), those that check `verifier`
(`verify`). The default scheme of `sign` / `verify` is RS256 for RSA, ECDSA with the curve's hash for EC (DER signatures), pure Ed25519;
the others have their own names (`sign_pss`, `sign_raw`, `verify_ecdsa`, `verify_pkcs1_digest` ...). **For the JWT / X.509 code that
builds on this:** every signing and verifying function exists in a form that takes the message and one that takes the fingerprint
(`*_digest`), the raw ECDSA form (r || s, as JWT writes it) and the DER form are both there with `ecdsa_signature.to_der / to_raw`,
the public numbers are readable (`n()`, `e()`, `x()`, `y()`, `point()`, `bytes()`), and the DER reader / writer (`der`, `der_reader`)
and `pem` are public for certificates.

**Files.** Public keys: SubjectPublicKeyInfo ("PUBLIC KEY") and PKCS#1 ("RSA PUBLIC KEY"). Private keys: PKCS#8 ("PRIVATE KEY", written
byte for byte as OpenSSL / Python write it for RSA, Ed25519 and X25519), PKCS#1 ("RSA PRIVATE KEY") and SEC1 ("EC PRIVATE KEY"). Reading is
strict DER: shortest lengths, no indefinite lengths, no trailing bytes after a key, minimal integers, points checked to be on the curve.
Not read: encrypted keys (PBES2 / PEM `DEK-Info`), RSA-PSS keys with parameters, other curves (secp256k1, Brainpool), DSA, JWK, SSH formats.

**Passwords.** `password.hash` is argon2id with 64 MiB, 3 passes, 1 lane, 16 byte random salt, 32 byte tag (about 100 ms here; the cost
guide is in the doc of `password`). `verify` reads the algorithm and cost out of the stored text and also accepts bcrypt (`$2a$ $2b$ $2y$`),
argon2 (`$argon2i$ $argon2d$ $argon2id$`) and scrypt (`$scrypt$ln=..,r=..,p=..$salt$hash`, standard Base64 without padding) texts made
elsewhere. bcrypt refuses to *hash* passwords of more than 72 bytes (it would silently ignore the rest) but *verifies* them like everyone
else. Lanes are computed one after another (same result as anywhere, only slower than a threaded implementation).

## Libraries chosen (native cores) - and what was rejected

All permissive, all vendored whole-file as published (no source changed) in `runtime/third_party/<lib>/` with `LICENSE` and
`VERSION.txt`; the area is `runtime/interrupts/native/area_crypto.cpp`, the door `stdlib/platform/kernel/native/door_crypto.sharp`.

| library | what we use it for | licence | size of what is vendored |
|---------|--------------------|---------|--------------------------|
| **BearSSL** (Thomas Pornin) commit 7bea48e5 | SHA-1/224/256/384/512, HMAC, HMAC-DRBG, constant-time AES (ct64) in GCM / CTR / CBC, ECDSA and ECDH (P-256 m31, P-256/384/521 i31), RSA i31 (PKCS#1 v1.5, PSS, OAEP, key generation) | MIT | the files the code needs (about 75 `.c`; the TLS area vendors the same commit in the same folder: one copy serves both) |
| **Monocypher** 4.0.3+ (Loup Vaillant) | ChaCha20-Poly1305 (RFC 8439), XChaCha20-Poly1305, BLAKE2b, X25519, Ed25519 (RFC 8032), Argon2 (d, i, id) | BSD-2-Clause or CC0 (we take BSD-2-Clause) | 2 `.c` files, 3 K lines |
| **tiny_sha3** (Markku-Juhani O. Saarinen) | SHA-3 and SHAKE (Keccak-f[1600]) | MIT | 1 `.c` file, 150 lines |
| **crypt_blowfish** 1.3 (Solar Designer, Openwall) | bcrypt (`$2a$ $2b$ $2x$ $2y$`) | public domain, with a permissive fallback licence | 1 `.c` file |

Written here (small, tested against the RFC vectors and Python's OpenSSL): BLAKE2s (RFC 7693, 60 lines), scrypt (RFC 7914, 80 lines, on
BearSSL's HMAC-SHA-256), the SHA-512/224 and SHA-512/256 starting values (BearSSL has the compression function), the glue.

Why these: one library that does all of it does not exist small and permissive. BearSSL is the best-reviewed constant-time code of its
size (one author, no allocation, no dependencies, portable C99, RSA / EC / AES-GCM that never branch or index on secrets), but it has no
ChaCha20-Poly1305 interface we wanted to expose with XChaCha, no Ed25519 and no password hashing; Monocypher is small enough to read in an
afternoon, audited (Quarkslab 2019) and has exactly those; tiny_sha3 is the shortest correct Keccak; crypt_blowfish is the reference bcrypt
(compatible with OpenBSD's, used by glibc distros for years).

Rejected: **libtomcrypt** (public domain, large and many algorithms, table-based AES not constant time without extra care), **mbedTLS**
(Apache-2.0 option but 10 times the code and its own configuration system), **tiny-AES-c** (not constant time, no GCM), **libsodium** (ISC but
big and wants its own build, and is a dynamic library), **wolfSSL** (GPL), **OpenSSL** (a dynamic library from the system, not vendorable,
Apache-2.0 but versions differ per system), **libgcrypt** (LGPL), **OpenBSD bcrypt.c** (same algorithm, fewer portability fixes than
crypt_blowfish), **Argon2 reference** (CC0 / Apache but two files and threads; Monocypher's version is the same function), **BLAKE3**
(not done: its reference C is large and not needed by any standard here; add when somebody asks).

## Speed

On the Windows x64 build, one core (`prog/bench.sharp` of this work; numbers move with the machine):

| | |
|---|---|
| sha256 (existing class, native blocks) | 2500 MiB/s (SHA-NI) |
| sha512 | 650 MiB/s |
| blake2b | 1800 MiB/s |
| blake2s | 580 MiB/s |
| sha3-256 | 120 MiB/s |
| aes-256-gcm | 123 MiB/s (constant-time software AES; no AES-NI used yet) |
| chacha20-poly1305 | 380 MiB/s |
| aes-128-ctr | 230 MiB/s |
| x25519 | 22800 per second |
| ed25519 sign / verify | 19100 / 13900 per second |
| ecdsa P-256 sign / verify | 4400 / 2500 per second |
| ecdsa P-384 sign / verify | 850 / 480 per second |
| ecdsa P-521 sign / verify | 410 / 220 per second |
| rsa 2048 sign / verify / key generation | 410 / 7900 per second, 130 ms (varies a lot) |
| rsa 3072 sign / key generation | 133 per second, 230 ms (varies) |
| argon2id 64 MiB, 3 passes | 92 ms |
| bcrypt cost 12 | 135 ms |
| scrypt N=32768 r=8 p=1 | 38 ms |
| pbkdf2-hmac-sha256 600000 rounds (native) | 180 ms (the Sharp `pbkdf2.sha256` takes about 4 times as long per round) |

There is no Sharp copy of these to compare with (a cipher in a language with no constant-time guarantee is not offered); the existing Sharp
SHA-256 and PBKDF2 are the point of comparison: the native `pbkdf2_hmac` is about 4 times faster per round.

## Tests

`tests/suite/library/crypto2/` (about 550 tests, each file a group `suite.library.crypto2.<name>`; run through the one test command):

* `hashes` - every hash for every message length 0 to 199 (the padding at every block boundary) against Python's OpenSSL, the NIST
  messages, SHAKE at several output lengths, BLAKE2 sizes and keys, a megabyte in one call, finished-hash misuse.
* `mac_kdf` - RFC 4231 HMAC cases (long keys), RFC 5869 HKDF cases and limits, RFC 6070 PBKDF2 and SHA-512 PBKDF2.
* `aead` - NIST GCM cases, RFC 8439, the XChaCha20 draft vector, 150 more vectors of Python's `cryptography` (AES-128/192/256-GCM,
  ChaCha20-Poly1305, XChaCha20 built from HChaCha20) of every block-boundary length, AES-CTR (NIST SP 800-38A and counters that carry
  out of 32, 64 and 128 bits), AES-CBC with PKCS#7, **every single-byte change of a sealed message refused for every algorithm**,
  truncation at every length, other keys / nonces / associated data, wrong sizes, a megabyte, four threads on one box.
* `curve25519` - RFC 7748 (including the 1000 iterations and the small-order points), RFC 8032, random vectors, **every byte of a
  signature flipped**, the malleable `S + L` signature, key files byte for byte as Python writes them.
* `ec` - RFC 6979 P-256 deterministic signatures, Python's signatures and key files on P-256 / 384 / 521, SEC1 and PKCS#8, ECDH, flipped bytes
  of raw and DER signatures, `r` or `s` of 0 / the group order, trailing bytes, points off the curve, compressed points.
* `rsa` - RSA 1024 / 2048 / 3072: key files byte for byte as Python writes them (PKCS#8, PKCS#1, SPKI, both PEM and DER), **our PKCS#1
  v1.5 signatures equal Python's byte for byte** for SHA-1/224/256/384/512, Python's PSS signatures and OAEP ciphertexts (with labels)
  accepted, damaged signatures and ciphertexts refused, bad moduli and exponents, key generation, inconsistent keys.
* `passwords` - the RFC 9106 vectors for Argon2d / i / id, the reference implementation's encoded hash, the crypt_blowfish bcrypt vectors,
  RFC 7914 scrypt vectors, malformed stored texts of every kind, `password` hash / verify / needs_rehash, threads.
* `formats` - DER writing and reading, PEM, key loaders, hostile input, and a VM without the crypto area.

Outputs of the library were also checked by Python on the other side (one-off program, not in the suite): ECDSA signatures and ECDH secrets
on all three curves, Ed25519 and X25519, RSA 2048 and 4096 keys generated here (PKCS#8, PKCS#1), PKCS#1 / PSS signatures, OAEP with a
label, AES-GCM: all accepted by OpenSSL.

## Limits, honestly

* **Not constant-time in Sharp.** The key classes keep keys in ordinary arrays that the collector does not wipe and that other code can
  read; `==` on arrays is not what to compare secrets with (use `crypto.same`). The native cores are constant-time (BearSSL, Monocypher),
  the Sharp code around them does only public work (lengths, formats), except `aes_cbc.decrypt`'s padding check, which is written without
  early exits but in Sharp.
* AES-GCM uses BearSSL's portable constant-time AES (about 120 MiB/s); the AES-NI / PCLMUL versions of BearSSL are not enabled (they need
  runtime CPU detection and compile options in the build) - the next step if a server must do gigabytes of AES-GCM. ChaCha20-Poly1305
  is faster here and as safe.
* Not done: BLAKE3, Ed448 / X448, secp256k1, Brainpool, DSA, encrypted PKCS#8 / PEM keys, JWK and SSH key formats, streaming (chunked)
  AEAD (a box seals one whole message), AES-SIV / AES-KW, HPKE, post-quantum algorithms, a TLS 1.3 stack (the TLS area is a different
  piece), hardware keys.
* Argon2 lanes run one after the other (no threads): results are identical, time is the sum.
* RSA keys of 1024 bits can be read and used (old data) but nothing under 1024 is accepted; 2048 is the least to generate for new
  systems. RSA key generation takes seconds for 3072 and 4096 bits (BearSSL's portable generator; the time varies with luck).
* The crypto area is built and tested here on Windows x64 only; the four vendored libraries and the area file compile cleanly for Linux
  x86-64, ARM64 and ARM32 (`crosscheck.py`) but the ARM builds were not run.
* An empty array is `null` in Sharp: `try_open` cannot return an empty plaintext as non-null (see Decisions); functions that take an empty
  array accept `null` for it.

## Where the code is

* `stdlib/std/crypto/` - `crypto_core.sharp` (exceptions, `hash_kind`, the way into the native area), `digests.sharp` (generated once from
  a table: one class per hash), `kdf.sharp`, `aead.sharp`, `asn1.sharp`, `keys.sharp`, `rsa_keys.sharp`, `ec_keys.sharp`,
  `curve25519_keys.sharp`, `password.sharp`.
* `stdlib/platform/kernel/native/door_crypto.sharp` - one door function (four arrays, two numbers).
* `runtime/interrupts/native/area_crypto.cpp` - the numbers 100 to 199 of the native library (the list of what each takes and gives is
  written at each case).
* `runtime/third_party/{bearssl,monocypher,tiny_sha3,crypt_blowfish}/`.
* `tests/suite/library/crypto2/`.
