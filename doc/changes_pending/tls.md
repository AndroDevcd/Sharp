# Pending changes: area "tls" (HTTPS for the server, hardening of the HTTP server)

## (a) Lines for doc/CHANGELIST.md

Standard library
- `std.net` TLS for SERVERS: `tls_context` (certificates and keys from PEM files or texts, RSA and ECDSA, several certificates chosen by host name / SNI with `*.domain`, `protocols()` for ALPN, `handshake_wait`), `tls_server` (listen and `accept()` encrypted `tls_socket`s), and the server end of `tls_socket` (`tls_socket.accept(socket, context)`, `handshake()`, `requested_host()`, `protocol()`, `version()`). TLS 1.2 with ECDHE and AES-GCM / ChaCha20-Poly1305 only. The cryptography is BearSSL (MIT) in the VM; everything else is Sharp. See doc/HTTPS.md.
- `http_server`: `tls(context)`, `serve_tls(port, context)`, `start_tls(port, context)`, `is_secure()` - the server is https; `shutdown(wait)` - a graceful stop (no new connections, idle ones closed, requests in progress finish with `Connection: close`, a deadline); `limits` (`http_limits`: `header_wait` - the slowloris defence, `most_header`, `most_headers`, `body_wait` + `slowest_body`, `write_wait`), answers 408 for a head or body that takes too long and 431 for a head that is too large; `http_exchange.query_string()`.
- `https.redirect_server(port)` (plain http that answers 308 to https) and `https.hsts(server, seconds)`.
- `http_line.set_deadline()` / `set_longest_line()`: a deadline for everything read, and the longest line, for the HTTP server's limits.
- Fixed: `tls_socket` on Windows (SChannel) returned the server's close_notify record as 31 bytes of data at the end of a stream read to its end.

Virtual machine
- Native library `which` 401 - 407 (area `misc`, `area_tls.cpp`): TLS server sessions over BearSSL (certificates and key, a session per connection, a "pump" that exchanges the bytes that arrived and the bytes to send). New vendored library `runtime/third_party/bearssl` (MIT).

## (b) doc/THIRD_PARTY_LICENSES.txt

```
BearSSL 0.6 (commit 7bea48e5e850ab4cafbe68d3765cdaba13a86d6f of 2026-04-06)
https://www.bearssl.org/   -   runtime/third_party/bearssl
Used for: TLS for servers (https), std.net tls_context / tls_socket.accept.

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

## (c) Changes in shared files

1. `runtime/interrupts/native/area_misc.cpp` (shared with the agent that owns 420 - 449): I made this edit myself, three lines, because the area's file is the only way in:
   - added above `op_native_area_misc`: `void op_native_area_tls(Int which);     // 401 - 409: TLS for the server side (area_tls.cpp, the library BearSSL)`
   - added after the `which == 400` block: `if(which >= 401 && which <= 409) { op_native_area_tls(which); return; }`
   My numbers are 401 - 407 (the range 400 - 419 is mine, 408 - 419 are free).
2. `runtime/interrupts/native_library.cpp` header comment: add the lines

   ```
   //      401 - 407  TLS for servers (area misc; native/area_tls.cpp says what each takes: certificates, session, pump, ...)
   ```
   (not edited by me: the file is shared.)
3. `runtime/interrupts/native_areas.h`: nothing needed (the declaration is in area_misc.cpp).
4. `stdlib/platform/kernel/native/door.sharp`: nothing needed (my door is the new file `door_tls.sharp`, class `tls_door`).
5. `doc/RELEASE_CHECKLIST.md` / the installer: nothing to ship (no DLL: BearSSL is inside the VM). On Linux the client still needs libssl as before; the TLS SERVER does not.
