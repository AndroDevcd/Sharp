//
// One step on an atomic value (atomics.cpp): what the interrupts `int 0x6b` / `int 0x6c` and the instruction
// ATOMIC_S (opcode.h) are asked for.
//

#ifndef SHARP_ATOMICS_H
#define SHARP_ATOMICS_H

#include <cstdint>
#include "../memory/sharp_object.h"

// which step (`ebx` of the interrupts, the third operand of ATOMIC_S)
enum atomic_step {
    step_load = 0,                // the value
    step_store = 1,               // becomes the first value
    step_exchange = 2,            // becomes the first value; the value it had
    step_compare_and_set = 3,     // becomes the second value when it is the first; 1 when it did
    step_add = 4,                 // a whole number: the first value more; the value it has after
    step_add_decimal = 5,         // a decimal: the first value more; the value it has after
};

/**
 * One step (step_load .. step_add) on the whole number in item 0 of `cell`, and its answer (0 for a store).
 * Raises for null, for an array that is not one of 8-byte numbers with an item, and for a step that is none.
 * What ATOMIC_S does - in the interpreter, and in machine code when the instruction's own code will not do.
 */
int64_t atomic_whole_step(sharp_object *cell, int64_t step, int64_t first, int64_t second);

#endif //SHARP_ATOMICS_H
