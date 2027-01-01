//
// What compiled code calls back into the runtime for. See jit_runtime.h for
// the three rules; every function here is the body of the interpreter's
// handler of the same instruction, with "throw" turned into "set the exception
// flag".
//

#include "../console_helper.h"
#include "jit_runtime.h"
#include "jit_compiler.h"
#include "optimizing/hot_functions.h"
#include "../virtual_machine.h"
#include "../sni/sni_runtime.h"
#include "../error/vm_exception.h"
#include "../memory/garbage_collector.h"
#include "../memory/tracing_collector.h"
#include "../memory/function_value.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../multitasking/thread/thread_controller.h"
#include "../multitasking/fiber/fiber.h"
#include "../reflect/reflect_helpers.h"
#include "../termios.h"
#include "../interrupts/native/math_functions.h"
#include "../interrupts/text_support.h"
#include "../opcode/opcode_macros.h"
#include "../multitasking/thread_state.h"
#include "../telemetry/telemetry.h"
#include <cmath>
#include <map>
#include <mutex>

/** run `code`; a vm_exception becomes the exception flag of the running thread */
#define GUARDED(code) \
    try { code } catch(vm_exception &e) { enable_exception_flag(thread_self, true); }

// ---------------------------------------------------------------------------------
// Calls and returns
// ---------------------------------------------------------------------------------

void jit_rt_call(Int address) {
    // prepare_method() builds the callee's frame and, because the caller is
    // compiled code, runs the callee to its end before it comes back.
    GUARDED( prepare_method(address); )
}

void jit_rt_call_dynamic(Int argumentCount) {
    // the function value sits under the arguments: memory/function_value.h
    GUARDED( call_function_value(argumentCount); )
}

void jit_rt_invoke_delegate(Int address, Int argSize, Int staticCall) {
    GUARDED( invoke_delegate(address, argSize, staticCall != 0); )
}

uint64_t* jit_new_virtual_call_cache() {
    uint64_t *cache = new uint64_t[VIRTUAL_CALL_CACHE_ENTRIES];
    for(int i = 0; i < VIRTUAL_CALL_CACHE_ENTRIES; i++) cache[i] = ~(uint64_t)0;
    return cache;
}

// every cache that was made for a call place, by the function and the instruction (jit_virtual_call_cache_of)
static std::mutex caches_lock;
static std::map<std::pair<const sharp_function*, Int>, uint64_t*> &caches_by_place() {
    static std::map<std::pair<const sharp_function*, Int>, uint64_t*> all;
    return all;
}

uint64_t* jit_new_virtual_call_cache(const sharp_function *function, Int pc) {
    uint64_t *cache = jit_new_virtual_call_cache();
    std::lock_guard<std::mutex> guard(caches_lock);
    caches_by_place()[std::make_pair(function, pc)] = cache;
    return cache;
}

uint64_t* jit_virtual_call_cache_of(const sharp_function *function, Int pc) {
    std::lock_guard<std::mutex> guard(caches_lock);
    auto found = caches_by_place().find(std::make_pair(function, pc));
    return found == caches_by_place().end() ? nullptr : found->second;
}

void jit_rt_invoke_virtual(Int address, Int argumentCount, uint64_t *cache) {
    // which function the receiver's class runs for this call (the search invoke_delegate() makes):
    // remembered, so that the next object of this class is called directly
    sharp_object *receiver = (thread_self->task->sp - argumentCount)->obj.o;
    if(receiver != nullptr && receiver->has_class()) {
        const uint64_t classAddress = receiver->class_id();
        sharp_function *found = nullptr;
        for(sharp_class *at = vm.classes + classAddress; at != nullptr && found == nullptr; at = at->base)
            for(Int i = at->methodCount - 1; i >= 0; i--)
                if(at->methods[i]->delegateAddress == address) { found = at->methods[i]; break; }
        if(found != nullptr) {
            int entry = (int)(classAddress % VIRTUAL_CALL_CACHE_ENTRIES);      // (taken when none is empty)
            for(int i = 0; i < VIRTUAL_CALL_CACHE_ENTRIES; i++)
                if(cache[i] == ~(uint64_t)0) { entry = i; break; }
            cache[entry] = classAddress | ((uint64_t)(uint32_t)found->address << 32);
        }
    }
    GUARDED( invoke_delegate(address, argumentCount, false); )
}

Int jit_rt_leave(sharp_thread *thread, Int code) {
    if(code == JIT_EXCEPTION)
        enable_exception_flag(thread, true);

    return_method();

    // Continue after the CALL in the caller. With an exception pending task->pc
    // stays ON the call: catch_exception() needs that pc to find the try block
    // the call was made from.
    if(code != JIT_EXCEPTION)
        thread->task->pc++;

    return code;
}

void jit_rt_rebuild_above(jit_compiled_function *fun) {
    sharp_function *frame = get_next_frame(fun->originalFunction);
    invoke_next_frame(frame, false);
}

// ---------------------------------------------------------------------------------
// Signals and exceptions
// ---------------------------------------------------------------------------------

Int jit_rt_safepoint(sharp_thread *thread) {
    // the same tests in the same order as `state_check:` in main_vm_loop
    if(hasSignal(thread->signal, tsig_sample))
        take_hot_sample(thread);
    if(hasSignal(thread->signal, tsig_gc))
        tgc_safepoint();
    if(hasSignal(thread->signal, tsig_suspend))
        suspend_self();
    if(hasSignal(thread->signal, tsig_except))
        return jit_exception;
    if(hasSignal(thread->signal, tsig_context_switch) && thread->nativeCalls == 0 && sni_may_switch_fiber(thread))
        return jit_switch;
    if(hasSignal(thread->signal, tsig_kill) || thread->state == THREAD_KILLED)
        return jit_kill;

    return jit_continue;
}

Int jit_rt_catch(sharp_thread *thread) {
    if(thread->state == THREAD_KILLED) {
        enable_exception_flag(thread, true);
        return 2;
    }

    try {
        return catch_exception() ? 1 : 0;
    } catch(vm_exception &e) {
        enable_exception_flag(thread_self, true);
        return 0;
    }
}

void jit_rt_remember(sharp_object *owner, object *slot) {
    gc_remember_store(owner, slot);
}

void jit_rt_null_pointer(sharp_thread *thread) {
    vm_exception err(vm.nullptr_except, "");
    enable_exception_flag(thread, true);
}

void jit_rt_out_of_bounds(sharp_thread *thread, Int index) {
    fiber *task = thread->task;
    stringstream ss;
    ss << "Access to Object at: " << index << " size is "
       << (task->ptr != NULL && task->ptr->o != NULL ? task->ptr->o->length() : 0);
    vm_exception err(vm.bounds_except, ss.str());
    enable_exception_flag(thread, true);
}

void jit_rt_throw(sharp_thread *thread) {
    fiber *task = thread->task;
    copy_object(&task->exceptionObject, pop_stack_object.o);
    enable_exception_flag(thread, true);
}

void jit_rt_grow_stack(sharp_thread *thread) {
    fiber *task = thread->task;
    GUARDED(
        grow_stack
        stack_overflow_check
    )
}

// ---------------------------------------------------------------------------------
// Objects
// ---------------------------------------------------------------------------------

sharp_object* jit_rt_new_class(Int classAddress) {
    GUARDED( return create_object(&vm.classes[classAddress]); )
    return nullptr;
}

// (an array: make_room_for_array first, as in the interpreter - a collection may run there. The code that
//  calls these wrote its registers back to the fiber before the call, as it does at a safe point.)
sharp_object* jit_rt_new_number_array(Int size, Int type) {
    GUARDED(
        make_room_for_array(size, element_size((data_type)type));
        return create_object(size, (data_type)type);
    )
    return nullptr;
}

sharp_object* jit_rt_new_object_array(Int size) {
    GUARDED(
        make_room_for_array(size, sizeof(object));
        return create_object(size);
    )
    return nullptr;
}

sharp_object* jit_rt_new_class_array(Int classAddress, Int size) {
    GUARDED(
        make_room_for_array(size, sizeof(object));
        return create_object(vm.classes + classAddress, size);
    )
    return nullptr;
}

sharp_object* jit_rt_new_string(Int stringIndex) {
    GUARDED(
        if(stringIndex < 0) return shared_text(stringIndex);      // a text that is only read: the one shared string
        return create_string(vm.strings[stringIndex]);
    )
    return nullptr;
}

/** the object pointer must point at an object: raises nullptr_exception and gives false otherwise */
static bool object_present(sharp_thread *thread) {
    fiber *task = thread->task;
    if(task->ptr == NULL || task->ptr->o == NULL) {
        jit_rt_null_pointer(thread);
        return false;
    }
    return true;
}

void jit_rt_cast(Int classAddress) {
    if(!object_present(thread_self)) return;
    GUARDED( cast_object(thread_self->task->ptr, classAddress); )
}

void jit_rt_cast_number_array(Int type) {
    if(!object_present(thread_self)) return;
    GUARDED( cast_numeric_array(thread_self->task->ptr, type); )
}

Int jit_rt_is(Int type) {
    GUARDED( return is_type(thread_self->task->ptr, type); )
    return 0;
}

Int jit_rt_class_of(sharp_object *of) {
    return of != nullptr && of->has_class() ? (Int)of->class_id() : (Int)-1;
}

Int jit_rt_lock(sharp_thread *thread) {
    if(!object_present(thread)) return 0;
    GUARDED( return lock_object(thread->task->ptr->o) ? 1 : 0; )
    return 0;
}

void jit_rt_unlock(sharp_thread *thread) {
    if(!object_present(thread)) return;
    GUARDED( unlock_object(thread->task->ptr->o); )
}

void jit_rt_swap(sharp_thread *thread) {
    fiber *task = thread->task;

    if((task->sp - task->stack) >= 2) {
        auto swappedObj = task->sp->obj.o;
        (task->sp)->obj.o = (task->sp-1)->obj.o;
        (task->sp-1)->obj.o = swappedObj;
        vm_cell swappedVar = task->sp->var;
        (task->sp)->var = (task->sp-1)->var;
        (task->sp-1)->var = swappedVar;
    } else {
        vm_exception err(vm.thread_stack_except, "Illegal stack swap, not enough data");
        enable_exception_flag(thread, true);
    }
}

// ---------------------------------------------------------------------------------
// Numbers
// ---------------------------------------------------------------------------------

Int jit_rt_remainder(Int left, Int right) {
    GUARDED( return vm_remainder(left, right); )
    return 0;
}

Int jit_rt_text_hash(sharp_object *text) {
    GUARDED( return text_hash_of(text); )
    return 0;
}

Int jit_rt_text_same(sharp_object *left, sharp_object *right) {
    GUARDED( return text_same_of(left, right) ? 1 : 0; )
    return 0;
}

Int jit_rt_quotient(Int left, Int right) {
    GUARDED( return vm_quotient(left, right); )
    return 0;
}

Int jit_rt_atomic(sharp_object *cell, Int step, Int first, Int second) {
    GUARDED( return atomic_whole_step(cell, step, first, second); )
    return 0;
}

Int jit_rt_decimal_to_integer(double value) {
    return decimal_to_integer(value);
}

double jit_rt_power(double base, double exponent) {
    return pow(base, exponent);
}

double jit_rt_floor(double value) {
    return floor(value);
}

double jit_rt_ceil(double value) {
    return ceil(value);
}

double jit_rt_math_numbered(Int which, double a, double b) {
    return math_function((int)which, a, b);
}

double jit_rt_math(double a, double b, double which) {
    return jit_rt_math_numbered((Int)which, a, b);
}

// ---------------------------------------------------------------------------------
// Everything else
// ---------------------------------------------------------------------------------

Int jit_rt_interrupt(Int flag) {
    TELEMETRY_SCOPE(tm_mode_interrupt)
    TELEMETRY_COUNT(tm_interrupts)
    GUARDED( exec_interrupt(flag); )

    if(vm.state == VM_TERMINATED) {
        send_interrupt_signal(thread_self);
        return 1;
    }
    return 0;
}

void jit_rt_put_integer(Int value) {
    cout << value;
    console_output_written();
}

void jit_rt_put_decimal(double value) {
    cout << natural_number(value);      // the same text the interpreter's DPUT prints (console_helper.cpp)
    console_output_written();
}

void jit_rt_put_character(Int value) {
    putc((char)value, stdout);
    console_output_written();
}

Int jit_rt_get_character(Int echo) {
    gc_safe_region waitingForKey;
    return vm_read_key(echo != 0);
}

void jit_rt_sleep(Int time) {
    __os_sleep(time);
}
