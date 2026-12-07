# Idea: the HTTP library with annotations (Retrofit style)

**Status: BUILT on 2026-12-07 as `std.net.api`: the client (`@api` on an interface, `@async`; `stdlib/std/net/api/api.sharp`) and the server (`@server` on a class or an interface; `api_server.sharp`).** What follows is the talk as it went, kept for the record.
 Annotations themselves are built (`compiler/doc/annotations.md`).

## Where the library is today

A service is a class below `http_service` (`stdlib/std/net/http/http_service.sharp`). Each
function has a one-line body: the verb, the route, and a block that says what goes into the request.

```
class github base http_service {
    github() { base_url("https://api.github.com"); }

    def user(name: string) : user {
        return GET<user>("/users/{name}") { path("name", name); };
    }
    def repos(name: string, page: _int64) : list<repo> {
        return GET<list<repo> >("/users/{name}/repos") { path("name", name); query("page", page); };
    }
}
```

## What it could look like

### A service you talk to: an interface with no bodies

```
@base_url("https://api.github.com")
@header("Accept", "application/vnd.github+json")
interface github {
    @GET("/users/{name}")
    def user(name: string) : user;

    @GET("/users/{name}/repos")
    def repos(name: string, page: _int64) : list<repo>;

    @POST("/users")
    def create(new_user: user) : user;
}

hub := http.service<github>();
hub.user("octocat").name
```

Parameters without annotations of their own, by three conventions:

| a parameter | becomes |
|---|---|
| named like a `{name}` of the route | that part of the route |
| any other plain value | a query value under its own name |
| an object of a class, on POST / PUT / PATCH | the body, as JSON |

What is unusual (a header for one call, a form, a file upload) keeps the block form of today.

### A server: the same annotations on a class with bodies

```
class users_api {
    @GET("/users/{id}")
    def one(id: string) : user { ... }

    @POST("/users")
    def create(new_user: user) : user { ... }
}

server.serve(new users_api());
```

## What it takes

**The server side: the library only.** Read the annotations by reflection, register each function
as a route, bind the parameters by name, turn the result into JSON. `server.serve<t>()` can say
`reflect.of<t>()`, which keeps the whole class, so no `@keep` is needed.

**The client side: something must write the class that implements the interface.** Sharp has no
run-time proxies (how Retrofit does it). Two ways:

| | how | trade-off |
|---|---|---|
| a general `proxy<t>(handler)` | the compiler writes a class that forwards every call of the interface to one handler, the way it writes `mock<t>()` (`compiler/backend/stand_ins`). The HTTP library is the handler and reads the annotations | the compiler knows nothing about HTTP; proxies are useful elsewhere. One reflection lookup per call, cached per function |
| the compiler writes the HTTP code | for `http.service<t>()` it emits the one-line bodies written by hand today | fastest, no reflection; but the compiler knows the HTTP annotations by name |

Recommended when this was written: the general proxy. It keeps the rule set for annotations (an
annotation is only data, the library decides what it means), and the lookup is nothing beside a
network call.

## Open questions

1. **Annotations on parameters.** The conventions avoid them, but renaming a query value
   (`@query("p") page: _int64`) and a header per call (`@header("X-Token") token: string`) need
   them: `parameter` as a fourth place after `on`. Suggested: start without, add when it pinches.
2. **The names.** `GET`, `POST` ... are already functions of `http` and `http_service`. An
   annotation is a class of the module; it should not clash (a member and a type), but that was
   not tried.
3. **Proxy or compiler-written HTTP code** (the table above).
4. **What a proxy handler is given**: the function (a `function_info`), the arguments as objects,
   and how the result type reaches the JSON reader (`function_info.result`; the written class can
   say `reflects<t>()` for each result and parameter type so they stay in the executable).

## A possible order

1. The server side (library only): proves the annotations and the conventions.
2. `proxy<t>()` in the compiler.
3. `http.service<t>()` on top of it. `http_service` stays for what the conventions do not cover.

## Where this stands since 6 December 2026 (still an idea: nothing below is built)

Talked through again while the annotations grew. What changed, and what was said:

**What exists now that this needs**

- Annotations on parameters: `on param`, read by place (`function.parameter(0)!!.find<path>()`).
  Open question 1 above is answered.
- Values that are arrays (`@headers({ "Accept: text/json", "X-App: shop" })`).
- An annotation that carries others (`@get("/x") @json annotation json_get`).
- One way in for code the compiler writes (`compiler/backend/written/`): a generator is a class in
  a list. `http.service<t>()` would be one more generator, written with text blocks (a string
  between backticks), so the class it writes can be read in the generator's own source.
- Every written class is put in the project's `build/generated/`, to be read.

**The direction chosen in the talk** (open question 3): the compiler writes the class, and the class
is THIN. For each function of the interface it only packs the arguments into a request, by the
annotations, and hands it to ONE function of the library. Everything else - sending, retries,
turning the answer into the result type, the hooks - is ordinary library code that can be read
and stepped through. Nobody has to trust code they cannot see.

```
interface github {
    @get("/users/{name}")
    def user(@path("name") name: string) : user_info;

    @post("/repos/{owner}/{repo}/issues")
    def open_issue(@path("owner") owner: string, @path("repo") repo: string, @body issue: new_issue) : issue;
}

api := http.service<github>("https://api.github.com");
found := api.user("bob");
```

**Hooks (interceptors), as Retrofit / OkHttp have them** - a list the library walks, no generation:

```
api.before { request -> request.header("Authorization", token); };      // every call, before it is sent
api.after  { response -> log(response.status); };                        // every call, after the answer
```

**To come up with, when this is taken up** - the list of what a request can say and what a
service can be told:

| | ideas |
|---|---|
| the call | `@get`, `@post`, `@put`, `@patch`, `@delete`, `@head`; the path with `{name}` places |
| a parameter | `@path("name")`, `@query("q")`, `@header("X-Token")`, `@body`, `@field("f")` (a form), `@part` (a file to upload); a whole map of queries or headers |
| fixed for a function | `@headers({ ... })`, `@timeout(seconds)`, `@retries(n)` |
| the result | the type the answer is turned into (JSON by default); the raw `http_response`; nothing; a result that says failed instead of throwing |
| the service | the base address; default headers; the hooks before / after; one hook AROUND a call (it decides whether and how often the call is made: retries, a cache, a token that is renewed); a timeout; a stand-in for tests (no network) |
| later | calls that do not block (a coroutine per call); streaming a large answer; websockets declared the same way |

**Not decided**: whether the annotations are read by the generator at compile time (fast, the
compiler knows their names) or by the library at run time from the thin class (the compiler
knows nothing about HTTP). The second keeps the rule "an annotation is only data".
