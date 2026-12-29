//
// CALLS (code_writer.h): a call of another Sharp function, made the way the first compiler's code makes its direct
// calls (jit/x64/opcode/direct_calls.cpp) - the callee may be that code or optimized code, and neither can tell who
// called.
//
//      CALL f
//
//          if(f has no machine code yet  ||  the fiber's stack, its list of callers                    can_call_from_here
//                  or the thread's machine stack has no room)  fall back;      // the first compiler's code makes the call
//          the fiber's stack and the register array = the frame state;                                 write_state_to_memory
//          the record of this call: left for later (see below), or written now                         write_call_record
//          the registers that are needed behind the call -> the machine frame                          keep_registers_across_call
//          r15 = f's frame;  rbx = f's stack top;  rsi, rdi = ebx, cmt;  rcx = f's place in the list
//          code = f's direct door();
//          if(code != JIT_OK) goto the first compiler's "call not finished";                           (an exception, a switch)
//          r15 = our frame again;  registers[ebx] = rsi;  registers[cmt] = rdi;
//          those registers <- the machine frame
//
// THE WHOLE FRAME STATE IS IN MEMORY WHEN THE CALL IS MADE. That is what lets the first compiler's code take over at
// any moment: when the callee throws or the fiber is switched out inside it, our part of the machine frame is dropped
// and its code goes on from the fiber's memory alone. The callee uses every register this code uses; a value that is
// needed on both sides of the call and lives in a register waits in the machine frame meanwhile.
//
// THE LIST OF CALLERS. The first compiler's code writes the record of a call late - when a stack trace, an exception
// or the collector asks for it - by walking the machine frames, and so does this code (write_call_of, record_later):
// the mark behind the machine call says how much longer our machine frame is than one of the first compiler's, so
// the walk steps over it like over any other. Only a call the first compiler would write at once (the callee is
// sure to enter the VM) is written at once here too - after our own caller's record (write_own_callers_record).
//
// A CALL MADE FROM A CALLEE THAT WAS BUILT IN (form.h, built_function) is a call the callee makes, as far as the rest
// of the VM can see: the list of callers gets the records of the calls that were never made - ours of the callee,
// and so on down - before the record of this one (late: the mark names them; at once: write_built_in_callers_records).
// When the call does not finish, the first compiler's code of the CALLEE takes over, and needs the machine frames of
// those calls too (make_machine_frames_of_built_in).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../x64/x64_generator.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../types/vm_register.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

static const int SLOT_BYTES = (int) sizeof(stack_item);

/** is the callee's machine code there for certain - now, while this code is written? (it is never taken away) */
static bool has_machine_code_now(const sharp_function *callee, const sharp_function *caller) {
    return callee == caller || (callee->isHighFrequency && callee->jfunc != nullptr && callee->jfunc->directEntry != nullptr);
}

/**
 * The tests before a call - any of them failing falls back at `state`, and the first compiler's code makes the call:
 *
 *      if(!callee->isHighFrequency) fall back;                             // no machine code yet (not asked when known)
 *      if(&fp[top + callee->stackSize - 1] >= task->growAt) fall back;     // the fiber's stack would have to grow
 *      if(the callee's place >= task->frameSize) fall back;                // the list of callers would have to grow
 *      if(rsp < thread->nativeStackFloor) fall back;                       // the machine stack is nearly used up
 * `place`: how far below ours the callee's place in the list of callers is (1, and 1 more for every caller of the
 * calling function that was built in).
 * `record_later`: the call writes no record (write_call_of). Then the list need not have room now - only the place
 * must not be deeper than a fiber may ever go, which is a number known here.
 */
void code_writer::can_call_from_here(const sharp_function *callee, int top, int place, bool record_later, const Label &fall_back) {
    if(!has_machine_code_now(callee, form.function)) {
        a.mov(rax, (uint64_t) callee);
        a.cmp(x86::byte_ptr(rax, offsetof(sharp_function, isHighFrequency)), 0);
        a.je(fall_back);
    }
    a.lea(rax, x86::qword_ptr(FRAME, SLOT_BYTES * (top + callee->stackSize - 1)));
    a.cmp(rax, x86::qword_ptr(TASK, offsetof(fiber, growAt)));
    a.jae(fall_back);

    a.mov(x86::ecx, first_compilers_frame(x64jit::FRAME_INDEX, 4));
    a.add(x86::ecx, place);
    if(record_later) a.cmp(x86::ecx, x64jit::jit_frame_limit());
    else a.cmp(rcx, x86::qword_ptr(TASK, offsetof(fiber, frameSize)));
    a.jae(fall_back);

    a.cmp(x86::rsp, x86::qword_ptr(THREAD, offsetof(sharp_thread, nativeStackFloor)));
    a.jb(fall_back);
}

/**
 *      GUARD_ROOM_FOR_CALLERS      if(our place + `number` >= task->frameSize) fall back;
 */
void code_writer::write_room_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    a.mov(x86::ecx, first_compilers_frame(x64jit::FRAME_INDEX, 4));
    a.add(x86::ecx, (int32_t) o.number);
    a.cmp(rcx, x86::qword_ptr(TASK, offsetof(fiber, frameSize)));
    a.jae(fall_back_at(o.state));
}

/**
 *      if(!our_frame.recorded) jit_rt_fill_frames(task, &our_frame, this function, fp);
 * The record of OUR caller, and of those above it that are not written (see the top of this file). A C++ call: it
 * keeps r12 .. r15, rbx and rbp, which is all that must survive here.
 */
void code_writer::write_own_callers_record() {
    Label written = a.newLabel();
    a.cmp(first_compilers_frame(x64jit::FRAME_RECORDED, 4), 0);
    a.jne(written);
#ifdef _WIN32
    a.mov(rcx, TASK);
    a.lea(rdx, first_compilers_frame(0));
    a.mov(x86::r8, (uint64_t) form.function);
    a.mov(x86::r9, FRAME);
    a.sub(x86::rsp, 32);                        // (the 32 bytes Windows wants above every call)
    a.mov(rax, (uint64_t) reinterpret_cast<void*>(x64jit::jit_rt_fill_frames));
    a.call(rax);
    a.add(x86::rsp, 32);
#else
    a.mov(x86::rdi, TASK);
    a.lea(x86::rsi, first_compilers_frame(0));
    a.mov(rdx, (uint64_t) form.function);
    a.mov(rcx, FRAME);
    a.mov(rax, (uint64_t) reinterpret_cast<void*>(x64jit::jit_rt_fill_frames));
    a.call(rax);
#endif
    a.bind(written);
}

/**
 * One record of the fiber's list of callers, as prepare_method() writes it: how a callee gets back to `caller`.
 *
 *      rcx = our place + place;                            // the callee's place in the list
 *      frame *record = task->frames + rcx;
 *      record->returnAddress = caller;   record->pc = the calling instruction (its last word);
 *      record->fp = the caller's frame;  record->sp = where the caller's stack stands when the callee is gone;
 *      record->native = true;                              // the caller is machine code
 * The caller's frame starts at frame slot caller_first_slot of ours, and its stack then stands at slot sp_slot.
 * Leaves the callee's place in rcx.
 */
void code_writer::write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot) {
    a.mov(x86::ecx, first_compilers_frame(x64jit::FRAME_INDEX, 4));
    a.add(x86::ecx, place);
    a.lea(rdx, x86::qword_ptr(rcx, rcx, 2));                // * 5
    a.shl(rdx, 3);                                          // * 8: sizeof(frame) is 40
    a.add(rdx, x86::qword_ptr(TASK, offsetof(fiber, frames)));

    a.mov(x86::dword_ptr(rdx, offsetof(::frame, returnAddress)), (int32_t) caller->address);
    a.mov(rax, (uint64_t) (caller->bytecode + call_pc));
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, pc)), rax);
    a.mov(rax, FRAME);
    a.sub(rax, x86::qword_ptr(TASK, offsetof(fiber, stack)));
    a.sar(rax, 4);                                          // bytes -> slots: our frame, as a slot of the fiber's stack
    a.add(rax, caller_first_slot);
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, fp)), rax);
    a.add(rax, sp_slot - caller_first_slot);
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, sp)), rax);
    a.mov(x86::byte_ptr(rdx, offsetof(::frame, native)), 1);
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
                          at_call.pc + callee.call_words - 1, at_call.top - callee.function->spOffset);
    }
}

/**
 *      call the callee's direct door
 * A callee that has machine code now: the address itself. Else through its record, which was tested to be there
 * (can_call_from_here). Always the FIRST compiler's door, also for a call of ourselves: it sends the call on to the
 * callee's optimized code while there is some, and no longer when that was given up (count_a_fall_back).
 */
void code_writer::call_direct_door(const sharp_function *callee) {
    if(has_machine_code_now(callee, form.function)) {
        a.mov(rax, (uint64_t) callee->jfunc->directEntry);
        a.call(rax);
    } else {
        a.mov(rax, (uint64_t) callee);
        a.mov(rax, x86::qword_ptr(rax, offsetof(sharp_function, jfunc)));
        a.call(x86::qword_ptr(rax, offsetof(jit_compiled_function, directEntry)));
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
        if(back) a.mov(WHOLE_REGISTER[r], memory_of(waits));
        else if(waits.where == location::MACHINE_FRAME) a.mov(memory_of(waits), WHOLE_REGISTER[r]);
    }
    for(int r = 0; r < DECIMAL_REGISTERS; r++) {
        const location the_register = { location::DECIMAL_REGISTER, r };
        if(!register_is_needed_across(the_register, id)) continue;
        const location waits = waits_across_call(the_register, layout.place_while_called(the_register), id);
        if(back) a.movsd(x86::xmm(2 + r), memory_of(waits));
        else if(waits.where == location::MACHINE_FRAME) a.movsd(memory_of(waits), x86::xmm(2 + r));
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

    const std::vector<call_way> &ways = by_class->second;
    const Label back = fall_back_at(o.state);
    Label done = a.newLabel();
    std::vector<Label> way_labels;

    const whole_register object = whole_in(o.inputs[0], rax);
    a.test(object, object);
    a.jz(back);
    a.mov(x86::ecx, x86::dword_ptr(object, OBJECT_CLASS_OFFSET));
    jump_unless_has_class(rcx, rdx, back);
    a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);
    for(const call_way &way : ways) {
        way_labels.push_back(a.newLabel());
        a.cmp(x86::ecx, (int32_t) way.class_address);
        a.je(way_labels.back());
    }
    a.jmp(back);

    for(size_t i = 0; i < ways.size(); i++) {
        a.bind(way_labels[i]);
        write_call_of(id, vm.methods + ways[i].function_address);
        if(i + 1 < ways.size()) a.jmp(done);
    }
    a.bind(done);
}

/** the whole call of `callee`, for the CALL `id`: see the top of this file */
void code_writer::write_call_of(value_id id, const sharp_function *callee) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];
    const built_function &calling = form.functions[(size_t) state.of_function];
    const int top = state.top;
    const int callee_frame_slot = top - callee->fpOffset;       // where the callee's frame starts in ours
    const int place = form.depth_of(state.of_function) + 1;     // the callee's place in the list of callers, from ours

    // THE RECORD OF THIS CALL IS WRITTEN LATER, when someone asks for it - as the first compiler's direct calls leave
    // it (jit/x64/opcode/direct_calls.cpp, LAZY-RECORD): what it would say is found again from the mark behind the
    // machine call and from how far the calling function's fp is below sp. A call made from a callee that was built
    // in stands for several calls of the program: the mark names the records of those too (built_in_callers_of).
    // Not for a call the first compiler would write at once (a callee that is sure to enter the VM).
    const bool record_later = !x64jit::jit_call_writes_record(calling.function, callee);

    can_call_from_here(callee, top, place, record_later, fall_back_at(o.state));
    write_state_to_memory(state);
    keep_registers_across_call(id, false);                      // (before the records: writing those may call C++)
    if(record_later) {
        a.mov(first_compilers_frame(x64jit::FRAME_FP_BELOW_SP), SLOT_BYTES * (top - calling.first_slot));
        a.mov(x86::ecx, first_compilers_frame(x64jit::FRAME_INDEX, 4));
        a.add(x86::ecx, place);                                 // the callee's place; the upper half 0: "not written"
    } else {
        write_own_callers_record();
        write_built_in_callers_records(state.of_function);
        write_call_record(place, calling.function, calling.first_slot, state.pc + o.detail - 1, top - callee->spOffset);
        a.bts(rcx, 32);                                         // "the record is written": the callee's machine frame says so
    }

    // what a direct door expects (rcx is set: the callee's place, and that flag)
    a.mov(WHOLE_REGISTER[EBX_TRAVELS_IN], x86::qword_ptr(VM_REGISTERS, 8 * EBX));
    a.mov(WHOLE_REGISTER[CMT_TRAVELS_IN], x86::qword_ptr(VM_REGISTERS, 8 * CMT));
    a.lea(STACK_TOP, x86::qword_ptr(FRAME, SLOT_BYTES * (top + callee->frameStackOffset)));
    a.mov(POINTER, pointer_place());                            // (the object pointer, as the first compiler's code hands it on)
    if(callee_frame_slot != 0) a.add(FRAME, SLOT_BYTES * callee_frame_slot);
    call_direct_door(callee);
    if(record_later) {                                          // the mark: right behind the machine call, it runs nothing
        uint8_t mark[x64jit::CALL_MARK_BYTES];
        x64jit::jit_call_mark(mark, calling.function, calling.function->bytecode + state.pc + o.detail - 1, own_bytes,
                              calling.first_slot, built_in_callers_of(state.of_function));
        a.embed(mark, sizeof(mark));
    }

    a.test(x86::eax, x86::eax);
    a.jnz(call_not_finished_in(state.of_function));
    // back: r15 holds the callee's frame, wherever the fiber's stack is now - ours is the same distance below it
    if(callee_frame_slot != 0) a.sub(FRAME, SLOT_BYTES * callee_frame_slot);
    a.mov(x86::qword_ptr(VM_REGISTERS, 8 * EBX), WHOLE_REGISTER[EBX_TRAVELS_IN]);
    a.mov(x86::qword_ptr(VM_REGISTERS, 8 * CMT), WHOLE_REGISTER[CMT_TRAVELS_IN]);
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
 * will return, one day, to its caller's code, and that to its caller's: each needs the machine frame a real call
 * would have left. rsp is at the outermost function's 24 bytes (our own part is gone).
 *
 *      for each built-in function on the way, outermost first:
 *          its caller's frame (at rsp):    fp_below_sp = how far the caller's fp is below its sp at the call;
 *                                          callee = the function        (a call of a function found at run time reads it)
 *          push    where the function returns to in its caller's code  (jit_compiled_function::afterCallTable)
 *          push    its own 24 bytes: index = the caller's + 1, "recorded"
 */
void code_writer::make_machine_frames_of_built_in(int of_function) {
    std::vector<int> on_the_way;
    for(int at = of_function; at > 0; at = form.functions[(size_t) at].caller) on_the_way.insert(on_the_way.begin(), at);

    for(int which : on_the_way) {
        const built_function &callee = form.functions[(size_t) which];
        const built_function &caller = form.functions[(size_t) callee.caller];
        const frame_state &at_call = form.states[(size_t) callee.call_state];

        a.mov(x86::qword_ptr(x86::rsp, x64jit::FRAME_FP_BELOW_SP), SLOT_BYTES * (at_call.top - caller.first_slot));
        a.mov(rax, (uint64_t) callee.function);
        a.mov(x86::qword_ptr(x86::rsp, x64jit::FRAME_CALLEE), rax);
        a.mov(x86::ecx, x86::dword_ptr(x86::rsp, x64jit::FRAME_INDEX));
        a.inc(x86::ecx);
        a.bts(rcx, 32);
        a.mov(rax, (uint64_t) caller.function->jfunc->afterCallTable[at_call.pc]);
        a.sub(x86::rsp, x64jit::FRAME_SIZE + 8);
        a.mov(x86::qword_ptr(x86::rsp, x64jit::FRAME_RETURN), rax);
        a.mov(x86::qword_ptr(x86::rsp, x64jit::FRAME_INDEX), rcx);
    }
}

/**
 * Behind the blocks: a call came back with something other than JIT_OK. The fiber's memory holds everything (it was
 * written before the call), so our part of the machine frame is dropped and the first compiler's code of the
 * calling function sorts it out: an exception to look into, or the fiber is being switched out
 * (jit/x64/sections/dispatch.cpp, callNotFinished). One piece for each function of the form that makes calls.
 */
void code_writer::write_calls_not_finished() {
    for(size_t which = 0; which < call_not_finished.size(); which++) {
        if(!call_not_finished[which].isValid()) continue;
        a.bind(call_not_finished[which]);
        if(own_bytes != 0) a.add(x86::rsp, own_bytes);
        make_machine_frames_of_built_in((int) which);
        a.mov(rcx, (uint64_t) form.functions[which].function->jfunc->callNotFinishedEntry);
        a.jmp(rcx);
    }
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
