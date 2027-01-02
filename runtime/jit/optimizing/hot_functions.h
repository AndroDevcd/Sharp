//
// WHICH FUNCTIONS ARE HOT: who is handed to the optimizing compiler (optimizing_compiler.h).
//
// A function is hot when the program spends its time in it. That is found by asking, not by counting: a counter in
// every call and every loop of compiled code would be paid by all of them, for ever. Instead
//
//      every tick (a millisecond)  the scheduler's monitor asks each running thread:       ask_for_hot_sample
//                                  "which function are you in?" - one bit in thread->signal
//      at its next safe point      the thread sees the bit and answers: the function on    take_hot_sample
//                                  top of its fiber gets one sample
//      at HOT_SAMPLES samples      the function is handed to the optimizing compiler
//
// Compiled code already looks at thread->signal at the bottom of every loop and after every call, so the question
// costs nothing where it is not asked. A function with no loop and no call is never the one that answers; its caller
// is, and the optimizing compiler builds such a function into its caller.
//
// OPTIMIZED TOO EARLY. The optimizing compiler builds on what the first compiler's code has seen - above all which
// classes each virtual call has met (form/build_calls.cpp). HOT_SAMPLES is an amount of TIME, and how much a program
// has seen in that time depends on the machine: a slow one hands a function over when its calls have met one class
// of three, or none. The optimized code then guesses wrong, falls back at every such call, and is given up
// (x64/write_frame.cpp, count_a_fall_back). That is not the end of it:
//
//      a function whose optimized code was given up    is asked about again, and handed over again after TWICE the
//                                                      samples of the time before: 2, then 4, 8, 16
//      after MOST_RETRIES more tries                   it stays in the first compiler's code for good
//
// Every fall back ran the call in the first compiler's code, which wrote down the class it met - so by the time the
// code is given up, what the first try did not know is known. A fast machine never gets here; a slow one waits
// longer each time, without anybody measuring how slow it is.
//
// A DEBUG BUILD (sharpc -dbg, the manifest's debug flag) IS NEVER ASKED: its functions stay in the first compiler's
// code, which is the program's instructions one by one, in their order. Nothing is built in, removed or moved.
//
// THE DEBUG VM:   SHARP_OPTIMIZE=all      every function is handed over as soon as the first compiler made it, and
//                                         gets optimized code even when only part of it is in the form (the rest
//                                         falls back: that is what this setting is for - to run the falling back)
//                 SHARP_OPTIMIZE=none     none is
//                 SHARP_OPTIMIZE_LOG=1    say on stderr which function was handed over, and after how many samples
//

#ifndef SHARP_HOT_FUNCTIONS_H
#define SHARP_HOT_FUNCTIONS_H

#include "../jit_compiler.h"

// (a function a thread was found in twice: it has run for a millisecond at least, and is still running)
#define HOT_SAMPLES 2
// (how often a function whose optimized code was given up is handed over again)
#define MOST_RETRIES 3

#ifdef SHARP_OPTIMIZING_COMPILER

/** The monitor's side: ask `thread` which function it runs. Any thread may call it. */
void ask_for_hot_sample(sharp_thread *thread);

/** The thread's side, at a safe point where thread->signal has tsig_sample: answer, and take the question back. */
void take_hot_sample(sharp_thread *thread);

/** The first compiler made `function` just now: the debug VM may hand it straight on (SHARP_OPTIMIZE=all). */
void function_was_compiled(sharp_function *function);

/** the debug VM's SHARP_OPTIMIZE: 'a' = all, 'n' = none, 0 = not set (the VM people run always says 0) */
char optimize_setting();

#else   // a VM with no optimizing compiler: nobody asks, so nobody answers

inline void ask_for_hot_sample(sharp_thread *) {}
inline void take_hot_sample(sharp_thread *) {}
inline void function_was_compiled(sharp_function *) {}

#endif

#endif //SHARP_HOT_FUNCTIONS_H
