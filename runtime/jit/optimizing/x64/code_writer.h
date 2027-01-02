//
// THE x86-64 CODE WRITER: a form and its layout -> machine code (optimizing_compiler.h).
//
// Everything before this - the form, the passes, the layout - knows no processor. Here every operation becomes
// x86-64 instructions, with each value in the place the layout gave it.
//
// THE REGISTERS
//      r12  THREAD         sharp_thread*                               } as the first compiler's code has them
//      r13  TASK           fiber*                                      } (jit/x64/x64_generator.h): this code is
//      r14  VM_REGISTERS   the fiber's array of VM registers           } entered from that code and goes back
//      r15  FRAME          the function's frame in the fiber's stack   } to it, so these four never move
//
//      rsi rdi r8 r9 r10 r11 rbx rbp   the whole numbers and references of the function    (the layout's
//      xmm2 .. xmm11                   its decimals                                         registers 0, 1, 2 ...)
//
//      THE VM'S OBJECT POINTER (rbp in the first compiler's code) has no register here: where a frame state says
//      it points is worked out when the state is written, kept in a place of the machine frame (pointer_place),
//      and put into rbp when this code leaves or calls.
//
//      rax rdx rcx         free inside one operation: a value that lives in memory is read into one of them,
//      xmm0 xmm1           a result that lives in memory is worked out in one. Division and shifts need rax, rdx
//                          and rcx anyway.
//
// THE MACHINE FRAME (rsp, downward)
//      [rsp + 8 * n]               place n of the layout: the values that got no register
//      [rsp + 8 * the places]      the VM's object pointer (pointer_place)
//      [rsp + own_bytes ...]       the 24 bytes the first compiler's code keeps for every call (FRAME_INDEX ...),
//                                  filled as that code fills them - so when this code falls back it only takes its
//                                  own part off, and what is left is the first compiler's frame
//      [rsp + own_bytes + 24]      where the caller goes on
//
// HOW THIS CODE IS ENTERED AND LEFT
//      entered     from the first compiler's two doors (jit/x64/sections/entry.cpp, enter_optimized_code_if_any),
//                  with everything as a door finds it                                  write_entries
//      returns     as a function of the first compiler returns: the result in frame slot 0, the VM registers
//                  ebx and cmt in rsi and rdi, 0 in eax                                write_return
//      falls back  writes the fiber's stack and the register array from a frame state and goes on in the first
//                  compiler's code, at that instruction                                write_fall_back
//
// THE FILES
//      code_writer.cpp         write(): the entries, the blocks, what is written behind them
//      write_moves.cpp         a value into a register, a result into its place, many moves at once
//      write_numbers.cpp       whole numbers and decimals
//      write_objects.cpp       fields, elements, guards
//      write_flow.cpp          jumps, branches, the ways between blocks
//      write_frame.cpp         entering, returning, falling back
//      write_calls.cpp         calling another Sharp function
//      write_runtime.cpp       what asks a C++ function of the runtime, the rare way
//      write_allocation.cpp    new objects
//      write_types.cpp         what class an object is of; the C library's math functions
//

#ifndef SHARP_OPTIMIZING_X64_CODE_WRITER_H
#define SHARP_OPTIMIZING_X64_CODE_WRITER_H

#include "../form/form.h"
#include "../layout/layout.h"
#include "../writing/writer_plans.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../asmjit/src/asmjit/x86.h"

namespace optimizing {
namespace x64 {

typedef asmjit::x86::Gp whole_register;
typedef asmjit::x86::Xmm decimal_register;

const whole_register THREAD = asmjit::x86::r12;
const whole_register TASK = asmjit::x86::r13;
const whole_register VM_REGISTERS = asmjit::x86::r14;
const whole_register FRAME = asmjit::x86::r15;
const whole_register POINTER = asmjit::x86::rbp;
const whole_register STACK_TOP = asmjit::x86::rbx;      // (the first compiler's SP: only when this code leaves)

const whole_register rax = asmjit::x86::rax, rdx = asmjit::x86::rdx, rcx = asmjit::x86::rcx;
const decimal_register xmm0 = asmjit::x86::xmm0, xmm1 = asmjit::x86::xmm1;

// what the layout's register numbers stand for
// (the first six are the ones C++ may change: write_runtime.cpp saves those around a call of the runtime)
const int WHOLE_REGISTERS = 8;
const whole_register WHOLE_REGISTER[WHOLE_REGISTERS] = {
    asmjit::x86::rsi, asmjit::x86::rdi, asmjit::x86::r8, asmjit::x86::r9, asmjit::x86::r10, asmjit::x86::r11,
    asmjit::x86::rbx, asmjit::x86::rbp
};
const int DECIMAL_REGISTERS = 10;       // xmm2 .. xmm11
// (the VM registers ebx and cmt travel between functions in rsi and rdi: the layout's whole registers 0 and 1)
const int EBX_TRAVELS_IN = 0, CMT_TRAVELS_IN = 1;
// where C++ takes its first two whole-number arguments
#ifdef _WIN32
const whole_register FIRST_ARGUMENT = asmjit::x86::rcx, SECOND_ARGUMENT = asmjit::x86::rdx;
#else
const whole_register FIRST_ARGUMENT = asmjit::x86::rdi, SECOND_ARGUMENT = asmjit::x86::rsi;
#endif
// how often a function's optimized code may fall back before it is given up (write_frame.cpp, count_a_fall_back)
const int TOO_MANY_FALL_BACKS = 200;

// (what does not depend on the processor - which moves a way between blocks makes, which registers wait across a
//  call, what a fall back writes - is asked of writer_plans: ../writing/writer_plans.h)
class code_writer : private writer_plans {
public:
    code_writer(asmjit::x86::Assembler &a, const function_form &form, const function_layout &layout,
                jit_compiled_function *first_compilers);

    /** false: the form holds an operation this writer does not write yet (not_written says which) */
    bool write();

    asmjit::Label direct_entry, door_entry;
    // the debug VM's map of the code: at which byte each operation's instructions begin (note_what_comes)
    std::vector<std::pair<size_t, std::string>> written_at;
    void note_what_comes(const char *what);
    operation_kind not_written = JUMP;
    int instructions_for_operations = 0;        // (for the debug VM's report)

private:
    asmjit::x86::Assembler &a;
    jit_compiled_function *first_compilers;     // the first compiler's record of the function: where to fall back to
    int own_bytes;                              // the machine frame's part of this code: the layout's places
    asmjit::x86::Mem pointer_place() { return memory_of({ location::MACHINE_FRAME, layout.frame_places }); }

    std::vector<asmjit::Label> block_labels;        // by block
    std::vector<asmjit::Label> fall_back_labels;    // by frame state
    std::vector<asmjit::Label> quiet_fall_back_labels;     // ... the way in that is not counted (write_fall_back)
    std::vector<bool> fall_back_wanted;             // by frame state: some guard jumps there
    asmjit::Label no_room;                          // the fiber's stack is too short for this code: fall back at once
    // by function of the form: a call it made came back with something other than JIT_OK (write_calls.cpp)
    std::vector<asmjit::Label> call_not_finished;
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
    asmjit::x86::Mem memory_of(const location &at);
    bool fits_in_32_bits(value_id id);
    whole_register whole_in(value_id id, whole_register scratch);
    decimal_register decimal_in(value_id id, decimal_register scratch);
    asmjit::Operand whole_operand(value_id id, whole_register scratch);
    whole_register whole_result(value_id id, whole_register scratch);
    decimal_register decimal_result(value_id id, decimal_register scratch);
    void keep_whole_result(value_id id, whole_register in);
    void keep_decimal_result(value_id id, decimal_register in);
    void write_move(const location &to, const location &from, value_id constant);
    void write_moves(const std::vector<move> &moves);
    void load_constant(whole_register into, value_id constant);

    /** 64 bits a decimal register is filled from: they stand behind the code, once for each different number */
    struct kept_constant {
        asmjit::Label label;
        uint64_t bits;
    };
    std::vector<kept_constant> kept_constants;
    uint64_t bits_of_constant(value_id constant);
    void load_decimal_constant(decimal_register into, value_id constant);
    asmjit::x86::Mem place_of_kept(uint64_t bits);
    void write_kept_constants();

    // ---- write_numbers.cpp
    void set_whole(value_id id, whole_register from);
    void write_whole_arithmetic(value_id id);
    void write_shift(value_id id);
    void write_rotate(value_id id);
    static asmjit::Operand low_half_of(const asmjit::Operand &whole);
    void write_division(value_id id);
    void write_negate(value_id id);
    void write_narrow(value_id id);
    void write_compare(value_id id);
    void write_is_zero(value_id id);
    void write_decimal_arithmetic(value_id id);
    void write_decimal_negate(value_id id);
    void write_decimal_compare(value_id id);
    void write_conversion(value_id id);
    void compare_whole(value_id left, value_id right);
    asmjit::x86::CondCode compare_decimals(condition how, value_id left, value_id right);
    void decimal_compare_into(whole_register result, condition how, value_id left, value_id right);

    // ---- write_objects.cpp
    void write_read_field(value_id id);
    void write_write_field(value_id id);
    void write_read_reference_field(value_id id);
    void write_length_of(value_id id);
    void write_read_element(value_id id);
    void write_write_element(value_id id);
    void write_atomic_step(value_id id);
    void write_read_reference_element(value_id id);
    void write_statics_of(value_id id);
    void write_guard(value_id id);
    void store_narrow(asmjit::x86::Mem to, value_id value, int bits, whole_register scratch);
    void read_decimal(value_id id, asmjit::x86::Mem from);
    asmjit::x86::Mem element_of(value_id array, value_id index, int bytes, whole_register index_scratch, whole_register array_scratch);
    asmjit::Label fall_back_at(int state, bool counted = true);
    void fall_back_now_and_then(int state);
    void write_number_array_guard(value_id id);

    // ---- write_flow.cpp
    void write_fiber_value(value_id id);
    void write_jump(value_id id);
    void write_branch(value_id id);
    void write_switch(value_id id);
    void write_text_same(value_id id);
    void write_text_hash(value_id id);
    void ask_runtime_about_text(void *function, value_id id);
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

    // ---- write_runtime.cpp
    /** what a write barrier tells the collector when it has to: `owner` now holds a young object, at `byte` (+ 8 * index) */
    struct told_collector {
        asmjit::Label label, back;
        value_id owner = NO_ID;
        int64_t byte = 0;
        value_id index = NO_ID;
    };
    std::vector<told_collector> collector_calls;

    int lowered = 0;                    // how far rsp is below our frame's start right now (save_layout_registers)
    void save_layout_registers(value_id around = NO_ID);
    void restore_layout_registers();
    std::vector<bool> saved_now;        // by saved register: the save that is open right now saved it
    void make_fiber_right(const frame_state &state);
    void let_the_vm_look(int state_index, const asmjit::Label &back);
    asmjit::x86::Mem first_compilers_frame(int field, uint32_t bytes = 8);
    template<typename F> void call_runtime_keeping_registers(void *function, F set_arguments, value_id around = NO_ID);
    void saved_whole(whole_register into, value_id id);
    void write_barrier(whole_register owner, whole_register value, const told_collector &what);
    void write_write_reference_field(value_id id);
    void write_write_reference_element(value_id id);
    void write_collector_calls();
    void write_decimal_to_whole(value_id id);
    void write_class_of(value_id id);

    // ---- write_types.cpp
    void jump_unless_has_class(whole_register header, whole_register scratch, const asmjit::Label &none);
    void write_class_guard(value_id id);
    void write_is_of_type(value_id id);
    void write_decimal_math(value_id id);

    // ---- write_allocation.cpp
    /** an object the code could not make itself: the runtime is asked, behind the blocks */
    struct runtime_made_object {
        asmjit::Label label, back;
        value_id id;
    };
    std::vector<runtime_made_object> runtime_made_objects;

    void write_new_object(value_id id);
    void make_array_here(value_id length, int element_bytes, uint64_t header, const asmjit::Label &runtime);
    void make_object_here(const struct sharp_class *made_of, const asmjit::Label &none_left);
    void ask_runtime_for_object(value_id id);
    void write_runtime_made_objects();

    // ---- write_calls.cpp
    void write_call(value_id id);
    void write_call_of(value_id id, const sharp_function *callee);
    void keep_registers_across_call(value_id id, bool back);
    void can_call_from_here(const sharp_function *callee, int top, int place, bool record_later, const asmjit::Label &fall_back);
    void write_room_guard(value_id id);
    void write_own_callers_record();
    void write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot);
    void write_built_in_callers_records(int of_function);
    void make_machine_frames_of_built_in(int of_function);
    asmjit::Label call_not_finished_in(int of_function);
    void call_direct_door(const sharp_function *callee);
    void write_calls_not_finished();
    void write_fall_backs();
    void write_fall_back(int state);
    void set_pointer(const place &at);
    void leave_to_first_compilers_code(int of_function, Int pc, int top);
    void count_a_fall_back();
};

/**
 *      save the layout's registers;  result = function(...);  put them back        (rax / xmm0, the result, is left)
 * For a C++ function that runs no Sharp code, does not collect and does not throw (write_runtime.cpp).
 * `set_arguments` is run between the saving and the call: it puts the arguments where C++ takes them, reading a
 * value with saved_whole() - the layout's registers are being written over.
 * `around`: see save_layout_registers. Only for a call whose arguments are not read with saved_whole().
 */
template<typename F> void code_writer::call_runtime_keeping_registers(void *function, F set_arguments, value_id around) {
    save_layout_registers(around);
    set_arguments();
    a.mov(rax, (uint64_t) function);
    a.call(rax);
    restore_layout_registers();
}

} // namespace x64

// (what the optimizing compiler asks of this folder: ../machine_code.h - machine_registers, write_machine_code)

} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
#endif //SHARP_OPTIMIZING_X64_CODE_WRITER_H
