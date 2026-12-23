#!/bin/bash
# The tests of the files the compiler writes for the editor (`-ide <folder>`, backend/ide).
#
#   tests/ide.sh
#       SHARP=<the runtime>  COMPILER=<the compiled bootstrap compiler>  LIBRARY=<the standard library folder>
#       (defaults: ~/sharp_work/sharp_dev/sharp, ~/sharp_work/out/boot/sharpc_boot, ~/sharp_work/stdlib)
#
# Every sample of tests/ide/samples is compiled TOGETHER WITH the standard library and `-ide <folder>`;
# then tests/ide/check.py looks at what was written: valid JSON, one run id in every file, the expected
# entries, and - the point of it - that every position slices the right text out of the source
# (UTF-16 units, a line end \r\n as one unit, a tab as one, an emoji as two; doc/ide.md 4.1).
#
#   shapes        a clean program: modules, classes, inheritance, a generic class and its instances, a lambda,
#                 an extension function, a property with get/set, an enum, an alias, a global
#   errors        a declaration error, a body error and a warning: the index is still written (level `full`)
#   syntax        a file that does not parse: the syntax errors and an index all the same
#   weird         a file with tabs, CRLF line ends, non-ASCII text in strings and comments, and an emoji
#   corners       two files: a generic function, `mutate`, a nested class, an operator, static members, a one-line
#                 function, a lambda in a field's value, a base call; the text each kind of local can be seen in
#   odd           a lone carriage return; bytes that are not UTF-8; a class declared in two files (an error
#                 with a related place in the other file)
#   repairs       mistakes with one obvious repair (a misspelt name): each carries it as `fixes`, nothing of it is printed;
#                 a function declared without a body is marked `abstract`
#   bare          a call with type arguments written without its `()`, a `;` left out: the message and the repair
#   components    every `single` / `factory` as a definition; the definition each `get`, `inject` and `provide` means
#   unsaved_*     unsaved.txt: a file's bytes read from where the editor put its unsaved text; its path stays its own
#   bodies_*      which files get a bodies file: bodies_for.txt missing / listing two files / empty
#   no -ide       what the compiler prints is the same with and without the option (a clean program, a program with
#                 analysis errors and a warning, a program with a syntax error)
#   failing       the output folder cannot be written into: the build is not disturbed, failed.txt says why
#   suite_*       four files of the language's own test suite (tests/suite): every position cuts the right text out
#   decl_ide      tests written as declarations in a project: -ide keeps tests/ of itself, a src group whose
#                 parent is in tests/ is no error (W1047), a mistake in a test's body is reported; declarations.json
#                 lists every group and test by its full name (`tests`)
#
# Prints one line per failure and a summary; exits 1 when anything failed.

HERE="$(cd "$(dirname "$0")" && pwd)"
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
LIBRARY=${LIBRARY:-${SHARP_WORK:-$HOME/sharp_work}/stdlib}
LIB=$(find "$LIBRARY" -name "*.sharp" | sort)
SAMPLES="$HERE/ide/samples"
WORK="${TMPDIR:-/tmp}/ide_tests_$$"
rm -rf "$WORK"; mkdir -p "$WORK"
trap 'rm -rf "$WORK"' EXIT

passed=0
failed=0

# compile `files...` with the library and -ide into $WORK/<name>; the compiler's output goes to $WORK/<name>.txt
compile() {
    local name=$1; shift
    mkdir -p "$WORK/$name"
    timeout -s KILL 300 "$SHARP" "$COMPILER" $LIB "$@" -ide "$WORK/$name" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$" > "$WORK/$name.txt"
}

# run check.py for a case
verify() {
    local case_name=$1 name=$2; shift 2
    if [ ! -f "$WORK/$name/ide.json" ]; then
        failed=$((failed+1)); echo "FAIL $case_name: no ide.json was written"; tail -3 "$WORK/$name.txt" | sed 's/^/        /'
        return
    fi
    if out=$(python3 "$HERE/ide/check.py" "$case_name" "$WORK/$name" "$WORK/$name.txt" "$@" 2>&1); then
        passed=$((passed+1))
    else
        failed=$((failed+1)); echo "$out"
    fi
}

# ---- the weird file: tabs, CRLF, non-ASCII, an emoji (made here: git may change the line ends of a checked-in file)
python3 - "$WORK/weird_text.sharp" <<'EOF'
import sys
lines = [
    "mod weird;",
    "",
    "import ( std.io )",
    "",
    "// café ☕ 日本語 comment",
    "def greet(name: string) : string {",
    "\ttext := \"héllo \U0001F600 wörld\";\t// a tab, then a comment ünïcode",
    "\tcount := 1 + 2;",
    "\tbad := text + undefined_one;",
    "\tprintln(\"\U0001F600 \U0001F600\" + undefined_two + count);",
    "\treturn text;",
    "}",
    "",
    "def main(args: string[]) : int {",
    "\tprintln(greet(\"x\"));",
    "\treturn 0;",
    "}",
    "",
]
with open(sys.argv[1], "wb") as handle:
    handle.write("\r\n".join(lines).encode("utf-8"))
EOF

# ---- the odd files (made here for the same reason, and because an editor would "repair" them when saving)
python3 - "$WORK" <<'ODD'
import os, sys
work = sys.argv[1]
def write(name, data):
    with open(os.path.join(work, name), "wb") as handle:
        handle.write(data)
# a lone carriage return (the old Mac line end) between the first lines, then ordinary line ends
write("lone_cr.sharp", b"mod lone_cr;\r\rdef f() : long {\r    return missing_cr;\n}\n")
# bytes that are not UTF-8: two stray bytes, a two-byte character cut short, a four-byte character cut short
write("bad_bytes.sharp", b"mod bad_bytes;\n\n// bad bytes: \xff\xfe \xc3( \xf0\x9f end\ndef f() : long {\n"
                         b"    text := \"caf\xc3\xa9 \xff\";\n    return missing_bad;\n}\n")
# one class declared in two files of a module
write("twin_a.sharp", b"mod twins;\n\nclass twin {\n    size : long = 1;\n}\n")
write("twin_b.sharp", b"mod twins;\n\nclass twin {\n    size : long = 2;\n}\n")
ODD

echo "ide tests: compiling the samples with the standard library (about 5 seconds each)"

# ---- shapes, with and without -ide
compile shapes "$SAMPLES/shapes.sharp"
verify shapes shapes "$SAMPLES/shapes.sharp"

# (-c: since the two streams were joined - doc/ide.md 3.3 - the compiler goes on to write an executable after
#  analysis, and -ide stops before that as -c does. So "the same without the option" is "the same as -c".)
timeout -s KILL 300 "$SHARP" "$COMPILER" -c $LIB "$SAMPLES/shapes.sharp" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$" > "$WORK/plain.txt"
if diff -q "$WORK/plain.txt" "$WORK/shapes.txt" > /dev/null; then
    passed=$((passed+1))
else
    failed=$((failed+1)); echo "FAIL no -ide: the compiler prints something else with -ide:"; diff "$WORK/plain.txt" "$WORK/shapes.txt" | head -8 | sed 's/^/        /'
fi
if ! grep -q "^analysis complete" "$WORK/plain.txt"; then
    failed=$((failed+1)); echo "FAIL no -ide: the clean sample does not reach 'analysis complete'"; tail -5 "$WORK/plain.txt" | sed 's/^/        /'
else
    passed=$((passed+1))
fi

# ---- errors, syntax, weird
compile errors "$SAMPLES/analysis_errors.sharp"
verify errors errors "$SAMPLES/analysis_errors.sharp"

compile syntax "$SAMPLES/syntax_error.sharp"
verify syntax syntax "$SAMPLES/syntax_error.sharp"

# ---- the same promise for programs WITH messages: what the compiler prints (every error, warning, note and help,
# in the same order) is the same with and without -ide, for analysis errors and for syntax errors
same_output_without_ide() {
    local case_name=$1 name=$2; shift 2
    timeout -s KILL 300 "$SHARP" "$COMPILER" $LIB "$@" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$" > "$WORK/$name.plain.txt"
    if [ -s "$WORK/$name.plain.txt" ] && diff -q "$WORK/$name.plain.txt" "$WORK/$name.txt" > /dev/null; then
        passed=$((passed+1))
    else
        failed=$((failed+1)); echo "FAIL $case_name: the compiler prints something else with -ide:"; diff "$WORK/$name.plain.txt" "$WORK/$name.txt" | head -8 | sed 's/^/        /'
    fi
}
same_output_without_ide "no -ide (errors)" errors "$SAMPLES/analysis_errors.sharp"
same_output_without_ide "no -ide (syntax)" syntax "$SAMPLES/syntax_error.sharp"

compile weird "$WORK/weird_text.sharp"
verify weird weird "$WORK/weird_text.sharp"

compile corners "$SAMPLES/corners.sharp" "$SAMPLES/corners_more.sharp"
verify corners corners "$SAMPLES/corners.sharp" "$SAMPLES/corners_more.sharp"

compile odd "$WORK/lone_cr.sharp" "$WORK/bad_bytes.sharp" "$WORK/twin_a.sharp" "$WORK/twin_b.sharp"
verify odd odd "$WORK/lone_cr.sharp" "$WORK/bad_bytes.sharp" "$WORK/twin_a.sharp" "$WORK/twin_b.sharp"

# ---- repairs: the change that would put a mistake right, for the editor alone - what is printed stays what it was
compile repairs "$SAMPLES/repairs.sharp"
verify repairs repairs "$SAMPLES/repairs.sharp"
same_output_without_ide "no -ide (repairs)" repairs "$SAMPLES/repairs.sharp"

compile bare "$SAMPLES/call_without_parentheses.sharp"
verify bare bare "$SAMPLES/call_without_parentheses.sharp"
same_output_without_ide "no -ide (bare)" bare "$SAMPLES/call_without_parentheses.sharp"

# ---- components: the definitions, and the definition each get / inject / provide means
compile components "$SAMPLES/components.sharp"
verify components components "$SAMPLES/components.sharp"

# ---- annotations: a declaration is a record at the declaration (not the class the compiler wrote for it), and
# the name after every `@` is a use of it
compile annotations "$SAMPLES/annotations.sharp"
verify annotations annotations "$SAMPLES/annotations.sharp"

# ---- unsaved.txt: the editor's text that is not saved yet. The bytes of a program file are read from the file the
# list names; the path, and everything else, stays the program file's. Three ways: wrong on the disk and right in
# the editor; the opposite; and a list whose second file is gone (the real file is read). Each list also has a line
# for a file that is not of the program, which does nothing.
printf 'mod unsaved;\n\ndef main(args: string[]) : int {\n    return missing_here;\n}\n' > "$WORK/text_wrong.sharp"
printf 'mod unsaved;\n\ndef main(args: string[]) : int {\n    return 0;\n}\n' > "$WORK/text_right.sharp"
cp "$WORK/text_wrong.sharp" "$WORK/saved_wrong.sharp"
cp "$WORK/text_right.sharp" "$WORK/saved_right.sharp"
unsaved() {         # unsaved <case> <program file> <file with its text> <file whose bytes must be read> <wrong|right>
    mkdir -p "$WORK/$1"
    printf '%s\t%s\r\n%s\t%s\n' "$WORK/not_of_the_program.sharp" "$WORK/text_wrong.sharp" "$2" "$3" > "$WORK/$1/unsaved.txt"
    compile "$1" "$2"
    verify "$1" "$1" "$2" "$4" "$5"
}
unsaved unsaved_right "$WORK/saved_wrong.sharp" "$WORK/text_right.sharp" "$WORK/text_right.sharp" right
unsaved unsaved_wrong "$WORK/saved_right.sharp" "$WORK/text_wrong.sharp" "$WORK/text_wrong.sharp" wrong
unsaved unsaved_gone  "$WORK/saved_wrong.sharp" "$WORK/no_such_text.sharp" "$WORK/saved_wrong.sharp" wrong

# ---- bodies_for.txt: missing (every non-library file), two files, empty
compile bodies_auto "$SAMPLES/shapes.sharp"
verify bodies_auto bodies_auto "$SAMPLES/shapes.sharp"

LIBFILE=$(echo "$LIB" | head -1)
mkdir -p "$WORK/bodies_both"; printf '%s\r\n%s\n' "$SAMPLES/shapes.sharp" "$LIBFILE" > "$WORK/bodies_both/bodies_for.txt"
compile bodies_both "$SAMPLES/shapes.sharp"
verify bodies_both bodies_both "$SAMPLES/shapes.sharp" "$LIBFILE"

mkdir -p "$WORK/bodies_none"; : > "$WORK/bodies_none/bodies_for.txt"
compile bodies_none "$SAMPLES/shapes.sharp"
verify bodies_none bodies_none "$SAMPLES/shapes.sharp"

# ---- the writing itself fails (a FILE stands where the folder bodies/ must be made): the build goes on and prints
# what it always prints, no manifest is written (so the plugin does not read half a run), no temporary file is
# left, and the reason is in failed.txt
mkdir -p "$WORK/failing"; : > "$WORK/failing/bodies"
compile failing "$SAMPLES/shapes.sharp"
if [ ! -f "$WORK/failing/ide.json" ] && [ -s "$WORK/failing/failed.txt" ] \
   && [ -z "$(find "$WORK/failing" -name '*.tmp')" ] && diff -q "$WORK/plain.txt" "$WORK/failing.txt" > /dev/null; then
    passed=$((passed+1))
else
    failed=$((failed+1)); echo "FAIL failing: a write that fails must leave failed.txt, no ide.json, no .tmp file, and the same output:"
    ls "$WORK/failing" | sed 's/^/        /'; diff "$WORK/plain.txt" "$WORK/failing.txt" | head -5 | sed 's/^/        /'
fi

# ---- files of the language's own test suite: operators, function values, exceptions, a list's index assignment.
# Each is one group of the suite's program (tests/suite/README.md), declared as `tests "suite.language.operators"`:
# it is compiled as a tests build together with the files that declare its parents - tests/suite/main.sharp
# (`suite`) and the entry.sharp of every folder on its path (`suite.language`) - or its name would have no parent (E0942).
SUITE="$HERE/../../tests/suite"
for file in language/operators functions/pointers exceptions/basics arrays/list_index_assignment; do
    name=$(basename "$file")
    if [ ! -f "$SUITE/$file.sharp" ]; then
        failed=$((failed+1)); echo "FAIL suite_$name: tests/suite/$file.sharp is not there any more - name another file of the suite here"; continue
    fi
    parents=("$SUITE/main.sharp"); folder=""
    for part in $(dirname "$file" | tr / ' '); do folder="$folder$part/"; parents+=("$SUITE/${folder}entry.sharp"); done
    compile "suite_$name" -tests "$SUITE/$file.sharp" "${parents[@]}"
    verify "suite_$name" "suite_$name" "$SUITE/$file.sharp"
done

# ---- tests written as declarations (backend/compiler/testing): an -ide build of a project collects them and
# keeps the tests folder of itself. A group in src/ whose parent is declared in tests/ is no error (it
# gets W1047: tests belong in tests/), and the bodies of the tests are analysed: a mistake in one is reported
DECL="$WORK/decl_project"; mkdir -p "$DECL/src" "$DECL/tests" "$WORK/decl_ide"
printf '{ "output": "decl", "extern_lib": [ "%s" ] }\n' "$LIBRARY" > "$DECL/settings.json"
printf 'mod main;\nimport ( std.testing )\ndef main() { }\ntests "ui.login" { test "logs in" { expect(true); } }\n' > "$DECL/src/main.sharp"
printf 'mod ui_tests;\nimport ( std.testing )\ntests "ui" { test "opens" { expect(true); } }\n' > "$DECL/tests/ui.sharp"
timeout -s KILL 300 "$SHARP" "$COMPILER" -P "$DECL" -ide "$WORK/decl_ide" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$" > "$WORK/decl_ide.txt"
if [ -f "$WORK/decl_ide/ide.json" ] && ! grep -q "^error" "$WORK/decl_ide.txt" && grep -q "^warning\[W1047\]" "$WORK/decl_ide.txt"; then
    passed=$((passed+1))
else
    failed=$((failed+1)); echo "FAIL decl_ide: a group in src/ with its parent in tests/ is an error under -ide, or nothing was written:"
    grep -A3 "^error\|^warning" "$WORK/decl_ide.txt" | head -8 | sed 's/^/        /'
fi
# ... and declarations.json lists every group and test of the program by its full name, with its file
# and the place of its name (the editor offers them while a dotted name is typed)
if out=$(python3 - "$WORK/decl_ide" <<'EOF'
import json, sys
folder = sys.argv[1]
files = [f["path"] for f in json.load(open(folder + "/ide.json", encoding="utf-8"))["files"]]
tests = json.load(open(folder + "/declarations.json", encoding="utf-8")).get("tests")
if tests is None:
    sys.exit("declarations.json has no `tests`")
got = [(t["name"], t["kind"], files[t["file"]].split("/")[-2] + "/" + files[t["file"]].split("/")[-1]) for t in tests]
want = [("ui.login", "group", "src/main.sharp"), ("ui.login > logs in", "test", "src/main.sharp"),
        ("ui", "group", "tests/ui.sharp"), ("ui > opens", "test", "tests/ui.sharp")]
if sorted(got) != sorted(want):
    sys.exit("tests: %s" % got)
for t in tests:
    path = files[t["file"]]
    text = open(path, encoding="utf-8").read()
    start, end, line, column = t["at"]
    name = t["name"].split(" > ")[-1].split(".")[-1]
    if not text[start:end].startswith('"') or name not in text[start:end]:
        sys.exit("the place of %s cuts %r out of %s" % (t["name"], text[start:end], path))
    if text.count("\n", 0, start) + 1 != line:
        sys.exit("the line of %s is %d" % (t["name"], line))
EOF
); then
    passed=$((passed+1))
else
    failed=$((failed+1)); echo "FAIL decl_ide_tests: the groups and tests in declarations.json: $out"
fi
printf 'mod ui_tests;\nimport ( std.testing )\ntests "ui" { test "opens" { count : long = "many"; } }\n' > "$DECL/tests/ui.sharp"
timeout -s KILL 300 "$SHARP" "$COMPILER" -P "$DECL" -ide "$WORK/decl_ide" 2>&1 | grep -v "^Executed in\|^vm exiting\|^$" > "$WORK/decl_ide_mistake.txt"
if grep -q "^error\[E" "$WORK/decl_ide_mistake.txt" && grep -A1 "^error\[E" "$WORK/decl_ide_mistake.txt" | grep -q "tests/ui.sharp:3"; then
    passed=$((passed+1))
else
    failed=$((failed+1)); echo "FAIL decl_ide_mistake: a mistake in a test's body is not reported under -ide:"
    head -6 "$WORK/decl_ide_mistake.txt" | sed 's/^/        /'
fi

echo "ide tests: $passed passed, $failed failed"
[ $failed = 0 ]
