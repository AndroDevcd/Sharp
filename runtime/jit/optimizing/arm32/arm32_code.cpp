//
// THE 32-BIT ARM CODE OF A FORM, MADE RUNNABLE (code_writer.h; ../machine_code.h): the writer is run, what it wrote is
// put into memory the processor may run, the calls it makes are registered for the walk that writes callers' records
// late, and the first compiler's record of the function is told where the two entries are - from then on its doors
// send every call there (jit/arm/sections/entry.cpp, enter_optimized_code_if_any).
//
// THE DEBUG VM:   SHARP_OPTIMIZE_LOG=1         how many instructions and bytes were written, beside the bytes of the
//                                              first compiler's code for the same function
//                 SHARP_OPTIMIZE_CODE=<text>   print the instructions (as words) of every function whose name has
//                                              <text> in it
//

#include "code_writer.h"
#include "../machine_code.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../arm/arm32/arm32_machine.h"

namespace optimizing {

register_counts machine_registers() {
    register_counts counts;
    counts.whole = arm32::WHOLE_REGISTERS;
    counts.decimal = arm32::DECIMAL_REGISTERS;
    counts.for_references_only = arm32::REFERENCE_ONLY;
    counts.few = true;
    return counts;
}

/**
 * The debug VM: what was written for `function`, in numbers - and in full when asked. This assembler keeps no
 * listing, so "in full" is the instructions themselves, eight words a line: a disassembler reads them
 * (`objdump -D -b binary -marm` on the words written out as a file).
 */
static void say_what_was_written(sharp_function *function, const std::vector<uint32_t> &words, const function_layout &layout) {
    static const bool log = DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr;
    static const char *print = DEBUG_VM_SETTING("SHARP_OPTIMIZE_CODE");

    if(log) {
        int in_registers = 0, in_memory = 0;
        for(const location &at : layout.locations) {
            if(at.is_register()) in_registers++;
            else if(at.where == location::MACHINE_FRAME) in_memory++;
        }
        fprintf(stderr, "optimize: %s: %zu instructions, %zu bytes (the first compiler: %zu bytes); %d values in registers, %d in the machine frame\n",
                function->fullName.c_str(), words.size(), words.size() * 4, function->jfunc->codeSize, in_registers, in_memory);
    }
    if(print != nullptr && function->fullName.find(print) != std::string::npos) {
        fprintf(stderr, "---- the code of %s: %zu words", function->fullName.c_str(), words.size());
        for(size_t i = 0; i < words.size(); i++) fprintf(stderr, "%s%08x", i % 8 == 0 ? "\n" : " ", (unsigned) words[i]);
        fprintf(stderr, "\n---- end of the code\n");
    }
}

bool write_machine_code(const function_form &form, const function_layout &layout) {
    sharp_function *function = form.function;
    // (this code makes its calls and keeps its frame the way the first compiler's does when it writes what runs and
    //  who called late: without that - the debug VM's SHARP_ARM_LAZY_STATE=0 - there is no optimized code)
    if(!armjit::arm32_state_is_lazy() || function->jfunc->fallBackEntry == nullptr || function->jfunc->bodyFrameBytes == 0) return false;

    arm32::assembler assembler;
    arm32::code_writer writer(assembler, form, layout, function->jfunc);
    if(!writer.write()) {
        if(DEBUG_VM_SETTING("SHARP_OPTIMIZE_LOG") != nullptr)
            fprintf(stderr, "optimize: %s: no code - %s is not written yet\n", function->fullName.c_str(), name_of(writer.not_written));
        return false;
    }

    // (code that is installed is never given back: compiled code lives as long as the program, as the first compiler's does)
    const uint8_t *base = static_cast<const uint8_t*>(assembler.install());
    if(base == nullptr) return false;
    say_what_was_written(function, assembler.words, layout);

    // every call this code makes, by the address its callee returns to - before the code can run
    for(const arm32::code_writer::call_site &site : writer.call_sites)
        armjit::arm32_register_call_site((uintptr_t) (base + 4 * site.behind), const_cast<sharp_function*>(site.function),
                                         (uintptr_t) (site.function->bytecode + site.pc), writer.frame_bytes(),
                                         function, site.first_slot, site.built_in_callers);

    // (the door entry first: once the direct entry is there, compiled callers arrive)
    function->jfunc->optimizedDoorEntry = (void*) (base + assembler.label_offset(writer.door_entry));
    function->jfunc->optimizedEntry = (void*) (base + assembler.label_offset(writer.direct_entry));
    return true;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
