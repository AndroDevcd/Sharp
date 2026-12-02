//
// THE ONE HEADER OF THE DEBUGGER THAT THE VM INCLUDES.
//
// sdb, the Sharp debugger, is the VM itself with this folder compiled in: the
// same interpreter, the same threads, the same collector - so there is never a
// second VM to keep in step. Build the VM with -DSHARP_DEBUGGER_ (and the files
// of debugger) and the hooks below call into the debugger; build it without
// and every hook is empty: the plain `sharp` holds no debugger code and pays
// nothing for it.
//
// RULES FOR A HOOK
//   - the VM names a place ("before an instruction"), never a debugger feature;
//     what happens there is decided in debugger/control
//   - a hook is one line where it is used: no #ifdef in the VM's own files
//   - what a hook hands over is the VM's own structures, read where they are
//
// THE HOOKS
//   SDB_BEFORE_INSTRUCTION(thread, task)
//       in the interpreter's DISPATCH (core/opcode/opcode_macros.h): the
//       instruction at task->pc is about to run on `thread`. Costs one test of
//       `sdb_attention` when the debugger has nothing to watch for.
//
//   SDB_SCHEDULER_TIME(real)
//       in the scheduler's clock (multitasking/scheduler/scheduler.cpp,
//       sched_now_micros): gives the time the scheduler goes by. The plain VM
//       gives `real` back. The debugger leaves out the time the program was
//       held, so that a `delay(1000)` with 400 ms to go still has 400 ms to go
//       after a person looked around for a minute, and no time slice runs out
//       while nothing runs.
//
//   SDB_KEEPS_FIBER(thread)
//       in the scheduler's monitor, where a thread that used up its time slice
//       is asked to switch to another fiber: true when the thread must keep the
//       fiber it runs (it is being stepped). The plain VM: always false.
//
//   SDB_BEFORE_PROGRAM_END(thread)
//       at the top of the VM's shutdown() (vm_initializer.cpp): `thread` is
//       about to end the program - main returned, or exit() was called - and
//       will stop every other thread and wait for each to be gone. While the
//       program is stopped that waits too, like everything else; and from then
//       on no thread stops for the debugger any more, so that every thread can
//       be ended. (Without it: a thread held at a breakpoint is never gone, and
//       the thread ending the program waits for it for ever.)
//   SDB_FUNCTION_ENTERED(task)
//       in prepare_method (virtual_machine.cpp), when the fiber's frame for the
//       called function is set up: task->current is the function, task->pc its
//       first instruction, and - when it has a caller - the call frame on top
//       holds the caller and the pc of its call.
//
//   SDB_FUNCTION_LEAVING(task)
//       at the top of return_method (virtual_machine.cpp): task->current is
//       about to be left - by its return instruction at task->pc, or by an
//       exception nothing in it catches (task->exceptionObject is set then).
//
//   SDB_BEFORE_JUMP(task, to)
//       in the interpreter, wherever the instruction at task->pc sends the
//       fiber on at `to` instead of at the instruction after it: a jump that is
//       taken, an exception going to its handler (catch_exception).
//
//   SDB_FIBER_ON_THREAD(fib) / SDB_FIBER_OFF_THREAD(fib)
//       in the scheduler (attach / detach_current in scheduler.cpp, with its
//       lock held): a thread takes the fiber up to run it / stops running it -
//       it waits, it gave way, it has ended. (Also where a fiber that waits
//       on no thread is ended with the thread it belongs to: kill_bound_tasks,
//       sched_thread_exit.)
//
//   SDB_THREAD_OUTSIDE(thread) / SDB_THREAD_BACK(thread)
//       in the collector's tgc_enter_safe / tgc_leave_safe (memory/
//       tracing_collector.cpp): from here on the thread touches no objects - it
//       sleeps, waits for something, or runs C or C++ - / it is back, and has
//       waited for a collection that was running.
//
//   SDB_DURING_NATIVE_CALL(task, function)
//       in invoke_delegate (virtual_machine.cpp), before a C or C++ function is
//       called: such a call sets up no frame in the fiber and does not come by
//       prepare_method / return_method. It stands for the rest of the C++ scope:
//       what it started ends when the scope is left, also by an exception.
//
//   The last eight cost one test of `sdb_measuring`, which is 0 unless the run
//   measures where the time goes (sdb -profile: profile/profile.h).
//

#ifndef SHARP_DEBUGGER_HOOKS_H
#define SHARP_DEBUGGER_HOOKS_H

#ifdef SHARP_DEBUGGER_

#include <cstdint>

struct sharp_thread;
class fiber;

// not 0 while the debugger wants to see every instruction: a breakpoint is set,
// a fiber is being stepped, the program is being held (control/control.cpp keeps it) -
// or the run counts which lines run (sdb -coverage: coverage/coverage.h)
extern volatile int sdb_attention;

void sdb_before_instruction(sharp_thread *thread, fiber *task);
uint64_t sdb_scheduler_time(uint64_t real);
bool sdb_keeps_fiber(sharp_thread *thread);
void sdb_before_program_end(sharp_thread *thread);

#define SDB_BEFORE_INSTRUCTION(thread, task) \
    if(sdb_attention) { sdb_before_instruction(thread, task); }
#define SDB_SCHEDULER_TIME(real) sdb_scheduler_time(real)
#define SDB_KEEPS_FIBER(thread) sdb_keeps_fiber(thread)
#define SDB_BEFORE_PROGRAM_END(thread) sdb_before_program_end(thread)

// not 0 while the run measures where the time goes (sdb -profile: profile/profile.cpp keeps it
// and answers the eight hooks below)
extern volatile int sdb_measuring;

void sdb_function_entered(fiber *task);
void sdb_function_leaving(fiber *task);
void sdb_before_jump(fiber *task, const unsigned int *to);
void sdb_fiber_on_thread(fiber *fib);
void sdb_fiber_off_thread(fiber *fib);
void sdb_thread_outside(sharp_thread *thread);
void sdb_thread_back(sharp_thread *thread);
void sdb_native_entered(fiber *task, struct sharp_function *function);
void sdb_native_left(fiber *task);

/** what SDB_DURING_NATIVE_CALL puts into a scope: the call is entered here and left when the scope ends */
struct sdb_native_call {
    fiber *task;
    sdb_native_call(fiber *of, struct sharp_function *function) : task(sdb_measuring ? of : nullptr) {
        if(task != nullptr) sdb_native_entered(task, function);
    }
    ~sdb_native_call() { if(task != nullptr) sdb_native_left(task); }
};

#define SDB_FUNCTION_ENTERED(task) if(sdb_measuring) { sdb_function_entered(task); }
#define SDB_FUNCTION_LEAVING(task) if(sdb_measuring) { sdb_function_leaving(task); }
#define SDB_BEFORE_JUMP(task, to) if(sdb_measuring) { sdb_before_jump(task, to); }
#define SDB_FIBER_ON_THREAD(fib) if(sdb_measuring) { sdb_fiber_on_thread(fib); }
#define SDB_FIBER_OFF_THREAD(fib) if(sdb_measuring) { sdb_fiber_off_thread(fib); }
#define SDB_THREAD_OUTSIDE(thread) if(sdb_measuring) { sdb_thread_outside(thread); }
#define SDB_THREAD_BACK(thread) if(sdb_measuring) { sdb_thread_back(thread); }
#define SDB_DURING_NATIVE_CALL(task, function) sdb_native_call sdb_native_call_here(task, function);

#else

#define SDB_BEFORE_INSTRUCTION(thread, task)
#define SDB_SCHEDULER_TIME(real) (real)
#define SDB_KEEPS_FIBER(thread) false
#define SDB_BEFORE_PROGRAM_END(thread)
#define SDB_FUNCTION_ENTERED(task)
#define SDB_FUNCTION_LEAVING(task)
#define SDB_BEFORE_JUMP(task, to)
#define SDB_FIBER_ON_THREAD(fib)
#define SDB_FIBER_OFF_THREAD(fib)
#define SDB_THREAD_OUTSIDE(thread)
#define SDB_THREAD_BACK(thread)
#define SDB_DURING_NATIVE_CALL(task, function)

#endif

#endif //SHARP_DEBUGGER_HOOKS_H
