//
// ENTERING, RETURNING, FALLING BACK (code_writer.h): where this code meets the first compiler's
// (jit/x64/x64_generator.h - what is in which register at a door, and what its machine frame holds).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../hot_functions.h"
#include "../optimizing_compiler.h"
#include "../../x64/x64_generator.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../types/vm_register.h"
#include "../../../memory/vm_stack.h"
#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"
#include <algorithm>

using namespace asmjit;

namespace optimizing {
namespace x64 {

/**
 * The first compiler's part of the machine frame (x64_generator.h: FRAME_INDEX ...), seen from our rsp: above our
 * own part - and above whatever rsp was lowered by since (`lowered`: registers saved around a C++ call).
 */
x86::Mem code_writer::first_compilers_frame(int field, uint32_t bytes) {
    return x86::ptr(x86::rsp, lowered + own_bytes + field, bytes);
}

/**
 * THE TWO ENTRIES. Both are reached by a jump from a door of the first compiler's code, which has made nothing yet:
 * the stack holds where the caller goes on, r12 .. r15 are set, rsi and rdi hold the VM registers ebx and cmt.
 *
 *      door_entry:     (the C++ door called)   rcx = task->callFramePtr, and "the caller's record is written"
 *      direct_entry:   (compiled code called)  rcx = this call's place and that flag, from the caller
 *
 *          the machine frame: ours, and the first compiler's 24 bytes with FRAME_INDEX = rcx
 *          registers[ebx] = rsi;  registers[cmt] = rdi;        // every VM register is in the array now
 *          if(the fiber's stack does not reach as far as a fall back writes) fall back at once;
 */
void code_writer::write_entries() {
    a.bind(door_entry);
    a.mov(x86::ecx, x86::dword_ptr(TASK, offsetof(fiber, callFramePtr)));
    a.bts(rcx, 32);

    a.bind(direct_entry);
    a.sub(x86::rsp, own_bytes + x64jit::FRAME_SIZE);
    a.mov(first_compilers_frame(x64jit::FRAME_INDEX), rcx);
    a.mov(pointer_place(), POINTER);            // (the object pointer as the caller left it: rbp is ours from here on)
    a.mov(x86::qword_ptr(VM_REGISTERS, 8 * EBX), WHOLE_REGISTER[EBX_TRAVELS_IN]);
    a.mov(x86::qword_ptr(VM_REGISTERS, 8 * CMT), WHOLE_REGISTER[CMT_TRAVELS_IN]);

    const int entered_top = (int) (form.function->fpOffset + form.function->frameStackOffset);
    const int highest = highest_slot_written();
    if(highest > entered_top) {
        a.lea(rax, x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * highest)));
        a.cmp(rax, x86::qword_ptr(TASK, offsetof(fiber, growAt)));
        a.ja(no_room);
    }
}

/**
 *      RETURN a, b         the function is over
 *
 *          fp[0] = a;  fp[0].obj = b;              // the result, where the caller reads it
 *          rsi = ebx;  rdi = cmt;                  // the VM registers, where the caller expects them:
 *          registers[n] = the others;              //   two in registers, the rest in the array (the ones this
 *                                                  //   function writes: the others are there already)
 *          return 0;                               // JIT_OK; r15 still holds our frame: the caller finds its own from it
 * All of the moves at once: a value that goes to rsi may itself be in rdi.
 */
void code_writer::write_return(value_id id) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];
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
    // (a VM register the state does not name is one this function never writes: it is in the array as it should be -
    //  and ebx and cmt are read from there)
    auto travel = [&](int vm_register, int in_register) {
        const value_id value = state.registers[(size_t) vm_register];
        if(value != NO_ID) { add({ location::WHOLE_REGISTER, in_register }, value); return; }
        move from_the_array;
        from_the_array.to = { location::WHOLE_REGISTER, in_register };
        from_the_array.from = { location::VM_REGISTER, vm_register };
        moves.push_back(from_the_array);
    };
    for(int n = 0; n < (int) state.registers.size(); n++) {
        if(n == EBX) travel(EBX, EBX_TRAVELS_IN);
        else if(n == CMT) travel(CMT, CMT_TRAVELS_IN);
        else add({ location::VM_REGISTER, n }, state.registers[(size_t) n]);
    }
    write_moves(moves);

    a.xor_(x86::eax, x86::eax);
    a.add(x86::rsp, own_bytes + x64jit::FRAME_SIZE);
    a.ret();
}

/**
 * pointer_place = where the frame state says the VM's object pointer is - before anything is moved, while the object
 * is still where the layout has it. (Through rcx: rbp holds a value of the function.)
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
            a.lea(rcx, x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj))));
            break;
        case place::IN_STATICS:
            a.mov(rcx, (uint64_t) (vm.staticHeap + at.number));
            break;
        case place::IN_FIELD: {
            const whole_register object = whole_in(at.object, rax);
            a.mov(x86::qword_ptr(TASK, offsetof(fiber, ptrOwner)), object);
            a.lea(rcx, x86::qword_ptr(object, OBJECT_FIELDS_OFFSET + (int32_t) at.number));
            break;
        }
        case place::IN_ELEMENT: {
            const whole_register array = whole_in(at.object, rax);
            const whole_register index = whole_in(at.index, rdx);
            a.mov(x86::qword_ptr(TASK, offsetof(fiber, ptrOwner)), array);
            a.lea(rcx, x86::qword_ptr(array, index, 3, OBJECT_ELEMENTS_OFFSET));
            break;
        }
    }
    a.mov(pointer_place(), rcx);
}

/**
 * The last steps of every fall back: the memory is written, now the registers the first compiler's code reads, our
 * part of the machine frame off, and on in its code.
 *
 *      task->pc = the instruction;
 *      rbx (its SP) = &fp[top];
 *      rsp += our part;                            // what is left is its own 24 bytes, as it filled them
 *      goto the function's fallBackEntry;          // jit/x64/sections/exits.cpp
 *
 * IN A CALLEE THAT WAS BUILT IN (form.h, built_function) the function to go on in is the callee, and there has to be
 * everything a real call of it would have left: the records of the calls in the fiber's list of callers
 * (write_built_in_callers_records), their machine frames (make_machine_frames_of_built_in), and r15 on the callee's
 * frame. The callee's code then returns into its caller's code as if that had called it.
 */
void code_writer::leave_to_first_compilers_code(int of_function, Int pc, int top) {
    const built_function &in = form.functions[(size_t) of_function];
    a.mov(rax, (uint64_t) (in.function->bytecode + pc));
    a.mov(x86::qword_ptr(TASK, offsetof(fiber, pc)), rax);
    if(of_function != 0) {
        // (our own caller's record first: a written record with an unwritten one above it ends the first compiler's
        //  walk of the machine frames too early - jit/x64/opcode/direct_calls.cpp)
        write_own_callers_record();
        write_built_in_callers_records(of_function);
    }
    a.lea(STACK_TOP, x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * top)));
    a.mov(POINTER, pointer_place());            // (its PTR)
    if(own_bytes != 0) a.add(x86::rsp, own_bytes);
    make_machine_frames_of_built_in(of_function);
    if(in.first_slot != 0) a.add(FRAME, (int32_t) (sizeof(stack_item) * in.first_slot));
    a.mov(rax, (uint64_t) in.function->jfunc->fallBackEntry);
    a.jmp(rax);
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
        a.mov(rax, (uint64_t) count);
        a.inc(x86::dword_ptr(rax));
    }
    count_a_fall_back();
    a.bind(quiet_fall_back_labels[(size_t) which]);
    write_state_to_memory(state);
    leave_to_first_compilers_code(state.of_function, state.pc, state.top);
}

/**
 * OPTIMIZED CODE THAT KEEPS FALLING BACK IS WORSE THAN NONE: it runs a few of its own instructions, writes the fiber's
 * stack, and hands over - on every call. So the fall backs of a function are counted, and at the limit its optimized
 * code is given up: the first compiler's doors find no entry any more and run their own code again - until the
 * function is handed over once more, when it has been found running often enough again (hot_functions.h, "optimized
 * too early").
 *
 *      if(++record->fallBackCount == TOO_MANY_FALL_BACKS) {
 *          record->optimizedEntry = nullptr;   record->optimizedDoorEntry = nullptr;
 *      }
 * (rax only; nothing a frame state names lives in it. The debug VM's SHARP_OPTIMIZE=all does not count: it is there
 *  to run the fall backs.)
 */
void code_writer::count_a_fall_back() {
    if(optimize_setting() == 'a') return;
    Label on = a.newLabel();
    a.mov(rax, (uint64_t) first_compilers);
    a.inc(x86::dword_ptr(rax, offsetof(jit_compiled_function, fallBackCount)));
    a.cmp(x86::dword_ptr(rax, offsetof(jit_compiled_function, fallBackCount)), TOO_MANY_FALL_BACKS);
    a.jne(on);
    a.mov(x86::qword_ptr(rax, offsetof(jit_compiled_function, optimizedEntry)), 0);
    a.mov(x86::qword_ptr(rax, offsetof(jit_compiled_function, optimizedDoorEntry)), 0);    a.bind(on);
}

/**
 * The fiber's stack and the register array, as the frame state says they are - from wherever the layout put the
 * values. What a fall back does first, and a call (write_calls.cpp).
 *
 *      POINTER = where the state says;
 *      fp[slot] = its number;  fp[slot].obj = its reference;       for every slot the state names
 *      registers[n] = its value;                                   for every VM register it names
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

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
