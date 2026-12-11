#!/bin/bash
# A WEB API CLIENT: Sharp (std.net.api + std.json) against Kotlin (Retrofit + OkHttp + Jackson) and
# JavaScript (Node's fetch). All three talk to the same local server (server.js: three routes
# shaped like GitHub's) - one object, a list of thirty, a POST with a body - call after call on
# one connection. Printed: the time of one call in microseconds, and how long a whole program
# takes that makes ONE call of each (start-up included).
#
#   bash benchmark/api/run.sh [rounds] [warm-up rounds]         (default 3000 and 1000)
#   SHARP=<vm> SHARPC="<vm> <compiler>" SHARPC_OPTIONS="..." bash benchmark/api/run.sh
#
# Kotlin is built from the jars Gradle already has on this machine (GRADLE_CACHE; nothing is
# fetched): without them, or without java, its column is left out. Needs `node`.
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/sharp_work/api_bench}"
SHARP="${SHARP:-sharp}"
SHARPC="${SHARPC:-sharpc}"
ROUNDS="${1:-3000}"
WARM="${2:-1000}"
PORT="${PORT:-8731}"
BASE="http://127.0.0.1:$PORT"
GRADLE_CACHE="${GRADLE_CACHE:-/mnt/c/Users/$USER/.gradle/caches/modules-2/files-2.1}"
mkdir -p "$WORK/jars" "$WORK/classes" && cd "$WORK" || exit 1
command -v node > /dev/null 2>&1 || { echo "api: node is not installed (the server is server.js)"; exit 1; }

# ---- build
$SHARPC "$HERE/api.sharp" -o "$WORK/plain" $SHARPC_OPTIONS > "$WORK/build_plain.txt" 2>&1 || { echo "api: api.sharp did not compile"; grep -A8 "^error" "$WORK/build_plain.txt" | head -40; exit 1; }
$SHARPC "$HERE/api.sharp" -O -o "$WORK/fast" $SHARPC_OPTIONS > "$WORK/build_O.txt" 2>&1 || { echo "api: api.sharp did not compile with -O"; grep -A8 "^error" "$WORK/build_O.txt" | head -40; exit 1; }

KOTLIN=0
if command -v java > /dev/null 2>&1; then
    for jar in kotlin-compiler-embeddable-2.1.20 kotlin-stdlib-2.1.20 kotlin-script-runtime-2.1.20 kotlin-reflect-1.6.10 \
               kotlin-daemon-embeddable-2.1.20 kotlinx-coroutines-core-jvm-1.8.0 annotations-13.0 trove4j-1.0.20200330 \
               retrofit-3.0.0 converter-jackson-3.0.0 okhttp-4.12.0 okio-jvm-3.6.0 \
               jackson-core-2.19.0 jackson-databind-2.19.0 jackson-annotations-2.19.0; do
        [ -f "jars/$jar.jar" ] || find "$GRADLE_CACHE" -name "$jar.jar" -exec cp {} jars/ \; 2> /dev/null
    done
    LIBS="jars/kotlin-stdlib-2.1.20.jar:jars/retrofit-3.0.0.jar:jars/converter-jackson-3.0.0.jar:jars/okhttp-4.12.0.jar:jars/okio-jvm-3.6.0.jar:jars/jackson-core-2.19.0.jar:jars/jackson-databind-2.19.0.jar:jars/jackson-annotations-2.19.0.jar"
    if [ -f jars/kotlin-compiler-embeddable-2.1.20.jar ] && [ -f jars/retrofit-3.0.0.jar ] && [ -f jars/jackson-databind-2.19.0.jar ]; then
        if [ ! -f classes/ApiKt.class ] || [ "$HERE/Api.kt" -nt classes/ApiKt.class ]; then
            COMPILER="$(ls jars/kotlin-*.jar jars/kotlinx-coroutines-core-jvm-*.jar jars/annotations-13.0.jar jars/trove4j-*.jar 2> /dev/null | tr '\n' ':')"
            java -cp "$COMPILER" org.jetbrains.kotlin.cli.jvm.K2JVMCompiler -no-stdlib -no-reflect -cp "$LIBS" -d classes "$HERE/Api.kt" 2>&1 \
                | grep -v "^warning: unable to find kotlin-" | head -30
        fi
        [ -f classes/ApiKt.class ] && KOTLIN=1
    fi
fi
[ "$KOTLIN" = 1 ] || echo "(Kotlin is left out: java, or the jars in $GRADLE_CACHE, were not found)"

# ---- the server
node "$HERE/server.js" "$PORT" > "$WORK/server.txt" 2>&1 &
SERVER=$!
trap 'kill $SERVER 2> /dev/null' EXIT
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q listening "$WORK/server.txt" 2> /dev/null && break; sleep 0.3; done
grep -q listening "$WORK/server.txt" || { echo "api: the server did not start"; cat "$WORK/server.txt"; exit 1; }

# ---- call after call
echo "$($SHARP -V 2>&1 | head -1), node $(node -v)$([ "$KOTLIN" = 1 ] && echo ", $(java -version 2>&1 | head -1)")"
echo "$ROUNDS calls of each request after $WARM warm-up rounds; microseconds for one call"
$SHARP "$WORK/plain" "$BASE" "$ROUNDS" "$WARM" > plain.txt || { echo "api: the Sharp run failed"; tail -5 plain.txt; exit 1; }
$SHARP "$WORK/fast" "$BASE" "$ROUNDS" "$WARM" > fast.txt || { echo "api: the Sharp -O run failed"; tail -5 fast.txt; exit 1; }
node "$HERE/api.js" "$BASE" "$ROUNDS" "$WARM" > js.txt || { echo "api: the JavaScript run failed"; tail -5 js.txt; exit 1; }
if [ "$KOTLIN" = 1 ]; then java -cp "classes:$LIBS" ApiKt "$BASE" "$ROUNDS" "$WARM" > kotlin.txt 2> kotlin_err.txt || { echo "api: the Kotlin run failed"; tail -5 kotlin_err.txt; KOTLIN=0; }; fi
[ "$KOTLIN" = 1 ] || : > kotlin.txt

awk '
    FNR == 1 { file++ }
    file == 1 { order[++count] = $1; plain[$1] = $2; check[$1] = $3 }
    file == 2 { fast[$1] = $2; if($3 != check[$1]) bad = bad " sharp-O:" $1 }
    file == 3 { js[$1] = $2 }
    file == 4 { kotlin[$1] = $2 }
    END {
        printf "%-8s %10s %10s %10s %10s\n", "", "Sharp", "Sharp -O", "Kotlin", "Node"
        for(i = 1; i <= count; i++) {
            name = order[i]
            printf "%-8s %10s %10s %10s %10s\n", name, plain[name], fast[name], (name in kotlin) ? kotlin[name] : "-", js[name]
        }
        if(bad != "") print "CHECK NUMBERS DIFFER:" bad
    }
' plain.txt fast.txt js.txt kotlin.txt

# ---- one call of each, the whole program (start-up included), best of five
whole() {
    best=999999
    for i in 1 2 3 4 5; do
        from=$(date +%s%N)
        "$@" > /dev/null 2>&1
        took=$(( ($(date +%s%N) - from) / 1000000 ))
        [ "$took" -lt "$best" ] && best=$took
    done
    echo "$best"
}
echo
echo "a whole program that makes one call of each (milliseconds, best of five)"
printf "%-8s %10s %10s %10s %10s\n" "" "Sharp" "Sharp -O" "Kotlin" "Node"
printf "%-8s %10s %10s %10s %10s\n" "start" "$(whole $SHARP "$WORK/plain" "$BASE" 1 0)" "$(whole $SHARP "$WORK/fast" "$BASE" 1 0)" \
    "$([ "$KOTLIN" = 1 ] && whole java -cp "classes:$LIBS" ApiKt "$BASE" 1 0 || echo -)" "$(whole node "$HERE/api.js" "$BASE" 1 0)"
