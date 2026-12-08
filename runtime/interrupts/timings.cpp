//
// System interrupts `timed_enter`, `timed_leave` and `timings` (timings.h says what they are for).
//
// WHAT IS KEPT
//
//      per fiber       the timed functions and blocks it is inside right now, innermost last
//                      (`timed_stack`): for each, when it began and how much of the time since
//                      then belongs to the timed ones it called
//      per thread      for every function and name a `tally`: calls, the whole time, its own
//                      time. A thread writes only its own table - no lock, nothing shared -
//                      and the table of all threads is the sum (read while they run: a number
//                      may be a call behind, never wrong by more)
//
// A function is known by its address in the method table; a name by a number above the last
// address, given the first time the name is met (`id_of_name`).
//
// THE CLOCK is the processor's own counter on x86-64 (rdtsc: a few nanoseconds to read, and
// the same on every core of a processor of the last fifteen years), the steady clock
// elsewhere. Counts become nanoseconds when the table is written, by how far both clocks
// went since the VM started.
//
// A CONTEXT SWITCH. What a fiber is inside is the fiber's, so another fiber on the same
// thread never mixes into it. The time a fiber does not run - it waits for a lock another
// one holds, it sleeps, its turn is over - is not counted as the time of what it is inside:
// the scheduler says when a fiber is taken off its thread and put back on one
// (timings_switched_out / _in), the stretch between is taken out of everything open, and
// kept for the innermost one as `waited`. (A thread that waits INSIDE the system - a read of
// a socket that has nothing yet - is not switched: that is the function's own time.)
//
// SKIPPED (`@profile(skip: true)`): a function whose time is to be in NO row says that it
// begins and ends like a timed one, with a number below zero. Its own time is then treated
// like time the fiber did not run: out of everything open around it, and counted nowhere -
// so the shares in the table are shares of what is left. What it calls is timed as ever.
//
// AN EXCEPTION that leaves a timed function skips its `timed_leave`. The next leave of a
// function further out finds what was left open above it and closes it with the same time:
// nothing stays open, and no time is lost.
//
// WHAT TIMING COSTS, AND TAKING IT OUT. A timed call costs a few tens of nanoseconds more
// than an untimed one - nothing for a function that reads a socket, a lot for one that adds
// two numbers. The cost is measured (the library runs an empty timed block some hundred
// thousand times: `calibration`), in two parts: what falls INSIDE the measured time of the
// call itself, and what falls outside it, into the time of the caller. The table has both
// taken out: from a function's own time, the inside part of its calls and the outside part
// of the calls it made; from its whole time, both parts of every timed call under it.
//
#include "interrupt_internal.h"
#include "timings.h"
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <algorithm>
#include <unordered_map>

#if defined(__x86_64__) || defined(_M_X64)
#include <x86intrin.h>
static inline int64_t ticks() { return (int64_t) __rdtsc(); }
#else
static inline int64_t ticks() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
#endif

static int64_t steady_nanos() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// both clocks when the VM started: what a count is in nanoseconds is read off them
static const int64_t first_ticks = ticks();
static const int64_t first_nanos = steady_nanos();

static double nanos_a_tick() {
    int64_t went = ticks() - first_ticks, nanos = steady_nanos() - first_nanos;
    if(went <= 0 || nanos <= 0) return 1;
    return (double) nanos / (double) went;
}

// ---------------------------------------------------------------------------
// what is kept
// ---------------------------------------------------------------------------

struct timed_frame {
    int64_t id;
    int64_t start;
    int64_t inside;         // the whole time of the timed ones it called
    int64_t children;       // how many it called itself
    int64_t calls_before;   // the fiber's count of timed calls when it began
    int64_t away_before;    // ... and the time it had not run by then
    int64_t waited;         // the time the fiber did not run while this was the innermost
    int64_t within_itself;  // 1 when it was called by itself: its time is already in the whole time of the one around it
};

struct timed_stack {
    timed_frame *frames;
    int64_t depth, capacity;
    int64_t calls;          // every timed call this fiber made
    int64_t away;           // the time this fiber did not run, in all
    int64_t out_since;      // when it was taken off its thread; 0 while it runs
};

struct tally {
    int64_t calls;
    int64_t whole;          // from enter to leave
    int64_t own;            // ... without the timed ones it called
    int64_t children;       // the timed calls it made itself
    int64_t under;          // every timed call under it, at any depth
    int64_t outermost;      // the calls that were not made by itself: what `whole` and `under` are of
    int64_t waited;         // the time its fiber did not run while it was the innermost
};

static const size_t tallies_a_piece = 1024, pieces = 8192;

struct thread_tallies {
    tally *piece[pieces];
};

static thread_local thread_tallies *mine = nullptr;
static std::mutex tables_mut;
static std::vector<thread_tallies*> tables;     // of every thread that timed anything; never given back

static std::atomic<int64_t> counted_since(0);   // the count at the last reset: what began before it is not counted
static std::atomic<bool> anything_timed(false), table_taken(false), shown_at_exit(true);
static double cost_inside = 0, cost_outside = 0;    // of one timed call, in counts (calibration)
static bool cost_known = false;

static tally* tally_of(int64_t id) {
    thread_tallies *table = mine;
    if(table == nullptr) {
        table = (thread_tallies*) calloc(1, sizeof(thread_tallies));
        mine = table;
        std::lock_guard<std::mutex> guard(tables_mut);
        tables.push_back(table);
        anything_timed = true;
    }
    size_t at = (size_t) id / tallies_a_piece;
    if(id < 0 || at >= pieces) { at = pieces - 1; id = (int64_t)(pieces * tallies_a_piece) - 1; }
    tally *piece = table->piece[at];
    if(piece == nullptr) {
        piece = (tally*) calloc(tallies_a_piece, sizeof(tally));
        table->piece[at] = piece;
    }
    return piece + ((size_t) id % tallies_a_piece);
}

static inline void enter_in(void *&held, int64_t id) {
    timed_stack *open = (timed_stack*) held;
    if(open == nullptr) {
        open = (timed_stack*) calloc(1, sizeof(timed_stack));
        held = open;
    }
    if(open->depth == open->capacity) {
        open->capacity = open->capacity == 0 ? 64 : open->capacity * 2;
        open->frames = (timed_frame*) realloc(open->frames, sizeof(timed_frame) * (size_t) open->capacity);
    }
    timed_frame &frame = open->frames[open->depth++];
    frame.id = id;
    frame.inside = 0;
    frame.children = 0;
    frame.calls_before = ++open->calls;
    frame.away_before = open->away;
    frame.waited = 0;
    frame.within_itself = 0;
    if(open->depth > 1) {
        const timed_frame &outer = open->frames[open->depth - 2];
        frame.within_itself = outer.id == id ? 1 : 0;
    }
    frame.start = ticks();
}

static inline void enter(fiber *task, int64_t id) { enter_in(task->timed, id); }

static inline void leave_in(void *held, int64_t id) {
    const int64_t now = ticks();
    timed_stack *open = (timed_stack*) held;
    if(open == nullptr) return;
    int64_t at = open->depth - 1;
    while(at >= 0 && open->frames[at].id != id) at--;
    if(at < 0) return;      // (never entered: timing began while it ran)

    const int64_t since = counted_since.load(std::memory_order_relaxed);
    while(open->depth > at) {
        timed_frame &frame = open->frames[--open->depth];
        int64_t took = now - frame.start - (open->away - frame.away_before);
        if(frame.id < 0) {
            // skipped: its own time leaves the table; what it called stays, as the caller's inside
            open->away += took - frame.inside;
            took = frame.inside;
        } else if(frame.start >= since) {
            tally *kept = tally_of(frame.id);
            kept->calls++;
            if(!frame.within_itself) {      // (a call of itself is inside the whole time of the one around it)
                kept->whole += took;
                kept->outermost++;
                kept->under += open->calls - frame.calls_before;
            }
            kept->own += took - frame.inside;
            kept->children += frame.children;
            kept->waited += frame.waited;
        }
        if(open->depth > 0) {
            timed_frame &outer = open->frames[open->depth - 1];
            outer.inside += took;
            outer.children++;
        }
    }
}

static inline void leave(fiber *task, int64_t id) { leave_in(task->timed, id); }

void timings_switched_out(fiber *task) {
    timed_stack *open = (timed_stack*) task->timed;
    if(open == nullptr || open->depth == 0) return;
    open->out_since = ticks();
}

void timings_switched_in(fiber *task) {
    timed_stack *open = (timed_stack*) task->timed;
    if(open == nullptr || open->out_since == 0) return;
    const int64_t gone = ticks() - open->out_since;
    open->out_since = 0;
    if(gone <= 0) return;
    open->away += gone;
    if(open->depth > 0) open->frames[open->depth - 1].waited += gone;
}

timed_native_call::timed_native_call(fiber *task, sharp_function *fun) : task(nullptr), id(0) {
    if((fun->flags & (flag_profiled | flag_profile_skipped)) == 0) return;
    this->task = task;
    id = (fun->flags & flag_profile_skipped) != 0 ? -((long long) fun->address + 1) : (long long) fun->address;
    enter(task, id);
}

timed_native_call::~timed_native_call() {
    if(task != nullptr) leave(task, id);
}

void timings_fiber_gone(fiber *task) {
    timed_stack *open = (timed_stack*) task->timed;
    if(open == nullptr) return;
    std::free(open->frames);
    std::free(open);
    task->timed = nullptr;
}

// ---------------------------------------------------------------------------
// names
// ---------------------------------------------------------------------------

static std::mutex names_mut;
static std::unordered_map<std::string, int64_t> name_ids;
static std::vector<const std::string*> names;       // by number; a name is never given back

struct name_met {
    const sharp_object *text;
    const std::string *name;
    int64_t id;
};
static thread_local name_met names_met[64];         // the texts this thread met last, by where the text is

static const char* characters_of(sharp_object *text, size_t &count) {
    count = 0;
    if(text == nullptr) return "";
    if(!text->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the name of what is timed is a text");
    count = text->length();
    return text->elements<char>();
}

static int64_t id_of_name(const char *characters, size_t count) {
    std::string name(characters, count);
    std::lock_guard<std::mutex> guard(names_mut);
    auto found = name_ids.find(name);
    if(found != name_ids.end()) return found->second;
    int64_t id = (int64_t) vm.mf.methods + (int64_t) names.size();
    names.push_back(new std::string(name));
    name_ids[name] = id;
    return id;
}

static int64_t id_of_name(sharp_object *text) {
    size_t count;
    const char *characters = characters_of(text, count);
    name_met &met = names_met[(((uintptr_t) text) >> 4) & 63];
    // (the same place may hold another text by now: the characters are compared, a name is short)
    if(met.text == text && met.name != nullptr && met.name->size() == count && memcmp(met.name->data(), characters, count) == 0)
        return met.id;
    int64_t id = id_of_name(characters, count);
    {
        std::lock_guard<std::mutex> guard(names_mut);
        met.name = names[(size_t)(id - (int64_t) vm.mf.methods)];
    }
    met.text = text;
    met.id = id;
    return id;
}

static const char calibration_name[] = "\x01the cost of timing";

// ---------------------------------------------------------------------------
// the table
// ---------------------------------------------------------------------------

/** the tally of one function or name, of all threads together */
static tally summed(int64_t id) {
    tally sum;
    memset(&sum, 0, sizeof(sum));
    std::lock_guard<std::mutex> guard(tables_mut);
    for(thread_tallies *table : tables) {
        tally *piece = table->piece[(size_t) id / tallies_a_piece];
        if(piece == nullptr) continue;
        const tally &one = piece[(size_t) id % tallies_a_piece];
        sum.calls += one.calls;
        sum.whole += one.whole;
        sum.own += one.own;
        sum.children += one.children;
        sum.under += one.under;
        sum.outermost += one.outermost;
        sum.waited += one.waited;
    }
    return sum;
}

struct table_row {
    std::string name;
    int64_t id;             // the function's address; above the last address: a name (`@profile("the router")`, a timed block)
    int64_t calls;
    double whole, own;      // nanoseconds, the cost of timing taken out
    double waited;
};

static std::string name_of(int64_t id) {
    if(id < (int64_t) vm.mf.methods) {
        // (a function of a module is in a class of the compiler's: `app#fib`, not `app#__srt_global.fib`)
        std::string name = vm.methods[id].fullName;
        size_t at = name.find("#__srt_global.");
        if(at != std::string::npos) name.erase(at + 1, 13);
        return name;
    }
    std::lock_guard<std::mutex> guard(names_mut);
    size_t at = (size_t)(id - (int64_t) vm.mf.methods);
    return at < names.size() ? "\"" + *names[at] + "\"" : "?";
}

static void rows_of(std::vector<table_row> &rows, size_t &threads) {
    const double nanos = nanos_a_tick();
    int64_t last;
    {
        std::lock_guard<std::mutex> guard(names_mut);
        last = (int64_t) vm.mf.methods + (int64_t) names.size();
    }
    std::vector<tally> sums((size_t) last);
    {
        std::lock_guard<std::mutex> guard(tables_mut);
        threads = tables.size();
        for(thread_tallies *table : tables) {
            for(size_t at = 0; at < pieces && (int64_t)(at * tallies_a_piece) < last; at++) {
                tally *piece = table->piece[at];
                if(piece == nullptr) continue;
                for(size_t i = 0; i < tallies_a_piece && (int64_t)(at * tallies_a_piece + i) < last; i++) {
                    if(piece[i].calls == 0) continue;
                    tally &sum = sums[at * tallies_a_piece + i];
                    sum.calls += piece[i].calls;
                    sum.whole += piece[i].whole;
                    sum.own += piece[i].own;
                    sum.children += piece[i].children;
                    sum.under += piece[i].under;
                    sum.outermost += piece[i].outermost;
                    sum.waited += piece[i].waited;
                }
            }
        }
    }
    for(int64_t id = 0; id < last; id++) {
        const tally &sum = sums[(size_t) id];
        if(sum.calls == 0) continue;
        table_row row;
        row.id = id;
        row.name = name_of(id);
        if(row.name.size() > 1 && row.name[1] == '\x01') continue;      // (the calibration)
        row.calls = sum.calls;
        row.own = ((double) sum.own - (double) sum.calls * cost_inside - (double) sum.children * cost_outside) * nanos;
        row.whole = ((double) sum.whole - (double) sum.outermost * cost_inside - (double) sum.under * (cost_inside + cost_outside)) * nanos;
        if(row.own < 0) row.own = 0;
        if(row.whole < row.own) row.whole = row.own;
        row.waited = (double) sum.waited * nanos;
        rows.push_back(row);
    }
    std::sort(rows.begin(), rows.end(), [](const table_row &a, const table_row &b) { return a.own > b.own; });
}

/** a whole number with its thousands apart: 1,234,567 */
static std::string grouped(int64_t number) {
    std::string digits = std::to_string((long long) number), out;
    for(size_t i = 0; i < digits.size(); i++) {
        if(i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return out;
}

static std::string table_text() {
    std::vector<table_row> rows;
    size_t threads = 0;
    rows_of(rows, threads);

    const double nanos = nanos_a_tick();
    const int64_t since = counted_since.load();
    const double on_the_clock = (double)(ticks() - (since == 0 ? first_ticks : since)) * nanos;
    double all = 0;
    size_t widest = 4;
    for(const table_row &row : rows) {
        all += row.own;
        widest = std::max(widest, row.name.size());
    }

    char line[512];
    std::string out;
    snprintf(line, sizeof(line), "\nTIMINGS: %.3f s on the clock, %.3f s timed on %zu thread%s",
             on_the_clock / 1e9, all / 1e9, threads, threads == 1 ? "" : "s");
    out += line;
    if(cost_known) {
        snprintf(line, sizeof(line), "; timing a call costs %.0f ns, taken out", (cost_inside + cost_outside) * nanos);
        out += line;
    }
    out += "\n";
    if(tgc_fact(0) > 0) {
        snprintf(line, sizeof(line), "the collector ran %lld time%s and held the program for %.3f ms in all (inside the times below)\n",
                 (long long) tgc_fact(0), tgc_fact(0) == 1 ? "" : "s", (double) tgc_fact(4) / 1000.0);
        out += line;
    }
    snprintf(line, sizeof(line), "\n%12s %7s %12s %14s %12s %12s   %s\n", "own ms", "own %", "whole ms", "calls", "own ns/call", "waited ms", "what");
    out += line;
    for(const table_row &row : rows) {
        snprintf(line, sizeof(line), "%12.3f %6.1f%% %12.3f %14s %12.0f %12.3f   ", row.own / 1e6, all > 0 ? row.own * 100 / all : 0,
                 row.whole / 1e6, grouped(row.calls).c_str(), row.own / (double) row.calls, row.waited / 1e6);
        out += line;
        out += row.name;
        out += "\n";
    }
    if(rows.empty()) out += "(nothing was timed)\n";
    out += "\nown: the time spent in it, without the timed functions and blocks it called; whole: with them.\n"
           "waited: the time it stood still because another fiber had its thread or its lock - in neither of the two.\n";
    return out;
}

//
// THE TABLE AS A FILE, for a program that reads it (the CLion plugin's "Sharp Profile" panel).
// Written when the program ends, beside the table on the console, when the environment
// variable SHARP_PROFILE_FILE names a file. Lines of fields with a tab between them:
//
//      sharp-profile <tab> 1                                           what this is, and the format's number
//      clock_ns <tab> N <tab> timed_ns <tab> N <tab> threads <tab> N <tab> call_cost_ns <tab> N
//               <tab> collections <tab> N <tab> collector_ns <tab> N   the heading of the table, as numbers
//      own_ns <tab> whole_ns <tab> calls <tab> waited_ns <tab> line <tab> file <tab> name
//                                                                      a row; the slowest by its own time first
//
// `file` and `line` say where the function is written (its first line with code), as the
// executable knows it - the path the compiler was given. Both are empty / 0 for a row that
// is a name and no function, and for a function the executable has no place for.
//
static void write_table_file(const char *path) {
    std::vector<table_row> rows;
    size_t threads = 0;
    rows_of(rows, threads);

    const double nanos = nanos_a_tick();
    const int64_t since = counted_since.load();
    const double on_the_clock = (double)(ticks() - (since == 0 ? first_ticks : since)) * nanos;
    double all = 0;
    for(const table_row &row : rows) all += row.own;

    FILE *out = fopen(path, "wb");
    if(out == nullptr) {
        fprintf(stderr, "sharp: the profile could not be written to %s\n", path);
        return;
    }
    fprintf(out, "sharp-profile\t1\n");
    fprintf(out, "clock_ns\t%.0f\ttimed_ns\t%.0f\tthreads\t%zu\tcall_cost_ns\t%.0f\tcollections\t%lld\tcollector_ns\t%.0f\n",
            on_the_clock, all, threads, cost_known ? (cost_inside + cost_outside) * nanos : 0.0,
            (long long) tgc_fact(0), (double) tgc_fact(4) * 1000.0);
    for(const table_row &row : rows) {
        std::string file;
        long long line = 0;
        if(row.id < (int64_t) vm.mf.methods) {
            sharp_function *function = &vm.methods[row.id];
            if(function->sourceFile >= 0 && function->sourceFile < (long) vm.mdata.files.size
               && vm.mdata.files.node_at(function->sourceFile) != nullptr) {
                file = vm.mdata.files.node_at(function->sourceFile)->data->name;
                if(function->lineTable.size > 0) line = (long long) function->lineTable.node_at(0)->data.line_number;
            }
        }
        // (a tab or a line end inside a name or a path would break the line: none is written)
        std::string name = row.name;
        for(char &ch : name) if(ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
        for(char &ch : file) if(ch == '\t' || ch == '\n' || ch == '\r') ch = ' ';
        fprintf(out, "%.0f\t%.0f\t%lld\t%.0f\t%lld\t%s\t%s\n", row.own, row.whole, (long long) row.calls, row.waited,
                line, file.c_str(), name.c_str());
    }
    fclose(out);
}

/** every tally back to nothing; what is running now is not counted */
static void forget_all() {
    counted_since = ticks();
    std::lock_guard<std::mutex> guard(tables_mut);
    for(thread_tallies *table : tables) {
        for(size_t at = 0; at < pieces; at++) {
            if(table->piece[at] != nullptr) memset(table->piece[at], 0, sizeof(tally) * tallies_a_piece);
        }
    }
}

// ---------------------------------------------------------------------------
// what timing costs
// ---------------------------------------------------------------------------

static thread_local int64_t calibration_began = 0;
static thread_local tally calibration_before;

static void calibration_end(int64_t id) {
    const int64_t now = ticks();
    tally after = summed(id);
    int64_t calls = after.calls - calibration_before.calls;
    if(calls < 1000) return;
    double inside = (double)(after.whole - calibration_before.whole) / (double) calls;
    double all = (double)(now - calibration_began) / (double) calls;
    cost_inside = inside;
    cost_outside = all > inside ? all - inside : 0;
    cost_known = true;
}

/** the cost as far as the VM can measure it alone: the two handlers, without the way from compiled code to them */
static void calibrate_here() {
    if(cost_known) return;
    void *held = nullptr;       // (a list of its own: whoever asks may be inside no fiber - a signal)
    int64_t id = id_of_name(calibration_name, sizeof(calibration_name) - 1);
    for(int round = 0; round < 2; round++) {
        calibration_before = summed(id);
        calibration_began = ticks();
        for(int i = 0; i < 200000; i++) { enter_in(held, id); leave_in(held, id); }
        calibration_end(id);
    }
    if(held != nullptr) {
        std::free(((timed_stack*) held)->frames);
        std::free(held);
    }
}

void timings_at_exit() {
    // (the file is asked for by whoever started the program, whatever the program does with its own table)
    const char *file = getenv("SHARP_PROFILE_FILE");
    if(file != nullptr && file[0] != 0 && anything_timed) {
        calibrate_here();
        write_table_file(file);
    }
    if(!anything_timed || table_taken || !shown_at_exit) return;
    calibrate_here();
    std::string text = table_text();
    console_output_flush();
    fwrite(text.data(), 1, text.size(), stdout);
    fflush(stdout);
}

// ---------------------------------------------------------------------------
// the interrupts
// ---------------------------------------------------------------------------

/** timed_enter: ebx is the address of the function that begins (below zero: a skipped one, -(address + 1)) */
void op_timed_enter(Int interrupt) {
    enter(thread_self->task, registers[EBX].i);
}

/** timed_leave: ebx is the address of the function (or the number of the name) that ends */
void op_timed_leave(Int interrupt) {
    leave(thread_self->task, registers[EBX].i);
}

//
// timings: everything else, by ebx
//
//      0   a block under a name begins     pop: the name; ebx: its number (what timed_leave is given)
//      2   the table, as text              push: the text
//      3   forget everything timed so far
//      4   the table when the program ends ecx: 1 written, 0 not
//      5   what is kept under a name       pop: the name; ecx: 0 calls, 1 whole nanoseconds, 2 own nanoseconds; ebx: the number
//      12  a function counted under a name begins      pop: the name (`@profile("reading")`)
//      13  ... and ends                                pop: the name
//      10  the cost of timing, measured    ebx: the number to enter and leave some hundred thousand times ...
//      11  ... and those were all of them
//
void op_timings(Int interrupt) {
    auto task = thread_self->task;
    const Int which = registers[EBX].i;

    if(which == 0) {
        int64_t id = id_of_name(pop_stack_object.o);
        registers[EBX].i = id;
        enter(task, id);
        return;
    }
    if(which == 2) {
        table_taken = true;
        std::string text = table_text();
        copy_object(&push_stack_object, create_string(text));
        return;
    }
    if(which == 3) {
        forget_all();
        return;
    }
    if(which == 4) {
        shown_at_exit = registers[ECX].i != 0;
        return;
    }
    if(which == 5) {
        tally kept = summed(id_of_name(pop_stack_object.o));
        const double nanos = nanos_a_tick();
        if(registers[ECX].i == 0) registers[EBX].i = kept.calls;
        else if(registers[ECX].i == 1) registers[EBX].i = (Int)((double) kept.whole * nanos);
        else registers[EBX].i = (Int)((double) kept.own * nanos);
        return;
    }
    if(which == 12) {
        enter(task, id_of_name(pop_stack_object.o));
        return;
    }
    if(which == 13) {
        leave(task, id_of_name(pop_stack_object.o));
        return;
    }
    if(which == 10) {
        int64_t id = id_of_name(calibration_name, sizeof(calibration_name) - 1);
        tally_of(id);       // (this thread has a table from here on)
        calibration_before = summed(id);
        calibration_began = ticks();
        registers[EBX].i = id;
        return;
    }
    if(which == 11) {
        calibration_end(id_of_name(calibration_name, sizeof(calibration_name) - 1));
        return;
    }
    registers[EBX].i = -1;
}
