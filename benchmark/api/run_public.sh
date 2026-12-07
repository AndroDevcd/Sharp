#!/bin/bash
# THE SAME CLIENTS AGAINST A REAL SERVER, over HTTPS: jsonplaceholder.typicode.com, a free API made
# for trying clients. A FEW calls only - it is someone else's server - so what is measured is
# mostly the network; the point is that the three do the same thing for real. Milliseconds for
# one call (the middle one of them).
#
#   bash benchmark/api/run_public.sh [rounds]       (default 20 of each request, for each client)
#
# Run benchmark/api/run.sh first: it builds the Kotlin side's jars folder.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/api_bench}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
ROUNDS="${1:-20}"
mkdir -p "$WORK/classes_public" && cd "$WORK" || exit 1

$SHARPC "$HERE/public.sharp" -O -o "$WORK/public" $SHARPC_OPTIONS > "$WORK/build_public.txt" 2>&1 || { echo "api: public.sharp did not compile"; grep -A8 "^error" "$WORK/build_public.txt" | head -40; exit 1; }
$SHARP "$WORK/public" "$ROUNDS" > public_sharp.txt || { echo "api: the Sharp run failed"; tail -5 public_sharp.txt; exit 1; }
node "$HERE/public.js" "$ROUNDS" > public_js.txt || { echo "api: the JavaScript run failed"; tail -5 public_js.txt; exit 1; }

KOTLIN=0
LIBS="jars/kotlin-stdlib-2.1.20.jar:jars/retrofit-3.0.0.jar:jars/converter-jackson-3.0.0.jar:jars/okhttp-4.12.0.jar:jars/okio-jvm-3.6.0.jar:jars/jackson-core-2.19.0.jar:jars/jackson-databind-2.19.0.jar:jars/jackson-annotations-2.19.0.jar"
if [ -f jars/kotlin-compiler-embeddable-2.1.20.jar ] && [ -f jars/retrofit-3.0.0.jar ]; then
    if [ ! -f classes_public/PublicKt.class ] || [ "$HERE/Public.kt" -nt classes_public/PublicKt.class ]; then
        COMPILER="$(ls jars/kotlin-*.jar jars/kotlinx-coroutines-core-jvm-*.jar jars/annotations-13.0.jar jars/trove4j-*.jar 2> /dev/null | tr '\n' ':')"
        java -cp "$COMPILER" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -cp "$LIBS" -d classes_public "$HERE/Public.kt" 2>&1 \
            | grep -v "^warning: unable to find kotlin-" | head -30
    fi
    [ -f classes_public/PublicKt.class ] && java -cp "classes_public:$LIBS" PublicKt "$ROUNDS" > public_kotlin.txt 2> public_kotlin_err.txt && KOTLIN=1
fi
[ "$KOTLIN" = 1 ] || : > public_kotlin.txt

echo "$ROUNDS calls of each request to https://jsonplaceholder.typicode.com; milliseconds for one call"
awk '
    FNR == 1 { file++ }
    file == 1 { order[++count] = $1; sharp[$1] = $2; check[$1] = $3 }
    file == 2 { js[$1] = $2; if($3 != check[$1]) bad = bad " node:" $1 }
    file == 3 { kotlin[$1] = $2; if($3 != check[$1]) bad = bad " kotlin:" $1 }
    END {
        printf "%-8s %10s %10s %10s\n", "", "Sharp -O", "Kotlin", "Node"
        for(i = 1; i <= count; i++) {
            name = order[i]
            printf "%-8s %10s %10s %10s\n", name, sharp[name], (name in kotlin) ? kotlin[name] : "-", js[name]
        }
        if(bad != "") print "CHECK NUMBERS DIFFER:" bad
    }
' public_sharp.txt public_js.txt public_kotlin.txt
