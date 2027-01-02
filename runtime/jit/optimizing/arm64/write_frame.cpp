//
// ENTERING, RETURNING, FALLING BACK (code_writer.h): where this code meets the first compiler's
// (jit/arm/arm64/arm64_machine.h, "THE BODY'S FRAME"; jit/arm/sections/entry.cpp and dispatch.cpp).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../hot_functions.h"
#include "../optimizing_compiler.h"
#include "../../arm/arm64/arm64_machine.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

// the first compiler's body frame (arm64_machine.h), in bytes from its start
static const int FRAME_DIRECT_AT = armjit::ARM64_FRAME_SLOTS + 8 * armjit::FRAME_DIRECT;
static const int STATE_RIGHT_AT = armjit::ARM64_FRAME_STATE_RIGHT;
static const int CALL_INDEX_AT = armjit::ARM64_FRAME_CALL_INDEX;

/**
 * THE TWO ENTRIES. Both are reached by a jump from a door of the first compiler's code, which has made nothing yet:
 * x30 holds where the caller goes on, x19 .. x24 are set.
 *
 *      door_entry:     (the C++ door called)   frame.direct = 0;  frame.call_index = (task->callFramePtr + 1) | RECORDED;
 *                                              frame.state_right = 1;      // C++ wrote what runs, and the caller's record
 *      direct_entry:   (compiled code called)  frame.direct = 1;  frame.call_index = x17;      // from the caller
 *                                              frame.state_right = 0;
 *
 *          the machine frame: x29 and x30 at its start, as the first compiler's body keeps them
 *          if(the fiber's stack does not reach as far as a fall back writes) fall back at once;
 */
void code_writer::write_entries() {
    Label entered = a.newLabel();
    const int frame = body_bytes + own_bytes;

    a.bind(door_entry);
    a.sub(sp, sp, Imm(frame));
    a.stp(a64::x29, a64::x30, a64::ptr(sp));
    a.ldr(x16, memory(TASK, offsetof(fiber, callFramePtr), 8));
    a.add(x16.w(), x16.w(), Imm(1));
    constant(x17, armjit::ARM64_RECORDED);
    a.orr(x16.w(), x16.w(), x17.w());
    a.str(x16.w(), frame_place(CALL_INDEX_AT, 4));
    constant(x16, 1);
    a.str(x16.w(), frame_place(STATE_RIGHT_AT, 4));
    a.str(xzr, frame_place(FRAME_DIRECT_AT));
    a.b(entered);

    a.bind(direct_entry);
    a.sub(sp, sp, Imm(frame));
    a.stp(a64::x29, a64::x30, a64::ptr(sp));
    a.str(x17.w(), frame_place(CALL_INDEX_AT, 4));
    a.str(wzr, frame_place(STATE_RIGHT_AT, 4));
    constant(x16, 1);
    a.str(x16, frame_place(FRAME_DIRECT_AT));

    a.bind(entered);
    const int entered_top = (int) (form.function->fpOffset + form.function->frameStackOffset);
    const int highest = highest_slot_written();
    if(highest > entered_top) {
        constant(x16, (uint64_t) (sizeof(stack_item) * highest));
        a.add(x16, FRAME, x16);
        a.ldr(x17, memory(TASK, offsetof(fiber, growAt), 8));
        a.cmp(x16, x17);
        a.b_hi(no_room);
    }
}

/**
 *      RETURN a, b         the function is over
 *
 *          if(C++ is the caller) fall back;        // the first compiler's RET leaves the whole way (jit_rt_leave)
 *          fp[0] = a;  fp[0].obj = b;              // the result, where the caller reads it
 *          registers[n] = its value;               // the VM registers this function wrote: all in the array
 *          task->ptr = the object pointer;         // (it survives a return: the first compiler's RET does the same)
 *          return 0;                               // JIT_OK; x22 still holds our frame: the caller finds its own from it
 * All of the moves at once.
 */
void code_writer::write_return(value_id id) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];

    a.ldr(x16, frame_place(FRAME_DIRECT_AT));
    a.cbz(x16, fall_back_at(o.state, false));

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

    a.str(POINTER, memory(TASK, offsetof(fiber, ptr), 8));
    constant(x0, 0);
    a.ldp(a64::x29, a64::x30, a64::ptr(sp));
    a.add(sp, sp, Imm(body_bytes + own_bytes));
    a.ret(a64::x30);
}

/**
 * POINTER (x24) = where the frame state says the VM's object pointer is - before anything is moved, while the object
 * is still where the layout has it.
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
            constant(x16, (uint64_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj)));
            a.add(POINTER, FRAME, x16);
            return;
        case place::IN_STATICS:
            constant(POINTER, (uint64_t) (uintptr_t) (vm.staticHeap + at.number));
            return;
        case place::IN_FIELD: {
            const whole_register object = whole_in(at.object, x0);
            a.str(object, memory(TASK, offsetof(fiber, ptrOwner), 8));
            constant(x16, (uint64_t) (OBJECT_FIELDS_OFFSET + at.number));
            a.add(POINTER, object, x16);
            return;
        }
        case place::IN_ELEMENT: {
            const whole_register array = whole_in(at.object, x0);
            const whole_register index = whole_in(at.index, x9);
            a.str(array, memory(TASK, offsetof(fiber, ptrOwner), 8));
            a.add(x16, array, index, a64::lsl(3));
            a.add(POINTER, x16, Imm(OBJECT_ELEMENTS_OFFSET));
            return;
        }
    }
}

/**
 * OUR PART OF THE MACHINE FRAME COMES OFF, and what is left is the first compiler's own body frame, as it filled it:
 *
 *      frame.state_right = 0;                      // what the fiber says runs is written by that code when it must be
 *      the first 48 bytes of the frame move up over our own part, and sp with them;
 * (The 48 bytes from the top down: the places they move to overlap the ones they come from. What a body frame has
 *  past those 48 bytes is where borrowed homes wait around a call into C++ - nothing while this code runs.)
 */
void code_writer::take_own_part_off() {
    a.str(wzr, frame_place(STATE_RIGHT_AT, 4));
    if(own_bytes == 0) return;
    for(int at = 40; at >= 0; at -= 8) {
        a.ldr(x16, memory(sp, at, 8));
        a.str(x16, memory(sp, own_bytes + at, 8));
    }
    a.add(sp, sp, Imm(own_bytes));
}

/**
 * The last steps of every fall back: the memory is written, now what the first compiler's code reads in registers,
 * our part of the machine frame off, and on in its code (jit/arm/sections/dispatch.cpp, fallBackEntry).
 *
 *      x23 (its SP) = &fp[top];
 *      our part of the frame off;
 *      x11 (its PA) = the instruction;
 *      goto the function's fallBackEntry;
 *
 * IN A CALLEE THAT WAS BUILT IN (form.h, built_function) the function to go on in is the callee, and there has to be
 * what a real call of it would have left: the machine frames of the calls that were never made
 * (make_machine_frames_of_built_in) and x22 on the callee's frame. The callee's code then returns into its caller's
 * code as if that had called it. The records of those calls are written like any other's - late, by the walk, from
 * the frames just made.
 */
void code_writer::leave_to_first_compilers_code(int of_function, Int pc, int top) {
    const built_function &in = form.functions[(size_t) of_function];
    constant(x16, (uint64_t) (sizeof(stack_item) * top));
    a.add(STACK_TOP, FRAME, x16);
    take_own_part_off();
    make_machine_frames_of_built_in(of_function);
    if(in.first_slot != 0) {
        constant(x16, (uint64_t) (sizeof(stack_item) * in.first_slot));
        a.add(FRAME, FRAME, x16);
    }
    constant(x11, (uint64_t) pc);
    constant(x16, (uint64_t) (uintptr_t) in.function->jfunc->fallBackEntry);
    a.br(x16);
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
    a.bind(fall_back_labels[(size_t) which]);
    // (the debug VM's log counts each place by itself, to say where a function keeps falling back)
    if(int32_t *count = fall_back_counter_for(form.function, form.functions[(size_t) state.of_function].function, state.pc)) {
        constant(x16, (uint64_t) (uintptr_t) count);
        a.ldr(x17.w(), a64::ptr(x16));
        a.add(x17.w(), x17.w(), Imm(1));
        a.str(x17.w(), a64::ptr(x16));
    }
    count_a_fall_back();
    a.bind(quiet_fall_back_labels[(size_t) which]);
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
 * (x16 and x17 only. The debug VM's SHARP_OPTIMIZE=all does not count: it is there to run the fall backs.)
 */
void code_writer::count_a_fall_back() {
    if(optimize_setting() == 'a') return;
    Label on = a.newLabel();
    constant(x16, (uint64_t) (uintptr_t) first_compilers);
    a.ldr(x17.w(), a64::ptr(x16, offsetof(jit_compiled_function, fallBackCount)));
    a.add(x17.w(), x17.w(), Imm(1));
    a.str(x17.w(), a64::ptr(x16, offsetof(jit_compiled_function, fallBackCount)));
    a.cmp(x17.w(), Imm(TOO_MANY_FALL_BACKS));
    a.b_ne(on);
    a.str(xzr, a64::ptr(x16, offsetof(jit_compiled_function, optimizedEntry)));
    a.str(xzr, a64::ptr(x16, offsetof(jit_compiled_function, optimizedDoorEntry)));
    a.bind(on);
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
    a.bind(no_room);
    leave_to_first_compilers_code(0, 0, (int) (form.function->fpOffset + form.function->frameStackOffset));
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
