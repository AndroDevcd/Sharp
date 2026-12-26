//
// Created by bknun on 9/16/2022.
//

#include "main.h"
#include "exe/exe_macros.h"
#include "memory/garbage_collector.h"
#include "multitasking/thread/stack_limits.h"
#include "memory/vm_stack.h"
#include "util/File.h"
#include "vm_initializer.h"
#include "virtual_machine.h"
#include "multitasking/scheduler/scheduler.h"
#include "multitasking/thread/thread_controller.h"
#include "telemetry/telemetry.h"
#include "memory/tracing_collector.h"

options c_options;
string executable;
std::list<string> exeArgs;

void help() {
    std::cerr << "Usage: " << progname << " {OPTIONS} EXECUTABLE" << std::endl;
    cout << "Executable must be built with sharpc to be executed\n" << endl;
    cout << "[-options]\n\n    -V                     print the version number and exit" << endl;
    cout <<               "    -showversion           print the version number and continue." << endl;
    cout <<               "    -nojit                 disable jit compilation." << endl;
#ifdef SHARP_DEBUG_VM
    cout <<               "    -gcstress <n>          collect after every n allocations (finds missing roots)." << endl;
    cout <<               "    -gclog                 print one line per garbage collection." << endl;
#else
    cout <<               "    --debug                run the program on the debug VM: -gclog, -gcstress <n>, the VM's own" << endl;
    cout <<               "                           counters and what its compiled code does (sharp --debug -?)." << endl;
#endif
    cout <<               "    -mem<size:type>        set the maximum memory allowed to the virtual machine." << endl;
    cout <<               "    -youngmem<size:type>   set how much new memory the program makes between two garbage collections (32M)." << endl;
    cout <<               "                           More is fewer collections, each a little longer: for a program of many threads." << endl;
    cout <<               "    -stack<size:type>      set the default physical stack size allowed to threads." << endl;
    cout <<               "    -istack<size:type>     set the default internal stack size allotted to the virtual machine." << endl;
    cout <<               "    --h -?                 display this help message." << endl;
}

void print_version() {
#ifdef SHARP_DEBUG_VM
    cout << progname << " " << progvers << " build-" << BUILD_VERS << " (debug)" << endl;
#else
    cout << progname << " " << progvers << " build-" << BUILD_VERS << endl;
#endif
}

void error(string message) {
    cout << "sharp:  error: " << message << endl;
    exit(1);
}

uInt mem_str_to_bytes(const char *str, string option) {
    string size = string(str);
    stringstream ss;
    bool parsedDigit = false;

    for(unsigned int i = 0; i < size.size(); i++) {
        if(isdigit(size.at(i))) {
            parsedDigit = true;
            ss << size.at(i);
        } else if(isalpha(size.at(i))) {
            string num = ss.str(); // 1028M
            unsigned long limit = strtoul(ss.str().c_str(), NULL, 0);
            switch(size.at(i)) {
                case 'k':
                case 'K':
                    return KB_TO_BYTES(limit);
                case 'm':
                case 'M':
                    return MB_TO_BYTES(limit);
                case 'G':
                case 'g':
                    return GB_TO_BYTES(limit);
                default:
                    error("expected postfix 'K', 'M', or 'G' after number with option `" + option + "`");
                    break;
            }
        } else {
            if(parsedDigit)
                error("expected postfix 'K', 'M', or 'G' after number with option `" + option + "`");
            else
                error("expected number option `" + option + "`");
        }
    }
    return 0;
}

int run_app() {
    int result;
    TELEMETRY(telemetry_init();)
    if ((result = initialize_virtual_machine()) != 0) {
        fprintf(stderr, "Could not start the Sharp virtual machine. Failed with code: %d\n", result);
        goto bail;
    }

    if((vm.mf.threadLocals + (sizeof(stack_item) / KB_TO_BYTES(25))) >= virtualStackSize) {
        unsigned int oldSize = (virtualStackSize * sizeof(stack_item)) / KB_TO_BYTES(1);
        virtualStackSize = vm.mf.threadLocals + (KB_TO_BYTES(64) / sizeof(stack_item));
        unsigned int updatedBytes = (virtualStackSize * sizeof(stack_item)) / KB_TO_BYTES(1);
        fprintf(stdout, "Virtual stack size of: %u Kib was too small for the application \"%s\" updating stack size to %u Kib\n",
                oldSize, vm.mf.application.c_str(), updatedBytes);
    }

    start_thread(get_main_thread(), 0);
    run_scheduler();
    result = vm.exitVal;

    bail:
    shutdown();
    TELEMETRY(telemetry_write_report();)
    return result;
}

#if defined(_WIN32) && defined(__MINGW32__)
// An argument reaches the program as it was written: `*` and `?` stay what they are. (MinGW's
// start-up code replaced an argument with a wildcard by the files that fit it - a program
// started with the argument `*` got every file of the folder. cmd expands nothing itself, and
// what starts a program with arguments, subprocess.run, means each one literally.)
extern "C" { int _dowildcard = 0; }
#endif

#define opt(v) strcmp(argv[i], v) == 0
int  str_start(int argc, const char* argv[]) {
    if (argc < 2) { // We expect at least 1 argument: the executable
        help();
        return 1;
    }

    tgc_configure_from_environment(); // SHARP_GC=trace,stress=<n>,log
    set_memory_limit(DEFAULT_HEAP_SIZE);
    // -mem and -youngmem, as they were given (0: not given): what they come to together is settled after the loop
    size_t memoryGiven = 0, youngGiven = 0;

    for (int i = 1; i < argc; ++i) {
        if(opt("-V")){
            print_version();
            exit(0);
        }
        else if(opt("-h") || opt("-?")){
            help();
            exit(0);
        }
        else if(opt("-showversion")){
            print_version();
        }
        else if(opt("-debug")) {
            c_options.debugMode = true;
        }
        else if(opt("-nojit")) {
            c_options.jit = false;
        }
#ifdef SHARP_DEBUG_VM
        else if(opt("-gclog")) {
            tgc_set_logging(true);
        }
        else if(opt("-gcstress")) {
            if(i+1 >= argc)
                error("number of allocations required after option `-gcstress`");
            tgc_set_stress((Int)atoll(argv[++i]));
        }
#else
        // (said, not passed over: a run that asked for stress and silently got none would pass for the wrong reason)
        else if(opt("-gclog") || opt("-gcstress")) {
            error("option `" + string(argv[i]) + "` is the debug VM's: run the program with  sharp --debug " + string(argv[i]) + " ...");
        }
#endif
        else if(opt("-maxlmt") || opt("-mem")){
            if(i+1 >= argc)
                error("maximum memory limit required after option `" + string(argv[i]) + "`");
            else {
                size_t sz = mem_str_to_bytes(argv[i+1], argv[i]);
                i++;

                if(sz > MEMORY_MIN) {
                    set_memory_limit(sz);
                    memoryGiven = sz;
                } else {
                    stringstream ss;
                    ss << "memory size must be greater than " << MEMORY_MIN << " bytes \n";
                    error(ss.str());
                }
            }
        }
        else if(opt("-youngmem")){
            if(i+1 >= argc)
                error("a size is required after option `-youngmem` (32M)");
            else {
                youngGiven = mem_str_to_bytes(argv[i+1], argv[i]);
                i++;
                if(youngGiven < MB_TO_BYTES(1))
                    error("-youngmem must be at least 1M");
            }
        }
        else if(opt("-stack")){
            if(i+1 >= argc)
                error("maximum stack limit required after option `-stack`");
            else {
                size_t sz = mem_str_to_bytes(argv[i+1], argv[i]);
                i++;

                if(valid_stack_size(sz)) {
                    threadStackSize = sz;
                } else {
                    stringstream ss;
                    ss << "default stack size must be greater than " << STACK_MIN << " bytes \n";
                    error(ss.str());
                }
            }
        }
        else if(opt("-istack")){
            if(i+1 >= argc)
                error("internal stack limit required after option `-istack`");
            else {
                size_t memoryLimit = mem_str_to_bytes(argv[i+1], argv[i]);
                size_t stackSize = memoryLimit / sizeof(stack_item);
                i++;

                if(valid_internal_stack_size(memoryLimit)) {
                    virtualStackSize = stackSize;
                } else {
                    stringstream ss;
                    ss << "default internal stack size must be at least " << INTERNAL_STACK_MIN << " bytes \n";
                    error(ss.str());
                }
            }
        }
        // argv[i][0] rather than string(argv[i]).at(0): an empty argument has no
        // first character, and at(0) threw std::out_of_range (an abort, no message).
        // "" is then taken as the program's name and reported as a missing file.
        else if(argv[i][0] == '-'){
            error("invalid option `" + string(argv[i]) + "`, try sharp -h");
        }
        else {
            executable = argv[i++];
            while(i < argc) {
                exeArgs.emplace_back(argv[i++]);
            }
            break;
        }
    }

    if(executable.empty()){
        help();
        return 1;
    }

    // THE YOUNG MEMORY IS A PART OF ALL THE MEMORY, never more than it: the rest is for what lives long and for the
    // program's other needs, and that rest is at least a quarter of the young memory on top of it. With -mem given too,
    // a young memory that leaves less is an error that says so. With no -mem, the limit - a quarter of the
    // machine's memory unless said - is raised to the young memory and 25 % more when it is below that.
    if(youngGiven != 0) {
        size_t needed = youngGiven + youngGiven / 4;
        if(memoryGiven != 0 && memoryGiven < needed) {
            stringstream ss;
            ss << "-youngmem " << (youngGiven / MB_TO_BYTES(1)) << "M does not fit in -mem " << (memoryGiven / MB_TO_BYTES(1))
               << "M: the memory limit has to be the young memory and 25 % more (at least " << ((needed + MB_TO_BYTES(1) - 1) / MB_TO_BYTES(1)) << "M)";
            error(ss.str());
        }
        if(memoryGiven == 0 && gc.memoryLimit < needed) set_memory_limit((Int) needed);
        tgc_set_young_budget(youngGiven);
    }
    // -mem alone, and smaller than the young memory (32M unless said) with its 25 %: the young memory is made to fit
    // in it - four fifths of the limit - so that `sharp -mem 16M` still means what it says
    else if(memoryGiven != 0 && memoryGiven < tgc_young_budget() + tgc_young_budget() / 4) {
        tgc_set_young_budget(memoryGiven / 5 * 4);
    }

    if(!File::exists(executable.c_str())){
        error("file `" + executable + "` doesnt exist!");
    }

    return run_app();
}
