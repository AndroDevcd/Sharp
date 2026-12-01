//
// Counting, collecting and the console summary of a coverage run (coverage.h
// says what a coverage run is).
//
//      coverage_count      before every instruction: one counter per instruction
//                          of every function in a file that counts
//      collect             after the program: the counters, folded through each
//                          function's line table into lines per file
//      coverage_report     the summary on the console, the files (report_files.cpp),
//                          the minimum
//

#include "coverage.h"
#include "../hooks.h"
#include "../symbols/symbols.h"
#include "../symbols/names.h"
#include "../../runtime/virtual_machine.h"
#include "../../runtime/multitasking/fiber/fiber.h"
#include "../../runtime/interrupts/native/file_system.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

static bool wanted = false;
static string report_folder = "coverage";
static string names_from;               // the folder the report's file names start from; "": the one the run was started in
static double minimum_percent = -1;

// one counter per instruction, per function: counters[function's number][instruction]. Null for
// a function whose file does not count (most of them: the library). Made when the first
// instruction runs - the program is loaded by then - and never changed after.
static std::atomic<uint32_t**> counters(nullptr);
static std::mutex counters_mut;

void coverage_wanted(const string &folder, const string &root, double minimum) {
    wanted = true;
    if(!folder.empty()) report_folder = folder;
    names_from = root;
    minimum_percent = minimum;
    sdb_attention = 1;                  // every instruction comes by the hook from now on
}

bool coverage_is_wanted() {
    return wanted;
}

/** does a file with this mark count? Only the program's own (runtime/meta_data.h lists the marks) */
static bool file_counts(char whose) {
    return whose == 'p' || whose == 'P';
}

static file_data* file_of(sharp_function *function) {
    if(function->sourceFile < 0 || function->sourceFile >= (long) vm.mdata.files.size) return nullptr;
    return vm.mdata.files.node_at(function->sourceFile)->data;
}

static uint32_t** make_counters() {
    std::lock_guard<std::mutex> lock(counters_mut);
    uint32_t **made = counters.load();
    if(made != nullptr) return made;

    made = (uint32_t**) calloc(vm.mf.methods + 1, sizeof(uint32_t*));
    for(Int i = 0; i < vm.mf.methods; i++) {
        sharp_function *function = &vm.methods[i];
        file_data *file = file_of(function);
        if(file == nullptr || !file_counts(file->whose) || function->bytecodeSize <= 0) continue;
        made[i] = (uint32_t*) calloc(function->bytecodeSize, sizeof(uint32_t));
    }
    counters.store(made);
    return made;
}

void coverage_count(fiber *task) {
    uint32_t **all = counters.load(std::memory_order_relaxed);
    if(all == nullptr) all = make_counters();

    sharp_function *function = task->current;
    if(function == nullptr) return;
    Int number = function - vm.methods;
    if(number < 0 || number >= vm.mf.methods) return;
    uint32_t *of = all[number];
    if(of == nullptr) return;

    // (two threads in one function may lose a count now and then: what is asked is whether it
    //  ran, and a counter that was written once is not 0)
    Int at = task->pc - function->bytecode;
    if(at >= 0 && at < function->bytecodeSize) of[at]++;
}

// ---------------------------------------------------------------------------------
// Collecting
// ---------------------------------------------------------------------------------

/** `path` with `/` between folders, and a WSL path of a Windows drive (`/mnt/c/x`) written as that drive (`c:/x`) */
static string plain_path(string path) {
    std::replace(path.begin(), path.end(), '\\', '/');
    if(path.size() > 6 && path.compare(0, 5, "/mnt/") == 0 && path[6] == '/') {
        path = string(1, path[5]) + ":" + path.substr(6);
    }
    if(path.size() > 1 && path[1] == ':') path[0] = (char) tolower(path[0]);
    return path;
}

/**
 * `path` from `root` on when it lies in it. A file beside the project - a
 * `common` folder it adds with "extern_lib" - is named from the root too,
 * with `../` for each folder up (at most three); else the path as it is.
 */
static string from_root(const string &path, const string &root) {
    string plain = plain_path(path);
    string folder = root, up;
    for(int level = 0; level <= 3 && !folder.empty(); level++) {
        if(plain.size() > folder.size() + 1 && plain.compare(0, folder.size(), folder) == 0 && plain[folder.size()] == '/') {
            return up + plain.substr(folder.size() + 1);
        }
        size_t slash = folder.find_last_of('/');
        if(slash == string::npos || slash == 0) break;
        folder = folder.substr(0, slash);
        up += "../";
    }
    return plain;
}

static coverage_result collect() {
    coverage_result result;
    string here = names_from;
    if(here.empty()) current_directory(here);
    result.root = plain_path(here);
    while(result.root.size() > 1 && result.root.back() == '/') result.root.pop_back();

    uint32_t **all = counters.load();
    std::map<Int, covered_file> files;

    for(Int i = 0; i < vm.mf.methods; i++) {
        sharp_function *function = &vm.methods[i];
        file_data *source = file_of(function);
        if(source == nullptr || !file_counts(source->whose) || function->bytecodeSize <= 0) continue;
        if(function->lineTable.size == 0) continue;

        covered_file &file = files[function->sourceFile];
        if(file.path.empty()) {
            file.number = function->sourceFile;
            file.path = written_file(function->sourceFile);
            file.shown = from_root(file.path, result.root);
        }

        // the line table says where each line BEGINS: a line's instructions run from its entry
        // to the next one. A line may have several such runs (the head of a loop); it ran as
        // often as the one that ran most.
        uint32_t *of = all != nullptr ? all[i] : nullptr;
        std::map<int, unsigned long long> mine;
        covered_function entered;
        entered.name = name_of(function);

        Int entries = (Int) function->lineTable.size;
        auto *entry = function->lineTable.node_at(0);
        for(Int k = 0; k < entries && entry != nullptr; k++, entry = entry->next) {
            Int from = entry->data.pc;
            Int until = entry->next != nullptr && k + 1 < entries ? entry->next->data.pc : function->bytecodeSize;
            int line = (int) entry->data.line_number;
            if(line <= 0 || from < 0) continue;
            if(until > function->bytecodeSize) until = function->bytecodeSize;

            unsigned long long most = 0;
            if(of != nullptr) {
                for(Int pc = from; pc < until; pc++) most = std::max<unsigned long long>(most, of[pc]);
            }
            auto found = mine.find(line);
            if(found == mine.end()) mine[line] = most;
            else found->second = std::max(found->second, most);

            if(entered.line == 0 || line < entered.line) entered.line = line;
            if(from == 0) entered.hits = of != nullptr ? of[0] : 0;
        }

        // the same line in several functions (the instances of a generic class, a lambda and the
        // function around it): what ran in any of them ran
        for(auto &line : mine) file.lines[line.first] += line.second;
        if(entered.line > 0) file.functions.push_back(entered);
    }

    for(auto &entry : files) {
        covered_file &file = entry.second;
        if(file.lines.empty()) continue;
        for(auto &line : file.lines) if(line.second > 0) file.ran++;
        std::sort(file.functions.begin(), file.functions.end(),
                  [](const covered_function &a, const covered_function &b) { return a.line < b.line; });
        result.lines += (int) file.lines.size();
        result.ran += file.ran;
        result.files.push_back(file);
    }
    std::sort(result.files.begin(), result.files.end(),
              [](const covered_file &a, const covered_file &b) { return a.shown < b.shown; });
    return result;
}

string lines_not_run(const covered_file &file, int most) {
    // a run of missed lines goes on over lines without code: 40, 41, (a comment), 43 is "40-43"
    stringstream text;
    int runs = 0, first = 0, last = 0;
    bool more = false;

    auto close = [&]() {
        if(first == 0) return;
        if(runs >= most) { more = true; first = 0; return; }
        if(runs > 0) text << ", ";
        if(first == last) text << first; else text << first << "-" << last;
        runs++;
        first = 0;
    };
    for(auto &line : file.lines) {
        if(line.second > 0) { close(); continue; }
        if(first == 0) first = line.first;
        last = line.first;
    }
    close();
    if(more) text << ", ...";
    return text.str();
}

// ---------------------------------------------------------------------------------
// The report
// ---------------------------------------------------------------------------------

/** 81.3 -> "81.3%"; 100 -> "100%" (a percentage is cut, not rounded up: 99.96% is not "100%") */
static string percent_text(double percent) {
    double cut = floor(percent * 10.0) / 10.0;
    char text[32];
    if(cut == floor(cut)) snprintf(text, sizeof(text), "%.0f%%", cut);
    else snprintf(text, sizeof(text), "%.1f%%", cut);
    return text;
}

int coverage_report(int exitCode) {
    bool said = false, whole = true;
    for(Int i = 0; i < (Int) vm.mdata.files.size; i++) {
        char whose = vm.mdata.files.node_at(i)->data->whose;
        if(whose != 0) said = true;
        if(whose == 'p') whole = false;
    }
    cout << endl;
    if(vm.mdata.files.size == 0 || !said) {
        cout << "coverage: nothing was measured - this program was built by a compiler that does not say whose each" << endl
             << "source file is. Build it again:  sharpc -coverage ..." << endl;
        return exitCode != 0 ? exitCode : 1;
    }

    coverage_result result = collect();
    if(result.files.empty()) {
        cout << "coverage: the program has no code of its own to measure (only library and test files)" << endl;
        return exitCode;
    }

    cout << "coverage: " << percent_text(result.percent()) << " of lines (" << result.ran << " of " << result.lines << ") in "
         << result.files.size() << (result.files.size() == 1 ? " file" : " files") << endl;

    size_t widest = 0;
    for(const covered_file &file : result.files) widest = std::max(widest, file.shown.size());
    for(const covered_file &file : result.files) {
        char numbers[64];
        snprintf(numbers, sizeof(numbers), "%6s   %d of %d", percent_text(file.percent()).c_str(), file.ran, (int) file.lines.size());
        cout << "    " << file.shown << string(widest - file.shown.size() + 2, ' ') << numbers;
        string missed = lines_not_run(file, 8);
        if(!missed.empty()) cout << "    not run: " << missed;
        cout << endl;
    }
    if(!whole) {
        cout << "note: built without -coverage, so functions that nothing reaches are not in the program and not counted:" << endl
             << "      the percentage may be too high. Build with  sharpc -coverage ...  for the whole picture." << endl;
    }

    string problem;
    if(write_coverage_files(result, report_folder, problem)) {
        cout << "report: " << report_folder << "/index.html   (for other tools: lcov.info, cobertura.xml)" << endl;
    } else {
        cout << "coverage: the report was not written: " << problem << endl;
    }

    if(minimum_percent >= 0 && result.percent() < minimum_percent) {
        cout << "coverage: " << percent_text(result.percent()) << " is under the minimum of " << percent_text(minimum_percent) << endl;
        if(exitCode == 0) exitCode = 1;
    }
    return exitCode;
}
