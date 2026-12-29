//
// THE WAY INTO THE RUNTIME (code_writer.h): what asks a C++ function.
//
//      a safe point whose thread was asked for something       the VM looks (the collector, a switch of fibers ...)
//      a reference stored into an object                       the collector is told, when an old object now points
//                                                              at a young one
//
// A C++ function hands back every register this code keeps its values in (r4, r6 .. r11, d8 .. d15): nothing
// is saved around a call. It takes what it likes of r0 .. r3, r12, lr, d0 .. d7 and the flags - the scratch of this
// code, which holds nothing across an operation.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../jit_runtime.h"
#include "../../arm/arm32/arm32_machine.h"
#include "../../../memory/sharp_object.h"
#include "../../../memory/vm_stack.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include <cstring>

namespace optimizing {
namespace arm32 {

typedef assembler as;

/** call the C++ function (its arguments are in r0 .. r3, d0 .. d7 already) */
void code_writer::call_cpp(void *function) {
    a.constant(TEMP, (uint32_t) (uintptr_t) function);
    a.call_register(TEMP);
}

/** if(thread->signal has "an exception") goto to;       (TEMP only) */
void code_writer::jump_if_exception(int to) {
    read_thread(TEMP);
    read_word(TEMP, TEMP, (int32_t) offsetof(sharp_thread, signal));
    test_bits(TEMP, (uint32_t) 1 << tsig_except);
    a.branch_to(as::C_NE, to);
}

/** into = (the index of our call + 1) + more        (the frame keeps the index + 1, and a mark in its top bit) */
void code_writer::our_index_plus(int into, int more) {
    a.memory(true, false, into, as::STACK, armjit::ARM32_FRAME_CALL_INDEX);
    a.data(as::ALWAYS, as::O_MOV, false, into, 0, into, as::LSL, 1);
    a.data(as::ALWAYS, as::O_MOV, false, into, 0, into, as::LSR, 1);
    if(more != 0) a.add_constant(into, into, more);
}

/** (what write_own_callers_record calls: the walk that writes records late, from a frame of this code) */
static void fill_frames_from_optimized(uint8_t *frame, sharp_function *function, stack_item *fp, int32_t frame_bytes) {
    sharp_thread *thread;
    memcpy(&thread, frame + armjit::ARM32_FRAME_THREAD, sizeof(thread));
    armjit::arm32_fill_frames(thread->task, frame, function, fp, frame_bytes);
}

/**
 *      if(!frame.recorded) arm32_fill_frames(task, our frame, the outermost function, fp, the frame's bytes);
 * The record of OUR caller, and of those above it that are not written (write_calls.cpp says when). A C++ call:
 * the scratch registers are lost.
 */
void code_writer::write_own_callers_record() {
    const int recorded = a.new_label();
    a.memory(true, false, TEMP, as::STACK, armjit::ARM32_FRAME_CALL_INDEX);
    test_bits(TEMP, armjit::ARM32_RECORDED);
    a.branch_to(as::C_NE, recorded);
    a.move(as::R0, as::STACK);
    a.constant(as::R1, (uint32_t) (uintptr_t) form.function);
    a.move(as::R2, FRAME);
    a.constant(as::R3, (uint32_t) frame_bytes());
    call_cpp(reinterpret_cast<void*>(fill_frames_from_optimized));
    a.place_label(recorded);
}

/**
 * THE FIBER SAYS WHAT RUNS: before C++ that looks at the fiber is called (the collector, a switch of fibers, an
 * exception's list of callers). The first compiler's code leaves all of this unwritten while it runs, and so do we;
 * this is its make_fiber_state_right (jit/arm/arm32/arm32_machine.cpp) with what this code knows.
 *
 *      task->current = the function;  task->rom = its bytecode;  task->pc = the instruction;
 *      task->fp = its frame;  task->sp = &fp[top];  task->ptr = the object pointer;
 *      task->callFramePtr = its place in the list of callers;  task->calls = that + 2;     // (64-bit numbers: two halves)
 *      the record of our caller, and of those above it that are not written
 * "The function" is the one the frame state is in: a callee that was built in runs, as far as the fiber can tell, as
 * if it had been called - its frame, a place of its own in the list, and the records of the calls that were never
 * made (write_built_in_callers_records).
 * (Uses the scratch registers, and the last two lines may call C++.)
 */
void code_writer::make_fiber_right(const frame_state &state) {
    const built_function &in = form.functions[(size_t) state.of_function];
    const int task = as::R0;
    read_task(task);
    a.constant(TEMP, (uint32_t) (uintptr_t) in.function);
    write_word(TEMP, task, (int32_t) offsetof(fiber, current));
    a.constant(TEMP, (uint32_t) (uintptr_t) in.function->bytecode);
    write_word(TEMP, task, (int32_t) offsetof(fiber, rom));
    a.constant(TEMP, (uint32_t) (uintptr_t) (in.function->bytecode + state.pc));
    write_word(TEMP, task, (int32_t) offsetof(fiber, pc));
    a.add_constant(TEMP, FRAME, (int32_t) (sizeof(stack_item) * in.first_slot));
    write_word(TEMP, task, (int32_t) offsetof(fiber, fp));
    a.add_constant(TEMP, FRAME, (int32_t) (sizeof(stack_item) * state.top));
    write_word(TEMP, task, (int32_t) offsetof(fiber, sp));
    read_word(TEMP, as::STACK, pointer_place());
    write_word(TEMP, task, (int32_t) offsetof(fiber, ptr));

    our_index_plus(TEMP, form.depth_of(state.of_function) - 1);            // the index
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, TEMP, as::ASR, 31);
    write_word(TEMP, task, (int32_t) offsetof(fiber, callFramePtr));
    write_word(as::R1, task, (int32_t) offsetof(fiber, callFramePtr) + 4);
    a.add_constant(TEMP, TEMP, 2);
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, TEMP, as::ASR, 31);
    write_word(TEMP, task, (int32_t) offsetof(fiber, calls));
    write_word(as::R1, task, (int32_t) offsetof(fiber, calls) + 4);
    write_own_callers_record();
    write_built_in_callers_records(state.of_function);
}

/**
 * WHAT A SAFE POINT DOES WHEN THE THREAD IS ASKED FOR SOMETHING (the slow way of a SAFE_POINT: write_signal_looks
 * jumps here with the frame state `state`), and comes back when there is nothing more to it:
 *
 *      the fiber's stack and the register array = the frame state;     // the collector finds every reference there
 *      the fiber says what runs;                                       // make_fiber_right
 *      what = jit_rt_safepoint(thread);                                // collect, stop for a while ...
 *      if(what != jit_continue) fall back;                             // an exception, a switch of fibers, a kill:
 *                                                                      // the first compiler's code handles those
 * The layout's registers hold what they held when it comes back: C++ hands them back, and objects never move, so a
 * reference in a register is still right - and it was in the fiber's stack while the collector looked
 * (register_allocator.cpp, check_the_collector_sees).
 */
void code_writer::let_the_vm_look(int state_index, int back) {
    const frame_state &state = form.states[(size_t) state_index];
    write_state_to_memory(state);
    make_fiber_right(state);
    read_thread(as::R0);
    call_cpp(reinterpret_cast<void*>(jit_rt_safepoint));
    a.data(as::ALWAYS, as::O_ORR, true, TEMP, as::R0, as::R1);          // jit_continue is 0 (a 64-bit number: both halves)
    a.branch_to(as::C_EQ, back);
    a.branch_to(as::ALWAYS, fall_back_at(state_index, false));
}

/**
 * THE WRITE BARRIER, behind a store of the reference `value` into `owner` (memory/sharp_object.h, write_barrier):
 *
 *      if(value != null && value is young && owner is old && owner is not remembered)
 *          goto told;                  // behind the blocks: gc_remember_store(owner, where it was stored)
 *
 * The collector's bits are in the 32 bits at byte 4 of an object: no generation bit set means young.
 * `owner` and `value` are the registers the store used (neither is TEMP or ADDRESS). What is told is noted down
 * (told_collector) and written by write_collector_calls.
 */
void code_writer::write_barrier(int owner, int value, const told_collector &what) {
    told_collector told = what;
    told.label = a.new_label();
    told.back = a.new_label();

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, value, 0);
    a.branch_to(as::C_EQ, told.back);
    a.memory(true, false, TEMP, value, OBJECT_COLLECTOR_OFFSET);
    test_bits(TEMP, OBJECT_GENERATION_BITS);
    a.branch_to(as::C_NE, told.back);                   // the value is not young
    a.memory(true, false, TEMP, owner, OBJECT_COLLECTOR_OFFSET);
    test_bits(TEMP, OBJECT_GENERATION_BITS);
    a.branch_to(as::C_EQ, told.back);                   // the owner is young
    test_bits(TEMP, OBJECT_REMEMBERED_BIT);
    a.branch_to(as::C_EQ, told.label);                  // not remembered yet
    a.place_label(told.back);
    collector_calls.push_back(told);
}

/**
 *      a.<reference field> = b;        and the collector is told (write_barrier)
 */
void code_writer::write_write_reference_field(value_id id) {
    const operation &o = form.of(id);
    const int owner = low_in(o.inputs[0], A.low);
    const int32_t field = (int32_t) (OBJECT_FIELDS_OFFSET + o.number);
    if(form.of(o.inputs[1]).kind == NULL_REFERENCE) {       // (null is nothing to tell of)
        a.constant(TEMP, 0);
        write_word(TEMP, owner, field);
        return;
    }
    const int value = low_in(o.inputs[1], B.low);
    write_word(value, owner, field);

    told_collector told;
    told.owner = o.inputs[0];
    told.byte = OBJECT_FIELDS_OFFSET + o.number;
    write_barrier(owner, value, told);
}

/**
 *      a[b] = c;                       an array of references; and the collector is told (write_barrier)
 * (the value first, into B: the element's address uses TEMP and ADDRESS)
 */
void code_writer::write_write_reference_element(value_id id) {
    const operation &o = form.of(id);
    int32_t offset = 0;
    if(form.of(o.inputs[2]).kind == NULL_REFERENCE) {
        a.constant(B.low, 0);
        const int base = element_of(o.inputs[0], o.inputs[1], 8, offset);
        write_word(B.low, base, offset);
        return;
    }
    const int value = low_in(o.inputs[2], B.low);
    const int base = element_of(o.inputs[0], o.inputs[1], 8, offset);
    write_word(value, base, offset);

    told_collector told;
    told.owner = o.inputs[0];
    told.byte = OBJECT_ELEMENTS_OFFSET;
    told.index = o.inputs[1];
    write_barrier(low_in(o.inputs[0], A.low), value, told);
}

/**
 * Behind the blocks: what each write barrier jumps to when the collector has to be told.
 *
 *      gc_remember_store(owner, &owner[the byte, or the element]);     then back
 * (the owner and the index are read from where they live: they are the store's own inputs, still there)
 */
void code_writer::write_collector_calls() {
    for(size_t i = 0; i < collector_calls.size(); i++) {
        const told_collector told = collector_calls[i];
        a.place_label(told.label);
        a.move(as::R0, low_in(told.owner, as::R0));
        if(told.index == NO_ID) {
            a.add_constant(as::R1, as::R0, (int32_t) told.byte);
        } else {
            const int index = low_in(told.index, as::R1);
            a.data(as::ALWAYS, as::O_ADD, false, as::R1, as::R0, index, as::LSL, 3);
            a.add_constant(as::R1, as::R1, (int32_t) told.byte);
        }
        call_cpp(reinterpret_cast<void*>(jit_rt_remember));
        a.branch_to(as::ALWAYS, told.back);
    }
}

/**
 *      v = a != null && a has a class ? the number of a's class : -1;
 *
 * An object has a class when its elements are of a class (an instance, an array of a class) or it is a string
 * (sharp_object::has_class). Both are in the first 32 bits of its header, with the class's number in the low 24.
 */
void code_writer::write_class_of(value_id id) {
    const int none = a.new_label(), done = a.new_label();
    const int object = low_in(form.of(id).inputs[0], A.low);

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, object, 0);
    a.branch_to(as::C_EQ, none);
    a.memory(true, false, B.low, object, OBJECT_CLASS_OFFSET);
    jump_unless_has_class(B.low, B.high, none);
    mask_to(A.low, B.low, (uint32_t) OBJECT_CLASS_ID_MASK);
    a.constant(A.high, 0);
    a.branch_to(as::ALWAYS, done);
    a.place_label(none);
    whole_constant(A, ~(uint64_t) 0);
    a.place_label(done);
    set_whole(id, A);
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
