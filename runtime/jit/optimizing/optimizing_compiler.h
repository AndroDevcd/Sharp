//
// THE OPTIMIZING COMPILER: the second machine-code compiler, above the one in jit/x64 (doc/ideas/optimizing_tier.md).
//
// The first compiler writes machine code one bytecode instruction at a time, with every value in the fiber's stack.
// It is quick, and what it makes is where this one goes back to. This one is handed the functions the program spends
// its time in (hot_functions.h) and compiles each of them once more, seen whole:
//
//      bytecode  ->  the form       the function as values and the operations that make them        (form/)
//                ->  passes         the form made smaller: what is known is not asked again
//                ->  machine code   every value in a processor register for as long as it lives
//
// Where the optimized code cannot go on - a guess about the program turned out wrong, the fiber is switched out - it
// writes the fiber's stack as the first compiler keeps it and continues in the first compiler's code ("falls back").
//
// A function the form cannot hold all of is optimized as far as the form goes, and falls back where it ends.
//

#ifndef SHARP_OPTIMIZING_COMPILER_H
#define SHARP_OPTIMIZING_COMPILER_H

#include "../jit_compiler.h"

/**
 * Compile `function` once more, optimized, and put that code in the place of the first compiler's.
 * false: it stays as it is - never an error. A function is tried once (jit_compiled_function::optimizeTried), and
 * again only when its optimized code was given up (hot_functions.h, "optimized too early").
 * The functions its optimized code calls are tried with it (optimizing_compiler.cpp says why).
 */
bool optimize_function(sharp_function *function);

/**
 * The debug VM with SHARP_OPTIMIZE_LOG: a count for the code writer to raise every time the optimized code of
 * `in_code_of` falls back at instruction `pc` of `function` - printed when the program ends. nullptr without the log.
 */
int32_t *fall_back_counter_for(const sharp_function *in_code_of, const sharp_function *function, Int pc);

#endif //SHARP_OPTIMIZING_COMPILER_H
