//
// THE FORM BUILDER: bytecode -> the form (form.h).
//
// It walks the function once, block by block, with a picture of the VM in hand: for every VM register and for both
// halves of every frame slot, "which value is here now". An instruction then only connects values:
//
//      ADD_S 3, 3, 7       write(number_slot(3), add(read(number_slot(3)), read(number_slot(7))))
//
// HOW THE FILES SHARE THE WORK
//      form_builder.cpp        build(): the blocks in order, each instruction to its family
//      builder_blocks.cpp      where the blocks are, and which leads to which (the jumps of the bytecode)
//      builder_variables.cpp   read() and write(): the picture of the VM, and the JOINs where ways meet
//      builder_states.cpp      frame states, guards, falling back
//      build_numbers.cpp       the instruction families: whole numbers and decimals in frame slots
//      build_jumps.cpp                                   jumps and returns
//      build_objects.cpp                                 fields, elements, references in frame slots
//      build_registers.cpp                               the VM's registers
//      build_stack.cpp                                   locals and the operand stack, through VM registers
//      build_pointer.cpp                                 the object pointer
//      build_calls.cpp                                   calls
//      build_allocation.cpp                              new objects
//
// WHAT IS NOT BUILT YET is not an error: the block ends there with a FALL_BACK, and the first compiler's code carries
// on from that instruction. build() says no to a whole function only for what it can never take (a jump through a VM
// register) or for bytecode that does not keep the rules it relies on (refused_because says which).
//
// A VARIABLE is one of the places the bytecode names: a VM register, the number half of a frame slot, the reference
// half of a frame slot. The operand stack is frame slots too: how high it stands (`top`) is known at every
// instruction, so "push" is a write to slot top + 1.
//

#ifndef SHARP_OPTIMIZING_FORM_BUILDER_H
#define SHARP_OPTIMIZING_FORM_BUILDER_H

#include "form.h"
#include "../../../opcode/opcode.h"
#include "../../../opcode/opcode_macros.h"

namespace optimizing {

typedef int variable;

class form_builder {
public:
    explicit form_builder(sharp_function *function);

    /** false: this function is not for the optimizing compiler (refused_because) */
    bool build();

    function_form form;
    std::string refused_because;
    // how much of the function was built: instructions built, and instructions reached at all
    int built_count = 0, reached_count = 0;
    int first_unbuilt_op = -1;              // the first instruction that ended a block with a FALL_BACK
    // how many classes the virtual calls it looked at have met, all together: what this form knows of them. A
    // function that is tried again gets new code only when that has grown (optimizing_compiler.cpp).
    int classes_met = 0;

    /** what one bytecode instruction reads and writes, noted while it is built (builder_liveness.cpp) */
    struct instruction_uses {
        std::vector<int> reads, writes;     // variables
        bool reads_pointer = false, writes_pointer = false;     // the object pointer
        bool falls_back = false;            // not built: the first compiler's code runs it, and may read anything
        bool returns = false;               // a RET: the caller reads the result and the VM registers
        bool calls = false;                 // a CALL: the callee reads the VM registers
        int state = -1;                     // the instruction's frame state, when it has one
    };

private:
    // ------------------------------------------------------------------ the bytecode
    // BUILDING A CALLEE IN. The form can hold more than one function's bytecode: where a call's callee is known and
    // small, the callee's blocks are built right into the form in place of the call ("inlining": builder_blocks.cpp
    // decides, build_calls.cpp enters and leaves). form.functions lists them; these members say which one the block
    // being built belongs to. Everything an instruction names is that function's: its pc, its frame slots.
    int at_function = 0;                    // which of form.functions
    sharp_function *function;               // ... the function itself
    const opcode_instr *code;               // ... its bytecode
    Int count;                              // ... and how many words that is
    int first_slot = 0;                     // its frame slot 0, as a slot of the outermost function's frame
    Int pc = 0;                             // the instruction being built
    opcode_instr word = 0;                  // ... its first word
    int op = 0;                             // ... its opcode

    int32_t second_word() const { return (int32_t) code[pc + 1]; }
    void work_on_function(int which);

    // ------------------------------------------------------------------ blocks (builder_blocks.cpp)
    /** what the builder keeps for each function of the form, beside form.functions */
    struct function_blocks {
        std::vector<bool> starts_block;         // by pc: a block starts at this instruction
        std::vector<block_id> block_at;         // by pc: that block, or -1
        std::vector<int> built_in_at;           // by pc of a calling instruction: the function of the form it calls, or -1
        // ---- a built-in callee:
        Int call_pc = 0;                        // the calling instruction, in the caller
        Int guarded_class = -1;                 // a virtual call: the one class it has met (the guard asks for it); else -1
        block_id continues_at = -1;             // the caller's block behind the call
        int top_behind_call = 0;                // ... and where the caller's stack stands there
    };
    std::vector<function_blocks> blocks_of;             // by function of the form
    std::vector<int> function_of_block;                 // by block
    std::vector<std::vector<block_id>> may_go_to;       // by block: where the bytecode's jumps can lead from it
    std::vector<int> ways_in;                           // by block: how many blocks may lead to it
    std::vector<int> ways_in_done;                      // ... and how many of those are finished
    std::vector<block_id> order;                        // the blocks, each after the blocks that lead to it (but for loops)
    int words_built_in = 0;                             // how much bytecode of callees is in the form so far

    block_id block_at(Int at_pc) { return blocks_of[(size_t) at_function].block_at[(size_t) at_pc]; }
    int built_in_at(Int at_pc) { return blocks_of[(size_t) at_function].built_in_at[(size_t) at_pc]; }

    bool find_blocks();
    bool find_block_starts(int which);
    const sharp_function *callee_to_build_in(int caller, Int at_pc, Int &guarded_class);
    static bool can_be_called(const sharp_function *callee);
    void make_blocks_of(int which);
    void find_ways(block_id from);
    void order_blocks();
    static bool ends_block(int op);
    static bool is_jump_with_second_word(int op);
    static bool has_only_jumps_we_take(const sharp_function *of);
    static bool has_an_instruction_nobody_builds(const sharp_function *of);

    // ------------------------------------------------------------------ the block being built
    block_id now = -1;
    int top = 0;                            // the frame slot sp points at, counted in the function being built
    place pointer;                          // where the object pointer is
    bool ended = false;                     // the block has its last operation
    bool element_is_proven = false;         // the instruction being built is an element access that needs no check
    bool next_element_is_proven = false;    // ... and the one behind it is
    std::vector<int> top_at_start;          // by block (-1: not known yet)
    std::vector<place> pointer_at_start;    // by block

    bool build_block(block_id which);
    void connect(block_id to) { connect(to, top); }
    void connect(block_id to, int top_there);
    void finish(block_id which);

    // ------------------------------------------------------------------ variables (builder_variables.cpp)
    // A frame slot is one variable for the whole form, whichever function's instruction names it: slot n of the
    // function being built is slot first_slot + n of the outermost function's frame (form.h, built_function).
    static variable vm_register(int n) { return n; }
    static variable number_of_slot(int absolute) { return REGISTERS + 2 * absolute; }
    static variable reference_of_slot(int absolute) { return REGISTERS + 2 * absolute + 1; }
    variable number_slot(int n) const { return number_of_slot(first_slot + n); }
    variable reference_slot(int n) const { return reference_of_slot(first_slot + n); }
    static bool is_reference(variable v) { return v >= REGISTERS && ((v - REGISTERS) & 1) != 0; }
    static const int REGISTERS = 12;        // (REGISTER_SIZE: what a fiber has room for)

    std::vector<std::vector<value_id>> held;            // by block, by variable: the value it holds at the block's end so far
    std::vector<bool> sealed;                           // by block: every way in is known
    struct waiting_join { variable of; value_id join; };
    std::vector<std::vector<waiting_join>> waiting;     // by block: JOINs made before every way in was known
    std::vector<value_id> entered;                      // by variable: its ENTRY_... operation, once asked for
    std::vector<value_id> stands_for;                   // by value: the value that took its place (a JOIN of one value)
    std::vector<std::vector<value_id>> joins_using;     // by value: the JOINs it is an input of

    value_id read(variable v);              // what the instruction being built reads ...
    void write(variable v, value_id value); // ... and writes (both are noted: builder_liveness.cpp)
    value_id read(variable v, block_id in);
    value_id read_from_before(variable v, block_id in);
    value_id entry_value(variable v);
    value_id fill_join(variable v, value_id join);
    value_id drop_join_of_one(value_id join);
    value_id real(value_id value);
    void seal(block_id which);
    void settle_stand_ins();

    // ------------------------------------------------------------------ making operations
    value_id make(operation_kind kind, value_kind gives, value_id a = NO_ID, value_id b = NO_ID, value_id c = NO_ID);
    value_id make_in(block_id in, bool at_top, operation_kind kind, value_kind gives);
    value_id whole_constant(int64_t number);
    value_id decimal_constant(double decimal);
    value_id as_whole(value_id value);          // the value as a whole number (its bits, when it is a decimal)
    value_id as_decimal(value_id value);        // the value as a decimal (its bits, when it is a whole number)

    // what the instruction reads and writes, by what the bytecode calls it
    value_id whole_in_slot(int n) { return as_whole(read(number_slot(n))); }
    value_id decimal_in_slot(int n) { return as_decimal(read(number_slot(n))); }
    value_id reference_in_slot(int n) { return read(reference_slot(n)); }
    value_id whole_in_register(int n) { return as_whole(read(vm_register(n))); }
    value_id decimal_in_register(int n) { return as_decimal(read(vm_register(n))); }
    void number_to_slot(int n, value_id value) { write(number_slot(n), value); }
    void reference_to_slot(int n, value_id value) { write(reference_slot(n), value); }
    void number_to_register(int n, value_id value) { write(vm_register(n), value); }

    // ------------------------------------------------------------------ frame states and guards (builder_states.cpp)
    int state_of_instruction = -1;          // the frame state of the instruction being built, once one was asked for
    bool wrote = false;                     // the instruction has changed a variable (a guard must come before that)

    int state_here();
    value_id guard(operation_kind kind, value_id a, value_id b = NO_ID);
    value_id not_null(value_id reference);
    void fall_back();
    void safe_point();

    // ------------------------------------------------------------------ what is still read (builder_liveness.cpp)
    std::vector<std::vector<instruction_uses>> instructions_of;     // by block: its instructions, in order
    instruction_uses *using_now = nullptr;                          // ... the one being built
    std::vector<bool> register_is_written = std::vector<bool>((size_t) REGISTERS, false);    // by VM register: some instruction writes it
    bool a_call_is_writing = false;                                 // (the writes being noted are a call's: not the function's own)

    void note_read(variable v);
    void note_write(variable v);
    void point_at(const place &to);         // pointer = to
    void point_at_slot(int n);              // pointer = the reference half of frame slot n (of the function being built)
    void note_pointer_read();
    void drop_dead_values_from_states();
    void keep_what_the_first_compiler_reads(const frame_state &state, std::vector<bool> &live);
    void forget_what_was_never_written();

    // ------------------------------------------------------------------ the instruction families
    enum built { BUILT, NOT_BUILT, REFUSED };
    built build_instruction();
    built refuse(const std::string &why);

    // build_numbers.cpp
    built build_slot_arithmetic();
    built build_slot_arithmetic_with_constant();
    built build_slot_decimals();
    built build_slot_copies();
    value_id whole_operation(operation_kind kind, value_id a, value_id b);

    // build_jumps.cpp
    built build_jump();
    built build_slot_jump();
    built build_return();
    void branch_to(value_id is_true, Int target_pc, Int next_pc, bool sense, bool safe_point_is_there = false);
    void jump_to(Int target_pc);
    value_id slot_jump_condition();

    // build_objects.cpp
    built build_slot_fields();
    built build_slot_elements();
    built build_atomic_step();
    built build_slot_references();

    // build_registers.cpp
    built build_register_arithmetic();
    built build_register_arithmetic_with_constant();
    built build_register_copies();
    built build_register_conversions();
    built build_register_comparisons();
    value_id whole_division(operation_kind kind, value_id left, value_id right);
    value_id compare(bool decimals, condition how, value_id left, value_id right);
    value_id decimal_math(int function_number, value_id a, value_id b = NO_ID);

    // build_stack.cpp
    built build_local_moves();
    built build_local_arithmetic();
    built build_local_arithmetic_with_constant();
    built build_pushes_and_pops();
    value_id unwritten(bool reference_half);
    void push_number(value_id value);
    void push_reference(value_id value);
    value_id pop_number();
    value_id pop_reference();

    // build_calls.cpp
    built build_call();
    built build_virtual_call();
    built call_function(const sharp_function *callee, int words);
    value_id last_call = NO_ID;         // the CALL that call_function made last
    built build_call_by_class(int count);
    built build_when_table();
    built build_texts();
    built enter_built_in_callee(int which, int words);
    void leave_built_in_callee();
    bool only_class_met(const sharp_function *of, Int at_pc, Int &class_address, Int &function_address);
    value_id after_call(operation_kind kind, int number);
    bool safe_point_wanted = false;         // a call was built: the next instruction starts with a SAFE_POINT

    // build_allocation.cpp
    built build_allocation();
    value_id new_object(operation_kind kind, int64_t number, value_id size = NO_ID);

    // build_pointer.cpp
    built build_pointer_moves();
    built build_pointer_uses();
    built build_pointer_numbers();
    built build_pointer_types();
    value_id reference_at_pointer();
    bool store_at_pointer(value_id value);
};

} // namespace optimizing

#endif //SHARP_OPTIMIZING_FORM_BUILDER_H
