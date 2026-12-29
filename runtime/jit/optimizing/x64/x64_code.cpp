//
// THE x86-64 CODE OF A FORM, MADE RUNNABLE (code_writer.h): the writer is run, what it wrote is put into memory the
// processor may run, and the first compiler's record of the function is told where the two entries are - from then
// on its doors send every call there (jit/x64/sections/entry.cpp, enter_optimized_code_if_any).
//
// THE DEBUG VM:   SHARP_OPTIMIZE_LOG=1         how many instructions and bytes were written, beside the bytes of the
//                                              first compiler's code for the same function
//                 SHARP_OPTIMIZE_CODE=<text>   print the instructions of every function whose name has <text> in it
//

#include "code_writer.h"
#include "../machine_code.h"

#ifdef SHARP_OPTIMIZING_X64

using namespace asmjit;

namespace optimizing {

register_counts machine_registers() {
    register_counts counts;
    counts.whole = x64::WHOLE_REGISTERS;
    counts.decimal = x64::DECIMAL_REGISTERS;
    return counts;
}

/** the debug VM: what was written for `function`, in numbers - and in full when asked */
static void say_what_was_written(sharp_function *function, const StringLogger &listing, size_t bytes, const function_layout &layout) {
    static const bool log = DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr;
    static const char *print = DEBUG_VM_SETTING("SHARP_OPTIMIZE_CODE");

    if(log) {
        int in_registers = 0, in_memory = 0;
        for(const location &at : layout.locations) {
            if(at.is_register()) in_registers++;
            else if(at.where == location::MACHINE_FRAME) in_memory++;
        }
        fprintf(stderr, "optimize: %s: %d instructions, %zu bytes (the first compiler: %u instructions, %zu bytes); %d values in registers, %d in the machine frame\n",
                function->fullName.c_str(), jit_count_listed_instructions(listing.data()), bytes,
                (unsigned) function->jfunc->instructionCount, function->jfunc->codeSize, in_registers, in_memory);
    }
    if(print != nullptr && function->fullName.find(print) != std::string::npos)
        fprintf(stderr, "---- the code of %s\n%s", function->fullName.c_str(), listing.data());
}

/**
 * THE DEBUG VM, FOR MEASURING: SHARP_OPTIMIZE_MAP=<file> writes, for every function that gets optimized code,
 *      F <address of the code> <bytes> <name>
 *      O <offset> <what is written from there on>         an operation's kind, or a piece behind the blocks
 * so that a sample of the processor's time (`perf record`) can be given to the operation it fell in
 * (build/bench_numbers/diagnostic/opt_cycles.sh) - and the code itself, as it stands in memory, into
 * <file>.<address>.bin, to be read with objdump beside the samples (opt_hot.sh).
 */
#ifdef SHARP_DEBUG_VM
static void write_code_map(sharp_function *function, const uint8_t *base, size_t size,
                           const std::vector<std::pair<size_t, std::string>> &written_at) {
    static const char *path = DEBUG_VM_SETTING("SHARP_OPTIMIZE_MAP");
    if(path == nullptr) return;
    static FILE *map = fopen(path, "w");
    if(map == nullptr) return;
    fprintf(map, "F %llx %zu %s\n", (unsigned long long) (uintptr_t) base, size, function->fullName.c_str());
    for(const auto &one : written_at) fprintf(map, "O %zx %s\n", one.first, one.second.c_str());
    fflush(map);

    char code_path[1024];
    snprintf(code_path, sizeof(code_path), "%s.%llx.bin", path, (unsigned long long) (uintptr_t) base);
    if(FILE *code = fopen(code_path, "wb")) {
        fwrite(base, 1, size, code);
        fclose(code);
    }
}
#endif

bool write_machine_code(const function_form &form, const function_layout &layout) {
    static JitRuntime runtime;      // (never given back: compiled code lives as long as the program, as the first compiler's does)
    sharp_function *function = form.function;

    CodeHolder holder;
    holder.init(runtime.environment(), runtime.cpuFeatures());
    JitErrorHandler errors;
    holder.setErrorHandler(&errors);
    StringLogger listing;
#ifdef SHARP_DEBUG_VM
    holder.setLogger(&listing);
#endif
    x86::Assembler assembler(&holder);

    x64::code_writer writer(assembler, form, layout, function->jfunc);
    if(!writer.write() || errors.failed) {
        if(DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr)
            fprintf(stderr, "optimize: %s: no code - %s is not written yet\n", function->fullName.c_str(), name_of(writer.not_written));
        return false;
    }

    void *code = nullptr;
    if(runtime.add(&code, &holder) != kErrorOk || code == nullptr) return false;
    say_what_was_written(function, listing, holder.codeSize(), layout);

    // (the door entry first: once the direct entry is there, compiled callers arrive)
    const uint8_t *base = static_cast<const uint8_t*>(code);
#ifdef SHARP_DEBUG_VM
    jit_name_code_for_perf(base, holder.codeSize(), ("optimized " + function->fullName).c_str());
    write_code_map(function, base, holder.codeSize(), writer.written_at);
#endif
    function->jfunc->optimizedDoorEntry = (void*) (base + holder.labelOffsetFromBase(writer.door_entry));
    function->jfunc->optimizedEntry = (void*) (base + holder.labelOffsetFromBase(writer.direct_entry));
    return true;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
