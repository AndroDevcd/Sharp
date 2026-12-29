//
// THE 32-BIT ARM CODE WRITER: a form and its layout -> machine code for 32-bit ARM (optimizing_compiler.h).
//
// The same job as the other writers (x64/code_writer.h, arm64/code_writer.h), file for file: everything before this
// knows no processor, and what a writer works out without writing an instruction is shared (writing/writer_plans.h).
// The instructions are put together by the assembler the first compiler uses here (jit/arm/arm32/arm32_assembler.h).
//
// A WHOLE NUMBER IS TWO REGISTERS HERE, A REFERENCE IS ONE. The VM's numbers are 64 bits wide on every machine; this
// processor's registers are 32. So a whole number lives in a PAIR of registers (its low half, its high half) and
// everything that is done to one is done in two steps - add, then add with what was carried. A reference is an
// address, 32 bits: one register, the low one of a pair or a register that holds references only (layout.h,
// register_counts::for_references_only). A decimal has a register of the floating point unit to itself.
//
// THE REGISTERS
//      r5   FRAME          the function's frame in the fiber's stack, as the first compiler's code has it
//                          (jit/arm/arm32/arm32_machine.cpp)
//
//      r4:r6  r7:r9  r8:r10    the whole numbers and references        (the layout's whole registers 0, 1, 2)
//      r11                     references only                         (the layout's whole register 3)
//      d8 .. d15               the decimals                            (the layout's decimal registers 0 .. 7)
//          C++ hands every one of these back: nothing is saved around a call of the runtime.
//          The first compiler keeps the VM's register array in r4, its stack top in r6, the object pointer in r7
//          and the fiber in r8. This code needs none of them at hand while it runs - a loop asks for none - and a
//          processor with seven registers to give has none to spare: the array, the pointer and the fiber wait in
//          the machine frame (registers_place, pointer_place, task_place), and all four registers are put back
//          wherever this code leaves, calls or returns.
//
//      r0:r1 (A)  r2:r3 (B)    free inside one operation: a value that lives in memory is read into one of them, a
//      d0 d1                   result that lives in memory is worked out in one. Where C++ takes and gives things.
//      r12 (TEMP)              this file's own: a constant, half a value on its way from memory to memory
//      lr (ADDRESS)            this file's own: the address of a place too far for an instruction to reach, the
//                              VM's register array when a VM register is read or written
//      d7                      a whole 8 bytes on their way from memory to memory
//  The thread is not in a register: it is in the machine frame, where a body of the first compiler keeps it.
//
// THE MACHINE FRAME (sp, upward; sp does not move while this code runs)
//      [sp ...]                    32 bytes of the very shape the first compiler's body has (jit/arm/arm32/
//                                  arm32_machine.h, "THE BODY'S FRAME"): its three slots, the thread, "the fiber's
//                                  state is right", the call's index, where to return to
//      [sp + 32 + 8 * n]           place n of the layout: the values that got no register, and the registers that
//                                  wait while a callee runs; behind them registers_place, pointer_place, task_place
//  So the walk that writes the callers' records late reads this frame like any other, and when this code falls back
//  it moves those 32 bytes up over its own part and is left with the first compiler's frame.
//
// HOW THIS CODE IS ENTERED AND LEFT: as on 64-bit ARM (arm64/code_writer.h) - from the first compiler's two doors,
// back to compiled code by a return, back into the first compiler's code by falling back.
//
// THE FILES (as in x64/ and arm64/)
//      code_writer.cpp         write(): the entries, the blocks, what is written behind them
//      write_moves.cpp         a value into registers, a result into its place, many moves at once
//      write_numbers.cpp       whole numbers and decimals
//      write_objects.cpp       fields, elements, guards
//      write_flow.cpp          jumps, branches, the ways between blocks, safe points
//      write_frame.cpp         entering, returning, falling back
//      write_calls.cpp         calling another Sharp function
//      write_runtime.cpp       what asks a C++ function of the runtime
//      write_allocation.cpp    new objects
//      write_types.cpp         what class an object is of; strings; the C library's math functions
//

#ifndef SHARP_OPTIMIZING_ARM32_CODE_WRITER_H
#define SHARP_OPTIMIZING_ARM32_CODE_WRITER_H

#include "../form/form.h"
#include "../layout/layout.h"
#include "../writing/writer_plans.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../arm/arm32/arm32_assembler.h"

namespace optimizing {
namespace arm32 {

typedef armjit::Arm32Assembler assembler;

/** a whole number in two registers */
struct pair {
    int low, high;
};

const int FRAME = assembler::R5;
// free inside one operation
const pair A = { assembler::R0, assembler::R1 }, B = { assembler::R2, assembler::R3 };
const int D0 = 0, D1 = 1, D2 = 2;
// this file's own
const int TEMP = assembler::R12, ADDRESS = assembler::LR, DECIMAL_ON_ITS_WAY = 7;
// (what the first compiler's code keeps in four of the layout's registers: put back when this code leaves)
const int FIRST_COMPILERS_REGISTERS = assembler::R4, FIRST_COMPILERS_STACK_TOP = assembler::R6, FIRST_COMPILERS_POINTER = assembler::R7,
          FIRST_COMPILERS_TASK = assembler::R8, FIRST_COMPILERS_PC = assembler::R9;

// what the layout's register numbers stand for
const int WHOLE_PAIRS = 3, REFERENCE_ONLY = 1, WHOLE_REGISTERS = WHOLE_PAIRS + REFERENCE_ONLY;
const pair WHOLE_PAIR[WHOLE_PAIRS] = { { assembler::R4, assembler::R6 }, { assembler::R7, assembler::R9 }, { assembler::R8, assembler::R10 } };
const int REFERENCE_REGISTER[REFERENCE_ONLY] = { assembler::R11 };
const int DECIMAL_REGISTERS = 8;        // d8 .. d15
inline int decimal_register_of(int n) { return 8 + n; }

// how often a function's optimized code may fall back before it is given up (write_frame.cpp, count_a_fall_back)
const int TOO_MANY_FALL_BACKS = 200;

class code_writer : private writer_plans {
public:
    code_writer(assembler &a, const function_form &form, const function_layout &layout, jit_compiled_function *first_compilers);

    /** false: the form holds an operation this writer does not write yet (not_written says which) */
    bool write();

    int direct_entry = -1, door_entry = -1;         // labels of the assembler
    operation_kind not_written = JUMP;
    /**
     * A call of another Sharp function this code makes: where the callee returns to (the word behind the call), and
     * which instruction it was - of which function: the outermost one, or a callee that was built in (then: where
     * its frame starts in the outermost one's, and the records of the calls that were never made - writer_plans,
     * built_in_callers_of).
     */
    struct call_site {
        size_t behind;
        const sharp_function *function;
        Int pc;
        int first_slot = 0;
        std::vector<jit_built_in_caller> built_in_callers;
    };
    std::vector<call_site> call_sites;
    int frame_bytes() const { return body_bytes + own_bytes; }      // the whole machine frame: what a call site is registered with

private:
    assembler &a;
    jit_compiled_function *first_compilers;     // the first compiler's record of the function: where to fall back to
    int body_bytes;                             // the first compiler's body frame: 32
    int own_bytes;                              // the machine frame's part of this code: the layout's places, and 16 bytes more

    std::vector<int> block_labels;              // by block
    std::vector<int> fall_back_labels;          // by frame state
    std::vector<int> quiet_fall_back_labels;    // ... the way in that is not counted (write_fall_back)
    std::vector<bool> fall_back_wanted;         // by frame state: some guard jumps there
    int no_room = -1;                           // the fiber's stack is too short for this code: fall back at once
    std::vector<int> call_not_finished;         // by function of the form: a call it made came back with something other than JIT_OK (-1: none)
    bool failed = false;

    /** a way from one block into another that has moves to make and could not make them in line (write_flow.cpp) */
    struct way_with_moves {
        int label;
        block_id from, to;
    };
    std::vector<way_with_moves> ways;

    /** what a SAFE_POINT does when the signal word is not 0, written behind the blocks (write_flow.cpp) */
    struct signal_look {
        int label, back;
        int state;
    };
    std::vector<signal_look> signal_looks;

    // ---- code_writer.cpp
    void write_block(block_id which);
    void write_operation(value_id id);
    void cannot_write(operation_kind kind);

    // ---- write_moves.cpp: memory
    int reach(int base, int32_t &offset, int limit, bool in_words = false);
    void read_word(int into, int base, int32_t offset);
    void write_word(int from, int base, int32_t offset);
    void read_pair(pair into, int base, int32_t offset);
    void write_pair(pair from, int base, int32_t offset);
    void read_decimal(int into, int base, int32_t offset);
    void write_decimal(int from, int base, int32_t offset);
    int base_of(const location &at, int32_t &offset);
    int frame_place(int offset) const { return offset; }               // (sp never moves: a place of the frame's first part is its offset)
    int32_t registers_place() const { return body_bytes + 8 * layout.frame_places; }
    int32_t pointer_place() const { return body_bytes + 8 * layout.frame_places + 4; }
    int32_t task_place() const { return body_bytes + 8 * layout.frame_places + 8; }
    void read_thread(int into);
    void read_task(int into);
    void compare_to(int tested, uint32_t number);
    void mask_to(int to, int from, uint32_t mask);
    void test_bits(int tested, uint32_t bits);
    void shift_right_to(int to, int from, int places);
    // ---- write_moves.cpp: where values are
    static bool is_reference_only(const location &at) { return at.where == location::WHOLE_REGISTER && at.number >= WHOLE_PAIRS; }
    bool is_reference(value_id id) const { return id != NO_ID && form.of(id).gives == REFERENCE; }
    void whole_constant(pair into, uint64_t value);
    void load_constant(pair into, value_id constant_value);
    bool is_small_number(value_id id, uint32_t &encoded);
    pair whole_in(value_id id, pair scratch);
    int low_in(value_id id, int scratch);
    int decimal_in(value_id id, int scratch);
    pair whole_result(value_id id, pair scratch);
    int low_result(value_id id, int scratch);
    int decimal_result(value_id id, int scratch);
    void keep_whole_result(value_id id, pair in);
    void keep_reference_result(value_id id, int in);
    void keep_decimal_result(value_id id, int in);
    void set_whole(value_id id, pair from);
    void set_reference(value_id id, int from);
    void set_to_flag(value_id id, int condition);
    void write_move(const location &to, const location &from, value_id moved);
    void write_moves(const std::vector<move> &moves);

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
    int compare_whole(value_id left, value_id right, condition how);
    int compare_decimals(value_id left, value_id right, condition how);
    int test_zero(value_id id);
    void decimal_operation(operation_kind kind, int to, int left, int right);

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
    void read_narrow(pair result, int base, int32_t offset, int bits, bool with_sign);
    void store_narrow(int base, int32_t offset, pair from, int bits);
    int element_of(value_id array, value_id index, int bytes, int32_t &offset);
    int fall_back_at(int state, bool counted = true);
    void fall_back_now_and_then(int state);

    // ---- write_flow.cpp
    void write_fiber_value(value_id id);
    void write_jump(value_id id);
    void write_branch(value_id id);
    void write_switch(value_id id);
    void write_ways_with_moves();
    void write_safe_point(value_id id);
    void write_signal_looks();
    void jump_if(value_id value, bool when, int to);
    int label_of_way(block_id from, block_id to);
    void go_to(block_id from, block_id to, block_id next_in_line);

    // ---- write_frame.cpp
    void write_entries();
    void write_return(value_id id);
    void write_state_to_memory(const frame_state &state);
    void write_fall_backs();
    void write_fall_back(int state);
    void set_pointer(const place &at);
    void put_first_compilers_registers_back();
    void take_own_part_off();
    void leave_to_first_compilers_code(int of_function, Int pc, int top);
    void count_a_fall_back();

    // ---- write_runtime.cpp
    /** what a write barrier tells the collector when it has to: `owner` now holds a young object, at `byte` (+ 8 * index) */
    struct told_collector {
        int label = -1, back = -1;
        value_id owner = NO_ID;
        int64_t byte = 0;
        value_id index = NO_ID;
    };
    std::vector<told_collector> collector_calls;

    void call_cpp(void *function);
    void jump_if_exception(int to);
    void make_fiber_right(const frame_state &state);
    void let_the_vm_look(int state_index, int back);
    void write_barrier(int owner, int value, const told_collector &what);
    void write_write_reference_field(value_id id);
    void write_write_reference_element(value_id id);
    void write_collector_calls();
    void write_class_of(value_id id);

    // ---- write_types.cpp
    void jump_unless_has_class(int header, int scratch, int none);
    void class_relation_bit(int64_t row, int of_class);
    void jump_unless_string(int header, int no_string);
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
        int label, back;
        value_id id;
    };
    std::vector<runtime_made_object> runtime_made_objects;

    void write_new_object(value_id id);
    void take_free_block(int none_left);
    void make_array_here(value_id length, int element_bytes, uint64_t header, int runtime);
    void make_object_here(const struct sharp_class *made_of, int none_left);
    void ask_runtime_for_object(value_id id);
    void write_runtime_made_objects();

    // ---- write_calls.cpp
    void write_call(value_id id);
    void write_call_of(value_id id, const sharp_function *callee);
    void keep_registers_across_call(value_id id, bool back);
    void can_call_from_here(const sharp_function *callee, int top, int place, int fall_back);
    void write_room_guard(value_id id);
    void write_own_callers_record();
    void write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot);
    void write_built_in_callers_records(int of_function);
    void make_machine_frames_of_built_in(int of_function);
    int call_not_finished_in(int of_function);
    void write_calls_not_finished();
    void our_index_plus(int into, int more);
};

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
#endif //SHARP_OPTIMIZING_ARM32_CODE_WRITER_H
