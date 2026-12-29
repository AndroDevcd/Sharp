//
// THE ARM JIT, PART 1 OF 2: THE MACHINE - what the generator asks of an ARM processor.
//
// The x86-64 JIT (jit/x64) writes machine instructions directly. ARM comes in two kinds a Sharp
// program runs on - 64-bit (a Raspberry Pi 4 or 5 with a 64-bit system) and 32-bit (every older
// Pi, and any Pi with a 32-bit system) - and they differ in more than the encoding: a VM number is
// 64 bits, which is one register on the first and TWO on the second. So the ARM JIT is cut in two:
//
//      arm_generator.h + sections/ + opcode/      WHAT a compiled function does, instruction by
//                                                 instruction - written once, in terms of the
//                                                 operations below
//      arm64/  arm32/                             HOW each of the two processors does an operation
//
// The operations are small and concrete ("load the 64 bits at fp+16 into value register 0", "add
// two value registers", "call this C++ function with these arguments"), not a general assembler:
// exactly what the generator needs. An ArmMachine is one function being written.
//
// THREE KINDS OF REGISTER
//      a POINTER register (PReg)   as wide as an address: 8 bytes on ARM64, 4 on ARM32.
//                                  Six are reserved for the whole function - THREAD, TASK, REGS,
//                                  FP, SP, PTR: the same six the x64 JIT reserves - and three
//                                  (PA, PB, PC) are scratch, free inside one bytecode instruction.
//      a VALUE register (VReg)     64 bits: a VM number as a whole number. V0, V1: scratch.
//                                  (ARM64: one register each. ARM32: two.)
//      a DECIMAL register (DReg)   a double. D0, D1: scratch.
//
// So few, because 32-bit ARM has 14 registers to give: six reserved, three pointers, two values
// that take two each, and the machine's own.
//
// A call into C++ destroys every scratch register of all three kinds; the six reserved ones stay.
// What a call returned stays where it is until result_to_...() is asked for, through these only:
// p_load_32, p_jump_if_bits, p_jump_if_zero / _not_zero, jump  (call_checked looks at the signal).
//
// THE VM REGISTERS STAY IN MEMORY. The x64 JIT keeps six of the ten VM registers in CPU
// registers ("homes") and has two modes around that. Here every VM register is read from and
// written to the fiber's register array - one mode, and far less to get wrong on two processors.
//
// LOCAL NUMBERS IN CPU REGISTERS ("homes"). The generator names the local numbers a function uses
// most (home_locals) and a machine keeps as many of them as it has registers for. Arithmetic and
// jumps on locals are asked for in one piece (slot_operation, slot_jump_if ...), so that a machine
// works in the homes directly.
//      arm64: four whole numbers and eight decimals, and THE HOME OWNS THE NUMBER: a write goes to
//             the register only, and memory gets it when the home is written back (before C++ runs,
//             before a direct call, the result at RET) - arm64_machine.cpp says where and why.
//      arm32: four decimals (a whole number takes two registers there, and none are left); the home
//             owns the decimal in the same way.
//
#pragma once

#include "../../stdimports.h"
#include <cstdint>
#include <cstddef>
#include <vector>

namespace armjit {

enum PReg { THREAD, TASK, REGS, FP, SP, PTR, PA, PB, PC };
enum VReg { V0, V1 };
enum DReg { D0, D1 };

/** whole-number operations: d = a op b */
enum VOp { V_ADD, V_SUB, V_MUL, V_AND, V_OR, V_XOR, V_SHL, V_SAR };
/** decimal operations: d = a op b */
enum DOp { D_ADD, D_SUB, D_MUL, D_DIV };
/** comparisons that give 1 or 0. Of decimals: when one is not a number, every one is false but NE. */
enum Cond { LT, GT, LE, GE, EQ, NE };
/** comparisons of pointers (and of unsigned numbers of that width) */
enum PCond { P_EQ, P_NE, P_HIGHER_OR_SAME };

/**
 * The slots of the body's frame (ArmMachine::frame_store / frame_load).
 *      FRAME_KEPT          a pointer kept across a call inside one instruction; during a call of a
 *                          function found while the code runs, that function's record
 *      FRAME_FP_BELOW_SP   during a direct call: how far our fp was below sp when we called
 *      FRAME_DIRECT        1: this body was entered by a direct call from compiled code, 0: by C++
 */
enum FrameSlot { FRAME_KEPT = 0, FRAME_FP_BELOW_SP = 1, FRAME_DIRECT = 2 };

/** One argument of a C++ function. */
struct Arg {
    enum Kind { POINTER, VALUE, CONSTANT, DECIMAL } kind;
    PReg p;         // POINTER: a pointer register (handed over as a pointer / a pointer-wide number)
    VReg v;         // VALUE: a value register, as a 64-bit whole number (the VM's Int)
    int64_t c;      // CONSTANT: a 64-bit whole number
    DReg d;         // DECIMAL: a decimal register
    static Arg pointer(PReg r) { Arg a; a.kind = POINTER; a.p = r; a.v = V0; a.c = 0; a.d = D0; return a; }
    static Arg value(VReg r) { Arg a; a.kind = VALUE; a.p = PA; a.v = r; a.c = 0; a.d = D0; return a; }
    static Arg constant(int64_t n) { Arg a; a.kind = CONSTANT; a.p = PA; a.v = V0; a.c = n; a.d = D0; return a; }
    static Arg decimal(DReg r) { Arg a; a.kind = DECIMAL; a.p = PA; a.v = V0; a.c = 0; a.d = r; return a; }
};

/** this function, its bytecode, and where the fiber keeps what runs (offsets in `fiber`): ArmMachine::keeps_fiber_state */
struct FiberPlaces {
    uintptr_t function, code;
    int32_t current, rom, fp, callFramePtr, calls;
};

class ArmMachine {
public:
    virtual ~ArmMachine() {}

    // ---- places in the code
    virtual int label() = 0;                                // a new one, not placed yet
    virtual void bind(int label) = 0;                       // "here"
    virtual void jump(int label) = 0;

    // ---- 64-bit whole numbers
    virtual void v_constant(VReg to, int64_t value) = 0;
    virtual void v_load(VReg to, PReg base, int32_t offset) = 0;        // to = the 8 bytes at base+offset
    virtual void v_store(VReg from, PReg base, int32_t offset) = 0;
    virtual void v_operation(VOp op, VReg to, VReg left, VReg right) = 0;
    virtual void v_negate(VReg r) = 0;
    virtual void v_flip_sign(VReg r) = 0;                               // the top bit (a decimal's sign)
    virtual void v_extend(VReg r, int bits, bool is_signed) = 0;        // keep the low 8, 16 or 32 bits
    virtual void v_compare(VReg to, VReg left, VReg right, Cond how) = 0;   // to = (left how right) ? 1 : 0
    virtual void v_not_zero(VReg r) = 0;                                // r = (r != 0) ? 1 : 0
    virtual void v_jump_if_not_below(VReg index, PReg size, int label) = 0;    // unsigned: also when index < 0
    virtual void v_jump_if_zero(VReg r, int label) = 0;
    virtual void v_jump_if_not_zero(VReg r, int label) = 0;
    virtual void v_jump_if(VReg left, VReg right, Cond how, bool holds, int label) = 0;    // if((left how right) == holds) goto label
    virtual void v_from_pointer(VReg to, PReg from) = 0;                // widened with zeros
    virtual void v_to_pointer(PReg to, VReg from) = 0;                  // its low part (an index, an address)
    // ---- what only a processor with the instruction does itself (the others say false and the runtime is asked)
    // to = left / right toward zero, or what is left over (the sign of `left`). `right` is NOT 0 (the generator has
    // tested that). The smallest number by -1 is itself, and leaves 0: what vm_quotient / vm_remainder give.
    virtual bool can_divide() { return false; }
    virtual void v_divide(VReg, VReg, VReg, bool /*remainder*/) {}
    // to = decimal_to_integer(from) (stdimports.h) for EVERY value: not a number 0, too large the largest, too small
    // the smallest. false: the processor's conversion does not answer like that (nothing was written).
    virtual bool v_from_decimal(VReg, DReg) { return false; }

    // ---- decimals
    virtual void d_constant(DReg to, double value) = 0;
    virtual void d_load(DReg to, PReg base, int32_t offset) = 0;
    virtual void d_store(DReg from, PReg base, int32_t offset) = 0;
    virtual void d_operation(DOp op, DReg to, DReg left, DReg right) = 0;
    virtual void d_square_root(DReg to, DReg from) = 0;
    virtual void d_absolute(DReg to, DReg from) = 0;                    // without its sign
    virtual bool d_round(DReg to, DReg from, bool up) = 0;              // down (floor) or up (ceil) to a whole number;
                                                                        // false: this processor has no instruction for it
    virtual void d_compare(VReg to, DReg left, DReg right, Cond how) = 0;
    virtual void d_jump_if(DReg left, DReg right, Cond how, bool holds, int label) = 0;    // (not a number: "holds" only for NE)
    virtual void d_from_whole(DReg to, VReg from) = 0;                  // (double) of a 64-bit whole number
                                                                        // (may destroy every other scratch register)

    // ---- pointers
    virtual void p_constant(PReg to, uintptr_t value) = 0;
    virtual void p_load(PReg to, PReg base, int32_t offset) = 0;        // an address stored at base+offset
    virtual void p_store(PReg from, PReg base, int32_t offset) = 0;
    virtual void p_store_object(PReg from, PReg base, int32_t offset) = 0;  // into an 8-byte object slot
    virtual void p_load_32(PReg to, PReg base, int32_t offset) = 0;     // an unsigned 32-bit number
    virtual void p_load_8(PReg to, PReg base, int32_t offset) = 0;      // an unsigned byte
    virtual void p_load_int(PReg to, PReg base, int32_t offset) = 0;    // a signed 32-bit number (a C++ `int`)
    virtual void p_store_32(PReg from, PReg base, int32_t offset) = 0;  // the low 32 bits
    virtual void p_store_8(PReg from, PReg base, int32_t offset) = 0;   // the low byte
    virtual void p_multiply(PReg r, uint32_t by) = 0;                   // r = r * by
    virtual void p_and(PReg r, uint32_t mask) = 0;                      // r = r & mask
    virtual void p_move(PReg to, PReg from) = 0;
    virtual void p_add(PReg to, PReg from, int32_t amount) = 0;
    virtual void p_add_scaled(PReg to, PReg base, PReg index, int shift) = 0;   // base + (index << shift)
    virtual void p_subtract(PReg to, PReg left, PReg right) = 0;
    virtual void p_shift_right(PReg r, int bits) = 0;                   // arithmetic
    virtual void p_low_bits(PReg r, int bits) = 0;                      // r = its lowest `bits` bits, the rest 0
    virtual void p_jump_if_zero(PReg r, int label) = 0;
    virtual void p_jump_if_not_zero(PReg r, int label) = 0;
    virtual void p_jump_if(PReg left, PReg right, PCond how, int label) = 0;
    virtual void p_jump_if_equals(PReg r, int32_t value, int label) = 0;
    virtual void p_jump_if_bits(PReg r, uint32_t mask, bool any_set, int label) = 0;    // of its low 32 bits
    virtual void p_jump_if_machine_stack_below(PReg limit, int label) = 0;  // the processor's own stack pointer < limit

    // ---- the items of a number array: base + index * bytes
    virtual void item_load(VReg to, PReg base, PReg index, int bytes, bool is_signed) = 0;
    virtual void item_store(VReg from, PReg base, PReg index, int bytes) = 0;
    // a field of an object of 1, 2 or 4 bytes at base+offset (8: v_load / v_store): widened with or
    // without its sign coming in, its low bytes going out
    virtual void narrow_load(VReg to, PReg base, int32_t offset, int bytes, bool is_signed) = 0;
    virtual void narrow_store(VReg from, PReg base, int32_t offset, int bytes) = 0;

    // ---- C++
    // The arguments are put where the calling convention wants them, in order. A VALUE or CONSTANT
    // argument is the VM's Int (64 bits); a POINTER argument is pointer-wide.
    virtual void call(void *function, const std::vector<Arg> &arguments) = 0;
    virtual void result_to_value(VReg to) = 0;                          // an Int result
    virtual void result_to_pointer(PReg to) = 0;                        // a pointer result, or the low part of an Int
    virtual void result_to_decimal(DReg to) = 0;

    // ---- the shape of a compiled function (sections/entry.cpp, sections/exits.cpp)
    // The C++ door:  int function(sharp_thread *thread, jit_compiled_function *fun, vm_cell *registers)
    virtual void door_enter() = 0;          // save what C++ wants back; THREAD = thread, REGS = registers
    virtual void door_leave() = 0;          // put it back and return (the return code is already set)
    // The body is entered by call_label() and left by body_return(); it keeps a slot for a pointer.
    virtual void body_enter() = 0;
    virtual void body_return() = 0;
    virtual void call_label(int label) = 0;
    // The body's frame has three slots of a pointer each (FrameSlot). They are the body's own: a
    // function called from here has its own three.
    virtual void frame_store(int slot, PReg from) = 0;
    virtual void frame_load(PReg to, int slot) = 0;
    void keep_pointer(PReg from) { frame_store(FRAME_KEPT, from); }     // across a call into C++, inside one instruction
    void kept_pointer(PReg to) { frame_load(to, FRAME_KEPT); }
    // Call the body of another compiled function through its direct door (the address is in
    // `target`). It returns here with its return code, read like the result of a C++ function.
    // Scratch registers of every kind are lost; the six reserved ones are SHARED with the callee
    // (it leaves in them what it made of them).
    virtual void call_compiled(PReg target) = 0;
    // ... through a direct door of THIS function, whose label it is (a function that calls itself)
    virtual void call_compiled_label(int label) { call_label(label); }
    virtual void return_code(int code) = 0;         // what the function returns to C++
    virtual void jump_through_table(PReg table, PReg index) = 0;       // goto table[index]

    // ---- THE OPTIMIZING COMPILER'S CODE (jit/optimizing). A machine that has none does nothing in either.
    // At a door, before the body's frame is made - `entry`: where the address of the optimized code is kept, once
    // there is some (jit_compiled_function::optimizedEntry / optimizedDoorEntry):
    //      if(*entry != null && the thread's machine stack is not deep) goto *entry;     // sharp_thread.h, optimizedStackFloor
    // Everything is handed on as the door found it. (Deep in a recursion the call stays in this code: the optimized
    // code's machine frame is several times the body's - jit/x64/sections/entry.cpp says the same of x86-64.)
    virtual void enter_optimized_code_if_any(void * /*entry*/) {}
    // The optimized code fell back into this code in the middle (sections/dispatch.cpp, fallBackEntry): it wrote the
    // fiber's memory itself, and every copy the machine keeps in a CPU register is read again - the VM registers,
    // the locals, their objects.
    virtual void optimized_code_fell_back() {}

    // ---- numbers kept in CPU registers ("homes") - a machine that has registers to spare overrides these
    // The generator says which of the function's local numbers it reads and writes most (their
    // offsets from FP; the ones used as whole numbers, the ones used as decimals; the most used
    // first), before anything is written; the machine may keep those in registers of its own.
    // What the generator promises for a function it names homes for:
    //      - a local's number is written through FP only (v_store, d_store, the slot_...() below).
    //        A store through SP is to a slot above the locals: one just pushed, or an argument.
    //      - when FP is loaded (p_load), the homes are read again: another frame ran, or the stack moved
    //      - stack_numbers_changed() is called after anything else that can have changed a local
    virtual void home_locals(const std::vector<int32_t> &, const std::vector<int32_t> &) {}
    virtual void stack_numbers_changed() {}
    // A HOME MAY OWN ITS NUMBER (the 64-bit machine: arm64_machine.cpp, "THE HOME OWNS THE NUMBER"): a write goes
    // to the register only, and memory is behind until the home is written back. The generator's part:
    //      instructions_begin() / instructions_end()   around the instructions and their slow paths: there FP is this
    //                          function's frame and the homes hold its locals, so the machine writes the homes back by
    //                          itself before every call() into C++. Outside (the doors, dispatch, the exception section,
    //                          the exits) it writes nothing back: the homes are not loaded yet, or were written back
    //                          on the way there.
    //      write_homes_back()  before FP stops being this function's frame with the homes still ours: a direct call
    //      write_home_back(o)  one local, by its offset: the result slot at RET (the caller reads it from memory)
    // A machine whose homes are copies (memory always right) does nothing in any of them.
    virtual void instructions_begin() {}
    virtual void instructions_end() {}
    virtual void write_homes_back() {}
    virtual void write_home_back(int32_t /*offset*/) {}
    // WHAT RUNS, WRITTEN ONLY WHEN SOMEBODY LOOKS (the 64-bit machine: arm64_machine.cpp, "THE FIBER'S STATE IS BEHIND").
    // The fiber says which function runs and where its frame is: task->current, task->rom, task->fp. A machine that
    // answers true to keeps_fiber_state() writes the three itself before a call() into C++ made from the instructions,
    // when they are not this function's already - and the generator then leaves out the stores a direct call made of
    // them on the way in and on the way back (opcode/direct_calls.cpp). The generator says when they are known right
    // or behind:
    //      fiber_state_is_right()      in a body C++ entered (C++ wrote them)
    //      fiber_state_is_behind()     in a body a direct call entered, and when a direct call has come back
    // (the arguments: this function and its bytecode, and where current, rom and fp are in the fiber)
    virtual bool keeps_fiber_state(const FiberPlaces &) { return false; }
    virtual void fiber_state_is_right() {}
    virtual void fiber_state_is_behind() {}
    // HOW DEEP THE CALL IS AND WHO CALLED, WRITTEN ONLY WHEN SOMEBODY LOOKS TOO (arm64_machine.cpp, "THE LIST OF CALLERS
    // IS BEHIND"). A machine that answers true to keeps_call_depth() - only one that keeps_fiber_state() - keeps the
    // index of each call in the body's frame and writes task->callFramePtr, task->calls and the records of the callers
    // (task->frames) with the fiber's state, when somebody looks. The generator then writes none of them at a direct
    // call or at RET, and:
    //      frame_index(to)         to = what task->callFramePtr is for this function (in place of reading the fiber)
    //      next_call_is(pc)        before a direct call: the address of the calling instruction's last word (what the
    //                              caller's record says) - the machine notes where that call returns to
    //      fiber_state_wanted()    everything written now, as before a call into C++ (the fiber's sp and pc are the
    //                              generator's own, as ever)
    // A RECORD THAT IS SURE TO BE READ IS WRITTEN BY THE CALL (jit/x64/opcode/direct_calls.cpp, "writesRecord"): a callee
    // that enters C++ from its own instructions has its caller's record read on every call, and writing it late costs
    // more than writing it at once. The generator writes such a record itself, as every direct call once did, and says:
    //      callers_wanted()            first: this function's own record, and those above it, if they are not written
    //      next_call_is_recorded()     the callee's frame is to say that its caller's record is written
    // cppCallsMade counts the calls into C++ the machine was asked for (call()): the generator reads it to know whether
    // a function's own instructions make any.
    virtual bool keeps_call_depth() { return false; }
    virtual void frame_index(VReg) {}
    virtual void next_call_is(uintptr_t) {}
    virtual void fiber_state_wanted() {}
    virtual void callers_wanted() {}
    virtual void next_call_is_recorded() {}
    int cppCallsMade = 0;
    // THE OBJECT A LOCAL HOLDS, IN A CPU REGISTER. The generator names the locals whose object the slot forms read
    // most (the offsets of their object slots from FP, the most used first), after home_locals(); a machine with
    // registers to spare keeps the address in one: a COPY - the slot in memory is always right. What the generator
    // promises for a function it names any for:
    //      - a local's object is read with p_load(.., FP, ..) and written with p_store_object(.., FP, ..) only:
    //        nothing is written to it through `ptr` (no MOVL, MOVSL, TLS_MOVL in the function)
    //      - when FP is loaded, and where stack_numbers_changed() is said, the copies are read again
    virtual int most_object_homes() { return 0; }
    // Registers that go to either a whole number or an object: own_whole_homes() of the whole homes are the machine's
    // own, each whole number past them and each object takes one of the shared_homes() - the generator names no more
    // of the two together than there are. (A machine without any: every whole home is its own.)
    virtual int own_whole_homes() { return most_whole_homes(); }
    virtual int shared_homes() { return 0; }
    virtual void home_objects(const std::vector<int32_t> &) {}
    // how many locals the generator may name of each kind (the machine keeps as many as it has registers for)
    virtual int most_whole_homes() { return 4; }
    virtual int most_decimal_homes() { return 4; }
    // At the direct door of a fresh call only the parameters have a value: the locals at offsets up to `last`
    // (the caller filled them). Every other local is written by the function before it is read, so its home
    // need not be read here. (A machine that does not tell them apart reads them all.)
    virtual void parameters_arrived(int32_t /*last*/) { stack_numbers_changed(); }

    // ---- arithmetic and jumps on local numbers: `to`, `left`, `right` are offsets from FP
    // Each is what its first comment line says, in one piece. The spelling here uses the scratch
    // registers; a machine with homes computes in them. (V0, V1, D0, D1 are lost either way.)
    /** fp[to] = fp[left] op fp[right] */
    virtual void slot_operation(VOp op, int32_t to, int32_t left, int32_t right) {
        v_load(V0, FP, left);
        v_load(V1, FP, right);
        v_operation(op, V0, V0, V1);
        v_store(V0, FP, to);
    }
    /** fp[to] = fp[left] op right */
    virtual void slot_operation_constant(VOp op, int32_t to, int32_t left, int64_t right) {
        v_load(V0, FP, left);
        v_constant(V1, right);
        v_operation(op, V0, V0, V1);
        v_store(V0, FP, to);
    }
    /** if((fp[left] how fp[right]) == holds) goto label */
    virtual void slot_jump_if(int32_t left, int32_t right, Cond how, bool holds, int label) {
        v_load(V0, FP, left);
        v_load(V1, FP, right);
        v_jump_if(V0, V1, how, holds, label);
    }
    /** if((fp[left] how right) == holds) goto label */
    virtual void slot_jump_if_constant(int32_t left, int64_t right, Cond how, bool holds, int label) {
        v_load(V0, FP, left);
        v_constant(V1, right);
        v_jump_if(V0, V1, how, holds, label);
    }
    /** if((fp[slot] == 0) == is_zero) goto label */
    virtual void slot_jump_if_zero(int32_t slot, bool is_zero, int label) {
        v_load(V0, FP, slot);
        if(is_zero) v_jump_if_zero(V0, label); else v_jump_if_not_zero(V0, label);
    }
    /** the same, of decimals */
    virtual void slot_decimal_operation(DOp op, int32_t to, int32_t left, int32_t right) {
        d_load(D0, FP, left);
        d_load(D1, FP, right);
        d_operation(op, D0, D0, D1);
        d_store(D0, FP, to);
    }
    virtual void slot_decimal_jump_if(int32_t left, int32_t right, Cond how, bool holds, int label) {
        d_load(D0, FP, left);
        d_load(D1, FP, right);
        d_jump_if(D0, D1, how, holds, label);
    }
    virtual void slot_decimal_jump_if_constant(int32_t left, double right, Cond how, bool holds, int label) {
        d_load(D0, FP, left);
        d_constant(D1, right);
        d_jump_if(D0, D1, how, holds, label);
    }
    /** fp[to] = (double) fp[from]   (from: a whole number) */
    virtual void slot_whole_to_decimal(int32_t to, int32_t from) {
        v_load(V0, FP, from);
        d_from_whole(D0, V0);
        d_store(D0, FP, to);
    }

    // ---- a local number and memory elsewhere (a field, an element of a number array), in one piece: a machine
    // with homes reads into and writes from the home itself. `to`, `from`, `index`: offsets from FP.
    /** does this machine keep local WHOLE numbers in registers? (then an index is used where it lives: the three
        slot_...() of an element below; a machine that does not reads the index once, into V1) */
    virtual bool keeps_whole_homes() { return false; }
    /** fp[to] = the 8 bytes at base+offset */
    virtual void slot_load(int32_t to, PReg base, int32_t offset) {
        v_load(V0, base, offset);
        v_store(V0, FP, to);
    }
    /** fp[to] = the 1, 2 or 4 bytes at base+offset, widened with or without their sign */
    virtual void slot_narrow_load(int32_t to, PReg base, int32_t offset, int bytes, bool is_signed) {
        narrow_load(V0, base, offset, bytes, is_signed);
        v_store(V0, FP, to);
    }
    /** the 8 bytes at base+offset = fp[from] */
    virtual void slot_store(int32_t from, PReg base, int32_t offset) {
        v_load(V0, FP, from);
        v_store(V0, base, offset);
    }
    /** the 1, 2 or 4 bytes at base+offset = the low bytes of fp[from] */
    virtual void slot_narrow_store(int32_t from, PReg base, int32_t offset, int bytes) {
        v_load(V0, FP, from);
        narrow_store(V0, base, offset, bytes);
    }
    /** if((unsigned) fp[index] >= size) goto label   (a negative index is a huge one). V1 may be lost. */
    virtual void slot_jump_if_not_below(int32_t index, PReg size, int label) {
        v_load(V1, FP, index);
        v_jump_if_not_below(V1, size, label);
    }
    /** fp[to] = the item of `bytes` bytes at base + fp[index] * bytes. PB, V0, V1 may be lost. */
    virtual void slot_item_load(int32_t to, PReg base, int32_t index, int bytes, bool is_signed) {
        v_load(V1, FP, index);
        v_to_pointer(PB, V1);
        item_load(V0, base, PB, bytes, is_signed);
        v_store(V0, FP, to);
    }
    /** the item of `bytes` bytes at base + fp[index] * bytes = fp[from]. PB, V0, V1 may be lost. */
    virtual void slot_item_store(int32_t from, PReg base, int32_t index, int bytes) {
        v_load(V1, FP, index);
        v_to_pointer(PB, V1);
        v_load(V0, FP, from);
        item_store(V0, base, PB, bytes);
    }

    // ---- when everything is written
    virtual bool failed() = 0;
};

} // namespace armjit
