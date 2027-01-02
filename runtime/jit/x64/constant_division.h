//
// DIVIDING BY A NUMBER THAT IS KNOWN: no division (constant_division.cpp says how).
//
// Both compilers write it - the first one for a divisor that stands in the instruction (x64_generator.h), the
// optimizing one for a divisor that is a constant of the form (optimizing/x64/write_numbers.cpp). The number divided
// is in rax; rax, rcx and rdx are written over.
//

#ifndef SHARP_X64_CONSTANT_DIVISION_H
#define SHARP_X64_CONSTANT_DIVISION_H

#include "../asmjit/src/asmjit/x86.h"
#include <cstdint>

namespace x64jit {

/** rdx = rax % divisor. false: not here, nothing was written (0 - the runtime raises) */
bool constant_remainder(asmjit::x86::Assembler &a, int64_t divisor);

/** rax = rax / divisor, toward zero. false: not here, nothing was written (0 and -1 are the runtime's; a divisor of 2^31 and more) */
bool constant_quotient(asmjit::x86::Assembler &a, int64_t divisor);

} // namespace x64jit

#endif //SHARP_X64_CONSTANT_DIVISION_H
