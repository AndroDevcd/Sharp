//
// See optimizing_compiler.h.
//
// THE DEBUG VM:   SHARP_OPTIMIZE_LOG=1         for each function handed over: how much of it the form holds
//                 SHARP_OPTIMIZE_FORM=<text>   print the form of every function whose name has <text> in it, as it is
//                                              built and again after each pass
//

#include "optimizing_compiler.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "hot_functions.h"
#include "form/form_builder.h"
#include "passes/passes.h"
#include "layout/layout.h"
#include "machine_code.h"
#include "../../memory/garbage_collector.h"
#include "../../virtual_machine.h"
#include <algorithm>
#include <cstring>

using namespace optimizing;

static bool log_is_on() {
    static const bool on = DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr;
    return on;
}

/** the debug VM: say how much of `function` the form holds, or why it holds none */
static void say_what_was_built(sharp_function *function, const form_builder &builder, bool was_built) {
    if(!log_is_on()) return;
    if(!was_built) {
        fprintf(stderr, "optimize: %s refused: %s\n", function->fullName.c_str(), builder.refused_because.c_str());
        return;
    }
    fprintf(stderr, "optimize: %s: %d of %d instructions in the form", function->fullName.c_str(),
            builder.built_count, builder.reached_count);
    if(builder.first_unbuilt_op >= 0) fprintf(stderr, " (first not built: 0x%02x)", builder.first_unbuilt_op);
    fprintf(stderr, "\n");
}

/**
 * The debug VM, after the form was built and after each pass (`step` says which): print the form when asked, and
 * check its rules. false: it breaks one (said), and the function is left alone.
 */
static bool form_is_right(const function_form &form, const char *step) {
    static const char *print = DEBUG_VM_SETTING("SHARP_OPTIMIZE_FORM");
    if(print != nullptr && form.function->fullName.find(print) != std::string::npos)
        fprintf(stderr, "---- %s\n%s", step, print_form(form).c_str());

#ifdef SHARP_DEBUG_VM
    const std::string wrong = check_form(form);
    if(!wrong.empty()) {
        fprintf(stderr, "optimize: the form of %s is wrong %s: %s\n", form.function->fullName.c_str(), step, wrong.c_str());
        return false;
    }
#endif
    return true;
}

/**
 * THE PASSES, in the order they run. Each leaves the form smaller or cheaper with the same meaning (passes/passes.h);
 * behind each one the form is tidied - what became the same value is one value, what nothing uses is gone - and the
 * debug VM checks it and can print it.
 *
 * WHAT IS EACH ONE WORTH? The debug VM leaves out the passes named in SHARP_OPTIMIZE_WITHOUT (commas between them),
 * so a program can be timed with and without one:      SHARP_OPTIMIZE_WITHOUT=narrow_numbers sharp --debug program
 */
struct pass {
    const char *name;
    void (*run)(function_form &form);
};
static const pass PASSES[] = {
    { "remove_repeated_guards", remove_repeated_guards },
    { "narrow_numbers",         narrow_numbers },
    { "keep_decimals_decimal",  keep_decimals_decimal },
};

static bool is_left_out(const pass &one) {
    static const char *without = DEBUG_VM_SETTING("SHARP_OPTIMIZE_WITHOUT");
    return without != nullptr && strstr(without, one.name) != nullptr;
}

/** false: the form came out wrong somewhere (said by form_is_right), and the function is left alone */
static bool run_the_passes(function_form &form) {
    remove_unused(form);
    merge_same_values(form);
    if(!form_is_right(form, "after the first tidying")) return false;

    for(const pass &one : PASSES) {
        if(is_left_out(one)) continue;
        one.run(form);
        merge_same_values(form);
        remove_unused(form);
        if(!form_is_right(form, (std::string("after ") + one.name).c_str())) return false;
    }
    return true;
}

/** the debug VM: print where every value lives, when the form is printed */
static void show_layout(const function_form &form, const function_layout &layout) {
    static const char *print = DEBUG_VM_SETTING("SHARP_OPTIMIZE_FORM");
    if(print != nullptr && form.function->fullName.find(print) != std::string::npos)
        fprintf(stderr, "---- %s", print_layout(form, layout).c_str());
}

/**
 * The debug VM with SHARP_OPTIMIZE_LOG, when the program ends: how often each function's optimized code fell back,
 * and whether it was given up for that (x64/write_frame.cpp, count_a_fall_back). A function that is in the form to
 * the last instruction and still falls back all the time has a guard that does not hold.
 */
static std::vector<sharp_function*> optimized_functions;

/** ... and at which instruction: one count for every place optimized code can fall back at (fall_back_counter_for) */
struct fall_back_place {
    const sharp_function *in_code_of;       // the function whose optimized code it is
    const sharp_function *function;         // the function the instruction belongs to (another one: it was built in)
    Int pc;
    int32_t *count;
};
static std::vector<fall_back_place> fall_back_places;

static void say_how_often_each_fell_back() {
    for(const sharp_function *function : optimized_functions) {
        const jit_compiled_function *record = function->jfunc;
        if(record == nullptr || record->fallBackCount == 0) continue;
        fprintf(stderr, "optimize: %s fell back %d times%s\n", function->fullName.c_str(), (int) record->fallBackCount,
                record->optimizedEntry == nullptr ? " and was given up" : "");
        for(const fall_back_place &place : fall_back_places) {
            if(place.in_code_of != function || *place.count == 0) continue;
            fprintf(stderr, "optimize:     %d times at pc %d of %s (instruction 0x%02x)\n", (int) *place.count, (int) place.pc,
                    place.function->fullName.c_str(), (unsigned) GET_OP(place.function->bytecode[place.pc]));
        }
    }
}

int32_t *fall_back_counter_for(const sharp_function *in_code_of, const sharp_function *function, Int pc) {
    if(!log_is_on()) return nullptr;
    fall_back_place place = { in_code_of, function, pc, new int32_t(0) };
    fall_back_places.push_back(place);
    return place.count;
}

static void remember_for_the_log(sharp_function *function) {
    if(!log_is_on()) return;
    if(optimized_functions.empty()) atexit(say_how_often_each_fell_back);
    // (a function that is tried again is in the list already)
    if(std::find(optimized_functions.begin(), optimized_functions.end(), function) != optimized_functions.end()) return;
    optimized_functions.push_back(function);
}

/** the functions the form still calls (the ones that were not built in), added to `called` */
static void find_called_functions(const function_form &form, std::vector<sharp_function*> &called) {
    for(const block &one : form.blocks) {
        for(value_id id : one.operations) {
            const operation &o = form.of(id);
            if(o.kind != CALL || o.removed) continue;
            called.push_back(&vm.methods[o.number]);
            const auto by_class = form.ways_of_call.find(id);       // (a call that goes by an object's class: every way)
            if(by_class == form.ways_of_call.end()) continue;
            for(const call_way &way : by_class->second) called.push_back(&vm.methods[way.function_address]);
        }
    }
}

/**
 * ANOTHER TRY ONLY PAYS WHEN THE FORM KNOWS MORE (hot_functions.h, "optimized too early"). A function whose code was
 * given up because it starts with a lock, or holds an instruction the form cannot build, would get the same code
 * again - and fall back again. What a later try can know that an earlier one did not is which classes the virtual
 * calls have met, so that is compared: no more of them than last time, no new code (the function stays given up,
 * and is looked at once more after twice the samples).
 */
static bool knows_more_than_last_try(jit_compiled_function *record, const form_builder &builder) {
    const uint32_t met = (uint32_t) builder.classes_met;
    const bool more = record->optimizeRetries == 0 || met > record->classesMetAtLastTry;
    if(more) record->classesMetAtLastTry = met;
    return more;
}

/**
 * One function through the optimizing compiler: the form, the passes, the layout, the machine code.
 * `called`: the functions its optimized code calls are added.
 */
static bool optimize_one_function(sharp_function *function, std::vector<sharp_function*> &called) {
    if(function->jfunc == nullptr || function->jfunc->optimizeTried) return false;
    function->jfunc->optimizeTried = true;

    form_builder builder(function);
    const bool was_built = builder.build();
    say_what_was_built(function, builder, was_built);
    if(!was_built || !form_is_right(builder.form, "as built")) return false;
    if(!knows_more_than_last_try(function->jfunc, builder)) {
        if(log_is_on()) fprintf(stderr, "optimize: %s: no new code - its calls have met no more classes than at the last try\n", function->fullName.c_str());
        return false;
    }

    // (A function that is only partly in the form gets optimized code too: where the form ends it falls back. When
    //  that turns out to be the usual way through it, the code is given up again: x64/write_frame.cpp, count_a_fall_back.)
    function_form &form = builder.form;
    if(!run_the_passes(form)) return false;

    function_layout layout;
    find_live_ranges(form, layout);
    allocate_registers(form, machine_registers(), layout);
    show_layout(form, layout);
    if(!layout.problem.empty()) {
        if(log_is_on()) fprintf(stderr, "optimize: %s: no code - %s\n", function->fullName.c_str(), layout.problem.c_str());
        return false;
    }

    function->jfunc->fallBackCount = 0;         // (the code of another try counts its own fall backs)
    if(!write_machine_code(form, layout)) return false;
    remember_for_the_log(function);
    find_called_functions(form, called);
    return true;
}

/**
 * THE FUNCTIONS A HOT FUNCTION CALLS GO UP WITH IT. A thread says which function it is in only where it would let
 * the collector run: in a loop, or back from a call (hot_functions.h). A function with neither - a few lines of
 * arithmetic on an object's fields, called a million times from a loop - is never named: its caller is. So when a
 * function was optimized, the functions its code still calls are optimized too, and theirs: MOST_CALLED_WITH_IT in all.
 */
bool optimize_function(sharp_function *function) {
    guard_mutex(jit_mutex)
    const size_t MOST_CALLED_WITH_IT = 12;

    std::vector<sharp_function*> called;
    const bool optimized = optimize_one_function(function, called);

    for(size_t next = 0, went_up = 0; next < called.size() && went_up < MOST_CALLED_WITH_IT; next++) {
        sharp_function *callee = called[next];
        if(callee->jfunc == nullptr || callee->jfunc->optimizeTried) continue;
        const bool callee_optimized = optimize_one_function(callee, called);
        went_up++;
        if(log_is_on())
            fprintf(stderr, "optimize: %s, called by optimized code: %s\n", callee->fullName.c_str(),
                    callee_optimized ? "optimized" : "left as it is");
    }
    return optimized;
}

#endif // SHARP_OPTIMIZING_COMPILER
