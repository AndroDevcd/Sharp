//
// TIMINGS: where a program's time goes, measured while it runs at full speed.
//
// A function compiled as timed (`sharpc -profile`: what `@profile` marks, or all) begins with
//
//      movi <its address>, ebx;  int timed_enter
//
// and has `movi <its address>, ebx; int timed_leave` before every `ret`; one counted under
// a name (`@profile("reading")`) and a block of the library (std.time: `timed("reading") { ... }`)
// say the name instead. The VM keeps,
// for every function and name, how often it ran and how long - the whole time, and the
// time that was its own (without the timed functions it called) - and writes the table
// when the program ends, or when the library asks for it (std.time#timings).
//
// Nothing else changes: the code is compiled by the JIT as always, and a function that
// is not timed costs nothing. See timings.cpp for how the numbers are kept.
//
#ifndef SHARP_TIMINGS_H
#define SHARP_TIMINGS_H

class fiber;

/** a fiber is gone: what it kept of the timed functions it was inside goes with it */
void timings_fiber_gone(fiber *task);

/** the program ends: the table is printed, when anything was timed and nobody took it before */
void timings_at_exit();

/**
 * A fiber stops running for now (another one takes its thread), and runs again: the time
 * between the two is not the time of what it is inside - it is kept apart, as waited.
 * Nothing but a look at one pointer for a fiber that is inside nothing timed.
 */
void timings_switched_out(fiber *task);
void timings_switched_in(fiber *task);

/**
 * A call of a C or C++ function that is timed (flag_profiled / flag_profile_skipped on the
 * function): made where the call starts, it says that the function begins, and that it ends
 * when the call is over - however it ends.
 */
struct timed_native_call {
    fiber *task;
    long long id;
    timed_native_call(fiber *task, struct sharp_function *fun);
    ~timed_native_call();
};

#endif //SHARP_TIMINGS_H
