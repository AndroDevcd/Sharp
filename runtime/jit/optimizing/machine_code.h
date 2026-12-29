//
// WHAT A PROCESSOR'S CODE WRITER GIVES THE OPTIMIZING COMPILER (optimizing_compiler.h).
//
// Everything before the machine code - which functions are hot, the form, the passes, where each value is needed -
// is the same on every processor. A processor adds one folder with a code writer in it, and these two functions:
//
//      x64/        x86-64          (x64_code.cpp)
//      arm64/      64-bit ARM      (arm64_code.cpp)
//      arm32/      32-bit ARM      (arm32_code.cpp)
//
// The layout is told how many registers the writer has to give, and nothing else about the processor; the writer is
// handed the form and the layout and makes the function's optimized code.
//

#ifndef SHARP_OPTIMIZING_MACHINE_CODE_H
#define SHARP_OPTIMIZING_MACHINE_CODE_H

#include "layout/layout.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

/** how many registers this processor's writer has to give, of each kind */
register_counts machine_registers();

/**
 * Machine code for the form, made runnable. false: not written (said in the debug VM's log). On success the first
 * compiler's record names the optimized code's two entries, and every call of the function goes there.
 */
bool write_machine_code(const function_form &form, const function_layout &layout);

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
#endif //SHARP_OPTIMIZING_MACHINE_CODE_H
