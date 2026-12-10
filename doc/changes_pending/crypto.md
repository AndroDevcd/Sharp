# Pending changes: cryptography (area "crypto", std.crypto)

Written by the crypto agent. Nothing in a shared file was edited: the door is its own file (`stdlib/platform/kernel/native/door_crypto.sharp`),
the native code is the area file `runtime/interrupts/native/area_crypto.cpp` (which 100 to 199), the vendored libraries are in
`runtime/third_party/{bearssl,monocypher,tiny_sha3,crypt_blowfish}/`.

NOTE for whoever merges: **BearSSL is vendored once, in `runtime/third_party/bearssl/`, for two areas** - this one (the closure of what area_crypto.cpp
calls: SHA-1/2, HMAC, HMAC-DRBG, AES ct64 + GCM / CTR / CBC, EC P-256 m31 / prime i31, ECDSA i31 raw, RSA i31 including `rsa_i31_keygen*`, `rsa_i31_pss_*`,
`rsa_i31_oaep_*`, `rsa_pss_sig_pad`, `rsa_oaep_pad`, `rsa_pkcs1_sig_*`, the i31 big integer files, the codec files) and the TLS area (the closure of what
area_tls.cpp calls). Both took commit 7bea48e5 and the files are byte for byte upstream's, so the folder holds the union; the TLS agent's `VERSION.txt` is
the one in it now. **If the TLS area ever prunes the folder to its own needs, the crypto area breaks**: the files this area needs are the closure of the
`br_*` functions named in `runtime/interrupts/native/area_crypto.cpp`. One licence block for BearSSL is enough for the file below.

## (a) Lines for doc/CHANGELIST.md, "Current development"

"Virtual machine":

```
        * The native library has a CRYPTO AREA (numbers 100 to 199 of the `native_library` interrupt, `runtime/interrupts/native/area_crypto.cpp`):
          SHA-224/384/512, SHA-512/224 and /256, SHA-3, SHAKE and BLAKE2 as running hashes, HMAC and PBKDF2 with any SHA-2, AES-GCM, AES-CTR,
          AES-CBC, ChaCha20-Poly1305 and XChaCha20-Poly1305, X25519, Ed25519, ECDSA and ECDH on P-256, P-384 and P-521, RSA (PKCS#1 v1.5, PSS,
          OAEP, key generation), Argon2, bcrypt and scrypt. The cores are BearSSL, Monocypher, tiny_sha3 and crypt_blowfish (all
          permissive; `runtime/third_party`), built whole as published; they take the same time whatever the secrets are.
```

"Standard library":

```
        * std.crypto grows what Go's crypto packages give a server (manual: doc/CRYPTO.md). More hashes in the style of `sha256`: `sha224 sha384
          sha512 sha512_224 sha512_256 sha3_224 sha3_256 sha3_384 sha3_512 shake128 shake256 blake2b blake2s`. `mac` (HMAC with any SHA-2), `hkdf`
          (RFC 5869) and `pbkdf2_hmac` (any SHA, in the VM). AUTHENTICATED ENCRYPTION: `aead.xchacha20_poly1305(key)` (the default),
          `aead.chacha20_poly1305(key)` and `aead.aes_gcm(key)`; `seal` / `open` choose and carry a random nonce, bind associated data, and give
          the plaintext only when the tag is right (`authentication_exception`; `try_open`, `is_authentic`); `seal_with` / `open_with` take a
          nonce you manage, with its size checked. `aes_ctr` and `aes_cbc` (PKCS#7) for formats that need them, documented as legacy.
          KEYS: `x25519_private_key`, `ed25519_private_key`, `ec_private_key` (P-256, P-384, P-521: ECDSA with RFC 6979 deterministic nonces, raw
          or DER signatures, ECDH), `rsa_private_key` (PKCS#1 v1.5, PSS, OAEP, key generation of 1024 to 8192 bits) and their public classes;
          the interfaces `public_key`, `private_key`, `signer`, `verifier`; PEM and DER of PKCS#8, SPKI, PKCS#1 and SEC1 (read strictly,
          written as OpenSSL writes them); `keys.public_key_from_pem / private_key_from_pem` read any kind; `der`, `der_reader` and `pem` are
          public for certificate code. PASSWORDS: `password.hash` (argon2id, 64 MiB, 3 passes) / `verify` / `needs_rehash` / `derive`, reading
          argon2, bcrypt and scrypt texts made elsewhere; `argon2`, `bcrypt` and `scrypt` themselves. A wrong signature is `false`, never an
          exception. The new parts need the VM's crypto area and throw a `crypto_exception` without it.
```

## (b) The licence blocks for doc/THIRD_PARTY_LICENSES.txt

Add to the overview table of that file:

```
  BearSSL              the VM (runtime/third_party/bearssl): SHA-2, AES, GCM, ECDSA, RSA, TLS   MIT
  Monocypher           the VM (runtime/third_party/monocypher): ChaCha20-Poly1305, Ed25519, X25519, BLAKE2b, Argon2   BSD-2-Clause (or CC0; we take the BSD-2-Clause)
  tiny_sha3            the VM (runtime/third_party/tiny_sha3): SHA-3, SHAKE                    MIT
  crypt_blowfish       the VM (runtime/third_party/crypt_blowfish): bcrypt                      Public domain (with a permissive fallback licence)
```

and the texts, each under its name:

### BearSSL 0.6 (commit 7bea48e5e850ab4cafbe68d3765cdaba13a86d6f) - https://www.bearssl.org/ - MIT

```
Copyright (c) 2016 Thomas Pornin <pornin@bolet.org>

Permission is hereby granted, free of charge, to any person obtaining 
a copy of this software and associated documentation files (the
"Software"), to deal in the Software without restriction, including
without limitation the rights to use, copy, modify, merge, publish,
distribute, sublicense, and/or sell copies of the Software, and to
permit persons to whom the Software is furnished to do so, subject to
the following conditions:

The above copyright notice and this permission notice shall be 
included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, 
EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND 
NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS
BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN
ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN
CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### Monocypher 4.0.3 and later (commit cb85237e5c149221c2c527ac22d4b6ca523b80d6) - https://monocypher.org/ - BSD-2-Clause or CC0 (the BSD-2-Clause is used)

The file `runtime/third_party/monocypher/LICENSE` holds both licences; the whole file:

```
Monocypher as a whole is dual-licensed.  Choose whichever licence you
want from the two licences listed below.

The first licence is a regular 2-clause BSD licence.  The second licence
is the CC-0 from Creative Commons. It is intended to release Monocypher
to the public domain.  The BSD licence serves as a fallback option.

See the individual files for specific information about who contributed
to what file during which years.  See below for special notes.

Licence 1 (2-clause BSD)
------------------------

Copyright (c) 2017-2023, Loup Vaillant
Copyright (c) 2017-2019, Michael Savage
Copyright (c) 2017-2023, Fabio Scotoni
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the
   distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.


Licence 2 (CC-0)
----------------

> CREATIVE COMMONS CORPORATION IS NOT A LAW FIRM AND DOES NOT PROVIDE
> LEGAL SERVICES. DISTRIBUTION OF THIS DOCUMENT DOES NOT CREATE AN
> ATTORNEY-CLIENT RELATIONSHIP. CREATIVE COMMONS PROVIDES THIS
> INFORMATION ON AN "AS-IS" BASIS. CREATIVE COMMONS MAKES NO WARRANTIES
> REGARDING THE USE OF THIS DOCUMENT OR THE INFORMATION OR WORKS
> PROVIDED HEREUNDER, AND DISCLAIMS LIABILITY FOR DAMAGES RESULTING FROM
> THE USE OF THIS DOCUMENT OR THE INFORMATION OR WORKS PROVIDED
> HEREUNDER.

### Statement of Purpose

The laws of most jurisdictions throughout the world automatically confer
exclusive Copyright and Related Rights (defined below) upon the creator
and subsequent owner(s) (each and all, an "owner") of an original work
of authorship and/or a database (each, a "Work").

Certain owners wish to permanently relinquish those rights to a Work for
the purpose of contributing to a commons of creative, cultural and
scientific works ("Commons") that the public can reliably and without
fear of later claims of infringement build upon, modify, incorporate in
other works, reuse and redistribute as freely as possible in any form
whatsoever and for any purposes, including without limitation commercial
purposes. These owners may contribute to the Commons to promote the
ideal of a free culture and the further production of creative, cultural
and scientific works, or to gain reputation or greater distribution for
their Work in part through the use and efforts of others.

For these and/or other purposes and motivations, and without any
expectation of additional consideration or compensation, the person
associating CC0 with a Work (the "Affirmer"), to the extent that he or
she is an owner of Copyright and Related Rights in the Work, voluntarily
elects to apply CC0 to the Work and publicly distribute the Work under
its terms, with knowledge of his or her Copyright and Related Rights in
the Work and the meaning and intended legal effect of CC0 on those
rights.

1. **Copyright and Related Rights.** A Work made available under CC0 may
   be protected by copyright and related or neighboring rights
   ("Copyright and Related Rights"). Copyright and Related Rights
   include, but are not limited to, the following:

   - the right to reproduce, adapt, distribute, perform, display,
     communicate, and translate a Work;
   - moral rights retained by the original author(s) and/or
     performer(s); publicity and privacy rights pertaining to a person's
     image or likeness depicted in a Work;
   - rights protecting against unfair competition in regards to a Work,
     subject to the limitations in paragraph 4(a), below;
   - rights protecting the extraction, dissemination, use and reuse of
     data in a Work;
   - database rights (such as those arising under Directive 96/9/EC of
     the European Parliament and of the Council of 11 March 1996 on the
     legal protection of databases, and under any national
     implementation thereof, including any amended or successor version
     of such directive); and
   - other similar, equivalent or corresponding rights throughout the
     world based on applicable law or treaty, and any national
     implementations thereof.

2. **Waiver.** To the greatest extent permitted by, but not in
   contravention of, applicable law, Affirmer hereby overtly, fully,
   permanently, irrevocably and unconditionally waives, abandons, and
   surrenders all of Affirmer's Copyright and Related Rights and
   associated claims and causes of action, whether now known or unknown
   (including existing as well as future claims and causes of action),
   in the Work (i) in all territories worldwide, (ii) for the maximum
   duration provided by applicable law or treaty (including future time
   extensions), (iii) in any current or future medium and for any number
   of copies, and (iv) for any purpose whatsoever, including without
   limitation commercial, advertising or promotional purposes (the
   "Waiver"). Affirmer makes the Waiver for the benefit of each member
   of the public at large and to the detriment of Affirmer's heirs and
   successors, fully intending that such Waiver shall not be subject to
   revocation, rescission, cancellation, termination, or any other legal
   or equitable action to disrupt the quiet enjoyment of the Work by the
   public as contemplated by Affirmer's express Statement of Purpose.

3. **Public License Fallback.** Should any part of the Waiver for any
   reason be judged legally invalid or ineffective under applicable law,
   then the Waiver shall be preserved to the maximum extent permitted
   taking into account Affirmer's express Statement of Purpose. In
   addition, to the extent the Waiver is so judged Affirmer hereby
   grants to each affected person a royalty-free, non transferable, non
   sublicensable, non exclusive, irrevocable and unconditional license
   to exercise Affirmer's Copyright and Related Rights in the Work (i)
   in all territories worldwide, (ii) for the maximum duration provided
   by applicable law or treaty (including future time extensions), (iii)
   in any current or future medium and for any number of copies, and
   (iv) for any purpose whatsoever, including without limitation
   commercial, advertising or promotional purposes (the "License"). The
   License shall be deemed effective as of the date CC0 was applied by
   Affirmer to the Work. Should any part of the License for any reason
   be judged legally invalid or ineffective under applicable law, such
   partial invalidity or ineffectiveness shall not invalidate the
   remainder of the License, and in such case Affirmer hereby affirms
   that he or she will not (i) exercise any of his or her remaining
   Copyright and Related Rights in the Work or (ii) assert any
   associated claims and causes of action with respect to the Work, in
   either case contrary to Affirmer's express Statement of Purpose.

4. **Limitations and Disclaimers.**

   - No trademark or patent rights held by Affirmer are waived,
     abandoned, surrendered, licensed or otherwise affected by this
     document.
   - Affirmer offers the Work as-is and makes no representations or
     warranties of any kind concerning the Work, express, implied,
     statutory or otherwise, including without limitation warranties of
     title, merchantability, fitness for a particular purpose, non
     infringement, or the absence of latent or other defects, accuracy,
     or the present or absence of errors, whether or not discoverable,
     all to the greatest extent permissible under applicable law.
   - Affirmer disclaims responsibility for clearing rights of other
     persons that may apply to the Work or any use thereof, including
     without limitation any person's Copyright and Related Rights in the
     Work. Further, Affirmer disclaims responsibility for obtaining any
     necessary consents, permissions or other rights required for any
     use of the Work.
   - Affirmer understands and acknowledges that Creative Commons is not
     a party to this document and has no duty or obligation with respect
     to this CC0 or use of the Work.

Special notes
-------------

The files in `tests/externals/` were placed in the public domain by
their respective authors.  See the `AUTHORS.md` files in each directory.
```

### tiny_sha3 (commit dcbb3192047c2a721f5f851db591871d428036a9) - https://github.com/mjosaarinen/tiny_sha3 - MIT

```
The MIT License (MIT)

Copyright (c) 2015 Markku-Juhani O. Saarinen

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### crypt_blowfish 1.3 - https://www.openwall.com/crypt/ - public domain, with this fallback licence (the header of crypt_blowfish.c)

```
The crypt_blowfish homepage is:

	http://www.openwall.com/crypt/

This code comes from John the Ripper password cracker, with reentrant
and crypt(3) interfaces added, but optimizations specific to password
cracking removed.

Written by Solar Designer <solar at openwall.com> in 1998-2014.
No copyright is claimed, and the software is hereby placed in the public
domain.  In case this attempt to disclaim copyright and place the software
in the public domain is deemed null and void, then the software is
Copyright (c) 1998-2014 Solar Designer and it is hereby released to the
general public under the following terms:

Redistribution and use in source and binary forms, with or without
modification, are permitted.

There's ABSOLUTELY NO WARRANTY, express or implied.

It is my intent that you should be able to use this on your system,
as part of a software package, or anywhere else to improve security,
ensure compatibility, or for any other purpose.  I would appreciate
it if you give credit where it is due and keep your modifications in
the public domain as well, but I don't require that in order to let
you place this code and any modifications you make under a license
of your choice.

This implementation is fully compatible with OpenBSD's bcrypt.c for prefix
"$2b$", originally by Niels Provos <provos at citi.umich.edu>, and it uses
some of his ideas.  The password hashing algorithm was designed by David
Mazieres <dm at lcs.mit.edu>.  For information on the level of
compatibility for bcrypt hash prefixes other than "$2b$", please refer to
the comments in BF_set_key() below and to the included crypt(3) man page.

There's a paper on the algorithm that explains its design decisions:

	http://www.usenix.org/events/usenix99/provos.html

Some of the tricks in BF_ROUND might be inspired by Eric Young's
Blowfish library (I can't be sure if I would think of something if I
hadn't seen his code).
```

## (c) Changes in shared files

None needed. (`doc/CHANGELIST.md` and `doc/THIRD_PARTY_LICENSES.txt` get (a) and (b) above.)

## (d) For the release checklist / the build

* The build picks the new C files up by itself (`runtime/third_party/*/*.c`); nothing in `build-scripts` changes.
* ARM: `crosscheck.py` compiles the area file and all four libraries for x86-64 Linux, ARM64 and ARM32 without errors; the ARM binaries were not run.
* AES-NI / PCLMUL (BearSSL's `aes_x86ni*`, `ghash_pclmul`) are not used: AES-GCM runs at about 120 MiB/s in constant-time software; ChaCha20-Poly1305
  at about 380 MiB/s. The upgrade is a runtime CPU test in `area_crypto.cpp` and the four files; not done.
