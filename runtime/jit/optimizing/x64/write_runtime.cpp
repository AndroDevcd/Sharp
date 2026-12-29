//
// THE RARE WAY INTO THE RUNTIME (code_writer.h): operations that are written out in full for the usual case and ask a
// C++ function for the rest.
//
//      a reference stored into an object       the collector is told, when an old object now points at a young one
//      a decimal made a whole number           the processor's own conversion; the runtime for what it cannot convert
//
// The C++ functions asked here run no Sharp code, do not collect and do not throw. So nothing has to be written to
// the fiber - but a C++ function uses the registers this code keeps its values in. The call stands behind the blocks,
// with every such register saved around it (call_runtime_keeping_registers), and the usual case pays nothing.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../jit_runtime.h"
#include "../../x64/x64_generator.h"
#include "../../../memory/sharp_object.h"
#include "../../../memory/vm_stack.h"
#include "../../../multitasking/fiber/fiber.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

// the registers C++ may change that this code keeps values in: six whole (rbx is kept by C++), ten decimal
static const int SAVED_WHOLE = 6, SAVED_DECIMAL = DECIMAL_REGISTERS;
static const int SAVED_BYTES = 8 * (SAVED_WHOLE + SAVED_DECIMAL);       // 128: rsp stays a multiple of 16
#ifdef _WIN32
static const int ROOM_FOR_CPP = 32;     // (the 32 bytes Windows wants above every call)
#else
static const int ROOM_FOR_CPP = 0;
#endif

/**
 * Every register of the layout that C++ may change goes onto the machine stack, below our frame - and comes back
 * from there. rsp is lower in between: `lowered` says by how much, and everything that is addressed from rsp
 * (memory_of a machine frame place, first_compilers_frame) counts it in.
 */
/**
 * `around`: the operation the call belongs to, when the call stands right where that operation does (not in a piece
 * behind the blocks). Then only the registers that hold a value needed on BOTH sides of the operation are saved -
 * in a loop of whole numbers that is two or three, not sixteen. NO_ID: all of them.
 */
void code_writer::save_layout_registers(value_id around) {
    a.sub(x86::rsp, SAVED_BYTES + ROOM_FOR_CPP);
    lowered += SAVED_BYTES + ROOM_FOR_CPP;
    saved_now.assign((size_t) (SAVED_WHOLE + SAVED_DECIMAL), true);
    for(int r = 0; r < SAVED_WHOLE; r++) {
        saved_now[(size_t) r] = register_is_needed_across({ location::WHOLE_REGISTER, r }, around);
        if(saved_now[(size_t) r]) a.mov(x86::qword_ptr(x86::rsp, ROOM_FOR_CPP + 8 * r), WHOLE_REGISTER[r]);
    }
    for(int r = 0; r < SAVED_DECIMAL; r++) {
        saved_now[(size_t) (SAVED_WHOLE + r)] = register_is_needed_across({ location::DECIMAL_REGISTER, r }, around);
        if(saved_now[(size_t) (SAVED_WHOLE + r)]) a.movsd(x86::qword_ptr(x86::rsp, ROOM_FOR_CPP + 8 * (SAVED_WHOLE + r)), x86::xmm(2 + r));
    }
}

/** ... and back come the ones that were saved */
void code_writer::restore_layout_registers() {
    for(int r = 0; r < SAVED_WHOLE; r++) {
        if(saved_now[(size_t) r]) a.mov(WHOLE_REGISTER[r], x86::qword_ptr(x86::rsp, ROOM_FOR_CPP + 8 * r));
    }
    for(int r = 0; r < SAVED_DECIMAL; r++) {
        if(saved_now[(size_t) (SAVED_WHOLE + r)]) a.movsd(x86::xmm(2 + r), x86::qword_ptr(x86::rsp, ROOM_FOR_CPP + 8 * (SAVED_WHOLE + r)));
    }
    a.add(x86::rsp, SAVED_BYTES + ROOM_FOR_CPP);
    lowered -= SAVED_BYTES + ROOM_FOR_CPP;
}

/**
 * into = the whole number or reference `id`, read while the layout's registers are saved: a value that lives in one
 * of them is read from where that was saved.
 */
void code_writer::saved_whole(whole_register into, value_id id) {
    const location &at = layout.of(id);
    if(at.where == location::WHOLE_REGISTER && at.number < SAVED_WHOLE)
        a.mov(into, x86::qword_ptr(x86::rsp, ROOM_FOR_CPP + 8 * at.number));
    else if(at.where == location::WHOLE_REGISTER)
        a.mov(into, WHOLE_REGISTER[at.number]);                 // (rbx: C++ keeps it, it was not saved)
    else if(at.where == location::CONSTANT)
        load_constant(into, id);
    else
        a.mov(into, memory_of(at));
}

/**
 * THE FIBER SAYS WHAT RUNS: before C++ that looks at the fiber is called (the collector, a switch of fibers, an
 * exception's list of callers). The first compiler's code leaves all of this unwritten while it runs, and so do we;
 * this is its save_frame_state and save_stack_registers (jit/x64/x64_generator.cpp) in our registers.
 *
 *      task->current = the function;  task->rom = its bytecode;  task->pc = the instruction;
 *      task->fp = its frame;  task->sp = &fp[top];  task->ptr = the object pointer;
 *      task->callFramePtr = its place in the list of callers;  task->calls = that + 2;
 *      the record of our caller, and of those above it that are not written
 * "The function" is the one the frame state is in: a callee that was built in runs, as far as the fiber can tell, as
 * if it had been called - its frame, a place of its own in the list, and the records of the calls that were never
 * made (write_built_in_callers_records).
 * (The registers of the layout must be saved already: the last two lines may call C++ and use rcx and rdx.)
 */
void code_writer::make_fiber_right(const frame_state &state) {
    const built_function &in = form.functions[(size_t) state.of_function];
    a.mov(rax, (uint64_t) in.function);
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, current)), rax);
    a.mov(rax, (uint64_t) in.function->bytecode);
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, rom)), rax);
    a.mov(rax, (uint64_t) (in.function->bytecode + state.pc));
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, pc)), rax);
    a.lea(rax, x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * in.first_slot)));
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, fp)), rax);
    a.lea(rax, x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * state.top)));
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, sp)), rax);
    a.mov(rax, pointer_place());
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, ptr)), rax);
    a.movsxd(rax, first_compilers_frame(x64jit::FRAME_INDEX, 4));
    a.add(rax, form.depth_of(state.of_function));
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, callFramePtr)), rax);
    a.add(rax, 2);
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, calls)), rax);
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
#ifdef _WIN32
    a.mov(x86::rcx, THREAD);
#else
    a.mov(x86::rdi, THREAD);
#endif
    a.mov(rax, (uint64_t) reinterpret_cast<void*>(jit_rt_safepoint));
    a.call(rax);
    restore_layout_registers();
    a.test(x86::eax, x86::eax);                 // jit_continue is 0
    a.jz(back);
    a.jmp(fall_back_at(state_index, false));
}

/**
 * THE WRITE BARRIER, behind a store of the reference `value` into `owner` (memory/sharp_object.h, write_barrier):
 *
 *      if(value != null && value is young && owner is old && owner is not remembered)
 *          goto told;                  // behind the blocks: gc_remember_store(owner, where it was stored)
 *
 * The collector's bits are in the 32 bits at byte 4 of an object: no generation bit set means young.
 * `owner` and `value` are the registers the store used. What is told is noted down (told_collector) and written by
 * write_collector_calls.
 */
void code_writer::write_barrier(whole_register owner, whole_register value, const told_collector &what) {
    told_collector told = what;
    told.label = a.newLabel();
    told.back = a.newLabel();

    note_what_comes("(must the collector be told?)");
    a.test(value, value);
    a.jz(told.back);
    a.test(x86::dword_ptr(value, OBJECT_COLLECTOR_OFFSET), OBJECT_GENERATION_BITS);
    a.jnz(told.back);                           // the value is not young
    a.test(x86::dword_ptr(owner, OBJECT_COLLECTOR_OFFSET), OBJECT_GENERATION_BITS);
    a.jz(told.back);                            // the owner is young
    a.test(x86::dword_ptr(owner, OBJECT_COLLECTOR_OFFSET), OBJECT_REMEMBERED_BIT);
    a.jz(told.label);                           // not remembered yet
    a.bind(told.back);
    collector_calls.push_back(told);
}

/**
 *      a.<reference field> = b;        and the collector is told (write_barrier)
 */
void code_writer::write_write_reference_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register owner = whole_in(o.inputs[0], rax);
    const x86::Mem field = x86::qword_ptr(owner, OBJECT_FIELDS_OFFSET + (int32_t) o.number);
    if(form.of(o.inputs[1]).kind == NULL_REFERENCE) { a.mov(field, 0); return; }     // (null is nothing to tell of)

    const whole_register value = whole_in(o.inputs[1], rdx);
    a.mov(field, value);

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
    x86::Mem element = element_of(o.inputs[0], o.inputs[1], 8, rdx, rax);
    element.setSize(8);
    if(form.of(o.inputs[2]).kind == NULL_REFERENCE) { a.mov(element, 0); return; }

    const whole_register value = whole_in(o.inputs[2], rcx);
    a.mov(element, value);

    told_collector told;
    told.owner = o.inputs[0];
    told.byte = OBJECT_ELEMENTS_OFFSET;
    told.index = o.inputs[1];
    write_barrier(whole_in(o.inputs[0], rax), value, told);
}

/**
 * Behind the blocks: what each write barrier jumps to when the collector has to be told.
 *
 *      gc_remember_store(owner, &owner[the byte, or the element]);     then back
 */
void code_writer::write_collector_calls() {
    for(const told_collector &told : collector_calls) {
        a.bind(told.label);
        call_runtime_keeping_registers(reinterpret_cast<void*>(jit_rt_remember), [&] {
            saved_whole(FIRST_ARGUMENT, told.owner);
            if(told.index == NO_ID) {
                a.lea(SECOND_ARGUMENT, x86::qword_ptr(FIRST_ARGUMENT, (int32_t) told.byte));
            } else {
                saved_whole(rax, told.index);
                a.lea(SECOND_ARGUMENT, x86::qword_ptr(FIRST_ARGUMENT, rax, 3, (int32_t) told.byte));
            }
        });
        a.jmp(told.back);
    }
}

/**
 *      v = decimal_to_integer(a);          (stdimports.h: toward zero; "not a number" 0; too large the largest ...)
 *
 *      rax = the processor's conversion of a;
 *      if(rax == 0x8000000000000000) rax = jit_rt_decimal_to_integer(a);       // its "cannot convert": the runtime answers
 *      v = rax;
 * (`cmp rax, 1` overflows for that one number only.)
 */
void code_writer::write_decimal_to_whole(value_id id) {
    const decimal_register from = decimal_in(form.of(id).inputs[0], xmm0);
    if(from.id() != xmm0.id()) a.movaps(xmm0, from);

    Label converted = a.newLabel();
    a.cvttsd2si(rax, xmm0);
    a.cmp(rax, 1);
    a.jno(converted);
    call_runtime_keeping_registers(reinterpret_cast<void*>(jit_rt_decimal_to_integer), [] {}, id);      // (a is in xmm0 already)
    a.bind(converted);
    set_whole(id, rax);
}

/**
 *      v = a != null && a has a class ? the number of a's class : -1;
 *
 * An object has a class when its elements are of a class (an instance, an array of a class) or it is a string
 * (sharp_object::has_class). Both are in the first 32 bits of its header, with the class's number in the low 24.
 */
void code_writer::write_class_of(value_id id) {
    Label none = a.newLabel(), has = a.newLabel(), done = a.newLabel();
    const whole_register object = whole_in(form.of(id).inputs[0], rax);

    a.test(object, object);
    a.jz(none);
    a.mov(x86::eax, x86::dword_ptr(object, OBJECT_CLASS_OFFSET));
    a.mov(x86::ecx, x86::eax);
    a.shr(x86::ecx, OBJECT_ELEMENT_TYPE_SHIFT);
    a.mov(x86::edx, x86::ecx);
    a.and_(x86::edx, OBJECT_ELEMENT_TYPE_MASK);
    a.cmp(x86::edx, (int) type_class);
    a.je(has);
    a.shr(x86::ecx, OBJECT_KIND_SHIFT - OBJECT_ELEMENT_TYPE_SHIFT);
    a.and_(x86::ecx, OBJECT_KIND_MASK);
    a.cmp(x86::ecx, (int) object_kind::string);
    a.jne(none);
    a.bind(has);
    a.and_(x86::eax, OBJECT_CLASS_ID_MASK);
    a.jmp(done);
    a.bind(none);
    a.mov(rax, -1);
    a.bind(done);
    set_whole(id, rax);
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
