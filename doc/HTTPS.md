# HTTPS for Sharp servers, and the limits of the HTTP server

A Sharp program can be an https server by itself, no reverse proxy needed:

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

`tls_context.from_text(chain_pem, key_pem)` takes the PEM texts instead of file names. The code is in the module `std.net`; the
cryptography is the library BearSSL inside the VM.

## The decision: how the server gets its TLS

The client side of Sharp (`tls_socket.connect`) uses the operating system's own TLS: **SChannel** on Windows, **OpenSSL** on Linux
(found at run time; nothing is installed or shipped by Sharp). That works for a client because the system's store has the trusted roots.
A server is different:

| option | Windows | Linux | verdict |
|---|---|---|---|
| (a) OpenSSL's server API through `extern` calls | OpenSSL is **not** on a Windows machine; the installer would have to ship and patch its DLLs | present everywhere | Linux only: not what was asked |
| (a') SChannel as a server | takes certificates from the Windows certificate store, not from a PEM file; the key has to be imported through a large amount of fragile Win32 code | - | rejected |
| (b) a small C library vendored in the VM | works the same | works the same | **chosen** |

**BearSSL** (MIT, Thomas Pornin) was chosen over the other permissive candidates:

* **Mbed TLS**: TLS 1.3 and a long record, but far more code with its own configuration system, allocation everywhere, and a steady stream
  of CVEs in its X.509/ASN.1 code. Too large for what a server needs here.
* **wolfSSL**: GPL / commercial: not allowed.
* **s2n-tls**: needs OpenSSL's `libcrypto` underneath: back to option (a).
* **LibreSSL / OpenSSL / BoringSSL**: large, build systems, platform-specific assembly.
* **BearSSL**: C99, no dynamic allocation inside the library, no dependencies, all secret-dependent code constant-time, small, made to be
  read. It compiles unchanged for Windows, Linux, ARM32 and ARM64. Its state machine takes the bytes that arrived and hands back the bytes
  to send - it touches no socket - so **sockets, waiting, timeouts, the choice of the certificate, PEM files, the handshake's turns and the
  HTTP stay Sharp code**; only the cryptography and the record layer are native. The same copy serves std.crypto (doc/CRYPTO.md).
* Honest cost: BearSSL speaks **TLS 1.2 at most** (no TLS 1.3) and its last numbered release is old, though its repository still gets
  commits. Every client speaks 1.2.

## What is spoken

* TLS 1.2 **only** (a TLS 1.0/1.1 client is refused; a TLS 1.3 client falls back to 1.2 as TLS says it must).
* Cipher suites with forward secrecy and an authenticated cipher only: ECDHE with RSA or ECDSA, and ChaCha20-Poly1305 or AES-GCM.
  No CBC, no 3DES, no RC4, no static RSA key exchange, no compression, no renegotiation. AES uses the processor's AES instructions where
  it has them.
* Keys: RSA or ECDSA P-256 / P-384 / P-521, PEM as `PRIVATE KEY` (PKCS#8), `RSA PRIVATE KEY` (PKCS#1) or `EC PRIVATE KEY` (SEC1).
  An encrypted key is refused with a message that says how to decrypt it. The key is checked against the certificate when it is loaded:
  a key that does not belong to the first certificate is an error at start-up, not a failed handshake at 3 a.m.
* ALPN: `http/1.1` unless `context.protocols("...")` says otherwise (no HTTP/2 inside Sharp).
* Several certificates by host name (SNI):

  ```sharp
  context := tls_context.from_files("example.pem", "example.key");                 // the first one is the default
  context.add_files("shop.example.com, *.shop.example.com", "shop.pem", "shop.key");
  ```

  A name matches exactly (case does not matter), or `*.domain` matches names with exactly one more part. A client that names no host, or an unknown one,
  gets the default. The names are the ones YOU give; the certificate's own list is not read. The client's first message is checked bounds-first
  before the choice is made.
* A client that speaks **plain HTTP to the https port** gets a real `400` answer that says "this port speaks https" (nginx does the same) instead of a
  dropped connection.

A handshake costs about a millisecond or two of signing (ECDSA certificates are cheaper than RSA); after it, bulk data is not the bottleneck.
It was checked with OpenSSL's `s_client`: chain and host name checks pass, SNI picks the certificate, a TLS 1.3 client falls back,
old-version and CBC-only clients are refused.

## Limits of the TLS server (honest)

No TLS 1.3; no session resumption (every connection does the whole handshake); no client certificates; no OCSP stapling; no certificate
reloading without a restart (make a new `tls_context` and a new server); each open connection holds some tens of KB of buffers, so many
thousands of idle https connections cost hundreds of MB; a `tls_socket` is read and written by one thread at a time (client and server
alike). Connections that are not `http_server`'s - a `tls_server` of your own - have to guard themselves against a client that never
speaks: set `socket.set_timeout(...)` and `context.handshake_wait`, as the HTTP server does.

## Limits of the HTTP server (http and https alike)

`http_server.limits` (an `http_limits`) together with `idle_wait`, `most_body` and `most_connections` on the server. Each has a default
(the comments of `http_limits` and `http_server` give them); change them before the server starts.

| setting | what happens when a client goes over |
|---|---|
| `limits.header_wait` | the request line and headers must be complete this long after the FIRST byte: else 408 and the connection is closed. **This is the slowloris defence**: `idle_wait` alone is a timeout per read, and a client that sends one byte every few seconds never trips it |
| `limits.most_header` | the request line + all headers (and any one line) larger than this: 431 |
| `limits.most_headers` | more header lines: 400 |
| `limits.body_wait` + `limits.slowest_body` | a body that takes longer than the wait plus its size at the slowest rate (also per chunk of a chunked body): 408 |
| `most_body` | `Content-Length` or chunks beyond it: 413 |
| `limits.write_wait` | one write of an answer that the client does not read: the connection is dropped (it bounds each write, not the whole answer) |
| `idle_wait` | a connection silent between requests is closed (a connection that connected and never spoke is this one's too) |
| `most_connections` | the next connection is answered 503 (http) or dropped (https: it cannot be told) |
| `tls_context.handshake_wait` | a handshake not finished in time: dropped |

Nothing is limited per client address (a firewall or `@rate_limit`, doc/RATE_LIMIT.md, does that). A request is read into memory up to `most_body`.

### Graceful shutdown

```sharp
finished := web.shutdown(5000);      // from another thread (a signal handler, an admin route that returns first)
```

stops accepting (the listener is closed), closes connections that wait for a request at once, lets every request in progress finish and answers it with
`Connection: close`, and after at most 5000 ms ends whatever is left with `stop()`. It returns `true` when all connections ended by themselves.
`stop()` is immediate. Not done: draining a clustered server (`processes != 1`) - `shutdown` there acts on the one process it is called in.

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

or in Sharp with `x509_builder` (doc/PKI.md). Sharp's own client refuses such a certificate (it is signed by nobody the system trusts) unless
`tls_socket.trust_everyone(true)` is called - for tests only. The suite's tests and certificates are in `tests/suite/library/net/`.
