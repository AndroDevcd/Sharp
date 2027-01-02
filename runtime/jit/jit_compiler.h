//
// The interface between the virtual machine and a JIT compiler.
//
// THE COMPILERS BEHIND IT (jit_compiler.cpp picks the one for the CPU the VM was built for)
// ----------------------------------------------------------------------------------------
//      jit/x64     64-bit x86: Linux, macOS on Intel, Windows
//      jit/arm     ARM: 64-bit (arm/arm64) and 32-bit (arm/arm32) - one generator, two machines
// On a CPU with none, `jitCompiler` is null, c_options.jit is false and the interpreter runs
// everything - as it does with -nojit.
//
// WHAT THE VM NEEDS FROM A COMPILER (virtual_machine.cpp)
// -------------------------------------------------------
//   jit_try_compile(function)      calls jitCompiler->compileFunction(); on
//                                  success the function is marked
//                                  isHighFrequency and prepare_method() calls
//                                  function->jfunc->compiledCode from then on
//   jit_enter_loop(pc)             the same for a hot loop: compiled code is
//                                  entered in the middle of a function, at the
//                                  instruction task->pc points to
//   compiledCode(thread, fun, registers)
//                                  runs until the function returns, or until
//                                  it has to give control back: an exception,
//                                  a context switch, a kill (jit_return_code)
//
// Compiled code must keep the things the rest of the runtime looks at in the
// places it looks: object references in the fiber's stack slots at every safe
// point (the garbage collector scans them, memory/tracing_collector.h), and
// task->pc / fp / sp correct whenever it calls into C++.
//

#ifndef SHARP_JIT_COMPILER_H
#define SHARP_JIT_COMPILER_H

#include "../stdimports.h"
#include "../types/sharp_function.h"
// WHICH MACHINES HAVE A COMPILER, AND WHICH OF THEM THE ASSEMBLER LIBRARY (AsmJit) IN THE BUILD:
//      64-bit x86      SHARP_JIT_X64       jit/x64             AsmJit
//      64-bit ARM      SHARP_JIT_ARM64     jit/arm, arm64/     AsmJit
//      32-bit ARM      SHARP_JIT_ARM32     jit/arm, arm32/     (the library does not know it: arm32/ has its own)
// On every other CPU (32-bit x86 ...: build-scripts/linux/build_vm.sh) the VM is compiled with
// -DSHARP_NO_JIT, the compilers are left out of the build, and the interpreter runs everything.
// A runtime built with -DSHARP_TYPE_CHECK has no compiler either (jit_compiler.cpp).
#if !defined(SHARP_NO_JIT) && (defined(__x86_64__) || defined(__aarch64__))
#define SHARP_HAS_ASMJIT
#include "asmjit/src/asmjit/core.h"
#endif
#if !defined(SHARP_NO_JIT) && !defined(SHARP_TYPE_CHECK)
#if defined(__x86_64__)
#define SHARP_JIT_X64
// ... and the optimizing compiler above it (jit/optimizing: the functions the program spends its time in, compiled
// again). SHARP_OPTIMIZING_COMPILER: this VM has one - the form, the passes, the layout, which know no processor.
// SHARP_OPTIMIZING_X64: ... with the x86-64 code writer (jit/optimizing/x64; optimizing/machine_code.h).
#define SHARP_OPTIMIZING_COMPILER
#define SHARP_OPTIMIZING_X64
#elif defined(__aarch64__)
#define SHARP_JIT_ARM64
// ... and the optimizing compiler, with the ARM64 code writer (jit/optimizing/arm64)
#define SHARP_OPTIMIZING_COMPILER
#define SHARP_OPTIMIZING_ARM64
#elif defined(__arm__) && defined(__ARM_PCS_VFP) && defined(__linux__)
#define SHARP_JIT_ARM32
// ... and the optimizing compiler, with the 32-bit ARM code writer (jit/optimizing/arm32)
#define SHARP_OPTIMIZING_COMPILER
#define SHARP_OPTIMIZING_ARM32
#endif
#endif

struct sharp_thread;
struct jit_compiled_function;

/** why compiled code came back */
enum jit_return_code {
    JIT_OK = 0,                    // the function returned
    JIT_EXCEPTION = 0x001,         // an exception is pending
    JIT_CONTEXT_SWITCH = 0x002,    // the fiber has to give up the thread
    JIT_KILL = 0x004               // the thread was told to stop
};

/**
 * Compiled code of one function.
 *      thread      the thread running it (all VM state hangs off it)
 *      fun         this function's record (jumpTable: where each instruction starts)
 *      registers   the VM registers of the running fiber
 */
typedef int (*jit_function_ptr)(sharp_thread* thread, jit_compiled_function* fun, vm_cell* registers);

struct jit_compiled_function {
    jit_function_ptr compiledCode;
    // Where OTHER COMPILED CODE calls this function (a direct call): no
    // arguments, everything is already in the CPU registers the backend
    // reserves. Null when the backend has no direct calls.
    void* directEntry;
    void** jumpTable;              // machine code address of each bytecode instruction, by pc
    size_t jumpTableSize;
    size_t codeSize;
    bool isCompiled;
    // [LAZY-RECORD] (x64) Can this function's own code leave register mode - call the VM's C++, or make a
    // call that does? Then the record of a call of it is read, and its callers write it at the call.
    // false: its code only computes and calls functions like itself, and a call of it writes no record.
    bool leavesRegisterMode;
    sharp_function* originalFunction;
    // THE OPTIMIZING COMPILER (jit/optimizing): how often a thread was found running this function when it was asked
    // (hot_functions.h), whether the optimizing compiler was handed it, and how often it was handed it AGAIN because
    // its optimized code was given up (hot_functions.h, "optimized too early").
    uint32_t hotSamples;
    bool optimizeTried;
    uint8_t optimizeRetries;
    // The optimized code, once there is some: where each of this code's doors goes on (null until then; x64:
    // sections/entry.cpp, enter_optimized_code_if_any) ...
    void* optimizedEntry;           // ... the direct door: a call from compiled code
    void* optimizedDoorEntry;       // ... the door the C++ door uses
    // ... and where the optimized code carries on in THIS code when it cannot go on (x64: sections/exits.cpp)
    void* fallBackEntry;
    // ... and where it goes when a function IT called directly did not come back with JIT_OK (x64: sections/dispatch.cpp,
    // callNotFinished: an exception to look into, or a fiber that is being switched out)
    void* callNotFinishedEntry;
    // ... and, by pc of a calling instruction, where the function it calls directly returns to in this code (null:
    // the instruction makes no direct call). What a callee that was built into optimized code returns to when that
    // code fell back in the middle of it (x64: x64_generator.h, returnsHere).
    void** afterCallTable;
    // ... and, four for each pc, the frame slots this code reads back from the fiber's stack when it is entered at
    // that instruction: three whose object it loads, one whose number; -1 for none (x64: x64_generator.h,
    // slots_read_at_entry). The optimized code writes those slots before it falls back there, whatever else it leaves.
    int32_t* entrySlots;
    // how often the optimized code fell back because a guess of its own was wrong; at a limit it is given up (the two
    // entries above become null again: optimizing/x64/write_frame.cpp, count_a_fall_back). Counted from 0 again for
    // the code of another try.
    uint32_t fallBackCount;
    // how many classes the virtual calls of the last try's form had met, all together: another try writes new code
    // only when its form knows more (optimizing_compiler.cpp, knows_more_than_last_try)
    uint32_t classesMetAtLastTry;
    // (the debug VM with SHARP_OPTIMIZE_LOG, x64: how many instructions this code is - to set beside the optimized code's)
    uint32_t instructionCount;
    // (ARM64) how many bytes the body frame of this code is (jit/arm/arm64/arm64_machine.cpp, body_enter: it differs
    // from function to function). The optimized code keeps a frame of that very shape at the bottom of its own, so
    // that it only takes its own part away when it falls back.
    uint32_t bodyFrameBytes;
};

/**
 * A CALLER THAT HAS NO MACHINE FRAME OF ITS OWN. The optimizing compiler builds small callees into their callers, so
 * a call made from inside one stands for several calls of the program - and the list of callers needs a record for
 * each. This is one of those records, as far as it is known when the code is written; the walk that writes records
 * late writes them with the record of the call itself (x64: jit_rt_fill_frames; ARM64: arm64_fill_frames).
 */
typedef unsigned int opcode_instr;      // (a bytecode instruction: opcode/opcode.h)
struct jit_built_in_caller {
    int32_t below;              // how many places before the callee's this record stands in the list (1: right before it)
    int32_t function;           // frame.returnAddress: the function that made this call
    opcode_instr *pc;           // frame.pc: the calling instruction (its last word)
    int32_t fpSlot, spSlot;     // frame.fp and frame.sp, counted in frame slots from the outermost function's frame
};

/** how many lines of an assembler's listing are instructions (not labels, not its notes) */
int jit_count_listed_instructions(const char *listing);
/** the debug VM with SHARP_JIT_MAP, on Linux: names a piece of machine code for `perf` (jit/x64/x64_compiler.cpp) */
void jit_name_code_for_perf(const uint8_t *base, size_t size, const char *name);

/**
 * Records that AsmJit refused to encode an instruction. Without an error
 * handler AsmJit silently drops the instruction and the rest of the function is
 * still emitted: code that runs but does the wrong thing. A backend attaches
 * one of these and refuses to install a function when `failed` is set.
 * The debug VM (SHARP_DEBUG_VM) says which instruction was rejected.
 */
#ifdef SHARP_HAS_ASMJIT
class JitErrorHandler : public asmjit::ErrorHandler {
public:
    bool failed = false;
    void handleError(asmjit::Error err, const char* message, asmjit::BaseEmitter* origin) override {
        failed = true;
#ifdef SHARP_DEBUG_VM
        fprintf(stderr, "jit: assembler error: %s\n", message);
#endif
    }
};
#endif

/** A compiler for one CPU architecture. */
class JitCompiler {
public:
    virtual ~JitCompiler() = default;

    /** Compile `function`. false = it stays interpreted (never an error). */
    virtual bool compileFunction(sharp_function* function, jit_compiled_function* output) = 0;
    virtual void releaseCompiledFunction(jit_compiled_function* compiledFunc) = 0;
};

extern JitCompiler* jitCompiler;        // null: no compiler for this machine (see the top of this file)
extern recursive_mutex jit_mutex;

void init_jit_compiler();
void shutdown_jit_compiler();
bool should_compile_function(sharp_function* function);

#endif //SHARP_JIT_COMPILER_H
