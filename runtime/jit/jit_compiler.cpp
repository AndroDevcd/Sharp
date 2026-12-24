//
// See jit_compiler.h for the interface. This file picks the compiler for the
// CPU the runtime was built for:
//
//      x86-64 (Linux, macOS on Intel, Windows)     jit/x64/x64_compiler.cpp
//      ARM, 64-bit and 32-bit (Linux)              jit/arm/arm_compiler.cpp
//      anything else                               none: everything is interpreted
//
// (Windows passes arguments to C++ in other registers than Linux does: the two
// places that touch that are call_runtime in x64_generator.cpp and the C++ door
// in sections/entry.cpp.)
//
// A runtime built with -DSHARP_TYPE_CHECK (the number kind checker,
// memory/type_check.h) has no compiler either: the checker's tags are kept by
// the interpreter's handlers, machine code does not keep them.
//
// A new CPU gets its own folder next to jit/x64 and one more branch here.
//

#include "jit_compiler.h"
#include "../main.h"

#if defined(SHARP_JIT_X64)
#include "x64/x64_compiler.h"
#elif defined(SHARP_JIT_ARM64) || defined(SHARP_JIT_ARM32)
#include "arm/arm_compiler.h"
#endif

JitCompiler* jitCompiler = nullptr;
recursive_mutex jit_mutex;

void init_jit_compiler() {
    if(!c_options.jit)          // -nojit
        return;

#if defined(SHARP_JIT_X64)
    jitCompiler = new X64Compiler();
#elif defined(SHARP_JIT_ARM64) || defined(SHARP_JIT_ARM32)
    jitCompiler = new ArmCompiler();
#else
    // no compiler for this CPU: the interpreter runs everything
    c_options.jit = false;
#endif
}

void shutdown_jit_compiler() {
    // The compiler is NOT deleted, and the compiled code stays where it is. The compiler owns the executable memory (asmjit's
    // JitRuntime): freeing it while a daemon thread - which the program does not wait for, as in Android - or a thread that
    // was asked to stop and has not yet, is still running compiled code, is an access violation at the end of the program
    // (Windows: about half the runs of a program with a busy daemon thread). The process ends next and the system takes the
    // memory back. (jitCompiler stays set too: jit_try_compile reads it and then uses it, with no lock in between.)
}

bool should_compile_function(sharp_function* function) {
    // NOTE: do NOT test function->isHighFrequency here. prepare_method() only
    // sets that flag after compileFunction() succeeds (it means "compiled code is
    // installed and may be called"), so requiring it here would refuse every
    // compile and the jit would never run.
    return function != nullptr &&
           !function->nativeFunc &&
           function->bytecode != nullptr &&
           function->bytecodeSize > 0;
}
