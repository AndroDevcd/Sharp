# Idea: the HTTP library with annotations (Retrofit style)

**Status: tabled on 2026-12-05. Nothing here is built or decided.** Written down so the talk can
be picked up where it stopped. Annotations themselves are built (`compiler/doc/annotations.md`).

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
