//
// ENTERING, RETURNING, FALLING BACK (code_writer.h): where this code meets the first compiler's
// (jit/arm/arm32/arm32_machine.h, "THE BODY'S FRAME"; jit/arm/sections/entry.cpp and dispatch.cpp).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../hot_functions.h"
#include "../optimizing_compiler.h"
#include "../../arm/arm_machine.h"
#include "../../arm/arm32/arm32_machine.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

// the first compiler's body frame (arm32_machine.h), in bytes from its start
static const int FRAME_DIRECT_AT = 4 * armjit::FRAME_DIRECT;
static const int THREAD_AT = armjit::ARM32_FRAME_THREAD;
static const int STATE_RIGHT_AT = armjit::ARM32_FRAME_STATE_RIGHT;
static const int CALL_INDEX_AT = armjit::ARM32_FRAME_CALL_INDEX;
static const int RETURNS_TO_AT = armjit::ARM32_FRAME_RETURNS_TO;

/**
 * THE TWO ENTRIES. Both are reached by a jump from a door of the first compiler's code, which has made nothing yet:
 * lr holds where the caller goes on, r0 the thread, r4 .. r8 are set.
 *
 *      door_entry:     (the C++ door called)   frame.direct = 0;  frame.call_index = (task->callFramePtr + 1) | RECORDED;
 *                                              frame.state_right = 1;      // C++ wrote what runs, and the caller's record
 *      direct_entry:   (compiled code called)  frame.direct = 1;  frame.call_index = r1;       // from the caller
 *                                              frame.state_right = 0;
 *
 *          the machine frame: lr and the thread where the first compiler's body keeps them
 *          the VM's register array (r4), the object pointer (r7) and the fiber (r8) wait in the frame: the three
 *          registers are ours now
 *          if(the fiber's stack does not reach as far as a fall back writes) fall back at once;
 */
void code_writer::write_entries() {
    const int entered = a.new_label();
    const int frame = body_bytes + own_bytes;

    a.place_label(door_entry);
    a.add_constant(as::STACK, as::STACK, -frame);
    a.memory(false, false, as::LR, as::STACK, RETURNS_TO_AT);
    a.memory(false, false, as::R0, as::STACK, THREAD_AT);
    read_word(TEMP, FIRST_COMPILERS_TASK, (int32_t) offsetof(fiber, callFramePtr));    // (its low half: the number is small)
    a.add_constant(TEMP, TEMP, 1);
    a.constant(as::R1, armjit::ARM32_RECORDED);
    a.data(as::ALWAYS, as::O_ORR, false, TEMP, TEMP, as::R1);
    a.memory(false, false, TEMP, as::STACK, CALL_INDEX_AT);
    a.constant(TEMP, 1);
    a.memory(false, false, TEMP, as::STACK, STATE_RIGHT_AT);
    a.constant(TEMP, 0);
    a.memory(false, false, TEMP, as::STACK, FRAME_DIRECT_AT);
    a.branch_to(as::ALWAYS, entered);

    a.place_label(direct_entry);
    a.add_constant(as::STACK, as::STACK, -frame);
    a.memory(false, false, as::LR, as::STACK, RETURNS_TO_AT);
    a.memory(false, false, as::R0, as::STACK, THREAD_AT);
    a.memory(false, false, as::R1, as::STACK, CALL_INDEX_AT);
    a.constant(TEMP, 0);
    a.memory(false, false, TEMP, as::STACK, STATE_RIGHT_AT);
    a.constant(TEMP, 1);
    a.memory(false, false, TEMP, as::STACK, FRAME_DIRECT_AT);

    a.place_label(entered);
    write_word(FIRST_COMPILERS_REGISTERS, as::STACK, registers_place());
    write_word(FIRST_COMPILERS_POINTER, as::STACK, pointer_place());
    write_word(FIRST_COMPILERS_TASK, as::STACK, task_place());
    const int entered_top = (int) (form.function->fpOffset + form.function->frameStackOffset);
    const int highest = highest_slot_written();
    if(highest > entered_top) {         // (r8 still holds the fiber here: nothing of ours has been put into it yet)
        a.add_constant(TEMP, FRAME, (int32_t) (sizeof(stack_item) * highest));
        read_word(ADDRESS, FIRST_COMPILERS_TASK, (int32_t) offsetof(fiber, growAt));
        a.data(as::ALWAYS, as::O_CMP, true, 0, TEMP, ADDRESS);
        a.branch_to(as::C_HI, no_room);
    }
}

/**
 * What the first compiler's code keeps in three registers this code took for its own - the VM's register array, the
 * object pointer and the fiber - is read back from the frame into them (its stack top is worked out where it is
 * needed). The values of ours that were in them must be done with: this is said when the code leaves, calls or
 * returns.
 */
void code_writer::put_first_compilers_registers_back() {
    read_word(FIRST_COMPILERS_REGISTERS, as::STACK, registers_place());
    read_word(FIRST_COMPILERS_POINTER, as::STACK, pointer_place());
    read_word(FIRST_COMPILERS_TASK, as::STACK, task_place());
}

/**
 *      RETURN a, b         the function is over
 *
 *          if(C++ is the caller) fall back;        // the first compiler's RET leaves the whole way (jit_rt_leave)
 *          fp[0] = a;  fp[0].obj = b;              // the result, where the caller reads it
 *          registers[n] = its value;               // the VM registers this function wrote: all in the array
 *          r4 = the VM's register array;  r8 = the fiber;
 *          r7 = task->ptr = the object pointer;    // (it survives a return: the first compiler's RET does the same)
 *          return 0;                               // JIT_OK; r5 still holds our frame: the caller finds its own from it
 * All of the moves at once.
 */
void code_writer::write_return(value_id id) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];

    a.memory(true, false, TEMP, as::STACK, FRAME_DIRECT_AT);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
    a.branch_to(as::C_EQ, fall_back_at(o.state, false));

    set_pointer(state.pointer);
    std::vector<move> moves;
    auto add = [&](location to, value_id value) {
        if(value == NO_ID || holds_already(to, value)) return;
        move one;
        one.to = to;
        one.from = layout.of(value);
        one.constant = value;
        moves.push_back(one);
    };
    add({ location::SLOT_NUMBER, 0 }, o.inputs[0]);
    add({ location::SLOT_REFERENCE, 0 }, o.inputs[1]);
    // (a VM register the state does not name is one this function never writes: it is in the array as it should be)
    for(int n = 0; n < (int) state.registers.size(); n++) add({ location::VM_REGISTER, n }, state.registers[(size_t) n]);
    write_moves(moves);

    put_first_compilers_registers_back();
    write_word(FIRST_COMPILERS_POINTER, FIRST_COMPILERS_TASK, (int32_t) offsetof(fiber, ptr));
    a.constant(as::R0, 0);
    a.memory(true, false, as::LR, as::STACK, RETURNS_TO_AT);
    a.add_constant(as::STACK, as::STACK, body_bytes + own_bytes);
    a.jump_register(as::LR);
}

/**
 * pointer_place = where the frame state says the VM's object pointer is - before anything is moved, while the
 * object is still where the layout has it.
 *
 *      a frame slot                    &fp[n].obj
 *      a class's statics               &vm.staticHeap[c]
 *      a field of an object            the object + 8 + the byte;      task->ptrOwner = the object
 *      an element of an array          the array + 16 + 8 * index;     task->ptrOwner = the array
 * (ptrOwner: what the collector is told about when a reference is stored through the pointer.)
 */
void code_writer::set_pointer(const place &at) {
    switch(at.where) {
        case place::NOWHERE:
            return;
        case place::IN_SLOT:
            a.add_constant(TEMP, FRAME, (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj)));
            break;
        case place::IN_STATICS:
            a.constant(TEMP, (uint32_t) (uintptr_t) (vm.staticHeap + at.number));
            break;
        case place::IN_FIELD: {
            const int object = low_in(at.object, A.low);
            read_task(TEMP);
            write_word(object, TEMP, (int32_t) offsetof(fiber, ptrOwner));
            a.add_constant(TEMP, object, (int32_t) (OBJECT_FIELDS_OFFSET + at.number));
            break;
        }
        case place::IN_ELEMENT: {
            const int array = low_in(at.object, A.low);
            const int index = low_in(at.index, B.low);
            read_task(TEMP);
            write_word(array, TEMP, (int32_t) offsetof(fiber, ptrOwner));
            a.data(as::ALWAYS, as::O_ADD, false, TEMP, array, index, as::LSL, 3);
            a.add_constant(TEMP, TEMP, OBJECT_ELEMENTS_OFFSET);
            break;
        }
    }
    write_word(TEMP, as::STACK, pointer_place());
}

/**
 * OUR PART OF THE MACHINE FRAME COMES OFF, and what is left is the first compiler's own body frame, as it filled it:
 *
 *      frame.state_right = 0;                      // what the fiber says runs is written by that code when it must be
 *      the first 32 bytes of the frame move up over our own part, and sp with them;
 * (From the top down: the places they move to may overlap the ones they come from.)
 */
void code_writer::take_own_part_off() {
    a.constant(TEMP, 0);
    a.memory(false, false, TEMP, as::STACK, STATE_RIGHT_AT);
    for(int at = body_bytes - 4; at >= 0; at -= 4) {
        a.memory(true, false, TEMP, as::STACK, at);
        write_word(TEMP, as::STACK, own_bytes + at);
    }
    a.add_constant(as::STACK, as::STACK, own_bytes);
}

/**
 * The last steps of every fall back: the memory is written, now what the first compiler's code reads in registers,
 * our part of the machine frame off, and on in its code (jit/arm/sections/dispatch.cpp, fallBackEntry).
 *
 *      r4 = the VM's register array;  r7 = the object pointer;  r8 = the fiber;  r6 (its SP) = &fp[top];
 *      our part of the frame off;
 *      r9 (its PA) = the instruction;
 *      goto the function's fallBackEntry;
 *
 * IN A CALLEE THAT WAS BUILT IN (form.h, built_function) the function to go on in is the callee, and there has to be
 * what a real call of it would have left: the machine frames of the calls that were never made
 * (make_machine_frames_of_built_in) and r5 on the callee's frame. The callee's code then returns into its caller's
 * code as if that had called it. The records of those calls are written like any other's - late, by the walk, from
 * the frames just made.
 */
void code_writer::leave_to_first_compilers_code(int of_function, Int pc, int top) {
    const built_function &in = form.functions[(size_t) of_function];
    put_first_compilers_registers_back();
    a.add_constant(FIRST_COMPILERS_STACK_TOP, FRAME, (int32_t) (sizeof(stack_item) * top));
    take_own_part_off();
    make_machine_frames_of_built_in(of_function);
    if(in.first_slot != 0) a.add_constant(FRAME, FRAME, (int32_t) (sizeof(stack_item) * in.first_slot));
    a.constant(FIRST_COMPILERS_PC, (uint32_t) pc);
    a.constant(TEMP, (uint32_t) (uintptr_t) in.function->jfunc->fallBackEntry);
    a.jump_register(TEMP);
}

/**
 * FALLING BACK at frame state `which`: the fiber's memory is written as the first compiler's code would have it at
 * that instruction (write_state_to_memory), then on in its code (leave_to_first_compilers_code).
 *
 * Two ways in. A guard that did not hold comes in at the top and is counted (count_a_fall_back); a SAFE_POINT comes
 * in below that - the thread was asked for something, which says nothing about this code.
 */
void code_writer::write_fall_back(int which) {
    const frame_state &state = form.states[(size_t) which];
    a.place_label(fall_back_labels[(size_t) which]);
    // (the debug VM's log counts each place by itself, to say where a function keeps falling back)
    if(int32_t *count = fall_back_counter_for(form.function, form.functions[(size_t) state.of_function].function, state.pc)) {
        a.constant(TEMP, (uint32_t) (uintptr_t) count);
        a.memory(true, false, ADDRESS, TEMP, 0);
        a.add_constant(ADDRESS, ADDRESS, 1);
        a.memory(false, false, ADDRESS, TEMP, 0);
    }
    count_a_fall_back();
    a.place_label(quiet_fall_back_labels[(size_t) which]);
    write_state_to_memory(state);
    leave_to_first_compilers_code(state.of_function, state.pc, state.top);
}

/**
 * OPTIMIZED CODE THAT KEEPS FALLING BACK IS WORSE THAN NONE (x64/write_frame.cpp says why). So the fall backs of a
 * function are counted, and at the limit its optimized code is given up: the first compiler's doors find no entry
 * any more and run their own code again (until another try: hot_functions.h, "optimized too early").
 *
 *      if(++record->fallBackCount == TOO_MANY_FALL_BACKS) {
 *          record->optimizedEntry = nullptr;   record->optimizedDoorEntry = nullptr;
 *      }
 * (TEMP and ADDRESS only. The debug VM's SHARP_OPTIMIZE=all does not count: it is there to run the fall backs.)
 */
void code_writer::count_a_fall_back() {
    if(optimize_setting() == 'a') return;
    const int on = a.new_label();
    a.constant(TEMP, (uint32_t) (uintptr_t) first_compilers);
    a.memory(true, false, ADDRESS, TEMP, (int32_t) offsetof(jit_compiled_function, fallBackCount));
    a.add_constant(ADDRESS, ADDRESS, 1);
    a.memory(false, false, ADDRESS, TEMP, (int32_t) offsetof(jit_compiled_function, fallBackCount));
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, ADDRESS, (uint32_t) TOO_MANY_FALL_BACKS);
    a.branch_to(as::C_NE, on);
    a.constant(ADDRESS, 0);
    a.memory(false, false, ADDRESS, TEMP, (int32_t) offsetof(jit_compiled_function, optimizedEntry));
    a.memory(false, false, ADDRESS, TEMP, (int32_t) offsetof(jit_compiled_function, optimizedDoorEntry));
    a.place_label(on);
}

/**
 * The fiber's stack and the register array, as the frame state says they are - from wherever the layout put the
 * values (writer_plans: moves_of_state). What a fall back does first, and a call (write_calls.cpp).
 */
void code_writer::write_state_to_memory(const frame_state &state) {
    set_pointer(state.pointer);
    write_moves(moves_of_state(state));
}

/** behind everything else: a fall back for every frame state some guard jumps to, and the one of the entries */
void code_writer::write_fall_backs() {
    for(size_t s = 0; s < form.states.size(); s++) {
        if(fall_back_wanted[s]) write_fall_back((int) s);
    }

    // the fiber's stack was too short (write_entries): nothing has been changed, the first instruction is next
    a.place_label(no_room);
    leave_to_first_compilers_code(0, 0, (int) (form.function->fpOffset + form.function->frameStackOffset));
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
