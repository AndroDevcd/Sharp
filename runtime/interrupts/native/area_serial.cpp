//
// Native library area `serial` (binary and text formats (msgpack, protobuf, yaml, toml accelerators)): the numbers 350 to 399 of `which` (runtime/interrupts/native_areas.h).
// Nothing is here yet: every number answers -1, "not there", and the standard library then does the work in Sharp.
//
#include "../native_areas.h"

void op_native_area_serial(Int which) {
    if(which == 350) {
        registers[EBX].i = 1;
        return;
    }
    registers[EBX].i = -1;
}
