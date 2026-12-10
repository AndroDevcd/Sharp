# Networking extras and HTTP middleware (std.net)

All of this is Sharp code on top of the sockets, the TLS and the HTTP classes that were already there. Nothing is native, nothing was vendored,
no door function was added. The classes are in `module std.net`, in new files next to the old ones:

| Part | Files (`stdlib/std/net/`) | Tests (`tests/suite/library/net2/`) |
| --- | --- | --- |
| 1. IP addresses and CIDR | `ip_address.sharp`, `ip_network.sharp` | `ip.sharp` (31) |
| 2. DNS | `dns_message.sharp`, `dns_resolver.sharp` | `dns.sharp` (66) |
| 3. Mail | `mail_mime.sharp`, `mail_message.sharp`, `smtp_client.sharp`, `net_dates.sharp` | `smtp.sharp` (63) |
| 4. HTTP middleware | `http/middleware_static.sharp`, `_compression`, `_session`, `_cors`, `_headers`, `_cookie` | `middleware.sharp`, `middleware_more.sharp`, `middleware_server.sharp` (137) |
| 5. HTTP client | `http/http_proxy.sharp`, `http_cookie_jar.sharp`, `http_retry.sharp`, small edits of `http_client.sharp` and `url.sharp` | `client_extras.sharp` (65) |

Out of scope, said once: HTTP/2, QUIC / HTTP/3, SOCKS proxies, DNSSEC, DNS over TLS/HTTPS, SMTPUTF8, DKIM / S/MIME, IMAP / POP3 (reading mail).

## 1. `ip_address` and `ip_network`

```
ip_address.parse("2001:DB8:0:0:0:0:0:1").to_string()      // "2001:db8::1" (RFC 5952)
ip_address.parse("::ffff:10.0.0.1").unmap()                // the version 4 address 10.0.0.1
ip_address.try_parse("1.2.3")                              // null, no exception
ip_address.parse("192.0.2.1").to_number()                  // 3221225985 (version 4 as its 32 bits); of_number(...) back
ip_address.parse("fe80::1").is_link_local()                // is_private, is_loopback, is_multicast, is_shared, is_global ...
ip_network.parse("192.168.1.77/24").to_string()            // "192.168.1.0/24"  (host bits cleared; parse_strict throws instead)
ip_network.parse("10.0.0.0/8").contains(ip_address.parse("10.2.3.4"))      // contains, overlaps, first, last, netmask, address_count
```

Decisions: the version 4 text is strict (four decimal numbers, no leading zeros, no `127.1`, no hex or octal: the ambiguity of those forms is how
filters are bypassed). The version 6 parser takes every RFC 4291 form including an embedded version 4 tail and one `::` for a single zero group, and
refuses `:::`, two `::`, brackets and zones - `parse_scoped` accepts `fe80::1%eth0` and keeps the zone. A version 4 network also holds
`::ffff:a.b.c.d` addresses (what a dual-stack listening socket reports). Immutable, hashable (`equals`, `hash`, `compare_to`).

**How `rate_limiting.trust_proxy` could use it** (not changed: that file belongs to the rate-limit area). Today `is_trusted` and `ipv4` there parse
"a.b.c.d" by hand and compare `network / size == candidate / size`, for version 4 only, so a proxy at `::ffff:10.0.0.1` or at `fd00::1` is never trusted
and `"10.0.0.0/8"` with a mistake in it is silently skipped (`continue`). With this class:

```
private trusted_networks := new list<ip_network>();                       // instead of trusted_ranges : list<string>
def trust_proxy(range: string) : self { trusted_networks.add(ip_network.parse(range)); return self; }   // a bad range throws at once
private def is_trusted(address: string) : bool {
    parsed := ip_address.try_parse(io_strings.trim(address));
    if(parsed == null) { return false; }
    foreach(net in trusted_networks) { if(net.contains(parsed!!)) { return true; } }
    return false;
}
```
A single address is a /32 or /128, `X-Forwarded-For` entries that are not addresses are not trusted, and IPv6 proxies work. `client_address` could then also
return `parsed.to_string()` so that `::ffff:1.2.3.4` and `1.2.3.4` are one caller to the limiter.

## 2. DNS (`dns_message`, `dns_resolver`)

`dns_message` is the RFC 1035 wire format: `query(id, name, type, recursion).to_bytes()`, `parse(bytes)`, records A, AAAA, NS, CNAME, PTR, MX, SRV, TXT (anything
else raw), names written compressed. **The parser is written for hostile input**: every offset and length is checked, a compression pointer must point *backwards*
(a prior occurrence) and at most 126 are followed, a name is at most 255 bytes on the wire, reserved label types are refused, a record's data must be exactly
as long as it says and a name inside it may not run past it, section counts are checked against the bytes left. All failures are `dns_format_exception`
(tests: pointer to itself, forward, in a loop, cut off, out of range, 300 names too long, every prefix of a good message, 300 random messages).

`dns_resolver` asks over UDP from a socket of its own with a random id, accepts only an answer from the server asked that has the id, is a response and repeats the
question (a forged datagram is ignored and the wait goes on), retries over the server list, falls back to TCP on a truncated answer, follows a CNAME chain and
believes only records of names on the chain, and caches by the smallest TTL (negative answers `negative_ttl`, capped, bounded, clock injectable).
`dns_resolver.system()` reads `/etc/resolv.conf` (Linux, macOS) or `ipconfig /all` (Windows, any language: a label with "DNS" in it).

```
dns := dns_resolver.system();           dns := dns_resolver.at("1.1.1.1");
dns.lookup_a("example.com")   lookup_aaaa   lookup_host   lookup_mx   lookup_txt   lookup_srv   lookup_ns   lookup_cname   reverse(ip)
dns.query("example.com", dns_type.TXT)  // the whole message
```
Errors: `dns_name_error` (NXDOMAIN), `dns_timeout`, `dns_exception` (servers refused / sent garbage); a name with no records of the type is an empty list.
The old `dns.lookup(host)` (gethostbyname, IPv4, honours /etc/hosts) is unchanged and `dns_resolver.lookup_system(host)` gives its answer as `ip_address`.

Limits: IPv4 name servers only (the sockets are IPv4); no EDNS (so an answer over 512 bytes takes a TCP connection), no search list / ndots, no IDNA (give `xn--`).
**Verified against the real network** on the author's machine (Windows, router resolver): A, AAAA, MX, TXT, CNAME, SRV, PTR and a 17-record TXT answer of google.com; not on Linux.

## 3. Mail

```
mail := new mail_message();
mail.from("shop@example.com", "Example Shop").to("ann@example.org", "Ann Lee").subject("Bestellung bestätigt");
mail.text("Thanks!").html("<p>Thanks!</p><img src=\"cid:logo\">");
mail.inline_image("logo", "image/png", png).attach("invoice.pdf", "application/pdf", pdf);

smtp := new smtp_client("smtp.example.com", 587);          // STARTTLS is required unless you say otherwise
smtp.login("shop@example.com", "app password");
smtp.send(mail);   smtp.close();
```
`mail_message.build()` writes the smallest structure that fits (single part, `multipart/alternative`, `related`, `mixed`), headers folded at 78 (words longer than
the line stay whole, a line over 998 is refused), non-ASCII headers as RFC 2047 encoded words that never split a UTF-8 character, text bodies 7bit or
quoted-printable (lines of at most 76), attachments base64 in lines of 76, file names with non-ASCII as RFC 2231 `filename*=`, Message-ID and Date (UTC). Bcc recipients are in
the envelope and in no header. **Header injection**: a CR, LF or NUL in any header name or value, address, display name, file name or content id is an
`illegal_argument_exception` when it is *set*; addresses must be plain ASCII `local@domain` (no quotes, comments, spaces, brackets).

`smtp_client`: EHLO (HELO fallback), STARTTLS, implicit TLS (465), AUTH PLAIN / LOGIN / CRAM-MD5 / XOAUTH2, PIPELINING for MAIL + RCPT, SIZE, dot-stuffing, `most_size`.
Decisions that matter: STARTTLS is *required* by default and a server that does not offer it is an error (no silent downgrade; `STARTTLS_IF_OFFERED` exists and says what it risks);
bytes that arrive after the "220 go ahead" before TLS starts fail the connection (response injection); a password is never sent without TLS
(except CRAM-MD5, which never sends it) unless `allow_plain_auth`; the message is made CRLF throughout before the dot-stuffing (bare LF or CR cannot end the data: SMTP smuggling);
a rejected recipient fails the send (RSET) unless `reject_partial = false`; every server line is limited to 4096 characters and an answer to 200 lines.
It works on any `connection`: `smtp_client.over(wire, host)` is how the tests run it (a pretend server written as a `connection`, byte-exact transcripts), and `on_upgrade` replaces how TLS
is started. Not done: SMTPUTF8, DSN, BDAT, AUTH SCRAM / NTLM / GSSAPI, pooling. **Not verified against a real mail server** (none available); the TLS upgrade (`tls_socket.over`) was not
exercised in a test, only the surrounding logic.

Small shared helpers that came with it: `net_dates` (RFC 5322 / HTTP dates, written and parsed, UTC) and `mail_mime` (encoded words, quoted-printable, base64 lines, folding).

## 4. HTTP middleware

Each class is built with settings, then `install(server)` registers `server.before` / `server.after` hooks - `http_server.sharp` is not changed. The hook bodies are public
(`apply`, `begin`, `finish`, `preflight`, `headers_for`), which is how the unit tests drive them with hand-made `http_exchange` objects; `middleware_server.sharp` installs
them on a real server and asks over real connections. **Order matters**: install limits first, then CORS (it answers preflights), sessions, CSRF, static files, then the after-hook
middleware (compression, security headers) in the order you want them to run.

* **`static_files.at("/assets", "public")`** - 200 / 304 (ETag strong from mtime and size, `If-None-Match` weak comparison with lists and `*`, `If-Modified-Since` only without `If-None-Match`),
  206 for one range (`a-b`, `a-`, `-n`, clipped) with `Content-Range`, 416 with `Content-Range: bytes */size`, `If-Range` by ETag or date, unrecognised ranges ignored,
  **multi-range refused with 416** (overlap amplification; RFC 9110 allows it). Directories: 301 to the slash, index file, never a listing. MIME by extension. The path is decoded once and
  every segment checked: `..` in any spelling (`%2e%2e`, `..%2f`, `..%5c`, `..\`, `%252e` is just a funny file name), NUL, control characters, `:` (drive letters, NTFS streams), `< > " | ? *`, trailing dot or space,
  only dots, Windows device names (CON, AUX, NUL, COM1...) on every system, dotfiles (unless allowed). Symbolic links below the folder are refused unless allowed (`path_links.is_link`: `readlink` on unix,
  the reparse-point attribute on Windows). Files are read whole (limit `most_size`, 32 MB).
* **`response_compression.defaults()`** - gzip or deflate (zlib) by `Accept-Encoding` with q-values (`gzip;q=0` forbids, `*` supported, best q wins, gzip on a tie, invalid q = 0), from 860 bytes to 8 MB,
  compressible types only (text, json, javascript, xml, svg, wasm, `+json`, `+xml`; images, video, audio, fonts, archives, pdf, event streams skipped), never a 206, a 3xx, an answer that already has
  `Content-Encoding` or `no-transform`, never when it does not get smaller. `Vary: Accept-Encoding` is merged into an existing Vary (a `*` stays), a strong ETag becomes `"x-gzip"`.
* **`sessions.with_secret(...)`, `session`, `session_store`, `memory_session_store`** - the cookie is `<128-bit random id>.<base64url HMAC-SHA256>`; a bad signature never reaches the store; the data lives in the
  store, not in the cookie. `HttpOnly; Secure; SameSite=Lax; Path=/` by default (`secure(false)` for plain-http development), idle and absolute timeouts, `regenerate()` against fixation (the old id is deleted),
  `destroy()`, secret rotation (`rotate_secret` signs with the new, still accepts the old). Empty sessions get no cookie and no record. The store interface (`load/save/remove/count`) is the place for a database or Redis.
* **`csrf_protection(sessions)`** - a token `<nonce>.<HMAC(session id, nonce)>` that differs on every call and is verified without a store in constant time; checked on unsafe methods in `X-CSRF-Token`, `X-XSRF-Token` or the form field `_csrf`;
  the `Origin` header must be the server's own or trusted, `Sec-Fetch-Site: cross-site` is refused, paths can be exempt.
* **`cors`** - exact origins, `*.` subdomain patterns (scheme and port must match), `allow_any_origin()` (a `*`), methods, headers, credentials, expose, max-age; preflights are answered (204) or refused with 403 and a reason; `Vary: Origin` always when the answer depends on it.
  The standard's forbidden combinations (`*` with credentials, `*` headers with credentials) throw `illegal_state_exception` when configured. There is no "reflect any origin" mode. `Origin: null` only when written.
* **`security_headers.defaults()`** - nosniff, `X-Frame-Options: DENY`, `Referrer-Policy`, `Cross-Origin-Opener-Policy`; CSP, permissions policy, CORP, COEP, custom headers; HSTS only for requests that came in over https (`X-Forwarded-Proto`, when you
  say you trust it, or `hsts_always()`); the preload rules are enforced; a header the handler set itself stays.
* **`request_limits`** - path length (414), header count and size (431), body size by path prefix (413), allowed methods (405 + `Allow`). Request ids and access logs are **not** here: `std.log`'s `access_log` has them.
* **`http_cookie`** - `Set-Cookie` / `Cookie` writing and reading with injection checks, `SameSite=None` needs `Secure`, `__Host-` / `__Secure-` rules.

Known limit of all after-hook middleware: `http_server.dispatch` skips the after hooks when a handler throws (`http_error`, 500), so those answers carry no CORS, security or compression treatment - see `changes_pending/net.md`.
Another: the server reads the whole request body before any hook, so `request_limits` answers for a body but does not save the memory of reading it.

## 5. HTTP client additions

* **`http_proxy`** - `client.proxy = http_proxy.parse("http://user:pw@proxy:3128")` or `client.use_proxy_from_environment()` (`HTTP_PROXY`, `HTTPS_PROXY`, `NO_PROXY`, lower case too; `HTTP_PROXY` ignored when `REQUEST_METHOD` is set).
  Plain http: absolute-form request line and `Proxy-Authorization`. https: `CONNECT host:port`, the answer read **byte by byte** so none of the tunnel is consumed, then TLS to the real host over it. NO_PROXY: `*`, domain and subdomains, `.suffix`, `host:port`, addresses, CIDR; localhost and loopback are never proxied. `socks5://` and `https://` proxies are refused loudly, not ignored.
  The change in `http_client.sharp` is additive (fields `proxy`, `refuse_downgrade`, `use_proxy_from_environment()`, a proxy branch in `open`, a parameter of `request_bytes`).
* **`cookie_jar` + `jar_http`** - an `http_engine` wrapper: domain and path matching (RFC 6265 5.1), host-only cookies, Secure, expiry (Max-Age over Expires), replacement, prefixes, limits (50 per domain, 3000), cookies of redirect answers are kept and sent on. **No public suffix list** (a `Domain=co.uk` cookie is accepted; single-label domains are refused) - the one real hole, stated.
* **`redirect_policy`** - most hops, no https to http (also now in `http_client`: `refuse_downgrade = true` by default), optional same-origin-only, `Authorization`, `Proxy-Authorization` and `Cookie` dropped when the origin changes (also in `http_client` now), methods as browsers do (303 to GET, 301/302 POST to GET, 307/308 keep), Locations with another scheme (`file:`, `javascript:`) refused. `url.resolve` now removes `.` and `..` segments (RFC 3986 5.2.4: `url.remove_dot_segments`) - it did not before.
* **`retrying_http`** - retries GET, HEAD, PUT, DELETE, OPTIONS, TRACE on connection errors and on 429 / 502 / 503 / 504 (a POST only with `retry_unsafe`), doubling waits with jitter, `Retry-After` honoured (not above 30 s), a pause function for tests, `on_retry` events. Stack it: `new retrying_http(new jar_http(new http_client(), jar))`.

## What was not verified

* No real SMTP server and no real STARTTLS / TLS upgrade (the logic is tested against a pretend server byte for byte; `tls_socket.over` is the existing, separately tested call).
* DNS was run against the real network on Windows only; the `/etc/resolv.conf` reader is tested on text only; IPv6 name servers are not used.
* `path_links.is_link` (symlink detection) is tested only for "not a link" (creating links needs privileges the test machine may not have); the unix `readlink` branch was not run.
* The proxy was tested against pretend sockets (the mock network), not a real Squid or tinyproxy; the TLS inside a CONNECT tunnel is the mock's pass-through.
* The after hooks of a throwing handler (see above) are untested because they do not run.
* Nothing ran on ARM; there is no native code, so only the Sharp compiler and VM matter there.
* Performance was not measured (nothing here is hot code, except the compressor, which is std.compress).
