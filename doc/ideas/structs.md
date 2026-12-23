# Structs (value types)

**Status: design, 2026-12-21, parked the same day.** Nothing is built. The design was settled far enough to see its size
(the VM return operand, reflection, JSON, the debugger, mocks and the plugin all need work), so the `@packed` generator
goes first, as a library with no compiler or VM change. This document is kept for when that is measured and the language
feature is worth its cost. Born from the `@packed` experiment (a generator that keeps many records
as a few arrays instead of one heap object each). The generator showed what the layout buys; a language-level `struct`
gives the same layout with ordinary syntax and ordinary rules, and no view objects.

## Why

A class instance is an object on the heap; a field that is another class is a pointer to another object. `p.data.prices.usd`
follows three pointers, one after another, and a million of them are a million separate objects. A struct is a value with
no identity: it lives inside whatever holds it. A struct that holds structs is one flat block, and an array of structs is
a few arrays. `p.data.prices.usd` becomes one read at a fixed place, and a million records are not a million objects.

## What is locked in

These are decided. The rest of the document is what is not.

### Declaring

```
struct vertex {
    x : double;
    y : double;
    z : double;

    vertex(x: double, y: double, z: double) { self->x = x; self->y = y; self->z = z; }
    def length() : double { return sqrt(x * x + y * y + z * z); }
}

readonly struct money { cents : long; currency : int; }
```

- The keyword is `struct`, and a struct is written like a class: fields, constructors, functions.
- **Mutable by default.** `readonly struct` makes every field read-only after the struct is made. `readonly` is a
  reserved word only directly in front of `struct`; everywhere else it is an ordinary name.
- **Functions and constructors are allowed. Nothing is virtual.** A struct has no function without a body, no `virtual`,
  no `override`, so there is never a base that a struct must complete. There are no interfaces on structs.
- **`self` is the struct itself**, not a copy: `v.scale(2.0)` changes `v` where it lives (a variable, a field, an array
  element). Calling a function that changes `self` on a temporary (`make_vertex().scale(2.0)`) is a compile error, since
  the change would be lost. A `readonly struct` has no such functions.
- Fields and functions can be `public`, `private` or `protected`, as in a class (`protected` is for a struct that names
  this one as its `base`).
- A struct has no constructor without arguments. Its zero value (below) is always the one with every field at its
  default.

### Value rules

- **Assignment and calls copy.** `b := a` gives `b` its own values; passing a struct gives the function its own copy.
- A copy is **shallow**: a field that holds a class (a `string` or an array included) copies the reference, not the
  object. Two copies of a struct share whatever their references point to.
- `==` compares the values field by field.
- Assigning to a field of a temporary copy (`list_of_structs.get(3).x = 5`) is a compile error, with a message that says
  what to write instead.
- **No `null`, and no nullable struct** (`vertex?` is an error). Someone who needs one puts the struct in a class field
  and makes that field nullable.
- A struct may hold numbers, structs, strings, arrays and classes. A class may hold structs. A struct cannot hold itself,
  directly or through another struct. It can hold an array or a list of its own type, because that is a reference.
- **No `ref` in the first version.** To share one struct between several places, put it in a class, or in an array of
  size 1 and pass the array. A function on the struct (`v.scale(2.0)`) already changes it where it lives.

### Default values and `unsafe`

A struct made by `new vertex[10]` is made without running any constructor (as in Go and C#); every field starts at its
default:

| Field type | Starts as |
|---|---|
| number | 0 |
| `bool` | false |
| `string` | the one shared empty string |
| array | one shared empty array of length 0 |
| nullable class | `null` |
| non-nullable class (not a string or an array) | none: see below |

- A struct without `unsafe` may hold only fields that have a default above, and other such structs. A non-nullable class
  field is a compile error, and the message says to make the field nullable or mark the struct `unsafe`. So `new T[n]`
  and every other zero-filled struct is always valid.
- **`unsafe struct`** may hold non-nullable classes. The compiler does not check them: the author makes sure they are set
  before they are read. `unsafe` is a reserved word only directly in front of `struct` (`unsafe readonly struct` is
  allowed), and an ordinary name everywhere else. It does not exist in the language yet.

### What the compiler does about the cost of copying

The programmer sees copying; the compiler makes it cheap, in this order:

1. A small struct is passed in registers: the copy costs nothing.
2. A function that only reads its struct argument (does not change it, does not keep it, and the caller does not change it
   during the call) is handed a hidden reference: no copy. This builds on the escape analysis the optimizer has.
3. Only a function that changes or keeps its struct gets a real copy.

No copy-on-write, and no cached object with a "changed" bit: both bring back identity and shared state.

### Layout

- A struct that holds structs is one flat block: nested structs are flattened into their leaf fields.
- **An array of structs is a hidden object holding one ordinary array per kind of field**: one for whole numbers, one
  for doubles, one for references (strings, arrays, classes). The collector scans the reference array like any other and
  ignores the number arrays, so nothing changes in the VM or the collector. `customer[]` is a reference to that object,
  which is an ordinary object and holds the length; `sizeof`, passing the array and `list<customer>` need no special case.
- `customers[i].account.address` is one read at index `i` in one array, however many structs are nested. Each reference
  crossed costs one more read: `customers[i].account.address.pobox.number` is two, one for the `address` reference and
  one inside the object it points to, where the struct sits inline in the class's fields.
- A struct in a class is stored inside that class's object, in its fields. A struct in a local variable is one slot per
  leaf field.
- Per kind against one array per field is confirmed by measurement before it is built (the packed benchmark is the
  baseline); an interleaved block would need a map of the reference words in the collector, which is a VM change.

### Calls

- A struct argument is simply several parameter slots.
- A result of several slots: the existing return instructions (`RETURNVAL_S`, `RETURNOBJ_S`) get one more operand, the
  number of slots, and it defaults to 1, so every existing return is unchanged. The instruction copies that block to
  `fp[0..n-1]` and the caller reads `n` slots. The JIT knows `n` when it compiles, so it emits `n` plain moves, with no
  loop for a small struct. Returning a struct allocates nothing, so it should be as fast as returning an object or faster.
- **Static and instance functions return a struct the same way.** Slot 0 stays what it is today; there is no building
  the result in place in slot 0 and no other special case.
- A function the optimizer inlines needs none of this.

### Annotations

- Annotations can be put on structs and on their fields. An annotation applies to a struct only if its declaration says
  `on struct`, as one says `on class` today.
- A generator may change a struct (add a field, add a function), and the struct then has it. The struct rules still hold
  for what a generator makes: a generated function with no body or a virtual one is an error, as is a nullable struct.

### Inheritance

- `struct B base A { ... }` is allowed, with the syntax of classes. It shares A's fields and functions with B (A's fields
  come first); it is a convenience to write and read, not a type hierarchy under the hood.
- **A `B` is not an `A`.** A `B` cannot be assigned to an `A` variable, passed where an `A` is expected, or cast to one:
  the structs are flat, and B only borrows A's fields and functions to use them.
- A struct cannot have a class as its base, and a class cannot have a struct as its base.

### Generics

- Generic structs are supported from the first version: `struct pair<a, b> { first : a; second : b; }`.
- Generics already make one copy of a class per list of type arguments (`generic_classes.sharp`: the same as C++
  templates), so `list<vertex>` is a class of its own whose array is a `vertex[]`, and `pair<a, b>` is one struct per use.
  Nothing new is needed for a generic struct to be laid out flat.
- **`list[i].x = 5` on a list of structs is a compile error**, because `list[i]` is a function that returns a copy and the
  write would be lost. The message says to read it into a variable, change it, and store it back. (`array[i].x = 5` is
  fine: it is a path into the array, not a call.)

### Other value rules

- **A struct is not an object**, as a plain number is not one today (`long` does not convert to `object`; the compiler
  says what carries the number is not an object a program gets to hold). A struct cannot be given to an `object`,
  cannot be cast to one, and cannot be locked. Someone who needs an object puts the struct in a class field.
- `as` on a struct is a compile error. `is` is allowed and is decided at compile time, like the other decided type tests. It is true only for the exact type:
`b is A` is false for `struct B base A`, as in Go, where embedding is not an "is" (C++ is the one that slices a B into an A).
- A struct captured by a lambda lives in the closure object, like any captured variable.
- **Static fields and functions** of a struct behave exactly like static members of a class (a global of the program).

### Other decisions

- Loops over a struct array are ordinary array loops; no change to `foreach`.
- The Sharp plugin for CLion is updated with the language, last (the keywords, the grammar, highlighting, completion).
- The aim is **no change to the collector or the layout of objects**. The one VM change expected is the slot count on the
  returns above, in the interpreter, the x64 JIT, the ARM JIT and the kind checker.
- The `@packed` generator is kept as a reference and a benchmark baseline, and is not added to the standard library.

## What is not decided

### Calls: two things to read in the code

- Who takes the arguments off the stack after a result of several slots (the call or the caller), and that the caller's
  frame counts the extra result space.
- How the collector and the kind checker tell a reference slot from a number slot, since one result can mix them (a
  struct with a string and a number): per-slot kinds, or references ordered first.

### Library and tools

- **Reflection, `std.export`, JSON:** a struct is not an object, so the interfaces that take or return `object` cannot
  hold a struct value. Likely answer: generators written per struct type (annotations are allowed on structs) and
  reflection by the path of leaf fields on the owning class; no struct value ever becomes an `object`. How a struct that
  the compiler did not write the code for (from a library) is rebuilt is part of this.
- **The debugger:** a struct variable is a range of slots and a struct array element is a row across the hidden arrays;
  the debug information needs to say which field is which slot.
- **Mocks and tests:** a struct cannot be mocked (nothing is virtual), and one inside a mocked class is just part of the
  class's fields; what a mocked function that returns a struct stores is to be read (the mock library may go through
  `object`).
- The profiler, the text of the new errors and their codes.

### Other

- **Parked:** passing a struct to C code (`extern`): a struct laid out like a C struct would make calls to C simpler, and
  the layout decision above decides whether that is possible.
- `ref` and `in` parameters: later, if at all.

## Plan

0. **This document, and a survey** of every place in the compiler that knows what a class is, with what each needs for
   structs; the two things to read in the VM; the layout decision by measurement. No compiler change.
1. **Front end**: the declaration, the rules and their errors, `readonly`, `unsafe`, `base`, annotations on structs, tests
   per rule.
2. **Lowering**: locals, fields and arrays; the flat reads and writes.
3. **Calls**: arguments and results (the return operand); the copy-removal passes of the optimizer.
4. **Generics and the library**: `list<vertex>`, `map<k, vertex>`, reflection, serialization, mocks.
5. **Tools and documentation**: the plugin, the debugger, the language page with an example run as shown, the change list.
6. **Measurement**: the packed benchmark rewritten with structs, against objects, `@packed`, Java and Go.

Each phase has its targeted tests, and a clean run of the whole suite before the next one starts; the feature has a switch
to turn it off, like the optimizer's.
