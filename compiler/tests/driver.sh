#!/bin/bash
# The driver's options that name FOLDERS and THREADS: `-L <folder>` and `-j <n>` (main.sharp, configuration/,
# source_folders.sharp; doc/codegen.md 8.2 and 13.5). The suite runner, the benchmark script and
# every build tool call the compiler as
#
#       <sharpc> <files> -j 1 -o <exe> -L <library>
#
# so these two must behave as the C++ compiler's do.
#
#   tests/driver.sh
#       SHARP=<the runtime>  COMPILER=<the compiled bootstrap compiler>
#       LIBRARY=<the standard library folder>  OUT=<a folder to work in>
#       (defaults: ~/sharp_work/sharp_dev/sharp, ~/sharp_work/out/boot/sharpc_boot,
#        ~/sharp_work/stdlib, ~/sharp_work/out/boot/driver)
#
# What is checked:
#   1. a library of its own next to the standard one: files in the folder, in a folder below it
#      and two below it are all found; a trailing `/` on the folder changes nothing; a folder
#      whose NAME ends in .sharp is not taken for a file; a file that is not .sharp is ignored
#   2. a folder whose name starts with a dot is not source (the C++ compiler skips it too): a
#      broken file in `.hidden/` does not stop the compile
#   3. a file named on the command line AND found below -L is compiled once
#   4. a library folder that does not exist is a warning, and the compile goes on
#   5. `-j`: 1 and 4 are accepted; `abc`, `0`, `-3`, `1.5` and a missing number are refused with
#      a message that names the option, and nothing is written
#   6. the same bytes every time: two compiles of one program give the same file
#   7. COMPILERS SIDE BY SIDE: 4 compiles started at the same moment, 3 times over, must each
#      write the file a compile on its own writes. (With file.walk() they read each other's
#      folder listings - a temporary file named after the clock - and failed with "file ...
#      doesnt exist!" or compiled with library files missing; 13.5.)
#
#   8. THE OUTPUT FILE: without `-o` the executable is `out` in the current folder (as the C++
#      compiler names it); with `-c` nothing is written
#   9. THE EXIT CODE: 0 after a compile without errors, 1 for a program with errors, for an
#      option that is refused and for a file that does not exist
#  10. `-run`: the program is started after the compile (the runtime is `sharp` on the PATH) and
#      its output follows the compiler's; without a `sharp` on the PATH that is said
#  11. PROJECTS: `--new-project` makes the folder, a main.sharp and a settings.json that is JSON;
#      a second `--new-project` of the same name is refused; `-P <folder>` writes
#      build/outputs/<output>, with the library given by `-L`; the second build finds every file
#      unchanged (the build cache), `--clean` finds every file changed again, `-cacheoff` does
#      not use the cache; "output", "extern_lib", "release" of settings.json are followed; a
#      setting with the wrong kind of value and an unknown "target_api" are refused; a name that
#      is not a setting is a warning with the nearest setting, and the build goes on; a
#      settings.json that is not JSON stops the build
#  12. `-cache <folder>` keeps the cache in that folder, also without a project
#  13. `-sni <folder>` writes the native interface header there (sni.h), also for a program
#      without native functions
#  14. an option given an empty value, or an option where its value should be, is refused with a
#      message naming the option; `-j 00`, a too large `-errlmt` and an unknown `-target` too;
#      two options that compete (-run with -coverage, -c with -profile ...) are refused as well
#  15. an empty argument reaches the PROGRAM as "" (the runtime used to die with SIGSEGV)
#  16. `-o` naming a source file is refused and the source kept; a folder named x.sharp is refused;
#      a missing source file gets did-you-mean
#  17. `-errlmt` limits the syntax errors as well
#  18. `-ir` and `-analysis` show the program's last file when `-L` adds the library after it
#  19. `-run` ends with the program's exit code (main's result, 1 after an uncaught exception), and
#      with 1 and the compiler's own message when there is no runtime on the PATH
#  20. an empty settings.json stops the build; a setting given twice, and `-o` overruled by
#      settings.json, are warnings; a project without the library gets ONE error, E0962
#  21. a module that is missing because `-ignoredir` left its file out: the E0303 says which file
#      declares it and that it was left out (left_out_modules.sharp)
#  22. THE TESTS OF A PROJECT (project.sharp): the `tests` folder is left out of the program;
#      `-tests` builds program and tests together as <output>_tests and starts at the tests' main,
#      which may call the program's own main; "tests_folder" names another folder; -tests without
#      a tests folder, or without a project, is refused; -testdir does the same for listed files
#  23. A LIBRARY'S MAIN is never where the program starts (main_function.sharp): a program built
#      with another program as a library starts at its own main, also when both are the same
#      function of `mod main`; the library's code still calls the library's; none of its own: E0931
#  24. A COMPONENT WRITTEN IN ANOTHER FILE: a mistake in it is said once, there, and a `get` of what
#      it would provide is not the internal error E0991; a definition of ANOTHER type with the name
#      asked for (two modules each declare a `clock`) is E0903 with both types' modules
#
# Prints one line per failure and a summary; exits 1 when anything failed.
SHARP=${SHARP:-${SHARP_WORK:-$HOME/sharp_work}/sharp_dev/sharp}
COMPILER=${COMPILER:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/sharpc_boot}
LIBRARY=${LIBRARY:-${SHARP_WORK:-$HOME/sharp_work}/stdlib}
OUT=${OUT:-${SHARP_WORK:-$HOME/sharp_work}/out/boot/driver}
WORK="$OUT/work"
rm -rf "${OUT:?}/work"      # what an earlier run left: a stale file must not pass for a new one
mkdir -p "$WORK/src" "$WORK/my lib/sub/deeper" "$WORK/my lib/folder.sharp" "$WORK/my lib/.hidden" "$WORK/a" "$WORK/b"
cd "$WORK" || exit 1

printf 'mod main;\nimport (helper)\ndef main() { println("sum " + (top_value() + helper_value() + deep_value())); }\n' > src/prog.sharp
printf 'mod helper;\ndef top_value() : _int64 { return 100; }\n' > "my lib/top.sharp"
printf 'mod helper;\ndef helper_value() : _int64 { return 20; }\n' > "my lib/sub/helper.sharp"
printf 'mod helper;\ndef deep_value() : _int64 { return 3; }\n' > "my lib/sub/deeper/deep.sharp"
printf 'this is not Sharp\n' > "my lib/notes.txt"
printf 'mod helper;\ndef broken( { this does not parse\n' > "my lib/.hidden/broken.sharp"

passed=0
failed=0
pass() { passed=$((passed+1)); }
fail() { failed=$((failed+1)); echo "FAIL  $1"; shift; for line in "$@"; do echo "        $line"; done; }

# compile <log> <arguments...>: one run of the bootstrap compiler
compile() {
    local log=$1; shift
    timeout -s KILL 300 "$SHARP" "$COMPILER" "$@" > "$log" 2>&1
}

# builds_and_prints <name> <text> <arguments...>: the compile writes <name>.exe and the program prints <text>
builds_and_prints() {
    local name=$1 text=$2; shift 2
    compile "$name.txt" "$@" -o "$name.exe"
    if [ ! -f "$name.exe" ]; then
        fail "$name" "nothing was written:" "$(grep -m1 -A3 "error" "$name.txt" | head -4)"
    elif [ "$("$SHARP" "$name.exe" 2>&1 | head -1)" != "$text" ]; then
        fail "$name" "the program printed \`$("$SHARP" "$name.exe" 2>&1 | head -1)\`, not \`$text\`"
    else
        pass
    fi
}

# refused <name> <text the message must contain> <arguments...>: the compile writes nothing and says why
refused() {
    local name=$1 text=$2; shift 2
    compile "$name.txt" "$@" -o "$name.exe"
    if [ -f "$name.exe" ]; then
        fail "$name" "a file was written; the option should have been refused"
    elif ! grep -q -- "$text" "$name.txt"; then
        fail "$name" "the message does not contain \`$text\`:" "$(head -2 "$name.txt")"
    else
        pass
    fi
}

# ---- 1 - 4: -L
builds_and_prints nested          "sum 123" src/prog.sharp -j 1 -L "$LIBRARY" -L "my lib"
builds_and_prints trailing_slash  "sum 123" src/prog.sharp -j 1 -L "$LIBRARY" -L "my lib/"
builds_and_prints named_twice     "sum 123" src/prog.sharp "my lib/sub/helper.sharp" -j 1 -L "$LIBRARY" -L "my lib"
builds_and_prints folder_twice    "sum 123" src/prog.sharp -j 1 -L "$LIBRARY" -L "my lib" -L "my lib/sub"
builds_and_prints missing_folder  "sum 123" src/prog.sharp -j 1 -L "$LIBRARY" -L "no such folder" -L "my lib"
grep -q "warning: library path: .*no such folder" missing_folder.txt && pass || fail "missing_folder" "no warning about the folder that does not exist"
grep -q "broken.sharp" nested.txt && fail "nested" "a file in a folder whose name starts with a dot was compiled" || pass

# ---- 5: -j
builds_and_prints threads_4       "sum 123" src/prog.sharp -j 4 -L "$LIBRARY" -L "my lib"
refused threads_word     "option \`-j\`" src/prog.sharp -j abc -L "$LIBRARY" -L "my lib"
refused threads_zero     "option \`-j\`" src/prog.sharp -j 0 -L "$LIBRARY" -L "my lib"
refused threads_negative "option \`-j\`" src/prog.sharp -j -3 -L "$LIBRARY" -L "my lib"
refused threads_fraction "option \`-j\`" src/prog.sharp -L "$LIBRARY" -L "my lib" -j 1.5
refused threads_missing  "option \`-j\`" src/prog.sharp -L "$LIBRARY" -L "my lib" -j

# ---- 6: the same bytes every time (the output is named the same: the manifest carries the name)
(cd a && compile ../same_a.txt ../src/prog.sharp -j 1 -L "$LIBRARY" -L "../my lib" -o prog.exe)
(cd b && compile ../same_b.txt ../src/prog.sharp -j 1 -L "$LIBRARY" -L "../my lib" -o prog.exe)
if [ -f a/prog.exe ] && cmp -s a/prog.exe b/prog.exe; then pass; else fail "same_bytes" "two compiles of one program wrote different files (or none)"; fi

# ---- 7: compilers side by side
side_by_side_failures=0
for round in 1 2 3; do
    for k in 1 2 3 4; do
        mkdir -p "side_${round}_$k"
        (cd "side_${round}_$k" && compile log.txt ../src/prog.sharp -j 1 -L "$LIBRARY" -L "../my lib" -o prog.exe) &
    done
    wait
    for k in 1 2 3 4; do
        if ! cmp -s a/prog.exe "side_${round}_$k/prog.exe"; then
            side_by_side_failures=$((side_by_side_failures+1))
            [ $side_by_side_failures -le 3 ] && echo "        side by side, round $round, compile $k: $(grep -m1 "error\|^parsed" "side_${round}_$k/log.txt" | cut -c1-150)"
        fi
    done
done
if [ $side_by_side_failures = 0 ]; then pass; else fail "side_by_side" "$side_by_side_failures of 12 compiles started 4 at a time did not write the file a compile alone writes"; fi

# ---- 8 - 10: the output file, the exit code, -run
printf 'mod main;
def main() { println("ran"); }
' > src/hello.sharp
printf 'mod main;
def main() { count : _int64 = "text"; }
' > src/wrong.sharp
# exits_with <name> <code> <arguments...>
exits_with() {
    local name=$1 code=$2; shift 2
    compile "$name.txt" "$@"
    local got=$?
    if [ $got = "$code" ]; then pass; else fail "$name" "the compiler ended with exit code $got, not $code:" "$(tail -2 "$name.txt")"; fi
}
mkdir -p default_out && (cd default_out && compile ../default_out.txt ../src/hello.sharp -j 1 -L "$LIBRARY")
if [ -f default_out/out ] && [ "$("$SHARP" default_out/out 2>&1 | head -1)" = "ran" ]; then pass; else fail "default_out" "without -o the file \`out\` was not written (or does not run)"; fi
mkdir -p compile_only && (cd compile_only && compile ../compile_only.txt ../src/hello.sharp -c -j 1 -L "$LIBRARY")
if [ -z "$(ls compile_only)" ] && grep -q "^analysis complete" compile_only.txt; then pass; else fail "compile_only" "-c wrote a file, or the analysis did not finish"; fi
exits_with exit_good 0 src/hello.sharp -j 1 -L "$LIBRARY" -o exit_good.exe
exits_with exit_errors 1 src/wrong.sharp -j 1 -L "$LIBRARY" -o exit_errors.exe
[ -f exit_errors.exe ] && fail "exit_errors" "a program with errors was written"
exits_with exit_option 1 src/hello.sharp -no-such-option -L "$LIBRARY" -o exit_option.exe
exits_with exit_missing 1 src/not_there.sharp -L "$LIBRARY" -o exit_missing.exe

mkdir -p bin
printf '#!/bin/bash
exec "%s" "$@"
' "$SHARP" > bin/sharp
chmod +x bin/sharp
PATH="$WORK/bin:$PATH" compile run.txt src/hello.sharp -j 1 -L "$LIBRARY" -o run.exe -run
if grep -q "^ran" run.txt && grep -q "^code generation: " run.txt; then pass; else fail "run" "-run did not start the program:" "$(tail -3 run.txt)"; fi
# (-run needs no `sharp` on the PATH: the program is run by the runtime that runs the compiler)
PATH="/usr/bin:/bin" compile run_no_runtime.txt src/hello.sharp -j 1 -L "$LIBRARY" -o run2.exe -run
if grep -q "^ran" run_no_runtime.txt; then pass; else fail "run_no_runtime" "-run did not run the program without a runtime on the PATH:" "$(tail -2 run_no_runtime.txt)"; fi

# ---- 11: projects
compile new_project.txt --new-project demo
if [ -f demo/src/main.sharp ] && [ -d demo/build/outputs ] && grep -q '"output": "demo"' demo/settings.json; then pass; else fail "new_project" "the project folder is not complete:" "$(find demo 2>&1 | head -8)"; fi
exits_with new_project_twice 1 --new-project demo
compile project.txt -P demo -L "$LIBRARY"
if [ -f demo/build/outputs/demo ] && [ "$("$SHARP" demo/build/outputs/demo 2>&1 | head -1)" = "hello, world!" ]; then pass; else fail "project" "build/outputs/demo was not written (or does not run):" "$(tail -2 project.txt)"; fi
compile project_again.txt -P demo -L "$LIBRARY"
if grep -q "^parsed .* [1-9][0-9]* unchanged since the last build, 0 new or changed" project_again.txt; then pass; else fail "project_again" "the second build did not find every file unchanged:" "$(grep "^parsed" project_again.txt)"; fi
compile project_clean.txt -P demo -L "$LIBRARY" --clean
if grep -q "^parsed .* 0 unchanged since the last build" project_clean.txt; then pass; else fail "project_clean" "--clean did not forget the cache:" "$(grep "^parsed" project_clean.txt)"; fi
compile project_cacheoff.txt -P demo -L "$LIBRARY" -cacheoff
if grep -q "^parsed [0-9]* file(s), no errors$" project_cacheoff.txt; then pass; else fail "project_cacheoff" "-cacheoff still used the cache:" "$(grep "^parsed" project_cacheoff.txt)"; fi
printf '{ "name": "demo", "output": "app", "extern_lib": [ "%s" ], "release": true, "ignore_folders": [ "build" ] }
' "$LIBRARY" > demo/settings.json
(cd demo && compile ../project_settings.txt -p)
if [ -f demo/build/outputs/app ] && [ -f demo/build/outputs/app.names ] && [ "$("$SHARP" demo/build/outputs/app 2>&1 | head -1)" = "hello, world!" ]; then pass; else fail "project_settings" "settings.json (output, extern_lib, release) was not followed:" "$(tail -2 project_settings.txt)"; fi
printf '{ "output": 5 }
' > demo/settings.json
exits_with settings_wrong_type 1 -P demo -L "$LIBRARY"
grep -q "settings option: output" settings_wrong_type.txt && pass || fail "settings_wrong_type" "the message does not name the setting:" "$(tail -1 settings_wrong_type.txt)"
printf '{ "target_api": "9.9" }
' > demo/settings.json
exits_with settings_library_version 1 -P demo -L "$LIBRARY"
printf '{ "ouptut": "app", "version": "2.5", "extern_lib": [ "%s" ], "ignore_folders": [ "build" ] }
' "$LIBRARY" > demo/settings.json
compile settings_unknown.txt -P demo
if grep -q 'unknown setting `ouptut` is ignored: did you mean `output`' settings_unknown.txt && ! grep -q 'unknown setting `version`' settings_unknown.txt && [ -f demo/build/outputs/out ]; then pass; else fail "settings_unknown" "a misspelt setting: no warning with the nearest name, or the build did not go on:" "$(grep "warning\|error" settings_unknown.txt | head -2)"; fi
printf '{ "output": "app",
' > demo/settings.json
exits_with settings_not_json 1 -P demo -L "$LIBRARY"
grep -q "settings.json is not JSON" settings_not_json.txt && pass || fail "settings_not_json" "the message does not say the file is not JSON:" "$(head -2 settings_not_json.txt)"

# ---- 12, 13: -cache <folder>, an option that is accepted but not acted on
compile cache_first.txt src/hello.sharp -j 1 -L "$LIBRARY" -cache "$WORK/my cache" -o cache.exe
compile cache_second.txt src/hello.sharp -j 1 -L "$LIBRARY" -cache "$WORK/my cache" -o cache.exe
if [ -f "my cache/files/cache_info.data" ] && grep -q " 0 new or changed" cache_second.txt; then pass; else fail "cache_folder" "-cache <folder> did not keep the cache there:" "$(grep "^parsed" cache_second.txt)"; fi
compile native_dir.txt src/hello.sharp -j 1 -L "$LIBRARY" -sni generated -o native_dir.exe
if [ -f native_dir.exe ] && grep -q "SNI_VERSION" generated/sni.h; then pass; else fail "native_dir" "-sni <folder>: no executable, or no sni.h in the folder"; fi

# ---- 14 - 20: what the completeness critics found (doc/codegen.md 13.8)
# 14. a value-taking option with an empty value, or with an option where its value should be,
#     is refused and names the option (it used to crash the VM: `-o ""`, or swallow `-c`)
refused empty_value      "option \`-o\` was given an empty value" src/hello.sharp -L "$LIBRARY" -o ""
refused option_as_value  "the argument after it, \`-c\`, is an option" src/hello.sharp -L "$LIBRARY" -v -c
refused threads_zeros    "option \`-j\`" src/hello.sharp -L "$LIBRARY" -j 00
refused errlmt_huge      "above 100000" src/hello.sharp -L "$LIBRARY" -errlmt 99999999999999999999
refused target_unknown   "the platforms are \`alpha\`" src/hello.sharp -L "$LIBRARY" -target bad
exits_with empty_argument 1 "" src/hello.sharp -L "$LIBRARY"
#     ... and options that compete: one of -run / -coverage / -profile, -watch with -run only, none of the runs
#     with an option that writes no program, -coverage-build not with -coverage, -args only with a run
refused run_and_coverage   "\`-run\` and \`-coverage\` were given together" src/hello.sharp -L "$LIBRARY" -run -coverage
refused run_and_profile    "\`-run\` and \`-profile\` were given together" src/hello.sharp -L "$LIBRARY" -profile -run
refused coverage_and_profile "\`-coverage\` and \`-profile\` were given together" src/hello.sharp -L "$LIBRARY" -coverage-min 50 -profile-out there
refused watch_and_coverage "\`-watch\` and \`-coverage\` were given together" src/hello.sharp -L "$LIBRARY" -watch -coverage
refused watch_and_profile  "\`-watch\` and \`-profile\` were given together" src/hello.sharp -L "$LIBRARY" -profile -watch
refused only_compile_and_run "\`-c\` writes no program" src/hello.sharp -L "$LIBRARY" -c -run
refused only_compile_and_profile "\`-c\` writes no program" src/hello.sharp -L "$LIBRARY" -profile -c
refused tree_and_run       "\`-parsetree\` writes no program" src/hello.sharp -L "$LIBRARY" -parsetree -run
refused build_and_coverage "\`-coverage-build\` and \`-coverage\` were given together" src/hello.sharp -L "$LIBRARY" -coverage-build -coverage
refused arguments_no_run   "\`-args\` was given without" src/hello.sharp -L "$LIBRARY" -args "one two"
#     ... the installed starter names its library FIRST on the line (-installed-stdlib): it is the
#     library when no -stdlib is given, a -stdlib wins over it, and an option that lost its value at
#     the end of the line says so (the starter's own word stood there, and was taken for the value)
builds_and_prints starter_library "sum 123" -installed-stdlib "$LIBRARY" src/prog.sharp -j 1 -L "my lib"
builds_and_prints starter_library_second "sum 123" -installed-stdlib "no such folder" src/prog.sharp -j 1 -L "my lib" -stdlib "$LIBRARY"
compile lost_value.txt -installed-stdlib "$LIBRARY" src/prog.sharp -L "my lib" -run -args
if grep -q "option \`-args\` needs the arguments of the program after it, and nothing follows" lost_value.txt; then pass; else fail "lost_value" "the message is not about -args:" "$(head -2 lost_value.txt)"; fi
compile lost_folder.txt -installed-stdlib "$LIBRARY" src/prog.sharp -L "my lib" -profile-out
if grep -q "option \`-profile-out\` needs .* after it, and nothing follows" lost_folder.txt; then pass; else fail "lost_folder" "the message is not about -profile-out:" "$(head -2 lost_folder.txt)"; fi
# 15. the runtime hands an empty argument to the program as "" (it died with SIGSEGV before main)
printf 'mod main;\ndef main(args: string[]) { foreach(a in args) { print("[" + a + "]"); } println(""); }\n' > src/args.sharp
compile args.txt src/args.sharp -j 1 -L "$LIBRARY" -o args.exe
if [ "$("$SHARP" args.exe a "" b 2>&1 | head -1)" = "[a][][b]" ]; then pass; else fail "empty_program_argument" "the program did not get \`a\`, \`\`, \`b\`:" "$("$SHARP" args.exe a "" b 2>&1 | head -3)"; fi
# 16. -o naming a source file is refused and the source is untouched; a FOLDER named x.sharp is not a source
cp src/hello.sharp src/victim.sharp
exits_with output_is_source 1 src/victim.sharp -L "$LIBRARY" -o src/victim.sharp
grep -q "is one of the source files being compiled" output_is_source.txt && pass || fail "output_is_source" "the message does not say the output is a source:" "$(head -2 output_is_source.txt)"
cmp -s src/hello.sharp src/victim.sharp && pass || fail "output_is_source" "the source file was changed"
mkdir -p folder_source.sharp
refused folder_as_source "is a folder, not a source file" folder_source.sharp -L "$LIBRARY"
refused missing_source_hint "did you mean \`hello.sharp\`" src/helo.sharp -L "$LIBRARY"
# 17. -errlmt holds for syntax errors too
{ echo "mod app;"; for k in $(seq 1 30); do echo "def g$k() { x := 1 }"; done; } > src/many.sharp
compile errlmt_syntax.txt src/many.sharp -L "$LIBRARY" -errlmt 3 -c
if [ "$(grep -c '^error\[' errlmt_syntax.txt)" = 3 ] && grep -q "27 more error(s) not shown" errlmt_syntax.txt; then pass; else fail "errlmt_syntax" "-errlmt 3 did not limit the syntax errors to 3:" "$(grep -c '^error\[' errlmt_syntax.txt) shown"; fi
# 18. -ir and -analysis show the program's last file, not the library's
printf 'mod main;\ndef twice_it(x: _int64) : _int64 { return x * 2; }\ndef main() { println("" + twice_it(4)); }\n' > src/inspect.sharp
compile inspect_ir.txt src/inspect.sharp -L "$LIBRARY" -o inspect.exe -ir
grep -q "^ir of main#__srt_global.twice_it" inspect_ir.txt && pass || fail "ir_with_library" "-ir did not print the program's function"
compile inspect_analysis.txt src/inspect.sharp -L "$LIBRARY" -c -analysis
grep -q "^function main#twice_it" inspect_analysis.txt && pass || fail "analysis_with_library" "-analysis did not print the program's function"
# 19. -run: the exit code is the program's (main's result; 1 after an uncaught exception);
#     no runtime on the PATH is exit code 1 with the compiler's own message only
printf 'mod main;\ndef main() : int { return 3; }\n' > src/three.sharp
printf 'mod main;\ndef main() { throw new exception("boom"); }\n' > src/boom.sharp
PATH="$WORK/bin:$PATH" exits_with run_result 3 src/three.sharp -j 1 -L "$LIBRARY" -o three.exe -run
PATH="$WORK/bin:$PATH" exits_with run_uncaught 1 src/boom.sharp -j 1 -L "$LIBRARY" -o boom.exe -run
PATH="/usr/bin:/bin" exits_with run_no_runtime_code 3 src/three.sharp -j 1 -L "$LIBRARY" -o run3.exe -run
# 20. projects: an empty settings.json stops the build; a setting given twice and an -o that
#     settings.json overrules are warnings; without the library: one E0962 and nothing else
: > demo/settings.json
exits_with settings_empty 1 -P demo -L "$LIBRARY"
grep -q "is empty, and an empty file is not JSON" settings_empty.txt && pass || fail "settings_empty" "no message about the empty file:" "$(head -2 settings_empty.txt)"
printf '{ "output": "a", "output": "b", "extern_lib": [ "%s" ] }\n' "$LIBRARY" > demo/settings.json
compile settings_twice.txt -P demo -o custom
if grep -q "the setting \`output\` is given more than once" settings_twice.txt && grep -q "\-o custom is overruled by settings.json" settings_twice.txt; then pass; else fail "settings_twice" "no warning for a setting given twice or for the overruled -o:" "$(grep warning settings_twice.txt | head -2)"; fi
printf '{ "output": "demo" }\n' > demo/settings.json
exits_with no_library 1 -P demo
if [ "$(grep -c '^error\[' no_library.txt)" = 1 ] && grep -q "error\[E0962\]" no_library.txt && grep -q "standard_library" no_library.txt; then pass; else fail "no_library" "not exactly one E0962 naming standard_library:" "$(grep '^error' no_library.txt | head -4)"; fi
# 21. -ignoredir takes away the only file of a module the program imports: the E0303 names the
#     file and says it was left out; a build that leaves nothing out says nothing of the kind
mkdir -p shop/model shop/app
printf 'mod model;
class person { name : string = "x"; }
' > shop/model/person.sharp
printf 'mod main;
import (model)
def main() { p := new person(); println(p.name); }
' > shop/app/main.sharp
exits_with left_out_module 1 shop/app/main.sharp -L shop/model -L "$LIBRARY" -ignoredir shop/model -c
if grep -q "model/person.sharp\` declares module \`model\`, but it was left out of this build" left_out_module.txt; then pass; else fail "left_out_module" "the E0303 does not say the module's file was left out:" "$(grep -m1 -A8 'E0303' left_out_module.txt | grep 'note' | head -2)"; fi
exits_with not_left_out 0 shop/app/main.sharp -L shop/model -L "$LIBRARY" -c
grep -q "left out of this build" not_left_out.txt && fail "not_left_out" "a build that leaves nothing out talks about files left out" || pass
# 22. the tests of a project
# (a new project comes with a first test: built with -tests, it passes)
compile new_project_tests.txt -P demo -L "$LIBRARY" -tests
if [ -f demo/tests/main_tests.sharp ] && "$SHARP" demo/build/outputs/demo_tests 2>&1 | grep -q "all 1 tests passed"; then pass; else fail "new_project_tests" "the first test of a new project was not made, did not build or did not pass:" "$(tail -3 new_project_tests.txt)"; fi
mkdir -p market/src market/tests
printf '{ "output": "market", "extern_lib": [ "%s" ] }\n' "$LIBRARY" > market/settings.json
printf 'mod main;
def price(count: _int64) : _int64 { return count * 3; }
def main() { println("the program"); }
' > market/src/main.sharp
printf 'mod market_tests;
import (main)
def main() { println("the tests: " + price(2)); main#main(); }
' > market/tests/price_tests.sharp
compile project_program.txt -P market
if [ -f market/build/outputs/market ] && [ "$("$SHARP" market/build/outputs/market 2>&1 | head -1)" = "the program" ]; then pass; else fail "project_program" "the program of a project with a tests folder was not built, or is not the program:" "$(tail -3 project_program.txt)"; fi
compile project_tests.txt -P market -tests
if [ -f market/build/outputs/market_tests ] && [ "$("$SHARP" market/build/outputs/market_tests 2>&1 | tr '\n' '|')" = "the tests: 6|the program|" ]; then pass; else fail "project_tests" "-tests did not build market_tests, or it does not start at the tests' main:" "$(tail -3 project_tests.txt)"; fi
# (the program is still the program after the tests were built)
compile project_program_again.txt -P market
if [ "$("$SHARP" market/build/outputs/market 2>&1 | head -1)" = "the program" ]; then pass; else fail "project_program_again" "after a tests build the program is no longer the program"; fi
# two mains in the tests folder are two entry points
printf 'mod more_tests;\ndef main() { }\n' > market/tests/second.sharp
exits_with project_tests_two_mains 1 -P market -tests
grep -q "error\[E0930\]" project_tests_two_mains.txt && pass || fail "project_tests_two_mains" "two mains in the tests folder are not E0930:" "$(grep "^error" project_tests_two_mains.txt | head -2)"
rm market/tests/second.sharp
# another folder name
mv market/tests market/checks
printf '{ "output": "market", "tests_folder": "checks", "extern_lib": [ "%s" ] }\n' "$LIBRARY" > market/settings.json
compile project_tests_named.txt -P market -tests
if [ "$("$SHARP" market/build/outputs/market_tests 2>&1 | head -1)" = "the tests: 6" ]; then pass; else fail "project_tests_named" "\"tests_folder\" was not used:" "$(tail -3 project_tests_named.txt)"; fi
compile project_program_named.txt -P market
if [ "$("$SHARP" market/build/outputs/market 2>&1 | head -1)" = "the program" ]; then pass; else fail "project_program_named" "the folder \"tests_folder\" names was not left out of the program:" "$(tail -3 project_program_named.txt)"; fi
# -tests -run runs them; -test-only runs a part (the tests here print, they do not use std.testing: the
# argument reaching the program is what is checked)
printf 'mod market_tests;
import (main, platform)
def main() { given := program_arguments(); println("tests got " + sizeof(given) + (sizeof(given) == 2 ? ": " + given[0] + " " + given[1] : "")); }
' > market/checks/price_tests.sharp
PATH="$WORK/bin:$PATH" compile project_tests_run.txt -P market -tests -run
grep -q "^tests got 0" project_tests_run.txt && pass || fail "project_tests_run" "-tests -run did not run the tests:" "$(tail -3 project_tests_run.txt)"
PATH="$WORK/bin:$PATH" compile project_tests_run_only.txt -P market -tests -run -test-only "prices > two cost six"
grep -q "^tests got 2: -test-only prices > two cost six" project_tests_run_only.txt && pass || fail "project_tests_run_only" "-test-only did not reach the tests:" "$(tail -3 project_tests_run_only.txt)"
# no tests folder; no project
printf '{ "output": "market", "extern_lib": [ "%s" ] }\n' "$LIBRARY" > market/settings.json
exits_with project_no_tests 1 -P market -tests
grep -q "the project has no tests" project_no_tests.txt && pass || fail "project_no_tests" "no message about the missing tests folder:" "$(head -2 project_no_tests.txt)"
exits_with tests_without_project 1 market/src/main.sharp -L "$LIBRARY" -tests -c
grep -q "there is no project here" tests_without_project.txt && pass || fail "tests_without_project" "no message for -tests without a project:" "$(head -2 tests_without_project.txt)"
# -testdir: the same choice of main for files that are listed
exits_with testdir_two_mains 1 market/src/main.sharp market/checks/price_tests.sharp -L "$LIBRARY" -c
grep -q "error\[E0930\]" testdir_two_mains.txt && pass || fail "testdir_two_mains" "without -testdir the two mains are not E0930"
compile testdir.txt market/src/main.sharp market/checks/price_tests.sharp -j 1 -L "$LIBRARY" -testdir market/checks -o testdir.exe
if [ "$("$SHARP" testdir.exe 2>&1 | head -1)" = "tests got 0" ]; then pass; else fail "testdir" "-testdir did not make the tests' main the entry point:" "$(tail -3 testdir.txt)"; fi

# 23. a program built with ANOTHER PROGRAM as a library: it starts at its own main, the library's
#     main stays an ordinary function that the library's code still calls - even when both are
#     `mod main; def main(args: string[])`; with no main of its own it is refused (E0931)
mkdir -p shop_app/src shop_checks/src shop_plain/src
printf 'mod main;
def greeting() : string { return "the app says hello"; }
def start_app() : int { args := new string[0]; return main(args); }
def main(args: string[]) : int { println("the app ran"); return 7; }
' > shop_app/src/main.sharp
printf 'mod main;
def main(args: string[]) : int { println("the checks ran"); println(greeting()); println("start_app gave " + start_app()); return 0; }
' > shop_checks/src/main.sharp
printf 'mod plain;\ndef nothing() { }\n' > shop_plain/src/plain.sharp
printf '{ "output": "shop_checks", "standard_library": "%s", "extern_lib": [ "../shop_app/src" ] }\n' "$LIBRARY" > shop_checks/settings.json
printf '{ "output": "shop_plain", "standard_library": "%s", "extern_lib": [ "../shop_app/src" ] }\n' "$LIBRARY" > shop_plain/settings.json
for level in "" "-O"; do
    compile library_main$level.txt -P shop_checks $level
    if [ "$("$SHARP" shop_checks/build/outputs/shop_checks 2>&1 | tr '\n' '|')" = "the checks ran|the app says hello|the app ran|start_app gave 7|" ]; then pass
    else fail "library_main$level" "the program did not start at its own main, or the library's main was not the one the library calls:" "$(tail -3 library_main$level.txt)" "$("$SHARP" shop_checks/build/outputs/shop_checks 2>&1 | head -4)"; fi
done
exits_with library_main_only 1 -P shop_plain
if [ "$(grep -c '^error\[' library_main_only.txt)" = 1 ] && grep -q "error\[E0931\]" library_main_only.txt; then pass; else fail "library_main_only" "a program with no main of its own did not get one E0931:" "$(grep '^error' library_main_only.txt | head -3)"; fi
# (two mains in the program's OWN files are still two entry points, with or without a library's)
printf 'mod other;\ndef main() { }\n' > shop_checks/src/second.sharp
exits_with library_main_two_own 1 -P shop_checks
grep -q "error\[E0930\]" library_main_two_own.txt && pass || fail "library_main_two_own" "two mains of the program's own are not E0930:" "$(grep '^error' library_main_two_own.txt | head -2)"
rm shop_checks/src/second.sharp

# 24. a component in a library file. (a) its definition is a mistake (a misspelled word): that is
#     the one message; the program's `get<clock>()` keeps the type it names, so the file that asks
#     gets no E0991 ("no type, and no message says why"). (b) the definition provides the `clock`
#     of another module than the one asked for: E0903 names both with their modules
mkdir -p parts_lib asks_parts/src two_clocks_lib two_clocks/src
cat > parts_lib/parts.sharp <<'EOF'
mod parts;
import ( std.di )
interface clock { def now() : _int64; }
class wall_clock : clock { override def now() : _int64 { return 7; } }
component { single { replacable<clock>() { return new wall_clock(); } } }
EOF
cat > asks_parts/src/main.sharp <<'EOF'
mod main;
import ( parts )
def main(args: string[]) {
    time := get<clock>();
    println("it is " + time.now());
}
EOF
printf '{ "output": "asks_parts", "standard_library": "%s", "extern_lib": [ "../parts_lib" ] }\n' "$LIBRARY" > asks_parts/settings.json
exits_with broken_component 1 -P asks_parts
if grep -q "E0400" broken_component.txt && ! grep -q "E0991" broken_component.txt && [ "$(grep -c "^error" broken_component.txt)" = 1 ]; then pass
else fail "broken_component" "a mistake in a component of another file was not the one message of the build:" "$(grep "^error" broken_component.txt | head -4)"; fi

cat > two_clocks_lib/one.sharp <<'EOF'
mod one;
interface clock { def now() : _int64; }
EOF
cat > two_clocks_lib/two.sharp <<'EOF'
mod two;
interface clock { def now() : _int64; }
class ticking : clock { override def now() : _int64 { return 7; } }
component { single { new ticking() as clock } }
EOF
cat > two_clocks/src/main.sharp <<'EOF'
mod main;
import ( one )
def main(args: string[]) {
    time := get<clock>();
    println("it is " + time.now());
}
EOF
printf '{ "output": "two_clocks", "standard_library": "%s", "extern_lib": [ "../two_clocks_lib" ] }\n' "$LIBRARY" > two_clocks/settings.json
exits_with two_clocks 1 -P two_clocks
if grep -q "E0903" two_clocks.txt && grep -q "one#clock" two_clocks.txt && grep -q "this provides a .two#clock.: another type of the same name" two_clocks.txt; then pass
else fail "two_clocks" "two types of one name in a request and a definition were not told apart:" "$(head -12 two_clocks.txt)"; fi

# ---- THE STANDARD LIBRARY is said with -stdlib (and "standard_library" in settings.json): the first
# on the line counts - the installed starter puts its own at the end - and settings.json wins over
# the line. -L only ever ADDS: a second standard library given with it is one message, not thousands.
rm -rf "second library"; cp -r "$LIBRARY" "second library"
echo 'mod marked; def which_library() : string { return "the second one"; }' > "second library/marked.sharp"
printf 'mod main;\nimport ( marked )\ndef main(args: string[]) { println("built with " + which_library()); }\n' > src/which.sharp
builds_and_prints stdlib_option   "sum 123" src/prog.sharp -j 1 -stdlib "$LIBRARY" -L "my lib"
builds_and_prints stdlib_first    "built with the second one" src/which.sharp -j 1 -stdlib "second library" -stdlib "$LIBRARY"
builds_and_prints stdlib_and_own  "sum 123" src/prog.sharp -j 1 -L "my lib" -stdlib "$LIBRARY"
exits_with two_libraries 1 src/prog.sharp -j 1 -stdlib "$LIBRARY" -L "my lib" -L "second library"
if grep -q "error: two standard libraries" two_libraries.txt && grep -q "INSTEAD, say so: .-stdlib" two_libraries.txt && [ "$(grep -c "error" two_libraries.txt)" = 1 ]; then pass
else fail "two_libraries" "not the one message about a second standard library:" "$(head -3 two_libraries.txt)"; fi
exits_with two_by_L 1 src/prog.sharp -j 1 -L "$LIBRARY" -L "second library"
grep -q "error: two standard libraries" two_by_L.txt && pass || fail "two_by_L" "two standard libraries given with -L were not refused:" "$(head -2 two_by_L.txt)"
exits_with stdlib_not_one 1 src/prog.sharp -j 1 -stdlib "my lib"
grep -q "is not a standard library" stdlib_not_one.txt && pass || fail "stdlib_not_one" "a folder that is no standard library was taken for one:" "$(head -2 stdlib_not_one.txt)"
mkdir -p one_library/src; cp src/which.sharp one_library/src/main.sharp; cp -r "second library" one_library/
echo '{ "output": "one_library", "standard_library": "second library" }' > one_library/settings.json
compile one_library.txt -P one_library -j 1 -stdlib "$LIBRARY"
if [ "$("$SHARP" one_library/build/outputs/one_library 2>&1 | head -1)" = "built with the second one" ]; then pass
else fail "one_library" "settings.json's standard_library did not take the place of the command line's:" "$(head -3 one_library.txt)"; fi

# ---- mock<t>() and subject<t>() (backend/stand_ins): what cannot be written is SAID, as an error at the
# place that asks, with the name of what stands in the way - never skipped, never a wrong class.
# (what CAN be written - a class with type parameters, a function without a written result type, a class
#  of one name in two modules - is run in the suite: tests/suite/library/testing/subject_edges.sharp)
# what a mock is asked of must be a class or an interface
cat > src/mock_enum.sharp <<'EOF'
mod main;
import ( std.testing )
enum colour { red, green }
def main(args: string[]) { tests("m") { test("t") { made := mock<colour>(); }; }; finish_tests(); }
EOF
refused mock_enum "E0717" src/mock_enum.sharp -j 1 -stdlib "$LIBRARY"
grep -q "takes a class or an interface" mock_enum.txt && pass || fail "mock_enum" "E0717 does not say what mock<...>() takes:" "$(head -3 mock_enum.txt)"
cat > src/mock_number.sharp <<'EOF'
mod main;
import ( std.testing )
def main(args: string[]) { tests("m") { test("t") { made := mock<_int64>(); }; }; finish_tests(); }
EOF
refused mock_number "takes a class or an interface" src/mock_number.sharp -j 1 -stdlib "$LIBRARY"
# a function without a written result type whose value is nothing a mock can answer with: E0716, at the function
cat > src/mock_no_answer.sharp <<'EOF'
mod main;
import ( std.testing )
class gauge { level : _int64? = null; def read() := level; }
def main(args: string[]) { tests("m") { test("t") { made := mock<gauge>(); }; }; finish_tests(); }
EOF
refused mock_no_answer "E0716" src/mock_no_answer.sharp -j 1 -stdlib "$LIBRARY"
grep -q "cannot stand in for .gauge.read." mock_no_answer.txt && pass || fail "mock_no_answer" "E0716 does not name the function:" "$(head -3 mock_no_answer.txt)"
# ... and it is the ONE message: the text the compiler wrote for the mock is not called a gap of the compiler as well
if grep -q "E0991" mock_no_answer.txt || ! grep -q "^1 error(s)" mock_no_answer.txt; then
    fail "mock_no_answer_alone" "E0716 is not the only message:" "$(grep "^error" mock_no_answer.txt | head -3)"
else pass; fi
# a class that has the names the written class uses itself (a field `made`, a function `mock_state()`) is mocked
# like any other, and no warning is given about text the compiler wrote
cat > src/mock_names.sharp <<'EOF'
mod main;
import ( std.io, std.testing )
class engine {
    made : _int64 = 4;
    def mock_state() : _int64 { return 1; }
    def mock_made() : _int64 { return 2; }
}
def main(args: string[]) {
    tests("m") { test("t") { e := mock<engine>(); given { e.mock_state(); }.returns(7); expect(e.mock_state() + e.mock_made()).should_be(7); }; };
    finish_tests();
}
EOF
compile mock_names.txt src/mock_names.sharp -j 1 -stdlib "$LIBRARY" -o mock_names.exe
if [ ! -f mock_names.exe ]; then fail "mock_names" "nothing was written:" "$(grep -m1 -A3 "^error" mock_names.txt | head -4)"
elif grep -q "^warning" mock_names.txt; then fail "mock_names" "a warning about the written class:" "$(grep -m1 -A2 "^warning" mock_names.txt)"
elif ! "$SHARP" mock_names.exe 2>&1 | grep -q "all 1 tests passed"; then fail "mock_names" "the test in it does not pass:" "$("$SHARP" mock_names.exe 2>&1 | tail -3)"
else pass; fi
# a function that takes no null, handed where the function type passes a value that may be null: the refusal
# says which parameter is in the way (and the safe way round - it takes more than it is handed - is accepted)
cat > src/function_fit.sharp <<'EOF'
mod main;
import ( std.io )
class animal { tag : string = "a"; }
def hand_maybe(f: (animal?)(string)) : string { return f(null); }
def hand(f: (animal)(string)) : string { return f(new animal()); }
def name_of(a: animal) : string { return a.tag; }
def name_of_maybe(a: animal?) : string { return "m"; }
def main(args: string[]) { println(hand(name_of_maybe)); println(hand_maybe(name_of)); }
EOF
refused function_fit "takes .animal. as parameter 1, but .(animal?)(string). passes .animal?. there, which may be null" src/function_fit.sharp -j 1 -stdlib "$LIBRARY"
grep -q "^1 error(s)" function_fit.txt && pass || fail "function_fit" "the safe direction was refused too:" "$(grep "^error" function_fit.txt | head -3)"
# a field whose type cannot be null and that one constructor leaves out: E0727 names the field, its class, the
# constructor, and says what to write
cat > src/field_value.sharp <<'EOF'
mod main;
class wheel { size : _int64 = 0; }
class cart { front : wheel; cart() { front = new wheel(); } cart(n: _int64) { } }
def main(args: string[]) { c := new cart(1); }
EOF
refused field_value "E0727.: the field .front. of .cart. is not given a value" src/field_value.sharp -j 1 -stdlib "$LIBRARY"
if grep -q "the constructor .cart(_int64). does not assign it on every path" field_value.txt && grep -q "front : wheel = ...;" field_value.txt \
   && grep -q "front : wheel?;" field_value.txt; then pass
else fail "field_value_words" "E0727 does not name the constructor or say what to write:" "$(grep "= note\|= help" field_value.txt | head -4)"; fi
# a function that gives back a function value: a mock has nothing it could cast to one
cat > src/mock_function_value.sharp <<'EOF'
mod main;
import ( std.testing )
class gauge { def reader() : ()(_int64) { return { -> (_int64) return 1; }; } }
def main(args: string[]) { tests("m") { test("t") { made := mock<gauge>(); }; }; finish_tests(); }
EOF
refused mock_function_value "gives back a function value" src/mock_function_value.sharp -j 1 -stdlib "$LIBRARY"
cat > src/mock_generic_function.sharp <<'EOF'
mod main;
import ( std.testing )
class gauge { def read<t>(x: t) : _int64 { return 12; } }
def main(args: string[]) { tests("m") { test("t") { made := mock<gauge>(); }; }; finish_tests(); }
EOF
refused mock_generic_function "gauge.read. has type parameters" src/mock_generic_function.sharp -j 1 -stdlib "$LIBRARY"
grep -q "mock_generic_function.sharp:4:" mock_generic_function.txt && pass || fail "mock_generic_function" "the error is not at the line that asks for the mock:" "$(head -3 mock_generic_function.txt)"
cat > src/mock_nothing.sharp <<'EOF'
mod main;
import ( std.testing )
def main(args: string[]) { tests("m") { test("t") { made := mock<nowhere>(); }; }; finish_tests(); }
EOF
refused mock_nothing "there is no type named .nowhere." src/mock_nothing.sharp -j 1 -stdlib "$LIBRARY"
[ "$(grep -c "^error" mock_nothing.txt)" = 1 ] && pass || fail "mock_nothing" "a type that does not exist gave more than its one error:" "$(grep "^error" mock_nothing.txt | head -3)"
cat > src/subject_nothing.sharp <<'EOF'
mod main;
import ( std.testing )
interface clock { def now() : _int64; }
def main(args: string[]) { tests("m") { test("t") { made := subject<clock>(); }; }; finish_tests(); }
EOF
refused subject_nothing "subject<...>() makes a CLASS" src/subject_nothing.sharp -j 1 -stdlib "$LIBRARY"
cat > src/subject_field.sharp <<'EOF'
mod main;
import ( std.testing )
class gauge { def read<t>(x: t) : _int64 { return 12; } }
class car { inject dial : gauge; }
component parts { factory { new gauge() } }
def main(args: string[]) { tests("m") { test("t") { made := subject<car>(); }; }; finish_tests(); }
EOF
refused subject_field "its field .car.dial. injects a .gauge., and a mock cannot be written for that class" src/subject_field.sharp -j 1 -stdlib "$LIBRARY"
# a class of the program that is NAMED subject or mock is still a class: `new subject<...>(...)` is not the built-in
cat > src/subject_named.sharp <<'EOF'
mod main;
class subject<t> { held : _int64 = 0; subject(held: _int64) { self->held = held; } }
class mock<t> { held : _int64 = 5; }
def main(args: string[]) {
    one := new subject<string>(37);
    other := new mock<string>();
    println("held " + (one.held + other.held));
}
EOF
builds_and_prints subject_named "held 42" src/subject_named.sharp -j 1 -stdlib "$LIBRARY"
# the asks are found in a syntax tree read back from the build cache too: the second build, with every
# file unchanged, still writes the class
cat > src/mock_cached.sharp <<'EOF'
mod main;
import ( std.io, std.testing )
interface clock { def now() : _int64; }
def main(args: string[]) {
    tests("m") { test("t") { c := mock<clock>(); given { c.now(); }.returns(5); expect(c.now()).should_be(5); }; };
    finish_tests();
}
EOF
compile mock_cached_1.txt src/mock_cached.sharp -j 1 -stdlib "$LIBRARY" -cache mock_cache -o mock_cached.exe
rm -f mock_cached.exe
compile mock_cached_2.txt src/mock_cached.sharp -j 1 -stdlib "$LIBRARY" -cache mock_cache -o mock_cached.exe
if [ -f mock_cached.exe ] && "$SHARP" mock_cached.exe 2>&1 | grep -q "all 1 tests passed"; then pass
else fail "mock_cached" "a mock in a file read back from the build cache was not written:" "$(grep -m1 -A3 "error" mock_cached_2.txt | head -4)"; fi

# ---- std.testing: an exception a test did not expect is SHOWN, written as the runtime writes one nobody
# caught - the calls, then its class and what it said - and the tests after it still run
cat > src/unexpected.sharp <<'EOF'
mod main;
import ( std.io, std.testing )
class till {
    open : bool = false;
    helper : till? = null;
    def sell() : _int64 { if(!open) { throw new illegal_state_exception("the till is closed"); } return 1; }
    def ask_helper() : _int64 { return helper!!.sell(); }
}
def main(args: string[]) {
    tests("m") {
        test("says something") { new till().sell(); };
        test("says nothing") { new till().ask_helper(); };
        test("after them") { expect(1 + 1).should_be(2); };
    };
    finish_tests();
}
EOF
compile unexpected.txt src/unexpected.sharp -j 1 -stdlib "$LIBRARY" -o unexpected.exe
"$SHARP" unexpected.exe > unexpected_run.txt 2>&1
if grep -q "Unhandled exception in this test (most recent call last):" unexpected_run.txt \
   && grep -q "illegal_state_exception: the till is closed" unexpected_run.txt \
   && grep -q 'unexpected.sharp", line 6, in main#till.sell()$' unexpected_run.txt; then pass
else fail "unexpected" "an unexpected exception is not shown with its calls, class and message:" "$(grep -A6 "Unhandled exception" unexpected_run.txt | head -8)"; fi
# an exception that says nothing itself: its class stands alone
grep -q "^ *nullptr_exception$" unexpected_run.txt && pass \
    || fail "unexpected_silent" "an exception without a message is not named:" "$(grep -A8 "says nothing" unexpected_run.txt | head -9)"
# the calls are clean: no address and instruction behind a function, nothing of the framework or of the
# exception making itself, and the last call of the list is the line that threw
if grep -q '\] \$[0-9]' unexpected_run.txt || grep -q "std/testing/\|std/exceptions.sharp\|__srt_global" unexpected_run.txt; then
    fail "unexpected_clean" "the calls of an exception in a test are not clean:" "$(grep -A8 "says something" unexpected_run.txt | head -9)"
else pass; fi
# an exception thrown INSIDE the framework (a verify block that calls no mock): the calls shown end at the
# line of the test that asked - never an empty list
cat > src/verify_nothing.sharp <<'EOF'
mod main;
import ( std.io, std.testing )
interface clock { def now() : _int64; }
def check_nothing() {
    verify { }.once();
}
def main(args: string[]) {
    tests("m") { test("t") { c := mock<clock>(); check_nothing(); }; };
    finish_tests();
}
EOF
compile verify_nothing.txt src/verify_nothing.sharp -j 1 -stdlib "$LIBRARY" -o verify_nothing.exe
"$SHARP" verify_nothing.exe > verify_nothing_run.txt 2>&1
if grep -q 'verify_nothing.sharp", line 8, in ' verify_nothing_run.txt \
   && grep -q 'verify_nothing.sharp", line 5, in main#check_nothing()' verify_nothing_run.txt \
   && grep -q "block did not call a mock" verify_nothing_run.txt && ! grep -q "std/testing/" verify_nothing_run.txt; then pass
else fail "verify_nothing" "an exception thrown inside the framework does not show the line of the test:" "$(grep -A8 "Unhandled" verify_nothing_run.txt | head -10)"; fi
# ... and the same for an exception nobody catches at all, as the runtime writes it
cat > src/uncaught.sharp <<'EOF'
mod main;
import ( std.io )
def sell() : _int64 { throw new illegal_state_exception("the till is closed"); }
def main(args: string[]) { sell(); }
EOF
compile uncaught.txt src/uncaught.sharp -j 1 -stdlib "$LIBRARY" -o uncaught.exe
"$SHARP" uncaught.exe > uncaught_run.txt 2>&1
if grep -q "Unhandled exception on thread Main (most recent call last):" uncaught_run.txt \
   && grep -q 'uncaught.sharp", line 3, in main#sell()$' uncaught_run.txt \
   && [ "$(tail -1 uncaught_run.txt)" = "illegal_state_exception: the till is closed" ] \
   && ! grep -q '\] \$[0-9]\|std/exceptions.sharp\|__srt_global' uncaught_run.txt; then pass
else fail "uncaught" "an exception nobody caught is not written cleanly:" "$(cat uncaught_run.txt | head -8)"; fi
grep -q "ok    after them" unexpected_run.txt && grep -q "2 failed, 1 passed" unexpected_run.txt && pass \
    || fail "unexpected_goes_on" "the tests after an exception did not run:" "$(tail -4 unexpected_run.txt)"

echo "driver tests: $passed passed, $failed failed   (work folder: $WORK)"
[ "$failed" -eq 0 ]
