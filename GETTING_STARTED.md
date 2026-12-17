# Getting Started with Sharp

From nothing to a running program, a passing test and a window.

1. [Install](#1-install)
2. [Your first program](#2-your-first-program)
3. [A program with a class](#3-a-program-with-a-class)
4. [A tour of the language](#4-a-tour-of-the-language)
5. [Dictionaries, with and apply](#5-dictionaries-with-and-apply)
6. [Null, fields and const](#6-null-fields-and-const)
7. [Your first test](#7-your-first-test)
8. [Mocks and stand-ins](#8-mocks-and-stand-ins)
9. [Coverage and the profiler](#9-coverage-and-the-profiler)
10. [Your first window](#10-your-first-window)
11. [Your first 3D scene](#11-your-first-3d-scene)
12. [Calling a C library](#12-calling-a-c-library)
13. [Annotations](#13-annotations)
14. [Where to go next](#14-where-to-go-next)

## 1. Install

Download the archive for your system from the
[latest release](https://github.com/AndroDevcd/Sharp/releases/latest) and unpack
the WHOLE of it (the installers need the folders next to them). `START-HERE.txt` inside
says the same as below.

**Windows** (`sharp-<version>-windows-x64.zip`) - open the `windows` folder and double-click `win-install.cmd` (or run it in a terminal).

**Linux** (`sharp-<version>-linux-x64.tar.gz`, and `-linux-arm64`, `-linux-arm32` for a Raspberry Pi with a 64- or 32-bit OS, `-linux-x86` for 32-bit x86) -
unpack it with `tar xzf <archive>`, then in a terminal, inside the unpacked folder:

```
bash linux/unix-install.sh
```

The Linux archives need glibc 2.35 or newer (Ubuntu 22.04, Raspberry Pi OS Bookworm).

**Any other system** - the VM is built on the machine itself:

```
git clone https://github.com/AndroDevcd/Sharp.git
cd Sharp
python3 build-scripts/install_from_source.py
```

The installer needs no administrator rights. It copies Sharp into your user folder
(Windows: `%LOCALAPPDATA%\Sharp`, Linux: `~/.sharp`), adds it to your PATH, and then
compiles and runs a small program to show that everything works.

It installs four commands: `sharpc` (the compiler), `sharp` (runs a program), `sdb` (the
debugger) and `hone` (packages, and the Sharp versions themselves). The archive also holds the CLion plugin, in `clion-plugin`.

Every version goes in its own folder, so installing another never replaces the first.
`hone sharp list` shows what is installed and what is available, `hone sharp use <version>`
switches, `hone sharp update` installs the newest.

**Open a NEW terminal afterwards** - a terminal that was already open does not see the new
PATH. (A terminal inside an IDE sees it once the IDE itself is restarted.)

To remove Sharp again: `win-uninstall.cmd` on Windows, `sh unix-uninstall.sh` on Linux.

## 2. Your first program

Put this in a file called `hello.sharp`:

<!-- example: guide/hello -->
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

<!-- output: guide/hello -->
```
hello, world!
```

There are two commands:

| | |
|---|---|
| `sharpc file.sharp -o name` | the compiler: writes the program `name`. The standard library is always included. Add `-O` to make the program faster; `sharpc --h` lists the options. |
| `sharp name` | runs a compiled program |
| `sharpc file.sharp -o name -run` | compiles, then runs the program when the compile succeeded |
| `sharpc file.sharp -o name -run -args "eggs jam"` | the same, and gives the program its arguments |
| `sharpc file.sharp -o name -watch` | keeps running: builds again every time you save the file, until Ctrl+C. Its own lines start with `[watch]`. |

Every file starts with `mod <name>;` (the module it belongs to), and a program starts at `main`.
`println` writes to the program's output; `eprintln` writes to its error output, for messages to the person
(a usage line, an error), which `2> file` keeps apart from the results.

## 3. A program with a class

<!-- example: guide/basket -->
```javascript
mod app;

class basket {
    private items : list<string> = new list<string>();

    def add(item: string) { items.add(item); }
    def count() : long { return items.size(); }

    def describe() : string {
        line := "";
        foreach(item in items) {
            if(line != "") { line = line + ", "; }
            line = line + item;
        }
        return line;
    }
}

def main(args: string[]) {
    b := basket();
    b.add("milk");
    b.add("bread");
    foreach(extra in args) {
        b.add(extra);
    }

    println("${b.count()} items: ${b.describe()}");
}
```

```
sharpc basket.sharp -o basket
sharp basket
```

<!-- output: guide/basket -->
```
2 items: milk, bread
```

What is new here:

- `name : type = value` declares a field or variable; `name := value` works the type out.
- `def name(parameter: type) : result_type { ... }` is a function.
- `list<string>` comes from the standard library; nothing has to be imported for it.
- `main(args: string[])` receives what was typed after the program's name: `sharp basket eggs jam`
  puts two more in the basket.

## 4. A tour of the language

Interfaces, generics, null safety, `when`, and blocks passed to functions, in one program:

<!-- example: guide/tour -->
```javascript
mod app;

interface shape {
    def name() : string;
    def area() : double;
}

class circle : shape {
    radius : double;
    circle(radius: double) { self->radius = radius; }

    override def name() : string { return "circle"; }
    override def area() : double { return 3.14159 * radius * radius; }
}

class rectangle : shape {
    width : double;
    height : double;
    rectangle(width: double, height: double) {
        self->width = width;
        self->height = height;
    }

    override def name() : string { return "rectangle"; }
    override def area() : double { return width * height; }
}

// a generic function: one definition, any type
def largest<T>(items: list<T>, score: (T)(double)) : T {
    best := items.at(0);
    foreach(item in items) {
        if(score(item) > score(best)) { best = item; }
    }
    return best;
}

// `shape?` may be null, and the compiler makes you deal with that
def find(shapes: list<shape>, name: string) : shape? {
    foreach(s in shapes) {
        if(s.name() == name) { return s; }
    }
    return null;
}

def corners(s: shape) : double {
    when(s.name()) {
        "circle" -> { return 0; }
        "rectangle", "square" -> { return 4; }
    }
    return 3;
}

def main() {
    shapes := new list<shape>();
    shapes.add(circle(2));                  // `new` is optional
    shapes.add(rectangle(3, 5));

    foreach(s in shapes) {
        println("${s.name()}: area ${s.area()}, ${corners(s)} corners");
    }

    // a block after a call is its last argument, and `it` is its parameter
    big := largest<shape>(shapes) { it.area() };
    println("largest: ${big.name()}");

    missing := find(shapes, "triangle");
    println("triangle: " + (missing?.name() ?: "not found"));
}
```

<!-- output: guide/tour -->
```
circle: area 12.56636, 0 corners
rectangle: area 15, 4 corners
largest: rectangle
triangle: not found
```

What that used:

| | |
|---|---|
| `x := value` | the type is worked out for you |
| `int`, `long`, `double`, `bool` ... | plain numbers: each variable has its own value (`j := i; j = 7` leaves `i` alone). `x := 5` is an `int`, `3000000000` a `long`, `1.5` a `double` |
| `long_ref`, `int_ref`, `double_ref` ... | a number as an object, shared by every variable that holds it: for an `object`, or when a change must be seen through another variable. `long?` is a plain number that may be null |
| `"$name"`, `"${a + b}"` | values inside text |
| `"\$5"`, `"\n"`, `"\t"`, `"\""`, `"\\"` | escapes: a dollar sign itself (`"\$name"` is the text `$name`, not a value), a new line, a tab, a quote, a backslash (also `$$` for one dollar sign) |
| `class circle : shape` | a class that implements an interface (`class dog base animal` inherits) |
| `override def` | the class's own version of a function the interface declares |
| `def largest<T>(...)` | generic functions, next to generic classes like `list<T>` |
| `shape?`, `x?.y`, `x ?: y`, `x!!` | types that may be null, and the three ways to handle one. `x!!` throws when `x` is null. |
| `when(value) { ... }` | a multi-way branch, with no fall through |
| `f(a) { it.area() }` | a trailing block; `{ a, b -> ... }` names its parameters |
| `(T)(double)` | the type of a function that takes a `T` and gives a `double` |

## 5. Dictionaries, with and apply

<!-- example: guide/dictionaries -->
```javascript
mod app;

class car {
    plate : string = "";
    wheels : long = 4;

    def describe() : string { return "$plate on $wheels wheels"; }
}

def find_car(cars: dictionary<string, car>, plate: string) : car? {
    if(cars.contains_key(plate)) { return cars[plate]; }
    return null;
}

def main() {
    // a dictionary: keys and values in braces, read and written with [ ]
    prices := { "wash": 12, "polish": 30 };
    prices["wax"] = 18;
    foreach(service in prices.keys()) {
        println(service + " costs " + prices[service]);
    }

    // apply: the block runs inside the object, so its fields need nothing in front
    van := apply(new car()) {
        plate = "VAN 1";
        wheels = 6;
    };

    cars := new dictionary<string, car>();
    cars[van.plate] = van;

    // with: the block runs when the value is there, the else block when it is null
    with(find_car(cars, "VAN 1")) as found {
        println("found: " + found.describe());
    } else {
        println("no such car");
    }
    with(find_car(cars, "BIKE 9")) as found {
        println("found: " + found.describe());
    } else {
        println("no such car");
    }

    // two whole numbers divide to a whole number; a fraction needs a decimal
    println("7 / 2 is " + (7 / 2) + ", 7 / 2.0 is " + (7 / 2.0));
}
```

<!-- output: guide/dictionaries -->
```
wash costs 12
polish costs 30
wax costs 18
found: VAN 1 on 6 wheels
no such car
7 / 2 is 3, 7 / 2.0 is 3.5
```

What that used:

| | |
|---|---|
| `{ "wash": 12 }` | a dictionary written out; `new dictionary<string, car>()` makes an empty one |
| `d[key]`, `d[key] = value` | read and write an entry. A dictionary keeps the order its keys were added in. |
| `d.keys()`, `d.values()`, `d.contains_key(k)`, `d.remove(k)`, `d.size()` | the rest of what a dictionary does is in the library pages |
| `apply(value) { ... }` | runs the block inside the object: a name is looked up in the object first. Its value is the object, so it can be assigned or passed on. |
| `with(value) as name { ... } else { ... }` | `name` is the value inside the block, known not to be null; the `else` block runs when it is null |
| `7 / 2` | two whole numbers give a whole number (3). Write `7 / 2.0` for 3.5. Dividing a whole number by zero throws. |

Both blocks are part of the function they are written in: a `return` inside one leaves that
function, and `break` and `continue` act on the loop around it. `apply` also takes an `else`
block, for a value that may be null.

## 6. Null, fields and const

<!-- example: guide/null_fields -->
```javascript
mod app;

class player {
    name : string;
    const lives : long = 3;
    private points : long = 0;
    best : long? = null;                          // a number that may be null
    team : list<string> = new list<string>();       // cannot be null, so it is given a value
    friend : player? = null;                        // may be missing
    excuse coach : player;                          // set later

    player(name: string) { self->name = name; }

    def score(more: long) : self { points += more; return self; }

    def finish() : self {
        if(points > (best ?: 0)) { best = points; }
        points = 0;
        return self;
    }
}

def main() {
    ada := new player("ada");
    println("best so far: " + (ada.best ?: 0));

    ada.score(40).score(2).finish();
    println("best now: " + ada.best!!);

    with(ada.best) as n {
        println("one more would be " + (n + 1));
    } else {
        println("no game yet");
    }

    println("friend: " + (ada.friend?.name ?: "nobody"));
    try {
        println(ada.friend!!.name);
    } catch(nobody: nullptr_exception) {
        println("!! on null throws");
    }
}
```

<!-- output: guide/null_fields -->
```
best so far: 0
best now: 42
one more would be 43
friend: nobody
!! on null throws
```

What that used:

| | |
|---|---|
| `best : long? = null` | a number that may be null. The same for `double?`, `bool?` and the other number types. |
| `best ?: 0`, `best!!`, `with(best) as n { }` | it is used like any value that may be null. Inside the `with` block, `n` is the plain number. |
| `x!!` | throws `nullptr_exception` when `x` is null |
| `team : list<string> = ...` | a field that cannot be null must be given a value: where it is declared, in an `init { }` block, or in every constructor |
| `friend : player? = null` | a field that may be missing |
| `excuse coach : player` | a field that is set later. The compiler does not ask for its value. |
| `def score(...) : self` | the function returns the object it was called on, so calls chain: `ada.score(40).score(2)` |
| `const lives` | keeps its value: giving it a new one is an error |
| `private points` | only the class itself can use it. `protected` also lets the classes based on it. |

The compiler holds you to these. This program is refused:

<!-- example: guide/refused refused -->
```javascript
mod app;

class engine { }

class car {
    const wheels : long = 4;
    private key : string = "secret";
    motor : engine;

    private def unlock() { }
}

def main() {
    c := new car();
    c.wheels = 6;
    c.unlock();
    println(c.key);
}
```

<!-- output: guide/refused -->
```
error[E0727]: the field `motor` of `car` is not given a value
error[E0714]: `wheels` is `const`: it cannot be given a new value
error[E0700]: the function `unlock()` is private to `car`
error[E0700]: `key` is private to `car`
```

Each error also shows the line and says how to fix it.

## 7. Your first test

Tests are declared: groups of tests, written with `std.testing`. There is no `main`:

<!-- example: guide/first_test tests -->
```javascript
mod app;

import (
    std.testing
)

def add(a: double, b: double) : double { return a + b; }

tests "adding" {
    test "two and two is four" {
        expect(add(2, 2) == 4);
    }
    test "adding zero changes nothing" {
        note("seven and zero", add(7, 0));
        expect(add(7, 0)).should_be(7);
    }
}

tests "dividing" {
    test "two whole numbers give a whole number" {
        expect(7 / 2 == 3);
    }
}
```

```
sharpc -tests add_tests.sharp -o add_tests
sharp add_tests
```

<!-- output: guide/first_test -->
```
adding
  ok    two and two is four
  ok    adding zero changes nothing
          - seven and zero: 7

dividing
  ok    two whole numbers give a whole number

all 3 tests passed
```

| | |
|---|---|
| `tests "adding" { ... }` | a group of tests. Its name is one word. |
| `test "..." { ... }` | one test |
| `expect(a == b);` | a check. `expect(value).should_be(...)` is another way to write one. |
| `expect_throws<e>() { ... }` | the block must throw an exception of class `e` |
| `note("words", value)` | a line under the test |
| `before_each { ... }` | in a group: runs before each of its tests (`after_each`, `before_all`, `after_all` too) |

`-tests` builds the tests: the compiler writes the start of the program. It runs every test,
prints the summary (and a last `RESULT` line for scripts), and ends with exit code 0 only when every test passed. A build without
`-tests` leaves the tests out.

A check that fails shows both sides:

```
  FAIL  the basket has three items
        expected left == right
        left:   2
        right:  3
```

`-test-only` runs one group:

```
sharp add_tests -test-only dividing
```

```
dividing
  ok    two whole numbers give a whole number

only a part of the tests was run (-test-only)
all 1 tests passed
```

A group inside a group is named with dots: `-test-only shop.basket`. The end of the name is
enough: `-test-only basket`.

In a project the tests live in the `tests` folder. `sharpc -p -tests -run` builds and runs them
with the program's code.

## 8. Mocks and stand-ins

A mock stands in for an interface or a class. The compiler writes it.

<!-- example: guide/mocks tests -->
```javascript
mod app;

import ( std.testing )

class printer {
    printer() { println("warming up the printer"); }

    def print(page: string) : bool {
        println("printing $page");
        return true;
    }
}

def report(out: printer) : string {
    if(out.print("sales")) { return "printed"; }
    return "out of paper";
}

tests "report" {
    test "the page is printed" {
        out := mock<printer>();
        given { out.print("sales"); }.returns(true);

        expect(report(out)).should_be("printed");
    }

    test "the printer is out of paper" {
        out := mock<printer>();             // print(...) answers false until told otherwise

        expect(report(out)).should_be("out of paper");
        verify { out.print("sales"); }.once();
    }
}
```

<!-- output: guide/mocks -->
```
report
  ok    the page is printed
  ok    the printer is out of paper

all 2 tests passed
```

- `given { ... }.returns(value)` says what a call answers.
- `verify { ... }.once()` checks that the call was made. There is also `.never()` and `.times(n)`.
- A mocked class is made without its constructor, and none of its code runs. Nothing was printed
  above.

#### The class under test

A class can ask for the objects it needs with `inject`. A `component` says how they are made.
`subject<checkout>()` makes the class under test with a mock in every field it injects:

<!-- example: guide/subject tests -->
```javascript
mod app;

import ( std.testing, std.di )

class payment_gateway {
    def charge(amount: long) : bool { return true; }     // talks to the bank
}

class mailer {
    def receipt(to: string, amount: long) { }             // sends a mail
}

class checkout {
    inject gateway : payment_gateway;
    inject mail : mailer;

    def sell(to: string, amount: long) : bool {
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

<!-- output: guide/subject -->
```
checkout
  ok    a sale that is paid sends a receipt
  ok    a payment that fails sends nothing

all 2 tests passed
```

#### The disk, the clock and the rest

One line in a test takes over a part of the system until the test ends. The program's code does
not change.

<!-- example: guide/diary tests -->
```javascript
mod app;

import ( std.testing, std.io, std.time )

// the program: it reads the clock and writes a file
def write_diary(words: string) {
    new file("diary.txt").append_line("${date_time.now().year()}: $words");
}

tests "diary" {
    test "a line starts with the year" {
        files := test_files();                  // every file lives in memory
        test_time(1764547200000);               // the time stands still: 1 December 2025

        write_diary("first snow");

        expect(files.text("diary.txt")).should_be("2025: first snow\n");
    }

    test "a full disk" {
        files := test_files();
        files.fail_writes();

        expect_throws<io_exception>() { write_diary("lost"); };
    }
}
```

<!-- output: guide/diary -->
```
diary
  ok    a line starts with the year
  ok    a full disk

all 2 tests passed
```

| In a test | What it takes over |
|---|---|
| `test_files()` | Every file lives in memory. `files.fail_writes()` is a full disk. |
| `test_time()` | The time stands still until the test moves it: `time.advance_minutes(5)`. |
| `test_random()` | The numbers are the test's: `test_random({ 2, 3, 4 })`. |
| `test_environment()` | Only the variables the test sets. |
| `test_programs()` | A command answers what the test says. Nothing is started. |
| `test_network()` | The test plays the server. Nothing leaves the program. |
| `test_console()` | What `println` and `eprintln` print is kept for the test to read, and `read_line` reads what the test gave. |
| `test_processes()` | `@child_process` classes run inside the test. No process is started. |
| `test_ipc()` | The test plays the other programs an `@ipc` client talks to. No socket is opened. |
| `test_dispatchers()` | `dispatchers.io()`, `default_pool()` and a plain `launch { }` hold their work until the test runs it. |

[`examples/testing`](examples/testing) has longer programs, the network one among them.

## 9. Coverage and the profiler

Coverage says which lines the tests ran. A file may hold its tests next to the program:

<!-- example: guide/till tests -->
```javascript
mod shop;

import ( std.testing )

class till {
    total : long = 0;
    items : long = 0;

    def add(price: long) {
        if(price < 0) {
            throw new exception("a price cannot be negative");
        }
        total += price;
        items++;
    }

    def discounted(percent: long) : long {
        if(percent <= 0) {
            return total;
        }
        if(percent >= 100) {
            return 0;
        }
        return total - (total * percent) / 100;
    }

    def receipt() : string {
        return "items: $items, total: $total";
    }
}

def main() {
    t := new till();
    t.add(5);
    println(t.receipt());
}

tests "till" {
    test "prices add up" {
        t := new till();
        t.add(4);
        t.add(6);
        expect(t.total == 10);
    }

    test "a discount comes off" {
        t := new till();
        t.add(200);
        expect(t.discounted(10) == 180);
    }
}
```

```
sharpc -tests till.sharp -o till_tests -coverage
```

```
till
  ok    prices add up
  ok    a discount comes off

all 2 tests passed

coverage: 56.2% of lines (9 of 16) in 1 file
    till.sharp   56.2%   9 of 16    not run: 11, 19, 22, 28-35
report: coverage/index.html   (for other tools: lcov.info, cobertura.xml)
```

- Your own code is counted. The standard library and the tests are not. A tests build does not
  run `main`, so its lines are among those not run.
- `coverage/index.html` shows each file with the lines that ran in green and the rest in red.
- `-coverage-min 80%` makes the run fail under that percentage.
- In a project: `sharpc -p -tests -coverage`.

Coverage runs on `sdb`, the debugger, so it is slower than a plain run.
[The sdb guide](debugger/doc/sdb.md) has all of it.

The profiler says where the time went. The program times itself while it runs:

<!-- example: guide/bakery -->
```javascript
mod bakery;

def knead(turns: long) : long {
    sum : long = 0;
    for(i : long = 0; i < turns; i++) {
        sum += i;
    }
    return sum;
}

def label(loaf: long) : string {
    return "loaf " + loaf;
}

def bake(loaves: long) : long {
    total : long = 0;
    for(i : long = 0; i < loaves; i++) {
        total += knead(250);
        total += label(i).size();
    }
    return total;
}

def main() {
    total : long = 0;
    for(day : long = 0; day < 3; day++) {
        total += bake(100);
    }
    println("baked $total");
}
```

```
sharpc bakery.sharp -o bakery -profile -run
```

```
baked 9339570

TIMINGS: 0.008 s on the clock, 0.000 s timed on 1 thread; timing a call costs 16 ns, taken out

      own ms   own %     whole ms          calls  own ns/call    waited ms   what
       0.070   18.3%        0.382              1        70062        0.000   platform.kernel#platform.srt_init
       0.068   17.8%        0.068            300          226        0.000   bakery#knead
       0.065   17.1%        0.197              3        21782        0.000   bakery#bake
       0.026    6.9%        0.062            300           88        0.000   bakery#label
...
```

- Every function that ran is listed, the library's too: its calls, its own time, its time with
  what it calls, and the time it stood still waiting for a thread or a lock.
- The table is written when the program ends, so a server needs a way to stop itself.
- `-profile marked` times only what `@profile` stands in front of.
- `-args "orders.json 100"` (with `-run`) gives the program its arguments; a program built with
  `-profile` also writes its table when it is started with `sharp`.

Locks have a profile of their own. `-profile` (and `-profile all`) watches every `lock(x) { }` block of the
program next to timing every function; `-profile locks` only watches the locks, and `-profile marked,locks`
times only what `@profile` marks and watches the locks:

```
sharpc shop.sharp -o shop -profile locks
```

When the program ends it writes, for every place that has a `lock`, how often the block was entered, how
often it had to wait first, and how long it waited and held the lock:

```
locks: 8 place(s) with a lock(), 130 block(s) entered, 59 had to wait first
     entered   waited   wait total     wait max   held total     held max   where
         120       59    450.71 ms     29.72 ms    249.77 ms      2.15 ms   shop#cart.add, line 30
```

A program that is stuck says so: the moment a thread starts waiting for a lock that would never come - two
threads that take two locks in opposite order, for instance - the program writes who waits where, and who
took the lock it waits for:

```
deadlock: 2 fiber(s) wait for each other
  fiber 2 "Thread@4" waits at shop#cart.pay, line 23 for a lock that fiber 1 took at shop#cart.add, line 13
  fiber 1 "Thread@3" waits at shop#cart.add, line 15 for a lock that fiber 2 took at shop#cart.pay, line 21
```

Closing a program that hangs (Ctrl+C) is the dump: it writes the table and lists every thread still waiting
for a lock, for how long, and who holds the lock. Without `-profile` none of this is in the program and
a `lock` costs what it always did.

## 10. Your first window

<!-- example: guide/counter compile -->
```javascript
mod app;

import (
    std.guikit.*
)

class counter base composable {
    count := state(0);

    override def build() : element {
        return column(modifier().fill()) {
            text("count: " + count.value).size(32);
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

```
sharpc counter.sharp -o counter
sharp counter
```

`build()` says what the screen looks like for the state as it is now; the buttons only
change the state, and the screen follows.

The GUI draws through SDL2:

- **Windows** - nothing to install: SDL2 is inside the `sharpgui.dll` that came with Sharp.
- **Raspberry Pi / Debian / Ubuntu** - `sudo apt install libsdl2-dev`

## 11. Your first 3D scene

A scene is a widget, written the way a screen is: the block says what is in it.

<!-- example: guide/scene compile -->
```javascript
mod app;

import (
    std.guikit.*
)

def main() {
    gui.run("Yard", 900, 600, { ->
        return scene {
            camera().orbit();                                   // drag to look round, wheel to zoom
            sun().from(0.6, 0.7, 0.4).shadows();
            ground(30).texture(made_texture("grass", 1), 10);

            cube(1).at(0, 0.5, 0).color(0xD63031FF).spin(40);
            sphere(0.5).at(2, 0.5, 0).color(0xC0C8D0FF).shiny(0.9);
            add(tree(7)).at(0 - 3, 0, 0 - 2);
            group {                                             // a street lamp: moves as one thing
                cylinder(0.06, 2.4).at(0, 1.2, 0).color(0x2D3436FF);
                sphere(0.18).at(0, 2.5, 0).color(0xFFE9A0FF).glow(1);
                lamp().at(0, 2.5, 0).reach(7);
            }.at(3, 0, 2);
        };
    });
}
```

- **Things** are made by words - `cube`, `sphere`, `cylinder`, `cone`, `ground`, `tree`,
  `pine`, `model("file.gltf")` - and what a thing is like is chained onto it: `.at(x, y, z)`,
  `.turn(degrees)`, `.scale(s)`, `.color(0xRRGGBBAA)`, `.texture(path)`, `.shiny(...)`,
  `.spin(...)`, `.click { ... }`.
- **The space**: x to the right, y up, z towards you; one unit is a metre.
- **Colours are numbers**: `0xD63031FF` is red, green, blue and alpha, two hex digits each.
  One kept in a variable needs its type written: `red : long = 0xD63031FF;`.
- **Your own models** come from `.obj`, `.gltf` and `.glb` files; your own shapes from
  `mesh` (corners and triangles). `terrain` makes land from a height function and
  `scatter(thing, count)` strews copies over it.
- **Your own code** runs before every frame in `on_frame { f: frame -> ... }` (the keys, the
  time passed), and ordinary widgets go over the scene with `hud { ... }`.

[`examples/gui/lantern_hunt`](examples/gui/lantern_hunt) is a complete small game built
from these; `stdlib/std/guikit/words3d.sharp` lists the words of a scene, and
`stdlib/std/guikit/three/pieces.sharp` the pieces shapes are made of.

Scenes are drawn with OpenGL, which every PC has; on a Raspberry Pi it is OpenGL ES 2.

## 12. Calling a C library

A Sharp program can call the functions of any C library directly. List them in an `extern`
block, each without a body and under its C name:

<!-- example: guide/c_library -->
```javascript
mod app;

import ( std.c )

extern "c" {
    def strlen(text: string) : c_size;
    def qsort(items: int[], count: c_size, width: c_size, compare: (pointer, pointer)(c_int));
}

def main() {
    println("strlen says " + strlen("hello, C"));

    numbers := new int[] { 42, 7, 19, 3 };
    qsort(numbers, 4, 4, { a: pointer, b: pointer ->
        return c_memory.view(a, 4).int32_at(0) - c_memory.view(b, 4).int32_at(0);
    });
    print("sorted by C: ");
    println(numbers);
}
```

<!-- output: guide/c_library -->
```
strlen says 8
sorted by C: [3, 7, 19, 42]
```

- **`extern "c"`** is C's own library, the functions every C program has. Any other name is a
  library file: `extern "SDL2" { ... }` opens `SDL2.dll` on Windows and `libSDL2.so` on Linux.
  `c_library("sdl", "path/or/name")` says which file a name is, and so does the `native` block of a
  project's `settings.json`: list the file in `libraries` (`"windows": { "libraries": [ "libs/SDL2.dll" ] }`)
  and `extern "SDL2"` finds it by its base name. A listed file that is not there is an error at build time.
- **The types** are C's by their C names: `c_int`, `c_float`, `c_double`, `c_size`, `pointer`
  (an address) and so on. A `string` is handed over as a C string, an array of numbers as
  the address of its items.
- **A C struct** is a class based on `c_struct` whose fields are the members. Written as a
  parameter it travels by value; written with a `?` it is a pointer, and what C writes
  through it is in your object after the call.
- **A function** can be handed to C, as `qsort` is handed the comparison above.
- **When something is wrong** - the library is not found, the function is not in it - the
  message lists what was looked for. A crash inside C names the C function, how it was
  declared and what it was handed.

[`compiler/doc/extern.md`](compiler/doc/extern.md) has all of it.

### Your own C++, and other people's packages

One `native` block in `settings.json` says where a project's C++ is, what it links, and which ready-made
libraries it brings - the same block in a program and in a package:

```json
"native": {
  "sources": [ "src/cpp" ],
  "flags": [ "-O2", "-Isrc/include" ],
  "libraries": [ "m", "libs/vendor.dll" ],
  "windows": { "libraries": [ "ws2_32" ] },
  "linux":   { "arm": { "flags": [ "-DUSE_GPIO" ] } }
}
```

`sources` are C++ folders, built with the project (`sharpc -p` writes the library of every `native "group" { }` of
the program; the C++ compiler is found, or named with `"cxx": "..."` or `-cxx`). `flags` are written as on the
command line. In `libraries` a bare name is a system library to link (`"m"` is `-lm`) and a path to a `.dll` / `.so` /
`.dylib` is a ready-made library that `extern "vendor"` finds by its base name. The blocks `windows` / `linux` / `mac`
and `x86` / `arm` hold the same keys and count only on that system or processor (and nest: `"linux": { "arm": { } }`).

A **package** is someone else's Sharp library, a GitHub repository brought in by `hone` (`hone search json` looks
through the index of packages, `hone install owner/name` puts one on the machine, `hone add owner/name` into the project):
`settings.json` lists it under `packages` with a version or a range (`1.2.x`, `^1.2`), `hone` writes the exact version
it chose into `packages.lock`, and `sharpc -p`
builds the project with it - from the packages folder of this machine, never from the network. Every build checks that each package from that folder is the very code `hone` locked (its hash is in `packages.lock`) and stops if it is not (`run: hone install`); a linked folder is your working copy and is not checked. `"kind": "package"`
in a settings.json makes the project itself a package (no `main`; its tests run with `-tests`). A package's own C++ becomes `<repository name>.dll` / `.so` beside the program (`load_library(program_folder() + "/yaml")`). [`doc/HONE.md`](doc/HONE.md)
has all of it.

## 13. Annotations

An annotation is a name with a few values that you put in front of a class, a field or a
function. It does nothing by itself: code reads it back and decides what it means - which
fields to leave out of a file, what a field is called there, which functions answer a request.

<!-- example: guide/annotations -->
```javascript
mod app;

import ( std.reflect )

annotation ignore on field
annotation column(name: string = "", optional: bool = false) on field

class user {
    @column("user_name")
    name : string = "ann";

    @column(optional: true)
    nickname : string = "";

    @ignore
    session : string = "s-1";

    @deprecated("use the field `name`")
    def display_name() : string { return name; }
}

def main() {
    someone := new user();
    shape := reflect.of<user>();

    // read them back: what to call each field, and what to leave out
    foreach(field in shape.fields()) {
        if(field.has<ignore>()) { continue; }
        label := field.name;
        with(field.find<column>()) as how {
            if(how.name != "") { label = how.name; }
            if(how.optional) { label = label + " (optional)"; }
        }
        println(label + " = \"" + field.text(someone) + "\"");
    }

    // change them while the program runs
    session := shape.field("session")!!;
    session.remove<ignore>();
    session.annotate(new column("sid", false));
    println("session is now written as " + session.find<column>()?.name);

    println(someone.display_name());
}
```

```
warning[W1050]: `user.display_name` is deprecated: use the field `name`
```

<!-- output: guide/annotations -->
```
user_name = "ann"
nickname (optional) = ""
session is now written as sid
ann
```

What that used:

| | |
|---|---|
| `annotation column(name: string = "", optional: bool = false) on field` | declares one, at the top of a file: its values with their defaults, and where it may go (`class`, `interface`, `enum`, `field`, `function`, `param`, `test`; without `on`: everywhere) |
| `@column("user_name")` | puts one on what follows. The values are known when the program is compiled: text, numbers, `true` / `false`, a value of an enum, an array of them, a function |
| `@column(optional: true)` | values by name instead of by position - the way to leave out one that has a default. All by name or all by position, not mixed |
| `@module#name` | when two modules have an annotation of the same name |
| `field.has<ignore>()`, `field.find<column>()` | is it there; the annotation itself, or null. Its values are fields: `how.name`. The same on a class (`reflect.of<user>()`) and a function |
| `annotate(new column("sid", false))`, `remove<ignore>()` | put one on, take one off, while the program runs. Here every value is written: defaults are for `@column` |
| `@deprecated("...")`, `@suppress("W1036")`, `@keep` | three the compiler itself acts on: a warning wherever it is used; no such warning inside; kept in the program although nothing uses it. `@profile` and `@unoptimized` are the others |

Putting the same annotation on twice, or one where its `on` does not allow it, is a compile
error with `@`, and an `illegal_state_exception` with `annotate`.

One thing to know: a program holds only what it uses, and an annotation is not a use. A
function that nothing calls - one that is only ever found by its annotation - is left out, and
the compiler says so. `@keep` in front of it keeps it.

The library is built on them: `@json` on a class gives it `to_json()` and a way back (std.json), and
`@api` turns an interface into a web client, or with `@server` a server (std.net.api).

## 14. Where to go next

- The [README](README.md) shows what sets Sharp apart: dependency injection in the
  language, a mock the compiler writes and a test, in one small program.
- [The GUI guide](doc/gui_guide.md) goes through screens, layout, widgets, view models and
  UI tests; [the sdb guide](debugger/doc/sdb.md) covers the debugger and code coverage.
- [hone](doc/HONE.md) adds other people's libraries to a project (`hone install owner/name`, then `hone add` in the project) and manages Sharp versions.
- [The change list](doc/CHANGELIST.md) says what changed in each version. The library's manuals are in [`doc`](doc):
  databases and Keystone, HTTPS and networking, cryptography, compression, logging and more.
- [`examples`](examples) has sample programs; [`examples/gui`](examples/gui) goes from a
  to-do list to a full task manager, and to a 3D game.
- [`tests/suite`](tests/suite) has the language's own tests: a small, commented file per language
  feature and library, in folders - the quickest way to see how something is written.
- [`tools/clion-plugin`](tools/clion-plugin) is an editor plugin for CLion and IntelliJ IDEA.
- [`build-scripts/README.md`](build-scripts/README.md) explains how to build Sharp itself,
  run its tests and make a release.

#### If the compiler misbehaves

```
sharpc --unoptimized file.sharp -o name
```

uses a second copy of the same compiler that was built without the optimizer. If that one
works where the normal one does not, you have found a bug worth reporting.
