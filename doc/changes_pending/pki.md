# Pending changes: certificates and tokens (area "pki", std.pki)

Written by the pki agent. Nothing in a shared file was edited. No native code and no vendored library: everything is Sharp code in `stdlib/std/pki/` on top of
`std.crypto` (the crypto area's keys, signatures and DER reader / writer), so there is no block for `doc/THIRD_PARTY_LICENSES.txt` and nothing for the
"Virtual machine" section.

Dependencies on other areas' work: `std.crypto` (keys, `der`, `der_reader`, `pem_block`, `mac`, `hash_kind`, `secure_random`) - the crypto area of this
batch; `std.data` json and base64, `std.time` clocks, `std.net` `http_engine` / `http_client` / `http_request` / `http_response` (only for the key set
client), `std.io` `fs` / `dir_fs` (trust store files). If the crypto agent renames any of `der_reader.read_any`, `der.element`, `pem_block`, `rsa_public_key.verify_pss`,
`ec_public_key.verify_raw`, `ec_private_key.sign_raw`, `rsa_private_key.from_components` the matching files here need the same change.

## (a) Lines for doc/CHANGELIST.md, "Current development", "Standard library"

```
        * NEW PACKAGE std.pki (manual: doc/PKI.md): certificates, chains and tokens, all in Sharp on std.crypto. PEM files (`pem_codec`: strict and lenient reading,
          bundles, encrypted PEM refused with a message) and ASN.1 values (`asn1`: booleans, signed integers, bit strings with unused bits, every character string
          type, UTCTime and GeneralizedTime; `asn1_tree`: a strict DER tree with a depth limit).
        * std.pki X.509: `x509_certificate` reads certificates strictly (names with RFC 4514 text and RFC 5280 comparison in `x509_name`, validity, RSA / EC / Ed25519
          keys, basicConstraints, keyUsage, extKeyUsage, subjectAltName, key identifiers, authorityInfoAccess, crlDistributionPoints, nameConstraints, signatures with
          RSA PKCS#1 v1.5, RSASSA-PSS, ECDSA and Ed25519; SHA-1 refused unless allowed, MD5 never). `trust_store` loads roots from PEM bundles or files;
          `x509_verifier` builds chains by search (any order, extra and cross-signed certificates) and checks signatures, times, critical extensions, CA flags, key usage,
          path length, extended key usage, name constraints and host names (`x509_hostname`: RFC 6125, subject alternative names only, wildcard rules) and fails with
          a `certificate_exception` whose `reason` is a stable word. `x509_builder` makes self-signed and CA-signed certificates and `x509_request` reads and makes
          PKCS#10 requests (OpenSSL accepts what they make).
        * std.pki tokens: `jwk` / `jwk_set` (JSON Web Keys of RSA, EC P-256/384/521, Ed25519, X25519 and oct; RFC 7638 thumbprints; strict reading), `jws`
          (HS256/384/512, RS256/384/512, PS256/384/512, ES256/384/512, EdDSA), `jwt_verifier` (the verifier is told the algorithms and keys; `none` refused; a public key is never an
          HMAC secret; `jku` / `jwk` / `x5u` ignored; `crit` refused; duplicate members refused; size, depth and key size limits; exp / nbf / iat with leeway, iss, aud,
          sub, typ, required claims, max age), `jwt.sign` / `jwt.claims`, `jwks_client` (fetch, cache, `Cache-Control`, rate limited refresh on an unknown key id, stale use during an outage).
          JWE is not done.
```

## (b) Licence block for doc/THIRD_PARTY_LICENSES.txt

None: no third-party code was added. The test fixtures were generated with OpenSSL and PyJWT (generated data only; their scripts are in `tests/suite/library/pki/`).

## (c) Changes needed in shared files

None.

Possible follow-ups for a merge: add `std.pki` to the list of packages in the website generator if it keeps one by hand (`tools/site` reads the standard library, so it
should pick the package up on its own); the tests `tests/suite/library/pki/` declare two helper modules (`suite.library.pki.fixtures`, `suite.library.pki.jwt_fixtures`) that
hold only constants, which the test files import.
