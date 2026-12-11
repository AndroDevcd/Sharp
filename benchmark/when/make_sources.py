#!/usr/bin/env python3
"""
Writes when_numbers.sharp and when_numbers.c: the same choices between many ways, in Sharp
(`when`, `if` / `else if`) and in C (`switch`, and what C has where it has no `switch`), so the
two can never drift apart.

    python3 benchmark/when/make_sources.py

Each test walks an array of a million items again and again and makes one choice per item.
Every way does a little different arithmetic on one running total. The items come from one
small generator (the same in both languages), and every test is run on two arrays:

    mixed       every item drawn on its own: the processor cannot guess the next way, and
                each choice pays for a wrong guess - in C too
    steady      each item 256 times in a row: the processor guesses right nearly always, and
                what is left is the instructions on the way there

The tests:

    dense 40    `when` over the numbers 0 .. 39, one clause each      (a bytecode interpreter's loop)
    dense 8     ... 0 .. 7                                            (a short one: nothing may get slower)
    sparse 32   ... 32 numbers far apart, and an `else` taken one time in eight
    groups 24   ... 0 .. 23, three to a clause                        (`1, 2, 3 -> ...`)
    values 24   ... 0 .. 23, where every clause only gives a number   (`3 -> { n = 17; }`)
    if 24       the numbers 0 .. 23 as `if(n == 0) ... else if(n == 1) ...`
    enum 16     `when` over the 16 values of an enum                  (C: a `switch` over an enum)
    text 16     `when` over 16 words, and an `else` taken one time in nine   (C: `strcmp` after `strcmp`)
    types 12    `when { s is circle -> ... }` over 12 classes         (C: a `switch` over a tag in the struct)
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
SPARSE = [3, 17, 64, 101, 200, 404, 500, 777, 1000, 1024, 2048, 3000, 4096, 5000, 6500, 8080,
          9999, 12000, 15000, 20000, 25000, 32768, 40000, 50000, 65535, 70000, 80000, 90000,
          100000, 250000, 500000, 1000000]
WORDS = ["get", "put", "post", "delete", "head", "options", "patch", "trace", "connect", "accept",
         "content", "length", "encoding", "language", "location", "cookie",
         "nothing", "unknown"]                  # the last two are in no clause
VALUES = [17, 4, 99, 250, 31, 8, 1000, 77, 5, 640, 12, 3, 81, 444, 29, 60, 7, 512, 93, 2, 38, 150, 11, 86]
INPUTS = [("mixed", 1), ("steady", 256)]      # name, how many times in a row an item stands
SIZE = 1048576       # items in an array
ROUNDS = 24          # times they are walked: 25 million choices a line
MASK = 16777215

# name, how many different numbers the generator gives (0: the far-apart ones)
TESTS = [("dense_40", 40), ("dense_8", 8), ("sparse_32", 0), ("groups_24", 24), ("values_24", 24),
         ("if_24", 24), ("enum_16", 16), ("text_16", 18), ("types_12", 12)]


def body(i):
    """the arithmetic of way i, the same text in both languages"""
    c = 3 + 2 * i
    kinds = [
        f"total = (total + x + {c}) & {MASK};",
        f"total = (total ^ (x + {c})) & {MASK};",
        f"total = (total + (x >> 1) + {c}) & {MASK};",
        f"total = (total * 3 + {c}) & {MASK};",
    ]
    return kinds[i % 4]


OTHERWISE = f"total = (total + 1) & {MASK};"


def clauses_of(name):
    if name == "dense_40": return [[k] for k in range(40)]
    if name == "dense_8": return [[k] for k in range(8)]
    if name == "sparse_32": return [[v] for v in SPARSE]
    return [[k, k + 1, k + 2] for k in range(0, 24, 3)]


# ---------------------------------------------------------------------------------------- Sharp

def sharp_function(name):
    out = []
    kind = {"enum_16": "op[]", "text_16": "string[]", "types_12": "shape[]"}.get(name, "_int64[]")
    out += [f"def {name}(items: {kind}, rounds: _int64) : _int64 {{",
            "    total : _int64 = 0;",
            "    size : _int64 = sizeof(items);",
            "    for(round : _int64 = 0; round < rounds; round++) {",
            "        for(x : _int64 = 0; x < size; x++) {"]
    pad = "            "
    if name == "values_24":
        out.append(pad + "n : _int64 = 0;")
        out.append(pad + "when(items[x]) {")
        for i, v in enumerate(VALUES):
            out.append(pad + f"    {i} -> {{ n = {v}; }}")
        out.append(pad + "    else -> { n = 1; }")
        out.append(pad + "}")
        out.append(pad + f"total = (total + n + x) & {MASK};")
    elif name == "if_24":
        out.append(pad + "n : _int64 = items[x];")
        for i in range(24):
            start = "if" if i == 0 else "else if"
            out.append(pad + f"{start}(n == {i}) {{ {body(i)} }}")
        out.append(pad + f"else {{ {OTHERWISE} }}")
    elif name == "enum_16":
        out.append(pad + "when(items[x]) {")
        for i in range(16):
            out.append(pad + f"    op.v{i} -> {{ {body(i)} }}")
        out.append(pad + f"    else -> {{ {OTHERWISE} }}")
        out.append(pad + "}")
    elif name == "text_16":
        out.append(pad + "when(items[x]) {")
        for i in range(16):
            out.append(pad + f"    \"{WORDS[i]}\" -> {{ {body(i)} }}")
        out.append(pad + f"    else -> {{ {OTHERWISE} }}")
        out.append(pad + "}")
    elif name == "types_12":
        out.append(pad + "s : shape = items[x];")
        out.append(pad + "when {")
        for i in range(12):
            out.append(pad + f"    s is shape_{i} -> {{ {body(i)} }}")
        out.append(pad + f"    else -> {{ {OTHERWISE} }}")
        out.append(pad + "}")
    else:
        out.append(pad + "when(items[x]) {")
        for i, values in enumerate(clauses_of(name)):
            out.append(pad + f"    {', '.join(str(v) for v in values)} -> {{ {body(i)} }}")
        out.append(pad + f"    else -> {{ {OTHERWISE} }}")
        out.append(pad + "}")
    out += ["        }", "    }", "    return total;", "}", ""]
    return out


def sharp():
    out = ["mod app;", "", "import ( std.io, std.time )", "",
           "/**",
           " * Choices between many ways (written by make_sources.py - change that, not this).",
           " * Prints for each test the time of one choice in hundredths of a nanosecond and a check number.",
           " */", "",
           "enum op { " + ", ".join(f"v{i}" for i in range(16)) + " }", "",
           "class shape { }"]
    out += [f"class shape_{i} base shape {{ }}" for i in range(12)]
    out.append("")
    for name, count in TESTS:
        out += sharp_function(name)
    out += ["def numbers_for(count: _int64, run: _int64) : _int64[] {",
            f"    sparse := new _int64[] {{ {', '.join(str(v) for v in SPARSE)} }};",
            f"    made := new _int64[{SIZE}];",
            "    seed : _int64 = 12345;",
            "    pick : _int64 = 0;",
            f"    for(i : _int64 = 0; i < {SIZE}; i++) {{",
            "        if(i % run == 0) {",
            "            seed = (seed * 1103515245 + 12345) & 2147483647;",
            "            pick = seed >> 16;",
            "        }",
            "        if(count > 0) { made[i] = pick % count; }",
            "        else if(pick % 8 == 0) { made[i] = 7; }",
            "        else { made[i] = sparse[(pick >> 3) % 32]; }",
            "    }",
            "    return made;",
            "}", "",
            "/** a text made while the program runs (not the literal's own object) */",
            "def joined(first: string, rest: string) : string { return first + rest; }", "",
            "def ops_for(numbers: _int64[]) : op[] {",
            "    pool := new op[] { " + ", ".join(f"op.v{i}" for i in range(16)) + " };",
            f"    made := new op[{SIZE}];",
            f"    for(i : _int64 = 0; i < {SIZE}; i++) {{ made[i] = pool[numbers[i]]; }}",
            "    return made;",
            "}", "",
            "def words_for(numbers: _int64[]) : string[] {",
            "    pool := new string[] { " + ", ".join(f'joined("{w[:2]}", "{w[2:]}")' for w in WORDS) + " };",
            f"    made := new string[{SIZE}];",
            f"    for(i : _int64 = 0; i < {SIZE}; i++) {{ made[i] = pool[numbers[i]]; }}",
            "    return made;",
            "}", "",
            "def shapes_for(numbers: _int64[]) : shape[] {",
            "    pool := new shape[] { " + ", ".join(f"new shape_{i}()" for i in range(12)) + " };",
            f"    made := new shape[{SIZE}];",
            f"    for(i : _int64 = 0; i < {SIZE}; i++) {{ made[i] = pool[numbers[i]]; }}",
            "    return made;",
            "}", "",
            "def main() {",
            f"    rounds : _int64 = {ROUNDS};"]
    for name, count in TESTS:
        for how, run in INPUTS:
            items = {"enum_16": "ops_for(numbers)", "text_16": "words_for(numbers)",
                     "types_12": "shapes_for(numbers)"}.get(name, "numbers")
            out += ["    {",
                    f"        numbers := numbers_for({count}, {run});",
                    f"        items := {items};",
                    f"        {name}(items, 1);",
                    "        started : decimal = system_clock.instance.nanos();",
                    f"        check : _int64 = {name}(items, rounds);",
                    f"        one : decimal = (system_clock.instance.nanos() - started) / (rounds * {SIZE});",
                    f'        println("{name} {how} " + ((one * 100) as _int64) + " /100 ns " + check);',
                    "    }"]
    out.append("}")
    return "\n".join(out) + "\n"


# ---------------------------------------------------------------------------------------- C

def c_function(name):
    kind = {"text_16": "const char **", "types_12": "struct shape **"}.get(name, "const int64_t *")
    out = [f"__attribute__((noinline)) static int64_t {name}({kind}items, int64_t rounds) {{",
           "    int64_t total = 0;",
           "    for(int64_t round = 0; round < rounds; round++) {",
           f"        for(int64_t x = 0; x < {SIZE}; x++) {{"]
    pad = "            "
    if name == "values_24":
        out.append(pad + "int64_t n = 0;")
        out.append(pad + "switch(items[x]) {")
        for i, v in enumerate(VALUES):
            out.append(pad + f"    case {i}: {{ n = {v}; break; }}")
        out.append(pad + "    default: { n = 1; }")
        out.append(pad + "}")
        out.append(pad + f"total = (total + n + x) & {MASK};")
    elif name == "if_24":
        out.append(pad + "int64_t n = items[x];")
        for i in range(24):
            start = "if" if i == 0 else "else if"
            out.append(pad + f"{start}(n == {i}) {{ {body(i)} }}")
        out.append(pad + f"else {{ {OTHERWISE} }}")
    elif name == "text_16":
        out.append(pad + "const char *w = items[x];")
        for i in range(16):
            start = "if" if i == 0 else "else if"
            out.append(pad + f"{start}(strcmp(w, \"{WORDS[i]}\") == 0) {{ {body(i)} }}")
        out.append(pad + f"else {{ {OTHERWISE} }}")
    else:
        subject = "items[x]->tag" if name == "types_12" else "items[x]"
        clauses = clauses_of(name) if name in ("dense_40", "dense_8", "sparse_32", "groups_24") else \
            [[k] for k in range(16 if name == "enum_16" else 12)]
        out.append(pad + f"switch({subject}) {{")
        for i, values in enumerate(clauses):
            labels = " ".join(f"case {v}:" for v in values)
            out.append(pad + f"    {labels} {{ {body(i)} break; }}")
        out.append(pad + f"    default: {{ {OTHERWISE} }}")
        out.append(pad + "}")
    out += ["        }", "    }", "    return total;", "}", ""]
    return out


def c():
    out = ["/* Choices between many ways (written by make_sources.py - change that, not this). */",
           "#include <stdio.h>", "#include <stdint.h>", "#include <string.h>", "#include <time.h>", "",
           "struct shape { int64_t tag; };", ""]
    for name, count in TESTS:
        out += c_function(name)
    out += [f"static const int64_t sparse[32] = {{ {', '.join(str(v) for v in SPARSE)} }};",
            f"static int64_t made[{SIZE}];",
            f"static const char *words[{SIZE}];",
            f"static struct shape *shapes[{SIZE}];",
            "static char pool_words[18][16];",
            "static struct shape pool_shapes[12];",
            "static const char *all_words[18] = { " + ", ".join(f'"{w}"' for w in WORDS) + " };",
            "static void numbers_for(int64_t count, int64_t run) {",
            "    int64_t seed = 12345;",
            "    int64_t pick = 0;",
            f"    for(int64_t i = 0; i < {SIZE}; i++) {{",
            "        if(i % run == 0) {",
            "            seed = (seed * 1103515245 + 12345) & 2147483647;",
            "            pick = seed >> 16;",
            "        }",
            "        if(count > 0) { made[i] = pick % count; }",
            "        else if(pick % 8 == 0) { made[i] = 7; }",
            "        else { made[i] = sparse[(pick >> 3) % 32]; }",
            "    }",
            "}",
            "static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e9 + t.tv_nsec; }",
            "",
            "int main(void) {",
            f"    int64_t rounds = {ROUNDS};",
            "    for(int i = 0; i < 18; i++) { strcpy(pool_words[i], all_words[i]); }",
            "    for(int i = 0; i < 12; i++) { pool_shapes[i].tag = i; }"]
    for name, count in TESTS:
        for how, run in INPUTS:
            items = "made"
            fill = ""
            if name == "text_16":
                items = "words"
                fill = f"        for(int64_t i = 0; i < {SIZE}; i++) {{ words[i] = pool_words[made[i]]; }}"
            if name == "types_12":
                items = "shapes"
                fill = f"        for(int64_t i = 0; i < {SIZE}; i++) {{ shapes[i] = &pool_shapes[made[i]]; }}"
            out += ["    {", f"        numbers_for({count}, {run});"]
            if fill: out.append(fill)
            out += [f"        {name}({items}, 1);",
                    "        double started = now();",
                    f"        int64_t check = {name}({items}, rounds);",
                    f"        double one = (now() - started) / (rounds * {SIZE}.0);",
                    f'        printf("{name} {how} %lld /100 ns %lld\\n", (long long)(one * 100), (long long)check);',
                    "    }"]
    out += ["    return 0;", "}"]
    return "\n".join(out) + "\n"


with open(os.path.join(HERE, "when_numbers.sharp"), "w", newline="\n") as f:
    f.write(sharp())
with open(os.path.join(HERE, "when_numbers.c"), "w", newline="\n") as f:
    f.write(c())
print("written: when_numbers.sharp, when_numbers.c")
