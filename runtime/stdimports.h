//
// Created by bknun on 1/6/2017.
//

#ifndef SHARP_STDIMPORTS_H
#define SHARP_STDIMPORTS_H

#include <iostream>
#include <cstdlib>
#include <sstream>
#include <list>
#include <stdexcept>
#include <string>
#include <cstdio>
#include <cstring>
#include <thread>
#include <limits>
#include <cmath>
#include <mutex>
#include <atomic>
#include <memory>
#include "architecture.h"

using namespace std;

#if defined(WIN32) || defined(_WIN32) || defined(__WIN32) && !defined(__CYGWIN__)
#define WIN32_
#else
#define POSIX_
#endif

#ifdef WIN32_

#define __os_yield() std::this_thread::yield();
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifndef __WINDEF_
#include <windef.h>
#endif
#endif
#ifdef POSIX_
#include <pthread.h>
#include <unistd.h>
#include <sys/time.h>
#include <stdarg.h>
#include <dlfcn.h>

#define POSIX_USEC_INTERVAL 1000

#define MUTEX pthread_mutex_t
#define __os_yield() sched_yield();
#endif

// THE SWITCHES OF A BUILD. Each is off unless the build says -D<name> (or the line here is uncommented), and what is
// behind one that is off is not compiled at all: no code, no cost.
//
//   SHARP_DEBUG_VM         THE DEBUG VM: the program `sharp-vm-debug`, started by `sharp --debug` (build-scripts/steps/vm.py).
//                          Everything that watches the VM at work and that the VM people run (`sharp-vm`) must not carry:
//                            - the collector's log, stress and census      -gclog, -gcstress <n>, SHARP_GC=log,stress,census
//                            - the VM's own counters and timers             runtime/telemetry (SHARP_TELEMETRY_FILE)
//                            - the map of the machine code and the count of
//                              every instruction the compiled code runs     SHARP_JIT_MAP, SHARP_JIT_COUNT (runtime/jit/x64)
//                            - what the assembler says when it fails        (was JIT_DEBUG)
//                            - the settings that change how the JIT compiles,
//                              for trying one thing against another          SHARP_X64_SHIFT, _LOOP_ALIGN, _UNCHECKED, _WRITE_THROUGH,
//                                                                            _SLOT_HOMES, _SIX_HOMES, _REG_TRACK; SHARP_ARM_HOMES
//                                                                            (read through DEBUG_VM_SETTING, below)
//                          The JIT is the same as the VM's - direct calls and all - so what is measured is what runs.
//   SHARP_TYPE_CHECK       every slot remembers what kind of value it holds, and every read checks it (memory/type_check.h);
//                          SHARP_CHECKED with it: the accessors of objects check what they are asked. For the tests.
//   SAFE_EXECUTION         the interpreter checks stack and frame limits that a correct compiler never passes.
//   SHARP_DEBUGGER_        the debugger sdb (debugger/hooks.h), with SHARP_NO_JIT: the interpreter runs everything.
//   COROUTINE_DEBUGGING    prints what the scheduler does with every fiber. For work on the scheduler only: it is too
//                          much to read for anything else, which is why it is not part of the debug VM.
//   VM_DEBUG               one `switch` instead of the table of labels, so that a C++ debugger can step the interpreter.
//   SHARP_SHOW_RUN_TIME    two lines after the program's last: how long it ran.
//
//#define SHARP_DEBUG_VM
//#define SAFE_EXECUTION
//#define VM_DEBUG
//#define COROUTINE_DEBUGGING

// A SETTING OF THE DEBUG VM, read from the environment: its text, or null when it is not set. In the VM people run it
// is always null - no look at the environment, and the code that would act on the setting is left out by the compiler.
#ifdef SHARP_DEBUG_VM
#define DEBUG_VM_SETTING(name) getenv(name)
#else
#define DEBUG_VM_SETTING(name) ((const char *) nullptr)
#endif

// THE VM'S OWN WHOLE NUMBER IS 64 BITS ON EVERY MACHINE, 32-bit ones included (a Raspberry Pi 2).
// Sharp's numbers are 64 bits wherever a program runs (vm_cell, below), and the VM counts things in
// `Int` that do not fit 32 bits on any machine: nanoseconds, file sizes, memory limits. So `Int` is
// not "the machine's word": on a 32-bit CPU it is simply done in two steps by the compiler.
// (Until November 2026 it was 32 bits there, and clock values wrapped around after four seconds.)
typedef int64_t Int;
typedef uint64_t uInt;
#define _INT_MAX INT64_MAX

/**
 * A number as the virtual machine stores it: in a register, in a stack slot, in
 * a number array or a numeric field.
 *
 * It is 64 bits that are EITHER an integer OR a decimal. Nothing in the cell
 * says which: the compiler knows the kind of every value and emits the
 * instruction that reads the right member (ADD reads .i, DADD reads .d, see
 * runtime/opcode/opcode.h). Moving a number copies the whole cell and never
 * looks inside.
 *
 *      C++ comparison: a union with no tag. Reading the member that was not
 *      written is exactly the mistake the kind checker
 *      (runtime/memory/type_check.h) exists to find.
 *
 * There is deliberately no arithmetic on the cell itself: code that wants a
 * number has to say .i or .d, so the C++ compiler points at every place that
 * has not decided.
 *
 * History: every number used to be a `long double` (80-bit x87, 16 bytes),
 * then a double; whole numbers were only exact up to 2^53.
 */
union vm_cell {
    int64_t i;      // an integer: wraps around on overflow
    double d;       // a decimal
};

/**
 * decimal -> integer, the conversion the D2I instruction does: the fraction is
 * dropped (2.9 -> 2, -2.9 -> -2). A plain C++ cast is undefined for values
 * that do not fit and for NaN, so those are given fixed results here:
 * NaN -> 0, too large -> the largest integer, too small -> the smallest.
 */
inline int64_t decimal_to_integer(double value) {
    if(value != value) return 0;
    if(value >= 9223372036854775807.0) return INT64_MAX;
    if(value <= -9223372036854775808.0) return INT64_MIN;
    return (int64_t)value;
}

#define CXX11_INLINE inline


#endif //SHARP_STDIMPORTS_H
