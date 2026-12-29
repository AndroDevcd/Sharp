//
// THE ARM JIT ON 64-BIT ARM (AArch64): the operations of arm_machine.h as machine code, written
// with the AsmJit library (the same one the x86-64 JIT uses).
//
// THE REGISTERS
//      x19 thread   x20 task   x21 regs   x22 fp   x23 sp   x24 ptr      reserved: C++ gives them back
//      x11 x12 x13                                                       pointer scratch (PA PB PC)
//      x9 x10                                                            value scratch (V0 V1)
//      d16 d17                                                           decimal scratch (D0 D1)
//      x16 x17                                                           this file's own: a large offset,
//                                                                        a constant, the address of a call
//      x0 .. x7, d0, d1                                                  arguments and results of C++
//
// A value register IS a pointer register here (both are 64 bits), so "widen", "narrow" and "store
// an object" are plain moves and stores.
//
// A CALL INTO C++ needs nothing saved: the scratch registers are scratch for C++ too, and the six
// reserved ones are among those every C++ function hands back.
//
// NUMBERS THAT LIVE IN CPU REGISTERS ("homes")
//      x14 x15 x1 x2 x3 x4 x5 x6 x7 x8     the ten VM registers (adx, cx, cmt, ebx ... egx)
//      x25 x26 x27 x28                     the four locals the function uses most as whole numbers
//      d8 .. d15                          the eight it uses most as decimals
//
// THE HOME OF A VM REGISTER IS A COPY that saves the reads. Every write goes to the home AND to
// memory, so memory is right at every moment. The home is read again when the body is entered and
// after every call into C++ (it can run other Sharp code, which uses the same register array - and
// these homes are registers C++ is free to use anyway).
//
// THE HOME OF A LOCAL OWNS THE NUMBER (as on x86-64: jit/x64/x64_generator.cpp, "THE HOME OWNS THE
// NUMBER"). A write goes to the home only, and the slot in memory is behind until the home is
// WRITTEN BACK - a loop then neither reads nor writes `i` and `total` in memory. Written back:
//      - before C++ runs: call() does it by itself between instructions_begin() and
//        instructions_end() - the instructions and their slow paths, where FP is this function's
//        frame and the homes hold its locals
//      - before a direct call (write_homes_back: the callee uses the same registers) and the
//        result slot at RET (write_home_back: the caller reads it from memory)
// So whatever reads the frame - C++, a handler, the interpreter after a decline, the function
// continued after a context switch - finds memory right: every way out of the instructions is a
// call into C++ or a direct call. The sections outside the instructions (the doors, dispatch, the
// exception section, the exits) write nothing back: they are reached with the homes written back,
// or not loaded yet.
// The homes are read again (reload_local_homes) whenever FP is loaded (the door; after anything
// that can move or change the stack) and when the generator says so (stack_numbers_changed).
// Their registers are ones C++ hands back, so a call that leaves the stack alone costs no read.
//
// WHAT IS NOT WRITTEN BACK. A store that would write what memory already holds is left out:
//      - a home nothing has written since it was last read or written back, as far as that is
//        known in a straight line of code (`clean`; at a label nothing is known: code jumps there)
//      - a home NO instruction of the function writes (a parameter that is only read, a loop's
//        bound): the function is written twice, and the second pass knows it from the first
//        (Arm64Facts, arm64_machine.h). The same way the home of a VM REGISTER the function never
//        reads is not loaded after a call or at a door, and not kept up to date.
// A local is 64 bits that are a whole number or a decimal; its home is of the kind it is mostly
// used as, and the other kind of use moves the bits between the two kinds of register.
// SHARP_ARM_WRITE_THROUGH=1 in the environment: every write goes to memory as well and nothing is
// written back - the homes as copies, the way they were (to compare).
//
// WORKING IN THE HOMES. `add_s d, a, b` with all three at home is one `add` and the store that
// keeps memory right: the slot_...() operations read each local where it is (whole_local,
// decimal_local) and compute into the result's own home (whole_result, decimal_result).
//
// SHARP_ARM_HOMES=0 / 1 / 2 in the environment: none / the VM registers / both (the default).
//
#include "arm64_machine.h"

#ifdef SHARP_JIT_ARM64

#include "../../../multitasking/fiber/fiber.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../memory/vm_stack.h"
#include "../../../types/sharp_function.h"
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

using namespace asmjit;

namespace armjit {

static const a64::Gp TEMP = a64::x17;       // a large offset, a constant
static const a64::Gp CALL = a64::x16;       // the address of a call or a jump

static int homes_wanted() {
    static const int wanted = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_HOMES");
        return text != nullptr && text[0] >= '0' && text[0] <= '2' ? text[0] - '0' : 2;
    }();
    return wanted;
}

static bool homes_own() {
    static const bool own = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_WRITE_THROUGH");
        return text == nullptr || text[0] != '1';
    }();
    return own;
}

static const a64::Gp VM_HOME[10] = { a64::x14, a64::x15, a64::x1, a64::x2, a64::x3, a64::x4, a64::x5, a64::x6, a64::x7, a64::x8 };
static const a64::Gp WHOLE_HOME[4] = { a64::x25, a64::x26, a64::x27, a64::x28 };
static const a64::Vec DECIMAL_HOME[8] = { a64::d8, a64::d9, a64::d10, a64::d11, a64::d12, a64::d13, a64::d14, a64::d15 };

// THE BORROWED HOMES. Compiled code mostly works on locals, and the registers set aside for the ten VM registers
// stand idle: the first pass over a function finds which of them it never reads (Arm64Facts::vm_read), and the
// second pass lends those to up to eight more local whole numbers - twelve whole homes instead of four.
// They are registers C++ does not hand back, so around every call into C++ made from the instructions the borrowed
// homes are saved in the body's frame and read back (save_borrowed_homes, restore_borrowed_homes: two instructions
// for two homes). Everything else about them is as for x25 .. x28: they own their numbers, are written back with
// the others, and are read again with the others when FP is loaded or after a direct call.
// SHARP_ARM_BORROW=0 in the environment: none are borrowed (to compare).
static bool homes_borrow() {
    static const bool borrow = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_BORROW");
        return text == nullptr || text[0] != '0';
    }();
    return borrow;
}

Arm64Machine::Arm64Machine(a64::Assembler &assembler, JitErrorHandler &handler, const Arm64Facts &before)
    : a(assembler), errors(handler), homes(homes_wanted()), owning(homes_own()), earlier(before) {
    for(int i = 0; i < OWN_WHOLE_HOMES; i++) whole_regs.push_back(WHOLE_HOME[i]);
    // the registers of the VM registers this function never reads: lent to more local whole numbers and to the
    // objects locals hold ("THE OBJECT A LOCAL HOLDS" below). The generator shares them out between the two (it
    // names no more whole numbers past x25 .. x28 and objects together than there are: shared_homes()): the whole
    // numbers take them from the front (home_locals), the objects the ones behind (home_objects).
    if(earlier.known && owning && homes >= 2 && homes_borrow())
        for(int n = 0; n < 10; n++)
            if((earlier.vm_read & (1u << n)) == 0) idle.push_back(VM_HOME[n]);
    for(size_t i = 0; i < idle.size() && whole_regs.size() < (size_t) MOST_WHOLE_HOMES; i++) whole_regs.push_back(idle[i]);
}

// THE OBJECT A LOCAL HOLDS, IN A CPU REGISTER (arm_machine.h, home_objects; jit/x64: [REF-HOMES]). The address of the
// array a loop walks, of the object whose fields it reads, stays in a borrowed register: reading the slot is a move
// between registers, not a load. It is a COPY - p_store_object writes the slot and the copy - and it is read again:
//      - with the homes of the numbers: when FP is loaded, where the generator says stack_numbers_changed(), at the
//        direct door (the parameters)
//      - after every call into C++ made from the instructions (C++ is free to use the register, and may have given
//        the local another object): when the fiber's fp is still ours. When it is not, the stack moved or another
//        frame is current - the generator loads FP before it reads a local again, and the copies with it; reading
//        through the old FP could read memory that is gone.
int Arm64Machine::object_home(PReg base, int32_t offset) {
    if(base != FP) return -1;
    for(size_t i = 0; i < object_homes.size(); i++)
        if(object_homes[i] == offset) return (int) i;
    return -1;
}

/** (after home_locals: the objects get the lent registers behind the ones the whole numbers took) */
void Arm64Machine::home_objects(const std::vector<int32_t> &offsets) {
    size_t taken = whole_homes.size() > (size_t) OWN_WHOLE_HOMES ? whole_homes.size() - OWN_WHOLE_HOMES : 0;
    object_regs.clear();
    object_homes.clear();
    for(size_t i = 0; i < offsets.size() && taken + i < idle.size() && i < (size_t) MOST_OBJECT_HOMES; i++) {
        object_regs.push_back(idle[taken + i]);
        object_homes.push_back(offsets[i]);
    }
}

/**
 *      if(task->fp == fp) for(each object home) home = the object of its slot;
 */
void Arm64Machine::reload_object_homes_after_cpp() {
    if(object_homes.empty()) return;
    Label moved = a.newLabel();
    a.ldr(TEMP, a64::ptr(a64::x20, state.fp));
    a.cmp(TEMP, a64::x22);
    a.b_ne(moved);
    for(size_t i = 0; i < object_homes.size(); i++)
        a.ldr(object_regs[i], at(FP, object_homes[i], 8));
    a.bind(moved);
}

int Arm64Machine::vm_home(PReg base, int32_t offset) {
    if(homes < 1 || base != REGS || offset < 0 || offset >= 80 || offset % 8 != 0) return -1;
    return offset / 8;
}

int Arm64Machine::whole_home(PReg base, int32_t offset) {
    if(base != FP) return -1;
    for(size_t i = 0; i < whole_homes.size(); i++)
        if(whole_homes[i] == offset) return (int) i;
    return -1;
}

int Arm64Machine::decimal_home(PReg base, int32_t offset) {
    if(base != FP) return -1;
    for(size_t i = 0; i < decimal_homes.size(); i++)
        if(decimal_homes[i] == offset) return (int) i;
    return -1;
}

/**
 *      for(each VM register the function reads from its home) home = regs[n];
 * Two that lie side by side are read with one instruction; one that is never read is not read here either.
 */
void Arm64Machine::reload_vm_homes() {
    if(homes < 1) return;
    for(int i = 0; i < 10; i += 2) {
        bool first = vm_home_is_read(i), second = vm_home_is_read(i + 1);
        if(first && second) a.ldp(VM_HOME[i], VM_HOME[i + 1], a64::ptr(a64::x21, i * 8));
        else if(first) a.ldr(VM_HOME[i], a64::ptr(a64::x21, i * 8));
        else if(second) a.ldr(VM_HOME[i + 1], a64::ptr(a64::x21, (i + 1) * 8));
    }
}

void Arm64Machine::reload_local_homes() {
    for(size_t i = 0; i < whole_homes.size(); i++)
        a.ldr(whole_regs[(size_t) i], at(FP, whole_homes[i], 8));
    for(size_t i = 0; i < decimal_homes.size(); i++)
        a.ldr(DECIMAL_HOME[i], at(FP, decimal_homes[i], 8));
    for(size_t i = 0; i < object_homes.size(); i++)
        a.ldr(object_regs[i], at(FP, object_homes[i], 8));
    clean = ~0u;
}

/**
 *      fp[the local of this home] = the home;      // memory has the number again
 * Not for a home that no instruction of the function writes (the pass before found that out): it holds what memory
 * holds from the first read to the last.
 */
void Arm64Machine::write_back(int home) {
    int32_t offset = home < DECIMAL_BIT ? whole_homes[(size_t) home] : decimal_homes[(size_t) (home - DECIMAL_BIT)];
    if(!earlier.is_written(offset)) return;
    if(home < DECIMAL_BIT) a.str(whole_regs[(size_t) home], at(FP, offset, 8));
    else a.str(DECIMAL_HOME[home - DECIMAL_BIT], at(FP, offset, 8));
}

/** every home that may hold a number memory has not got yet */
void Arm64Machine::write_homes_back() {
    if(!owning) return;
    for(size_t i = 0; i < whole_homes.size(); i++)
        if((clean & (1u << i)) == 0) write_back((int) i);
    for(size_t i = 0; i < decimal_homes.size(); i++)
        if((clean & (1u << (DECIMAL_BIT + i))) == 0) write_back((int) (DECIMAL_BIT + i));
    clean = ~0u;
}

/** the home of the local at this offset, when it has one */
void Arm64Machine::write_home_back(int32_t offset) {
    if(!owning) return;
    int home = whole_home(FP, offset);
    if(home < 0) { home = decimal_home(FP, offset); if(home >= 0) home += DECIMAL_BIT; }
    if(home < 0 || (clean & (1u << home)) != 0) return;
    write_back(home);
    clean |= 1u << home;
}

void Arm64Machine::instructions_begin() { frame_live = true; clean = 0; }
void Arm64Machine::instructions_end() { frame_live = false; }

// THE FIBER'S STATE IS BEHIND (the same idea as jit/x64/x64_generator.cpp, [LAZY-STATE] - a part of it).
// A direct call used to write task->current, task->rom, task->fp, task->pc for the callee on the way in, and the
// caller's own again (with task->sp) on the way back: stores and long constants that nobody read, since machine code
// has fp and sp in registers and knows its own function. Now a direct call writes none of them, and they are written
// when something else can look: before a call into C++ made from the instructions (call(), the one way out). The
// body's frame keeps one word for it - "the fiber's current / rom / fp are this function's":
//      1   set in a body C++ entered (C++ wrote them), and when this code has written them
//      0   set in a body a direct call entered, and when a direct call has come back (the callee, or something it
//          called, may have written its own)
// so a call into C++ costs a read and a jump while they are right, and the three stores once after every direct call
// that is followed by one. C++ that returns into the instructions leaves them right (it puts back what it found:
// check_after_runtime_call looks at task->current). task->pc is set by whoever knows the instruction
// (set_current_instruction), task->sp and task->ptr by save_stack_registers, as before; the call depth and the list of
// callers (task->calls, callFramePtr, frames) are still written by every call.
// SHARP_ARM_LAZY_STATE=0 in the environment: every direct call writes them, as it did (to compare).
static bool state_is_lazy() {
    static const bool lazy = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_LAZY_STATE");
        return text == nullptr || text[0] != '0';
    }();
    return lazy;
}

bool arm64_state_is_lazy() { return state_is_lazy(); }

// THE LIST OF CALLERS IS BEHIND TOO (jit/x64/x64_generator.cpp, [LAZY-STATE] and [LAZY-RECORD]: the same idea, with
// the walk up the machine frames written in C++ here). How deep a call is (task->callFramePtr, task->calls) and the
// record of its caller (task->frames: where to go on, the caller's fp and sp) were written by every direct call and
// counted down again by every return - for a list that is only read when C++ pops a frame, for a stack trace, by an
// exception going up, when a fiber is continued. Now a direct call writes none of it. What it would say is still there:
//      how deep            every body's frame keeps the index of its call (FRAME_CALL_INDEX: what task->callFramePtr
//                          is while the function runs, plus 1 so that the first function of a fiber, -1, fits). A
//                          body C++ entered takes it from the fiber; a direct call hands the callee its own plus one
//                          (in x17: hand_over_call_index, body_enter).
//      which call it was   the address the callee returns to is in the callee's frame (the saved x30), and every
//                          direct call is registered by that address with the function that made it and the calling
//                          instruction (arm64_register_call_site: arm_compiler.cpp does it when the code has its place)
//      the caller's fp, sp the callee's fp, its fpOffset and spOffset, and the distance the caller keeps in its own
//                          frame (FRAME_FP_BELOW_SP)
//      where the caller's  right above the callee's: the bytes of each function's frame are registered with its calls
//      frame is
// The top bit of FRAME_CALL_INDEX says "the record of my caller is written": 1 in a body C++ entered (prepare_method
// wrote it), 0 in one a direct call entered. When the fiber's state is made right - before C++ runs - a frame that
// says 0 has the records written from its own up to the first frame that says 1 (arm64_fill_frames), and each is
// marked: a record is written at most once, however often its function asks the runtime.
// The room for one more record is still asked before every direct call (the generator: frame_index).

// (the numbers themselves are in arm64_machine.h: the optimizing compiler's code keeps a frame that starts the same)
static const int FRAME_STATE_RIGHT = ARM64_FRAME_STATE_RIGHT;       // in the body's frame (body_enter): 4 bytes
static const int FRAME_CALL_INDEX = ARM64_FRAME_CALL_INDEX;         // 4 bytes: the call's index + 1, and RECORDED in the top bit
static const uint32_t RECORDED = ARM64_RECORDED;

namespace {
struct site_record {
    sharp_function *function; opcode_instr *pc; int frameBytes;
    // (a call made from a callee the optimizing compiler built in: arm64_machine.h, arm64_register_call_site)
    sharp_function *frameFunction; int32_t firstSlot; std::vector<jit_built_in_caller> builtInCallers;
};
std::unordered_map<uintptr_t, site_record> &sites_by_return() { static std::unordered_map<uintptr_t, site_record> all; return all; }
std::shared_mutex &sites_lock() { static std::shared_mutex lock; return lock; }
}

void arm64_register_call_site(uintptr_t returnAddress, void *function, uintptr_t pc, int frameBytes,
                              void *frameFunction, int32_t firstSlot, const std::vector<jit_built_in_caller> &builtInCallers) {
    std::unique_lock<std::shared_mutex> guard(sites_lock());
    site_record site;
    site.function = static_cast<sharp_function*>(function);
    site.pc = reinterpret_cast<opcode_instr*>(pc);
    site.frameBytes = frameBytes;
    site.frameFunction = frameFunction != nullptr ? static_cast<sharp_function*>(frameFunction) : site.function;
    site.firstSlot = firstSlot;
    site.builtInCallers = builtInCallers;
    sites_by_return()[returnAddress] = site;
}

/**
 * The records of the callers that are not written yet, from the frame at `frameBase` (the body of `function`, whose
 * fp is `fp` and whose frame is `frameBytes` long) upward:
 *
 *      while(the frame does not say RECORDED) {
 *          caller = the call site its saved x30 returns to;
 *          sp before the call = fp + function->fpOffset;
 *          the caller's fp = that sp - the distance in the caller's frame (FRAME_FP_BELOW_SP);
 *          task->frames[the frame's index] = { sp before the call - function->spOffset, the caller's fp,
 *                                              the caller's address, the calling instruction, native };
 *          the frame says RECORDED;   go on with the caller's frame, right above
 *      }
 * (what record_the_way_back - opcode/direct_calls.cpp - writes at once on a machine that does not keep the depth)
 * A frame of the optimizing compiler's code is walked like any other: it starts like a body's frame, and the calls
 * made from it are registered with its own length (arm64_machine.h, "THE BODY'S FRAME"). A call that code made from
 * a callee it built in stands for more calls of the program, which have no machine frame: their records are
 * written here too, in the places before the callee's (site.builtInCallers), and the walk goes on with the frame's
 * real owner, the outermost function.
 */
void arm64_fill_frames(fiber *task, uint8_t *frameBase, sharp_function *function, stack_item *fp, int64_t frameBytes) {
    for(;;) {
        uint32_t word;
        memcpy(&word, frameBase + FRAME_CALL_INDEX, 4);
        if((word & RECORDED) != 0) return;
        const Int index = (Int) (word & ~RECORDED) - 1;
        uintptr_t returnsTo;
        memcpy(&returnsTo, frameBase + 8, sizeof(returnsTo));
        const site_record *found_site;
        {
            // (a site is never changed or taken away once it is registered, and the map keeps its entries where they
            //  are when others are added: the entry is read after the lock is let go)
            std::shared_lock<std::shared_mutex> guard(sites_lock());
            auto found = sites_by_return().find(returnsTo);
            if(found == sites_by_return().end()) return;        // (cannot happen: every direct call is registered before its code runs)
            found_site = &found->second;
        }
        const site_record &site = *found_site;
        uint8_t *callerBase = frameBase + frameBytes;
        stack_item *spBefore = fp + function->fpOffset;
        intptr_t below;
        memcpy(&below, callerBase + 16 + 8 * FRAME_FP_BELOW_SP, sizeof(below));
        stack_item *callerFp = reinterpret_cast<stack_item*>(reinterpret_cast<uint8_t*>(spBefore) - below);

        frame *record = task->frames + index;
        record->sp = (Int) ((spBefore - function->spOffset) - task->stack);
        record->fp = (Int) (callerFp - task->stack);
        record->returnAddress = (int32_t) site.function->address;
        record->pc = site.pc;
        record->native = true;

        // the calls that were never made, on the way from the frame's owner down to the function that made this one
        stack_item *ownersFp = callerFp - site.firstSlot;
        for(const jit_built_in_caller &one : site.builtInCallers) {
            frame *before = task->frames + (index - one.below);
            before->sp = (Int) ((ownersFp + one.spSlot) - task->stack);
            before->fp = (Int) ((ownersFp + one.fpSlot) - task->stack);
            before->returnAddress = one.function;
            before->pc = one.pc;
            before->native = true;
        }

        word |= RECORDED;
        memcpy(frameBase + FRAME_CALL_INDEX, &word, 4);
        frameBase = callerBase;
        function = site.frameFunction;
        fp = ownersFp;
        frameBytes = site.frameBytes;
    }
}

bool Arm64Machine::keeps_fiber_state(const FiberPlaces &places) {
    state = places;         // (where the fiber's fp is: also asked after a call into C++)
    lazy_state = state_is_lazy();
    return lazy_state;
}

/**
 * In a body C++ entered: the fiber says what runs, how deep, and the caller's record is written.
 *      frame.call_index = (task->callFramePtr + 1) | RECORDED;   frame.state_right = 1;
 */
void Arm64Machine::fiber_state_is_right() {
    if(!lazy_state) return;
    a.ldr(TEMP, a64::ptr(a64::x20, state.callFramePtr));
    a.add(TEMP.w(), TEMP.w(), Imm(1));
    a.orr(TEMP.w(), TEMP.w(), Imm(RECORDED));
    a.str(TEMP.w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    a.mov(TEMP.w(), Imm(1));
    a.str(TEMP.w(), a64::ptr(a64::sp, FRAME_STATE_RIGHT));
}

void Arm64Machine::fiber_state_is_behind() {
    if(!lazy_state) return;
    a.str(a64::wzr, a64::ptr(a64::sp, FRAME_STATE_RIGHT));
}

/** to = what task->callFramePtr is while this function runs: frame.call_index without its top bit, less 1 */
void Arm64Machine::frame_index(VReg to) {
    a.ldr(v(to).w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    a.ubfx(v(to), v(to), Imm(0), Imm(31));
    a.sub(v(to), v(to), Imm(1));
}

/**
 * x17 = the index + 1 of the call about to be made: ours + 1 - and RECORDED when the generator wrote the callee's
 * record itself (next_call_is_recorded). The callee's body_enter puts it in its frame.
 */
void Arm64Machine::hand_over_call_index() {
    if(!lazy_state) return;
    a.ldr(TEMP.w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    a.ubfx(TEMP, TEMP, Imm(0), Imm(31));
    a.add(TEMP.w(), TEMP.w(), Imm(1));
    if(next_recorded) a.orr(TEMP.w(), TEMP.w(), Imm(RECORDED));
    next_recorded = false;
}

/** right behind the call instruction: this is where the callee returns to (its saved x30) */
void Arm64Machine::note_call_site() {
    if(!lazy_state) return;
    call_site site;
    site.behind = a.newLabel();
    site.pc = next_call_pc;
    a.bind(site.behind);
    sites.push_back(site);
}

void Arm64Machine::fiber_state_wanted() {
    if(lazy_state) make_fiber_state_right();
}

/**
 *      if(!frame.state_right) {
 *          task->current = this function;  task->rom = its bytecode;  task->fp = fp;
 *          if(!(frame.call_index & RECORDED)) arm64_fill_frames(task, this frame, this function, fp, the frame's bytes);
 *          task->callFramePtr = the call's index;  task->calls = that + 2;
 *          frame.state_right = 1;
 *      }
 * x17 only on the usual way: the scratch registers may hold the arguments of the call that follows. Where the
 * records have to be written (once for a frame), C++ is called: every scratch register is kept around it, the
 * borrowed homes too, and the copies C++ is free to use are read again.
 */
void Arm64Machine::make_fiber_state_right() {
    Label right = a.newLabel();
    a.ldr(TEMP.w(), a64::ptr(a64::sp, FRAME_STATE_RIGHT));
    a.cbnz(TEMP.w(), right);
    constant(TEMP, (uint64_t) state.function);
    a.str(TEMP, a64::ptr(a64::x20, state.current));
    constant(TEMP, (uint64_t) state.code);
    a.str(TEMP, a64::ptr(a64::x20, state.rom));
    a.str(a64::x22, a64::ptr(a64::x20, state.fp));

    callers_wanted();
    a.ldr(TEMP.w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    a.ubfx(TEMP, TEMP, Imm(0), Imm(31));
    a.sub(TEMP, TEMP, Imm(1));
    a.str(TEMP, a64::ptr(a64::x20, state.callFramePtr));
    a.add(TEMP, TEMP, Imm(2));
    a.str(TEMP, a64::ptr(a64::x20, state.calls));
    a.mov(TEMP.w(), Imm(1));
    a.str(TEMP.w(), a64::ptr(a64::sp, FRAME_STATE_RIGHT));
    a.bind(right);
}

/**
 *      if(!(frame.call_index & RECORDED)) arm64_fill_frames(task, this frame, this function, fp, the frame's bytes);
 *
 * The record of this function's caller, and of those above it that are not written - before a call into C++, and
 * before a direct call that writes the record of ITS callee itself (a written record under an unwritten one would end
 * the walk too early). x17 only when the record is there; where C++ has to write it (once for a frame) every scratch
 * register is kept around the call, the borrowed homes too, and the copies C++ is free to use are read again.
 */
void Arm64Machine::callers_wanted() {
    if(!lazy_state) return;
    Label recorded = a.newLabel();
    a.ldr(TEMP.w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    a.tbnz(TEMP.w(), Imm(31), recorded);
    save_borrowed_homes();
    a.sub(a64::sp, a64::sp, Imm(80));
    a.stp(a64::x9, a64::x10, a64::ptr(a64::sp, 0));
    a.stp(a64::x11, a64::x12, a64::ptr(a64::sp, 16));
    a.str(a64::x13, a64::ptr(a64::sp, 32));
    a.stp(a64::d16, a64::d17, a64::ptr(a64::sp, 48));
    a.mov(a64::x0, a64::x20);
    a.add(a64::x1, a64::sp, Imm(80));
    constant(a64::x2, (uint64_t) state.function);
    a.mov(a64::x3, a64::x22);
    constant(a64::x4, (uint64_t) body_frame);
    constant(CALL, (uint64_t) (uintptr_t) reinterpret_cast<void*>(arm64_fill_frames));
    a.blr(CALL);
    a.ldp(a64::x9, a64::x10, a64::ptr(a64::sp, 0));
    a.ldp(a64::x11, a64::x12, a64::ptr(a64::sp, 16));
    a.ldr(a64::x13, a64::ptr(a64::sp, 32));
    a.ldp(a64::d16, a64::d17, a64::ptr(a64::sp, 48));
    a.add(a64::sp, a64::sp, Imm(80));
    restore_borrowed_homes();
    reload_vm_homes();
    for(size_t i = 0; i < object_homes.size(); i++)
        a.ldr(object_regs[i], at(FP, object_homes[i], 8));
    a.bind(recorded);
}

/**
 * Around a call into C++ (the body's frame: body_enter):
 *      frame[48 + 8 * i] = borrowed home i;        ...        borrowed home i = frame[48 + 8 * i];
 * What comes back is what the home held before the call - as a home in x25 .. x28 keeps it. (Where the call changed
 * the locals or moved the stack, the generator loads FP or says stack_numbers_changed(), and every home is read again.)
 */
void Arm64Machine::save_borrowed_homes() {
    size_t count = whole_homes.size();
    for(size_t i = OWN_WHOLE_HOMES; i < count; i += 2) {
        int32_t place = 48 + (int32_t) (i - OWN_WHOLE_HOMES) * 8;
        if(i + 1 < count) a.stp(whole_regs[i], whole_regs[i + 1], a64::ptr(a64::sp, place));
        else a.str(whole_regs[i], a64::ptr(a64::sp, place));
    }
}

void Arm64Machine::restore_borrowed_homes() {
    size_t count = whole_homes.size();
    for(size_t i = OWN_WHOLE_HOMES; i < count; i += 2) {
        int32_t place = 48 + (int32_t) (i - OWN_WHOLE_HOMES) * 8;
        if(i + 1 < count) a.ldp(whole_regs[i], whole_regs[i + 1], a64::ptr(a64::sp, place));
        else a.ldr(whole_regs[i], a64::ptr(a64::sp, place));
    }
}

void Arm64Machine::home_locals(const std::vector<int32_t> &whole, const std::vector<int32_t> &decimal) {
    if(homes < 2) return;
    whole_homes.assign(whole.begin(), whole.begin() + (whole.size() < whole_regs.size() ? whole.size() : whole_regs.size()));
    // the body's frame: 48 bytes and a place for each borrowed home, kept at a multiple of 16 (body_enter)
    int borrowed = whole_homes.size() > (size_t) OWN_WHOLE_HOMES ? (int) whole_homes.size() - OWN_WHOLE_HOMES : 0;
    body_frame = 48 + ((borrowed * 8 + 15) & ~15);
    decimal_homes.assign(decimal.begin(), decimal.begin() + (decimal.size() < 8 ? decimal.size() : 8));
}

void Arm64Machine::stack_numbers_changed() { reload_local_homes(); }

/**
 * At the direct door: only the parameters have a value (the slots up to `last`, which the caller filled). Every
 * other local holds what an earlier call left there, and the function writes it before it reads it.
 *
 *      for(each home whose local's offset <= last) home = fp[offset];
 */
void Arm64Machine::parameters_arrived(int32_t last) {
    for(size_t i = 0; i < whole_homes.size(); i++)
        if(whole_homes[i] <= last) a.ldr(whole_regs[(size_t) i], at(FP, whole_homes[i], 8));
    for(size_t i = 0; i < decimal_homes.size(); i++)
        if(decimal_homes[i] <= last) a.ldr(DECIMAL_HOME[i], at(FP, decimal_homes[i], 8));
    for(size_t i = 0; i < object_homes.size(); i++)         // (an object slot is 8 bytes behind its local's number)
        if(object_homes[i] - 8 <= last) a.ldr(object_regs[i], at(FP, object_homes[i], 8));
    clean = ~0u;       // (a home that was not read holds nothing worth writing back until the function writes it)
}

a64::Gp Arm64Machine::p(PReg r) {
    switch(r) {
        case THREAD: return a64::x19;
        case TASK: return a64::x20;
        case REGS: return a64::x21;
        case FP: return a64::x22;
        case SP: return a64::x23;
        case PTR: return a64::x24;
        case PA: return a64::x11;
        case PB: return a64::x12;
        default: return a64::x13;
    }
}

a64::Gp Arm64Machine::v(VReg r) {
    return r == V0 ? a64::x9 : a64::x10;
}

a64::Vec Arm64Machine::d(DReg r) {
    return r == D0 ? a64::d16 : a64::d17;
}

/** any 64 bits into a register: 16 at a time */
void Arm64Machine::constant(const a64::Gp &to, uint64_t value) {
    a.movz(to, Imm(value & 0xFFFF), Imm(0));
    for(int shift = 16; shift < 64; shift += 16) {
        uint64_t part = (value >> shift) & 0xFFFF;
        if(part != 0) a.movk(to, Imm(part), Imm(shift));
    }
}

/**
 * base + offset as an operand of a load or store of `size` bytes. The instruction itself takes an
 * offset of 0 to 4095 times the size, or -256 to 255; anything else is added up in TEMP first.
 */
a64::Mem Arm64Machine::at(PReg base, int32_t offset, int size) {
    bool scaled = offset >= 0 && offset % size == 0 && offset / size < 4096;
    bool small = offset >= -256 && offset <= 255;
    if(scaled || small) return a64::ptr(p(base), offset);
    constant(TEMP, (uint64_t) (int64_t) offset);
    a.add(TEMP, p(base), TEMP);
    return a64::ptr(TEMP);
}

// ---- places in the code

int Arm64Machine::label() {
    labels.push_back(a.newLabel());
    return (int) labels.size() - 1;
}

void Arm64Machine::bind(int which) {
    a.bind(labels[(size_t) which]);
    clean = 0;          // code jumps here: which homes memory is behind is not known
}
void Arm64Machine::jump(int which) { a.b(labels[(size_t) which]); }

// ---- 64-bit whole numbers

void Arm64Machine::v_constant(VReg to, int64_t value) { constant(v(to), (uint64_t) value); }
void Arm64Machine::v_load(VReg to, PReg base, int32_t offset) {
    int home = vm_home(base, offset);
    if(home >= 0 && vm_home_is_read(home)) { seen.vm_read |= 1u << home; a.mov(v(to), VM_HOME[home]); return; }
    if(home >= 0) { passes_differ = true; a.ldr(v(to), at(base, offset, 8)); return; }      // (cannot happen: the passes are the same)
    home = whole_home(base, offset);
    if(home >= 0) { a.mov(v(to), whole_regs[(size_t) home]); return; }
    home = decimal_home(base, offset);                  // (the home, not memory: memory may be behind)
    if(home >= 0) { a.fmov(v(to), DECIMAL_HOME[home]); return; }
    a.ldr(v(to), at(base, offset, 8));
}

/**
 *      a VM register:              memory and its home
 *      a local with a home:        the home (memory too when the homes do not own the numbers)
 *      anything else:              memory
 */
void Arm64Machine::v_store(VReg from, PReg base, int32_t offset) {
    int home = vm_home(base, offset);
    if(home >= 0) {
        a.str(v(from), at(base, offset, 8));
        if(vm_home_is_read(home)) a.mov(VM_HOME[home], v(from));
        return;
    }
    if(base == FP) local_written(offset);
    home = whole_home(base, offset);
    if(home >= 0) {
        a.mov(whole_regs[(size_t) home], v(from));
        home_written(home);
        if(!owning) a.str(v(from), at(base, offset, 8));
        return;
    }
    home = decimal_home(base, offset);
    if(home >= 0) {
        a.fmov(DECIMAL_HOME[home], v(from));
        home_written(DECIMAL_BIT + home);
        if(!owning) a.str(v(from), at(base, offset, 8));
        return;
    }
    a.str(v(from), at(base, offset, 8));
}

void Arm64Machine::whole_operation(VOp op, const a64::Gp &to, const a64::Gp &left, const a64::Gp &right) {
    switch(op) {
        case V_ADD: a.add(to, left, right); break;
        case V_SUB: a.sub(to, left, right); break;
        case V_MUL: a.mul(to, left, right); break;
        case V_AND: a.and_(to, left, right); break;
        case V_OR: a.orr(to, left, right); break;
        case V_XOR: a.eor(to, left, right); break;
        case V_SHL: a.lsl(to, left, right); break;      // (the count modulo 64, as on a PC)
        case V_SAR: a.asr(to, left, right); break;
    }
}

void Arm64Machine::v_operation(VOp op, VReg to, VReg left, VReg right) { whole_operation(op, v(to), v(left), v(right)); }

void Arm64Machine::v_negate(VReg r) { a.neg(v(r), v(r)); }

void Arm64Machine::v_flip_sign(VReg r) {
    constant(TEMP, 0x8000000000000000ull);
    a.eor(v(r), v(r), TEMP);
}

void Arm64Machine::v_extend(VReg r, int bits, bool is_signed) {
    a64::Gp x = v(r), w = v(r).w();
    if(is_signed) {
        if(bits == 8) a.sxtb(x, w);
        else if(bits == 16) a.sxth(x, w);
        else a.sxtw(x, w);
    } else {
        if(bits == 8) a.uxtb(w, w);
        else if(bits == 16) a.uxth(w, w);
        else a.mov(w, w);                   // (writing the low half clears the high one)
    }
}

static a64::CondCode condition(Cond how) {
    switch(how) {
        case LT: return a64::CondCode::kLT;
        case GT: return a64::CondCode::kGT;
        case LE: return a64::CondCode::kLE;
        case GE: return a64::CondCode::kGE;
        case EQ: return a64::CondCode::kEQ;
        default: return a64::CondCode::kNE;
    }
}

void Arm64Machine::v_compare(VReg to, VReg left, VReg right, Cond how) {
    a.cmp(v(left), v(right));
    a.cset(v(to), Imm((uint32_t) condition(how)));
}

void Arm64Machine::v_jump_if(VReg left, VReg right, Cond how, bool holds, int which) {
    a.cmp(v(left), v(right));
    jump_if_whole(how, holds, which);
}

void Arm64Machine::jump_if_whole(Cond how, bool holds, int which) {
    const Label &to = labels[(size_t) which];
    switch(how) {
        case LT: if(holds) a.b_lt(to); else a.b_ge(to); break;
        case GT: if(holds) a.b_gt(to); else a.b_le(to); break;
        case LE: if(holds) a.b_le(to); else a.b_gt(to); break;
        case GE: if(holds) a.b_ge(to); else a.b_lt(to); break;
        case EQ: if(holds) a.b_eq(to); else a.b_ne(to); break;
        default: if(holds) a.b_ne(to); else a.b_eq(to); break;
    }
}

void Arm64Machine::v_not_zero(VReg r) {
    a.cmp(v(r), Imm(0));
    a.cset(v(r), Imm((uint32_t) a64::CondCode::kNE));
}

void Arm64Machine::v_jump_if_not_below(VReg index, PReg size, int which) {
    a.cmp(v(index), p(size));
    a.b_hs(labels[(size_t) which]);
}

void Arm64Machine::v_jump_if_zero(VReg r, int which) { a.cbz(v(r), labels[(size_t) which]); }
void Arm64Machine::v_jump_if_not_zero(VReg r, int which) { a.cbnz(v(r), labels[(size_t) which]); }
void Arm64Machine::v_from_pointer(VReg to, PReg from) { a.mov(v(to), p(from)); }
void Arm64Machine::v_to_pointer(PReg to, VReg from) { a.mov(p(to), v(from)); }

/**
 *      to = left / right;                      // sdiv: toward zero; the smallest number by -1 is itself (no fault)
 *      if(remainder) to = left - to * right;   // msub: so that one leaves 0
 */
void Arm64Machine::v_divide(VReg to, VReg left, VReg right, bool remainder) {
    a.sdiv(TEMP, v(left), v(right));
    if(remainder) a.msub(v(to), TEMP, v(right), v(left));
    else a.mov(v(to), TEMP);
}

/**
 *      to = (int64_t) from;    // fcvtzs: toward zero; not a number gives 0, a value no whole number holds gives the
 *                              // largest or the smallest one - decimal_to_integer() (stdimports.h) to the letter
 */
bool Arm64Machine::v_from_decimal(VReg to, DReg from) {
    a.fcvtzs(v(to), d(from));
    return true;
}

// ---- decimals

void Arm64Machine::d_constant(DReg to, double value) {
    uint64_t bits;
    memcpy(&bits, &value, 8);
    constant(TEMP, bits);
    a.fmov(d(to), TEMP);
}

void Arm64Machine::d_load(DReg to, PReg base, int32_t offset) {
    int home = vm_home(base, offset);
    if(home >= 0 && vm_home_is_read(home)) { seen.vm_read |= 1u << home; a.fmov(d(to), VM_HOME[home]); return; }
    if(home >= 0) { passes_differ = true; a.ldr(d(to), at(base, offset, 8)); return; }      // (cannot happen: the passes are the same)
    home = decimal_home(base, offset);
    if(home >= 0) { a.fmov(d(to), DECIMAL_HOME[home]); return; }
    home = whole_home(base, offset);                    // (the home, not memory: memory may be behind)
    if(home >= 0) { a.fmov(d(to), whole_regs[(size_t) home]); return; }
    a.ldr(d(to), at(base, offset, 8));
}

/** (as v_store: a local with a home is written in the home) */
void Arm64Machine::d_store(DReg from, PReg base, int32_t offset) {
    int home = vm_home(base, offset);
    if(home >= 0) {
        a.str(d(from), at(base, offset, 8));
        if(vm_home_is_read(home)) a.fmov(VM_HOME[home], d(from));
        return;
    }
    if(base == FP) local_written(offset);
    home = decimal_home(base, offset);
    if(home >= 0) {
        a.fmov(DECIMAL_HOME[home], d(from));
        home_written(DECIMAL_BIT + home);
        if(!owning) a.str(d(from), at(base, offset, 8));
        return;
    }
    home = whole_home(base, offset);
    if(home >= 0) {
        a.fmov(whole_regs[(size_t) home], d(from));
        home_written(home);
        if(!owning) a.str(d(from), at(base, offset, 8));
        return;
    }
    a.str(d(from), at(base, offset, 8));
}

void Arm64Machine::d_operation(DOp op, DReg to, DReg left, DReg right) {
    switch(op) {
        case D_ADD: a.fadd(d(to), d(left), d(right)); break;
        case D_SUB: a.fsub(d(to), d(left), d(right)); break;
        case D_MUL: a.fmul(d(to), d(left), d(right)); break;
        case D_DIV: a.fdiv(d(to), d(left), d(right)); break;
    }
}

/**
 * A comparison of decimals gives four answers: less, equal, greater, "one is not a number". The
 * conditions are picked so that the last one makes every comparison false - and != true.
 */
void Arm64Machine::d_compare(VReg to, DReg left, DReg right, Cond how) {
    a.fcmp(d(left), d(right));
    a64::CondCode code = how == LT ? a64::CondCode::kMI : how == GT ? a64::CondCode::kGT : how == LE ? a64::CondCode::kLS
                       : how == GE ? a64::CondCode::kGE : how == EQ ? a64::CondCode::kEQ : a64::CondCode::kNE;
    a.cset(v(to), Imm((uint32_t) code));
}

/** (the conditions of d_compare; each "does not hold" is the exact opposite, so it is taken when one is not a number) */
void Arm64Machine::d_jump_if(DReg left, DReg right, Cond how, bool holds, int which) {
    a.fcmp(d(left), d(right));
    jump_if_decimal(how, holds, which);
}

void Arm64Machine::jump_if_decimal(Cond how, bool holds, int which) {
    const Label &to = labels[(size_t) which];
    switch(how) {
        case LT: if(holds) a.b_mi(to); else a.b_pl(to); break;
        case GT: if(holds) a.b_gt(to); else a.b_le(to); break;
        case LE: if(holds) a.b_ls(to); else a.b_hi(to); break;
        case GE: if(holds) a.b_ge(to); else a.b_lt(to); break;
        case EQ: if(holds) a.b_eq(to); else a.b_ne(to); break;
        default: if(holds) a.b_ne(to); else a.b_eq(to); break;
    }
}

void Arm64Machine::d_from_whole(DReg to, VReg from) { a.scvtf(d(to), v(from)); }

void Arm64Machine::d_square_root(DReg to, DReg from) { a.fsqrt(d(to), d(from)); }

void Arm64Machine::d_absolute(DReg to, DReg from) { a.fabs(d(to), d(from)); }

bool Arm64Machine::d_round(DReg to, DReg from, bool up) {
    if(up) a.frintp(d(to), d(from)); else a.frintm(d(to), d(from));
    return true;
}

// ---- working in the homes

/** the register a local whole number is read from: its home, or `scratch` after loading it there */
a64::Gp Arm64Machine::whole_local(int32_t offset, const a64::Gp &scratch) {
    int home = whole_home(FP, offset);
    if(home >= 0) return whole_regs[(size_t) home];
    home = decimal_home(FP, offset);            // (a local with a decimal home: its bits, from the home - memory may be behind)
    if(home >= 0) a.fmov(scratch, DECIMAL_HOME[home]);
    else a.ldr(scratch, at(FP, offset, 8));
    return scratch;
}

/** the register to compute a local's new whole number in: its home, or `scratch` */
a64::Gp Arm64Machine::whole_result(int32_t offset, const a64::Gp &scratch) {
    int home = whole_home(FP, offset);
    return home >= 0 ? whole_regs[(size_t) home] : scratch;
}

/**
 * After computing in whole_result(): the number is where the local lives.
 *      a whole home:       it is there already (memory too when the homes do not own the numbers)
 *      a decimal home:     the bits go into it
 *      no home:            memory
 */
void Arm64Machine::whole_local_written(int32_t offset, const a64::Gp &from) {
    local_written(offset);
    int home = whole_home(FP, offset);
    if(home >= 0) {
        home_written(home);
        if(!owning) a.str(from, at(FP, offset, 8));
        return;
    }
    home = decimal_home(FP, offset);
    if(home >= 0) {
        a.fmov(DECIMAL_HOME[home], from);
        home_written(DECIMAL_BIT + home);
        if(!owning) a.str(from, at(FP, offset, 8));
        return;
    }
    a.str(from, at(FP, offset, 8));
}

a64::Vec Arm64Machine::decimal_local(int32_t offset, const a64::Vec &scratch) {
    int home = decimal_home(FP, offset);
    if(home >= 0) return DECIMAL_HOME[home];
    home = whole_home(FP, offset);              // (a local with a whole home: its bits, from the home - memory may be behind)
    if(home >= 0) a.fmov(scratch, whole_regs[(size_t) home]);
    else a.ldr(scratch, at(FP, offset, 8));
    return scratch;
}

a64::Vec Arm64Machine::decimal_result(int32_t offset, const a64::Vec &scratch) {
    int home = decimal_home(FP, offset);
    return home >= 0 ? DECIMAL_HOME[home] : scratch;
}

/** (as whole_local_written, the other way round) */
void Arm64Machine::decimal_local_written(int32_t offset, const a64::Vec &from) {
    local_written(offset);
    int home = decimal_home(FP, offset);
    if(home >= 0) {
        home_written(DECIMAL_BIT + home);
        if(!owning) a.str(from, at(FP, offset, 8));
        return;
    }
    home = whole_home(FP, offset);
    if(home >= 0) {
        a.fmov(whole_regs[(size_t) home], from);
        home_written(home);
        if(!owning) a.str(from, at(FP, offset, 8));
        return;
    }
    a.str(from, at(FP, offset, 8));
}

void Arm64Machine::slot_operation(VOp op, int32_t to, int32_t left, int32_t right) {
    a64::Gp l = whole_local(left, v(V0)), r = whole_local(right, v(V1)), result = whole_result(to, v(V0));
    whole_operation(op, result, l, r);
    whole_local_written(to, result);
}

/** (a small constant is part of the instruction: add, subtract, the shifts) */
void Arm64Machine::slot_operation_constant(VOp op, int32_t to, int32_t left, int64_t right) {
    a64::Gp l = whole_local(left, v(V0)), result = whole_result(to, v(V0));
    bool small = right > -4096 && right < 4096;
    if(op == V_ADD && small) { if(right >= 0) a.add(result, l, Imm(right)); else a.sub(result, l, Imm(-right)); }
    else if(op == V_SUB && small) { if(right >= 0) a.sub(result, l, Imm(right)); else a.add(result, l, Imm(-right)); }
    else if(op == V_SHL) a.lsl(result, l, Imm(right & 63));
    else if(op == V_SAR) a.asr(result, l, Imm(right & 63));
    else {
        constant(v(V1), (uint64_t) right);
        whole_operation(op, result, l, v(V1));
    }
    whole_local_written(to, result);
}

void Arm64Machine::slot_jump_if(int32_t left, int32_t right, Cond how, bool holds, int which) {
    a64::Gp l = whole_local(left, v(V0)), r = whole_local(right, v(V1));
    a.cmp(l, r);
    jump_if_whole(how, holds, which);
}

void Arm64Machine::slot_jump_if_constant(int32_t left, int64_t right, Cond how, bool holds, int which) {
    a64::Gp l = whole_local(left, v(V0));
    if(right >= 0 && right < 4096) a.cmp(l, Imm(right));
    else {
        constant(v(V1), (uint64_t) right);
        a.cmp(l, v(V1));
    }
    jump_if_whole(how, holds, which);
}

void Arm64Machine::slot_jump_if_zero(int32_t slot, bool is_zero, int which) {
    a64::Gp value = whole_local(slot, v(V0));
    if(is_zero) a.cbz(value, labels[(size_t) which]); else a.cbnz(value, labels[(size_t) which]);
}

void Arm64Machine::slot_decimal_operation(DOp op, int32_t to, int32_t left, int32_t right) {
    a64::Vec l = decimal_local(left, d(D0)), r = decimal_local(right, d(D1)), result = decimal_result(to, d(D0));
    switch(op) {
        case D_ADD: a.fadd(result, l, r); break;
        case D_SUB: a.fsub(result, l, r); break;
        case D_MUL: a.fmul(result, l, r); break;
        case D_DIV: a.fdiv(result, l, r); break;
    }
    decimal_local_written(to, result);
}

void Arm64Machine::slot_decimal_jump_if(int32_t left, int32_t right, Cond how, bool holds, int which) {
    a64::Vec l = decimal_local(left, d(D0)), r = decimal_local(right, d(D1));
    a.fcmp(l, r);
    jump_if_decimal(how, holds, which);
}

void Arm64Machine::slot_decimal_jump_if_constant(int32_t left, double right, Cond how, bool holds, int which) {
    a64::Vec l = decimal_local(left, d(D0));
    d_constant(D1, right);
    a.fcmp(l, d(D1));
    jump_if_decimal(how, holds, which);
}

void Arm64Machine::slot_whole_to_decimal(int32_t to, int32_t from) {
    a64::Gp value = whole_local(from, v(V0));
    a64::Vec result = decimal_result(to, d(D0));
    a.scvtf(result, value);
    decimal_local_written(to, result);
}

// ---- a local and memory elsewhere: read into the local's home, written from it

static int shift_of(int bytes);         // (below, with the items of a number array)

static void load_of(a64::Assembler &a, const a64::Gp &to, const a64::Mem &from, int bytes, bool is_signed) {
    a64::Gp x = to, w = to.w();
    if(bytes == 1) { if(is_signed) a.ldrsb(x, from); else a.ldrb(w, from); }
    else if(bytes == 2) { if(is_signed) a.ldrsh(x, from); else a.ldrh(w, from); }
    else if(bytes == 4) { if(is_signed) a.ldrsw(x, from); else a.ldr(w, from); }
    else a.ldr(x, from);
}

static void store_of(a64::Assembler &a, const a64::Gp &from, const a64::Mem &to, int bytes) {
    if(bytes == 1) a.strb(from.w(), to);
    else if(bytes == 2) a.strh(from.w(), to);
    else if(bytes == 4) a.str(from.w(), to);
    else a.str(from, to);
}

/**
 *      fp[to] = *(int64 *) (base + offset);        // straight into the home of `to`, whole or decimal
 */
void Arm64Machine::slot_load(int32_t to, PReg base, int32_t offset) {
    if(decimal_home(FP, to) >= 0) {
        a64::Vec result = decimal_result(to, d(D0));
        a.ldr(result, at(base, offset, 8));
        decimal_local_written(to, result);
        return;
    }
    a64::Gp result = whole_result(to, v(V0));
    a.ldr(result, at(base, offset, 8));
    whole_local_written(to, result);
}

/**
 *      fp[to] = the 1, 2 or 4 bytes at base + offset, widened;
 */
void Arm64Machine::slot_narrow_load(int32_t to, PReg base, int32_t offset, int bytes, bool is_signed) {
    a64::Gp result = whole_result(to, v(V0));
    load_of(a, result, at(base, offset, bytes), bytes, is_signed);
    whole_local_written(to, result);
}

/**
 *      *(int64 *) (base + offset) = fp[from];      // straight from the home of `from`, whole or decimal
 */
void Arm64Machine::slot_store(int32_t from, PReg base, int32_t offset) {
    int home = decimal_home(FP, from);
    if(home >= 0) { a.str(DECIMAL_HOME[home], at(base, offset, 8)); return; }
    a64::Gp value = whole_local(from, v(V0));
    a.str(value, at(base, offset, 8));
}

void Arm64Machine::slot_narrow_store(int32_t from, PReg base, int32_t offset, int bytes) {
    a64::Gp value = whole_local(from, v(V0));
    store_of(a, value, at(base, offset, bytes), bytes);
}

/**
 *      if((uint64) fp[index] >= size) goto label;  // the index where it lives
 */
void Arm64Machine::slot_jump_if_not_below(int32_t index, PReg size, int which) {
    a64::Gp i = whole_local(index, v(V1));
    a.cmp(i, p(size));
    a.b_hs(labels[(size_t) which]);
}

/**
 *      fp[to] = base[fp[index]];       // items of `bytes` bytes; the index from its home, the item into the home of `to`
 */
void Arm64Machine::slot_item_load(int32_t to, PReg base, int32_t index, int bytes, bool is_signed) {
    a64::Gp i = whole_local(index, v(V1));
    a64::Mem item = bytes == 1 ? a64::ptr(p(base), i) : a64::ptr(p(base), i, a64::lsl((uint32_t) shift_of(bytes)));
    if(bytes == 8 && decimal_home(FP, to) >= 0) {
        a64::Vec result = decimal_result(to, d(D0));
        a.ldr(result, item);
        decimal_local_written(to, result);
        return;
    }
    a64::Gp result = whole_result(to, v(V0));
    load_of(a, result, item, bytes, is_signed);
    whole_local_written(to, result);
}

/**
 *      base[fp[index]] = fp[from];     // the index and the number from their homes
 */
void Arm64Machine::slot_item_store(int32_t from, PReg base, int32_t index, int bytes) {
    a64::Gp i = whole_local(index, v(V1));
    a64::Mem item = bytes == 1 ? a64::ptr(p(base), i) : a64::ptr(p(base), i, a64::lsl((uint32_t) shift_of(bytes)));
    int home = decimal_home(FP, from);
    if(bytes == 8 && home >= 0) { a.str(DECIMAL_HOME[home], item); return; }
    a64::Gp value = whole_local(from, v(V0));
    store_of(a, value, item, bytes);
}

// ---- pointers

void Arm64Machine::p_constant(PReg to, uintptr_t value) { constant(p(to), (uint64_t) value); }
void Arm64Machine::p_load(PReg to, PReg base, int32_t offset) {
    int home = object_home(base, offset);       // a local's object that lives in a register: a move, no load
    if(home >= 0) { a.mov(p(to), object_regs[(size_t) home]); return; }
    a.ldr(p(to), at(base, offset, 8));
    if(to == FP) reload_local_homes();          // a new frame pointer: the stack moved, or C++ ran
}
void Arm64Machine::p_store(PReg from, PReg base, int32_t offset) { a.str(p(from), at(base, offset, 8)); }
/** (a local's object that lives in a register too: the slot and the copy) */
void Arm64Machine::p_store_object(PReg from, PReg base, int32_t offset) {
    a.str(p(from), at(base, offset, 8));
    int home = object_home(base, offset);
    if(home >= 0) a.mov(object_regs[(size_t) home], p(from));
}
void Arm64Machine::p_load_32(PReg to, PReg base, int32_t offset) { a.ldr(p(to).w(), at(base, offset, 4)); }
void Arm64Machine::p_load_8(PReg to, PReg base, int32_t offset) { a.ldrb(p(to).w(), at(base, offset, 1)); }
void Arm64Machine::p_load_int(PReg to, PReg base, int32_t offset) { a.ldrsw(p(to), at(base, offset, 4)); }
void Arm64Machine::p_store_32(PReg from, PReg base, int32_t offset) { a.str(p(from).w(), at(base, offset, 4)); }
void Arm64Machine::p_store_8(PReg from, PReg base, int32_t offset) { a.strb(p(from).w(), at(base, offset, 1)); }
void Arm64Machine::p_move(PReg to, PReg from) { a.mov(p(to), p(from)); }

void Arm64Machine::p_multiply(PReg r, uint32_t by) {
    constant(TEMP, by);
    a.mul(p(r), p(r), TEMP);
}

void Arm64Machine::p_and(PReg r, uint32_t mask) {
    constant(TEMP, mask);
    a.and_(p(r), p(r), TEMP);
}

void Arm64Machine::p_jump_if_machine_stack_below(PReg limit, int which) {
    a.mov(TEMP, a64::sp);
    a.cmp(TEMP, p(limit));
    a.b_lo(labels[(size_t) which]);
}

void Arm64Machine::p_add(PReg to, PReg from, int32_t amount) {
    if(amount >= 0 && amount < 4096) a.add(p(to), p(from), Imm(amount));
    else if(amount < 0 && amount > -4096) a.sub(p(to), p(from), Imm(-amount));
    else {
        constant(TEMP, (uint64_t) (int64_t) amount);
        a.add(p(to), p(from), TEMP);
    }
}

void Arm64Machine::p_add_scaled(PReg to, PReg base, PReg index, int shift) {
    a.lsl(TEMP, p(index), Imm(shift));
    a.add(p(to), p(base), TEMP);
}

void Arm64Machine::p_subtract(PReg to, PReg left, PReg right) { a.sub(p(to), p(left), p(right)); }
void Arm64Machine::p_shift_right(PReg r, int bits) { a.asr(p(r), p(r), Imm(bits)); }
void Arm64Machine::p_low_bits(PReg r, int bits) { a.ubfx(p(r), p(r), Imm(0), Imm(bits)); }
void Arm64Machine::p_jump_if_zero(PReg r, int which) { a.cbz(p(r), labels[(size_t) which]); }
void Arm64Machine::p_jump_if_not_zero(PReg r, int which) { a.cbnz(p(r), labels[(size_t) which]); }

void Arm64Machine::p_jump_if(PReg left, PReg right, PCond how, int which) {
    a.cmp(p(left), p(right));
    if(how == P_EQ) a.b_eq(labels[(size_t) which]);
    else if(how == P_NE) a.b_ne(labels[(size_t) which]);
    else a.b_hs(labels[(size_t) which]);
}

void Arm64Machine::p_jump_if_equals(PReg r, int32_t value, int which) {
    constant(TEMP, (uint64_t) (int64_t) value);
    a.cmp(p(r), TEMP);
    a.b_eq(labels[(size_t) which]);
}

void Arm64Machine::p_jump_if_bits(PReg r, uint32_t mask, bool any_set, int which) {
    constant(TEMP, mask);
    a.tst(p(r).w(), TEMP.w());
    if(any_set) a.b_ne(labels[(size_t) which]);
    else a.b_eq(labels[(size_t) which]);
}

// ---- the items of a number array

static int shift_of(int bytes) { return bytes == 1 ? 0 : bytes == 2 ? 1 : bytes == 4 ? 2 : 3; }

void Arm64Machine::item_load(VReg to, PReg base, PReg index, int bytes, bool is_signed) {
    a64::Mem item = bytes == 1 ? a64::ptr(p(base), p(index)) : a64::ptr(p(base), p(index), a64::lsl((uint32_t) shift_of(bytes)));
    a64::Gp x = v(to), w = v(to).w();
    if(bytes == 1) { if(is_signed) a.ldrsb(x, item); else a.ldrb(w, item); }
    else if(bytes == 2) { if(is_signed) a.ldrsh(x, item); else a.ldrh(w, item); }
    else if(bytes == 4) { if(is_signed) a.ldrsw(x, item); else a.ldr(w, item); }
    else a.ldr(x, item);
}

void Arm64Machine::narrow_load(VReg to, PReg base, int32_t offset, int bytes, bool is_signed) {
    a64::Mem field = at(base, offset, bytes);
    a64::Gp x = v(to), w = v(to).w();
    if(bytes == 1) { if(is_signed) a.ldrsb(x, field); else a.ldrb(w, field); }
    else if(bytes == 2) { if(is_signed) a.ldrsh(x, field); else a.ldrh(w, field); }
    else if(bytes == 4) { if(is_signed) a.ldrsw(x, field); else a.ldr(w, field); }
    else a.ldr(x, field);
}

void Arm64Machine::narrow_store(VReg from, PReg base, int32_t offset, int bytes) {
    a64::Mem field = at(base, offset, bytes);
    a64::Gp x = v(from), w = v(from).w();
    if(bytes == 1) a.strb(w, field);
    else if(bytes == 2) a.strh(w, field);
    else if(bytes == 4) a.str(w, field);
    else a.str(x, field);
}

void Arm64Machine::item_store(VReg from, PReg base, PReg index, int bytes) {
    a64::Mem item = bytes == 1 ? a64::ptr(p(base), p(index)) : a64::ptr(p(base), p(index), a64::lsl((uint32_t) shift_of(bytes)));
    a64::Gp x = v(from), w = v(from).w();
    if(bytes == 1) a.strb(w, item);
    else if(bytes == 2) a.strh(w, item);
    else if(bytes == 4) a.str(w, item);
    else a.str(x, item);
}

// ---- C++

/**
 * Whole numbers and pointers go in x0, x1 ... in order, decimals in d0, d1 ... in order - each kind
 * counted on its own. No scratch register is an argument register, so nothing is overwritten
 * before it is read.
 */
void Arm64Machine::call(void *function, const std::vector<Arg> &arguments) {
    static const a64::Gp whole[8] = { a64::x0, a64::x1, a64::x2, a64::x3, a64::x4, a64::x5, a64::x6, a64::x7 };
    static const a64::Vec decimals[8] = { a64::d0, a64::d1, a64::d2, a64::d3, a64::d4, a64::d5, a64::d6, a64::d7 };
    int next_whole = 0, next_decimal = 0;
    cppCallsMade++;
    if(frame_live) {
        write_homes_back();                     // C++ reads the frame from memory (no scratch register is used for it)
        if(lazy_state) make_fiber_state_right();    // ... and the fiber, to know what runs
        save_borrowed_homes();                  // ... and is free to use their registers (the arguments go into some)
    }
    for(const Arg &arg : arguments) {
        switch(arg.kind) {
            case Arg::POINTER: a.mov(whole[next_whole++], p(arg.p)); break;
            case Arg::VALUE: a.mov(whole[next_whole++], v(arg.v)); break;
            case Arg::CONSTANT: constant(whole[next_whole++], (uint64_t) arg.c); break;
            case Arg::DECIMAL: a.fmov(decimals[next_decimal++], d(arg.d)); break;
        }
    }
    constant(CALL, (uint64_t) (uintptr_t) function);
    a.blr(CALL);
    reload_vm_homes();          // (x0 and d0, the result, are not among them)
    if(frame_live) {
        restore_borrowed_homes();
        reload_object_homes_after_cpp();
    }
}

void Arm64Machine::result_to_value(VReg to) { a.mov(v(to), a64::x0); }
void Arm64Machine::result_to_pointer(PReg to) { a.mov(p(to), a64::x0); }
void Arm64Machine::result_to_decimal(DReg to) { a.fmov(d(to), a64::d0); }

// ---- the shape of a compiled function

void Arm64Machine::door_enter() {
    // x29 (the frame) and x30 (where to return to), then the six registers we reserve
    a.stp(a64::x29, a64::x30, a64::ptr_pre(a64::sp, -160));
    a.stp(a64::x19, a64::x20, a64::ptr(a64::sp, 16));
    a.stp(a64::x21, a64::x22, a64::ptr(a64::sp, 32));
    a.stp(a64::x23, a64::x24, a64::ptr(a64::sp, 48));
    a.stp(a64::x25, a64::x26, a64::ptr(a64::sp, 64));       // (the homes of the locals)
    a.stp(a64::x27, a64::x28, a64::ptr(a64::sp, 80));
    a.stp(a64::d8, a64::d9, a64::ptr(a64::sp, 96));
    a.stp(a64::d10, a64::d11, a64::ptr(a64::sp, 112));
    a.stp(a64::d12, a64::d13, a64::ptr(a64::sp, 128));
    a.stp(a64::d14, a64::d15, a64::ptr(a64::sp, 144));
    a.mov(a64::x19, a64::x0);           // thread
    a.mov(a64::x21, a64::x2);           // registers
}

void Arm64Machine::door_leave() {
    a.ldp(a64::x19, a64::x20, a64::ptr(a64::sp, 16));
    a.ldp(a64::x21, a64::x22, a64::ptr(a64::sp, 32));
    a.ldp(a64::x23, a64::x24, a64::ptr(a64::sp, 48));
    a.ldp(a64::x25, a64::x26, a64::ptr(a64::sp, 64));
    a.ldp(a64::x27, a64::x28, a64::ptr(a64::sp, 80));
    a.ldp(a64::d8, a64::d9, a64::ptr(a64::sp, 96));
    a.ldp(a64::d10, a64::d11, a64::ptr(a64::sp, 112));
    a.ldp(a64::d12, a64::d13, a64::ptr(a64::sp, 128));
    a.ldp(a64::d14, a64::d15, a64::ptr(a64::sp, 144));
    a.ldp(a64::x29, a64::x30, a64::ptr_post(a64::sp, 160));
    a.ret(a64::x30);
}

// The body calls C++, which uses x30 for ITS return address: ours is kept in the body's frame.
// 48 bytes: x29 and x30, the three slots of frame_store(), 8 unused - and from 48 on a place for each borrowed home
// this function has, where it is kept around a call into C++ (save_borrowed_homes; home_locals works the size out:
// a function without borrowed homes keeps the 48, which is what a deep recursion pays for every call it is in).
// sp stays at a multiple of 16.
void Arm64Machine::body_enter() {
    a.stp(a64::x29, a64::x30, a64::ptr_pre(a64::sp, -body_frame));
    // the index of this call, as a direct call hands it over in x17 (hand_over_call_index; a body C++ entered writes
    // its own over it right away: fiber_state_is_right)
    if(lazy_state) a.str(TEMP.w(), a64::ptr(a64::sp, FRAME_CALL_INDEX));
    reload_vm_homes();
}

void Arm64Machine::body_return() {
    a.ldp(a64::x29, a64::x30, a64::ptr_post(a64::sp, body_frame));
    a.ret(a64::x30);
}

void Arm64Machine::call_label(int which) { a.bl(labels[(size_t) which]); }
void Arm64Machine::frame_store(int slot, PReg from) { a.str(p(from), a64::ptr(a64::sp, 16 + slot * 8)); }
void Arm64Machine::frame_load(PReg to, int slot) { a.ldr(p(to), a64::ptr(a64::sp, 16 + slot * 8)); }

void Arm64Machine::call_compiled(PReg target) {
    hand_over_call_index();
    a.blr(p(target));
    note_call_site();
    reload_vm_homes();          // the callee wrote VM registers (memory is right: see the top of this file)
}

/** the same, of a door in this very function (a function that calls itself): one `bl`, no address to load */
void Arm64Machine::call_compiled_label(int which) {
    hand_over_call_index();
    a.bl(labels[(size_t) which]);
    note_call_site();
    reload_vm_homes();
}
void Arm64Machine::return_code(int code) { constant(a64::x0, (uint64_t) code); }

void Arm64Machine::jump_through_table(PReg table, PReg index) {
    a.ldr(CALL, a64::ptr(p(table), p(index), a64::lsl(3)));
    a.br(CALL);
}

/**
 *      x16 = *entry;                                           // the optimized code of this function, once there is some
 *      if(x16 != null && sp >= thread->optimizedStackFloor) goto x16;
 * At a door, before body_enter: x17 holds the index a direct call handed over and stays as it is; x9 is scratch.
 */
void Arm64Machine::enter_optimized_code_if_any(void *entry) {
    Label stay = a.newLabel();
    constant(CALL, (uint64_t) (uintptr_t) entry);
    a.ldr(CALL, a64::ptr(CALL));
    a.cbz(CALL, stay);
    a.ldr(a64::x9, a64::ptr(a64::x19, (int32_t) offsetof(sharp_thread, optimizedStackFloor)));
    a.mov(a64::x10, a64::sp);
    a.cmp(a64::x10, a64::x9);
    a.b_lo(stay);
    a.br(CALL);
    a.bind(stay);
}

/** every copy in a CPU register is read again: the VM registers, the locals, their objects */
void Arm64Machine::optimized_code_fell_back() {
    reload_vm_homes();
    reload_local_homes();
}

/** (also when this pass did something the pass before said the function never does: such code is not installed) */
bool Arm64Machine::failed() { return errors.failed || passes_differ; }

} // namespace armjit

#endif // SHARP_JIT_ARM64
