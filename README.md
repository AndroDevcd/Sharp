<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="doc/logo-dark.png">
  <source media="(prefers-color-scheme: light)" srcset="doc/logo-light.png">
  <img src="doc/logo-light.png" alt="Sharp" width="340">
</picture>

# The Sharp Programming Language

**Dependency injection, mocks, tests and GUI apps, all built in.**

[Install](#install) · [Getting Started](GETTING_STARTED.md) · [Examples](examples) · [Documentation](#documentation) · [Building from Source](#building-from-source)

</div>

---

Sharp ships with the tools most projects have to piece together from third-party libraries.
Programs compile with `sharpc` and run on the Sharp VM: on Windows (x86-64) and on Linux (x86-64, ARM64, ARM32 and 32-bit x86).

This repository contains the compiler, the VM, the standard library, and the documentation.

## Why Sharp?

- **Dependency injection built-in:** Write `inject`, bind it in a `component`, and you're done. No framework, no container.
- **Mocks without the boilerplate:** `mock<mailer>()` is all it takes, for an interface or an ordinary class. The compiler writes the class.
- **The class under test in one line:** `subject<checkout>()` makes it with everything it injects already mocked.
- **Testing out of the box:** `std.testing` comes with the language, so there's nothing to install or configure.
- **Tests without the outside world:** one line puts the disk, the clock or the network in the test's hands. The code under test doesn't change.
- **Coverage built-in:** `-coverage` runs the tests and says which lines of your code they reached, with a report other tools can read.
- **A profiler built-in:** `-profile` runs the program and says where its time went: functions, the call tree, a flame graph, the lines.
- **A web API is an interface:** put `@api` in front of it and the compiler writes the client; `@server` writes the server. No reflection, no build plug-in, nothing to set up.
- **Choices are looked up:** a `when` over numbers, enum values or texts, a chain of `is`, an `if` / `else if` ladder on one variable - the fiftieth way costs what the first does, as a C `switch`.
- **JSON by annotation:** `@json` in front of a class gives it `to_json()` and `from_json()`, written while the program is compiled.
- **Code generation you can write yourself:** both of those are ordinary library classes. Your library can have its own.
- **GUI apps in about 30 lines:** `std.guikit` is ready when you are. Change the state and the screen follows.
- **Concurrency that scales:** Coroutines and channels run thousands of tasks on just a few threads.
- **Modern by default:** Null safety, generics, closures and type inference from line one.
- **Packages from GitHub:** `hone install github.com/owner/repo` puts a library on your machine (anywhere), `hone add` uses it in a project, locked by hash. No registry, no account.
- **Versions side by side:** `hone sharp install 0.7.0`, `hone sharp use`, `hone sharp update`: more than one Sharp on a machine, and a switch between them.
- **A standard library with the batteries in:** cryptography, TLS and HTTPS servers, SQL drivers and a Room-style SQLite layer, compression, structured logging, time zones, images, IPC and more ([the manuals](#documentation)).

## Install

Download the archive for your system from the [latest release](https://github.com/AndroDevcd/Sharp/releases/latest) and unpack the whole of it, then run the installer:

| System | Archive | Command |
|---|---|---|
| **Windows** (x86-64) | `sharp-<version>-windows-x64.zip` | Double-click `windows\win-install.cmd` |
| **Linux** (x86-64) | `sharp-<version>-linux-x64.tar.gz` | `tar xzf` it, then `bash linux/unix-install.sh` |
| **Raspberry Pi**, 64-bit OS (ARM64) | `sharp-<version>-linux-arm64.tar.gz` | the same |
| **Raspberry Pi**, 32-bit OS (ARMv7 and newer) | `sharp-<version>-linux-arm32.tar.gz` | the same |
| **Linux**, 32-bit x86 | `sharp-<version>-linux-x86.tar.gz` | the same (interpreter only, no GUI library) |

A Linux archive needs glibc 2.35 or newer (Ubuntu 22.04, Raspberry Pi OS Bookworm). On any other system, build the VM on the machine itself:

```
git clone https://github.com/AndroDevcd/Sharp.git
cd Sharp
python3 build-scripts/install_from_source.py
```

The installer doesn't need administrator rights. Once it finishes, open a new terminal so that `sharp`, `sharpc`, `sdb` and `hone` are on your `PATH`. Each version lives in its own folder, so a second install never replaces the first: `hone sharp list` shows them, `hone sharp use <version>` switches, `hone sharp update` installs the newest ([hone](doc/HONE.md)).

## Hello, world

Save this as `hello.sharp`:

```javascript
mod app;

def main() {
    name := "world";
    println("hello, $name!");
}
```

Compile it, then run it:

```
sharpc hello.sharp -o hello
sharp hello
```

```
hello, world!
```

## A Tour of Sharp

### Dependency injection built-in

Classes ask for what they need. One `component` decides how it's made.

```javascript
mod app;

interface greeter {
    def greet(name: string) : string;
}

class english : greeter {
    override def greet(name: string) : string { return "Hello, $name!"; }
}

class welcome_desk {
    inject words : greeter;                 // asked for, never built here

    def welcome(name: string) { println(words.greet(name)); }
}

component app {
    single { english() as greeter }         // the one place that says how it is made
}

def main() {
    welcome_desk().welcome("ada");
}
```

### Mocks written for you

Ask for a mock of any interface or class, then verify exactly how your code used it.

```javascript
mod app;

import ( std.testing )

interface mailer {
    def send(to: string, message: string);
}

def welcome(mail: mailer, name: string) {
    mail.send(name, "Welcome, $name!");
}

tests "signing_up" {
    test "a new member gets exactly one welcome" {
        mail := mock<mailer>();             // the compiler writes this class

        welcome(mail, "ada");

        verify { mail.send("ada", any_text()); }.once();
    }
}
```

```
signing_up
  ok    a new member gets exactly one welcome

all 1 tests passed
```

Tests are declarations, not a program: `sharpc -tests app.sharp -o app_tests` builds them, and the compiler writes the start that runs them all. A build without `-tests` leaves them out.

### Test code that touches the outside world

Most languages make you redesign your code before you can test it: an interface for the clock, a wrapper for files, a client you can inject. In Sharp the code stays as it is. One line in the test takes over the disk, the clock or the network until the test ends.

```javascript
mod app;

import ( std.testing, std.io, std.json, std.net, std.net.api, std.time )

@json
class rate { value : decimal = 0; }

// ---- the program: it reads the network, the clock and the disk. Nothing in it knows about tests.
@api(base_url: "https://api.rates.example")
interface rates {
    @GET("/latest/{code}")
    def latest(code: string) : rate;
}

def save_report() {
    line := "EUR " + new rates_api().latest("EUR").value + " at " + utc_mills();
    new file("report.txt").write_text(line);
}

// ---- the test: the network, the clock and the disk are the test's
tests "report" {
    test "the rate and the time are written down" {
        net := test_network();                      // no request leaves the program
        files := test_files();                      // every file lives in memory
        test_time(1764547200000);                   // the time stands still

        net.server("https://api.rates.example").GET("/latest/{code}") {
            note("asked for", it.request.path("code"));
            answer := new rate();
            answer.value = 1.08;
            it.respond.json(answer);
        };

        save_report();                              // the program's own code, unchanged

        expect(files.text("report.txt")).should_be("EUR 1.08 at 1764547200000");
        expect(net.requests().size() == 1);
    }

    test "no network: nothing is written" {
        files := test_files();
        test_network().offline();

        expect_throws<http_exception>() { save_report(); };
        expect(files.has("report.txt") == false);
    }
}
```

```
report
  ok    the rate and the time are written down
          - asked for: EUR
  ok    no network: nothing is written

all 2 tests passed
```

Nothing touched the disk, the real clock or the internet, and everything is back to normal when each test ends. The same one line exists for the rest of the system:

| In a test | What it takes over |
|---|---|
| `test_files()` | Every `file` and `file_stream` lives in memory. `files.fail_writes()` is a full disk. |
| `test_time()` | The clock stands still until the test moves it: `time.advance_minutes(5)`. |
| `test_random()` | The numbers are the test's: `test_random({ 2, 3, 4 })`. |
| `test_environment()` | Environment variables, without touching the real ones. |
| `test_programs()` | `process.run("git status")` answers what the test says; nothing is started. |
| `test_signals()` | `keys.interrupt()` is Ctrl+C, pressed by the test. |
| `test_network()` | Pretend servers for HTTP, TCP, UDP and web sockets, with `net.offline()`, timeouts and dropped connections. |

In a pretend server's block, `it.request` is what your program sent and `it.respond` is what it gets back. That holds for an HTTP route, a TCP line, a datagram and a web socket message alike. [examples/testing/network](examples/testing/network/src/main.sharp) tests all four.

**Failures that say what happened.** A check shows both sides, and a request the test didn't expect fails with the line to write:

```
  FAIL  the basket has three items
        expected left == right
        left:   2
        right:  3
```

```
the test did not say what `POST https://api.rates.example/orders` answers: the server at
https://api.rates.example has no route for it. Write, before the request is sent:
hub.POST("/orders") { it.respond.text("..."); };
```

**Run what you're working on.** `-test-only checkout` runs one group by the end of its name, and `note(...)` puts a line of your own under a test, in the console and in the editor.

### Swap a dependency of your own

The same switch works for your own classes: replace anything a class injects, without touching the class.

```javascript
mod app;

import ( std.testing, std.di )

interface clock {
    def now() : string;
}

class system_clock : clock {
    override def now() : string { return "the real time"; }
}

class report {
    inject time : clock;
    def title() : string { return "Sales at ${time.now()}"; }
}

component app {
    factory { replaceable<clock>() { return system_clock(); } }
}

tests "report" {
    test "the title shows the time" {
        fake := mock<clock>();
        given { fake.now(); }.returns("09:30");
        provide<clock>() { return fake; };      // every `inject clock` now gets the mock

        expect(report().title()).should_be("Sales at 09:30");
    }
}
```

### Test a class with everything it injects mocked

Most of what a class depends on is other classes. `subject<checkout>()` makes the class under test and mocks every field it injects. There is no interface to extract, no mock to declare per field and nothing to change in the component.

```javascript
mod app;

import ( std.testing, std.di )

class payment_gateway {
    def charge(amount: _int64) : bool { return true; }     // talks to the bank
}

class mailer {
    def receipt(to: string, amount: _int64) { }             // sends a mail
}

class checkout {
    inject gateway : payment_gateway;
    inject mail : mailer;

    def sell(to: string, amount: _int64) : bool {
        if(!gateway.charge(amount)) { return false; }
        mail.receipt(to, amount);
        return true;
    }
}

component app {
    factory { new payment_gateway() }
    factory { new mailer() }
}

tests "checkout" {
    test "a sale that is paid sends a receipt" {
        desk := subject<checkout>();                    // gateway and mail are mocks

        given { desk.gateway.charge(30); }.returns(true);

        expect_true(desk.sell("ada", 30));
        verify { desk.mail.receipt("ada", 30); }.once();
    }

    test "a payment that fails sends nothing" {
        desk := subject<checkout>();                    // charge(...) answers false until told otherwise

        expect_false(desk.sell("ada", 30));
        verify { desk.mail.receipt("ada", 30); }.never();
    }
}
```

```
checkout
  ok    a sale that is paid sends a receipt
  ok    a payment that fails sends nothing

all 2 tests passed
```

The field is the handle: `desk.gateway` is this checkout's gateway and no other, so two subjects in one test never share a mock. A mocked class is made without its constructor and none of its code runs. A `checkout` made the ordinary way still gets the real classes, and so does one that the subject itself makes while it is built.

A field is mocked when its type is a class or an interface, also written `gateway?`, `shop#gateway` or `store<order>`. A value keeps what the component gives: text, numbers, a `list`, a `hash_map`, an enum, an array. Mocks and subjects may be used from any thread.

### Coverage without a plug-in

`-coverage` runs the tests and says which lines of your own files they reached. The standard library and the tests themselves are left out.

```
$ sharpc -P shop -tests -coverage
till
  ok    prices add up
  ok    a discount comes off

all 3 tests passed

coverage: 55.5% of lines (10 of 18) in 2 files
    src/main.sharp     50%   1 of 2    not run: 9
    src/till.sharp   56.2%   9 of 16    not run: 10, 18, 21, 28-36
report: shop/build/coverage/index.html   (for other tools: lcov.info, cobertura.xml)
```

The report is a page for each file, with the lines that ran in green and the rest in red; `lcov.info` and `cobertura.xml` are what CI services and other tools read. `-coverage-min 80%` fails the run when the number is under it. See [code coverage](debugger/doc/sdb.md#code-coverage-which-lines-ran).

### Where the time goes

`-profile` runs the program and says which functions and lines it spent its time and its instructions in.

```
$ sharpc -P bakery -profile
baked 90045, odd 5, rested 60

profile: ran 3.28 ms, waited 436.67 ms (the run lasted 108.69 ms); 135,023 instructions, 2,321 calls
      own time           with calls     waiting         calls     instructions   function
     649.18 us  19.7%     649.18 us        0 ns           300          100,800   bakery#knead
     513.66 us  15.6%     634.59 us    90.29 ms             3               96   std.io.coroutines#delay
     ...
report: bakery/build/profile/index.html   (for other tools: callgrind.out, stacks.folded)
```

The report is one page: the functions to sort and search, each with who calls it and its source lines; the call tree; a flame graph; the lines that ran the most. Time a coroutine or a thread spent waiting is kept apart from time it ran, and instruction counts are exact. `callgrind.out` opens in KCachegrind, `stacks.folded` in speedscope. See [where the time goes](debugger/doc/sdb.md#where-the-time-goes-the-profile).

### A web API is an interface

Say what the server offers; the compiler writes the class that talks to it.

```javascript
mod app;

import ( std.io, std.json, std.net.api )

@json
class user_info {
    login : string = "";
    name : string = "";
    @key("public_repos") repos : _int64 = 0;
}

@json
class repo {
    name : string = "";
    @key("stargazers_count") stars : _int64 = 0;
}

@api(base_url: "https://api.github.com")
interface github {
    @GET("/users/{name}")
    def user(name: string) : user_info;

    @GET("/users/{name}/repos")
    def repos(name: string, @query("per_page") count: _int64) : list<repo>;
}

def main() {
    client := new github_api();                 // the class the compiler wrote for the interface
    client.add_interceptor { call ->
        call.request.header("X-App", "tour");   // every request passes through here
        return call.proceed();
    };

    found := client.user("octocat");
    println("${found.name} has ${found.repos} repositories");
    foreach(one in client.repos("octocat", 3)) { println("  ${one.name}: ${one.stars} stars"); }
    println(found.to_json());
}
```

```
The Octocat has 8 repositories
  boysenberry-repo-1: 497 stars
  git-consortium: 640 stars
  hello-worId: 850 stars
{"login":"octocat","name":"The Octocat","public_repos":8}
```

That is the whole program: no dependency to add, no plug-in in the build, no converter to register.

- `@GET`, `@POST`, `@PUT`, `@PATCH`, `@DELETE` say which request a function is. A parameter named like a `{part}` of the route fills it; `@query`, `@header` and `@body` say the rest.
- What goes out as a body and what comes back is a class with `@json` - or a list of them. A class without it is an error at the interface, not a surprise when the program runs.
- Each client is its own: `client.base_url("https://staging.example.com")` points one at another server, and `add_interceptor` adds a token, logs, retries or answers from a cache.
- `to_json()` and `from_json()` are written while the program is compiled. Nothing is looked up when it runs, and the text is written and read in one pass.
- A field can be text, a number, bool, an enum, a date, another class with `@json`, a list or a map of those - and the class may have type parameters: `@json class page<t> { items : list<t>; total : _int64; }`, then `def search(q: string) : page<user_info>;`.
- A date is written as its ISO text; `@format("dd/MM/yyyy") born : date` gives the field its own pattern, for writing and for reading. A pattern that is wrong is an error while the program is compiled.
- In a test, `test_network()` plays the server and the client is not touched ([Test code that touches the outside world](#test-code-that-touches-the-outside-world)).
- `@async` in front of a function (or of the interface, for all of them) adds `user_async(...)`: the request goes out on a coroutine and you `await()` the answer when you want it. `user(...)` still waits.

The server is the same annotations on a class with bodies:

```javascript
@server
class github_server {
    @GET("/users/{name}")
    def user(name: string) : user_info? { return users.find(name); }      // null answers 404

    @POST("/users") @status(201)
    def add(wanted: user_info, @header("Authorization") token: string) : user_info {
        if(wanted.login == "") { throw new http_error(422, "a user needs a login"); }
        return users.add(wanted);
    }
}

new github_server().serve(8080);
```

A value that is missing or does not fit is answered 400 before the function is called. Put `@api @server` in front of one interface and both the client (`github_api`) and the server (`github_server`, which asks an object of the interface) are written from it - the two cannot say different things.

`@api` and `@json` are not built into the compiler. Each is a class in the standard library that the compiler runs while it compiles your program - a *generator* - and a library of yours can bring its own: a class below `generator<your_annotation>` is handed every class that carries the annotation and answers with Sharp source. See [std.generate](stdlib/std/generate/generate.sharp), and [std.json](stdlib/std/json/json.sharp) for a whole one.

### A GUI app in 30 lines

Describe the screen once. Change the state and it updates itself.

```javascript
mod app;

import (
    std.guikit.*
)

class counter base composable {
    count := state(0);

    override def build() : element {
        return column(
            modifier()
                .fill()
        ) {
            text(
                "count: " + count.value
            ).size(32);
            row {
                button("-") { count.value -= 1; }.outline();
                button("Reset") { count.value = 0; }.plain();
                button("+") { count.value += 1; };
            }.gap(8);
        }.center().gap(16);
    }
}

def main() {
    gui.run("Counter", 360, 240, counter());
}
```

See also the [to-do list](examples/gui/todo/src/main.sharp), the [task manager](examples/gui/tasks/src/main.sharp) and the [other GUI examples](examples/gui).

### Concurrency without the ceremony

Run work at the same time, give up on anything slow, and stream values between coroutines.

```javascript
mod app;

import ( std.io.coroutines, std.io.coroutines.channels )

def fetch_price(item: string) : int {
    delay(200);                             // a slow network call
    return item.size() * 10;
}

def main() {
    run_blocking {
        // run side by side: 200 ms, not 400
        apples := async<int>.start { fetch_price("apples") };
        pears := async<int>.start { fetch_price("pears") };
        println("total: ${apples.await().value + pears.await().value}");

        // too slow? it gets cancelled
        kiwis := with_timeout_or_null(100) { -> (object) return fetch_price("kiwis"); };
        println(kiwis == null ? "kiwis: timed out" : "kiwis: found");

        // stream values through a channel
        numbers := produce<int>.start { out: send_channel<int> ->
            out.send(1);
            out.send(2);
        };
        numbers.for_each { n: int -> println("received $n"); };
    };
}
```

```
total: 110
kiwis: timed out
received 1
received 2
```

### A debugger that knows your program

Build with `-dbg`, run `sdb`, and stop anywhere: see the source, every variable, every thread and coroutine - and change values while the program waits.

```
$ sharpc notebook.sharp -dbg -o notebook
$ sdb notebook
(sdb) break notebook.sharp:41
(sdb) continue
breakpoint 1: app#notebook.add  notebook.sharp:41   (thread 0, fiber 0)
(sdb) locals
self  = app#notebook
note  = "milk"
found = null
(sdb) print self.notes
self.notes = std#list<std#string> (2) ["bread", "eggs"]
(sdb) set note = "oat milk"
(sdb) fibers sleeping
  id     name       state                  where
  5      coroutine  sleeping, 398 ms left  app#refresh  notebook.sharp:88
```

In a terminal it opens full screen: your program's output and the prompt on the left; the source, the variables and the calls on the right. See [the sdb guide](debugger/doc/sdb.md).

## Performance

Six programs of the [Benchmarks Game](benchmark/game), written the same plain single-threaded way in every language. For each test the fastest program is 1×; the number is the geometric mean over the six.

| Language | Times the fastest |
|---|---|
| Java | 1.0× |
| Rust | 1.1× |
| C (gcc) | 1.3× |
| Go | 1.3× |
| JavaScript (Node) | 1.4× |
| **Sharp `-O`** | **1.8×** |
| Lua (LuaJIT) | 2.3× |
| Python (PyPy) | 2.6× |
| C# (Mono) | 2.7× |
| **Sharp** | **3.4×** |
| Lua | 15× |
| PHP | 17× |

The full picture is in [the chart](doc/benchmarks.html) (a page to open in a browser: every test as a dot, hover for the seconds and the memory). `bash benchmark/game/run.sh` measures it again on your machine and writes its tables and chart into `benchmark/game/results`.

### A web client

The same client three ways - Sharp (`@api` + `@json`), Kotlin (Retrofit + OkHttp + Jackson) and JavaScript (Node's `fetch`) - against one local server with three requests shaped like GitHub's: one object, a list of thirty, a POST with a body. Call after call on one connection; the time of one call.

| | Sharp `-O` | Sharp | Kotlin (JVM) | JavaScript (Node) |
|---|---|---|---|---|
| one object | **140 µs** | 147 µs | 184 µs | 335 µs |
| a list of thirty | **208 µs** | 246 µs | 223 µs | 355 µs |
| POST with a body | **165 µs** | 174 µs | 189 µs | 397 µs |
| a whole program that makes one call of each | **14 ms** | 15 ms | 407 ms | 150 ms |

One machine (Linux under WSL), 5000 calls after 3000 warm-up rounds. `bash benchmark/api/run.sh` measures it again; `benchmark/api/run_public.sh` sends a few calls from each to a public test server over HTTPS, where the three are within a few milliseconds of each other - the network is what takes the time. JSON alone, without the network, is in `benchmark/json`.

### A choice between many ways

A `when` over numbers, enum values or texts, a chain of `is`, an `if` / `else if` ladder - against C's `switch` (and, for texts, `strcmp` after `strcmp`: C has no `switch` there). The time of one choice in nanoseconds, on input where the processor can guess the way; "before" is the same program when every value was tried in turn.

| | before | Sharp `-O` | Sharp | C (`gcc -O2`) |
|---|---|---|---|---|
| `when` over 40 numbers in a row | 3.3 | **1.0** | 1.2 | 0.9 |
| `when` over 32 numbers far apart | 3.1 | **1.1** | 1.7 | 1.0 |
| `when` over the 16 values of an enum | 4.5 | **0.9** | 1.4 | 0.8 |
| `when` over 16 texts | 132 | **20** | 22 | 10 |
| twelve `is` in a chain | 489 | **1.2** | 1.6 | 0.9 |
| `if` / `else if`, 24 rungs on one variable | 1.9 | **1.0** | 1.2 | 0.8 |
| clauses that only give a number | 1.9 | **0.6** | 1.2 | 0.6 |

On input the processor cannot guess, a jump costs C about 7 ns too, and Sharp 7 - 8.5; the table of numbers stays at 0.6 for both. One machine (Linux under WSL), 25 million choices a line; `bash benchmark/when/run.sh` measures it again.

## Documentation

| Resource | What you'll find |
|---|---|
| [Benchmarks](doc/benchmarks.html) | Sharp next to ten other languages in the Benchmarks Game |
| [Getting Started](GETTING_STARTED.md) | Your first program, classes, generics, null safety, tests and a window |
| [Examples](examples) | Sample programs, [GUI apps](examples/gui), and [tests and mocks](examples/testing) |
| [Language by example](tests/suite) | The language's own tests: a small, commented file for each feature, in folders |
| [Web APIs](stdlib/std/net/api/api.sharp) | `@api`: an interface as a web client - requests, parameters, results, interceptors, `@async` |
| [Web servers](stdlib/std/net/api/api_server.sharp) | `@server`: a class as a web server, and one interface for both sides |
| [JSON for classes](stdlib/std/json/json.sharp) | `@json`, `@key` and `@format`: what a field can be, and what the written functions do |
| [Annotations and generators](compiler/doc/annotations.md) | Annotations of your own, and code the compiler writes from them (`std.generate`) |
| [The GUI guide](doc/gui_guide.md) | Windows, screens, layout, widgets, view models, and how to test a screen |
| [The debugger, sdb](debugger/doc/sdb.md) | Breakpoints, stepping, variables, threads and coroutines; `sdb.json`; code coverage; the profile |
| [Calling C](compiler/doc/extern.md) | `extern` blocks: C functions and structs straight from Sharp |
| [Change list](doc/CHANGELIST.md) | What changed in each version, and what is in development |
| [Packages and versions: hone](doc/HONE.md) | `hone install`, the lock file, `native` blocks, logging in to GitHub, and `hone sharp` for Sharp versions |
| [Keystone](doc/KEYSTONE.md) | A Room-style SQLite layer: entities, DAOs, queries checked while compiling, migrations |
| [Databases](doc/SQL.md) | `std.sql`: a generic layer, a pool, SQLite, PostgreSQL and MySQL / MariaDB |
| [Servers and networking](doc/HTTPS.md) | HTTPS servers and their limits; [middleware and extras](doc/NET_EXTRAS.md), [rate limits](doc/RATE_LIMIT.md), [IPC](doc/IPC.md) |
| [Cryptography and certificates](doc/CRYPTO.md) | `std.crypto`; [certificates and tokens](doc/PKI.md) |
| [More of the library](doc) | [compression](doc/COMPRESSION.md), [formats](doc/FORMATS.md), [images](doc/IMAGES.md), [logging](doc/LOGGING.md), [observability](doc/OBSERVABILITY.md), [sync](doc/SYNC.md), [time zones](doc/TIME_ZONES.md), [Unicode](doc/UNICODE.md), [I/O](doc/IO_AND_RESILIENCE.md) |
| [Testing Sharp](doc/TESTING.md) | Which test command to run, and when: a file, a group, `check`, `nightly` |
| [Building Sharp](build-scripts/README.md) | How to build, test and release Sharp |
| [CLion / IntelliJ plugin](tools/clion-plugin) | Editor support for Sharp |

## Building from Source

Sharp builds on Linux or WSL. Install the prerequisites, then run the build and test scripts:

```
sudo apt install g++ rsync python3 libsdl2-dev
python3 build-scripts/build.py
python3 test.py
```

`python3 test.py help` lists what can be tested. For day-to-day work run `python3 test.py check`: it looks at what you
changed and runs only the tests that can be affected (minutes, not hours). [Testing Sharp](doc/TESTING.md) says which
command to run when, up to `nightly`, the whole thing for overnight. Every run ends with how long it took.

The compiler is written in Sharp and is built by its own last good build. See [Building Sharp](build-scripts/README.md) for the full guide, including how to make a release.

## Repository Layout

| Component | Language | Location |
|---|---|---|
| Virtual machine | C++ | [`runtime`](runtime) |
| Compiler | Sharp | [`compiler`](compiler) |
| Debugger (`sdb`) | C++ | [`debugger`](debugger): the VM's sources with the debugger compiled in |
| Standard library | Sharp | [`stdlib`](stdlib) |
| Package manager (`hone`) | Sharp | [`hone`](hone) |
| GUI native layer | C++ | [`stdlib/std/guikit/platform/native`](stdlib/std/guikit/platform/native) |
| CLion / IntelliJ plugin | Kotlin | [`tools/clion-plugin`](tools/clion-plugin) |
| Tests | Sharp, shell | [`tests`](tests), run by [`test.py`](test.py) |
| Examples | Sharp | [`examples`](examples) |
| Benchmarks | many | [`benchmark`](benchmark) |
| Build scripts | Python | [`build-scripts`](build-scripts) |
| Documentation | Markdown | [`doc`](doc) |

## License

Sharp is open source under the [Apache License 2.0](LICENSE). Code from other projects that ships with it, and its terms, are in [THIRD_PARTY_LICENSES.txt](doc/THIRD_PARTY_LICENSES.txt).
