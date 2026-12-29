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
//          r5 = f's frame;  r6 = f's stack top;  r4, r7, r8 = the VM's register array, the object pointer, the fiber;
//          r0 = the thread;  r1 = the call's index + 1
//          code = f's direct door();
//          if(code != JIT_OK) goto the first compiler's "call not finished";                           (an exception, a switch)
//          r5 = our frame again;  those registers <- the machine frame
//
// THE WHOLE FRAME STATE IS IN MEMORY WHEN THE CALL IS MADE, and the callee uses every register this code uses - as
// on 64-bit ARM (arm64/write_calls.cpp, which says why and what follows from it). So is THE LIST OF CALLERS: every
// call is registered by the address the callee returns to, with this code's own frame length (arm32_machine.h,
// arm32_register_call_site), the walk that writes records late reads our frame like a body's, and a call made from
// a callee that was built in is registered with the records of the calls that were never made.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../arm/arm_generator.h"
#include "../../arm/arm32/arm32_machine.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

static const int SLOT_BYTES = (int) sizeof(stack_item);
// the first compiler's body frame (arm32_machine.h), in bytes from its start
static const int KEPT_AT = 4 * armjit::FRAME_KEPT;
static const int FP_BELOW_SP_AT = 4 * armjit::FRAME_FP_BELOW_SP;
static const int FRAME_DIRECT_AT = 4 * armjit::FRAME_DIRECT;
static const int THREAD_AT = armjit::ARM32_FRAME_THREAD;
static const int STATE_RIGHT_AT = armjit::ARM32_FRAME_STATE_RIGHT;
static const int CALL_INDEX_AT = armjit::ARM32_FRAME_CALL_INDEX;
static const int RETURNS_TO_AT = armjit::ARM32_FRAME_RETURNS_TO;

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
void code_writer::can_call_from_here(const sharp_function *callee, int top, int place, int fall_back) {
    if(!has_machine_code_now(callee, form.function)) {
        a.constant(TEMP, (uint32_t) (uintptr_t) callee);
        int32_t offset = (int32_t) offsetof(sharp_function, isHighFrequency);
        const int from = reach(TEMP, offset, 4095);
        a.memory(true, true, TEMP, from, offset);
        a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
        a.branch_to(as::C_EQ, fall_back);
    }
    a.add_constant(TEMP, FRAME, SLOT_BYTES * (top + (int) callee->stackSize - 1));
    read_task(ADDRESS);
    read_word(ADDRESS, ADDRESS, (int32_t) offsetof(fiber, growAt));
    a.data(as::ALWAYS, as::O_CMP, true, 0, TEMP, ADDRESS);
    a.branch_to(as::C_HS, fall_back);

    our_index_plus(TEMP, place - 1);
    read_task(ADDRESS);
    read_word(ADDRESS, ADDRESS, (int32_t) offsetof(fiber, frameSize));
    a.data(as::ALWAYS, as::O_CMP, true, 0, TEMP, ADDRESS);
    a.branch_to(as::C_HS, fall_back);

    read_thread(TEMP);
    read_word(TEMP, TEMP, (int32_t) offsetof(sharp_thread, nativeStackFloor));
    a.data(as::ALWAYS, as::O_CMP, true, 0, as::STACK, TEMP);
    a.branch_to(as::C_LO, fall_back);
}

/**
 *      GUARD_ROOM_FOR_CALLERS      if(our index + `number` >= task->frameSize) fall back;
 * Before a callee that was built in: the list of callers must have room for the calls that are not made, for the
 * time a record of one of them is written.
 */
void code_writer::write_room_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    our_index_plus(TEMP, (int) o.number - 1);
    read_task(ADDRESS);
    read_word(ADDRESS, ADDRESS, (int32_t) offsetof(fiber, frameSize));
    a.data(as::ALWAYS, as::O_CMP, true, 0, TEMP, ADDRESS);
    a.branch_to(as::C_HS, fall_back_at(o.state));
}

/**
 * One record of the fiber's list of callers, as prepare_method() writes it: how a callee gets back to `caller`.
 *
 *      frame *record = task->frames + (our index + place);
 *      record->returnAddress = caller;   record->pc = the calling instruction (its last word);
 *      record->fp = the caller's frame;  record->sp = &fp[sp_slot];        // both in slots from the stack's start
 *      record->native = true;
 * `caller_first_slot`, `sp_slot`: frame slots of the outermost function. Uses r0 .. r3 and TEMP.
 */
void code_writer::write_call_record(int place, const sharp_function *caller, int caller_first_slot, Int call_pc, int sp_slot) {
    our_index_plus(as::R0, place - 1);
    a.constant(TEMP, (uint32_t) sizeof(::frame));
    a.multiply(as::R0, TEMP, as::R0);
    read_task(as::R3);
    read_word(as::R1, as::R3, (int32_t) offsetof(fiber, frames));
    a.data(as::ALWAYS, as::O_ADD, false, as::R0, as::R1, as::R0);                  // the record
    read_word(as::R1, as::R3, (int32_t) offsetof(fiber, stack));
    a.constant(as::R3, 0);                                                          // (the upper half of a slot's number)

    a.add_constant(as::R2, FRAME, SLOT_BYTES * sp_slot);
    a.data(as::ALWAYS, as::O_SUB, false, as::R2, as::R2, as::R1);
    a.data(as::ALWAYS, as::O_MOV, false, as::R2, 0, as::R2, as::ASR, 4);           // bytes -> slots
    a.memory(false, false, as::R2, as::R0, (int32_t) offsetof(::frame, sp));
    a.memory(false, false, as::R3, as::R0, (int32_t) offsetof(::frame, sp) + 4);
    a.add_constant(as::R2, FRAME, SLOT_BYTES * caller_first_slot);
    a.data(as::ALWAYS, as::O_SUB, false, as::R2, as::R2, as::R1);
    a.data(as::ALWAYS, as::O_MOV, false, as::R2, 0, as::R2, as::ASR, 4);
    a.memory(false, false, as::R2, as::R0, (int32_t) offsetof(::frame, fp));
    a.memory(false, false, as::R3, as::R0, (int32_t) offsetof(::frame, fp) + 4);
    a.constant(TEMP, (uint32_t) caller->address);
    a.memory(false, false, TEMP, as::R0, (int32_t) offsetof(::frame, returnAddress));
    a.constant(TEMP, (uint32_t) (uintptr_t) (caller->bytecode + call_pc));
    a.memory(false, false, TEMP, as::R0, (int32_t) offsetof(::frame, pc));
    a.constant(TEMP, 1);
    a.memory(false, true, TEMP, as::R0, (int32_t) offsetof(::frame, native));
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
 * layout.place_while_called) - or, `back`, read from there again. A pair waits as 8 bytes; what comes back from the
 * reference half of a frame slot is a reference, one word.
 */
void code_writer::keep_registers_across_call(value_id id, bool back) {
    int32_t offset = 0;
    for(int r = 0; r < WHOLE_REGISTERS; r++) {
        const location the_register = { location::WHOLE_REGISTER, r };
        if(!register_is_needed_across(the_register, id)) continue;
        const location waits = waits_across_call(the_register, layout.place_while_called(the_register), id);
        if(!back && waits.where != location::MACHINE_FRAME) continue;
        const int base = base_of(waits, offset);
        if(r >= WHOLE_PAIRS) {
            if(back) read_word(REFERENCE_REGISTER[r - WHOLE_PAIRS], base, offset);
            else write_word(REFERENCE_REGISTER[r - WHOLE_PAIRS], base, offset);
        } else if(waits.where == location::SLOT_REFERENCE) {
            read_word(WHOLE_PAIR[r].low, base, offset);
        } else {
            if(back) read_pair(WHOLE_PAIR[r], base, offset);
            else write_pair(WHOLE_PAIR[r], base, offset);
        }
    }
    for(int r = 0; r < DECIMAL_REGISTERS; r++) {
        const location the_register = { location::DECIMAL_REGISTER, r };
        if(!register_is_needed_across(the_register, id)) continue;
        const location waits = waits_across_call(the_register, layout.place_while_called(the_register), id);
        if(!back && waits.where != location::MACHINE_FRAME) continue;
        const int base = base_of(waits, offset);
        if(back) read_decimal(decimal_register_of(r), base, offset);
        else write_decimal(decimal_register_of(r), base, offset);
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
    const int back = fall_back_at(o.state);
    const int done = a.new_label();
    std::vector<int> way_labels;

    const int object = low_in(o.inputs[0], A.low);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, object, 0);
    a.branch_to(as::C_EQ, back);
    a.memory(true, false, B.low, object, OBJECT_CLASS_OFFSET);
    jump_unless_has_class(B.low, B.high, back);
    mask_to(B.low, B.low, (uint32_t) OBJECT_CLASS_ID_MASK);
    for(const call_way &way : ways_of_it) {
        way_labels.push_back(a.new_label());
        compare_to(B.low, (uint32_t) way.class_address);
        a.branch_to(as::C_EQ, way_labels.back());
    }
    a.branch_to(as::ALWAYS, back);

    for(size_t i = 0; i < ways_of_it.size(); i++) {
        a.place_label(way_labels[i]);
        write_call_of(id, vm.methods + ways_of_it[i].function_address);
        if(i + 1 < ways_of_it.size()) a.branch_to(as::ALWAYS, done);
    }
    a.place_label(done);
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

    a.constant(TEMP, (uint32_t) (SLOT_BYTES * (top - calling.first_slot)));
    a.memory(false, false, TEMP, as::STACK, FP_BELOW_SP_AT);

    if(record_now) {
        write_own_callers_record();
        write_built_in_callers_records(state.of_function);
        write_call_record(place, calling.function, calling.first_slot, call_pc, top - (int) callee->spOffset);
    }
    // r1 = the callee's index + 1 - and "recorded" when its record is written here (the callee's frame keeps it)
    our_index_plus(as::R1, place);
    if(record_now) {
        a.constant(TEMP, armjit::ARM32_RECORDED);
        a.data(as::ALWAYS, as::O_ORR, false, as::R1, as::R1, TEMP);
    }

    // the callee's frame, as a direct door expects it
    put_first_compilers_registers_back();
    a.add_constant(FIRST_COMPILERS_STACK_TOP, FRAME, SLOT_BYTES * (top + (int) callee->frameStackOffset));
    if(callee_frame_slot != 0) a.add_constant(FRAME, FRAME, SLOT_BYTES * callee_frame_slot);
    a.memory(true, false, as::R0, as::STACK, THREAD_AT);
    if(has_machine_code_now(callee, form.function)) {
        a.constant(TEMP, (uint32_t) (uintptr_t) callee->jfunc->directEntry);
    } else {
        a.constant(TEMP, (uint32_t) (uintptr_t) callee);
        read_word(TEMP, TEMP, (int32_t) offsetof(sharp_function, jfunc));
        read_word(TEMP, TEMP, (int32_t) offsetof(jit_compiled_function, directEntry));
    }
    a.call_register(TEMP);
    call_site site;                             // right behind the call: where the callee returns to
    site.behind = a.words.size();
    site.function = calling.function;
    site.pc = call_pc;
    site.first_slot = calling.first_slot;
    site.built_in_callers = built_in_callers_of(state.of_function);
    call_sites.push_back(site);

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R0, 0);
    a.branch_to(as::C_NE, call_not_finished_in(state.of_function));
    // back: r5 holds the callee's frame, wherever the fiber's stack is now - ours is the same distance below it
    if(callee_frame_slot != 0) a.add_constant(FRAME, FRAME, -SLOT_BYTES * callee_frame_slot);
    keep_registers_across_call(id, true);
}

/** the label of "a call made by function `of_function` of the form did not finish" (write_calls_not_finished) */
int code_writer::call_not_finished_in(int of_function) {
    if(call_not_finished.size() < form.functions.size()) call_not_finished.resize(form.functions.size(), -1);
    if(call_not_finished[(size_t) of_function] < 0) call_not_finished[(size_t) of_function] = a.new_label();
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
 *          a body frame of its own below:  returns to = the place in its caller's code  (jit_compiled_function::
 *                                          afterCallTable);  the thread;  direct = 1;  state_right = 0;
 *                                          call_index = the caller's + 1, not "recorded"
 * Those return addresses are call sites the first compiler registered: the walk writes the records of these frames
 * like those of any real call. Uses r0, r1 and TEMP.
 */
void code_writer::make_machine_frames_of_built_in(int of_function) {
    std::vector<int> on_the_way;
    for(int at = of_function; at > 0; at = form.functions[(size_t) at].caller) on_the_way.insert(on_the_way.begin(), at);

    for(int which : on_the_way) {
        const built_function &callee = form.functions[(size_t) which];
        const built_function &caller = form.functions[(size_t) callee.caller];
        const frame_state &at_call = form.states[(size_t) callee.call_state];

        a.constant(TEMP, (uint32_t) (SLOT_BYTES * (at_call.top - caller.first_slot)));
        a.memory(false, false, TEMP, as::STACK, FP_BELOW_SP_AT);
        a.constant(TEMP, (uint32_t) (uintptr_t) callee.function);
        a.memory(false, false, TEMP, as::STACK, KEPT_AT);
        our_index_plus(as::R1, 1);
        a.memory(true, false, as::R0, as::STACK, THREAD_AT);

        a.constant(TEMP, (uint32_t) (uintptr_t) caller.function->jfunc->afterCallTable[at_call.pc]);
        a.add_constant(as::STACK, as::STACK, -(int32_t) callee.function->jfunc->bodyFrameBytes);
        a.memory(false, false, TEMP, as::STACK, RETURNS_TO_AT);
        a.memory(false, false, as::R0, as::STACK, THREAD_AT);
        a.memory(false, false, as::R1, as::STACK, CALL_INDEX_AT);
        a.constant(TEMP, 0);
        a.memory(false, false, TEMP, as::STACK, STATE_RIGHT_AT);
        a.constant(TEMP, 1);
        a.memory(false, false, TEMP, as::STACK, FRAME_DIRECT_AT);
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
        if(call_not_finished[which] < 0) continue;
        a.place_label(call_not_finished[which]);
        put_first_compilers_registers_back();
        take_own_part_off();
        make_machine_frames_of_built_in((int) which);
        a.constant(TEMP, (uint32_t) (uintptr_t) form.functions[which].function->jfunc->callNotFinishedEntry);
        a.jump_register(TEMP);
    }
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
