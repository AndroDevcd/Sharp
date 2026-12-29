//
// Direct calls: compiled code calling compiled code without going through C++.
//
// THE SLOW WAY (opcode/calls.cpp, still used when the callee is not compiled yet)
//      machine code -> jit_rt_call() -> prepare_method() -> the callee's machine code
//      ... RET -> jit_rt_leave() -> return_method() -> back out through all of them
// Two C++ functions on the way in, two on the way out, each looking up the
// running thread again. That was 16-21 ns per call when everything else in a
// loop cost about 3.
//
// THE DIRECT WAY (this file)
// The caller's machine code does what prepare_method() does - point fp / sp at
// the callee - and then calls the callee's machine code itself. RET does what
// return_method() does.
//
// THE RECORD OF HOW TO GET BACK (a `frame` in task->frames) IS NOT WRITTEN BY A
// DIRECT CALL: tag [LAZY-RECORD]. It was five fields, about fifteen instructions,
// for a list that is read only when C++ pops a frame, for a stack trace, by an
// exception going up and when a fiber is continued. A direct call leaves two
// things instead, both free:
//      - the machine call puts the address it returns to into the callee's
//        machine frame, and the seven bytes at that address are a MARK
//        (call_site_mark): an instruction that does nothing and holds a number,
//        which names the calling function and the calling instruction
//      - how far the caller's fp is below sp (FRAME_FP_BELOW_SP), which the
//        caller keeps for its own return anyway
// When compiled code leaves register mode (save_frame_state, x64_generator.cpp)
// the records that are missing are written from those: jit_rt_fill_frames, at
// the end of this file. So the list of callers and the stack slots are EXACTLY
// as the slow way leaves them whenever anything else can look. Stack traces,
// exceptions, the garbage collector and continuing a fiber need no change, and
// a direct call can be mixed freely with the slow way and the interpreter.
//
// What the slow way also keeps - which function runs NOW and where its frame
// is: task->current, rom, pc, fp, sp - a direct call does not write, neither on
// the way in nor on the way back. Machine code has them in registers and writes
// them when it leaves register mode: [LAZY-STATE], "WHAT RUNS, IN REGISTERS
// ONLY" in x64_generator.cpp.
//
// C++ comparison: prepare_method() + return_method() inlined at the call site,
// the way a C++ compiler inlines a small function - minus everything that is
// known when the caller is compiled (the callee, its frame size, both pcs).
//
// Kept on the slow way: CALLD and INVOKE_DELEGATE (the callee is not known),
// RET with an exception, and builds with SAFE_EXECUTION or SHARP_TYPE_CHECK
// (prepare_method() checks things there).
//

#include "../x64_generator.h"
#include "../../../memory/function_value.h"
#include "../../../multitasking/thread/stack_limits.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace asmjit;

namespace x64jit {

static_assert(sizeof(::frame) == 40, "x64 jit: direct calls index task->frames by 40 bytes");
static_assert(sizeof(opcode_instr) == 4, "x64 jit: an instruction word is 4 bytes");
static_assert(FRAME_OF_CALLER == FRAME_SIZE + 8, "x64 jit: a caller's machine frame lies behind ours and the return address");

// ---------------------------------------------------------------------------------
// [LAZY-RECORD] THE CALL SITES: what the mark after a direct call names
// ---------------------------------------------------------------------------------

/** one direct call in compiled code: what the frame record of that call says, as far as it is known when the code is written */
struct jit_call_site {
    int32_t caller;         // frame.returnAddress: the address of the function that calls
    // How many bytes of its own the CALLER'S machine frame has below the 24 every compiled function keeps: 0 for this
    // compiler's code; the optimizing compiler's code keeps its values there (jit/optimizing/x64/code_writer.h). The
    // caller's 24 bytes are that much further from the callee's than FRAME_OF_CALLER says.
    // The top bit (HAS_BUILT_IN_CALLERS: the number is negative) says the caller was built into another function,
    // so there are more records to write than this one: builtInCallersOf(the site's number).
    int32_t callerFrameExtra;
    opcode_instr *pc;       // frame.pc: the calling instruction (its last word)
};

// The sites are kept in blocks that never move, so a number stays good while other functions are
// compiled: a block is made by the compiling thread (which holds the jit lock, jit_try_compile) before
// any code with a number in it can run, and read by any thread without a lock.
static const uint32_t SITE_BLOCK = 4096, SITE_BLOCKS = 65536;
static std::atomic<jit_call_site*> siteBlocks[SITE_BLOCKS];
static std::atomic<uint32_t> siteCount{0};

/** the number of a new call site */
static uint32_t new_call_site(int32_t caller, opcode_instr *pc, int32_t callerFrameExtra = 0) {
    const uint32_t number = siteCount.load(std::memory_order_relaxed);
    if(number / SITE_BLOCK >= SITE_BLOCKS) {
        fprintf(stderr, "sharp: the machine-code compiler has no room for another call site\n");
        abort();
    }
    jit_call_site *block = siteBlocks[number / SITE_BLOCK].load(std::memory_order_acquire);
    if(block == nullptr) {
        block = (jit_call_site*) calloc(SITE_BLOCK, sizeof(jit_call_site));
        if(block == nullptr) { fprintf(stderr, "sharp: out of memory (call sites)\n"); abort(); }
        siteBlocks[number / SITE_BLOCK].store(block, std::memory_order_release);
    }
    block[number % SITE_BLOCK].caller = caller;
    block[number % SITE_BLOCK].callerFrameExtra = callerFrameExtra;
    block[number % SITE_BLOCK].pc = pc;
    siteCount.store(number + 1, std::memory_order_release);
    return number;
}

/** the three bytes a mark begins with: `nop dword ptr [rax + a 32-bit number]` */
static const uint8_t CALL_MARK[3] = { 0x0F, 0x1F, 0x80 };

/**
 * The mark of a direct call: it must be the very next thing after the machine call, because the
 * address the callee returns to is how the mark is found.
 *
 *      // (runs nothing: the processor skips it)
 *      nop [rax + number];         number = new_call_site(this function, callPc)
 */
void X64Generator::call_site_mark(opcode_instr *callPc) {
    const uint32_t number = new_call_site((int32_t)function->address, callPc);
    a.embed(CALL_MARK, sizeof(CALL_MARK));
    a.embed(&number, sizeof(number));
}

// ---- the callers that were built in (x64_generator.h, jit_built_in_caller): by the number of the call's site.
// Kept like the sites themselves: in blocks that never move, each entry written (under the jit lock) before any
// code with that site's number can run, and never changed or freed - so jit_rt_fill_frames reads them without a lock.
static const int32_t HAS_BUILT_IN_CALLERS = INT32_MIN;
struct built_in_callers {
    int32_t callerFirstSlot = 0;                // where the calling function's frame starts in the outermost function's
    std::vector<jit_built_in_caller> callers;   // outermost first
};
static std::atomic<const built_in_callers**> builtInBlocks[SITE_BLOCKS];

static void keepBuiltInCallers(uint32_t site, const built_in_callers *callers) {
    const built_in_callers **block = builtInBlocks[site / SITE_BLOCK].load(std::memory_order_acquire);
    if(block == nullptr) {
        block = (const built_in_callers**) calloc(SITE_BLOCK, sizeof(const built_in_callers*));
        if(block == nullptr) { fprintf(stderr, "sharp: out of memory (call sites)\n"); abort(); }
        builtInBlocks[site / SITE_BLOCK].store(block, std::memory_order_release);
    }
    block[site % SITE_BLOCK] = callers;
}

static const built_in_callers *builtInCallersOf(uint32_t site) {
    const built_in_callers **block = builtInBlocks[site / SITE_BLOCK].load(std::memory_order_acquire);
    return block != nullptr ? block[site % SITE_BLOCK] : nullptr;
}

/**
 * FOR THE OPTIMIZING COMPILER, whose code makes direct calls of its own (jit/optimizing/x64/write_calls.cpp): the
 * seven bytes of the mark for a call that `caller` makes at instruction `callPc`, from a machine frame with
 * `callerFrameExtra` bytes of its own below the 24 every compiled function keeps.
 * A caller that was built into another function: its frame starts at frame slot `callerFirstSlot` of the outermost
 * function's, and `builtInCallers` are the records of the calls that were never made, outermost first.
 */
void jit_call_mark(uint8_t mark[CALL_MARK_BYTES], const sharp_function *caller, opcode_instr *callPc, int32_t callerFrameExtra,
                   int32_t callerFirstSlot, const std::vector<jit_built_in_caller> &builtInCallers) {
    const bool builtIn = !builtInCallers.empty();
    const uint32_t number = new_call_site((int32_t)caller->address, callPc, callerFrameExtra | (builtIn ? HAS_BUILT_IN_CALLERS : 0));
    if(builtIn) keepBuiltInCallers(number, new built_in_callers{ callerFirstSlot, builtInCallers });
    memcpy(mark, CALL_MARK, sizeof(CALL_MARK));
    memcpy(mark + sizeof(CALL_MARK), &number, sizeof(number));
}

/**
 * The most records a list of callers may hold: fiber::frameLimit, which is the same for every
 * fiber (fiber.cpp). A direct call tests the callee's place against it - a number in the code,
 * nothing read from memory - so a recursion without end still ends as a stack_overflow_exception
 * on the slow way (prepare_method), also for a function that uses no stack slot at all.
 */
static int32_t frame_limit() {
    const size_t limit = virtualStackSize - (size_t)vm.mf.threadLocals;
    return limit > (size_t)INT32_MAX ? INT32_MAX : (int32_t)limit;
}

static_assert(sizeof(jit_call_site) == 16 && offsetof(jit_call_site, pc) == 8, "x64 jit: fillFrames reads a call site by 16 bytes");
static_assert(SITE_BLOCK == 4096, "x64 jit: fillFrames divides a site's number by 4096 with a shift");
static_assert(sizeof(std::atomic<jit_call_site*>) == sizeof(jit_call_site*), "x64 jit: fillFrames reads a block's address as a plain pointer");

// ---------------------------------------------------------------------------------
// [LAZY-RECORD] WHICH CALLS STILL WRITE THE RECORD THEMSELVES
//
// Writing a record late costs more than writing it at the call: it is only cheaper when it is
// never written. So a call whose record WILL be read writes it as it always did. That is a call
// of a small function that is one call of the VM - an interrupt (INT): comparing two texts,
// joining them, a list's primitive; the library's `asm` functions, which are never pasted into
// their callers - or of a small function that wraps one. Their record is read on every call,
// because the VM's own code is entered on every call.
//
// A wrong "yes" costs a record nobody read, which is what every direct call cost before; a wrong
// "no" costs the longer way of writing it (fillFrames). Neither is a mistake.
// ---------------------------------------------------------------------------------
static const int32_t WANTS_RECORD_MOST_WORDS = 96;

/** levels: how many calls deep to look (1: the function itself and what it calls) */
static bool wants_record(const sharp_function *f, int levels) {
    if(f->bytecode == nullptr || f->bytecodeSize <= 0 || f->bytecodeSize > WANTS_RECORD_MOST_WORDS) return false;
    for(Int at = 0; at < f->bytecodeSize; at += instruction_length(GET_OP(f->bytecode[at]))) {
        const uint32_t word = f->bytecode[at];
        const int o = GET_OP(word);
        if(o == Opcode::INT) return true;
        if(o == Opcode::CALL && levels > 0) {
            const Int address = GET_Da(word);
            if(address > 0 && address < (Int) vm.mf.methods && vm.methods + address != f
               && wants_record(vm.methods + address, levels - 1)) return true;
        }
    }
    return false;
}

/**
 * [LAZY-RECORD] fillFrames: writes the frame records that direct calls left out, from this
 * function's machine frame up to the first frame whose record is written. Once a function, placed
 * behind its code; reached by a machine call from where the function leaves register mode
 * (save_frame_state) and from a call that writes its record itself (direct_call), in the middle
 * of whatever the instruction was doing: EVERY register is as it was when it returns.
 *
 *      uintptr_t *m = our machine frame;                       // r8
 *      sharp_function *callee = this function;                 // r9
 *      stack_item *calleeFp = fp;                              // r10
 *      if(m.place >= task->frameSize) return the_long_way();   // the list is too short: C++ makes it longer
 *      while(!m.recorded) {
 *          uint8_t *mark = m.return_address;                   // behind the machine call that entered `callee`
 *          if(mark is not a call's mark) return the_long_way();        // (which stops the program with a message)
 *          jit_call_site *site = siteBlocks[mark.number / 4096] + mark.number % 4096;
 *          frame *f = task->frames + m.place;
 *          f->returnAddress = site->caller;   f->pc = site->pc;
 *          stack_item *spAtCall = calleeFp + callee->fpOffset;
 *          stack_item *callerFp = spAtCall - caller_machine_frame(m).fp_below_sp;
 *          f->sp = (spAtCall - callee->spOffset) - stack;
 *          f->fp = callerFp - stack;
 *          f->native = true;                                   // the caller is machine code
 *          m.recorded = 1;
 *          callee = vm.methods + site->caller;   calleeFp = callerFp;   m = caller_machine_frame(m);
 *      }
 *
 * The long way is jit_rt_fill_frames, the same in C++ (below): it also makes the list longer.
 */
void X64Generator::emit_fill_frames() {
    // (rsi: the caller's machine frame, while one record is written - see callerFrameExtra)
    static const x86::Gp used[] = { x86::rax, x86::rcx, x86::rdx, x86::r8, x86::r9, x86::r10, x86::r11, x86::rsi };
    const int usedCount = (int)(sizeof(used) / sizeof(used[0]));
    const x86::Gp m = x86::r8, callee = x86::r9, calleeFp = x86::r10, r11 = x86::r11;
    Label next = a.newLabel(), done = a.newLabel(), longWay = a.newLabel();

    a.bind(fillFrames);
    for(int i = 0; i < usedCount; i++) a.push(used[i]);
    a.lea(m, x86::qword_ptr(x86::rsp, 8 * usedCount + 8));              // our machine frame: behind the pushes and the return address
    a.mov(callee, (uint64_t)function);
    a.mov(calleeFp, FP);
    a.mov(x86::ecx, x86::dword_ptr(m, FRAME_INDEX));                    // the deepest place is ours: room for all of them?
    a.cmp(rcx, fiber_field(offsetof(fiber, frameSize)));
    a.jae(longWay);

    a.bind(next);
    a.cmp(x86::dword_ptr(m, FRAME_RECORDED), 0);
    a.jne(done);
    a.mov(x86::ecx, x86::dword_ptr(m, FRAME_INDEX));                    // rcx: the place
    // ---- the call site      (rax)
    a.mov(rax, x86::qword_ptr(m, FRAME_RETURN));
    a.cmp(x86::word_ptr(rax), 0x1F0F);                                  // the mark's first two bytes ...
    a.jne(longWay);
    a.cmp(x86::byte_ptr(rax, 2), 0x80);                                 // ... and its third
    a.jne(longWay);
    a.mov(x86::eax, x86::dword_ptr(rax, (int32_t)sizeof(CALL_MARK)));   // the number
    a.mov(x86::edx, x86::eax);
    a.shr(x86::edx, 12);
    a.mov(r11, (uint64_t)siteBlocks);
    a.mov(rdx, x86::qword_ptr(r11, rdx, 3));
    a.and_(x86::eax, (int32_t)(SITE_BLOCK - 1));
    a.shl(rax, 4);
    a.add(rax, rdx);
    // ---- the caller's machine frame      (rsi): behind ours and the return address, and behind what the caller keeps of its own
    a.movsxd(rsi, x86::dword_ptr(rax, offsetof(jit_call_site, callerFrameExtra)));
    a.test(rsi, rsi);
    a.js(longWay);                                                      // (callers that were built in: C++ writes those records)
    a.lea(rsi, x86::qword_ptr(m, rsi, 0, FRAME_OF_CALLER));
    // ---- the record      (rdx)
    a.lea(rdx, x86::qword_ptr(rcx, rcx, 2));                            // * 5
    a.shl(rdx, 3);                                                      // * 8  -> * sizeof(frame)
    a.add(rdx, fiber_field(offsetof(fiber, frames)));
    a.movsxd(rcx, x86::dword_ptr(rax, offsetof(jit_call_site, caller)));        // rcx: the calling function's address
    a.mov(x86::dword_ptr(rdx, offsetof(::frame, returnAddress)), x86::ecx);
    a.mov(r11, x86::qword_ptr(rax, offsetof(jit_call_site, pc)));
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, pc)), r11);
    // sp at the call (rax), the caller's fp (r11)
    a.movsxd(rax, x86::dword_ptr(callee, offsetof(sharp_function, fpOffset)));
    a.shl(rax, 4);
    a.add(rax, calleeFp);
    a.mov(r11, rax);
    a.sub(r11, x86::qword_ptr(rsi, FRAME_FP_BELOW_SP));
    a.movsxd(calleeFp, x86::dword_ptr(callee, offsetof(sharp_function, spOffset)));     // (calleeFp is free: a scratch for a moment)
    a.shl(calleeFp, 4);
    a.sub(rax, calleeFp);
    a.sub(rax, fiber_field(offsetof(fiber, stack)));
    a.sar(rax, 4);                                                      // bytes -> slots
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, sp)), rax);
    a.mov(calleeFp, r11);                                               // the next frame's callee is this caller
    a.sub(r11, fiber_field(offsetof(fiber, stack)));
    a.sar(r11, 4);
    a.mov(x86::qword_ptr(rdx, offsetof(::frame, fp)), r11);
    a.mov(x86::byte_ptr(rdx, offsetof(::frame, native)), 1);
    a.mov(x86::dword_ptr(m, FRAME_RECORDED), 1);
    // ---- one frame up
    a.imul(rcx, rcx, (int32_t)sizeof(sharp_function));
    a.mov(callee, (uint64_t)vm.methods);
    a.add(callee, rcx);
    a.mov(m, rsi);
    a.jmp(next);

    a.bind(done);
    for(int i = usedCount - 1; i >= 0; i--) a.pop(used[i]);
    a.ret();

    // ---- the long way: jit_rt_fill_frames(task, the frame we stopped at, its function, its fp).
    // C++ may change every register it need not keep: the rest of them, and the two decimals an instruction may hold.
    a.bind(longWay);
    a.push(rdi);                                                        // (rsi is saved already) 9 pushes + the return address = 80 bytes
    a.sub(x86::rsp, 32);                                                // rsp is a multiple of 16 at the call
    a.movups(x86::xmmword_ptr(x86::rsp), xmm0);
    a.movups(x86::xmmword_ptr(x86::rsp, 16), xmm1);
    a.mov(rdi, TASK);
    a.mov(rsi, m);
    a.mov(rdx, callee);
    a.mov(rcx, calleeFp);
    call_runtime(reinterpret_cast<void*>(jit_rt_fill_frames));
    a.movups(xmm0, x86::xmmword_ptr(x86::rsp));
    a.movups(xmm1, x86::xmmword_ptr(x86::rsp, 16));
    a.add(x86::rsp, 32);
    a.pop(rdi);
    a.jmp(done);
}

/** rcx = task->frames + rcx   (rcx is an index) */
static void frame_address(x86::Assembler &a) {
    a.lea(rcx, x86::qword_ptr(rcx, rcx, 2));            // * 5
    a.shl(rcx, 3);                                      // * 8  -> * sizeof(frame)
    a.add(rcx, x86::qword_ptr(TASK, offsetof(fiber, frames)));
}

/**
 * CALL address        (see prepare_method() in virtual_machine.cpp)
 *
 *      Int place = (our place in the list of callers) + 1;         // the callee's; ours is in our machine frame
 *      if(!callee->isHighFrequency                                 // not compiled yet
 *              || sp + callee->stackSize > task->growAt            // no room on the stack
 *              || place >= frame_limit()                           // deeper than a fiber may go
 *              || rsp < thread->nativeStackFloor)                  // the thread's machine stack is nearly used up
 *          goto slow_call;                                         // prepare_method(): it grows, or raises
 *      our_machine_frame.fp_below_sp = sp - fp;                    // for our own return, and for a record written later
 *      // (no frame record: task->frames[place] is written when someone asks - [LAZY-RECORD])
 *      // EXCEPT for a callee that is sure to enter the VM's own code (wants_record): its record is read on every
 *      // call, so this call writes it, as every direct call once did -
 *      //      if(!our_machine_frame.recorded) fillFrames();       // ours first, and those above it
 *      //      if(place >= task->frameSize) goto slow_call;        // (in place of the test against frame_limit())
 *      //      frame *f = task->frames + place;
 *      //      f->returnAddress = this function;  f->pc = this CALL;
 *      //      f->sp = (sp - callee->spOffset) - stack;  f->fp = fp - stack;  f->native = true;
 *      //      place |= RECORDED;                                  // the callee's machine frame says so
 *      // (task->calls, callFramePtr, current, rom, pc, fp, sp: not written - [LAZY-STATE])
 *      fp = sp - callee->fpOffset;   sp += callee->frameStackOffset;       // in the registers only
 *      code = callee->jfunc->directEntry(place);                   // sections/entry.cpp; `place` travels in rcx
 *      MARK(this function, this CALL);                             // call_site_mark: runs nothing
 *      if(code != JIT_OK) goto callNotFinished;
 *      sp = fp + callee->fpOffset;   fp = sp - our_machine_frame.fp_below_sp;   sp -= callee->spOffset;   // the short way back
 *      if(thread->signal != 0) goto slow_after_call;
 *
 * Nothing is passed: thread, task, sp, fp, ptr and the VM registers are in the
 * CPU registers both functions agree on. Only rax, rcx and rdx are used as
 * scratch here - rsi and rdi are homes of VM registers. What IS kept, in our
 * machine frame, is how far our fp is below sp: with it we put our own fp
 * back when the callee returns ("the short way back", below).
 */
void X64Generator::direct_call(Int address) {
    sharp_function *callee = vm.methods + address;
    Label afterCall = a.newLabel();
    Label slowCall = request_slow_path(slow_call, pc, afterCall);

    // Compiled yet? (it gets compiled by prepare_method on the slow way.) Not asked when the answer
    // is known now: the function calls itself, or the callee was compiled before this code was
    // written - compiled code is never taken away again.
    const bool calleeIsCompiled = callee == function || (callee->isHighFrequency && callee->jfunc != nullptr
                                                         && callee->jfunc->directEntry != nullptr);
    if(!calleeIsCompiled) {
        a.mov(rax, (uint64_t)callee);
        a.cmp(x86::byte_ptr(rax, offsetof(sharp_function, isHighFrequency)), 0);
        a.je(slowCall);
    }

    // grow_stack_for(callee->stackSize): sp + stackSize must stay below the end
    a.lea(rcx, x86::qword_ptr(SP, (int32_t)((callee->stackSize - 1) * 16)));
    a.cmp(rcx, fiber_field(offsetof(fiber, growAt)));
    a.jae(slowCall);

    // [LAZY-RECORD] does this call write its record itself? Yes when the callee's code can leave register mode, for then
    // the record is read. A callee that is compiled says so itself (leavesRegisterMode); for one that is not yet, and
    // for a call of ourselves (our own answer is not known before our last instruction), its instructions are looked at.
    const bool writesRecord = (calleeIsCompiled && callee != function) ? callee->jfunc->leavesRegisterMode : wants_record(callee, 1);
    if(writesRecord) {
        leavesRegisterMode = true;      // ... and then OUR record is read too (below): our callers write it at their calls
        // our own record first: a written record with an unwritten one above it would end fillFrames' walk too early
        Label mine = a.newLabel();
        a.cmp(x86::dword_ptr(x86::rsp, FRAME_RECORDED), 0);
        a.jne(mine);
        a.call(fillFrames);
        a.bind(mine);
        // if((task->callFramePtr + 1) >= task->frameSize) -> the slow way: it makes the list longer, or raises      (rcx: the callee's place)
        a.mov(x86::ecx, x86::dword_ptr(x86::rsp, FRAME_INDEX));        // (the low half: the place; the high half of rcx is 0)
        a.inc(x86::ecx);
        a.cmp(rcx, fiber_field(offsetof(fiber, frameSize)));
        a.jae(slowCall);
    } else {
        // if(the callee's place in the list >= the most a list may hold) -> the slow way, which raises      (rcx: that place)
        // (the list need not have ROOM here: nothing is written into it. It is made longer when records are.)
        a.mov(x86::ecx, x86::dword_ptr(x86::rsp, FRAME_INDEX));
        a.inc(x86::ecx);
        a.cmp(x86::ecx, frame_limit());
        a.jae(slowCall);
    }

    // if(rsp < thread->nativeStackFloor) -> the slow way, which raises
    // stack_overflow_exception: the call below is a real machine call, and the
    // thread's machine stack is nearly used up (sharp_thread.nativeStackFloor)
    a.cmp(x86::rsp, x86::qword_ptr(THREAD, offsetof(sharp_thread, nativeStackFloor)));
    a.jb(slowCall);

    // our numbers into our frame while fp is still ours: the callee takes over the home registers
    flush_slot_homes();   // [HOMES-OWN]

    // ---- how to get back. Most calls write no record ([LAZY-RECORD]): what it would say is found again when someone
    // asks - the call's mark below, and how far our fp is below sp, which we also need ourselves ("the short way back").
    a.mov(rax, SP);
    a.sub(rax, FP);
    a.mov(machine_frame_slot(FRAME_FP_BELOW_SP), rax);
    if(writesRecord) {
        // ... and this one writes it now      (rdx: the record; rcx stays the callee's place in the list)
        a.lea(rdx, x86::qword_ptr(rcx, rcx, 2));            // * 5
        a.shl(rdx, 3);                                      // * 8  -> * sizeof(frame)
        a.add(rdx, fiber_field(offsetof(fiber, frames)));
        a.mov(x86::dword_ptr(rdx, offsetof(::frame, returnAddress)), (int32_t)function->address);
        a.mov(rax, (uint64_t)(code + pc));
        a.mov(x86::qword_ptr(rdx, offsetof(::frame, pc)), rax);
        a.lea(rax, x86::qword_ptr(SP, (int32_t)(-callee->spOffset * 16)));
        a.sub(rax, fiber_field(offsetof(fiber, stack)));
        a.sar(rax, 4);                                      // bytes -> slots
        a.mov(x86::qword_ptr(rdx, offsetof(::frame, sp)), rax);
        a.mov(rax, FP);
        a.sub(rax, fiber_field(offsetof(fiber, stack)));
        a.sar(rax, 4);
        a.mov(x86::qword_ptr(rdx, offsetof(::frame, fp)), rax);
        a.mov(x86::byte_ptr(rdx, offsetof(::frame, native)), 1);   // the caller is machine code
        a.bts(rcx, 32);                                     // "the record is written" travels with the place (FRAME_RECORDED)
    }

    // ---- the callee's frame: fp and sp, in the registers ([LAZY-STATE]: the fiber is told when someone asks)
    a.lea(FP, x86::qword_ptr(SP, (int32_t)(-callee->fpOffset * 16)));
    if(callee->frameStackOffset != 0)
        a.add(SP, (int32_t)(callee->frameStackOffset * 16));

    // ---- run it      (rcx: its place in the list, which its direct door keeps)
    to_agreed_registers();   // [SIX-HOMES] (our numbers are in our frame already)
    if(callee == function) {
        a.call(directEntry);                            // ourselves: the door is right here
    } else if(calleeIsCompiled) {
        a.mov(rax, (uint64_t)callee->jfunc->directEntry);
        a.call(rax);
    } else {
        a.mov(rax, (uint64_t)callee);
        a.mov(rax, x86::qword_ptr(rax, offsetof(sharp_function, jfunc)));
        a.call(x86::qword_ptr(rax, offsetof(jit_compiled_function, directEntry)));
    }
    returnsHere[(size_t)pc] = a.newLabel();             // (x64_generator.h: where the callee returns to)
    a.bind(returnsHere[(size_t)pc]);
    // [LAZY-RECORD] the mark, right behind the call, whichever it was (not where the record is written: nobody looks for it)
    if(!writesRecord) call_site_mark(code + pc);

    // Anything but JIT_OK: sections/dispatch.cpp sorts it out (the fiber holds the state).
    a.test(x86::eax, x86::eax);
    a.jnz(callNotFinished);
    from_agreed_registers();   // [SIX-HOMES] what the callee left in ebx and cmt (mov: the flags stay)

    // THE SHORT WAY BACK. The callee was entered by this direct call, so its RET only took its
    // frame off the VM's call stack (direct_return); what return_method() would restore, we know
    // without looking anything up:
    //      sp before the call = the CALLEE's fp + callee->fpOffset   (fp still holds the callee's)
    //      fp = that sp - the distance kept in our machine frame     (a distance, not an address:
    //                                                                 the callee may have grown the stack, which moves it)
    //      sp = where the frame record says: (sp before the call) - callee->spOffset
    // In the registers only: task->current / rom / pc / fp / sp are written when this code leaves
    // register mode ([LAZY-STATE]) - for a signal that is pending now, in the slow path below.
    a.lea(SP, x86::qword_ptr(FP, (int32_t)(callee->fpOffset * 16)));
    a.mov(FP, SP);
    a.sub(FP, machine_frame_slot(FRAME_FP_BELOW_SP));
    if(callee->spOffset != 0)
        a.lea(SP, x86::qword_ptr(SP, (int32_t)(-callee->spOffset * 16)));
    load_slot_homes();                                  // [HOMES-OWN] the callee had its own slots in those registers: ours
                                                        // first, before anything could write them back

    a.cmp(thread_signal(), 0);                                 // check_state after a call
    a.jne(request_slow_path(slow_after_call, pc + 1));

    a.bind(afterCall);                                  // the slow way joins here (its homes loaded already)
}

/**
 * INVOKE_DELEGATE address, count   (not static: a call of an overridden function)
 *
 * Which function runs is the receiver's class's affair - the receiver is the object under the
 * arguments. invoke_delegate() searches the class and its bases for it on every call; here each
 * place has a cache of the classes it has met (jit_runtime.h), and a class found in it is called
 * exactly as direct_call calls: the same steps, with the callee's numbers read from its record
 * instead of written into the code, because the callee is only known when the code runs.
 *
 *      class = receiver's class_id(): the first word of its header & OBJECT_CLASS_ID_MASK
 *      for each entry of the cache: if(entry.class == class) { callee = vm.methods + entry.function; goto call; }
 *      -> the slow way (it looks the function up, puts it into the cache, calls it)
 */
void X64Generator::virtual_call(Int argumentCount) {
    uint64_t *cache = jit_new_virtual_call_cache(function, pc);
    Label afterCall = a.newLabel(), found = a.newLabel();
    Label slowCall = request_slow_path(slow_virtual_call, pc, afterCall);
    slowPaths.back().data = cache;

    // ---- which function
    a.mov(rax, stack_object(-argumentCount));           // the receiver
    a.test(rax, rax);
    a.jz(slowCall);                                     // null: the runtime raises
    a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
    a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);
    a.mov(rax, (uint64_t)cache);
    for(int i = 0; i < VIRTUAL_CALL_CACHE_ENTRIES; i++) {
        a.mov(rdx, x86::qword_ptr(rax, i * 8));
        a.cmp(x86::edx, x86::ecx);                      // the low half: the class
        a.je(found);
    }
    a.jmp(slowCall);
    a.bind(found);
    a.shr(rdx, 32);                                     // the high half: the function's address
    a.imul(rdx, rdx, (int32_t)sizeof(sharp_function));
    a.mov(rax, (uint64_t)vm.methods);
    a.add(rax, rdx);                                    // rax = the callee

    call_function_in_rax(2, slowCall, afterCall);       // (invoke_delegate is two words)
}

/**
 * CALLD count      (a call of a function value: a lambda, a function passed along)
 *
 *      stack:   [ function value ][ argument 1 ] ... [ argument n ]   <- sp
 *
 * call_function_value() (memory/function_value.cpp), written out: the arguments move down over
 * the function value, what it captured - if anything - becomes one more argument, and the
 * function whose address it holds is called like any other.
 */
void X64Generator::function_value_call(Int argumentCount) {
    Label afterCall = a.newLabel(), noCapture = a.newLabel(), ready = a.newLabel();
    Label raise = request_slow_path(slow_function_value_call, pc, afterCall);
    Label slowCall = request_slow_path(slow_found_call, pc, afterCall);
    const int32_t valueSlot = (int32_t)(-argumentCount * 16);       // from sp: where the function value sits

    // ---- the function value's two parts: rax = the address, rcx = what it captured
    a.mov(rax, x86::qword_ptr(SP, valueSlot + 8));
    a.test(rax, rax);
    a.jz(raise);                                        // null
    a.mov(rcx, x86::qword_ptr(rax, (int32_t)(OBJECT_FIELDS_OFFSET + function_value_captured_offset())));
    a.mov(rax, x86::qword_ptr(rax, (int32_t)(OBJECT_FIELDS_OFFSET + function_value_address_offset())));
    a.test(rax, rax);
    a.jle(raise);                                       // no function has address 0 or less ...
    a.cmp(rax, (int32_t)vm.mf.methods);
    a.jge(raise);                                       // ... or one past the last

    // ---- the arguments close the gap the function value leaves (a slot is a number and an object)
    for(Int i = 0; i < argumentCount; i++) {
        a.mov(rdx, x86::qword_ptr(SP, valueSlot + (int32_t)((i + 1) * 16)));
        a.mov(x86::qword_ptr(SP, valueSlot + (int32_t)(i * 16)), rdx);
        a.mov(rdx, x86::qword_ptr(SP, valueSlot + (int32_t)((i + 1) * 16) + 8));
        a.mov(x86::qword_ptr(SP, valueSlot + (int32_t)(i * 16) + 8), rdx);
    }
    // the top slot is free now: what was captured goes there (the hidden last parameter), or the slot goes
    a.test(rcx, rcx);
    a.jz(noCapture);
    a.mov(stack_object(), rcx);
    a.jmp(ready);
    a.bind(noCapture);
    a.mov(stack_object(), 0);
    a.sub(SP, 16);
    a.bind(ready);

    a.imul(rax, rax, (int32_t)sizeof(sharp_function));
    a.mov(rdx, (uint64_t)vm.methods);
    a.add(rax, rdx);                                    // rax = the callee

    call_function_in_rax(1, slowCall, afterCall);
}

/**
 * Call the function whose record rax points at - one found while the code ran (virtual_call,
 * function_value_call). The steps of direct_call, with the callee's numbers read from its record
 * instead of written into the code. `instructionWords`: how long the calling instruction is (the
 * VM keeps the pc of its last word in the frame, and continues after it).
 */
void X64Generator::call_function_in_rax(Int instructionWords, const Label &slowCall, const Label &afterCall) {
    a.mov(machine_frame_slot(FRAME_CALLEE), rax);

    // ---- may it be called directly? (the tests of direct_call)
    a.cmp(x86::byte_ptr(rax, offsetof(sharp_function, isHighFrequency)), 0);
    a.je(slowCall);
    a.movsxd(rcx, x86::dword_ptr(rax, offsetof(sharp_function, stackSize)));
    a.shl(rcx, 4);
    a.lea(rcx, x86::qword_ptr(SP, rcx, 0, -16));
    a.cmp(rcx, fiber_field(offsetof(fiber, growAt)));
    a.jae(slowCall);
    // [LAZY-RECORD] Which function this calls is not known when the code is written, so neither is whether its record
    // will be read: this call WRITES the record, as every direct call once did (direct_call's "writesRecord" way) -
    // our own first, if it is not written (fillFrames keeps every register: rax is still the callee).
    leavesRegisterMode = true;
    {
        Label mine = a.newLabel();
        a.cmp(x86::dword_ptr(x86::rsp, FRAME_RECORDED), 0);
        a.jne(mine);
        a.call(fillFrames);
        a.bind(mine);
    }
    a.mov(x86::ecx, x86::dword_ptr(x86::rsp, FRAME_INDEX));            // [LAZY-STATE] (as in direct_call: the place in the list from our frame)
    a.inc(x86::ecx);
    a.cmp(rcx, fiber_field(offsetof(fiber, frameSize)));
    a.jae(slowCall);
    a.cmp(x86::rsp, x86::qword_ptr(THREAD, offsetof(sharp_thread, nativeStackFloor)));
    a.jb(slowCall);

    flush_slot_homes();                                 // [HOMES-OWN] (as in direct_call: while fp is ours)

    // ---- record how to get back (prepare_method's frame)
    a.mov(rdx, SP);
    a.sub(rdx, FP);
    a.mov(machine_frame_slot(FRAME_FP_BELOW_SP), rdx);
    frame_address(a);
    a.mov(x86::dword_ptr(rcx, offsetof(::frame, returnAddress)), (int32_t)function->address);
    a.mov(rdx, (uint64_t)(code + pc + instructionWords - 1));
    a.mov(x86::qword_ptr(rcx, offsetof(::frame, pc)), rdx);
    a.movsxd(rdx, x86::dword_ptr(rax, offsetof(sharp_function, spOffset)));
    a.shl(rdx, 4);
    a.neg(rdx);
    a.add(rdx, SP);                                     // sp - callee->spOffset
    a.sub(rdx, fiber_field(offsetof(fiber, stack)));
    a.sar(rdx, 4);                                      // bytes -> slots
    a.mov(x86::qword_ptr(rcx, offsetof(::frame, sp)), rdx);
    a.mov(rdx, FP);
    a.sub(rdx, fiber_field(offsetof(fiber, stack)));
    a.sar(rdx, 4);
    a.mov(x86::qword_ptr(rcx, offsetof(::frame, fp)), rdx);
    a.mov(x86::byte_ptr(rcx, offsetof(::frame, native)), 1);

    // ---- the callee's frame (in the registers only, as in direct_call)
    a.movsxd(rdx, x86::dword_ptr(rax, offsetof(sharp_function, fpOffset)));
    a.shl(rdx, 4);
    a.mov(FP, SP);
    a.sub(FP, rdx);                                     // fp = sp - callee->fpOffset
    a.movsxd(rdx, x86::dword_ptr(rax, offsetof(sharp_function, frameStackOffset)));
    a.shl(rdx, 4);
    a.add(SP, rdx);

    // ---- run it      (rcx: its place in the list, which its direct door keeps)
    to_agreed_registers();   // [SIX-HOMES]
    a.mov(x86::ecx, x86::dword_ptr(x86::rsp, FRAME_INDEX));
    a.inc(x86::ecx);
    a.bts(rcx, 32);                                     // [LAZY-RECORD] "the record is written" travels with the place
    a.mov(rax, x86::qword_ptr(rax, offsetof(sharp_function, jfunc)));
    a.call(x86::qword_ptr(rax, offsetof(jit_compiled_function, directEntry)));
    returnsHere[(size_t)pc] = a.newLabel();             // (x64_generator.h: where the callee returns to)
    a.bind(returnsHere[(size_t)pc]);
    a.test(x86::eax, x86::eax);
    a.jnz(callNotFinished);
    from_agreed_registers();   // [SIX-HOMES]

    // ---- the short way back (as in direct_call; the callee's numbers come from its record)
    a.mov(rax, machine_frame_slot(FRAME_CALLEE));
    a.movsxd(rdx, x86::dword_ptr(rax, offsetof(sharp_function, fpOffset)));
    a.shl(rdx, 4);
    a.lea(SP, x86::qword_ptr(FP, rdx));                 // sp before the call
    a.mov(FP, SP);
    a.sub(FP, machine_frame_slot(FRAME_FP_BELOW_SP));
    a.movsxd(rdx, x86::dword_ptr(rax, offsetof(sharp_function, spOffset)));
    a.shl(rdx, 4);
    a.sub(SP, rdx);
    load_slot_homes();                                  // [HOMES-OWN] (as in direct_call: before the signal check)

    a.cmp(thread_signal(), 0);                                 // check_state after a call
    a.jne(request_slow_path(slow_after_call, pc + instructionWords));

    a.bind(afterCall);
}

/**
 * RET (without an exception)      (see return_method() and jit_rt_leave())
 *
 * The result is in slot 0, and that is all a RET does:
 *
 *      return JIT_OK;
 *
 * The caller does return_method() for itself: compiled code knows where it was
 * and how deep without looking anything up ("the short way back" in direct_call;
 * [LAZY-STATE]), and when C++ called, the C++ door reads the frame record
 * (return_to_cpp below). So a RET does not have to know who called.
 *
 * The VM registers stay in their homes: a result in ebx is simply still in rsi
 * when the caller continues.
 */
void X64Generator::direct_return() {
    // the caller reads the result from slot 0 in memory; nothing else of this frame is read again
    flush_slot_home(0);   // [HOMES-OWN]
    to_agreed_registers();   // [SIX-HOMES]

    a.xor_(x86::eax, x86::eax);                         // JIT_OK
    a.jmp(epilogue);
}

/**
 * In the C++ door (sections/entry.cpp), after the body came back with JIT_OK: its RET did nothing
 * but return (direct_return). C++ expects everything return_method() does, so it is done here,
 * once per entry from C++ and not once per RET. `place` is the call's place in the list of
 * callers, which the door kept at [rsp] when it entered the body (the fiber's own copy is behind:
 * [LAZY-STATE]):
 *
 *      task->ptr = ptr;
 *      if(place == -1)  -> the fiber's first function is over: return_method() itself marks the
 *                          fiber finished (jit_rt_leave), told what ran
 *      task->callFramePtr = place - 1;   task->calls = place + 1;
 *      frame *f = task->frames + place;
 *      task->current = vm.methods + f->returnAddress;   task->rom = its bytecode;
 *      task->pc = f->pc + 1;                            // after the CALL
 *      task->sp = stack + f->sp;   task->fp = stack + f->fp;
 *
 * Register mode on entry (the body's rule); the VM registers are written to the array either way.
 * It ends where the C++ door goes on: the return code in eax, the register array written.
 */
void X64Generator::return_to_cpp() {
    Label lastFrame = a.newLabel(), notFinished = a.newLabel(), done = a.newLabel();

    a.test(x86::eax, x86::eax);
    a.jnz(notFinished);
    a.mov(fiber_field(offsetof(fiber, ptr)), PTR);             // the object pointer survives a return
    a.mov(rcx, x86::qword_ptr(x86::rsp));
    a.cmp(rcx, -1);
    a.je(lastFrame);

    a.lea(rax, x86::qword_ptr(rcx, -1));
    a.mov(fiber_field(offsetof(fiber, callFramePtr)), rax);
    a.add(rax, 2);
    a.mov(fiber_field(offsetof(fiber, calls)), rax);
    frame_address(a);

    a.movsxd(rax, x86::dword_ptr(rcx, offsetof(::frame, returnAddress)));
    a.imul(rax, rax, (int32_t)sizeof(sharp_function));
    a.mov(rdx, (uint64_t)vm.methods);
    a.add(rax, rdx);
    a.mov(fiber_field(offsetof(fiber, current)), rax);
    a.mov(rdx, x86::qword_ptr(rax, offsetof(sharp_function, bytecode)));
    a.mov(fiber_field(offsetof(fiber, rom)), rdx);

    a.mov(rdx, x86::qword_ptr(rcx, offsetof(::frame, pc)));
    a.add(rdx, (int32_t)sizeof(opcode_instr));
    a.mov(fiber_field(offsetof(fiber, pc)), rdx);

    a.mov(rdx, fiber_field(offsetof(fiber, stack)));
    a.mov(rax, x86::qword_ptr(rcx, offsetof(::frame, sp)));
    a.shl(rax, 4);                                      // slots -> bytes
    a.add(rax, rdx);
    a.mov(fiber_field(offsetof(fiber, sp)), rax);
    a.mov(rax, x86::qword_ptr(rcx, offsetof(::frame, fp)));
    a.shl(rax, 4);
    a.add(rax, rdx);
    a.mov(fiber_field(offsetof(fiber, fp)), rax);
    a.xor_(x86::eax, x86::eax);                         // JIT_OK

    a.bind(notFinished);
    save_vm_registers();                                // C++ reads the register array (eax is not a home)
    a.jmp(done);

    // the fiber's first function returned: return_method() marks the fiber finished. The fiber is
    // told what ran first (sp and fp are still the function's; it is one call deep).
    a.bind(lastFrame);
    a.mov(fiber_field(offsetof(fiber, callFramePtr)), -1);
    a.mov(fiber_field(offsetof(fiber, calls)), 1);
    save_vm_registers();
    save_frame_state(false);
    a.mov(rdi, THREAD);
    a.mov(x86::esi, JIT_OK);
    call_runtime(reinterpret_cast<void*>(jit_rt_leave));

    a.bind(done);
}

// ---- for the optimizing compiler: what direct_call decides, said for a call it makes itself ----

int32_t jit_frame_limit() { return frame_limit(); }

/** does a direct call of `callee` by `caller` write its record at once? (direct_call: yes when the record will be read) */
bool jit_call_writes_record(const sharp_function *caller, const sharp_function *callee) {
    const bool calleeIsCompiled = callee != caller && callee->isHighFrequency && callee->jfunc != nullptr
                                  && callee->jfunc->directEntry != nullptr;
    return calleeIsCompiled ? callee->jfunc->leavesRegisterMode : wants_record(callee, 1);
}

/** something this code relies on is not so: say what, and stop - going on would run on a wrong list of callers */
static void fill_frames_failed(const char *what, uintptr_t value) {
    fprintf(stderr, "sharp: the list of callers could not be written (%s: %llx). Please report this.\n",
            what, (unsigned long long) value);
    fflush(stderr);
    abort();
}

/**
 * [LAZY-RECORD] The long way of fillFrames (emit_fill_frames, above): the same walk in C++, for
 * what machine code does not do - making the list longer, and saying what is wrong when a machine
 * frame is not what is expected. `machineFrame` is the machine frame to start at, `callee` the
 * function that runs in it and `calleeFp` that function's fp.
 *
 * It goes from that frame towards the callers and stops at the first frame whose record is
 * written - the function C++ entered at the latest, since prepare_method wrote that one. Each
 * record is what the direct call itself used to write (direct_call):
 *
 *      f->returnAddress = the calling function;   f->pc = the calling instruction;      // the call's mark
 *      f->sp = (sp at the call - callee->spOffset) - stack;                             // sp at the call = the callee's fp + callee->fpOffset
 *      f->fp = the caller's fp - stack;                                                 // = sp at the call - the caller's FRAME_FP_BELOW_SP
 *      f->native = true;                                                                // the caller is machine code
 *
 * The collector cannot run in here, and nothing is thrown: a list that cannot be made long enough
 * or a machine frame that is not what is expected stops the program with a message.
 */
void jit_rt_fill_frames(fiber *task, uintptr_t *machineFrame, sharp_function *callee, stack_item *calleeFp) {
    const size_t placeSlot = FRAME_INDEX / 8, belowSlot = FRAME_FP_BELOW_SP / 8;
    const size_t returnSlot = FRAME_RETURN / 8, callerSlot = FRAME_OF_CALLER / 8;
    const uintptr_t RECORDED = (uintptr_t) 1 << 32;

    // the deepest place is the first one: room for all of them
    const Int deepest = (int32_t) machineFrame[placeSlot];
    while(deepest >= (Int) task->frameSize) {
        const uInt before = task->frameSize;
        task->growFrame();
        if(task->frameSize == before) fill_frames_failed("the list is as long as it may be, the place is", (uintptr_t) deepest);
    }

    for(uintptr_t *frameOf = machineFrame, *callerFrame = nullptr; (frameOf[placeSlot] >> 32) == 0; frameOf = callerFrame) {
        const Int place = (int32_t) frameOf[placeSlot];
        if(place < 0 || place >= (Int) task->frameSize) fill_frames_failed("a place outside the list", (uintptr_t) place);

        // which call: the mark at the address the callee returns to
        const uint8_t *mark = (const uint8_t*) frameOf[returnSlot];
        if(mark[0] != CALL_MARK[0] || mark[1] != CALL_MARK[1] || mark[2] != CALL_MARK[2])
            fill_frames_failed("no call mark at the return address", (uintptr_t) mark);
        uint32_t number;
        memcpy(&number, mark + sizeof(CALL_MARK), sizeof(number));
        if(number >= siteCount.load(std::memory_order_acquire)) fill_frames_failed("an unknown call site", number);
        const jit_call_site &site = siteBlocks[number / SITE_BLOCK].load(std::memory_order_acquire)[number % SITE_BLOCK];

        // the caller's machine frame: behind ours and the return address, and behind what the caller keeps of its own
        callerFrame = (uintptr_t*) ((char*) (frameOf + callerSlot) + (site.callerFrameExtra & ~HAS_BUILT_IN_CALLERS));
        // where the caller's frame is: from the callee's, by distances (the stack may have moved since the call)
        stack_item *spAtCall = calleeFp + callee->fpOffset;
        stack_item *callerFp = (stack_item*) ((char*) spAtCall - (intptr_t) callerFrame[belowSlot]);

        ::frame *f = task->frames + place;
        f->returnAddress = site.caller;
        f->pc = site.pc;
        f->sp = (spAtCall - callee->spOffset) - task->stack;
        f->fp = callerFp - task->stack;
        f->native = true;
        frameOf[placeSlot] |= RECORDED;

        callee = vm.methods + site.caller;
        calleeFp = callerFp;

        // The caller was built into another function (the optimizing compiler's code): the calls between them were
        // never made, and their records are written now. The machine frame we go on to is the outermost function's.
        if(site.callerFrameExtra < 0) {
            const built_in_callers *builtIn = builtInCallersOf(number);
            if(builtIn == nullptr || builtIn->callers.empty()) fill_frames_failed("a call site without its built-in callers", number);
            stack_item *outerFp = callerFp - builtIn->callerFirstSlot;
            for(const jit_built_in_caller &one : builtIn->callers) {
                ::frame *record = task->frames + (place - one.below);
                record->returnAddress = one.function;
                record->pc = one.pc;
                record->fp = (outerFp - task->stack) + one.fpSlot;
                record->sp = (outerFp - task->stack) + one.spSlot;
                record->native = true;
            }
            callee = vm.methods + builtIn->callers.front().function;
            calleeFp = outerFp;
        }
    }
}

} // namespace x64jit
