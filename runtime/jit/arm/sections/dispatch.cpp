//
// The resume check and the dispatch: "continue at task->pc" (jit/x64/sections/dispatch.cpp).
//
//      resume check:   if(thread->signal) look at it first    (the interpreter's state_check:)
//                      PA = task->pc - task->rom               (in instructions)
//      dispatch:       goto jumpTable[PA]
//
#include "../arm_generator.h"

namespace armjit {

void ArmGenerator::emit_dispatch() {
    // ---- a direct call came back with something other than JIT_OK (opcode/direct_calls.cpp)
    //      if(task->current != this function) return JIT_CONTEXT_SWITCH;   // the callee is still on the stack
    //      it is gone (an exception): look at the signal
    m.bind(callNotFinished);
    m.p_load(PA, TASK, (int32_t) offsetof(fiber, current));
    m.p_constant(PB, (uintptr_t) function);
    m.p_jump_if(PA, PB, P_NE, exitSwitch);
    load_stack_registers();

    // ---- the resume check
    m.bind(resumeCheck);
    {
        int quiet = m.label();
        m.p_load_32(PC, THREAD, (int32_t) offsetof(sharp_thread, signal));
        m.p_jump_if_zero(PC, quiet);
        save_stack_registers();
        m.call(reinterpret_cast<void*>(jit_rt_safepoint), { Arg::pointer(THREAD) });
        m.result_to_pointer(PA);
        m.p_jump_if_equals(PA, jit_exception, exception);
        m.p_jump_if_equals(PA, jit_switch, exitSwitch);
        m.p_jump_if_equals(PA, jit_kill, exitKill);
        load_stack_registers();
        m.bind(quiet);
        m.p_load(PA, TASK, (int32_t) offsetof(fiber, pc));
        m.p_load(PB, TASK, (int32_t) offsetof(fiber, rom));
        m.p_subtract(PA, PA, PB);
        m.p_shift_right(PA, 2);                 // bytes -> instruction index
    }

    // ---- dispatch: goto the instruction whose pc is in PA
    m.bind(dispatch);
    m.p_constant(PB, (uintptr_t) count);
    m.p_jump_if(PA, PB, P_HIGHER_OR_SAME, decline);     // unsigned: a negative pc is out of range too
    m.p_constant(PB, (uintptr_t) record);
    m.p_load(PB, PB, (int32_t) offsetof(jit_compiled_function, jumpTable));
    m.jump_through_table(PB, PA);

    // ---- THE OPTIMIZED CODE OF THIS FUNCTION FALLS BACK (jit/optimizing: jit_compiled_function::fallBackEntry)
    // It ran in our place and cannot go on. It has written the fiber's stack and the register array as this code
    // has them in memory, left a body's frame as this code makes it, fp, sp and ptr are in their registers, and
    // PA = the instruction to go on at. What is left is what a direct call that came back with a signal pending
    // does (slow_resume, sections/slow_paths.cpp) - with the instruction known only now:
    //      every copy the machine keeps in a CPU register is read again
    //      task->sp, ptr, fp, current, rom = ours;  task->pc = the instruction;  how deep, and the callers' records
    //      -> the resume check: the signal is looked at, then the instruction at task->pc runs
    m.bind(fallBackEntry);
    m.optimized_code_fell_back();
    save_stack_registers();
    m.p_store(FP, TASK, (int32_t) offsetof(fiber, fp));
    m.p_constant(PB, (uintptr_t) function);
    m.p_store(PB, TASK, (int32_t) offsetof(fiber, current));
    m.p_constant(PB, (uintptr_t) code);
    m.p_store(PB, TASK, (int32_t) offsetof(fiber, rom));
    m.p_add_scaled(PB, PB, PA, 2);          // (an instruction is 4 bytes)
    m.p_store(PB, TASK, (int32_t) offsetof(fiber, pc));
    m.fiber_state_wanted();
    m.jump(resumeCheck);
}

} // namespace armjit
