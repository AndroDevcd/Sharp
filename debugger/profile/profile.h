//
// WHERE THE TIME GOES: which functions and lines of a Sharp program the run
// spent its time and its instructions in.
//
//      sharpc -P shop -profile                 what a person types: build, then start the line below
//      sdb -profile build/outputs/shop         run it, measure, write the report
//      sdb -profile -profile-out <folder>      the report's folder (default: profile)
//      sdb -profile -profile-root <folder>     where the report's file names start (default: this folder)
//
// A profile run has no prompt: the program runs from start to end as under
// `sharp`, on the interpreter (sdb has no machine-code compiler). The plain VM
// holds none of this.
//
// WHAT IS MEASURED, AND HOW
//   Everything is measured at the places where a function is entered or left,
//   where a jump is taken, where a fiber is taken up or put down by a thread and
//   where a thread goes to sleep or comes back (the hooks of hooks.h) -
//   never per instruction.
//
//   calls           how often each function was entered, from where
//   time            the clock is read at each of those places, and the time since
//                   the last one goes to the function the fiber was in: its OWN
//                   time. A function's time WITH what it calls is added up from
//                   the call tree afterwards.
//   waiting         the time a fiber was not on any thread - in a delay, waiting
//                   for a channel or a lock, or ready with no thread free - and
//                   the time its thread slept or waited (a thread's sleep, a
//                   join, a key, a stop for the collector). Kept apart from the
//                   time it ran, and charged to the function it waited in. Added
//                   up over all fibers: a thousand coroutines that each wait a
//                   second waited a thousand seconds. C and C++ the program
//                   calls is not waiting: that is time the caller ran.
//   instructions    exact, without counting each one: between two of those places
//                   a fiber runs straight on, so when it reaches one, every
//                   instruction from the last place to here ran once. That run of
//                   instructions is counted in one step, for the function and for
//                   each of its lines.
//
//   The time is the interpreter's, measured with the measuring in it: a function
//   that is called a million times carries a million clock readings. Compare the
//   rows of one report with each other, not with a run under `sharp`. The
//   instruction and call counts are what the program does on any VM.
//
// THE CALL TREE
//   Each fiber keeps the tree of who called whom while it runs (a function called
//   from two places is two places in the tree); a fiber that ends hands its tree
//   to the program's one tree. The report's tables, the picture of the tree and
//   the files for other tools are all read off that tree.
//
// WHAT IS WRITTEN (profile.cpp writes the first, profile_files.cpp the others)
//   the console        the totals and the functions with the most time of their own
//   index.html         one page to read: the functions, the call tree, a flame graph, the lines
//   callgrind.out      the Callgrind format: KCachegrind / QCachegrind, callgrind_annotate
//   stacks.folded      collapsed stacks, weighed in nanoseconds: speedscope.app, flamegraph.pl
//

#ifndef SHARP_DEBUGGER_PROFILE_H
#define SHARP_DEBUGGER_PROFILE_H

#include "../../runtime/stdimports.h"
#include <map>
#include <vector>

class fiber;
struct sharp_thread;

/**
 * This run measures where the time goes (sdb's main, before the program is
 * loaded). `program`: the file that is run, for the report. `folder`: where the
 * report goes ("": profile). `root`: the folder the report's file names start
 * from ("": the one the run was started in).
 * `checked`: count every instruction the slow way as well and say whether the
 * two counts agree (the tests of sdb do).
 */
void profile_wanted(const string &program, const string &folder, const string &root, bool checked);

/** is every instruction counted the slow way as well? (the hook before an instruction asks) */
bool profile_is_checked();
/** the instruction at task->pc is about to run, in a checked run */
void profile_check_count(fiber *task);

/** `thread` is about to end the program: what its fiber ran since the last place is counted now */
void profile_program_ends(sharp_thread *thread);

/** The program has ended with `exitCode`: print the summary, write the report. Gives the exit code of the run. */
int profile_report(int exitCode);

// ---- what a report is made of (profile.cpp collects it, profile_files.cpp writes it out)

struct profile_amount {
    unsigned long long calls = 0;
    unsigned long long instructions = 0;
    double ran = 0;                     // nanoseconds on a thread
    double waited = 0;                  // nanoseconds on no thread

    void add(const profile_amount &other) {
        calls += other.calls; instructions += other.instructions; ran += other.ran; waited += other.waited;
    }
};

/** one function at one place in the call tree */
struct profile_place {
    int function = -1;                  // its place in profile_result.functions; -1: the root
    int parent = -1;                    // its place in profile_result.tree; -1: the root
    int line = 0;                       // the line of the caller it was first called from (0: not known)
    profile_amount own;                 // what it did itself, at this place
};

struct profile_function {
    string name;                        // as a person reads it: `app#notebook.add`
    int file = -1;                      // its place in profile_result.files; -1: none
    int line = 0;                       // the first line that has code
    bool library = false;               // the standard library's
    profile_amount own;                 // what it did itself
    profile_amount whole;               // ... and with everything it called (calls: its own)
    std::map<int, unsigned long long> lines;    // line -> instructions run on it
};

struct profile_file {
    Int number = 0;                     // its place in vm.mdata.files
    string path;                        // as the executable names it
    string shown;                       // as the report names it
    bool library = false;
};

struct profile_result {
    std::vector<profile_file> files;
    std::vector<profile_function> functions;    // only the ones that were entered
    std::vector<profile_place> tree;            // [0] is the root; a place stands after its parent
    profile_amount total;
    double lasted = 0;                          // nanoseconds from the start of the run to its end
    string program;
};

/** 1234567 -> "1,234,567" */
string grouped(unsigned long long number);
/** nanoseconds as a person reads them: "812 ns", "3.42 ms", "12.8 s" */
string time_text(double nanoseconds);

/** write index.html, callgrind.out and stacks.folded into `folder`; false with `problem` when it cannot be written */
bool write_profile_files(const profile_result &result, const string &folder, string &problem);

#endif //SHARP_DEBUGGER_PROFILE_H
