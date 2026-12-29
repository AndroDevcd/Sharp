//
// CALLS (code_writer.h): a call of another Sharp function, made the way the first compiler's code makes its direct
// calls (jit/arm/opcode/direct_calls.cpp) - the callee may be that code or optimized code, and neither can tell who
// called.
//
//      CALL f
//
//          if(f has no machine code yet  ||  the fiber's stack, its list of callers                    can_call_from_here
//                  or the thread's machine stack has no room)  fall back;      // the first compiler's code makes the call
//          the fiber's stack and the register array = the frame state;                                 write_state_to_memory
//          the registers that are needed behind the call -> the machine frame                          keep_registers_across_call
//          frame.fp_below_sp = how far the calling function's fp is below sp;      // the walk finds its fp with it
//          the record of this call: left for later, or written now (see below)
//          x22 = f's frame;  x23 = f's stack top;  x17 = the call's index + 1
//          code = f's direct door();
//          if(code != JIT_OK) goto the first compiler's "call not finished";                           (an exception, a switch)
//          x22 = our frame again;  those registers <- the machine frame
//
// THE WHOLE FRAME STATE IS IN MEMORY WHEN THE CALL IS MADE. That is what lets the first compiler's code take over at
// any moment: when the callee throws or the fiber is switched out inside it, our part of the machine frame is dropped
// and its code goes on from the fiber's memory alone. The callee uses every register this code uses; a value that is
// needed on both sides of the call and lives in a register waits in the machine frame meanwhile.
//
// THE LIST OF CALLERS. The first compiler's code on ARM64 writes the record of a call late - when a stack trace, an
// exception or the collector asks for it - by walking the machine frames (jit/arm/arm64/arm64_machine.cpp, "THE LIST
// OF CALLERS IS BEHIND"), and so does this code: every call it makes is registered by the address the callee returns
// to, with this code's own frame length, and its frame starts like a body's - the walk reads it like any other.
// A CALL MADE FROM A CALLEE THAT WAS BUILT IN (form.h, built_function) is a call the callee makes, as far as the
// rest of the VM can see, and the list of callers has the records of the calls that were never made - ours of the
// callee, and so on down - before the record of this one. The call is registered with what those records hold
// (writer_plans, built_in_callers_of), and the walk writes them with the record of the call itself.
// A record is written AT ONCE for a call the first compiler would write at once (the callee's own code enters the
// VM: the record is read every time) - after our own caller's record (write_own_callers_record: a written record
// with an unwritten one above it would end the walk too early) and those of the calls that were never made
// (write_built_in_callers_records).
// When a call made from a built-in callee does not finish, or the code falls back inside one, the first compiler's
// code of the CALLEE takes over, and needs the machine frames of those calls too (make_machine_frames_of_built_in).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../arm/arm_generator.h"
#include "../../arm/arm64/arm64_machine.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

static const int SLOT_BYTES = (int) sizeof(stack_item);
// the first compiler's body frame (arm64_machine.h), in bytes from its start
static const int KEPT_AT = armjit::ARM64_FRAME_SLOTS + 8 * armjit::FRAME_KEPT;
static const int FP_BELOW_SP_AT = armjit::ARM64_FRAME_SLOTS + 8 * armjit::FRAME_FP_BELOW_SP;
static const int FRAME_DIRECT_AT = armjit::ARM64_FRAME_SLOTS + 8 * armjit::FRAME_DIRECT;
static const int STATE_RIGHT_AT = armjit::ARM64_FRAME_STATE_RIGHT;
static const int CALL_INDEX_AT = armjit::ARM64_FRAME_CALL_INDEX;

/** is the callee's machine code there for certain - now, while this code is written? (it is never taken away) */
static bool has_machine_code_now(const sharp_function *callee, const sharp_function *caller) {
    return callee == caller || (callee->isHighFrequency && callee->jfunc != nullptr && callee->jfunc->directEntry != nullptr);
}

/**
 * The tests before a call - any of them failing falls back, and the first compiler's code makes the call:
 *
 *      if(!callee->isHighFrequency) fall back;                             // no machine code yet (not asked when known)
 *      if(&fp[top + callee->stackSize - 1] >= task->growAt) fall back;     // the fiber's stack would have to grow
 *      if(our index + place >= task->frameSize) fall back;                 // the list of callers would have to grow
 *      if(sp < thread->nativeStackFloor) fall back;                        // the machine stack is nearly used up
 * `place`: how far below ours the callee's place in the list of callers is (1, and 1 more for every caller of the
 * calling function that was built in).
 */
void code_writer::can_call_from_here(const sharp_function *callee, int top, int place, const Label &fall_back) {
    if(!has_machine_code_now(callee, form.function)) {
        constant(x16, (uint64_t) (uintptr_t) callee);
        a.ldrb(x17.w(), a64::ptr(x16, offsetof(sharp_function, isHighFrequency)));
        a.cbz(x17.w(), fall_back);
    }
    constant(x16, (uint64_t) (SLOT_BYTES * (top + callee->stackSize - 1)));
    a.add(x16, FRAME, x16);
    a.ldr(x17, memory(TASK, offsetof(fiber, growAt), 8));
    a.cmp(x16, x17);
    a.b_hs(fall_back);

    a.ldr(x16.w(), frame_place(CALL_INDEX_AT, 4));
    a.ubfx(x16, x16, Imm(0), Imm(31));                  // our index + 1
    a.add(x16, x16, Imm(place - 1));
    a.ldr(x17, memory(TASK, offsetof(fiber, frameSize), 8));
    a.cmp(x16, x17);
    a.b_hs(fall_back);

    a.ldr(x16, memory(THREAD, offsetof(sharp_thread, nativeStackFloor), 8));
    a.mov(x17, sp);
    a.cmp(x17, x16);
    a.b_lo(fall_back);
}

/**
 *      GUARD_ROOM_FOR_CALLERS      if(our index + `number` >= task->frameSize) fall back;
 * Before a callee that was built in: the list of callers must have room for the calls that are not made, for the
 * time a record of one of them is written.
 */
void code_writer::write_room_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    a.ldr(x16.w(), frame_place(CALL_INDEX_AT, 4));
    a.ubfx(x16, x16, Imm(0), Imm(31));                  // our index + 1
    constant(x17, (uint64_t) (o.number - 1));
    a.add(x16, x16, x17);
    a.ldr(x17, memory(TASK, offsetof(fiber, frameSize), 8));
    a.cmp(x16, x17);
    a.b_hs(fall_back_at(o.state));
}

/**
 *      if(!frame.recorded) arm64_fill_frames(task, our frame, the outermost function, fp, the frame's bytes);
 * The record of OUR caller, and of those above it that are not written (see the top of this file). A C++ call: every
 * register C++ may change is lost - whoever asks for this has nothing in them (the layout's registers are saved, or
 * wait in the machine frame).
 */
void code_writer::write_own_callers_record() {
    Label recorded = a.newLabel();
    a.ldr(x9.w(), frame_place(CALL_INDEX_AT, 4));
    constant(x16, armjit::ARM64_RECORDED);
    a.tst(x9.w(), x16.w());
    a.b_ne(recorded);
    a.mov(x0, TASK);
    a.add(a64::x1, sp, Imm(lowered));
    constant(a64::x2, (uint64_t) (uintptr_t) form.function);
    a.mov(a64::x3, FRAME);
    constant(a64::x4, (uint64_t) frame_bytes());
    call_cpp(reinterpret_cast<void*>(armjit::arm64_fill_frames));
    a.bind(recorded);
}

/**
 * One record of the fiber's list of callers, as prepare_method() writes it: how a callee gets back to `caller`.
 *
 *      frame *record = task->frames + (our index + place);
 *      record->returnAddress = caller;   record->pc = the calling instruction (its last word);
 *      record->fp = the caller's frame;  record->sp = &fp[sp_slot];        // both in slots from the stack's start
 *      record->native = true;
 * `caller_first_slot`, `sp_slot`: frame slots of the outermost function. Uses x9, x10, x11, x16.
 */
void code_writer::write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot) {
    a.ldr(x9.w(), frame_place(CALL_INDEX_AT, 4));
    a.ubfx(x9, x9, Imm(0), Imm(31));                    // our index + 1
    a.add(x9, x9, Imm(place - 1));
    constant(x16, (uint64_t) sizeof(::frame));
    a.mul(x16, x9, x16);
    a.ldr(x10, memory(TASK, offsetof(fiber, frames), 8));
    a.add(x10, x10, x16);                               // the record
    a.ldr(x11, memory(TASK, offsetof(fiber, stack), 8));

    constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * sp_slot));
    a.add(x16, FRAME, x16);
    a.sub(x16, x16, x11);
    a.asr(x16, x16, Imm(4));                            // bytes -> slots
    a.str(x16, memory(x10, offsetof(::frame, sp), 8));
    constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * caller_first_slot));
    a.add(x16, FRAME, x16);
    a.sub(x16, x16, x11);
    a.asr(x16, x16, Imm(4));
    a.str(x16, memory(x10, offsetof(::frame, fp), 8));
    constant(x16, (uint64_t) caller->address);
    a.str(x16.w(), memory(x10, offsetof(::frame, returnAddress), 4));
    constant(x16, (uint64_t) (uintptr_t) (caller->bytecode + call_pc));
    a.str(x16, memory(x10, offsetof(::frame, pc), 8));
    constant(x16, 1);
    a.strb(x16.w(), memory(x10, offsetof(::frame, native), 1));
}

/**
 * The records of the calls that were built in, on the way down to function `of_function` of the form:
 *
 *      for each of them, outermost first:      the record of "its caller calls it"         (write_call_record)
 * - where the call stood and how the stack stood there is in the caller's frame state at the call (call_state).
 * Nothing for the outermost function: its own caller's record is not ours to make (write_own_callers_record).
 */
void code_writer::write_built_in_callers_records(int of_function) {
    std::vector<int> on_the_way;
    for(int at = of_function; at > 0; at = form.functions[(size_t) at].caller) on_the_way.insert(on_the_way.begin(), at);

    for(int which : on_the_way) {
        const built_function &callee = form.functions[(size_t) which];
        const built_function &caller = form.functions[(size_t) callee.caller];
        const frame_state &at_call = form.states[(size_t) callee.call_state];
        write_call_record(form.depth_of(which), caller.function, caller.first_slot,
                          at_call.pc + callee.call_words - 1, at_call.top - (int) callee.function->spOffset);
    }
}

/**
 * Every register that holds a value needed on both sides of call `id` is put where it waits (writer_plans:
 * waits_across_call - a frame slot the callee cannot reach, or the register's place in the machine frame:
 * layout.place_while_called) - or, `back`, read from there again.
 */
void code_writer::keep_registers_across_call(value_id id, bool back) {
    for(int r = 0; r < WHOLE_REGISTERS; r++) {
        const location the_register = { location::WHOLE_REGISTER, r };
        if(!register_is_needed_across(the_register, id)) continue;
        const location waits = waits_across_call(the_register, layout.place_while_called(the_register), id);
        if(back) a.ldr(WHOLE_REGISTER[r], memory_of(waits));
        else if(waits.where == location::MACHINE_FRAME) a.str(WHOLE_REGISTER[r], memory_of(waits));
    }
    for(int r = 0; r < DECIMAL_REGISTERS; r++) {
        const location the_register = { location::DECIMAL_REGISTER, r };
        if(!register_is_needed_across(the_register, id)) continue;
        const location waits = waits_across_call(the_register, layout.place_while_called(the_register), id);
        if(back) a.ldr(decimal_register_of(r), memory_of(waits));
        else if(waits.where == location::MACHINE_FRAME) a.str(decimal_register_of(r), memory_of(waits));
    }
}

/**
 *      CALL f                          the call of f                                           write_call_of
 *      CALL, by the class of a         (a virtual call that has met several classes: form.h, ways_of_call)
 *
 *          if(a == null || a has no class) fall back;
 *          if(a's class == the first way's)        the call of that way's function;
 *          else if(a's class == the second way's)  the call of that one's;     ...
 *          else fall back;                         // a class this call has not met: the first compiler's code looks it up
 * Each way is the whole call (write_call_of), one behind the other.
 */
void code_writer::write_call(value_id id) {
    const operation &o = form.of(id);
    const auto by_class = form.ways_of_call.find(id);
    if(by_class == form.ways_of_call.end()) { write_call_of(id, vm.methods + o.number); return; }

    const std::vector<call_way> &ways_of_it = by_class->second;
    const Label back = fall_back_at(o.state);
    Label done = a.newLabel();
    std::vector<Label> way_labels;

    const whole_register object = whole_in(o.inputs[0], x0);
    a.cbz(object, back);
    a.ldr(x9.w(), a64::ptr(object, OBJECT_CLASS_OFFSET));
    jump_unless_has_class(x9, x10, back);
    constant(x16, (uint64_t) OBJECT_CLASS_ID_MASK);
    a.and_(x9.w(), x9.w(), x16.w());
    for(const call_way &way : ways_of_it) {
        way_labels.push_back(a.newLabel());
        constant(x16, (uint64_t) way.class_address);
        a.cmp(x9.w(), x16.w());
        a.b_eq(way_labels.back());
    }
    a.b(back);

    for(size_t i = 0; i < ways_of_it.size(); i++) {
        a.bind(way_labels[i]);
        write_call_of(id, vm.methods + ways_of_it[i].function_address);
        if(i + 1 < ways_of_it.size()) a.b(done);
    }
    a.bind(done);
}

/** the whole call of `callee`, for the CALL `id`: see the top of this file */
void code_writer::write_call_of(value_id id, const sharp_function *callee) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];
    const built_function &calling = form.functions[(size_t) state.of_function];
    const int top = state.top;
    const int callee_frame_slot = top - (int) callee->fpOffset;         // where the callee's frame starts in ours
    const int place = form.depth_of(state.of_function) + 1;             // the callee's place in the list of callers, from ours
    const Int call_pc = state.pc + o.detail - 1;                        // the calling instruction's last word
    const bool record_now = armjit::arm_call_writes_record(callee);

    can_call_from_here(callee, top, place, fall_back_at(o.state));
    write_state_to_memory(state);
    keep_registers_across_call(id, false);                              // (before the records: writing those may call C++)

    constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * (top - calling.first_slot)));
    a.str(x16, frame_place(FP_BELOW_SP_AT));

    // x17 = the callee's index + 1 - and "recorded" when its record is written here (the callee's frame keeps it)
    if(record_now) {
        write_own_callers_record();
        write_built_in_callers_records(state.of_function);
        write_call_record(place, calling.function, calling.first_slot, call_pc, top - (int) callee->spOffset);
    }
    a.ldr(x17.w(), frame_place(CALL_INDEX_AT, 4));
    a.ubfx(x17, x17, Imm(0), Imm(31));                  // our index + 1
    a.add(x17.w(), x17.w(), Imm(place));
    if(record_now) {
        constant(x16, armjit::ARM64_RECORDED);
        a.orr(x17.w(), x17.w(), x16.w());
    }

    // the callee's frame, as a direct door expects it: x22 its fp, x23 its stack top (x24 is where the state put it)
    constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * (top + (int) callee->frameStackOffset)));
    a.add(STACK_TOP, FRAME, x16);
    if(callee_frame_slot != 0) {
        constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * callee_frame_slot));
        a.add(FRAME, FRAME, x16);
    }
    if(has_machine_code_now(callee, form.function)) {
        constant(x16, (uint64_t) (uintptr_t) callee->jfunc->directEntry);
    } else {
        constant(x16, (uint64_t) (uintptr_t) callee);
        a.ldr(x16, memory(x16, offsetof(sharp_function, jfunc), 8));
        a.ldr(x16, memory(x16, offsetof(jit_compiled_function, directEntry), 8));
    }
    a.blr(x16);
    call_site site;                             // right behind the call: where the callee returns to
    site.behind = a.newLabel();
    site.function = calling.function;
    site.pc = call_pc;
    site.first_slot = calling.first_slot;
    site.built_in_callers = built_in_callers_of(state.of_function);
    a.bind(site.behind);
    call_sites.push_back(site);

    a.cbnz(x0.w(), call_not_finished_in(state.of_function));
    // back: x22 holds the callee's frame, wherever the fiber's stack is now - ours is the same distance below it
    if(callee_frame_slot != 0) {
        constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * callee_frame_slot));
        a.sub(FRAME, FRAME, x16);
    }
    keep_registers_across_call(id, true);
}

/** the label of "a call made by function `of_function` of the form did not finish" (write_calls_not_finished) */
Label code_writer::call_not_finished_in(int of_function) {
    if(call_not_finished.size() < form.functions.size()) call_not_finished.resize(form.functions.size());
    if(!call_not_finished[(size_t) of_function].isValid()) call_not_finished[(size_t) of_function] = a.newLabel();
    return call_not_finished[(size_t) of_function];
}

/**
 * THE MACHINE FRAMES OF THE CALLS THAT WERE BUILT IN, on the way down to function `of_function` of the form - made
 * when the first compiler's code of that function takes over (a fall back, a call that did not finish). Its code
 * will return, one day, to its caller's code, and that to its caller's: each needs the body frame a real call would
 * have left. sp is at the outermost function's body frame (our own part is gone: take_own_part_off).
 *
 *      for each built-in function on the way, outermost first:
 *          its caller's frame (at sp):     fp_below_sp = how far the caller's fp is below its sp at the call;
 *                                          kept = the function      (a call of a function found at run time reads it)
 *          a body frame of its own below:  x30 = where it returns to in its caller's code  (jit_compiled_function::
 *                                          afterCallTable);  direct = 1;  state_right = 0;
 *                                          call_index = the caller's + 1, not "recorded"
 * Those return addresses are call sites the first compiler registered: the walk writes the records of these frames
 * like those of any real call.
 */
void code_writer::make_machine_frames_of_built_in(int of_function) {
    std::vector<int> on_the_way;
    for(int at = of_function; at > 0; at = form.functions[(size_t) at].caller) on_the_way.insert(on_the_way.begin(), at);

    for(int which : on_the_way) {
        const built_function &callee = form.functions[(size_t) which];
        const built_function &caller = form.functions[(size_t) callee.caller];
        const frame_state &at_call = form.states[(size_t) callee.call_state];

        constant(x16, (uint64_t) (int64_t) (SLOT_BYTES * (at_call.top - caller.first_slot)));
        a.str(x16, a64::ptr(sp, FP_BELOW_SP_AT));
        constant(x16, (uint64_t) (uintptr_t) callee.function);
        a.str(x16, a64::ptr(sp, KEPT_AT));
        a.ldr(x17.w(), a64::ptr(sp, CALL_INDEX_AT));
        a.ubfx(x17, x17, Imm(0), Imm(31));
        a.add(x17.w(), x17.w(), Imm(1));

        constant(x16, (uint64_t) (uintptr_t) caller.function->jfunc->afterCallTable[at_call.pc]);
        a.sub(sp, sp, Imm((int) callee.function->jfunc->bodyFrameBytes));
        a.stp(a64::x29, x16, a64::ptr(sp));
        a.str(x17.w(), a64::ptr(sp, CALL_INDEX_AT));
        a.str(wzr, a64::ptr(sp, STATE_RIGHT_AT));
        constant(x16, 1);
        a.str(x16, a64::ptr(sp, FRAME_DIRECT_AT));
    }
}

/**
 * Behind the blocks: a call came back with something other than JIT_OK. The fiber's memory holds everything (it was
 * written before the call), so our part of the machine frame is dropped and the first compiler's code of the
 * calling function sorts it out: an exception to look into, or the fiber is being switched out (jit/arm/sections/
 * dispatch.cpp, callNotFinished - it reads fp, sp and ptr from the fiber again when it goes on). One piece for each
 * function of the form that makes calls.
 */
void code_writer::write_calls_not_finished() {
    for(size_t which = 0; which < call_not_finished.size(); which++) {
        if(!call_not_finished[which].isValid()) continue;
        a.bind(call_not_finished[which]);
        take_own_part_off();
        make_machine_frames_of_built_in((int) which);
        constant(x16, (uint64_t) (uintptr_t) form.functions[which].function->jfunc->callNotFinishedEntry);
        a.br(x16);
    }
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
