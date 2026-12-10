# Certificates and tokens (std.pki)

What Go's `crypto/x509`, `encoding/pem` and the JWT libraries give a server, in Sharp: reading, checking and making X.509 certificates,
certificate chains and host names, PEM files, ASN.1 DER, certificate requests, and JSON Web Tokens (JWS, JWT, JWK, JWKS) with the
defences against the well known attacks on them. **All of it is Sharp code** on top of `std.crypto` (doc/CRYPTO.md: the hashes, the RSA,
ECDSA and Ed25519 cores and the DER reader and writer are there); no new native code and no new third-party library.

Everything here is in the module `std.pki` (`import ( std.crypto, std.pki )`); the files are in `stdlib/std/pki/`.

## What is there

| need | classes | file |
|------|---------|------|
| PEM files (strict and lenient, bundles, encrypted refused) | `pem_codec`, `pem_exception` | pem_codec.sharp |
| ASN.1 values: booleans, signed integers, bit strings, every character string type, UTCTime / GeneralizedTime; a tree reader with a depth limit | `asn1`, `asn1_tree`, `asn1_node` | asn1_values.sharp |
| names (distinguished names, RFC 4514 text in and out, RFC 5280 comparison) | `x509_name`, `name_attribute` | x509_name.sharp |
| general names, IP addresses, extensions, signature algorithms | `general_name`, `pki_ip`, `x509_extension`, `x509_signatures` | x509_parts.sharp |
| a certificate: fields, extensions, public key, signature | `x509_certificate` | x509_certificate.sharp |
| trusted roots, chain building and checking, host names, name constraints | `trust_store`, `x509_verifier`, `x509_chain`, `x509_hostname`, `x509_constraints` | x509_verifier.sharp |
| making certificates and certificate requests | `x509_builder`, `x509_request` | x509_builder.sharp |
| JSON keys and key sets | `jwk`, `jwk_set`, `jws_json` | jwk.sharp |
| signed tokens | `jws`, `jws_limits`, `jws_result` | jws.sharp |
| tokens with claims, the key set client | `jwt`, `jwt_verifier`, `jwt_claims`, `jwks_client` | jwt.sharp |
| errors and helpers | `certificate_exception` (a `reason` word), `token_exception` (a `reason` word), `pki_util` | pki_core.sharp |

## How to use it

```sharp
import ( std.crypto, std.pki, std.time, std.io )

// ---- trust: a bundle of roots, the certificates the server sent, the name we connected to
roots := trust_store.from_file(new dir_fs("/etc/ssl/certs"), "ca-certificates.crt");
leaf := x509_certificate.parse_pem(peer_pem);
verifier := new x509_verifier(roots).add_intermediates_pem(peer_chain_pem).hostname("www.example.com");
try {
    chain := verifier.verify(leaf);                  // leaf first, trusted root last
} catch(e: certificate_exception) {
    log(e.reason + ": " + e.get_message());          // "expired", "unknown_authority", "hostname", "name_constraint" ...
}

// ---- a private CA for tests and tools
ca_key := ec_private_key.generate(ec_curve.P256);
now := pki_util.seconds_of(system_clock.instance);
ca := new x509_builder().subject("CN=Dev Root CA,O=My Company,C=US").valid_for_days(now, 3650).ca(0).self_sign(ca_key);
key := ec_private_key.generate(ec_curve.P256);
leaf := new x509_builder().subject("CN=app.dev.test").public_key(key.public_part())
            .dns_name("app.dev.test").ip_address("127.0.0.1").valid_for_days(now, 90).server_certificate().sign(ca, ca_key);

// ---- a certificate request, and the CA's side
request := x509_request.create(key, "CN=app.dev.test", names);
issued := new x509_builder().from_request(request).valid_for_days(now, 30).server_certificate().sign(ca, ca_key);

// ---- tokens
verifier := new jwt_verifier().allow("ES256")                           // the algorithms YOU accept
                .key(jwk.parse(public_key_json))                        // the keys YOU trust (or .keys_from(jwks_client))
                .issuer("https://login.example.com").audience("my-api").leeway(30);
try {
    claims := verifier.verify(bearer_token);                            // signature and claims
    claims.subject();   claims.audience();   claims.text("email", "");
} catch(e: token_exception) { reject(e.reason); }

token := jwt.sign("ES256", jwk.of_private(key).with_kid("k1"), jwt.claims("me", "alice", "my-api", 3600, system_clock.instance));
client := new jwks_client("https://login.example.com/.well-known/jwks.json");     // keeps the set, refreshes on a new kid, rate limited
```

Each class has its rules and limits in the doc block at the top of its file; this manual gives the decisions and the overview.

## Decisions

**PEM and DER**
* `pem_codec` reads leniently by default (the way OpenSSL and Go do: text between blocks, any line length, missing padding) and strictly on request
  (what RFC 7468 says a generator writes: nothing but blocks, 64 character lines). Encrypted PEM (`Proc-Type: 4,ENCRYPTED`, and the label
  `ENCRYPTED PRIVATE KEY`) is refused with a message that says to decrypt the file first; no other header is accepted. At most 10000 blocks per text.
* `std.crypto.pem` and `der_reader` (the crypto agent's) are used for keys; `pem_codec` and `asn1` are the certificate-grade versions. `asn1_tree.parse`
  reads any DER into a tree with a depth limit of 32 and a limit of 100000 nodes, strictly (shortest lengths, no indefinite lengths, no trailing bytes,
  BOOLEAN 00 or FF, NULL empty).
* Times are read in the one form DER allows (`...Z`, seconds, no fractions, a date that exists) and written as UTCTime for 1950 to 2049, else
  GeneralizedTime. All the calendar arithmetic is in `pki_util` (proleptic Gregorian, seconds since 1970 as `_int64`).

**Certificates**
* Strict DER; the signature algorithm inside the certificate must equal the one outside; one extension of each type; no `false` written for a default
  value. Failures are `certificate_exception` with a stable `reason` word.
* Extensions read: basicConstraints, keyUsage, extKeyUsage, subjectAltName, subjectKeyIdentifier, authorityKeyIdentifier, authorityInfoAccess,
  crlDistributionPoints, nameConstraints. The others are kept as bytes. A critical one that is not known makes the verifier refuse.
* The public key is made on first use, so a certificate with a key we cannot read (secp256k1, DSA) still parses.
* **Signature algorithms:** RSA PKCS#1 v1.5 with SHA-224/256/384/512, RSASSA-PSS (hash, MGF1 hash and salt from the parameters; both hashes must be
  the same), ECDSA with SHA-224..512 on P-256/384/521, Ed25519. SHA-1 signatures are refused ("weak_algorithm") unless `allow_sha1(true)`; MD5 never.
* **Chains** are built by search, not along a fixed path: every candidate issuer with the right name (and key identifier when both certificates have one)
  is tried, depth first, trusted roots first. A server that sends its chain in the wrong order, with extra certificates or with a cross-signed intermediate
  works. When no path passes, the exception tells the failure of the most complete path (a check that failed on a path that reached a root beats
  "unknown_authority"). The search stops after 5000 steps.
* **What is checked on every chain:** each signature; time (every certificate, including the root); critical extensions; each issuer is a CA with
  keyCertSign; path length constraints (self-issued certificates do not count); extended key usage of every certificate that has one (SERVER_AUTH by
  default; `usage`, `any_usage`); the leaf's key usage fits the purpose; name constraints of every CA (DNS with the RFC 5280 domain rules, e-mail,
  URI host, IP address and mask, directory names; excluded wins; a wildcard SAN counts as excluded if any name it stands for could be); the host name.
* **Host names** follow RFC 6125 as browsers do: subject alternative names only (the common name is never used), wildcards only as the whole leftmost
  label and with at least two labels after it, exactly one label, no wildcard in IP matching; IP addresses only match iPAddress entries; names with empty
  labels, spaces, NUL or `*` in the host match nothing; IDN hosts must be given in `xn--` form.
* **Not done:** revocation (CRL, OCSP: a revoked certificate verifies), certificate policies (read as "known" and not evaluated), policy mapping and
  constraints, otherName constraints, certificate transparency, certificate chains with encrypted keys, PKCS#7 / PKCS#12 / PKCS#8-encrypted readers.
* The builder makes version 3 certificates and re-reads its own output through the strict reader. RSA keys sign with PKCS#1 v1.5 (SHA-256 by default,
  `hash` changes it) or PSS (`rsa_pss`); P-256/384/521 use ECDSA with SHA-256/384/512; Ed25519. Serial numbers are 16 random bytes with the top bit clear.
  OpenSSL (`openssl verify`, `-verify_hostname`, `-verify_ip`, `req -verify`) accepts everything the builder made, for RSA, RSA-PSS, P-256, P-384 and Ed25519
  (checked once by hand, not in the suite).

**Tokens**
* **The verifier is told what to accept; the token does not choose.** `jwt_verifier.allow("ES256")` is required (without it `verify` throws
  `illegal_state_exception`). `none` is refused in every spelling and cannot be allowed. An algorithm needs a key of its kind and curve: an RSA or EC public
  key is never an HMAC secret (the classic key confusion fails with "algorithm" when HS256 is not allowed and "key" when it is), ES256 needs P-256 and so on.
* `jku`, `jwk` and `x5u` in a token header are ignored: keys come only from what the program gave the verifier. `kid` only selects among those keys and is
  shown sanitised in messages. `crit` and `b64` headers are refused (nothing is understood). A token with a `kid` that is not a text is malformed.
* Duplicate member names, at any depth and also when spelled with escapes, are refused in the header, payload and keys (the JSON parser of std.data
  keeps the last one, which is how two libraries read one token two ways). JSON deeper than 32 levels, a payload that is not an object, a token over
  16 KiB (changeable), padded or non-URL Base64, whitespace, a last character with stray bits: all "malformed".
* HMAC keys shorter than the hash and RSA keys under 2048 bits are refused (RFC 7518), on signing and verifying (`min_rsa_bits` lowers it).
* Claims: `exp` is required unless `allow_no_expiry`; `nbf`, `iat` in the future are refused with `leeway`; `max_age`; `iss`, `aud`, `sub`, `typ`, and
  `require`. A claim of the wrong type is "malformed", never ignored. A verifier without `audience` does not look at `aud`.
* JWK: RSA (public; private with the CRT numbers), EC P-256/384/521, OKP Ed25519 and X25519, oct. Everything is checked when read: Base64url, sizes, point
  on the curve, private number matching the public point (shorter EC coordinates are padded: some libraries drop leading zeros). `use`, `key_ops` and `alg`
  of a key are honoured by the verifier. RFC 7638 thumbprints (SHA-256 or another hash). `jwk_set.parse` skips keys it cannot read (and counts them)
  unless strict.
* `jwks_client`: https only (`allow_insecure` for tests), one fetch at a time, kept for `ttl` seconds (or `Cache-Control: max-age` within bounds), an
  unknown `kid` refreshes at most every `min_refresh` seconds (so tokens with made-up kids cannot make the program hammer the provider), the old set is used for
  `stale_for` seconds when the provider is down, answers over 1 MiB or not 200 or without a readable key are failed fetches. It takes a `clock` and an
  `http_engine`, so tests run without a network.
* **Not done:** JWE (encrypted tokens: a five-part token is refused with a message that says so), JWS JSON serialization, `b64:false`, ES256K, nested tokens,
  replay protection (`jti` tracking is the application's), token revocation, `x5c` / `x5t` chains in keys, DPoP and the other token binding schemes.

## Tests

`tests/suite/library/pki/` - 235 tests in five groups (`suite.library.pki.<file>`), run on the one test command; the two fixture files
(`pki_fixtures.sharp`, `jwt_fixtures.sharp`) are generated by `gen_fixtures.py` (OpenSSL, run in WSL) and `gen_jwt_fixtures.py` (PyJWT and `cryptography`).

* `pem_asn1` (47): PEM round trips at every length 0 to 200, lenient and strict, bundles, headers and encrypted blocks, huge counts; booleans, signed integers,
  bit strings, every string type with its bad characters, both time forms at the century boundaries, leap days and far years; the tree reader's depth limit,
  indefinite and over-long lengths, truncation.
* `x509_parse` (21): a throwaway PKI made with OpenSSL (RSA, EC P-384 / P-256, Ed25519, RSASSA-PSS): names, serial, times, every extension, fingerprints, signatures
  (also flipped and edited certificates), SHA-1 refusal, a flip of every single byte of a certificate, truncation at many lengths.
* `x509_verify` (46): chains and the intermediates in any order; an expired, not yet valid and boundary-second leaf; client-only certificates; key usage;
  critical unknown extension; issuer that is not a CA; no keyCertSign; path length violations (two ways); name constraints (permitted, excluded, wildcard,
  IP); host names and every wildcard rule; trust store loading from PEM, strict and from a file system; depth limit; the clock.
* `x509_build` (35): self-signed roots on every curve, RSA with several hashes and PSS, Ed25519; leaves for CAs with names, key identifiers, client certificates,
  serials, time forms, name constraints and path lengths written by the builder and enforced by the verifier, custom extensions, missing pieces;
  certificate requests (made here, made by OpenSSL, changed, truncated); names from text and escapes; IP address text and bytes.
* `jwt_tokens` (86): the RFC 7515 (A.1 HS256, A.3 ES256), 7519 (unsecured JWT), 7638 (thumbprint) and 8037 (Ed25519 token byte for byte, thumbprint) examples;
  tokens made by PyJWT for all 13 algorithms and our tokens for all 13 (also accepted by PyJWT, checked once by hand); attack tokens (alg none in three
  spellings, key confusion with the PEM, the modulus and the DER as HMAC secret, kid path / SQL / number, jku / jwk / x5u, crit, b64, duplicate members
  escaped and nested, wrong shapes, bad Base64url in every part, wrong part counts, a JWE, huge and deeply nested tokens, 1000 random corruptions);
  claims rules at their boundary seconds with leeway; key reading and every kind of bad key; key sets; the key set client with a fake provider (cache,
  rate limit, stale use, outages, bad answers, https only, Cache-Control, many threads).

What could NOT be tested: a real identity provider or a real browser-facing certificate (no network); certificates with keys from hardware; the behaviour on
ARM and Linux (no native code here, so only the library code runs the same everywhere; not run there); RSA keys over 3072 bits for speed; the
real-world root program bundles (the trust store reading is tested with OpenSSL-made roots and a hand-made bundle).

## Speed

All Sharp code except the signature checks, which are the native cores of std.crypto. Measured on Windows x64, one core, compiled with `-O`, 200 repetitions
(`benchmark` program not kept in the repository):

| | per call |
|---|---|
| parse an RSA 2048 leaf certificate from PEM | 0.17 ms |
| verify a 3 certificate RSA chain with host name (2 RSA signature checks) | 0.23 ms |
| verify a 3 certificate EC chain (a P-384 and a P-256 signature check) | 2.4 ms |
| verify an HS256 token with all claims | 0.02 ms |
| verify an RS256 token (2048 bit key) | 0.12 ms |
| verify an ES256 token | 0.40 ms |

The cost is the signature checks (ECDSA is the slow one: BearSSL's portable code); the DER reading and claims checks in Sharp are small next to them. Nothing
is cached between calls except by the caller (keep the parsed `x509_certificate` and `jwk` objects: they are immutable and shared between threads).

## Where the code is

* `stdlib/std/pki/` - the files in the table above.
* `tests/suite/library/pki/` - the tests, the two fixture files and their generators.
