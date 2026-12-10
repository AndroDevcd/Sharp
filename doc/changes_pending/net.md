# Pending changes: networking extras and HTTP middleware (area "net", std.net)

Nothing native was written and nothing was vendored into `runtime/third_party`: this is Sharp code only (`stdlib/std/net/`), so there is no licence block for
`doc/THIRD_PARTY_LICENSES.txt`, no door file and no build change. Manual: `doc/NET_EXTRAS.md`. Tests: `tests/suite/library/net2/` (362 tests, all passing on the installed VM).

## (a) Lines for doc/CHANGELIST.md, "Current development" > "Standard library"

```
        * std.net: INTERNET ADDRESSES. `ip_address` parses and writes IPv4 and IPv6 (every RFC 4291 form, written the RFC 5952 way, an address inside
          another `::ffff:a.b.c.d` with `unmap()`, zones with `parse_scoped`), says what an address is (`is_private`, `is_loopback`, `is_link_local`,
          `is_multicast`, `is_shared`, `is_global`), converts to numbers and bytes and gives the reverse-DNS name; `ip_network` is a CIDR range
          (`contains`, `overlaps`, `first`, `last`, `netmask`, `address_count`, strict or lenient parsing). Text that is ambiguous ("127.1", "010.0.0.1") is refused.
        * std.net: DNS. `dns_resolver` is a real DNS client (RFC 1035): A, AAAA, MX, TXT, CNAME, SRV, NS and PTR lookups over UDP with a random id,
          answers checked against the question and the server, retries across servers, TCP when an answer is truncated, CNAME chains, a TTL cache (and
          negative caching), and the system's own name servers (`/etc/resolv.conf`, or `ipconfig` on Windows). `dns_message` reads and writes the wire format
          and refuses hostile packets (looping or forward compression pointers, overlong names, lying lengths) with `dns_format_exception`.
        * std.net: MAIL. `mail_message` builds e-mail (text and html alternatives, inline images, attachments, encoded-word headers, quoted-printable and
          base64, correct folding, Message-ID and Date) and refuses header injection; `smtp_client` sends it (EHLO, STARTTLS required by default, implicit TLS,
          AUTH PLAIN / LOGIN / CRAM-MD5 / XOAUTH2, pipelining, SIZE, dot-stuffing with line ends made CRLF against SMTP smuggling); `mail_mime` and `net_dates`
          hold the encodings and the RFC 5322 / HTTP dates.
        * std.net: HTTP MIDDLEWARE for `http_server`, each installed with `install(server)` on the server's before / after hooks: `static_files` (ETag, 304, one
          range per request, directory index, path-traversal and Windows-name protection, symlink policy), `response_compression` (gzip / deflate by Accept-Encoding with
          q-values, size and type rules, Vary), `sessions` with `csrf_protection` (signed id cookie, store interface and an in-memory store, regeneration, timeouts, secret
          rotation), `cors` (origins and subdomain patterns, preflights, credentials rules), `security_headers` (nosniff, frame options, referrer policy, CSP, HSTS only over https),
          `request_limits` (path, headers, body by path, methods) and `http_cookie`.
        * std.net: HTTP CLIENT. `http_client.proxy` / `use_proxy_from_environment()` send requests through an HTTP proxy (CONNECT tunnel for https, HTTP_PROXY / HTTPS_PROXY /
          NO_PROXY); `jar_http` with `cookie_jar` keeps cookies between requests and across redirects; `retrying_http` repeats safe requests with backoff and `Retry-After`;
          `redirect_policy` limits redirects. The client now refuses a redirect from https to http (`refuse_downgrade`) and drops Authorization, Proxy-Authorization and Cookie
          when a redirect leaves the origin. `url.resolve` now removes "." and ".." segments from a relative redirect.
```

## (b) Licence block

None: no third-party code.

## (c) Changes in shared files that net would like (not made)

1. `stdlib/std/net/http/http_server.sharp`, `dispatch` (the same change `doc/changes_pending/logging.md` asks for): the after hooks run only when the handler returned. For
   a handler that throws they are skipped, so an error answer has no CORS headers (the browser then shows only "a network error"), no security headers, and is never compressed.
   Run the after hooks also for the answer a catch block makes - old text:

```
        } catch(refused: http_error) {
            exchange.status(refused.status);
            exchange.bytes(error_body(refused.get_message()), "application/json");
        } catch(problem: throwable) {
            report(exchange, problem);
            exchange.status(500);
            exchange.bytes(error_body("the server failed to answer"), "application/json");
        }
```
   new text (the after hooks of an error answer must not throw out of the catch; each is run guarded):
```
        } catch(refused: http_error) {
            exchange.status(refused.status);
            exchange.bytes(error_body(refused.get_message()), "application/json");
            run_after_hooks_quietly(exchange);
        } catch(problem: throwable) {
            report(exchange, problem);
            exchange.status(500);
            exchange.bytes(error_body("the server failed to answer"), "application/json");
            run_after_hooks_quietly(exchange);
        }
    }

    /** the after hooks for an answer made by a catch block: whatever one of them throws is reported and does not change the answer */
    private def run_after_hooks_quietly(exchange: http_exchange) {
        for(i : _int64 = 0; i < after_hooks.size(); i++) {
            try {
                run := after_hooks.at(i).run;
                run(exchange);
            } catch(ignored: throwable) {
                report(exchange, ignored);
            }
        }
```
   (the closing brace of `dispatch` then follows as before). Note `sessions.finish` and `access_log` are after hooks too and would then also see error answers.

2. `stdlib/std/net/http/http_server.sharp`, `http_types.reason`: statuses the new middleware answers have no reason phrase (the status line says "Status"). In `reason`, before
   `if(status == 413) { return "Content Too Large"; }` add:
```
        if(status == 206) { return "Partial Content"; }
        if(status == 414) { return "URI Too Long"; }
        if(status == 416) { return "Range Not Satisfiable"; }
        if(status == 431) { return "Request Header Fields Too Large"; }
```

3. `stdlib/std/net/api/rate_limiting.sharp` (rate-limit area): the optional use of `ip_network` for `trust_proxy` described in `doc/NET_EXTRAS.md`, section 1.

## (d) Edits of existing files that WERE made (small and additive; review with `git diff`)

* `stdlib/std/net/http/http_client.sharp`: fields `proxy`, `refuse_downgrade` and `use_proxy_from_environment()`; `proxy_for`; the proxy branch in `open`; the extra `absolute` parameter of
  `request_bytes` and the proxy login in `exchange`; the downgrade check and the removal of `Proxy-Authorization` and `Cookie` on a redirect to another origin in `send`.
  (Another session has uncommitted edits in `http_line` of the same file; they were not touched.)
* `stdlib/std/net/http/url.sharp`: `resolve` now calls the new `url.remove_dot_segments` on the path it builds (22 lines added).
