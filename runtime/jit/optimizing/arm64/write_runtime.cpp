//
// THE WAY INTO THE RUNTIME (code_writer.h): what asks a C++ function.
//
//      a safe point whose thread was asked for something       the VM looks (the collector, a switch of fibers ...)
//      a reference stored into an object                       the collector is told, when an old object now points
//                                                              at a young one
//
// A C++ function uses the registers this code keeps its values in - all but the ones C++ hands back (the first four
// whole and the first eight decimal registers of the layout: code_writer.h). The others are saved around the call.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../jit_runtime.h"
#include "../../arm/arm64/arm64_machine.h"
#include "../../../memory/sharp_object.h"
#include "../../../memory/vm_stack.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

// the registers C++ may change that this code keeps values in: twelve whole, eight decimal
static const int SAVED_WHOLE = WHOLE_REGISTERS - WHOLE_KEPT_BY_CPP, SAVED_DECIMAL = DECIMAL_REGISTERS - DECIMAL_KEPT_BY_CPP;
static const int SAVED_BYTES = 8 * (SAVED_WHOLE + SAVED_DECIMAL);       // 160: sp stays a multiple of 16

/**
 * Every register of the layout that C++ may change goes onto the machine stack, below our frame - and comes back
 * from there. sp is lower in between: `lowered` says by how much, and everything that is addressed from sp
 * (memory_of a machine frame place, frame_place) counts it in.
 * `around`: the operation the call belongs to, when the call stands right where that operation does (not in a piece
 * behind the blocks). Then only the registers that hold a value needed on BOTH sides of the operation are saved.
 * NO_ID: all of them.
 */
void code_writer::save_layout_registers(value_id around) {
    a.sub(sp, sp, Imm(SAVED_BYTES));
    lowered += SAVED_BYTES;
    saved_now.assign((size_t) (SAVED_WHOLE + SAVED_DECIMAL), true);
    for(int r = 0; r < SAVED_WHOLE; r++) {
        saved_now[(size_t) r] = register_is_needed_across({ location::WHOLE_REGISTER, WHOLE_KEPT_BY_CPP + r }, around);
        if(saved_now[(size_t) r]) a.str(WHOLE_REGISTER[WHOLE_KEPT_BY_CPP + r], a64::ptr(sp, 8 * r));
    }
    for(int r = 0; r < SAVED_DECIMAL; r++) {
        saved_now[(size_t) (SAVED_WHOLE + r)] = register_is_needed_across({ location::DECIMAL_REGISTER, DECIMAL_KEPT_BY_CPP + r }, around);
        if(saved_now[(size_t) (SAVED_WHOLE + r)]) a.str(decimal_register_of(DECIMAL_KEPT_BY_CPP + r), a64::ptr(sp, 8 * (SAVED_WHOLE + r)));
    }
}

/** ... and back come the ones that were saved */
void code_writer::restore_layout_registers() {
    for(int r = 0; r < SAVED_WHOLE; r++) {
        if(saved_now[(size_t) r]) a.ldr(WHOLE_REGISTER[WHOLE_KEPT_BY_CPP + r], a64::ptr(sp, 8 * r));
    }
    for(int r = 0; r < SAVED_DECIMAL; r++) {
        if(saved_now[(size_t) (SAVED_WHOLE + r)]) a.ldr(decimal_register_of(DECIMAL_KEPT_BY_CPP + r), a64::ptr(sp, 8 * (SAVED_WHOLE + r)));
    }
    a.add(sp, sp, Imm(SAVED_BYTES));
    lowered -= SAVED_BYTES;
}

/**
 * into = the whole number or reference `id`, read while the layout's registers are saved (all of them: around =
 * NO_ID) and the arguments of a call are being put in place - which writes over some of those registers. A value
 * that lives in a saved one is read from where it was saved; one in a register C++ hands back, from there.
 */
void code_writer::saved_whole(whole_register into, value_id id) {
    const location &at = layout.of(id);
    if(at.where == location::WHOLE_REGISTER && at.number >= WHOLE_KEPT_BY_CPP)
        a.ldr(into, a64::ptr(sp, 8 * (at.number - WHOLE_KEPT_BY_CPP)));
    else if(at.where == location::WHOLE_REGISTER)
        a.mov(into, WHOLE_REGISTER[at.number]);
    else if(at.where == location::CONSTANT)
        load_constant(into, id);
    else
        a.ldr(into, memory_of(at));
}

/** call the C++ function (its arguments are in x0 .. x7, d0 .. d7 already) */
void code_writer::call_cpp(void *function) {
    constant(x16, (uint64_t) (uintptr_t) function);
    a.blr(x16);
}

/**
 * THE FIBER SAYS WHAT RUNS: before C++ that looks at the fiber is called (the collector, a switch of fibers, an
 * exception's list of callers). The first compiler's code leaves all of this unwritten while it runs, and so do we;
 * this is its make_fiber_state_right (jit/arm/arm64/arm64_machine.cpp) with what this code knows.
 *
 *      task->current = the function;  task->rom = its bytecode;  task->pc = the instruction;
 *      task->fp = its frame;  task->sp = &fp[top];  task->ptr = the object pointer;
 *      task->callFramePtr = its place in the list of callers;  task->calls = that + 2;
 *      the record of our caller, and of those above it that are not written
 * "The function" is the one the frame state is in: a callee that was built in runs, as far as the fiber can tell, as
 * if it had been called - its frame, a place of its own in the list, and the records of the calls that were never
 * made (write_built_in_callers_records).
 * (The registers of the layout must be saved already: the last two lines may call C++ and use the scratch registers.)
 */
void code_writer::make_fiber_right(const frame_state &state) {
    const built_function &in = form.functions[(size_t) state.of_function];
    constant(x16, (uint64_t) (uintptr_t) in.function);
    a.str(x16, memory(TASK, offsetof(fiber, current), 8));
    constant(x16, (uint64_t) (uintptr_t) in.function->bytecode);
    a.str(x16, memory(TASK, offsetof(fiber, rom), 8));
    constant(x16, (uint64_t) (uintptr_t) (in.function->bytecode + state.pc));
    a.str(x16, memory(TASK, offsetof(fiber, pc), 8));
    constant(x16, (uint64_t) (sizeof(stack_item) * in.first_slot));
    a.add(x16, FRAME, x16);
    a.str(x16, memory(TASK, offsetof(fiber, fp), 8));
    constant(x16, (uint64_t) (sizeof(stack_item) * state.top));
    a.add(x16, FRAME, x16);
    a.str(x16, memory(TASK, offsetof(fiber, sp), 8));
    a.str(POINTER, memory(TASK, offsetof(fiber, ptr), 8));

    a.ldr(x16.w(), frame_place(armjit::ARM64_FRAME_CALL_INDEX, 4));
    a.ubfx(x16, x16, Imm(0), Imm(31));                  // our index + 1
    a.add(x16, x16, Imm(form.depth_of(state.of_function)));
    a.sub(x16, x16, Imm(1));
    a.str(x16, memory(TASK, offsetof(fiber, callFramePtr), 8));
    a.add(x16, x16, Imm(2));
    a.str(x16, memory(TASK, offsetof(fiber, calls), 8));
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
 * The layout's registers are saved around the call and hold what they held: objects never move, so a reference in a
 * register is still right - and it was in the fiber's stack while the collector looked (register_allocator.cpp,
 * check_the_collector_sees).
 */
void code_writer::let_the_vm_look(int state_index, const Label &back) {
    const frame_state &state = form.states[(size_t) state_index];
    write_state_to_memory(state);
    save_layout_registers();
    make_fiber_right(state);
    a.mov(x0, THREAD);
    call_cpp(reinterpret_cast<void*>(jit_rt_safepoint));
    restore_layout_registers();
    a.cbz(x0, back);                    // jit_continue is 0
    a.b(fall_back_at(state_index, false));
}

/**
 * THE WRITE BARRIER, behind a store of the reference `value` into `owner` (memory/sharp_object.h, write_barrier):
 *
 *      if(value != null && value is young && owner is old && owner is not remembered)
 *          goto told;                  // behind the blocks: gc_remember_store(owner, where it was stored)
 *
 * The collector's bits are in the 32 bits at byte 4 of an object: no generation bit set means young.
 * `owner` and `value` are the registers the store used (neither is x16 or x17). What is told is noted down
 * (told_collector) and written by write_collector_calls.
 */
void code_writer::write_barrier(whole_register owner, whole_register value, const told_collector &what) {
    told_collector told = what;
    told.label = a.newLabel();
    told.back = a.newLabel();

    a.cbz(value, told.back);
    constant(x17, (uint64_t) OBJECT_GENERATION_BITS);
    a.ldr(x16.w(), a64::ptr(value, OBJECT_COLLECTOR_OFFSET));
    a.tst(x16.w(), x17.w());
    a.b_ne(told.back);                          // the value is not young
    a.ldr(x16.w(), a64::ptr(owner, OBJECT_COLLECTOR_OFFSET));
    a.tst(x16.w(), x17.w());
    a.b_eq(told.back);                          // the owner is young
    constant(x17, (uint64_t) OBJECT_REMEMBERED_BIT);
    a.tst(x16.w(), x17.w());
    a.b_eq(told.label);                         // not remembered yet
    a.bind(told.back);
    collector_calls.push_back(told);
}

/**
 *      a.<reference field> = b;        and the collector is told (write_barrier)
 */
void code_writer::write_write_reference_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register owner = whole_in(o.inputs[0], x0);
    if(form.of(o.inputs[1]).kind == NULL_REFERENCE) {       // (null is nothing to tell of)
        a.str(xzr, memory(owner, OBJECT_FIELDS_OFFSET + o.number, 8));
        return;
    }
    const whole_register value = whole_in(o.inputs[1], x9);
    a.str(value, memory(owner, OBJECT_FIELDS_OFFSET + o.number, 8));

    told_collector told;
    told.owner = o.inputs[0];
    told.byte = OBJECT_FIELDS_OFFSET + o.number;
    write_barrier(owner, value, told);
}

/**
 *      a[b] = c;                       an array of references; and the collector is told (write_barrier)
 */
void code_writer::write_write_reference_element(value_id id) {
    const operation &o = form.of(id);
    if(form.of(o.inputs[2]).kind == NULL_REFERENCE) {
        a.str(xzr, element_of(o.inputs[0], o.inputs[1], 8));
        return;
    }
    const whole_register value = whole_in(o.inputs[2], x9);
    a.str(value, element_of(o.inputs[0], o.inputs[1], 8));

    told_collector told;
    told.owner = o.inputs[0];
    told.byte = OBJECT_ELEMENTS_OFFSET;
    told.index = o.inputs[1];
    write_barrier(whole_in(o.inputs[0], x0), value, told);
}

/**
 * Behind the blocks: what each write barrier jumps to when the collector has to be told.
 *
 *      gc_remember_store(owner, &owner[the byte, or the element]);     then back
 */
void code_writer::write_collector_calls() {
    for(const told_collector &told : collector_calls) {
        a.bind(told.label);
        save_layout_registers();
        saved_whole(x0, told.owner);
        if(told.index == NO_ID) {
            constant(x16, (uint64_t) told.byte);
            a.add(a64::x1, x0, x16);
        } else {
            saved_whole(x9, told.index);
            a.add(a64::x1, x0, x9, a64::lsl(3));
            a.add(a64::x1, a64::x1, Imm(told.byte));
        }
        call_cpp(reinterpret_cast<void*>(jit_rt_remember));
        restore_layout_registers();
        a.b(told.back);
    }
}

/**
 *      v = a != null && a has a class ? the number of a's class : -1;
 *
 * An object has a class when its elements are of a class (an instance, an array of a class) or it is a string
 * (sharp_object::has_class). Both are in the first 32 bits of its header, with the class's number in the low 24.
 */
void code_writer::write_class_of(value_id id) {
    Label none = a.newLabel(), done = a.newLabel();
    const whole_register object = whole_in(form.of(id).inputs[0], x0);

    a.cbz(object, none);
    a.ldr(x9.w(), a64::ptr(object, OBJECT_CLASS_OFFSET));
    jump_unless_has_class(x9, x10, none);
    constant(x16, (uint64_t) OBJECT_CLASS_ID_MASK);
    a.and_(x0, x9, x16);
    a.b(done);
    a.bind(none);
    constant(x0, ~(uint64_t) 0);
    a.bind(done);
    set_whole(id, x0);
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
