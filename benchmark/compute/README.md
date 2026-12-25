# The compute suite: is Sharp fast, or only fast at what it was tuned for?

Twenty programs, each written the same plain way in C, Java, JavaScript (Node) and Sharp, and none of them a
program Sharp's compiler or VM was ever tuned against. `python3 run.py` builds them, checks that all four print the
same result, times them, and writes one table.

    python3 benchmark/compute/run.py                    every program, every language that is installed
    python3 benchmark/compute/run.py richards havlak    only these programs
    LANGS="sharp java" python3 benchmark/compute/run.py only these languages (C is the reference: always run)

## Why these programs

The programs the repository already measures (benchmark/game, benchmark/kostya) have been looked at while the
optimizer and the JIT were written: a language can be very fast at the programs it was shaped around and ordinary
everywhere else. These were chosen so that this cannot be the reason for the result:

- twelve are the programs of **Are We Fast Yet** (Marr, Daloze, Mössenböck: "Cross-Language Compiler Benchmarking",
  2016), a set made to compare language implementations with the same code in every language: seven small ones
  (sieve, queens, towers, permute, bounce, list, storage) and five that behave like real programs - richards (an
  operating system's scheduler), deltablue (a constraint solver), havlak (loops found in a flow graph), cd (collision
  detection of aircraft) and json (a JSON parser written in the language itself);
- eight are well-known kernels of other kinds: brainfuck (an interpreter), matmul, sha256 (bit arithmetic),
  levenshtein (a table filled from two texts), sort (merge sort and heap sort of numbers), dijkstra (shortest
  paths with a heap), wordfreq (a map from text to numbers) and lzw (compression with a growing dictionary).

About half of them are number loops and half are objects, calls through interfaces and collections.

## The rules (fixed before the first run)

1. THE SAME ALGORITHM, WRITTEN PLAINLY, in all four: the ordinary features of each language (classes, interfaces,
   the language's own list and map where the program is about using one), no trick that only one of them has, no
   hand tuning for any of them. Where the original is object-oriented, the C version uses structs and function
   pointers for what the others do with classes and interfaces.
2. THE SAME RESULT: every program ends with `result: <number>`, and the number is the same in all four languages,
   or the program is not timed.
3. THE FIRST RESULT IS THE RESULT: a program is not changed after it was timed because one language did badly.
   What a language loses is in the table like what it wins.
4. TWO TIMES A PROGRAM, because a language that compiles while it runs is judged unfairly by either one alone:
   `whole` - the whole run, from start to exit; and `steady` - one round of the work once the program is warm (the
   middle value of the second half of its rounds).
5. SEVERAL RUNS, and the table shows how far they are apart.

## How a program is written (every one of them)

    <program> <rounds>

runs the work `rounds` times, prints one line a round and one at the end:

    round 1: 18342          microseconds this round took, measured by the program itself with a steady clock
    round 2: 17901
    ...
    result: 669171001       what the LAST round computed: the number the four languages must agree on

The work of a round starts from nothing each time (what a round builds, it builds again), and the size of the
work is a constant in the source, the same in all four. `programs.txt` says how many rounds each program is run for.

    <name>/<name>.c        C17, built `gcc -O2 -std=gnu17` (the clock is POSIX's)
    <name>/<name>.java     one file, the public class named <name> (Java 21, `javac`, run `java -cp`)
    <name>/<name>.js       Node, no packages
    <name>/<name>.sharp    `mod main;`, built `sharpc -O`

`sieve` is the smallest and shows the shape.

## What the table says

For every program and language: `whole` and `steady` in milliseconds, and each as a multiple of C. Below it, for
Sharp against each other language: on how many programs it is faster, and the middle and the whole range of
`their time / Sharp's time`. Results are kept in `results/` (`results.json`, `results.md`).
