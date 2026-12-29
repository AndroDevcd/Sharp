//
// THE ARM JIT, PART 2 OF 2: THE GENERATOR - what a compiled function does, for both ARM processors.
//
// The same map as the x86-64 JIT (jit/x64/x64_generator.h), folder for folder:
//
//      arm_compiler.h / .cpp       the JitCompiler the VM talks to: drives a generator, installs
//                                  the result (the jump table)
//      arm_generator.h / .cpp      this class: the instruction being compiled and the building
//                                  blocks every instruction uses
//      arm_machine.h               the operations all of this is written in
//      arm64/  arm32/              those operations as machine code, per processor
//
//      sections/                   the parts every compiled function has ONCE
//          entry.cpp                   the C++ door, the body's two doors
//          dispatch.cpp                the resume check and the jump through the jump table
//          exception.cpp               "an exception is pending": find the handler or leave
//          exits.cpp                   context switch / kill exits and the way out
//          slow_paths.cpp              rare code kept out of line
//
//      opcode/                     one file per KIND of instruction - the same kinds, the same
//                                  file names and the same cases as jit/x64/opcode
//
// WHAT IS THE SAME AS ON x86-64: the six reserved registers (thread, task, regs, fp, sp, ptr), the
// fiber's stack and frames, the jump table with an address for every instruction, the return codes,
// the runtime helpers (jit/jit_runtime.h) - a compiled function looks the same to the rest of the VM.
//
// Calls from compiled code to compiled code are direct, as on x86-64 (opcode/direct_calls.cpp).
//
// WHAT IS NOT: the VM registers stay in the fiber's register array (arm_machine.h says why; the
// 64-bit machine keeps copies of them in CPU registers underneath). The local numbers a function
// uses most are kept in CPU registers as far as the machine has them (pick_local_homes).
//
// Each case in opcode/ shows the interpreter's statement it stands for; when the interpreter's
// handler changes (virtual_machine.cpp, main_vm_loop), the case here and the one in jit/x64 change.
//
#pragma once

#include "arm_machine.h"
#include "../jit_compiler.h"
#include "../jit_runtime.h"
#include "../../virtual_machine.h"
#include "../../multitasking/thread/sharp_thread.h"
#include "../../multitasking/fiber/fiber.h"
#include "../../memory/vm_stack.h"
#include "../../memory/garbage_collector.h"
#include "../../opcode/opcode.h"
#include "../../opcode/opcode_macros.h"
#include "../../types/sharp_class.h"
#include "../../multitasking/thread_state.h"
#include "../../types/vm_register.h"
#include <vector>

// Direct calls do prepare_method()'s work in machine code. Builds where prepare_method() checks
// more than that keep every call on the slow way through the runtime (as jit/x64 does).
#if !defined(SAFE_EXECUTION) && !defined(SHARP_TYPE_CHECK)
#define SHARP_ARM_JIT_DIRECT_CALLS
#endif

namespace armjit {

/** what an emit_<kind>() function says about the current instruction */
enum emit_result { emitted, not_mine, cannot_compile };

/** rare code that is placed after the function (sections/slow_paths.cpp) */
enum slow_kind { slow_grow, slow_null, slow_bounds, slow_safepoint, slow_barrier,
                 slow_call, slow_virtual_call, slow_found_call, slow_function_value_call,
                 slow_resume };     // a direct call came back with a signal pending: the fiber's state written, then the resume check

struct slow_path_request {
    slow_kind kind;
    int entry;          // jumped to from the fast path
    int back;           // slow_grow, slow_barrier: where the fast path continues (-1: nowhere)
    Int pc;             // the instruction (slow_safepoint: the jump's target)
    void *data;         // slow_virtual_call: the place's cache
    Int objectSlot;     // slow_null, slow_bounds of a slot form: the frame slot whose object it was (-1: none)
    Int indexSlot;      // slow_bounds: the frame slot the index is read from (-1: it is in V1 already)
};

/** how many words an instruction takes (1 or 2): opcode/opcode.h keeps the list */
int instruction_length(int op);

/** does a direct call of `callee` write its record at once? (opcode/direct_calls.cpp: for the optimizing compiler's code) */
bool arm_call_writes_record(const sharp_function *callee);

/** the 64 bits of a decimal */
int64_t bits_of(double value);

class ArmGenerator {
public:
    // survey: this pass is only to LOOK (its code is thrown away - arm_compiler.cpp writes a function twice where the
    // machine learns from a first pass): nothing that outlives the pass is made (a call site's cache)
    ArmGenerator(ArmMachine &machine, sharp_function *fn, jit_compiled_function *record, bool survey = false);

    /** the whole function; false = it cannot be compiled (see blockedBy) */
    bool generate();

    // ---- results, read by the compiler
    std::vector<int> labels;            // the machine code of each instruction, by pc
    std::vector<bool> starts;           // is this word the start of an instruction?
    int decline = -1;                   // "this pc is not an instruction" exit
    int directEntry = -1;               // the direct door: what other compiled code calls
    // for the optimizing compiler's code (jit/optimizing): where it goes on in this code when it falls back, and
    // when a function it called did not come back with JIT_OK (sections/dispatch.cpp)
    int fallBackEntry = -1;
    int callNotFinished = -1;           // after a direct call that did not return JIT_OK (sections/dispatch.cpp)
    Int count;                          // number of bytecode words
    int blockedBy = -1;                 // the opcode that could not be compiled
    // An instruction's own code calls C++ (a slow path does not count: it is the rare way), or calls a function whose
    // record it writes: the record of this function's caller is then read on every call, and callers compiled after
    // this write it at their calls (jit_compiled_function::leavesRegisterMode; opcode/direct_calls.cpp). Known after
    // generate() - a pass that only looked hands it to the one that follows as selfLeaves, for a function's calls of itself.
    bool leavesRegisterMode = false;
    bool selfLeaves = false;

private:
    ArmMachine &m;
    sharp_function *function;
    jit_compiled_function *record;
    uint32_t *code;
    bool survey;
    // the machine writes task->current / rom / fp itself, when somebody looks (arm_machine.h, keeps_fiber_state): a
    // direct call then writes none of them, nor task->pc and task->sp (opcode/direct_calls.cpp)
    bool lazyState = false;
    // ... and how deep the call is and the records of the callers (arm_machine.h, keeps_call_depth): a direct call
    // then writes no record and counts nothing, RET counts nothing down
    bool lazyDepth = false;

    // ---- the instruction being compiled (set by decode())
    Int pc = 0;
    int op = 0;
    Int single = 0;
    Int dual1 = 0, dual2 = 0;
    Int triple1 = 0, triple2 = 0, triple3 = 0;
    Int fieldOffset = 0;                        // GETF / PUTF / GETF_S / PUTF_S: the field's byte offset
    int fieldKind = 7;                          // ... and its kind (field_kind, memory/sharp_object.h)
    int32_t raw = 0;
    Int next = 0;

    std::vector<slow_path_request> slowPaths;

    // ---- labels of the sections
    int doorEntry = -1, resumeEntry = -1, resumeCheck = -1, dispatch = -1, exception = -1;
    int exitSwitch = -1, exitKill = -1, leave = -1;

    void decode();
    bool emit_instruction();
    void pick_local_homes();

    // ---- WHAT THE LAST INSTRUCTIONS ALREADY TESTED (arm_generator.cpp, "A TEST IS NOT MADE TWICE")
    bool remembering = false;                   // this function: nothing in it writes a local behind the generator's back
    bool usesWhatIsKnown = false;               // the instruction being written is the one in line: it may leave out what is known
    std::vector<Int> knownObjects;              // the slots whose object is known not to be null
    std::vector<std::pair<Int, Int>> knownElements;     // (array slot, index slot): the index is known to be inside the array
    std::vector<Int> checkedTwins;              // the instructions whose full form is written behind the function (their label is there)
    bool object_is_known(Int slot) const;
    bool element_is_known(Int array, Int index) const;
    bool is_plain_slot_form() const;            // the instruction at pc: one whose every effect on a local remember_after_instruction knows
    void remember_after_instruction();          // what the instruction just written tested, and what it changed
    void forget_number(Int slot);
    void forget_object(Int slot);

    // ---- [PROVEN-ELEMENT] (opcode/opcode.h): the element instructions behind a PROVEN_ELEMENT nop need no null test
    // and no length test - the compiler proved both. SHARP_ARM_UNCHECKED=0 in the environment: every element is tested.
    std::vector<bool> provenElement;            // per pc
    void find_proven_elements();
    bool is_proven_element() const { return (size_t) pc < provenElement.size() && provenElement[(size_t) pc]; }

    // ---- sections/
    void emit_entry();
    void emit_dispatch();
    void emit_exception();
    void emit_exits();
    void emit_slow_paths();

    // ---- opcode/
    emit_result emit_integer_math();
    emit_result emit_decimal_math();
    emit_result emit_stack_and_locals();
    emit_result emit_objects();
    emit_result emit_fields_and_arrays();
    emit_result emit_allocation();
    emit_result emit_casts_and_locks();
    emit_result emit_control_flow();
    emit_result emit_calls();
    emit_result emit_console();
    emit_result emit_slot_forms();                              // opcode/slot_forms.cpp
    void slot_object_or_throw(Int slot, PReg to);               // ptr on the slot; to = its object
    // ... and the index in slot `index` is inside the array. indexInV1: V1 = the index as well (else it is only tested, where it lives)
    void slot_element_or_throw(Int array, Int index, PReg to, bool indexInV1);

    // ---- opcode/direct_calls.cpp: compiled code calls compiled code
    void direct_call(Int address);                              // CALL
    void virtual_call(Int argumentCount);                       // INVOKE_DELEGATE, not static
    void function_value_call(Int argumentCount);                // CALLD
    void direct_return();                                       // RET without an exception
    void call_found_function(Int instructionWords, int slowCall, int afterCall);
    void jump_unless_room_for_a_frame(int slowCall);
    void record_the_way_back(Int lastWord, bool writesRecord);
    int cppCallsBefore = 0;                                     // the machine's count when the instructions began
    void run_the_callee();
    void continue_after_call(Int continueAt, int afterCall);
    void write_fiber_state(Int at);                             // task->sp, fp, current, rom, pc = ours, at this instruction

    // ---- where things are (arm_generator.cpp)
    static int32_t vm_register(Int n) { return (int32_t) (n * 8); }            // offset from REGS
    static int32_t slot_number(Int n) { return (int32_t) (n * 16); }           // (base+n)->var, from FP or SP
    static int32_t slot_object(Int n) { return (int32_t) (n * 16 + 8); }       // (base+n)->obj.o

    // ---- building blocks (arm_generator.cpp)
    void load_register(VReg to, Int n) { m.v_load(to, REGS, vm_register(n)); }
    // V0 = what `sizeof` gives for the object in PA (not null; sizeof_count in virtual_machine.h): the header's
    // length for an array or a string; for an instance or a static object, its class record's instanceFields or
    // staticFields (kinds: instance 0, statics 4, arrays and strings 1 - 3, so bits 28 and 29 of the class word say
    // "an array or a string", bit 30 "a static object"). Uses PB, PC.
    void sizeof_into_v0() {
        int counted = m.label(), statics = m.label(), done = m.label();
        m.p_load_32(PB, PA, OBJECT_CLASS_OFFSET);
        m.p_jump_if_bits(PB, 3u << 28, true, counted);
        m.p_load_32(PC, PA, OBJECT_CLASS_OFFSET);
        m.p_low_bits(PB, 24);                       // the class
        m.p_multiply(PB, (uint32_t) sizeof(sharp_class));
        m.p_constant(PA, (uintptr_t) vm.classes);
        m.p_add_scaled(PA, PA, PB, 0);              // its class record
        m.p_jump_if_bits(PC, 1u << 30, true, statics);
        m.p_load_32(PB, PA, (int32_t) offsetof(sharp_class, instanceFields));
        m.jump(done);
        m.bind(statics);
        m.p_load_32(PB, PA, (int32_t) offsetof(sharp_class, staticFields));
        m.jump(done);
        m.bind(counted);
        m.p_load_32(PB, PA, OBJECT_COUNT_OFFSET);
        m.bind(done);
        m.v_from_pointer(V0, PB);
    }
    // the number field at base+offset of the kind the instruction says (fieldKind): widened coming in, cut going out
    void load_field(VReg to, PReg base, int32_t offset) {
        if(fieldKind == FK_CELL) m.v_load(to, base, offset);
        else m.narrow_load(to, base, offset, field_size(fieldKind), fieldKind == FK_INT8 || fieldKind == FK_INT16 || fieldKind == FK_INT32);
    }
    void store_field(VReg from, PReg base, int32_t offset) {
        if(fieldKind == FK_CELL) m.v_store(from, base, offset);
        else m.narrow_store(from, base, offset, field_size(fieldKind));
    }
    void store_register(Int n, VReg from) { m.v_store(from, REGS, vm_register(n)); }
    void load_decimal(DReg to, Int n) { m.d_load(to, REGS, vm_register(n)); }
    void store_decimal(Int n, DReg from) { m.d_store(from, REGS, vm_register(n)); }
    void save_stack_registers();                    // task->sp = sp; task->ptr = ptr;
    void load_stack_registers();                    // fp = task->fp; sp = task->sp; ptr = task->ptr;
    void set_current_instruction(Int at);           // task->pc = task->rom + at;
    void prepare_runtime_call();                    // set_current_instruction(pc) + save_stack_registers()
    void call_checked(void *function, const std::vector<Arg> &arguments);   // ... and to the exception section if it raised one
    void jump_if_signal(int label);                 // if(thread->signal) goto label
    void jump_if_exception(int label);              // if(thread->signal has the exception bit) goto label
    int request_slow_path(slow_kind kind, Int at, int back = -1);
    void push_stack_slot();                         // ++sp, growing the stack when it is full
    void pop_stack_slot();                          // --sp
    void load_object_or_throw(PReg to);             // to = ptr->o, or nullptr_exception
    void load_object_or_null(PReg to);              // to = ptr ? ptr->o : null
    bool jump_to_instruction(Int target);           // (a loop safe point when backwards)
    bool before_conditional_jump(Int target);       // the safe point of a jump backwards, BEFORE its comparison; false: no such instruction
    void check_after_runtime_call(bool continuesHere);

    // ---- arithmetic on VM registers
    void integer_operation(VOp how, Int left, Int right, Int result);       // result = left op right
    void integer_operation_with_constant(VOp how, Int n, int64_t value);    // regs[n] op= value
    void integer_compare(Int left, Int right, Int out, Cond how);           // out = left ? right
    void local_operation(VOp how, Int local, Int n);                        // (fp+local)->var op= regs[n]
    void local_operation_with_constant(VOp how, Int local, int64_t value);
    void decimal_operation(DOp how, Int left, Int right, Int result);
    void decimal_operation_with_constant(DOp how, Int n, double value);
    void decimal_compare(Int left, Int right, Int out, Cond how);
    void local_decimal_operation(DOp how, Int local, Int n);
    void local_decimal_operation_with_constant(DOp how, Int local, double value);
    // V0 = vm_remainder(V0, V1) / vm_quotient(V0, V1), or the exception section. `divisor`: what V1 holds when the
    // instruction names it (not 0: then nothing is tested), 0 when it is only known as the code runs
    void remainder_into_v0(int64_t divisor = 0);
    void quotient_into_v0(int64_t divisor = 0);
    void divide_into_v0(bool remainder, int64_t divisor);

    // ---- what an object is, read off its header (arm_generator.cpp)
    void jump_unless_has_class(PReg header, PReg scratch, int none);
    void jump_unless_string(PReg object, PReg scratch, int no);
    void class_relation_bit(Int row);               // PA: a class number in, bit 0 = "is or inherits class `row`" out
    bool emit_new_class_inline(Int classAddress, int slow, int done);       // opcode/allocation.cpp
};

} // namespace armjit
