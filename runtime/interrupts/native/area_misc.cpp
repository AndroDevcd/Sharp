//
// Native library area `misc` (anything else that needs the processor: hashes of other kinds, caches, ...): the numbers 400 to 449 of `which` (runtime/interrupts/native_areas.h).
// Nothing is here yet: every number answers -1, "not there", and the standard library then does the work in Sharp.
//
#include "../native_areas.h"

void op_native_area_tls(Int which);     // 401 - 409: TLS for the server side (area_tls.cpp, the library BearSSL)

void op_native_area_misc(Int which) {
    if(which == 400) {
        registers[EBX].i = 1;
        return;
    }
    if(which >= 401 && which <= 409) { op_native_area_tls(which); return; }
    registers[EBX].i = -1;
}
