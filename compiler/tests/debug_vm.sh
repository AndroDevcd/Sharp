# THE DEBUG VM, for the tests that need what only it has (sourced, not run):
#
#     source "$HERE/debug_vm.sh"          sets DEBUG_VM, and builds it first when the sources are newer
#
# The collector's stress (SHARP_GC=stress) and the checking of proved elements (SHARP_X64_UNCHECKED=check) are the
# debug VM's: the VM people run has neither (runtime/stdimports.h, SHARP_DEBUG_VM). It is the same VM otherwise -
# the same JIT, direct calls and all - so what these tests find is what the other VM runs.
#
#     DEBUG_VM=<the debug VM>   (default ~/sharp_work/sharp_debug_dev/sharp)
#     SOURCES=<a copy of the repository it is built from>   (default ~/sharp_work/src, the copy the build keeps)
#
# The build is the build's own (build-scripts/build.py vm-debug): incremental, a few files after a change, the
# whole VM the first time (several minutes). A debug VM that does not build, or that is not one, stops the test.
DEBUG_VM=${DEBUG_VM:-${SHARP_WORK:-$HOME/sharp_work}/sharp_debug_dev/sharp}
DEBUG_VM_SOURCES=${SOURCES:-${SHARP_WORK:-$HOME/sharp_work}/src}
if [ -d "$DEBUG_VM_SOURCES/runtime" ]; then
    SOURCES="$DEBUG_VM_SOURCES" OUT="$(dirname "$DEBUG_VM")" python3 "$(dirname "${BASH_SOURCE[0]}")/../../build-scripts/build.py" vm-debug -O3 2>&1 \
        | grep -E "error|built:" | tail -4
fi
case "$("$DEBUG_VM" -V 2>&1)" in
    *"(debug)"*) ;;
    *) echo "the debug VM: $DEBUG_VM is not one (it says: $("$DEBUG_VM" -V 2>&1 | head -1)) - build it:  python3 build-scripts/build.py vm-debug"; exit 1 ;;
esac
