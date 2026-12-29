//
// The ARM JitCompiler: what the VM calls (jit_try_compile in virtual_machine.cpp). It drives one
// ArmGenerator per function and installs the result. The machine code itself is written by the
// generator - see arm_generator.h for the map of the files.
//

#include "arm_compiler.h"

#ifdef SHARP_JIT_ARM64

#include "arm_generator.h"
#include "arm64/arm64_machine.h"
#include "../../telemetry/telemetry.h"

using namespace asmjit;
using namespace armjit;

bool ArmCompiler::compileFunction(sharp_function* function, jit_compiled_function* output) {
    if(!should_compile_function(function))
        return false;

    // THE FUNCTION IS WRITTEN TWICE. Machine code is written front to back, and what the machine would like to know
    // at the first instruction is only known at the last (Arm64Facts, arm64_machine.h: which homes are ever written,
    // which VM registers are ever read). So a first pass writes the function only to look - its code is thrown away -
    // and the second, the one that is installed, is handed what the first found.
    Arm64Facts found;
    bool selfLeaves = false;        // (ArmGenerator::selfLeaves: what the function's calls of itself go by)
    {
        CodeHolder lookHolder;
        lookHolder.init(runtime.environment(), runtime.cpuFeatures());
        JitErrorHandler lookErrors;
        lookHolder.setErrorHandler(&lookErrors);
        a64::Assembler lookAssembler(&lookHolder);
        Arm64Machine lookMachine(lookAssembler, lookErrors);
        ArmGenerator look(lookMachine, function, output, true);
        if(!look.generate()) {
            // an instruction the JIT does not handle: the function stays interpreted
            TELEMETRY(telemetry_jit_blocked(function, look.blockedBy);)
            return false;
        }
        if(lookErrors.failed)
            return false;
        found = lookMachine.facts();
        selfLeaves = look.leavesRegisterMode;
    }

    CodeHolder holder;
    holder.init(runtime.environment(), runtime.cpuFeatures());
    JitErrorHandler errors;
    holder.setErrorHandler(&errors);
    a64::Assembler assembler(&holder);
    Arm64Machine machine(assembler, errors, found);

    ArmGenerator generator(machine, function, output);
    generator.selfLeaves = selfLeaves;
    if(!generator.generate()) {
        // an instruction the JIT does not handle: the function stays interpreted
        TELEMETRY(telemetry_jit_blocked(function, generator.blockedBy);)
        return false;
    }

    if(errors.failed)
        return false;

    // make the code executable
    jit_function_ptr entry = nullptr;
    if(runtime.add(&entry, &holder) != kErrorOk || entry == nullptr)
        return false;

    // The jump table: the machine code address of every instruction. Words that are not the start
    // of one (the second word of a two word instruction) lead to the "decline" exit.
    output->jumpTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    if(output->jumpTable == nullptr) {
        runtime.release(entry);
        return false;
    }

    const uint8_t *base = reinterpret_cast<const uint8_t*>(entry);
    // every direct call this function makes, by the address its callee returns to: what the record of a caller is
    // made from when it is written late (arm64_machine.cpp, "THE LIST OF CALLERS IS BEHIND") - before the code can run
    for(const Arm64Machine::call_site &site : machine.call_sites())
        arm64_register_call_site((uintptr_t) (base + holder.labelOffsetFromBase(site.behind)), function, site.pc, machine.body_frame_bytes());
    void *declineAddress = (void*)(base + holder.labelOffsetFromBase(machine.place(generator.decline)));
    for(Int pc = 0; pc < generator.count; pc++) {
        output->jumpTable[pc] = generator.starts[pc]
                ? (void*)(base + holder.labelOffsetFromBase(machine.place(generator.labels[pc])))
                : declineAddress;
    }

    output->jumpTableSize = (size_t)generator.count;
    output->compiledCode = entry;
    output->directEntry = (void*)(base + holder.labelOffsetFromBase(machine.place(generator.directEntry)));
    // for the optimizing compiler's code (jit/optimizing/arm64): where it goes on in this code, and the body frame
    // it keeps one like
    output->fallBackEntry = (void*)(base + holder.labelOffsetFromBase(machine.place(generator.fallBackEntry)));
    output->callNotFinishedEntry = (void*)(base + holder.labelOffsetFromBase(machine.place(generator.callNotFinished)));
    output->bodyFrameBytes = (uint32_t) machine.body_frame_bytes();
    // ... and where each direct call of this function returns to in this code, by the pc of the calling instruction
    // (its first word): what a callee that was built into optimized code returns to when that code fell back in the
    // middle of it. The call sites the machine noted are exactly those places (a site knows the instruction's LAST word).
    output->afterCallTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    for(const Arm64Machine::call_site &site : machine.call_sites()) {
        if(output->afterCallTable == nullptr) break;
        Int at = (Int)(reinterpret_cast<const opcode_instr*>(site.pc) - function->bytecode);
        while(at > 0 && at < generator.count && !generator.starts[(size_t)at]) at--;
        if(at >= 0 && at < generator.count)
            output->afterCallTable[at] = (void*)(base + holder.labelOffsetFromBase(site.behind));
    }
    output->codeSize = holder.codeSize();
    output->originalFunction = function;
    output->isCompiled = true;
    return true;
}

void ArmCompiler::releaseCompiledFunction(jit_compiled_function* compiledFunc) {
    if(compiledFunc == nullptr) return;

    if(compiledFunc->compiledCode != nullptr)
        runtime.release(compiledFunc->compiledCode);
    if(compiledFunc->jumpTable != nullptr)
        free(compiledFunc->jumpTable);

    compiledFunc->compiledCode = nullptr;
    compiledFunc->directEntry = nullptr;
    compiledFunc->jumpTable = nullptr;
    compiledFunc->isCompiled = false;
}

#endif // SHARP_JIT_ARM64

#ifdef SHARP_JIT_ARM32

#include "arm_generator.h"
#include "arm32/arm32_machine.h"
#include "../../telemetry/telemetry.h"

using namespace armjit;

bool ArmCompiler::compileFunction(sharp_function* function, jit_compiled_function* output) {
    if(!should_compile_function(function))
        return false;

    // A first pass that only looks (its code is thrown away), as on the 64-bit machine - here for one fact: whether the
    // function's own instructions enter C++, which its calls of itself go by (ArmGenerator::selfLeaves).
    bool selfLeaves = false;
    {
        Arm32Machine lookMachine;
        ArmGenerator look(lookMachine, function, output, true);
        if(!look.generate()) {
            // an instruction the JIT does not handle: the function stays interpreted
            TELEMETRY(telemetry_jit_blocked(function, look.blockedBy);)
            return false;
        }
        selfLeaves = look.leavesRegisterMode;
    }

    Arm32Machine machine;
    ArmGenerator generator(machine, function, output);
    generator.selfLeaves = selfLeaves;
    if(!generator.generate()) {
        // an instruction the JIT does not handle: the function stays interpreted
        TELEMETRY(telemetry_jit_blocked(function, generator.blockedBy);)
        return false;
    }

    if(machine.failed())
        return false;

    // (the jump table first: once the code is in executable memory it is not given back)
    output->jumpTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    if(output->jumpTable == nullptr)
        return false;

    const uint8_t *base = reinterpret_cast<const uint8_t*>(machine.install());
    if(base == nullptr) {
        free(output->jumpTable);
        output->jumpTable = nullptr;
        return false;
    }

    // (the debug VM, SHARP_ARM_CODE=<text>: the instructions of every function whose name has <text> in it, as words -
    //  this machine's assembler keeps no listing; a disassembler reads them. Each instruction's place in the code is
    //  printed first, by bytecode instruction)
    if(const char *print = DEBUG_VM_SETTING("SHARP_ARM_CODE")) {
        if(function->fullName.find(print) != std::string::npos) {
            fprintf(stderr, "---- where each instruction of %s starts, in words:", function->fullName.c_str());
            for(Int pc = 0; pc < generator.count; pc++)
                if(generator.starts[pc]) fprintf(stderr, " %lld:%zu", (long long) pc, machine.offset_of(generator.labels[pc]) / 4);
            const std::vector<uint32_t> &words = machine.code_words();
            fprintf(stderr, "\n---- the code of %s: %zu words", function->fullName.c_str(), words.size());
            for(size_t i = 0; i < words.size(); i++) fprintf(stderr, "%s%08x", i % 8 == 0 ? "\n" : " ", (unsigned) words[i]);
            fprintf(stderr, "\n---- end of the code\n");
        }
    }

    // every direct call this function makes, by the address its callee returns to (arm32_machine.cpp, "WHAT RUNS IS
    // BEHIND") - before the code can run
    for(const Arm32Machine::call_site &site : machine.call_sites())
        arm32_register_call_site((uintptr_t) (base + 4 * site.behind), function, site.pc);

    // The jump table: the machine code address of every instruction. Words that are not the start
    // of one (the second word of a two word instruction) lead to the "decline" exit.
    void *declineAddress = (void*)(base + machine.offset_of(generator.decline));
    for(Int pc = 0; pc < generator.count; pc++) {
        output->jumpTable[pc] = generator.starts[pc]
                ? (void*)(base + machine.offset_of(generator.labels[pc]))
                : declineAddress;
    }

    output->jumpTableSize = (size_t)generator.count;
    output->compiledCode = reinterpret_cast<jit_function_ptr>(const_cast<uint8_t*>(base));     // the C++ door is the first instruction
    output->directEntry = (void*)(base + machine.offset_of(generator.directEntry));
    // for the optimizing compiler's code (jit/optimizing/arm32), as on the 64-bit machine above: where it goes on in
    // this code, the body frame it keeps one like, and where each direct call of this function returns to
    output->fallBackEntry = (void*)(base + machine.offset_of(generator.fallBackEntry));
    output->callNotFinishedEntry = (void*)(base + machine.offset_of(generator.callNotFinished));
    output->bodyFrameBytes = (uint32_t) ARM32_BODY_FRAME;
    output->afterCallTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    for(const Arm32Machine::call_site &site : machine.call_sites()) {
        if(output->afterCallTable == nullptr) break;
        Int at = (Int)(reinterpret_cast<const opcode_instr*>(site.pc) - function->bytecode);
        while(at > 0 && at < generator.count && !generator.starts[(size_t)at]) at--;
        if(at >= 0 && at < generator.count)
            output->afterCallTable[at] = (void*)(base + 4 * site.behind);
    }
    output->codeSize = machine.code_bytes();
    output->originalFunction = function;
    output->isCompiled = true;
    return true;
}

void ArmCompiler::releaseCompiledFunction(jit_compiled_function* compiledFunc) {
    if(compiledFunc == nullptr) return;

    // (the machine code stays where it is: arm32_machine.cpp, "memory the processor may run")
    if(compiledFunc->jumpTable != nullptr)
        free(compiledFunc->jumpTable);

    compiledFunc->compiledCode = nullptr;
    compiledFunc->directEntry = nullptr;
    compiledFunc->jumpTable = nullptr;
    compiledFunc->isCompiled = false;
}

#endif // SHARP_JIT_ARM32
