//
// See hot_functions.h.
//

#include "hot_functions.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "optimizing_compiler.h"
#include "../../virtual_machine.h"
#include "../../multitasking/thread_state.h"
#include "../../multitasking/thread/sharp_thread.h"
#include "../../multitasking/fiber/fiber.h"

static const Int SAMPLE_BIT = (Int) 1 << tsig_sample;

char optimize_setting() {
    static const char *text = DEBUG_VM_SETTING("SHARP_OPTIMIZE");
    return text == nullptr ? 0 : text[0];
}

static bool log_is_on() {
    static const bool on = DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr;
    return on;
}

/**
 * The bit is set and taken back with the processor's own "or" and "and" on the whole word: the other bits of
 * thread->signal belong to others, who change them at any moment. (Their changes are not made that way, so one of them
 * can undo ours: a question is then lost, or asked twice. Neither matters.)
 */
void ask_for_hot_sample(sharp_thread *thread) {
    if(jitCompiler == nullptr) return;          // (-nojit: nothing is compiled, so nothing goes up)
    if(vm.mf.debug) return;                     // (a debug build runs as it was written: hot_functions.h)
    if(optimize_setting() != 0) return;         // (all or none: nothing to find out)
    __atomic_fetch_or(&thread->signal, SAMPLE_BIT, __ATOMIC_RELAXED);
}

static void hand_to_optimizing_compiler(sharp_function *function) {
    const bool optimized = optimize_function(function);
    if(log_is_on())
        fprintf(stderr, "optimize: %s after %u samples: %s\n", function->fullName.c_str(),
                (unsigned) function->jfunc->hotSamples, optimized ? "optimized" : "left as it is");
}

void take_hot_sample(sharp_thread *thread) {
    __atomic_fetch_and(&thread->signal, ~SAMPLE_BIT, __ATOMIC_RELAXED);

    fiber *task = thread->task;
    sharp_function *function = task != nullptr ? task->current : nullptr;
    // (only what the first compiler made can go up: its code is what the optimized code falls back to)
    if(function == nullptr || !function->isHighFrequency || function->jfunc->optimizeTried) return;

    if(++function->jfunc->hotSamples >= HOT_SAMPLES)
        hand_to_optimizing_compiler(function);
}

void function_was_compiled(sharp_function *function) {
    if(optimize_setting() == 'a' && !vm.mf.debug)
        hand_to_optimizing_compiler(function);
}

#endif // SHARP_OPTIMIZING_COMPILER
