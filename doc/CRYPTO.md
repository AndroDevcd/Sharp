# Cryptography (std.crypto)

What Go's `crypto/...` and `golang.org/x/crypto` give a server, in Sharp: hashes, message authentication, key derivation,
authenticated encryption, signatures and key agreement on modern curves, RSA, and password hashing - with the API, the keys and
their files (PEM / DER), the nonce handling and the password strings written in Sharp, and the cipher, curve and hash cores in
C libraries inside the VM.

Everything here is in the module `std.crypto` (`import ( std.crypto )`). The older `sha256`, `sha1`, `md5`, `hmac`, `pbkdf2`,
`secure_random` and `crypto.same` keep their Sharp code for a VM without the native library; the newer parts need the VM's crypto
area and throw a `crypto_exception` that says so without it.

## What is there

| need | classes |
|------|---------|
| more hashes | `sha224 sha384 sha512 sha512_224 sha512_256`, `sha3_224/256/384/512`, `shake128 shake256`, `blake2b blake2s` (all with the streaming style of `sha256`) |
| MAC, key derivation | `mac` (HMAC with any SHA-2), `hkdf` (RFC 5869), `pbkdf2_hmac` (any SHA, native) |
| encrypt and authenticate | `aead.xchacha20_poly1305`, `aead.chacha20_poly1305` (RFC 8439), `aead.aes_gcm` (128/192/256) |
| plain ciphers (legacy, no authentication) | `aes_ctr`, `aes_cbc` (PKCS#7) |
| key agreement | `x25519_private_key` (RFC 7748), `ec_private_key.agree` (ECDH on P-256, P-384, P-521) |
| signatures | `ed25519_*` (RFC 8032), ECDSA (`ec_private_key.sign*`, RFC 6979 deterministic), RSA PKCS#1 v1.5 and PSS |
| public-key encryption | RSA-OAEP (`rsa_public_key.encrypt_oaep`, `rsa_private_key.decrypt_oaep`) |
| keys and key files | `public_key`, `private_key`, `verifier`, `signer` (interfaces), `keys` (loaders), `ec_curve`, `ecdsa_signature`; PEM / DER of PKCS#8, SPKI, PKCS#1, SEC1 |
| passwords | `password` (`hash`, `verify`, `needs_rehash`, `derive`), `argon2`, `bcrypt`, `scrypt` |
| helpers | `hash_kind`, `der`, `der_reader`, `pem`, `crypto_exception`, `authentication_exception` |

## How to use it

```sharp
import ( std.crypto )

// hashes: the same style as sha256
sha512.hex("hello");   sha3_256.bytes("hello");   blake2b.keyed("key", "message", 32);   shake256.hex("x", 64);

// encrypt: the default box, a random 24 byte nonce in front of the sealed data
secret := aead.generate_key(aead.XCHACHA20_POLY1305);
box := aead.xchacha20_poly1305(secret);
sealed := box.seal("the plan".data, "user=42".data);       // nonce + ciphertext + tag
plain := box.open(sealed, "user=42".data);                 // authentication_exception when anything was changed

// sign
key := ed25519_private_key.generate();
sig := key.sign(message);
ok := key.ed25519_public().verify(message, sig);         // false for a wrong signature, never an exception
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
  at random) is the default; an AES-GCM or ChaCha20 box counts its random-nonce seals and refuses to go on long before a random
  nonce could repeat (use a new key by then).
* The tag is checked inside the VM before any plaintext is given back. `open` throws `authentication_exception` (a `crypto_exception`);
  `try_open` gives `null`, `is_authentic` a bool. (In Sharp an empty array is `null`, so an empty plaintext cannot be told from a
  failure by `try_open`: use `open` or `is_authentic` where empty messages are possible.)
* A wrong signature, a malformed signature and a wrong-sized signature are `false`, never exceptions. Keys that cannot work (wrong size,
  point not on the curve, inconsistent RSA key) throw `crypto_exception` when made or used.
* AES-CTR and AES-CBC are there for formats that need them, marked legacy with their warnings (no authentication, padding oracle,
  counter reuse) in their docs.
* ECDSA is deterministic (RFC 6979): a failing random generator cannot leak the key. RSA signing checks its own result with the
  public key before returning it (a fault in the computation would give the key away).
* A comparison of secrets is `crypto.same` (constant time), used by `mac.verify`, `password.verify` and the password texts.

**Keys are values.** `rsa_public_key`, `rsa_private_key`, `ec_public_key`, `ec_private_key`, `ed25519_*`, `x25519_*` hold their numbers in
arrays and never change after they are made, so they can be shared between threads. All implement `public_key` or `private_key`
(`algorithm()`, `to_der()`, `to_pem()`, `public_part()`); keys that sign also implement `signer` (`sign`), those that check `verifier`
(`verify`). `public_part()` gives the plain `public_key`, which does not verify: to check a signature take the typed half
(`ed25519_public()`, `ec_public()`, `rsa_public()`) or read the key file as its class. The default scheme of `sign` / `verify` is
RS256 for RSA, ECDSA with the curve's hash for EC (DER signatures), pure Ed25519; the others have their own names (`sign_pss`,
`sign_raw`, `verify_ecdsa`, `verify_pkcs1_digest` ...). **For the JWT / X.509 code that builds on this:** every signing and verifying
function exists in a form that takes the message and one that takes the fingerprint (`*_digest`), the raw ECDSA form (r || s, as JWT
writes it) and the DER form are both there with `ecdsa_signature.to_der / to_raw`, the public numbers are readable (`n()`, `e()`, `x()`,
`y()`, `point()`, `bytes()`), and the DER reader / writer (`der`, `der_reader`) and `pem` are public for certificates.

**Files.** Public keys: SubjectPublicKeyInfo ("PUBLIC KEY") and PKCS#1 ("RSA PUBLIC KEY"). Private keys: PKCS#8 ("PRIVATE KEY", written
byte for byte as OpenSSL / Python write it), PKCS#1 ("RSA PRIVATE KEY") and SEC1 ("EC PRIVATE KEY"). Reading is strict DER: shortest
lengths, no indefinite lengths, no trailing bytes after a key, minimal integers, points checked to be on the curve. Not read here:
encrypted keys (PBES2 / PEM `DEK-Info`), RSA-PSS keys with parameters, other curves (secp256k1, Brainpool), DSA, SSH formats; JWK is
read by std.pki (doc/PKI.md).

**Passwords.** `password.hash` is argon2id with a random salt and a memory and time cost meant for a login (a tenth of a second or so;
the settings and the cost guide are in the doc of `password`, and `needs_rehash` tells when a stored text is below them). `verify`
reads the algorithm and cost out of the stored text and also accepts bcrypt (`$2a$ $2b$ $2y$`), argon2 (`$argon2i$ $argon2d$
$argon2id$`) and scrypt (`$scrypt$ln=..,r=..,p=..$salt$hash`) texts made elsewhere. bcrypt refuses to *hash* passwords of more than
72 bytes (it would silently ignore the rest) but *verifies* them like everyone else. Argon2 lanes are computed one after another
(same result as anywhere, only slower than a threaded implementation).

## Libraries chosen (native cores) - and what was rejected

All permissive, all vendored whole-file as published (no source changed) in `runtime/third_party/<lib>/`, each with its `LICENSE` and
a `VERSION.txt` that says what was taken.

| library | what we use it for | licence |
|---------|--------------------|---------|
| **BearSSL** (Thomas Pornin) | SHA-1/2, HMAC, HMAC-DRBG, constant-time AES in GCM / CTR / CBC, ECDSA and ECDH on the NIST curves, RSA (PKCS#1 v1.5, PSS, OAEP, key generation). One copy serves both this area and the TLS server (doc/HTTPS.md) | MIT |
| **Monocypher** (Loup Vaillant) | ChaCha20-Poly1305 (RFC 8439), XChaCha20-Poly1305, BLAKE2b, X25519, Ed25519 (RFC 8032), Argon2 (d, i, id) | BSD-2-Clause or CC0 (we take BSD-2-Clause) |
| **tiny_sha3** (Markku-Juhani O. Saarinen) | SHA-3 and SHAKE | MIT |
| **crypt_blowfish** (Solar Designer, Openwall) | bcrypt | public domain, with a permissive fallback licence |

Written here (small, tested against the RFC vectors and Python's OpenSSL): BLAKE2s (RFC 7693), scrypt (RFC 7914, on BearSSL's
HMAC-SHA-256), the SHA-512/224 and SHA-512/256 starting values, the glue.

Why these: one library that does all of it does not exist small and permissive. BearSSL is the best-reviewed constant-time code of its
size (no allocation, no dependencies, portable C, RSA / EC / AES-GCM that never branch or index on secrets), but it has no
XChaCha20-Poly1305, no Ed25519 and no password hashing; Monocypher is small enough to read in an afternoon, audited, and has exactly
those; tiny_sha3 is the shortest correct Keccak; crypt_blowfish is the reference bcrypt (compatible with OpenBSD's).

Rejected: **libtomcrypt** (large, table-based AES not constant time without extra care), **mbedTLS** (many times the code and its own
configuration system), **tiny-AES-c** (not constant time, no GCM), **libsodium** (big, wants its own build, a dynamic library),
**wolfSSL** (GPL), **OpenSSL** (a dynamic library from the system, not vendorable, versions differ per system), **libgcrypt** (LGPL),
**OpenBSD bcrypt.c** (same algorithm, fewer portability fixes than crypt_blowfish), **Argon2 reference** (more files and threads;
Monocypher's version is the same function), **BLAKE3** (not done: not needed by any standard here; add when somebody asks).

## Speed

The native cores do the work, so hashing and encryption run at the speed of portable C: hashes and ChaCha20-Poly1305 are fast,
AES-GCM is slower (constant-time software AES, see below), and the native `pbkdf2_hmac` is several times faster than the Sharp
`pbkdf2.sha256`. The password functions are slow on purpose. There is no Sharp copy of the ciphers to compare with (a cipher in a
language with no constant-time guarantee is not offered).

## Tests

The tests are in `tests/suite/library/crypto2/`, run through the one test command. They check every hash at every block boundary
against Python's OpenSSL, the RFC and NIST vectors of each algorithm, vectors of Python's `cryptography`, every single-byte change of a
sealed message and of a signature refused, key files byte for byte as Python writes them, damaged and hostile key files, malformed
password texts, and several threads on one box.

## Limits, honestly

* **Not constant-time in Sharp.** The key classes keep keys in ordinary arrays that the collector does not wipe and that other code can
  read; `==` on arrays is not what to compare secrets with (use `crypto.same`). The native cores are constant-time, the Sharp code
  around them does only public work (lengths, formats), except `aes_cbc.decrypt`'s padding check, which is written without early
  exits but in Sharp.
* AES-GCM here uses BearSSL's portable constant-time AES; the AES-NI / PCLMUL versions are not used by this area (the TLS server does
  pick them where the processor has them). ChaCha20-Poly1305 is faster here and as safe.
* Not done: BLAKE3, Ed448 / X448, secp256k1, Brainpool, DSA, encrypted PKCS#8 / PEM keys, SSH key formats, streaming (chunked) AEAD
  (a box seals one whole message), AES-SIV / AES-KW, HPKE, post-quantum algorithms, hardware keys.
* RSA keys of 1024 bits can be read and used (old data) but nothing under 1024 is accepted; 2048 is the least to generate for new
  systems. RSA key generation takes seconds for 3072 and 4096 bits (the time varies with luck).
* The crypto area is built and tested on Windows x64 and Linux x86-64; the ARM builds compile but were not run.
* An empty array is `null` in Sharp: `try_open` cannot return an empty plaintext as non-null (see Decisions); functions that take an
  empty array accept `null` for it.

## Where the code is

The module `std.crypto` (`stdlib/std/crypto/`); the native cores in `runtime/third_party/`.
