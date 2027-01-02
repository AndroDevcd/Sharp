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
        fprintf(stderr, "optimize: %s after %u samples (try %u): %s\n", function->fullName.c_str(),
                (unsigned) function->jfunc->hotSamples, (unsigned) function->jfunc->optimizeRetries + 1,
                optimized ? "optimized" : "left as it is");
}

/** was the function optimized, and its code given up for falling back (count_a_fall_back took its entries away)? */
static bool was_given_up(const jit_compiled_function *record) {
    return record->optimizeTried && record->optimizedEntry == nullptr && record->fallBackCount != 0;
}

/**
 * A function whose optimized code was given up may go up again (hot_functions.h, "optimized too early"): it is
 * untried once more, and its samples are counted from 0. false: it has had all its tries.
 */
static bool may_try_again(jit_compiled_function *record) {
    if(record->optimizeRetries >= MOST_RETRIES) return false;
    record->optimizeRetries++;
    record->hotSamples = 0;
    record->optimizeTried = false;
    return true;
}

/** how many samples hand the function over: twice as many for every try that was given up */
static uint32_t samples_wanted(const jit_compiled_function *record) {
    return (uint32_t) HOT_SAMPLES << record->optimizeRetries;
}

void take_hot_sample(sharp_thread *thread) {
    __atomic_fetch_and(&thread->signal, ~SAMPLE_BIT, __ATOMIC_RELAXED);

    fiber *task = thread->task;
    sharp_function *function = task != nullptr ? task->current : nullptr;
    // (only what the first compiler made can go up: its code is what the optimized code falls back to)
    if(function == nullptr || !function->isHighFrequency) return;
    jit_compiled_function *record = function->jfunc;
    if(record->optimizeTried && !(was_given_up(record) && may_try_again(record))) return;

    if(++record->hotSamples >= samples_wanted(record))
        hand_to_optimizing_compiler(function);
}

void function_was_compiled(sharp_function *function) {
    if(optimize_setting() == 'a' && !vm.mf.debug)
        hand_to_optimizing_compiler(function);
}

#endif // SHARP_OPTIMIZING_COMPILER
