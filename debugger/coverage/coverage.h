//
// CODE COVERAGE: which lines of the program's own files ran.
//
//      sharpc -P shop -tests -coverage         what a person types: build the tests so that ALL of the
//                                              program's own code is in them, then start the line below
//      sdb -coverage build/outputs/tests       run it, count, write the report
//      sdb -coverage -coverage-min 80% ...     ... and fail (exit code 1) under 80%
//      sdb -coverage -coverage-out <folder>    the report's folder (default: coverage)
//      sdb -coverage -coverage-root <folder>   where the report's file names start (default: this folder)
//
// A coverage run has no prompt: the program runs from start to end as under
// `sharp`, and every instruction it runs is counted on the way (the debugger's
// hook before an instruction: hooks.h). The plain VM holds none of this.
//
// WHAT IS COUNTED
//   Lines of the program's OWN source files. The compiler says in the
//   executable whose each file is (runtime/meta_data.h, file_data.whose): the
//   standard library, tests and the classes the compiler writes for mock<t>() /
//   subject<t>() are left out. A folder the project adds ("extern_lib", -L) is
//   the program's own code and counts.
//   A line counts when the executable holds code for it (the functions' line
//   tables); it ran when one of its instructions did. A line with no code - a
//   comment, a `}` - is neither run nor missed.
//
// WHY THE BUILD NEEDS -coverage
//   The compiler leaves out every function nothing reaches. A function no test
//   calls would not be in the executable, and so not in the report: the
//   percentage would be too high. `sharpc -coverage` keeps all of the program's
//   own functions. A run on a build without it still works, and says so.
//
// WHAT IS WRITTEN (coverage.cpp writes the first, report_files.cpp the others)
//   the console        the percentage, each file with its lines not run
//   lcov.info          LCOV tracefile: Codecov, Coveralls, genhtml, editors' coverage gutters
//   cobertura.xml      Cobertura XML: GitLab, Jenkins, Azure DevOps, Codecov, Coveralls
//   index.html, ...    pages to read: a table of the files, each file's source in green and red
//

#ifndef SHARP_DEBUGGER_COVERAGE_H
#define SHARP_DEBUGGER_COVERAGE_H

#include "../../runtime/stdimports.h"
#include <map>
#include <vector>

class fiber;

/**
 * This run measures coverage (sdb's main, before the program is loaded).
 * `folder`: where the report goes ("": coverage). `root`: the folder the
 * report's file names start from ("": the one the run was started in).
 * `minimum` in percent; below 0: none asked for.
 */
void coverage_wanted(const string &folder, const string &root, double minimum);
bool coverage_is_wanted();

/** the instruction at task->pc is about to run (from the hook before every instruction) */
void coverage_count(fiber *task);

/**
 * The program has ended with `exitCode`: print the summary, write the report.
 * Gives the exit code of the run: the program's own, or 1 when that was 0 and
 * the coverage is under the minimum asked for.
 */
int coverage_report(int exitCode);

// ---- what a report is made of (coverage.cpp collects it, report_files.cpp writes it out)

struct covered_function {
    string name;                        // as a person reads it: `app#notebook.add`
    int line = 0;                       // the first line that has code
    unsigned long long hits = 0;        // how often it was entered
};

struct covered_file {
    Int number = 0;                     // its place in vm.mdata.files
    string path;                        // as the executable names it
    string shown;                       // as the report names it: from the folder the run was started in, `/` between folders
    std::map<int, unsigned long long> lines;    // every line with code -> how often it ran (0: missed)
    std::vector<covered_function> functions;
    int ran = 0;                        // how many of `lines` ran

    double percent() const { return lines.empty() ? 100.0 : 100.0 * ran / (double) lines.size(); }
};

struct coverage_result {
    std::vector<covered_file> files;    // by `shown`
    string root;                        // the folder `shown` paths start from
    int lines = 0, ran = 0;

    double percent() const { return lines == 0 ? 100.0 : 100.0 * ran / (double) lines; }
};

/** "12, 40-42, 57": the lines of a file that did not run, runs of them joined (at most `most` of them, then "...") */
string lines_not_run(const covered_file &file, int most);

/** write lcov.info, cobertura.xml and the pages into `folder`; false with `problem` when it cannot be written */
bool write_coverage_files(const coverage_result &result, const string &folder, string &problem);

#endif //SHARP_DEBUGGER_COVERAGE_H
