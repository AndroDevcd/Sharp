#!/bin/bash
# PACKAGES AND THE NATIVE BLOCK, END TO END (compiler/packages.sharp, compiler/native_build.sharp, doc/HONE.md)
#
# `hone` (the package manager) puts packages in a cache and writes packages.lock / packages.local beside a
# project's settings.json; the compiler reads them and never uses the network. Here the cache is
# tests/packages/cache (copied, HONE_CACHE pointing at the copy), the lock files are written by this script, and
# no test needs the internet or hone.
#
#   1  a program uses a package from the cache (the lock alone), also one that needs another one
#   2  a link (packages.local) wins over the cache - for the project and for the other packages
#   3  a package that is not in the cache: the error, and nothing is built
#   4  a project of kind "package": no main, a plain build writes no program, its tests run
#   5  `required` blocks: a package that cannot work on this machine is refused with the reason
#   6  `sharp` newer than this compiler: refused
#   7  the flat native block: a package's C++ built as its own library, the project's flags then the package's,
#      the blocks of this system and this processor applied and the others ignored, a header found with -I
#   8  a ready-made library of a package (extern "vendor"), copied beside the program
#   9  a library that is listed and is not there: an error, in a program and in a package
#  10  the old forms (c_libraries, native.toolchain) are the ordinary unknown-setting warning
#  11  a generator that lives in a package runs for the project's classes
#  12  a package's library is named from its repository only; two with one name are an error
#  13  `required` in the project's own settings is a note, not an error
#  14  a package's C++ builds with no -mcrtdll flag in any settings.json (the compiler probes the C library flag)
#  15  the lock is verified at every build: a changed, added (also a dot file) or removed file in a cached package stops it; a link is not hashed; a damaged lock
#  16  -ide: the package files are library files, ide.json lists the packages; their warnings are left out
#  17  -watch builds again for a change in a linked package, not for one in the cache
#
#   tests/packages.sh
#       SHARP=<the runtime>  COMPILER=<the compiled compiler>  LIBRARY=<the standard library folder>
#       OUT=<a folder to work in>
#
# Works on Linux and, from Git Bash with a MinGW g++ on the PATH, on Windows (tests/cffi/mingw.sh finds one).
HERE="$(cd "$(dirname "$0")" && pwd)"
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
LIBRARY=${LIBRARY:-${SHARP_WORK:-$HOME/sharp_work}/stdlib}
OUT=${OUT:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/packages}
FIX="$HERE/packages"
CFFI="$HERE/../../tests/cffi"
winpath() { cygpath -m "$1" 2>/dev/null || echo "$1"; }
rm -rf "$OUT"; mkdir -p "$OUT"
OUT="$(cd "$OUT" && pwd)"

# ---- the machine, as the compiler says it (g++ -dumpmachine for a build on it)
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) host_system=windows; lib_ending=.dll ;;
    Darwin*)              host_system=mac;     lib_ending=.dylib ;;
    *)                    host_system=linux;   lib_ending=.so ;;
esac
case "$(uname -m)" in
    x86_64|amd64)        host_cpu=x86; host_detail=x86-64 ;;
    i?86)                host_cpu=x86; host_detail=x86-32 ;;
    aarch64|arm64)       host_cpu=arm; host_detail=arm64 ;;
    arm*)                host_cpu=arm; host_detail=arm32 ;;
    *)                   host_cpu=unknown; host_detail=unknown ;;
esac
if [ $host_cpu = x86 ]; then other_cpu=arm; else other_cpu=x86; fi

passed=0
failed=0
pass() { passed=$((passed+1)); }
fail() { failed=$((failed+1)); echo "FAIL  $1"; shift; for line in "$@"; do echo "        $line"; done; }

# the cache of this run: a copy of the fixtures (a test may add to it)
CACHE="$OUT/cache"
cp -r "$FIX/cache" "$CACHE"
export HONE_CACHE="$(winpath "$CACHE")"

# a project: its folder, from the template app/ with the main.sharp and the settings.json it gets
new_project() {
    local name="$1"
    rm -rf "$OUT/$name"; mkdir -p "$OUT/$name"
    cp -r "$FIX/app/." "$OUT/$name/"
}
# the hash `hone` locks: sha256 of, for each file sorted by path, <path> 0-byte <the file's sha256> newline
tree_hash() {
    [ -d "$1" ] || { echo 0000000000000000000000000000000000000000000000000000000000000000; return; }
    ( cd "$1" && find . -type f | sed 's|^\./||' | LC_ALL=C sort | while IFS= read -r f; do
          printf '%s\0%s\n' "$f" "$(sha256sum "$f" | cut -d' ' -f1)"; done | sha256sum | cut -d' ' -f1 )
}
# write_lock <project> <address> <version> ...   (the real hash of the package in the cache)
write_lock() {
    local file="$OUT/$1/packages.lock"; shift
    { echo "{"; local first=1
      while [ $# -gt 0 ]; do
          [ $first = 1 ] || echo ","
          printf '  "%s": { "version": "%s", "sha256": "%s" }' "$1" "$2" "$(tree_hash "$CACHE/$1/$2")"
          first=0; shift 2
      done
      echo; echo "}"; } > "$file"
}
# build <project> [options]: the output in <project>/build.txt, the exit code in <project>/build.code
build() {
    local name="$1"; shift
    ( cd "$OUT/$name" && "$SHARP" "$COMPILER" -P "$OUT/$name" -L "$LIBRARY" "$@" > build.txt 2>&1; echo $? > build.code )
}
ran_ok() { [ "$(cat "$OUT/$1/build.code")" = "0" ]; }
# run <project> [exe]: what the program printed
run() {
    ( cd "$OUT" && "$SHARP" "$OUT/$1/build/outputs/${2:-app}" 2>&1 | tr -d '\r' )
}
main_is() { printf '%s\n' "$2" > "$OUT/$1/src/main.sharp"; }

# ---- 1. a program uses a package from the cache: the lock alone
new_project p1
write_lock p1 github.com/acme/greeter 1.0.0
build p1
if ran_ok p1 && [ "$(run p1)" = "hello, world, from greeter 1.0.0" ]; then pass
else fail "1: a program using greeter 1.0.0 from the cache" "$(tail -6 "$OUT/p1/build.txt")" "$(run p1 | head -3)"; fi
# ... a package that needs another one; the lock lists both, and (second program) only the first
new_project p1b
main_is p1b 'mod main;

import ( needy )

def main() { println(needy_says()); }'
write_lock p1b github.com/acme/greeter 1.0.0 github.com/acme/needy 1.0.0
build p1b
if ran_ok p1b && [ "$(run p1b)" = "needy: hello, needy, from greeter 1.0.0" ]; then pass
else fail "1: a package that needs another one (both locked)" "$(tail -6 "$OUT/p1b/build.txt")" "$(run p1b | head -3)"; fi
new_project p1c
main_is p1c 'mod main;

import ( needy )

def main() { println(needy_says()); }'
write_lock p1c github.com/acme/needy 1.0.0
build p1c
if ran_ok p1c && [ "$(run p1c)" = "needy: hello, needy, from greeter 1.0.0" ]; then pass
else fail "1: a package asked for by another package (only that one locked)" "$(tail -6 "$OUT/p1c/build.txt")"; fi
# the packages of settings.json, with no lock, are found in the cache too
new_project p1d
printf '{\n  "name": "app",\n  "output": "app",\n  "ignore_folders": [ "build" ],\n  "packages": { "github.com/acme/greeter": "1.0.0" }\n}\n' > "$OUT/p1d/settings.json"
build p1d
if ran_ok p1d && [ "$(run p1d)" = "hello, world, from greeter 1.0.0" ]; then pass
else fail "1: a package named in settings.json only" "$(tail -6 "$OUT/p1d/build.txt")"; fi

# ---- 2. a link wins over the cache, for the project and for the packages that need it
mkdir -p "$OUT/linked"; cp -r "$FIX/linked/greeter" "$OUT/linked/greeter"
new_project p2
write_lock p2 github.com/acme/greeter 1.0.0
printf '{ "github.com/acme/greeter": "../linked/greeter" }\n' > "$OUT/p2/packages.local"
build p2
if ran_ok p2 && [ "$(run p2)" = "hello, world, from the LINKED greeter" ] && grep -q "is a link" "$OUT/p2/build.txt"; then pass
else fail "2: a link overriding the cache" "$(tail -6 "$OUT/p2/build.txt")" "$(run p2 | head -3)"; fi
new_project p2b
main_is p2b 'mod main;

import ( needy )

def main() { println(needy_says()); }'
write_lock p2b github.com/acme/greeter 1.0.0 github.com/acme/needy 1.0.0
printf '{ "github.com/acme/greeter": "%s" }\n' "$(winpath "$OUT/linked/greeter")" > "$OUT/p2b/packages.local"
build p2b
if ran_ok p2b && [ "$(run p2b)" = "needy: hello, needy, from the LINKED greeter" ]; then pass
else fail "2: a link (absolute) used by another package that needs it" "$(tail -6 "$OUT/p2b/build.txt")" "$(run p2b | head -3)"; fi

# ---- 3. a package that is not in the cache: the error, and nothing is built
new_project p3
write_lock p3 github.com/acme/ghost 1.0.0
build p3
if ! ran_ok p3 && grep -q "package github.com/acme/ghost 1.0.0 is not installed (run: hone install)" "$OUT/p3/build.txt" && [ ! -e "$OUT/p3/build/outputs/app" ]; then pass
else fail "3: a package missing from the cache" "$(tail -4 "$OUT/p3/build.txt")"; fi

# ---- 4. a project of kind "package": no main, a plain build writes no program, its tests run
rm -rf "$OUT/pkgproj"; cp -r "$FIX/pkgproj" "$OUT/pkgproj"
build pkgproj
if ran_ok pkgproj && grep -q "package github.com/acme/pkgproj 0.1.0: checked and compiled, no program written" "$OUT/pkgproj/build.txt" \
   && [ -z "$(ls "$OUT/pkgproj/build/outputs" 2>/dev/null | grep -v '^sni$')" ]; then pass
else fail "4: a package builds with no main and writes no program" "$(tail -5 "$OUT/pkgproj/build.txt")" "$(ls "$OUT/pkgproj/build/outputs" 2>&1)"; fi
build pkgproj -tests -run
if ran_ok pkgproj && grep -q "PASS" "$OUT/pkgproj/build.txt"; then pass
else fail "4: the tests of a package run as usual" "$(tail -8 "$OUT/pkgproj/build.txt")"; fi
# a mistake in a package is found by the plain build
printf 'mod pkgproj;\n\ndef twice(x: _int64) : _int64 {\n    return x * "two";\n}\n' > "$OUT/pkgproj/src/pkgproj.sharp"
build pkgproj
if ! ran_ok pkgproj && grep -q "error" "$OUT/pkgproj/build.txt"; then pass
else fail "4: a mistake in a package must fail its plain build" "$(tail -5 "$OUT/pkgproj/build.txt")"; fi

# ---- 5. `required`: a package that cannot work on this machine is refused, with the reason
# (what is refused depends on the machine; a package that fits is built)
refused() {          # refused <name> <expected text>
    local name="$1" expected="$2"
    new_project "r_$name"
    main_is "r_$name" "mod main;

import ( $name )

def main() { println($name()); }"
    write_lock "r_$name" "github.com/acme/$name" 1.0.0
    build "r_$name"
    if ! ran_ok "r_$name" && grep -qF "$expected" "$OUT/r_$name/build.txt" && [ ! -e "$OUT/r_$name/build/outputs/app" ]; then pass
    else fail "5: $name must be refused: $expected" "$(tail -4 "$OUT/r_$name/build.txt")"; fi
}
if [ $host_cpu != unknown ]; then
    refused "${other_cpu}only" "github.com/acme/${other_cpu}only 1.0.0 needs an $other_cpu processor; this machine is $host_detail."
    # (and the one that fits builds and runs)
    new_project r_fits
    main_is r_fits "mod main;

import ( ${host_cpu}only )

def main() { println(${host_cpu}only()); }"
    write_lock r_fits "github.com/acme/${host_cpu}only" 1.0.0
    build r_fits
    if ran_ok r_fits && [ "$(run r_fits)" = "${host_cpu}only works" ]; then pass
    else fail "5: a package whose required block fits this machine" "$(tail -4 "$OUT/r_fits/build.txt")"; fi
    if [ $host_system = windows ]; then refused linuxonly "github.com/acme/linuxonly 1.0.0 needs a linux system; this machine is windows."
    else refused winonly "github.com/acme/winonly 1.0.0 needs a windows system; this machine is $host_system."; fi
    if [ $host_cpu = x86 ] || [ $host_system != linux ]; then
        refused linuxarm "github.com/acme/linuxarm 1.0.0 needs an arm processor on linux; this machine is $host_detail on $host_system."
    fi
fi

# ---- 6. `sharp` newer than this compiler
new_project p6
main_is p6 'mod main;

import ( futuristic )

def main() { println(futuristic()); }'
write_lock p6 github.com/acme/futuristic 1.0.0
build p6
if ! ran_ok p6 && grep -q "github.com/acme/futuristic 1.0.0 needs Sharp 99.0.0 or newer; this compiler is " "$OUT/p6/build.txt"; then pass
else fail "6: a package that needs a newer Sharp" "$(tail -4 "$OUT/p6/build.txt")"; fi

# ---- 7. the flat native block: the C++ of a package, its flags after the project's, the blocks that fit
new_project p7
printf '{\n  "name": "app",\n  "output": "app",\n  "ignore_folders": [ "build" ],\n  "native": { "flags": [ "-DFROM_PROJECT=1", "-DWINNER=1" ] }\n}\n' > "$OUT/p7/settings.json"
main_is p7 'mod main;

import ( native_hello )

def main() { println(hello()); }'
write_lock p7 github.com/acme/native_hello 1.0.0
build p7
la=0; [ $host_system = linux ] && [ $host_cpu = arm ] && la=1
expected="sys=$host_system cpu=$host_cpu linux_arm=$la project=1 package=1 winner=2 header=1"
library="native_hello$lib_ending"
if ran_ok p7 && [ -f "$OUT/p7/build/outputs/$library" ] && [ -f "$OUT/p7/build/native/native_hello/$library" ] \
   && grep -q "native library: .*$library built from 1 C++ file" "$OUT/p7/build.txt"; then pass
else fail "7: the package's C++ did not build into its own library" "$(tail -8 "$OUT/p7/build.txt")" "$(ls "$OUT/p7/build/outputs" 2>&1)"; fi
if [ "$(run p7)" = "$expected" ]; then pass
else fail "7: the flags of the blocks that fit, the project's before the package's" "expected: $expected" "got:      $(run p7 | head -3)"; fi
# nothing is built twice
build p7
if ran_ok p7 && grep -q "is up to date" "$OUT/p7/build.txt" && ! grep -q "built from" "$OUT/p7/build.txt"; then pass
else fail "7: the second build compiled the C++ again" "$(tail -4 "$OUT/p7/build.txt")"; fi
# a C++ error is the package's
cp "$CACHE/github.com/acme/native_hello/1.0.0/native/hello.cpp" "$OUT/hello.cpp.keep"
echo "this is not C++" >> "$CACHE/github.com/acme/native_hello/1.0.0/native/hello.cpp"
write_lock p7 github.com/acme/native_hello 1.0.0     # (locked as it is now: the C++ error, not the hash, is what this checks)
build p7
if ! ran_ok p7 && grep -q "in github.com/acme/native_hello 1.0.0, native part" "$OUT/p7/build.txt" && grep -q "hello.cpp" "$OUT/p7/build.txt"; then pass
else fail "7: a C++ error of a package is reported as the package's" "$(tail -6 "$OUT/p7/build.txt")"; fi
cp "$OUT/hello.cpp.keep" "$CACHE/github.com/acme/native_hello/1.0.0/native/hello.cpp"

# ---- 8. a ready-made library of a package: extern "vendor" finds vendor.dll / libvendor.so by its base name
mkdir -p "$CACHE/github.com/acme/vendor_pkg/1.0.0/libs"
if [ $host_system = windows ]; then
    [ -n "$WINDIR" ] && [ -z "$CRT_FLAG" ] && source "$CFFI/mingw.sh" > /dev/null 2>&1
    gcc -O2 -shared -static $CRT_FLAG -DC_TEST_LIBRARY "$CFFI/c_test_functions.c" -o "$CACHE/github.com/acme/vendor_pkg/1.0.0/libs/vendor.dll" 2> "$OUT/vendor.build.txt"
else
    ${CC:-gcc} -O2 -shared -fPIC -DC_TEST_LIBRARY "$CFFI/c_test_functions.c" -o "$CACHE/github.com/acme/vendor_pkg/1.0.0/libs/libvendor$lib_ending" -pthread 2> "$OUT/vendor.build.txt"
fi
new_project p8
main_is p8 'mod main;

import ( vendor_pkg )

def main() { println("vendor " + vendor_triple(7)); }'
write_lock p8 github.com/acme/vendor_pkg 1.0.0
build p8
if ran_ok p8 && [ "$(run p8)" = "vendor 21" ]; then pass
else fail "8: extern \"vendor\" did not find the package's library" "$(tail -6 "$OUT/p8/build.txt")" "$(run p8 | head -4)" "$(head -3 "$OUT/vendor.build.txt")"; fi
# the output folder alone, moved away from the cache, still runs: the library was copied beside the program
rm -rf "$OUT/moved8"; mkdir -p "$OUT/moved8"; cp -r "$OUT/p8/build/outputs/." "$OUT/moved8/"
mv "$CACHE/github.com/acme/vendor_pkg" "$OUT/vendor_pkg_away"
( cd "$OUT" && "$SHARP" "$OUT/moved8/app" 2>&1 | tr -d '\r' > "$OUT/moved8.txt" )
mv "$OUT/vendor_pkg_away" "$CACHE/github.com/acme/vendor_pkg"
if [ "$(cat "$OUT/moved8.txt")" = "vendor 21" ]; then pass
else fail "8: the output folder on its own did not find the library copied beside the program" "$(head -4 "$OUT/moved8.txt")" "$(ls "$OUT/moved8")"; fi

# ---- 9. a library that is listed and is not there is an error - in a package and in a program
new_project p9
main_is p9 'mod main;

import ( missing_lib )

def main() { println(missing_lib()); }'
write_lock p9 github.com/acme/missing_lib 1.0.0
# (the package lists libs/nothing_here.dll in its top block: on every system)
build p9
if ! ran_ok p9 && grep -q "github.com/acme/missing_lib 1.0.0, native part: the library .libs/nothing_here.dll. is listed in .libraries. and is not there" "$OUT/p9/build.txt"; then pass
else fail "9: a listed library of a package that is not there" "$(tail -4 "$OUT/p9/build.txt")"; fi
new_project p9b
printf '{\n  "name": "app",\n  "output": "app",\n  "ignore_folders": [ "build" ],\n  "native": { "libraries": [ "libs/nothing_here%s" ] }\n}\n' "$lib_ending" > "$OUT/p9b/settings.json"
build p9b
if ! ran_ok p9b && grep -q "settings.json: \"native\": the library .libs/nothing_here$lib_ending. is listed in .libraries. and is not there" "$OUT/p9b/build.txt"; then pass
else fail "9: a listed library of a program that is not there" "$(tail -4 "$OUT/p9b/build.txt")"; fi

# ---- 10. the old forms are gone: the ordinary unknown-setting warning, and nothing else
new_project p10
printf '{\n  "name": "app",\n  "output": "app",\n  "ignore_folders": [ "build" ],\n  "c_libraries": { "x": "y" },\n  "native": { "toolchain": { "flags": [ "-O2" ] } }\n}\n' > "$OUT/p10/settings.json"
main_is p10 'mod main;

def main() { println("still builds"); }'
build p10
if ran_ok p10 && grep -q "unknown setting .c_libraries. is ignored" "$OUT/p10/build.txt" && grep -q "unknown setting .native.toolchain. is ignored" "$OUT/p10/build.txt" \
   && [ "$(run p10)" = "still builds" ]; then pass
else fail "10: c_libraries / toolchain must be the unknown-setting warning" "$(head -6 "$OUT/p10/build.txt")"; fi

# ---- 11. a generator that lives in a package runs for the classes of the project (the child program is built from
#          the generator's module and what it imports, and sees the package's folder as it sees the project's own)
new_project p11
main_is p11 'mod main;

import ( genpkg )

@stamp("x")
class thing { }

def main() { println(thing.stamp_text()); }'
write_lock p11 github.com/acme/genpkg 1.0.0
build p11
if ran_ok p11 && [ "$(run p11)" = "stamped by genpkg: thing" ]; then pass
else fail "11: a generator of a package" "$(tail -8 "$OUT/p11/build.txt")" "$(run p11 | head -3)"; fi

# ---- 12. the library of a package is named from its repository only: the same file name for every release, and two
#          packages with the same repository name in one build are an error that names both
new_project p12
write_lock p12 github.com/acme/greeter 1.0.0 github.com/other/greeter 1.0.0
build p12
if ! ran_ok p12 && grep -q "the packages github.com/acme/greeter and github.com/other/greeter have the same repository name .greeter." "$OUT/p12/build.txt"; then pass
else fail "12: two packages with one repository name" "$(tail -4 "$OUT/p12/build.txt")"; fi

# ---- 13. `required` in the project's OWN settings (a package being written) is not enforced: one note, the parts that do not fit are skipped
if [ $host_cpu != unknown ]; then
    rm -rf "$OUT/pkgreq"; cp -r "$FIX/pkgproj" "$OUT/pkgreq"; rm -rf "$OUT/pkgreq/build"
    printf '{\n  "kind": "package",\n  "package": "github.com/acme/pkgreq",\n  "version": "0.1.0",\n  "ignore_folders": [ "build" ],\n  "native": { "%s": { "required": true, "sources": [ "native_%s" ] } }\n}\n' "$other_cpu" "$other_cpu" > "$OUT/pkgreq/settings.json"
    build pkgreq
    if ran_ok pkgreq && grep -qF "note: this package requires an $other_cpu processor; this machine is $host_detail: building without its $other_cpu parts." "$OUT/pkgreq/build.txt"; then pass
    else fail "13: required in a package's own settings is a note, not an error" "$(tail -4 "$OUT/pkgreq/build.txt")"; fi
fi

# ---- 14. a package's C++ builds with NO -mcrtdll flag in any settings.json: the compiler probes what this MinGW needs
#          (settings.json of p7 above has only -D flags; test 7 built and ran it - this one says it again for the flags)
if [ $host_system = windows ]; then
    write_lock p7 github.com/acme/native_hello 1.0.0
    build p7
    if ! grep -q "mcrtdll" "$OUT/p7/settings.json" "$CACHE/github.com/acme/native_hello/1.0.0/settings.json" && [ "$(run p7)" = "$expected" ]; then pass
    else fail "14: the package's C++ needs -mcrtdll in a settings.json on this machine" "$(run p7 | head -3)"; fi
fi

# ---- 15. THE LOCK IS VERIFIED at every build: a package from the cache must be the code that was locked
msg="github.com/acme/greeter 1.0.0 is not the code this project was locked to"
locked_greeter() { new_project "$1"; write_lock "$1" github.com/acme/greeter 1.0.0; }
G="$CACHE/github.com/acme/greeter/1.0.0"
locked_greeter l1; build l1                                     # untouched: passes
if ran_ok l1 && [ "$(run l1)" = "hello, world, from greeter 1.0.0" ]; then pass; else fail "15: an untouched package must pass" "$(tail -4 "$OUT/l1/build.txt")"; fi
cp "$G/src/greeter.sharp" "$OUT/greeter.keep"
locked_greeter l2; echo "// tampered" >> "$G/src/greeter.sharp"; build l2          # a changed file
if ! ran_ok l2 && grep -qF "$msg" "$OUT/l2/build.txt" && grep -q "differ from what hone locked: someone changed them, or the download was not complete" "$OUT/l2/build.txt" \
   && grep -q "run: hone install" "$OUT/l2/build.txt" && [ ! -e "$OUT/l2/build/outputs/app" ]; then pass
else fail "15: a changed file in a cached package" "$(tail -5 "$OUT/l2/build.txt")"; fi
cp "$OUT/greeter.keep" "$G/src/greeter.sharp"
echo "x" > "$G/extra.txt"; build l1                                  # an extra file (the lock of l1 is the old one)
if ! ran_ok l1 && grep -qF "$msg" "$OUT/l1/build.txt"; then pass; else fail "15: an extra file in a cached package" "$(tail -4 "$OUT/l1/build.txt")"; fi
rm "$G/extra.txt"
echo "hidden" > "$G/.hidden"; build l1                                # a dot file inside the package counts, as it does for hone
if ! ran_ok l1 && grep -qF "$msg" "$OUT/l1/build.txt"; then pass; else fail "15: a dot file inside a cached package" "$(tail -4 "$OUT/l1/build.txt")"; fi
rm "$G/.hidden"
mv "$G/settings.json" "$OUT/settings.keep"; build l1                  # a removed file
if ! ran_ok l1 && grep -qF "$msg" "$OUT/l1/build.txt"; then pass; else fail "15: a removed file of a cached package" "$(tail -4 "$OUT/l1/build.txt")"; fi
mv "$OUT/settings.keep" "$G/settings.json"
build l1; if ran_ok l1; then pass; else fail "15: the package restored passes again" "$(tail -4 "$OUT/l1/build.txt")"; fi
# a link with other content than the lock is not hashed
new_project l3; write_lock l3 github.com/acme/greeter 1.0.0
printf '{ "github.com/acme/greeter": "../linked/greeter" }\n' > "$OUT/l3/packages.local"; build l3
if ran_ok l3 && [ "$(run l3)" = "hello, world, from the LINKED greeter" ]; then pass; else fail "15: a linked package is not hashed" "$(tail -4 "$OUT/l3/build.txt")"; fi
# a damaged lock: no sha256, a malformed one, no version
new_project l4; printf '{\n  "github.com/acme/greeter": { "version": "1.0.0" }\n}\n' > "$OUT/l4/packages.lock"; build l4
if ! ran_ok l4 && grep -q "packages.lock is damaged: the entry of .github.com/acme/greeter. has no sha256 of 64 hex digits" "$OUT/l4/build.txt" && grep -q "run: hone install" "$OUT/l4/build.txt"; then pass
else fail "15: a lock entry without a sha256" "$(tail -4 "$OUT/l4/build.txt")"; fi
new_project l5; printf '{\n  "github.com/acme/greeter": { "version": "1.0.0", "sha256": "ABC123" }\n}\n' > "$OUT/l5/packages.lock"; build l5
if ! ran_ok l5 && grep -q "packages.lock is damaged" "$OUT/l5/build.txt"; then pass; else fail "15: a malformed sha256" "$(tail -4 "$OUT/l5/build.txt")"; fi
new_project l6; printf '{\n  "github.com/acme/greeter": { "sha256": "%s" }\n}\n' "$(tree_hash "$G")" > "$OUT/l6/packages.lock"; build l6
if ! ran_ok l6 && grep -q "packages.lock is damaged: the entry of .github.com/acme/greeter. has no version" "$OUT/l6/build.txt"; then pass; else fail "15: a lock entry without a version" "$(tail -4 "$OUT/l6/build.txt")"; fi

# ---- 16. THE EDITOR (-ide): the package files are library files for it, ide.json says which package each belongs to,
#          and what a package's code warns about is left out (its errors are not: they stop the build)
rm -rf "$OUT/linked16"; mkdir -p "$OUT/linked16"; cp -r "$FIX/linked/greeter" "$OUT/linked16/greeter"
new_project e1
write_lock e1 github.com/acme/greeter 1.0.0
printf '{ "github.com/acme/greeter": "../linked16/greeter" }\n' > "$OUT/e1/packages.local"
printf 'mod greeter;\n\ndef greeting(name: string) : string {\n    never_used := 1;\n    return "hi " + name;\n}\n' > "$OUT/linked16/greeter/src/greeter.sharp"
main_is e1 'mod main;

import ( greeter )

def main() {
    mine_unused := 2;
    println(greeting("w"));
}'
mkdir -p "$OUT/e1/ide_out"
( cd "$OUT/e1" && "$SHARP" "$COMPILER" -P "$OUT/e1" -L "$LIBRARY" -ide "$OUT/e1/ide_out" -wextra > ide.txt 2>&1 )
manifest="$(tr -d '\n' < "$OUT/e1/ide_out/ide.json")"
diagnostics="$(tr -d '\n' < "$OUT/e1/ide_out/diagnostics.json")"
if echo "$manifest" | grep -q '"packages":\[{"address":"github.com/acme/greeter","version":"1.0.0","folder":"[^"]*","linked":true}\]' \
   && echo "$manifest" | grep -q 'greeter.sharp","module":"greeter","library":true,"package":"github.com/acme/greeter"' \
   && echo "$manifest" | grep -q 'main.sharp","module":"main","library":false,"package":null'; then pass
else fail "16: ide.json must list the packages and mark their files" "$(echo "$manifest" | cut -c1-600)"; fi
if echo "$diagnostics" | grep -q "mine_unused" && ! echo "$diagnostics" | grep -q "never_used"; then pass
else fail "16: -ide reports the warnings of the project's own files only" "$(echo "$diagnostics" | cut -c1-500)"; fi

# ---- 17. -watch: a change in a LINKED package builds again; a change in a package from the cache does not
new_project w1
write_lock w1 github.com/acme/greeter 1.0.0
printf '{ "github.com/acme/greeter": "../linked16/greeter" }\n' > "$OUT/w1/packages.local"
( cd "$OUT/w1" && exec "$SHARP" "$COMPILER" -P "$OUT/w1" -L "$LIBRARY" -watch > watch.txt 2>&1 ) &
watcher=$!
for i in $(seq 1 120); do grep -q "watching" "$OUT/w1/watch.txt" 2>/dev/null && break; sleep 1; done
sleep 2
printf 'mod greeter;\n\ndef greeting(name: string) : string {\n    return "hello again " + name;\n}\n' > "$OUT/linked16/greeter/src/greeter.sharp"
for i in $(seq 1 30); do grep -q "changed: .*greeter.sharp" "$OUT/w1/watch.txt" 2>/dev/null && break; sleep 1; done
if grep -q "changed: .*greeter.sharp" "$OUT/w1/watch.txt"; then pass; else fail "17: a change in a linked package did not build again" "$(tail -5 "$OUT/w1/watch.txt")"; fi
for i in $(seq 1 60); do [ "$(grep -c "built in" "$OUT/w1/watch.txt")" -ge 2 ] && break; sleep 1; done
changes=$(grep -c "changed:" "$OUT/w1/watch.txt")
echo "// not watched" >> "$CACHE/github.com/acme/greeter/1.0.0/src/greeter.sharp"
sleep 4
if [ "$(grep -c "changed:" "$OUT/w1/watch.txt")" = "$changes" ]; then pass; else fail "17: a change in a package from the cache built again" "$(tail -4 "$OUT/w1/watch.txt")"; fi
cp "$OUT/greeter.keep" "$CACHE/github.com/acme/greeter/1.0.0/src/greeter.sharp"
kill $watcher 2>/dev/null; wait $watcher 2>/dev/null

echo "packages: $passed passed, $failed failed"
[ $failed -eq 0 ]
