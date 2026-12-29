//
// THE ARM64 CODE WRITER: a form and its layout -> machine code for 64-bit ARM (optimizing_compiler.h).
//
// The same job as the x86-64 writer (x64/code_writer.h), file for file and function for function: everything before
// this - the form, the passes, the layout - knows no processor, and what a writer works out without writing an
// instruction is shared (writing/writer_plans.h). Here every operation becomes ARM64 instructions.
//
// THE REGISTERS
//      x19  THREAD         sharp_thread*                               } as the first compiler's code has them
//      x20  TASK           fiber*                                      } (jit/arm/arm64/arm64_machine.cpp): this
//      x21  VM_REGISTERS   the fiber's array of VM registers           } code is entered from that code and goes
//      x22  FRAME          the function's frame in the fiber's stack   } back to it, so these never move
//      x23  STACK_TOP      the first compiler's SP: set only when this code leaves or calls
//      x24  POINTER        the VM's object pointer: set only when a frame state is written
//
//      x25 x26 x27 x28  x1 .. x8  x12 x13 x14 x15      the whole numbers and references     (the layout's
//      d8 .. d15  d16 .. d23                           the decimals                          registers 0, 1, 2 ...)
//          The first four whole and the first eight decimal ones are registers C++ hands back: a value in one of
//          them needs no saving around a call of the runtime. The layout fills the registers in this order.
//
//      x0 x9 x10 x11       free inside one operation: a value that lives in memory is read into one of them, a
//      d0 d1               result that lives in memory is worked out in one
//      x16 x17             this file's own: a large offset, a constant, the address of a jump or a call
//
// THE VM REGISTERS ARE ALL IN THE FIBER'S ARRAY when this code is entered and when it leaves: on ARM none of them
// travels in a processor register (jit/arm/arm_machine.h).
//
// THE MACHINE FRAME (sp, upward)
//      [sp ...]                    a frame of the very shape the first compiler's body has for this function
//                                  (jit/arm/arm64/arm64_machine.h, "THE BODY'S FRAME"): x29 and x30, its three
//                                  slots, "the fiber's state is right", the call's index - `body_bytes` long
//      [sp + body_bytes + 8 * n]   place n of the layout: the values that got no register, and the registers that
//                                  wait while a callee runs
//  So the walk that writes the callers' records late reads this frame like any other, and when this code falls back
//  it moves those first bytes up over its own part and is left with the first compiler's frame.
//
// HOW THIS CODE IS ENTERED AND LEFT
//      entered     from the first compiler's two doors (jit/arm/sections/entry.cpp, enter_optimized_code_if_any),
//                  with everything as a door finds it                                  write_entries
//      returns     as a function of the first compiler returns to compiled code: the result in frame slot 0,
//                  0 in x0. Called by C++, it falls back at the RET and lets that code leave  write_return
//      falls back  writes the fiber's stack and the register array from a frame state and goes on in the first
//                  compiler's code, at that instruction                                write_fall_back
//
// THE FILES (as in x64/)
//      code_writer.cpp         write(): the entries, the blocks, what is written behind them
//      write_moves.cpp         a value into a register, a result into its place, many moves at once
//      write_numbers.cpp       whole numbers and decimals
//      write_objects.cpp       fields, elements, guards
//      write_flow.cpp          jumps, branches, the ways between blocks, safe points
//      write_frame.cpp         entering, returning, falling back
//      write_calls.cpp         calling another Sharp function
//      write_runtime.cpp       what asks a C++ function of the runtime
//      write_allocation.cpp    new objects
//      write_types.cpp         what class an object is of; strings; the C library's math functions
//

#ifndef SHARP_OPTIMIZING_ARM64_CODE_WRITER_H
#define SHARP_OPTIMIZING_ARM64_CODE_WRITER_H

#include "../form/form.h"
#include "../layout/layout.h"
#include "../writing/writer_plans.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../asmjit/src/asmjit/a64.h"

namespace optimizing {
namespace arm64 {

typedef asmjit::a64::Gp whole_register;
typedef asmjit::a64::Vec decimal_register;

const whole_register THREAD = asmjit::a64::x19;
const whole_register TASK = asmjit::a64::x20;
const whole_register VM_REGISTERS = asmjit::a64::x21;
const whole_register FRAME = asmjit::a64::x22;
const whole_register STACK_TOP = asmjit::a64::x23;
const whole_register POINTER = asmjit::a64::x24;

// free inside one operation
const whole_register x0 = asmjit::a64::x0, x9 = asmjit::a64::x9, x10 = asmjit::a64::x10, x11 = asmjit::a64::x11;
const decimal_register d0 = asmjit::a64::d0, d1 = asmjit::a64::d1;
// this file's own
const whole_register x16 = asmjit::a64::x16, x17 = asmjit::a64::x17;
const whole_register sp = asmjit::a64::sp, xzr = asmjit::a64::xzr, wzr = asmjit::a64::wzr;

// what the layout's register numbers stand for (the ones C++ hands back first)
const int WHOLE_REGISTERS = 16, WHOLE_KEPT_BY_CPP = 4;
const whole_register WHOLE_REGISTER[WHOLE_REGISTERS] = {
    asmjit::a64::x25, asmjit::a64::x26, asmjit::a64::x27, asmjit::a64::x28,
    asmjit::a64::x1, asmjit::a64::x2, asmjit::a64::x3, asmjit::a64::x4, asmjit::a64::x5, asmjit::a64::x6,
    asmjit::a64::x7, asmjit::a64::x8, asmjit::a64::x12, asmjit::a64::x13, asmjit::a64::x14, asmjit::a64::x15
};
const int DECIMAL_REGISTERS = 16, DECIMAL_KEPT_BY_CPP = 8;      // d8 .. d15, then d16 .. d23
inline decimal_register decimal_register_of(int n) { return asmjit::a64::d((uint32_t) (8 + n)); }

// how often a function's optimized code may fall back before it is given up (write_frame.cpp, count_a_fall_back)
const int TOO_MANY_FALL_BACKS = 200;

class code_writer : private writer_plans {
public:
    code_writer(asmjit::a64::Assembler &a, const function_form &form, const function_layout &layout,
                jit_compiled_function *first_compilers);

    /** false: the form holds an operation this writer does not write yet (not_written says which) */
    bool write();

    asmjit::Label direct_entry, door_entry;
    operation_kind not_written = JUMP;
    /**
     * A call of another Sharp function this code makes: where the callee returns to, and which instruction it was -
     * of which function: the outermost one, or a callee that was built in (then: where its frame starts in the
     * outermost one's, and the records of the calls that were never made - writer_plans, built_in_callers_of).
     */
    struct call_site {
        asmjit::Label behind;
        const sharp_function *function;
        Int pc;
        int first_slot = 0;
        std::vector<jit_built_in_caller> built_in_callers;
    };
    std::vector<call_site> call_sites;
    int frame_bytes() const { return body_bytes + own_bytes; }      // the whole machine frame: what a call site is registered with

private:
    asmjit::a64::Assembler &a;
    jit_compiled_function *first_compilers;     // the first compiler's record of the function: where to fall back to
    int body_bytes;                             // the first compiler's body frame for this function
    int own_bytes;                              // the machine frame's part of this code: the layout's places
    int lowered = 0;                            // how far sp is below our frame's start right now (save_layout_registers)

    std::vector<asmjit::Label> block_labels;        // by block
    std::vector<asmjit::Label> fall_back_labels;    // by frame state
    std::vector<asmjit::Label> quiet_fall_back_labels;     // ... the way in that is not counted (write_fall_back)
    std::vector<bool> fall_back_wanted;             // by frame state: some guard jumps there
    asmjit::Label no_room;                          // the fiber's stack is too short for this code: fall back at once
    std::vector<asmjit::Label> call_not_finished;   // by function of the form: a call it made came back with something other than JIT_OK
    bool failed = false;

    /** a way from one block into another that has moves to make and could not make them in line (write_flow.cpp) */
    struct way_with_moves {
        asmjit::Label label;
        block_id from, to;
    };
    std::vector<way_with_moves> ways;

    /** what a SAFE_POINT does when the signal word is not 0, written behind the blocks (write_flow.cpp) */
    struct signal_look {
        asmjit::Label label, back;
        int state;
    };
    std::vector<signal_look> signal_looks;

    // ---- code_writer.cpp
    void write_block(block_id which);
    void write_operation(value_id id);
    void cannot_write(operation_kind kind);

    // ---- write_moves.cpp: where values are
    void constant(const whole_register &to, uint64_t value);
    asmjit::a64::Mem memory(const whole_register &base, int64_t offset, int bytes);
    asmjit::a64::Mem memory_of(const location &at);
    asmjit::a64::Mem frame_place(int offset, int bytes = 8);
    whole_register whole_in(value_id id, whole_register scratch);
    decimal_register decimal_in(value_id id, decimal_register scratch);
    whole_register whole_result(value_id id, whole_register scratch);
    decimal_register decimal_result(value_id id, decimal_register scratch);
    void keep_whole_result(value_id id, whole_register in);
    void keep_decimal_result(value_id id, decimal_register in);
    void set_whole(value_id id, whole_register from);
    bool is_small_number(value_id id, int64_t &number);
    void write_move(const location &to, const location &from, value_id constant_value);
    void write_moves(const std::vector<move> &moves);
    void load_constant(whole_register into, value_id constant_value);

    // ---- write_numbers.cpp
    void write_whole_arithmetic(value_id id);
    void write_shift(value_id id);
    void write_rotate(value_id id);
    void write_division(value_id id);
    void write_negate(value_id id);
    void write_narrow(value_id id);
    void write_compare(value_id id);
    void write_is_zero(value_id id);
    void write_decimal_arithmetic(value_id id);
    void write_decimal_negate(value_id id);
    void write_decimal_compare(value_id id);
    void write_conversion(value_id id);
    void write_decimal_to_whole(value_id id);
    void compare_whole(value_id left, value_id right);

    // ---- write_objects.cpp
    void write_read_field(value_id id);
    void write_write_field(value_id id);
    void write_read_reference_field(value_id id);
    void write_length_of(value_id id);
    void write_read_element(value_id id);
    void write_write_element(value_id id);
    void write_read_reference_element(value_id id);
    void write_statics_of(value_id id);
    void write_guard(value_id id);
    void read_narrow(whole_register result, const asmjit::a64::Mem &from, int bits, bool with_sign);
    void store_narrow(const asmjit::a64::Mem &to, whole_register from, int bits);
    asmjit::a64::Mem element_of(value_id array, value_id index, int bytes);
    asmjit::Label fall_back_at(int state, bool counted = true);
    void fall_back_now_and_then(int state);

    // ---- write_flow.cpp
    void write_fiber_value(value_id id);
    void write_jump(value_id id);
    void write_branch(value_id id);
    void write_switch(value_id id);
    void write_ways_with_moves();
    void write_safe_point(value_id id);
    void write_signal_looks();
    void jump_if(value_id value, bool when, const asmjit::Label &to);
    asmjit::Label label_of_way(block_id from, block_id to);
    void go_to(block_id from, block_id to, block_id next_in_line);

    // ---- write_frame.cpp
    void write_entries();
    void write_return(value_id id);
    void write_state_to_memory(const frame_state &state);
    void write_fall_backs();
    void write_fall_back(int state);
    void set_pointer(const place &at);
    void take_own_part_off();
    void leave_to_first_compilers_code(int of_function, Int pc, int top);
    void count_a_fall_back();

    // ---- write_runtime.cpp
    /** what a write barrier tells the collector when it has to: `owner` now holds a young object, at `byte` (+ 8 * index) */
    struct told_collector {
        asmjit::Label label, back;
        value_id owner = NO_ID;
        int64_t byte = 0;
        value_id index = NO_ID;
    };
    std::vector<told_collector> collector_calls;
    std::vector<bool> saved_now;        // by saved register: the save that is open right now saved it

    void save_layout_registers(value_id around = NO_ID);
    void restore_layout_registers();
    void saved_whole(whole_register into, value_id id);
    void call_cpp(void *function);
    void make_fiber_right(const frame_state &state);
    void let_the_vm_look(int state_index, const asmjit::Label &back);
    void write_barrier(whole_register owner, whole_register value, const told_collector &what);
    void write_write_reference_field(value_id id);
    void write_write_reference_element(value_id id);
    void write_collector_calls();
    void write_class_of(value_id id);

    // ---- write_types.cpp
    void jump_unless_has_class(whole_register header, whole_register scratch, const asmjit::Label &none);
    void write_class_guard(value_id id);
    void write_number_array_guard(value_id id);
    void write_is_of_type(value_id id);
    void write_decimal_math(value_id id);
    void write_text_same(value_id id);
    void write_text_hash(value_id id);
    void ask_runtime_about_text(void *function, value_id id);

    // ---- write_allocation.cpp
    /** an object the code could not make itself: the runtime is asked, behind the blocks */
    struct runtime_made_object {
        asmjit::Label label, back;
        value_id id;
    };
    std::vector<runtime_made_object> runtime_made_objects;

    void write_new_object(value_id id);
    void take_free_block(int64_t list, const asmjit::Label &none_left);
    void make_array_here(value_id length, int element_bytes, uint64_t header, const asmjit::Label &runtime);
    void make_object_here(const struct sharp_class *made_of, const asmjit::Label &none_left);
    void ask_runtime_for_object(value_id id);
    void write_runtime_made_objects();

    // ---- write_calls.cpp
    void write_call(value_id id);
    void write_call_of(value_id id, const sharp_function *callee);
    void keep_registers_across_call(value_id id, bool back);
    void can_call_from_here(const sharp_function *callee, int top, int place, const asmjit::Label &fall_back);
    void write_room_guard(value_id id);
    void write_own_callers_record();
    void write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot);
    void write_built_in_callers_records(int of_function);
    void make_machine_frames_of_built_in(int of_function);
    asmjit::Label call_not_finished_in(int of_function);
    void write_calls_not_finished();
};

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
#endif //SHARP_OPTIMIZING_ARM64_CODE_WRITER_H
