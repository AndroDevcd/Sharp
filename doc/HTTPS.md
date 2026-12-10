# HTTPS for Sharp servers, and the limits of the HTTP server

A Sharp program can now be an https server by itself, no reverse proxy needed:

```sharp
context := tls_context.from_files("fullchain.pem", "privkey.pem");     // what Let's Encrypt / certbot writes
web := new http_server();
web.GET("/hello") { it.text("hello"); };
web.serve_tls(443, context);                                         // or: web.tls(context); web.serve(443);
```

and a plain TLS server for any protocol of your own:

```sharp
server := new tls_server(8443, context);
line := server.accept();           // a tls_socket; its handshake happens at the first read or write
line.write_text("hello\n");
```

The code is in `stdlib/std/net/` (`tls_server.sharp`, `tls.sharp`, `http/http_tls.sharp`, `http/http_server.sharp`), the cryptography in the library
BearSSL (`runtime/third_party/bearssl`) reached through the VM's native library (`runtime/interrupts/native/area_tls.cpp`, door
`stdlib/platform/kernel/native/door_tls.sharp`).

## The decision: how the server gets its TLS

The client side of Sharp (`tls_socket.connect`) uses the operating system's own TLS: **SChannel** on Windows (`secur32.dll`), **OpenSSL** on Linux
(found with `dlopen`; nothing is installed or shipped by Sharp). That works for a client because the system's store has the trusted roots. A server is
different:

| option | Windows | Linux | new native code | verdict |
|---|---|---|---|---|
| (a) OpenSSL's server API through `extern` calls | OpenSSL is **not** on a Windows machine; the installer would have to ship `libssl`/`libcrypto` DLLs (Apache-2.0, ~5 MB, two more native things to keep patched) | present everywhere | none (pure Sharp) | Linux only: not what was asked |
| (a') SChannel as a server | takes certificates from the Windows certificate store, not from a PEM file; the private key has to be imported through CNG (`NCrypt`, `PFXImportCertStore`, key containers) - a large amount of fragile Win32 code, and Windows only | - | none | rejected |
| (b) a small C library vendored in the VM | works the same | works the same | one area, ~370 lines | **chosen** |

**BearSSL** (MIT, Thomas Pornin) was chosen over the other permissive candidates:

* **Mbed TLS** (Apache-2.0 or GPL-2.0-or-later, dual): TLS 1.3 and a long record, but ~350 KB of code to take with its config system, uses `malloc`
  everywhere, and its X.509/ASN.1 code has had a steady stream of CVEs. Too large for what a server needs here.
* **wolfSSL**: GPL-2.0 / commercial: not allowed.
* **s2n-tls** (Apache-2.0): needs OpenSSL's `libcrypto` underneath: back to option (a).
* **LibreSSL / OpenSSL / BoringSSL**: large, build systems, platform-specific assembly.
* **BearSSL**: C99, no dynamic allocation inside the library (all state lives in structs and buffers that the caller owns), no dependencies, all
  secret-dependent code is constant-time (AES `ct64`, GHASH `ctmul64`, ChaCha20, Poly1305, big integers `i31`/`i62`), small (the part used here is 102 `.c` files,
  ~620 KB of source, a few hundred KB of machine code), made to be read. It compiles unchanged for Windows (MinGW), Linux, ARM32 and ARM64. The
  state machine takes the bytes that arrived and hands back the bytes to send - it touches no socket - so **sockets, waiting, timeouts, the
  choice of the certificate, PEM files, the handshake's turns and the HTTP stay Sharp code**; only the cryptography and the record layer are native.
* Honest cost: BearSSL speaks **TLS 1.2 at most** (no TLS 1.3, which its author has not added) and the last release (0.6) is from 2018, though the
  repository still gets commits (the snapshot used is of 2026-04-06). Every client speaks 1.2. The code is not part of anyone's attack surface
  that OpenSSL's is, and it has no known open vulnerability.

## What is spoken

* TLS 1.2 **only** (a TLS 1.0/1.1 client is refused; a TLS 1.3 client falls back to 1.2 as TLS says it must).
* Cipher suites with forward secrecy and an authenticated cipher only: `ECDHE-{RSA,ECDSA}-WITH-CHACHA20-POLY1305`, `ECDHE-...-AES128-GCM-SHA256`,
  `ECDHE-...-AES256-GCM-SHA384`. No CBC, no 3DES, no RC4, no static RSA key exchange, no compression, no renegotiation.
* Keys: RSA (up to 4096 bits) or ECDSA P-256 / P-384 / P-521, PEM as `PRIVATE KEY` (PKCS#8), `RSA PRIVATE KEY` (PKCS#1) or `EC PRIVATE KEY` (SEC1).
  An encrypted key is refused with a message that says how to decrypt it (`openssl pkey -in key.pem -out plain.pem`). The key is checked against the
  certificate when it is loaded: a key that does not belong to the first certificate is an error at start-up, not a failed handshake at 3 a.m.
* ALPN: `http/1.1` unless `context.protocols("...")` says otherwise (no HTTP/2 inside Sharp).
* Several certificates by host name (SNI):

  ```sharp
  context := tls_context.from_files("example.pem", "example.key");                 // the first one is the default
  context.add_files("shop.example.com, *.shop.example.com", "shop.pem", "shop.key");
  ```

  A name matches exactly (case does not matter), or `*.domain` matches names with exactly one more part. A client that names no host, or an unknown one,
  gets the default. The names are the ones YOU give; the certificate's own list is not read. The first TLS message is read whole and checked
  bounds-first (`tls_hello`) before the choice is made.
* A client that speaks **plain HTTP to the https port** gets a real `400 ... this port speaks https` answer (nginx does the same) instead of a dropped connection.

## Measured (Windows x64, loopback, this machine)

* A whole connection with a handshake, client (SChannel) and server (BearSSL) in one process: **1.8 ms** with an ECDSA P-256 certificate, **2.2 ms** with RSA-2048.
* Bulk: 32 MB from a Sharp server to Sharp's client in 35 ms (about 900 MB/s; BearSSL picks AES-NI and PCLMUL at run time and falls back to constant-time
  portable code on other CPUs).
* Interoperability, checked with the real OpenSSL 3.5 `s_client` verifying the chain against the test CA and the host name: EC and RSA certificates, SNI chooses
  the certificate (`CN=other.test` for `-servername other.test`), ALPN `http/1.1`, a TLS 1.3 client falls back to 1.2, a TLS-1.1-only client and a CBC-only
  client are refused (alert 40), a wrong host name fails verification.

## Limits of the TLS server (honest)

No TLS 1.3; no session resumption (every connection does the whole handshake: about 1 ms of ECDSA or 2 ms of RSA-2048 signing); no client
certificates; no OCSP stapling; no certificate reloading without a restart (make a new `tls_context` and a new server); each open connection
holds about 34 KB of buffers (10 000 idle https connections: about 340 MB); a `tls_socket` made by `accept` is read and written by one
thread at a time (the same is true of the client's `tls_socket`, which keeps scratch buffers per connection). Connections that are not
`http_server`'s - a `tls_server` of your own - have to guard themselves against a client that never speaks: set `socket.set_timeout(...)`
and `context.handshake_wait`, as the HTTP server does.

## Limits of the HTTP server (http and https alike)

`http_server.limits` (class `http_limits`, `http/http_tls.sharp`) together with `idle_wait`, `most_body`, `most_connections` that already existed:

| setting | default | what happens when a client goes over |
|---|---|---|
| `limits.header_wait` | 10000 ms | the request line and headers must be complete this long after the FIRST byte: else 408 and the connection is closed. **This is the slowloris defence**: `idle_wait` alone is a timeout per read, and a client that sends one byte every few seconds never trips it |
| `limits.most_header` | 65536 bytes | the request line + all headers (and any one line): 431 |
| `limits.most_headers` | 500 | more header lines: 400 |
| `limits.body_wait` + `limits.slowest_body` | 30000 ms + size at 1024 bytes/s | a body that takes longer (also per chunk of a chunked body): 408 |
| `most_body` | 16 MB | `Content-Length` or chunks beyond it: 413 |
| `limits.write_wait` | 30000 ms | one write of an answer that the client does not read: the connection is dropped (it bounds each write, not the whole answer) |
| `idle_wait` | 5000 ms | a connection silent between requests is closed (a connection that connected and never spoke is this one's too) |
| `most_connections` | 10000 | the next connection is answered 503 (http) or dropped (https: it cannot be told) |
| `tls_context.handshake_wait` | 10000 ms | a handshake not finished in time: dropped |

Nothing is limited per client address (a firewall or `std.net.api` rate limiting does that). A request is read into memory up to `most_body`.

### Graceful shutdown

```sharp
finished := web.shutdown(5000);      // from another thread (a signal handler, an admin route that returns first)
```

stops accepting (the listener is closed), closes connections that wait for a request at once, lets every request in progress finish and answers it with
`Connection: close`, and after at most 5000 ms ends whatever is left with `stop()`. It returns `true` when all connections ended by themselves.
`stop()` is unchanged (immediate). Not done: draining a clustered server (`processes != 1`) - `shutdown` there acts on the one process it is called in.

### HTTPS helpers

```sharp
https.redirect_server(443).serve(80);      // plain port 80: every request gets a 308 to the same address over https
https.hsts(web, 31536000);                 // Strict-Transport-Security on every answer
```

## Making a test certificate

```sh
openssl req -x509 -newkey ec -pkeyopt ec_paramgen_curve:P-256 -nodes -keyout key.pem -out cert.pem -days 365 \
        -subj "/CN=localhost" -addext "subjectAltName=DNS:localhost,IP:127.0.0.1"
```

Sharp's own client refuses it (it is signed by nobody the system trusts) unless `tls_socket.trust_everyone(true)` is called - for tests only. The suite's
certificates are `tests/suite/library/net/fixtures/` (a throwaway CA, RSA and EC servers and a second RSA one for SNI, valid 100 years, the CA key deleted).

## Where things are

| file | what |
|---|---|
| `stdlib/std/net/tls_server.sharp` | `tls_context`, `tls_pem`, `tls_hello` (the SNI of a ClientHello), `tls_server_connection`, `tls_server` |
| `stdlib/std/net/tls.sharp` | `tls_socket.accept`, `handshake()`, `requested_host()`, `protocol()`, `version()` (the server end behind the same class the client uses, so http_line and everything written against `connection` work unchanged) |
| `stdlib/std/net/http/http_tls.sharp` | `http_limits`, `https` |
| `stdlib/std/net/http/http_server.sharp` | `tls()`, `serve_tls()`, `start_tls()`, `shutdown()`, `limits`, 408/431 answers, `Connection: close` while draining |
| `stdlib/std/net/http/http_client.sharp` | `http_line.set_deadline()`, `set_longest_line()` (a deadline for the WHOLE of what is read) |
| `runtime/interrupts/native/area_tls.cpp` | `which` 401 - 407 of the native library (area `misc`): certificates, sessions, the pump |
| `runtime/third_party/bearssl/` | BearSSL (MIT), `VERSION.txt` says which commit and what was taken |
| `stdlib/platform/kernel/native/door_tls.sharp` | the Sharp side of the door |
| `tests/suite/library/net/https_tls.sharp`, `https_server.sharp`, `https_fixtures.sharp` | 78 tests |

## Found on the way

`tls_socket` (the client) read the server's close_notify record as 31 bytes of data on Windows/SChannel (`SEC_I_CONTEXT_EXPIRED` leaves the record itself
in the data buffer): a client reading until the server closes got 31 bytes of garbage at the end. Fixed in `read_schannel`.
