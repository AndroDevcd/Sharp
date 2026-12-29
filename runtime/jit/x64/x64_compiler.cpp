//
// The x86-64 JitCompiler: what the VM calls (jit_try_compile in
// virtual_machine.cpp). It drives one X64Generator per function and installs
// the result. The machine code itself is written by the generator - see
// x64_generator.h for the map of the files.
//

#include "x64_compiler.h"
#include "x64_generator.h"
#include "../../telemetry/telemetry.h"

#ifdef __linux__
#include <unistd.h>
#endif

using namespace asmjit;
using namespace x64jit;

#ifdef SHARP_DEBUG_VM
static void write_code_map(sharp_function *function, const uint8_t *base, size_t size, const std::vector<size_t> &codeAt,
                           const std::vector<bool> &starts, size_t rareCode);
#endif

bool X64Compiler::compileFunction(sharp_function* function, jit_compiled_function* output) {
    if(!should_compile_function(function))
        return false;

    CodeHolder holder;
    holder.init(runtime.environment(), runtime.cpuFeatures());
    JitErrorHandler errors;
    holder.setErrorHandler(&errors);
#ifdef SHARP_DEBUG_VM
    // (the debug VM, when the optimizing compiler reports what it wrote: this code's instructions are counted to set beside its)
    StringLogger listing;
    if(getenv("SHARP_OPTIMIZE_LOG") != nullptr) holder.setLogger(&listing);
#endif
    x86::Assembler assembler(&holder);

    X64Generator generator(assembler, function, output);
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

    // The jump table: the machine code address of every instruction. Words that
    // are not the start of one (the second word of a two word instruction) lead
    // to the "decline" exit.
    output->jumpTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    if(output->jumpTable == nullptr) {
        runtime.release(entry);
        return false;
    }

    const uint8_t *base = reinterpret_cast<const uint8_t*>(entry);
    void *declineAddress = (void*)(base + holder.labelOffsetFromBase(generator.declineFromRegisters));
    // (an instruction that relies on what the registers hold is entered through its rebuild stub:
    //  register_tracking.cpp - otherwise the entry is the instruction's own code)
    for(Int pc = 0; pc < generator.count; pc++) {
        output->jumpTable[pc] = generator.starts[pc]
                ? (void*)(base + holder.labelOffsetFromBase(generator.tableEntries[pc]))
                : declineAddress;
    }
    output->jumpTableSize = (size_t)generator.count;
    output->compiledCode = entry;
    output->directEntry = (void*)(base + holder.labelOffsetFromBase(generator.directEntry));
    output->fallBackEntry = (void*)(base + holder.labelOffsetFromBase(generator.fallBackEntry));    output->callNotFinishedEntry = (void*)(base + holder.labelOffsetFromBase(generator.call_not_finished_label()));
    // (the frame slots each instruction's jump table entry reads back: x64_generator.h, slots_read_at_entry)
    output->entrySlots = (int32_t*)calloc(4 * ((size_t)generator.count + 1), sizeof(int32_t));
    for(Int pc = 0; output->entrySlots != nullptr && pc < generator.count; pc++)
        generator.slots_read_at_entry(pc, output->entrySlots + 4 * pc);
    // (where each direct call of this function returns to: x64_generator.h, returnsHere)
    output->afterCallTable = (void**)calloc((size_t)generator.count + 1, sizeof(void*));
    for(Int pc = 0; output->afterCallTable != nullptr && pc < generator.count; pc++) {
        const Label &returns = generator.returnsHere[(size_t)pc];
        if(returns.isValid() && holder.isLabelBound(returns)) output->afterCallTable[pc] = (void*)(base + holder.labelOffsetFromBase(returns));
    }
    output->codeSize = holder.codeSize();
    output->originalFunction = function;
    output->isCompiled = true;
#ifdef SHARP_DEBUG_VM
    output->instructionCount = (uint32_t) jit_count_listed_instructions(listing.data());
#endif
#ifdef SHARP_DEBUG_VM
    // (the debug VM: where each instruction's own code begins - not its jump table entry, which may be a rebuild stub)
    std::vector<size_t> codeAt((size_t)generator.count, 0);
    for(Int pc = 0; pc < generator.count; pc++) {
        if(generator.starts[pc]) codeAt[(size_t)pc] = holder.labelOffsetFromBase(generator.labels[pc]);
    }
    dump_machine_code(function, base, holder.codeSize(), codeAt);
    write_code_map(function, base, holder.codeSize(), codeAt, generator.starts,
                   (size_t) holder.labelOffsetFromBase(generator.rare_code_label()));
#endif
    return true;
}

#ifdef SHARP_DEBUG_VM
/**
 * THE DEBUG VM, FOR MEASURING: a map of all the machine code, so that a sample of the processor's time
 * (`perf record`) can be given to a Sharp function and to the bytecode instruction it belongs to.
 *
 *      SHARP_JIT_MAP=<file> sharp --debug program
 *
 * writes, for every function as it is compiled,
 *      F <address of its code> <bytes> <offset of its first instruction> <offset of the rare code behind the last> <name>
 *      P <offset> <pc> <the instruction's number (opcode.h)>          one for every instruction
 * and, on Linux, /tmp/perf-<pid>.map - the same functions as `perf report` reads them, so its lists show names.
 * Nothing is written without the variable.
 */
static void write_code_map(sharp_function *function, const uint8_t *base, size_t size, const std::vector<size_t> &codeAt,
                           const std::vector<bool> &starts, size_t rareCode) {
    static const char *path = getenv("SHARP_JIT_MAP");
    if(path == nullptr) return;
    static FILE *map = fopen(path, "w");
    if(map != nullptr) {
        fprintf(map, "F %llx %zu %zx %zx %s\n", (unsigned long long)(uintptr_t) base, size, codeAt.empty() ? (size_t) 0 : codeAt[0],
                rareCode, function->fullName.c_str());
        for(size_t pc = 0; pc < codeAt.size(); pc++) {
            if(starts[pc]) fprintf(map, "P %zx %zu %d\n", codeAt[pc], pc, (int) GET_OP(function->bytecode[pc]));
        }
        fflush(map);
    }
    jit_name_code_for_perf(base, size, function->fullName.c_str());
}

/**
 * One line of /tmp/perf-<pid>.map: "the machine code at `base` is `name`". Both machine-code compilers name their
 * code here (the optimizing one as "optimized <name>"). Only with SHARP_JIT_MAP, and only on Linux.
 */
void jit_name_code_for_perf(const uint8_t *base, size_t size, const char *name) {
#ifdef __linux__
    static const char *wanted = DEBUG_VM_SETTING("SHARP_JIT_MAP");
    if(wanted == nullptr) return;
    static FILE *forPerf = fopen(("/tmp/perf-" + to_string((long) getpid()) + ".map").c_str(), "w");
    if(forPerf != nullptr) {
        fprintf(forPerf, "%llx %zx %s\n", (unsigned long long)(uintptr_t) base, size, name);
        fflush(forPerf);
    }
#endif
}

/**
 * THE DEBUG VM, FOR WORKING ON THE JIT: the machine code of one function, written to files.
 *
 *      SHARP_JIT_DUMP=advance sharp --debug program        every compiled function whose full name has "advance" in it
 *
 * writes, into the current folder, `jit_<n>.bin` (the code, as it is in memory) and `jit_<n>.txt`
 * (the function's name, and for every bytecode instruction where its machine code begins).
 * Read the code with  objdump -D -b binary -m i386:x86-64 jit_<n>.bin
 */
void X64Compiler::dump_machine_code(sharp_function *function, const uint8_t *base, size_t size, const std::vector<size_t> &codeAt) {
    static const char *wanted = getenv("SHARP_JIT_DUMP");
    if(wanted == nullptr || function->fullName.find(wanted) == string::npos) return;
    static int number = 0;
    string stem = "jit_" + to_string(number++);
    if(FILE *code = fopen((stem + ".bin").c_str(), "wb")) {
        fwrite(base, 1, size, code);
        fclose(code);
    }
    // (where each instruction's own code begins - not its jump table entry, which may be a rebuild stub)
    if(FILE *map = fopen((stem + ".txt").c_str(), "w")) {
        fprintf(map, "%s   (%zu bytes)\n", function->fullName.c_str(), size);
        for(size_t pc = 0; pc < codeAt.size(); pc++) {
            if(codeAt[pc] != 0 || pc == 0) fprintf(map, "pc %zu at 0x%zx\n", pc, codeAt[pc]);
        }
        fclose(map);
    }
}
#endif // SHARP_DEBUG_VM

void X64Compiler::releaseCompiledFunction(jit_compiled_function* compiledFunc) {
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
