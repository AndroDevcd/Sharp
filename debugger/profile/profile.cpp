//
// Measuring, collecting and the console summary of a profile run (profile.h
// says what a profile run is and how each thing is measured).
//
//      the hooks           a function is entered / left, a jump is taken, a fiber is
//                          taken up / put down, a thread goes to sleep / is back, C or
//                          C++ is called: the clock is read, the run of instructions
//                          since the last place is counted
//      collect             after the program: the fibers' trees folded into one, the
//                          clock's ticks turned into nanoseconds, the runs of
//                          instructions folded through each function's line table
//      profile_report      the summary on the console, the files (profile_files.cpp)
//

#include "profile.h"
#include "../hooks.h"
#include "../reports/report_text.h"
#include "../symbols/symbols.h"
#include "../symbols/names.h"
#include "../../runtime/virtual_machine.h"
#include "../../runtime/multitasking/fiber/fiber.h"
#include "../../runtime/multitasking/thread/sharp_thread.h"
#include "../../runtime/multitasking/scheduler/scheduler.h"
#include "../../runtime/sni/sni_runtime.h"
#include "../../runtime/opcode/opcode.h"
#include "../../runtime/opcode/opcode_macros.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#if defined(__x86_64__) || defined(__i386__)
#include <x86intrin.h>
#endif

volatile int sdb_measuring = 0;

static bool checked_run = false;
static string report_folder = "profile";
static string program_name;
static string names_from;               // the folder the report's file names start from; "": the one the run was started in

// ---------------------------------------------------------------------------------
// The clock
// ---------------------------------------------------------------------------------
// Read at every call and return, so it must cost next to nothing: the
// processor's own counter where there is one (x86: about 7 ns, against 20 and
// more for the system's clock). Its ticks become nanoseconds at the end, by
// what the system's clock says the whole run lasted.

static inline uint64_t ticks_now() {
#if defined(__x86_64__) || defined(__i386__)
    return __rdtsc();
#else
    return (uint64_t) std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}

static uint64_t nanos_now() {
    return (uint64_t) std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();
}

static uint64_t started_ticks = 0, started_nanos = 0;

// ---------------------------------------------------------------------------------
// What is kept while the program runs
// ---------------------------------------------------------------------------------

/** one function at one place in a call tree, with what it did there itself (time in the clock's ticks) */
struct recorded_place {
    Int function = -1;                  // its number in vm.methods; -1: the root
    uint32_t parent = 0, firstChild = 0, nextSibling = 0;      // places in the tree; 0: none (the root is nobody's child)
    int line = 0;                       // the caller's line of the first call seen
    uint64_t calls = 0, instructions = 0, ran = 0, waited = 0;
};

struct recorded_tree {
    std::vector<recorded_place> places;

    recorded_tree() : places(1) {}

    /** the place of `function` called from place `of`; 0 when it was not called from there yet */
    uint32_t find(uint32_t of, Int function) const {
        for(uint32_t child = places[of].firstChild; child != 0; child = places[child].nextSibling) {
            if(places[child].function == function) return child;
        }
        return 0;
    }

    uint32_t add(uint32_t of, Int function, int line) {
        recorded_place made;
        made.function = function;
        made.parent = of;
        made.line = line;
        made.nextSibling = places[of].firstChild;
        places.push_back(made);
        places[of].firstChild = (uint32_t) places.size() - 1;
        return places[of].firstChild;
    }
};

/** a call a fiber is inside of */
struct open_call {
    uint32_t place;                     // in the fiber's tree
    // the first instruction of the function that is not counted yet: everything from it to
    // the next place a hook sees ran once. Null: nothing to count (a function without
    // instructions of its own; a caller an exception came back to)
    const opcode_instr *mark;
    // a C or C++ function: it has no frame in the fiber, so the fiber's own depth does not count it
    bool native;
};

/** what is kept for one fiber; touched only by the thread that runs the fiber (or takes it up, or puts it down) */
struct fiber_record {
    uInt id = 0;
    recorded_tree tree;
    std::vector<open_call> calls;       // innermost last
    size_t natives = 0;                 // how many of them are C or C++ functions
    uint64_t last = 0;                  // the clock at the last place: the time since goes to the innermost call
    bool off = false;                   // on no thread: that time is waiting
    bool outside = false;               // its thread sleeps or waits: that time is waiting too
};

// every fiber that has a record, by the fiber's id; and the program's one tree, which a fiber's
// tree is folded into when the fiber ends. records_mut guards both.
static std::mutex records_mut;
static std::unordered_map<uInt, fiber_record*> records;
static recorded_tree whole;

// the fiber this thread last asked for: most hooks come from the fiber the thread is running
struct seen_fiber {
    fiber *task = nullptr;
    uInt id = 0;
    fiber_record *record = nullptr;
};
static thread_local seen_fiber last_seen;

// Per function, made when first needed and never changed after (so a thread reads them without a lock):
//   instruction_at[function][word]  which instruction of the function the word belongs to (0, 1, 2 ...)
//   runs[function][word]            +1 where a run of instructions began, -1 after its last word:
//                                   added up from the start, how often each instruction ran
//   slow_counts[function][word]     a checked run: how often the instruction at the word was about to run
static std::atomic<uint32_t*> *instruction_at = nullptr;
static std::atomic<int64_t*> *runs = nullptr;
static std::atomic<uint64_t*> *slow_counts = nullptr;
static std::atomic<bool> tables_made(false);
static std::mutex tables_mut;

static void make_tables() {
    std::lock_guard<std::mutex> lock(tables_mut);
    if(tables_made.load()) return;
    instruction_at = new std::atomic<uint32_t*>[vm.mf.methods + 1]();
    runs = new std::atomic<int64_t*>[vm.mf.methods + 1]();
    slow_counts = new std::atomic<uint64_t*>[vm.mf.methods + 1]();
    tables_made.store(true);
}

/** the table a function's slot holds, made by `make` when it holds none yet (two threads may both make it: one is kept) */
template<class number, class maker>
static number* table_of(std::atomic<number*> &slot, maker make) {
    number *have = slot.load(std::memory_order_relaxed);
    if(have != nullptr) return have;

    number *made = make();
    if(slot.compare_exchange_strong(have, made)) return made;
    free(made);
    return have;
}

static uint32_t* instructions_of(Int number, sharp_function *function) {
    return table_of(instruction_at[number], [function]() {
        uint32_t *made = (uint32_t*) calloc(function->bytecodeSize + 1, sizeof(uint32_t));
        uint32_t count = 0;
        for(Int at = 0; at < function->bytecodeSize; count++) {
            int length = instruction_length(GET_OP(function->bytecode[at]));
            for(int word = 0; word < length && at < function->bytecodeSize; word++) made[at++] = count;
        }
        return made;
    });
}

static int64_t* runs_of(Int number, sharp_function *function) {
    return table_of(runs[number], [function]() {
        return (int64_t*) calloc(function->bytecodeSize + 2, sizeof(int64_t));
    });
}

void profile_wanted(const string &program, const string &folder, const string &root, bool checked) {
    program_name = plain_path(program);
    if(!folder.empty()) report_folder = folder;
    names_from = root;
    checked_run = checked;
    started_ticks = ticks_now();
    started_nanos = nanos_now();
    sdb_measuring = 1;
    if(checked) sdb_attention = 1;      // every instruction comes by the hook as well
}

bool profile_is_checked() {
    return checked_run;
}

// ---------------------------------------------------------------------------------
// The hooks
// ---------------------------------------------------------------------------------

static fiber_record* record_of(fiber *task, bool make) {
    seen_fiber &mine = last_seen;
    if(mine.task == task && mine.id == task->id) return mine.record;

    fiber_record *found = nullptr;
    {
        std::lock_guard<std::mutex> lock(records_mut);
        auto have = records.find(task->id);
        if(have != records.end()) found = have->second;
        else if(make) {
            found = new fiber_record();
            found->id = task->id;
            found->last = ticks_now();
            records[task->id] = found;
        }
    }
    if(found == nullptr) return nullptr;

    mine.task = task;
    mine.id = task->id;
    mine.record = found;
    return found;
}

/** the time since the last place goes to the innermost call: as time it ran, or - on no thread, or on one that sleeps - as time it waited */
static inline void charge(fiber_record *me, uint64_t now) {
    if(now > me->last) {
        recorded_place &place = me->tree.places[me->calls.empty() ? 0 : me->calls.back().place];
        if(me->off || me->outside) place.waited += now - me->last;
        else place.ran += now - me->last;
    }
    me->last = now;
}

/**
 * The fiber is at instruction `to` of `function` and came there straight
 * from the call's mark: every instruction from the mark to `to` ran once.
 */
static inline void ran_to(fiber_record *me, open_call &call, sharp_function *function, const opcode_instr *to) {
    const opcode_instr *from = call.mark, *code = function->bytecode;
    if(from == nullptr || from < code || to < from || to >= code + function->bytecodeSize) return;
    if(!tables_made.load(std::memory_order_relaxed)) make_tables();

    Int number = function - vm.methods;
    uint32_t *instruction = instructions_of(number, function);
    me->tree.places[call.place].instructions += instruction[to - code] - instruction[from - code] + 1;

    // (several threads run one function: these two are added so that none is lost)
    int64_t *run = runs_of(number, function);
    __atomic_fetch_add(&run[from - code], 1, __ATOMIC_RELAXED);
    __atomic_fetch_sub(&run[(to - code) + 1], 1, __ATOMIC_RELAXED);
}

/** the line of `function` that the instruction at `pc` belongs to; 0 when it says none */
static int line_at(sharp_function *function, const opcode_instr *pc) {
    Int at = pc - function->bytecode;
    int line = 0;
    for(auto *entry = function->lineTable.size > 0 ? function->lineTable.node_at(0) : nullptr; entry != nullptr; entry = entry->next) {
        if(entry->data.pc > at) break;
        line = (int) entry->data.line_number;
    }
    return line;
}

/**
 * A call the hooks did not see end (C++ unwound it) is not open any more: the
 * list follows the fiber's own depth, `depth` calls of Sharp functions and the
 * C and C++ calls among them (which end by themselves: SDB_DURING_NATIVE_CALL).
 */
static inline void close_lost_calls(fiber_record *me, size_t depth) {
    while(me->calls.size() > depth + me->natives && !me->calls.back().native) me->calls.pop_back();
}

/** the innermost call when it is a Sharp function - the one the fiber's pc is in; null when there is none or C / C++ is on top */
static inline open_call* running_call(fiber_record *me) {
    return me->calls.empty() || me->calls.back().native ? nullptr : &me->calls.back();
}

/** the fiber is done: its tree goes into the program's, its record away */
static void fold_into_whole(fiber_record *me);

static void finish(fiber_record *me) {
    {
        std::lock_guard<std::mutex> lock(records_mut);
        fold_into_whole(me);
        records.erase(me->id);
    }
    if(last_seen.record == me) last_seen = seen_fiber();
    delete me;
}

void sdb_function_entered(fiber *task) {
    fiber_record *me = record_of(task, true);
    charge(me, ticks_now());
    close_lost_calls(me, task->calls > 0 ? (size_t) (task->calls - 1) : 0);

    sharp_function *function = task->current;
    Int number = function - vm.methods;
    uint32_t parent = 0;
    sharp_function *caller = nullptr;
    const opcode_instr *callAt = nullptr;

    if(!me->calls.empty()) parent = me->calls.back().place;
    if(running_call(me) != nullptr && task->calls > 1) {
        // the caller ran up to its call; it goes on after it. (Called from C or C++, the Sharp
        // function below that has not moved: its run of instructions goes on being one run.)
        frame &back = task->frames[task->callFramePtr];
        open_call &call = me->calls.back();
        caller = vm.methods + back.returnAddress;
        callAt = back.pc;
        ran_to(me, call, caller, callAt);
        call.mark = caller->bytecodeSize > 0 ? callAt + 1 : nullptr;
    }

    uint32_t place = me->tree.find(parent, number);
    if(place == 0) {
        bool hasLine = caller != nullptr && callAt >= caller->bytecode && callAt < caller->bytecode + caller->bytecodeSize;
        place = me->tree.add(parent, number, hasLine ? line_at(caller, callAt) : 0);
    }
    me->tree.places[place].calls++;
    me->calls.push_back({ place, function->bytecodeSize > 0 ? function->bytecode : nullptr, false });
}

void sdb_native_entered(fiber *task, sharp_function *function) {
    fiber_record *me = record_of(task, true);
    charge(me, ticks_now());
    close_lost_calls(me, (size_t) task->calls);

    Int number = function - vm.methods;
    uint32_t parent = me->calls.empty() ? 0 : me->calls.back().place;
    uint32_t place = me->tree.find(parent, number);
    if(place == 0) {
        sharp_function *caller = running_call(me) != nullptr ? task->current : nullptr;
        bool hasLine = caller != nullptr && task->pc >= caller->bytecode && task->pc < caller->bytecode + caller->bytecodeSize;
        place = me->tree.add(parent, number, hasLine ? line_at(caller, task->pc) : 0);
    }
    me->tree.places[place].calls++;
    me->calls.push_back({ place, nullptr, true });
    me->natives++;
}

void sdb_native_left(fiber *task) {
    fiber_record *me = record_of(task, false);
    if(me == nullptr) return;
    charge(me, ticks_now());
    // (with it go the calls above it that an exception took away)
    while(!me->calls.empty()) {
        bool native = me->calls.back().native;
        me->calls.pop_back();
        if(native) { me->natives--; break; }
    }
}

void sdb_function_leaving(fiber *task) {
    fiber_record *me = record_of(task, false);
    if(me == nullptr) return;
    charge(me, ticks_now());
    close_lost_calls(me, (size_t) task->calls);
    if(running_call(me) == nullptr) return;

    ran_to(me, me->calls.back(), task->current, task->pc);
    me->calls.pop_back();

    if(running_call(me) != nullptr && task->calls > 1) {
        // The caller goes on after its call - unless an exception is on its way out: then it
        // goes to a handler (the jump's hook sets the mark) or is left too, and nothing more
        // of it runs from here.
        bool thrown = task->exceptionObject.o != nullptr;
        sharp_function *caller = vm.methods + task->frames[task->callFramePtr].returnAddress;
        me->calls.back().mark = thrown || caller->bytecodeSize <= 0 ? nullptr : task->frames[task->callFramePtr].pc + 1;
    }
    else if(task->calls <= 1 && me->calls.empty()) finish(me);      // the fiber's first function returns
}

void sdb_before_jump(fiber *task, const unsigned int *to) {
    fiber_record *me = record_of(task, false);
    if(me == nullptr) return;
    close_lost_calls(me, (size_t) task->calls);
    if(running_call(me) == nullptr) return;

    open_call &call = me->calls.back();
    ran_to(me, call, task->current, task->pc);
    call.mark = to;
}

void sdb_fiber_on_thread(fiber *fib) {
    fiber_record *me = record_of(fib, false);
    if(me == nullptr) return;           // it has not called anything yet: its record starts with its first function
    charge(me, ticks_now());
    me->off = false;
}

void sdb_fiber_off_thread(fiber *fib) {
    fiber_record *me = record_of(fib, false);
    if(me == nullptr) return;
    charge(me, ticks_now());
    me->off = true;
    if(!fib->finished && fib->state != FIB_KILLED) return;

    // It will never run again. A fiber that was ended in the middle (killed; its thread taken
    // down with the program) stopped BEFORE the instruction at its pc: everything up to the
    // one before it ran.
    close_lost_calls(me, (size_t) fib->calls);
    if(running_call(me) != nullptr && fib->current != nullptr) ran_to(me, me->calls.back(), fib->current, fib->pc - 1);
    finish(me);
}

void sdb_thread_outside(sharp_thread *thread) {
    // (C and C++ the program calls is the program's work, not waiting: its time stays with the function that called it)
    if(thread == nullptr || thread->task == nullptr || sni_in_native(thread)) return;
    fiber_record *me = record_of(thread->task, false);
    if(me == nullptr) return;
    charge(me, ticks_now());
    me->outside = true;
}

void sdb_thread_back(sharp_thread *thread) {
    if(thread == nullptr || thread->task == nullptr) return;
    fiber_record *me = record_of(thread->task, false);
    if(me == nullptr || !me->outside) return;
    charge(me, ticks_now());
    me->outside = false;
}

void profile_program_ends(sharp_thread *thread) {
    if(!sdb_measuring || thread == nullptr || thread->task == nullptr) return;
    fiber *task = thread->task;
    fiber_record *me = record_of(task, false);
    if(me == nullptr) return;
    charge(me, ticks_now());
    close_lost_calls(me, (size_t) task->calls);
    if(running_call(me) == nullptr || task->current == nullptr) return;

    open_call &call = me->calls.back();
    ran_to(me, call, task->current, task->pc);
    call.mark = nullptr;
}

void profile_check_count(fiber *task) {
    sharp_function *function = task->current;
    if(function == nullptr || function->bytecodeSize <= 0) return;
    Int number = function - vm.methods;
    if(number < 0 || number >= vm.mf.methods) return;
    if(!tables_made.load(std::memory_order_relaxed)) make_tables();

    uint64_t *counts = table_of(slow_counts[number], [function]() {
        return (uint64_t*) calloc(function->bytecodeSize + 1, sizeof(uint64_t));
    });
    Int at = task->pc - function->bytecode;
    if(at >= 0 && at < function->bytecodeSize) __atomic_fetch_add(&counts[at], 1, __ATOMIC_RELAXED);
}

// ---------------------------------------------------------------------------------
// Collecting
// ---------------------------------------------------------------------------------

static void fold_into_whole(fiber_record *me) {
    // a place stands after its parent, so its parent's place in the whole tree is known when its turn comes
    std::vector<uint32_t> into(me->tree.places.size(), 0);
    for(size_t i = 0; i < me->tree.places.size(); i++) {
        const recorded_place &place = me->tree.places[i];
        if(i > 0) {
            uint32_t parent = into[place.parent];
            uint32_t found = whole.find(parent, place.function);
            into[i] = found != 0 ? found : whole.add(parent, place.function, place.line);
        }
        recorded_place &sum = whole.places[into[i]];
        sum.calls += place.calls;
        sum.instructions += place.instructions;
        sum.ran += place.ran;
        sum.waited += place.waited;
    }
}

/** how often each instruction of `function` ran, by the word it starts at (words that start none: 0); empty when it never ran */
static std::vector<uint64_t> times_ran(Int number, sharp_function *function) {
    std::vector<uint64_t> times;
    int64_t *run = tables_made.load() ? runs[number].load() : nullptr;
    if(run == nullptr || function->bytecodeSize <= 0) return times;

    times.assign(function->bytecodeSize, 0);
    uint32_t *instruction = instructions_of(number, function);
    int64_t running = 0;
    for(Int at = 0; at < function->bytecodeSize; at++) {
        running += run[at];
        bool starts = at == 0 || instruction[at] != instruction[at - 1];
        if(starts && running > 0) times[at] = (uint64_t) running;
    }
    return times;
}

static profile_result collect() {
    profile_result result;
    result.program = program_name;
    uint64_t endTicks = ticks_now(), endNanos = nanos_now();
    double nanosPerTick = endTicks > started_ticks ? (double) (endNanos - started_nanos) / (double) (endTicks - started_ticks) : 1.0;
    result.lasted = (double) (endNanos - started_nanos);

    {
        // the fibers that did not end before the program did
        std::lock_guard<std::mutex> lock(records_mut);
        for(auto &left : records) {
            // What it ran since the last place is not counted yet. A fiber that waits on no
            // thread, or whose thread was stopped between two instructions, stands BEFORE the
            // instruction at its pc; one whose thread never came back from the system (asleep
            // in an interrupt when the program ended) is inside it.
            fiber_record *me = left.second;
            fiber *task = locate_task(me->id);
            if(task != nullptr && task->current != nullptr && me->calls.size() == (size_t) task->calls + me->natives && running_call(me) != nullptr
                    && task->pc >= task->current->bytecode && task->pc < task->current->bytecode + task->current->bytecodeSize) {
                bool inside = !me->off && GET_OP(*task->pc) == Opcode::INT;
                ran_to(me, me->calls.back(), task->current, inside ? task->pc : task->pc - 1);
            }
            fold_into_whole(left.second);
            delete left.second;
        }
        records.clear();
    }

    string root = report_root(names_from);
    std::map<Int, int> fileAt, functionAt;      // a file's / function's number in the VM -> its place in the result

    auto function_of = [&](Int number) {
        auto have = functionAt.find(number);
        if(have != functionAt.end()) return have->second;

        sharp_function *function = &vm.methods[number];
        profile_function made;
        made.name = name_of(function);
        made.library = is_library_function(function);
        if(function->sourceFile >= 0 && function->sourceFile < (long) vm.mdata.files.size) {
            auto file = fileAt.find(function->sourceFile);
            if(file == fileAt.end()) {
                profile_file source;
                source.number = function->sourceFile;
                source.path = written_file(function->sourceFile);
                source.shown = from_root(source.path, root);
                source.library = made.library;
                result.files.push_back(source);
                file = fileAt.emplace(function->sourceFile, (int) result.files.size() - 1).first;
            }
            made.file = file->second;
        }

        // the runs of instructions, folded into lines: the line table says where each line
        // BEGINS, so a line's instructions go from its entry to the next one
        std::vector<uint64_t> times = times_ran(number, function);
        Int entries = (Int) function->lineTable.size;
        auto *entry = entries > 0 ? function->lineTable.node_at(0) : nullptr;
        for(Int k = 0; k < entries && entry != nullptr; k++, entry = entry->next) {
            Int from = entry->data.pc;
            Int until = entry->next != nullptr && k + 1 < entries ? entry->next->data.pc : function->bytecodeSize;
            int line = (int) entry->data.line_number;
            if(line <= 0 || from < 0) continue;
            if(until > function->bytecodeSize) until = function->bytecodeSize;
            if(made.line == 0 || line < made.line) made.line = line;

            unsigned long long ran = 0;
            for(Int at = from; at < until && at < (Int) times.size(); at++) ran += times[at];
            if(ran > 0) made.lines[line] += ran;
        }

        result.functions.push_back(made);
        functionAt[number] = (int) result.functions.size() - 1;
        return (int) result.functions.size() - 1;
    };

    // the tree, with the clock's ticks as nanoseconds
    result.tree.resize(whole.places.size());
    for(size_t i = 0; i < whole.places.size(); i++) {
        const recorded_place &from = whole.places[i];
        profile_place &to = result.tree[i];
        to.parent = i == 0 ? -1 : (int) from.parent;
        to.line = from.line;
        to.function = i == 0 || from.function < 0 || from.function >= vm.mf.methods ? -1 : function_of(from.function);
        to.own.calls = from.calls;
        to.own.instructions = from.instructions;
        to.own.ran = (double) from.ran * nanosPerTick;
        to.own.waited = (double) from.waited * nanosPerTick;
    }

    // each function's own amounts; and with what it calls: a place's amounts with everything
    // below it, counted for its function unless the same function stands above it already
    // (a function that calls itself is not counted once per level)
    std::vector<profile_amount> below(result.tree.size());
    for(size_t i = result.tree.size(); i-- > 0;) {
        below[i].add(result.tree[i].own);
        if(i > 0) {
            profile_amount up = below[i];
            up.calls = 0;
            below[result.tree[i].parent].add(up);
        }
    }
    for(size_t i = 1; i < result.tree.size(); i++) {
        const profile_place &place = result.tree[i];
        if(place.function < 0) continue;
        profile_function &function = result.functions[place.function];
        function.own.add(place.own);

        bool above = false;
        for(int up = place.parent; up > 0 && !above; up = result.tree[up].parent) above = result.tree[up].function == place.function;
        if(!above) {
            profile_amount all = below[i];
            all.calls = 0;
            function.whole.add(all);
        }
        function.whole.calls += place.own.calls;
    }

    result.total = below[0];
    for(size_t i = 1; i < result.tree.size(); i++) result.total.calls += result.tree[i].own.calls;
    return result;
}

/**
 * A checked run: is every instruction's count, as the runs of instructions
 * give it, the count the slow way gave? Says so, and where not.
 */
static bool counts_agree() {
    unsigned long long instructions = 0, differ = 0, off = 0;
    std::vector<string> where;

    for(Int number = 0; tables_made.load() && number < vm.mf.methods; number++) {
        sharp_function *function = &vm.methods[number];
        uint64_t *slow = slow_counts[number].load();
        if(function->bytecodeSize <= 0 || (slow == nullptr && runs[number].load() == nullptr)) continue;

        std::vector<uint64_t> times = times_ran(number, function);
        uint32_t *instruction = instructions_of(number, function);
        for(Int at = 0; at < function->bytecodeSize; at++) {
            if(at > 0 && instruction[at] == instruction[at - 1]) continue;
            uint64_t fast = times.empty() ? 0 : times[at], counted = slow != nullptr ? slow[at] : 0;
            instructions += counted;
            if(fast == counted) continue;
            differ++;
            off += fast > counted ? fast - counted : counted - fast;
            if(where.size() < 12) {
                stringstream place;
                place << name_of(function) << " word " << at << " (opcode " << (int) GET_OP(function->bytecode[at]) << ", line "
                      << line_at(function, function->bytecode + at) << "): " << fast << " by runs, " << counted << " counted";
                where.push_back(place.str());
            }
        }
    }

    if(differ == 0) {
        cout << "profile check: exact - " << grouped(instructions) << " instructions, each counted the same both ways" << endl;
        return true;
    }
    cout << "profile check: " << grouped(differ) << " instructions differ, by " << grouped(off) << " of " << grouped(instructions) << " in all" << endl;
    for(const string &place : where) cout << "    " << place << endl;
    return false;
}

// ---------------------------------------------------------------------------------
// The report
// ---------------------------------------------------------------------------------

string grouped(unsigned long long number) {
    string digits = std::to_string(number), text;
    for(size_t i = 0; i < digits.size(); i++) {
        if(i > 0 && (digits.size() - i) % 3 == 0) text += ',';
        text += digits[i];
    }
    return text;
}

string time_text(double nanoseconds) {
    char text[48];
    if(nanoseconds >= 1e9) snprintf(text, sizeof(text), "%.2f s", nanoseconds / 1e9);
    else if(nanoseconds >= 1e6) snprintf(text, sizeof(text), "%.2f ms", nanoseconds / 1e6);
    else if(nanoseconds >= 1e3) snprintf(text, sizeof(text), "%.2f us", nanoseconds / 1e3);
    else snprintf(text, sizeof(text), "%.0f ns", nanoseconds);
    return text;
}

int profile_report(int exitCode) {
    sdb_measuring = 0;
    profile_result result = collect();
    cout << endl;
    if(result.functions.empty()) {
        cout << "profile: nothing was measured - the program did not run a function" << endl;
        return exitCode;
    }

    cout << "profile: ran " << time_text(result.total.ran) << ", waited " << time_text(result.total.waited)
         << " (the run lasted " << time_text(result.lasted) << "); " << grouped(result.total.instructions) << " instructions, "
         << grouped(result.total.calls) << " calls" << endl;

    // the functions with the most time of their own
    std::vector<const profile_function*> most;
    for(const profile_function &function : result.functions) most.push_back(&function);
    std::sort(most.begin(), most.end(), [](const profile_function *a, const profile_function *b) { return a->own.ran > b->own.ran; });
    if(most.size() > 12) most.resize(12);

    printf("    %10s %6s  %12s  %10s  %12s  %15s   %s\n", "own time", "", "with calls", "waiting", "calls", "instructions", "function");
    for(const profile_function *function : most) {
        printf("    %10s %6s  %12s  %10s  %12s  %15s   %s\n",
               time_text(function->own.ran).c_str(),
               percent_text(result.total.ran > 0 ? 100.0 * function->own.ran / result.total.ran : 0).c_str(),
               time_text(function->whole.ran).c_str(), time_text(function->whole.waited).c_str(),
               grouped(function->own.calls).c_str(), grouped(function->own.instructions).c_str(), function->name.c_str());
    }
    if(result.functions.size() > most.size()) {
        printf("    (the %d with the most time of their own; all %s functions that ran are in the report)\n", (int) most.size(), grouped(result.functions.size()).c_str());
    }
    fflush(stdout);

    string problem;
    if(write_profile_files(result, report_folder, problem)) {
        cout << "report: " << report_folder << "/index.html   (for other tools: callgrind.out, stacks.folded)" << endl;
    } else {
        cout << "profile: the report was not written: " << problem << endl;
    }

    if(checked_run && !counts_agree() && exitCode == 0) exitCode = 1;
    return exitCode;
}
