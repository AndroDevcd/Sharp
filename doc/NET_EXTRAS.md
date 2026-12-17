# Networking extras and HTTP middleware (std.net)

All of this is Sharp code on top of the sockets, the TLS and the HTTP classes of `std.net`; nothing here is native. Five parts:

1. IP addresses and CIDR networks: `ip_address`, `ip_network`
2. DNS: `dns_message`, `dns_resolver`
3. Mail: `mail_message`, `smtp_client` (with the helpers `mail_mime` and `net_dates`)
4. HTTP middleware: `static_files`, `response_compression`, `sessions`, `csrf_protection`, `cors`, `security_headers`, `request_limits`, `http_cookie`
5. HTTP client additions: `http_proxy`, `cookie_jar` / `jar_http`, `redirect_policy`, `retrying_http`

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

`rate_limiting.trust_proxy` of std.net.api reads its ranges with `ip_network`, so a proxy may be version 4 or 6.

## 2. DNS (`dns_message`, `dns_resolver`)

`dns_message` is the RFC 1035 wire format: `query(id, name, type, recursion).to_bytes()`, `parse(bytes)`, records A, AAAA, NS, CNAME, PTR, MX, SRV, TXT (anything
else raw), names written compressed. **The parser is written for hostile input**: every offset and length is checked, a compression pointer must point *backwards*
and only a bounded number are followed, names longer than DNS allows and reserved label types are refused, a record's data must be exactly as long as it says
and a name inside it may not run past it, section counts are checked against the bytes left. All failures are `dns_format_exception`.

`dns_resolver` asks over UDP from a socket of its own with a random id, accepts only an answer from the server asked that has the id, is a response and repeats the
question (a forged datagram is ignored and the wait goes on), retries over the server list, falls back to TCP on a truncated answer, follows a CNAME chain and
believes only records of names on the chain, and caches by the smallest TTL (negative answers too, bounded, clock injectable).
`dns_resolver.system()` reads `/etc/resolv.conf` (Linux, macOS) or `ipconfig /all` (Windows, any language).

```
dns := dns_resolver.system();           dns := dns_resolver.at("1.1.1.1");
dns.lookup_a("example.com")   lookup_aaaa   lookup_host   lookup_mx   lookup_txt   lookup_srv   lookup_ns   lookup_cname   reverse(ip)
dns.query("example.com", dns_type.TXT)  // the whole message
```
Errors: `dns_name_error` (NXDOMAIN), `dns_timeout`, `dns_exception` (servers refused / sent garbage); a name with no records of the type is an empty list.
The older `dns.lookup(host)` (the system's resolver, IPv4, honours /etc/hosts) is still there and `dns_resolver.lookup_system(host)` gives its answer as `ip_address`.

Limits: IPv4 name servers only; no EDNS (so a large answer takes a TCP connection), no search list / ndots, no IDNA (give `xn--`).
Run against the real network on Windows; the Linux `/etc/resolv.conf` reader is tested on text only.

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
`mail_message.build()` writes the smallest structure that fits (single part, `multipart/alternative`, `related`, `mixed`), headers folded as RFC 5322 asks,
non-ASCII headers as RFC 2047 encoded words that never split a UTF-8 character, text bodies 7bit or quoted-printable, attachments base64, file names with
non-ASCII as RFC 2231 `filename*=`, Message-ID and Date (UTC). Bcc recipients are in the envelope and in no header. **Header injection**: a CR, LF or NUL in any
header name or value, address, display name, file name or content id is an `illegal_argument_exception` when it is *set*; addresses must be plain ASCII
`local@domain` (no quotes, comments, spaces, brackets).

`smtp_client`: EHLO (HELO fallback), STARTTLS, implicit TLS (`smtp_client.IMPLICIT_TLS`, port 465), AUTH PLAIN / LOGIN / CRAM-MD5 / XOAUTH2, PIPELINING, SIZE,
dot-stuffing, `most_size`. Decisions that matter: STARTTLS is *required* by default and a server that does not offer it is an error (no silent downgrade;
`STARTTLS_IF_OFFERED` exists and says what it risks); bytes that arrive after the "go ahead" before TLS starts fail the connection (response injection); a
password is never sent without TLS (except CRAM-MD5, which never sends it) unless `allow_plain_auth`; the message is made CRLF throughout before the
dot-stuffing (bare LF or CR cannot end the data: SMTP smuggling); a rejected recipient fails the send unless `reject_partial = false`; the server's lines and
answers are bounded. It works on any `connection`: `smtp_client.over(wire, host)` is how the tests run it against a pretend server, and `on_upgrade`
replaces how TLS is started. Not done: SMTPUTF8, DSN, BDAT, AUTH SCRAM / NTLM / GSSAPI, pooling. **Not verified against a real mail server**; the TLS
upgrade itself was not exercised in a test, only the logic around it.

## 4. HTTP middleware

Each class is built with settings, then `install(server)` registers `server.before` / `server.after` hooks. The hook bodies are public
(`apply`, `begin`, `finish`, `preflight`, `headers_for`), so tests can drive them with hand-made `http_exchange` objects. **Order matters**: install limits
first, then CORS (it answers preflights), sessions, CSRF, static files, then the after-hook middleware (compression, security headers) in the order you
want them to run.

```
static_files.at("/assets", "public").install(web);
sessions.with_secret(secure_random.token(32)).install(web);     // keep the secret the same between runs, or sessions end
response_compression.defaults().install(web);
security_headers.defaults().install(web);
```

* **`static_files.at("/assets", "public")`** - 200 / 304 (ETag and `If-None-Match`, `If-Modified-Since`), 206 for one range with `Content-Range`, 416 for a
  range that does not fit, `If-Range`, **multi-range refused with 416** (overlap amplification). Directories: 301 to the slash, index file, never a listing.
  MIME by extension. The path is decoded once and every segment checked: `..` in any spelling, NUL, control characters, `:` (drive letters, NTFS streams),
  characters Windows refuses, trailing dot or space, Windows device names (CON, AUX, NUL, COM1...) on every system, dotfiles (unless allowed). Symbolic
  links below the folder are refused unless allowed. Files are read whole, up to `most_size`.
* **`response_compression.defaults()`** - gzip or deflate by `Accept-Encoding` with q-values (gzip on a tie), for answers neither tiny nor huge, compressible
  types only (text, json, javascript, xml, svg, wasm, `+json`, `+xml`; images, video, audio, fonts, archives, pdf, event streams skipped), never a 206, a 3xx, an
  answer that already has `Content-Encoding` or `no-transform`, never when it does not get smaller. `Vary: Accept-Encoding` is merged into an existing Vary.
* **`sessions.with_secret(...)`, `session`, `session_store`, `memory_session_store`** - the cookie is a random id and its HMAC signature; a bad signature never
  reaches the store; the data lives in the store, not in the cookie. `HttpOnly; Secure; SameSite=Lax; Path=/` by default (`secure(false)` for plain-http
  development), idle and absolute timeouts, `regenerate()` against fixation (the old id is deleted), `destroy()`, secret rotation (`rotate_secret` signs with
  the new, still accepts the old). The secret is at least 32 characters. Empty sessions get no cookie and no record. The store interface
  (`load/save/remove/count`) is the place for a database or Redis.
* **`csrf_protection(sessions)`** - a token that differs on every call and is verified without a store in constant time; checked on unsafe methods in
  `X-CSRF-Token`, `X-XSRF-Token` or the form field `_csrf`; the `Origin` header must be the server's own or trusted, `Sec-Fetch-Site: cross-site` is
  refused, paths can be exempt.
* **`cors`** - exact origins, `*.` subdomain patterns (scheme and port must match), `allow_any_origin()` (a `*`), methods, headers, credentials, expose,
  max-age; preflights are answered (204) or refused with 403 and a reason; `Vary: Origin` always when the answer depends on it. The standard's forbidden
  combinations (`*` with credentials) throw `illegal_state_exception` when configured. There is no "reflect any origin" mode. `Origin: null` only when written.
* **`security_headers.defaults()`** - nosniff, `X-Frame-Options: DENY`, `Referrer-Policy`, `Cross-Origin-Opener-Policy`; CSP, permissions policy, CORP, COEP,
  custom headers; HSTS only for requests that came in over https (`X-Forwarded-Proto`, when you say you trust it, or `hsts_always()`); the preload rules are
  enforced; a header the handler set itself stays.
* **`request_limits`** - path length (414), header count and size (431), body size by path prefix (413), allowed methods (405 + `Allow`). Request ids and
  access logs are **not** here: `std.log`'s `access_log` has them.
* **`http_cookie`** - `Set-Cookie` / `Cookie` writing and reading with injection checks, `SameSite=None` needs `Secure`, `__Host-` / `__Secure-` rules.

The after hooks also run for the answer of a handler that throws (an `http_error`, or the 500 of anything else), so security headers and the like are on
error answers too. The server reads the whole request body before any hook, so `request_limits` answers for a body but does not save the memory of
reading it.

## 5. HTTP client additions

* **`http_proxy`** - `client.proxy = http_proxy.parse("http://user:pw@proxy:3128")` or `client.use_proxy_from_environment()` (`HTTP_PROXY`, `HTTPS_PROXY`,
  `NO_PROXY`, lower case too; `HTTP_PROXY` ignored when `REQUEST_METHOD` is set, as CGI requires). Plain http: absolute-form request line and
  `Proxy-Authorization`. https: `CONNECT host:port`, then TLS to the real host through the tunnel. NO_PROXY: `*`, domain and subdomains, `.suffix`,
  `host:port`, addresses, CIDR; localhost and loopback are never proxied. `socks5://` and `https://` proxies are refused loudly, not ignored.
* **`cookie_jar` + `jar_http`** - an `http_engine` wrapper: domain and path matching (RFC 6265), host-only cookies, Secure, expiry (Max-Age over Expires),
  replacement, prefixes, bounded counts per domain and in all; cookies of redirect answers are kept and sent on. **No public suffix list** (a `Domain=co.uk`
  cookie is accepted; single-label domains are refused) - the one real hole, stated.
* **`redirect_policy`** - most hops, no https to http (also in `http_client`: `refuse_downgrade = true` by default), optional same-origin-only,
  `Authorization`, `Proxy-Authorization` and `Cookie` dropped when the origin changes (also in `http_client`), methods as browsers do (303 to GET, 301/302 POST
  to GET, 307/308 keep), Locations with another scheme (`file:`, `javascript:`) refused. `url.resolve` removes `.` and `..` segments (RFC 3986,
  `url.remove_dot_segments`).
* **`retrying_http`** - retries GET, HEAD, PUT, DELETE, OPTIONS, TRACE on connection errors and on 429 / 502 / 503 / 504 (a POST only with `retry_unsafe`),
  doubling waits with jitter, `Retry-After` honoured up to a bound, a pause function for tests, `on_retry` events. Stack it:
  `new retrying_http(new jar_http(new http_client(), jar))`.

## What was not verified

* No real SMTP server and no real STARTTLS / TLS upgrade (the logic is tested against a pretend server byte for byte).
* DNS was run against the real network on Windows only; IPv6 name servers are not used.
* Symbolic link detection for static files is tested only for "not a link" (making links needs privileges a test machine may not have).
* The proxy was tested against pretend sockets, not a real Squid or tinyproxy.
* Nothing ran on ARM; there is no native code here, so only the Sharp compiler and VM matter there.

The tests are in `tests/suite/library/net2/`.
