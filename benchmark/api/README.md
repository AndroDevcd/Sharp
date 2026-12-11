# A web API client, measured

The same client written three ways, doing the same thing:

| file | what it is |
|---|---|
| `api.sharp` | Sharp: an interface with `@api` (std.net.api), classes with `@json` (std.json) |
| `Api.kt` | Kotlin on the JVM, the way an Android app does it: a Retrofit interface, OkHttp, Jackson |
| `api.js` | JavaScript on Node: `fetch`, `JSON.parse`, the answer put into classes |
| `server.js` | the server all three talk to: three routes shaped like GitHub's, answered from text made once |

Three requests - one object (`GET /users/{name}`), a list of thirty (`GET /users/{name}/repos`),
a POST with a JSON body - each sent call after call on one connection. Every client makes the
same classes from the answers and adds up a check number, which the script compares.

```
bash benchmark/api/run.sh [rounds] [warm-up rounds]        # default 3000 and 1000
```

Each request is timed in ten parts and the middle part is printed, so one pause of the machine
does not count. The last line is a whole program that makes one call of each: start-up included.

## Measured on 2026-12-07

Linux under WSL 2, Sharp 0.6.19 (VM 4.0.25r19), OpenJDK 21, Node 18. 5000 calls after 3000 warm-up
rounds. Microseconds for one call:

| | Sharp `-O` | Sharp | Kotlin | Node |
|---|---|---|---|---|
| user (one object) | 140 | 147 | 184 | 335 |
| repos (a list of thirty) | 208 | 246 | 223 | 355 |
| issue (POST with a body) | 165 | 174 | 189 | 397 |
| a whole program, one call of each (ms) | 14 | 15 | 407 | 150 |

## What this does and does not say

- The server is on the same machine: there is no network in these numbers. What is compared is
  what each client does around a request - building it, the socket, reading the answer, JSON,
  making the objects.
- Calls are made one after the other. Nothing here measures many requests at once.
- Kotlin uses Jackson, which reads classes by reflection. kotlinx.serialization (generated code,
  as `@json` is) would be the closer match; its compiler plug-in was not on the machine and
  nothing is downloaded by the script. The jars come from the Gradle cache.
- Node's `fetch` is known to be slower than its older `http` module.
- One machine, one run of each. The numbers move by a few microseconds between runs.

## Against a real server

```
bash benchmark/api/run_public.sh [rounds]                   # default 20
```

`public.sharp`, `Public.kt` and `public.js` make a FEW calls to
`https://jsonplaceholder.typicode.com` - a free API made for trying clients - over HTTPS. It is
someone else's server, so the count stays small; what is measured is mostly the network. On
2026-12-07, 20 calls of each, milliseconds for one call:

| | Sharp `-O` | Kotlin | Node |
|---|---|---|---|
| person (one object) | 26 | 27 | 33 |
| posts (a list of ten) | 22 | 25 | 31 |
| add (POST) | 57 | 56 | 62 |
