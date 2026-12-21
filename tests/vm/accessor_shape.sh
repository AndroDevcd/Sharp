#!/bin/bash
# THE ACCESSORS COST WHAT A FIELD READ BY HAND COSTS.   Test 19 of test.py (the `vm` part).
#
#     bash tests/vm/accessor_shape.sh
#
# C++ reads an object only through the named accessors of runtime/memory/sharp_object.h
# (o->length(), o->object_field(i), o->element<int8_t>(i) ...). They are there so the layout can
# change in one place - and they must not cost anything for it. This compiles
# accessor_shape.cpp (one function per accessor) with the VM's optimisation and reads the
# machine code back with objdump. For each function it counts the instructions that touch memory
# and checks:
#
#     the loads and stores     exactly as many as the layout needs (the table below)
#     no call, no branch       the accessor was inlined, and its SHARP_CHECKED checks left nothing
#
# set_object_field() is the one with more: the store, then the write barrier's tests, whose only
# call is gc_remember_store. Last, the same file built with -DSHARP_CHECKED must CALL the check
# (object_check_failed): otherwise the switch that turns the checks on does nothing.
#
# x64 always; ARM 64 too where its cross compiler is installed (sudo apt install g++-aarch64-linux-gnu).
#
# THE TABLE. An object is an 8-byte header (an instance, the statics) or a 16-byte one (an array, a string) with its data
# right behind it (no pointer to the data): every accessor here - the count of an array, the class, a field, an element -
# is ONE memory access. (length() of ANY object is more for an instance: its class's words, by a table - it is not here.)
HERE="$(cd "$(dirname "$0")" && pwd)"
SOURCE="$HERE/accessor_shape.cpp"
OUT=${OUT:-/tmp/sharp_accessor_shape}; mkdir -p "$OUT"
FLAGS="-std=c++17 -O2 -w -pthread"

wanted() {      # memory accesses each function needs
    echo 1
}
SIMPLE="shape_length shape_class_id shape_kind shape_is_old shape_object_field shape_whole_field shape_set_whole_field
        shape_decimal_field shape_set_decimal_field shape_object_at shape_int64_element shape_set_int8_element"

failed=0
# $1 = the machine's name, $2 = its g++, $3 = its objdump, $4 = how a branch or call is spelled (a regex
# over the mnemonic), $5 = how a store is spelled (a regex over the whole instruction)
check_machine() {
    local machine=$1 cxx=$2 objdump=$3 jumps=$4 stores=$5
    if ! command -v "$cxx" > /dev/null || ! command -v "$objdump" > /dev/null; then
        echo "$machine: not checked ($cxx or $objdump is not installed)"; return
    fi
    "$cxx" $FLAGS -c "$SOURCE" -o "$OUT/$machine.o" 2> "$OUT/$machine.err" || { echo "$machine: accessor_shape.cpp does not compile:"; head -5 "$OUT/$machine.err"; failed=1; return; }
    "$objdump" -dr --no-show-raw-insn $([ $machine = x64 ] && echo "-M intel") "$OUT/$machine.o" > "$OUT/$machine.txt"

    for f in $SIMPLE shape_set_object_field; do
        # the instructions of the function: the lines after "<f>:" up to the next empty line
        body=$(awk -v f="<$f>:" '$0 ~ f {on=1; next} on && /^$/ {exit} on' "$OUT/$machine.txt" | grep -v "^\s*[0-9a-f]*:\s*R_")
        relocs=$(awk -v f="<$f>:" '$0 ~ f {on=1; next} on && /^$/ {exit} on' "$OUT/$machine.txt" | grep "R_" | sed 's/.*R_[A-Z0-9_]* *//; s/[-+]0x[0-9a-f]*$//')
        instructions=$(echo "$body" | sed 's/^\s*[0-9a-f]*:\s*//' | grep -v '^\s*$' | grep -v -E '^(nop|xchg\s+ax,ax|data16|cs nop|endbr64)')
        memory=$(echo "$instructions" | grep '\[' | grep -v -E '^(lea|nop)' | wc -l)
        stored=$(echo "$instructions" | grep -c -E "$stores")
        jumped=$(echo "$instructions" | awk '{print $1}' | grep -c -E "$jumps")
        if [ $f = shape_set_object_field ]; then
            others=$(echo "$relocs" | grep -v '^$' | grep -v -c 'gc_remember_store')
            if [ "$stored" = 1 ] && [ "$others" = 0 ]; then
                echo "$machine  ${f#shape_}: 1 store, the barrier calls only gc_remember_store   ok"
            else
                echo "$machine  ${f#shape_}: $stored store(s), calls other than gc_remember_store: $others   FAILED"; failed=1
            fi
            continue
        fi
        want=$(wanted $f)
        if [ "$memory" = "$want" ] && [ "$jumped" = 0 ] && [ -z "$relocs" ]; then
            echo "$machine  ${f#shape_}: $memory memory access(es), no call, no branch   ok"
        else
            echo "$machine  ${f#shape_}: $memory memory access(es) ($want wanted), $jumped branch(es) or call(s), calls: ${relocs:-none}   FAILED"
            echo "$instructions" | sed 's/^/        /'
            failed=1
        fi
    done

    # the checks are really there when asked for
    "$cxx" $FLAGS -DSHARP_CHECKED -c "$SOURCE" -o "$OUT/$machine-checked.o" 2>> "$OUT/$machine.err" \
        && "$objdump" -dr "$OUT/$machine-checked.o" > "$OUT/$machine-checked.txt"
    if awk '/<shape_object_field>:/ {on=1; next} on && /^$/ {exit} on' "$OUT/$machine-checked.txt" | grep -q "object_check_failed"; then
        echo "$machine  with -DSHARP_CHECKED, object_field calls object_check_failed   ok"
    else
        echo "$machine  with -DSHARP_CHECKED, object_field does NOT check   FAILED"; failed=1
    fi
}

check_machine x64 g++ objdump '^(j[a-z]+|call|jmp)$' '^(mov|movs[sd]|movq|movabs)[a-z]*\s+[A-Z]+ PTR \['
check_machine arm64 aarch64-linux-gnu-g++ aarch64-linux-gnu-objdump '^(b|bl|blr|br|b\..*|cbz|cbnz|tbz|tbnz)$' '^st(r|rb|rh|p|ur)[a-z]*\s'

if [ $failed = 0 ]; then echo "accessor shape: PASS"; else echo "accessor shape: FAIL   (the machine code: $OUT/<machine>.txt)"; exit 1; fi
