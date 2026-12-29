//
// Entry: how a compiled function is entered. There are three doors.
//
//      THE C++ DOOR  (jit_compiled_function::compiledCode)
//          int function(sharp_thread *thread, jit_compiled_function *fun, vm_cell *registers)
//      What the VM calls: prepare_method(), jit_enter_loop(), invoke_next_frame().
//      It is a small wrapper around the body:
//
//          save the six CPU registers we reserve (C++ expects them back)
//          thread, task, regs, fp, sp, ptr -> their CPU registers
//          if(task->rebuilding) run the frames above us first      (a fiber is being continued)
//          if(task->pc == task->rom and no signal is pending)
//                                      VM registers -> their homes; call the direct door
//          else                        call the resume door        (continue in the middle)
//          the body's RET only took its frame off: the rest of return_method()   (return_to_cpp)
//          homes -> the VM register array                          (C++ reads the array)
//          restore, return what the body returned
//
//      THE DIRECT DOOR  (jit_compiled_function::directEntry)
//      What other compiled code calls (opcode/direct_calls.cpp). No arguments
//      and nothing to load: thread, task, fp, sp, ptr and the VM registers are
//      already in the CPU registers every compiled function agrees on. It is
//      the first instruction of the function, after the machine frame is made
//      and the parameters' homes are loaded.
//
//      THE RESUME DOOR
//      "Continue at task->pc": after a context switch, at an exception handler,
//      at the top of a hot loop taken over from the interpreter. Memory mode;
//      leads to the resume check (sections/dispatch.cpp).
//
// The body returns in REGISTER MODE with the return code in eax, to whichever
// door it was entered through (sections/exits.cpp).
//

#include "../x64_generator.h"

using namespace asmjit;

namespace x64jit {

void X64Generator::emit_entry() {
    Label notRebuilding = a.newLabel(), inTheMiddle = a.newLabel();
    Label bodyReturned = a.newLabel(), wrapperExit = a.newLabel();

    // ---------------------------------------------------------------- the C++ door
    a.push(x86::rbp);
    a.push(x86::rbx);
    a.push(x86::r12);
    a.push(x86::r13);
    a.push(x86::r14);
    a.push(x86::r15);
#ifdef _WIN32
    // On Windows C++ expects rsi and rdi back too (they are homes of VM registers here).
    // Two more pushes: 16 bytes, so the sum below still comes out right.
    a.push(x86::rsi);
    a.push(x86::rdi);
#endif
    // 6 pushes + the return address = 56 bytes; 8 more make rsp a multiple of 16
    // (those 8 bytes hold the call's place in the list of callers while the body runs: [LAZY-STATE])
#ifdef _WIN32
    // ... and xmm6 .. xmm11, which belong to the caller on Windows and are the decimal homes of the body ([TEN-DECIMALS]):
    // 6 x 16 bytes above the 8-byte slot, which stays at [rsp] (return_to_cpp reads it there). 8 + 96 keeps rsp a multiple of 16.
    a.sub(x86::rsp, 8 + 16 * WINDOWS_SAVED_XMM);
    for(int i = 0; i < WINDOWS_SAVED_XMM; i++) a.movups(x86::xmmword_ptr(x86::rsp, 8 + 16 * i), x86::xmm(6 + i));
#else
    a.sub(x86::rsp, 8);
#endif

#ifdef _WIN32
    a.mov(THREAD, rcx);                 // Windows hands over (thread, fun, registers) in rcx, rdx, r8
    a.mov(REGS, x86::r8);
#else
    a.mov(THREAD, rdi);                 // System V: rdi, rsi, rdx
    a.mov(REGS, rdx);
#endif
    a.mov(TASK, x86::qword_ptr(THREAD, offsetof(sharp_thread, task)));

    // if(task->rebuilding) { run the frames above this one; then see what happened }
    a.cmp(x86::byte_ptr(TASK, offsetof(fiber, rebuilding)), 0);
    a.je(notRebuilding);
    a.mov(rdi, (uint64_t)record);
    call_runtime(reinterpret_cast<void*>(jit_rt_rebuild_above));
    // The frames above us have run. If the function on top is still not us,
    // they did not finish (another switch): unwind again, nothing was loaded.
    a.mov(rax, fiber_field(offsetof(fiber, current)));
    a.mov(rcx, (uint64_t)function);
    a.cmp(rax, rcx);
    a.mov(x86::eax, JIT_CONTEXT_SWITCH);
    a.jne(wrapperExit);
    load_stack_registers();
    a.mov(rax, fiber_field(offsetof(fiber, callFramePtr)));
    a.mov(x86::qword_ptr(x86::rsp), rax);               // (kept for return_to_cpp: the fiber's own copy goes stale)
    a.call(resumeEntry);
    a.jmp(bodyReturned);

    a.bind(notRebuilding);
    load_stack_registers();
    a.mov(rax, fiber_field(offsetof(fiber, pc)));
    a.cmp(rax, fiber_field(offsetof(fiber, rom)));
    a.jne(inTheMiddle);
    // pc at the first instruction is not always a fresh call: a function whose
    // first instruction is a CALL is continued THERE when the callee threw
    // (the pc stays on the call so the try block can be found). With a signal
    // pending take the resume door, which looks at it before anything runs;
    // the direct door would run the CALL a second time.
    a.cmp(thread_signal(), 0);
    a.jne(inTheMiddle);
    load_vm_registers();                              // -> register mode
    a.mov(rax, fiber_field(offsetof(fiber, callFramePtr)));
    a.mov(x86::qword_ptr(x86::rsp), rax);
    a.call(doorEntry);
    a.jmp(bodyReturned);

    a.bind(inTheMiddle);                    // e.g. a hot loop taken over from the interpreter
    a.mov(rax, fiber_field(offsetof(fiber, callFramePtr)));
    a.mov(x86::qword_ptr(x86::rsp), rax);
    a.call(resumeEntry);

    a.bind(bodyReturned);
#ifdef SHARP_JIT_DIRECT_CALLS
    return_to_cpp();                                    // a RET only took the frame off: the rest, and the register array
#else
    save_vm_registers();                                // C++ reads the register array (eax is not a home)
#endif

    a.bind(wrapperExit);
#ifdef _WIN32
    for(int i = 0; i < WINDOWS_SAVED_XMM; i++) a.movups(x86::xmm(6 + i), x86::xmmword_ptr(x86::rsp, 8 + 16 * i));
    a.add(x86::rsp, 8 + 16 * WINDOWS_SAVED_XMM);
    a.pop(x86::rdi);
    a.pop(x86::rsi);
#else
    a.add(x86::rsp, 8);
#endif
    a.pop(x86::r15);
    a.pop(x86::r14);
    a.pop(x86::r13);
    a.pop(x86::r12);
    a.pop(x86::rbx);
    a.pop(x86::rbp);
    a.ret();

    // ---------------------------------------------------------------- the resume door
    a.bind(resumeEntry);
    a.sub(x86::rsp, FRAME_SIZE);
    a.mov(rax, fiber_field(offsetof(fiber, callFramePtr)));        // [LAZY-STATE] C++ is the caller: the fiber is right
    a.mov(machine_frame_slot(FRAME_INDEX), rax);
    a.mov(x86::dword_ptr(x86::rsp, FRAME_RECORDED), 1);            // [LAZY-RECORD] ... and so is the record of our caller
    a.jmp(resumeCheck);

    // ---------------------------------------------------------------- the direct door, for the C++ door above
    a.bind(doorEntry);
    enter_optimized_code_if_any(offsetof(jit_compiled_function, optimizedDoorEntry));
    a.sub(x86::rsp, FRAME_SIZE);
    a.mov(rax, fiber_field(offsetof(fiber, callFramePtr)));
    a.mov(machine_frame_slot(FRAME_INDEX), rax);
    a.mov(x86::dword_ptr(x86::rsp, FRAME_RECORDED), 1);            // [LAZY-RECORD] C++ called: prepare_method wrote the record
    load_slot_homes();                  // every home: pc 0 can be the top of a loop the interpreter hands over
    a.jmp(labels[0]);

    // ---------------------------------------------------------------- the direct door
    // (must stay last: the first instruction of the function follows)
    a.bind(directEntry);
    enter_optimized_code_if_any(offsetof(jit_compiled_function, optimizedEntry));
    a.sub(x86::rsp, FRAME_SIZE);
    a.mov(machine_frame_slot(FRAME_INDEX), rcx);       // [LAZY-STATE] the caller says how deep this call is - and with its
                                                        // high half: 1 when the caller wrote the record of this call, 0 when
                                                        // it is still to be written ([LAZY-RECORD], direct_call)
    from_agreed_registers();            // [SIX-HOMES] the caller's ebx and cmt, before rsi and rdi become our numbers
    load_parameter_homes();             // (a direct call arrives with the caller's slots in these registers)
}

/**
 * The first thing a door does: once the optimizing compiler has compiled this function too (jit/optimizing), the call
 * goes on in that code - with everything as this door found it, the machine frame not made yet.
 *
 *      void *optimized = record-><entryField>;         // optimizedEntry / optimizedDoorEntry: null until there is some
 *      if(optimized != nullptr && rsp >= thread->optimizedStackFloor) goto *optimized;
 *
 * So no caller has to be told: whoever calls this function, by whatever address it kept, arrives here. rax is free at
 * both doors (the caller's `call rax`; the C++ door's copy of the place, which the door reads again).
 *
 * DEEP IN A RECURSION THE CALL STAYS HERE. Optimized code's machine frame is several times this code's 32 bytes, so
 * only the first part of the thread's machine stack is for it (sharp_thread.h, optimizedStackFloor). Further down
 * every level runs this code, at 32 bytes each: a recursion gets nearly as deep as it did before there was any
 * optimized code - with it everywhere, 20,000 levels used the stack up.
 */
void X64Generator::enter_optimized_code_if_any(size_t entryField) {
    Label stay = a.newLabel();
    a.mov(rax, (uint64_t)record + entryField);
    a.mov(rax, x86::qword_ptr(rax));
    a.test(rax, rax);
    a.jz(stay);
    a.cmp(x86::rsp, x86::qword_ptr(THREAD, offsetof(sharp_thread, optimizedStackFloor)));
    a.jae(toOptimized);
    a.bind(stay);
}

} // namespace x64jit
