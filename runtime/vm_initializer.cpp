//
// Created by bknun on 9/16/2022.
//

#include "vm_initializer.h"
#include "exe/exe_processor.h"
#include "multitasking/thread/stack_limits.h"
#include "virtual_machine.h"
#include "multitasking/thread/thread_controller.h"
#include "reflect/reflect_helpers.h"
#include "multitasking/scheduler/idle_scheduler.h"
#include "multitasking/thread/sharp_thread.h"
#include "util/time.h"
#include "main.h"
#include "jit/jit_compiler.h"
#include "memory/tracing_collector.h"
#include "memory/function_value.h"
#include "console_helper.h"
#include "interrupts/timings.h"
#include "memory/lock_watch.h"
#include "../debugger/hooks.h"        // what the debugger build (sdb) adds; empty in the plain VM

/** a number class of the library (the box): std#<name>_ref, or std#<name> in a program built before the rename */
static sharp_class *number_class(const char *name) {
    string named = string("std#") + name + "_ref";
    sharp_class *found = locate_class(named.c_str());
    if(found != nullptr) return found;
    return locate_class((string("std#") + name).c_str());
}

int initialize_virtual_machine()
{
    console_output_start();     // before anything is printed (console_helper.h)
    KeyPair<int, string> result;
    if((result = process_exe()).key != 0) {
        if(!result.value.empty())
            fprintf(stderr, "%s\n", result.value.c_str());
        return result.key;
    }

    if((virtualStackSize - vm.mf.threadLocals) <= 1)
        return 2;


    create_main_thread();
    gc_startup();
    idle_handler_startup();
    init_jit_compiler();

    /**
     * Resolve Frequently Used classes
     */
    vm.throwable = locate_class("std#throwable");
    vm.runtime_except = locate_class("std#runtime_exception");
    vm.stack_overflow_except = locate_class("std#stack_overflow_exception");
    vm.thread_stack_except = locate_class("std#thread_stack_exception");
    vm.bounds_except = locate_class("std#out_of_bounds_exception");
    vm.nullptr_except = locate_class("std#nullptr_exception");
    vm.class_cast_except = locate_class("std#class_cast_exception");
    vm.out_of_memory_except = locate_class("std#out_of_memory_exception");
    vm.invalid_operation_except = locate_class("std#invalid_operation_exception");
    vm.unsatisfied_link_except = locate_class("std#unsatisfied_link_error");
    vm.ill_state_except = locate_class("std#illegal_state_exception");
    vm.incompatible_class_except = locate_class("std#incompatible_class_exception");
    vm.object_import_error = locate_class("std#object_import_error");
    vm.string_class = locate_class("std#string");
    vm.int_class = number_class("int");
    vm.char_class = number_class("char");
    vm.short_class = number_class("short");
    vm.byte_class = number_class("byte");
    vm.uint_class = number_class("uint");
    vm.uchar_class = number_class("uchar");
    vm.ushort_class = number_class("ushort");
    vm.long_class = number_class("long");
    vm.ulong_class = number_class("ulong");
    vm.double_class = number_class("double");      // (reflection hands a decimal field out in one)
    vm.stack_sate = locate_class("platform.kernel#stack_state");
    vm.thread_class = locate_class("std.io#thread");
    vm.exception_class = locate_class("std#exception");
    vm.error_class = locate_class("std#error");
    vm.char_array_class = locate_class("std#char_array");
    vm.fiber_class = locate_class("std.io.fiber#fiber");
    cout.precision(16);

    work_out_object_sizes();    // each class's object bytes and size class (memory/heap.h): before the first object
    copy_object(&vm.memoryExcept, create_object(vm.out_of_memory_except));

    copy_object(resolve_field("message",  vm.memoryExcept.o), create_string("out of memory"));

    /**
     * Initialize all classes to be used for static access
     */
    setup_function_values();    // the slots of platform.kernel#function_value
    build_number_slot_maps();   // which slots of each class hold numbers: needed before the first object exists
    build_class_relations();    // "is an object of this class a that?" as one bit (types/sharp_class.h)
    for(unsigned long i = 0; i < vm.mf.classes; i++) {
        copy_object(vm.staticHeap + i, create_static_object(vm.classes + i));
        tgc_make_permanent(vm.staticHeap[i].o);
    }

    return 0;
}

recursive_mutex shutdownMut;
void shutdown() {
    // (SDB_BEFORE_PROGRAM_END: under the debugger the end of the program waits while the program is stopped)
    SDB_BEFORE_PROGRAM_END(thread_self);
    bool destroySystem = false;
    {
        guard_mutex(shutdownMut) // prevent multiple threads from shutting down the vm

        if (vm.state == VM_RUNNING) {
            vm.state = VM_SHUTTING_DOWN;
            destroySystem = true;
        }
    }

    if(destroySystem) {
        timings_at_exit();      // (sharpc -timed: where the time went)
        lock_watch_at_exit();   // (sharpc -profile: who waited for a lock, who still does)
        destroy();
        vm.state = VM_TERMINATED;
    }
    console_output_flush();     // what the program printed is out before the process ends
}

void destroy() {
    if(vm.state == VM_CREATED)
        return;

    if(thread_self != NULL) {
        vm.exitVal = thread_self->task->exitVal;
    } else
        vm.exitVal = 1;

    if(thread_self) shutdown_thread(thread_self);
    kill_all_threads();
    shutdown_jit_compiler();
}
