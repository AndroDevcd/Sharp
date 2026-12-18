//
// Created by bknun on 9/18/2022.
//

#ifndef SHARP_VIRTUAL_MACHINE_H
#define SHARP_VIRTUAL_MACHINE_H

#include "meta_data.h"
#include "exe/manifest.h"
#include "types/sharp_type.h"
#include "memory/sharp_object.h"
#include "error/vm_exception.h"

extern thread_local vm_cell *registers;

enum vm_state {
    VM_CREATED = 0,
    VM_RUNNING = 1,
    VM_SHUTTING_DOWN = 2,
    VM_TERMINATED = 3
};

struct virtual_machine {
    virtual_machine()
    :
            mf(),
            classes(nullptr),
            methods(nullptr),
            strings(nullptr),
            constants(nullptr),
            staticHeap(nullptr),
            exitVal(0),
            exitCalled(false),
            mdata(),
            state(VM_CREATED),
            nativeTypes(nullptr)
    {}

    manifest mf;
    int exitVal;
    bool exitCalled;        // the program asked to end with exit(n): exitVal is that n, whatever the start function's frame holds
    sharp_class *classes;
    sharp_function *methods;
    string *strings;
    double *constants;
    object *staticHeap;
    object memoryExcept;
    meta_data mdata;
    sharp_type *nativeTypes;
    vm_state state;

    /**
     * Frequently used classes
     */
    sharp_class *throwable;
    sharp_class *stack_overflow_except;
    sharp_class *runtime_except;
    sharp_class *thread_stack_except;
    sharp_class *bounds_except;
    sharp_class *nullptr_except;
    sharp_class *class_cast_except;
    sharp_class *out_of_memory_except;
    sharp_class *invalid_operation_except;
    sharp_class *unsatisfied_link_except;
    sharp_class *incompatible_class_except;
    sharp_class *object_import_error;
    sharp_class *ill_state_except;
    sharp_class *string_class;
    sharp_class *int_class;
    sharp_class *char_class;
    sharp_class *short_class;
    sharp_class *long_class;
    sharp_class *byte_class;
    sharp_class *ushort_class;
    sharp_class *double_class;
    sharp_class *uint_class;
    sharp_class *uchar_class;
    sharp_class *ulong_class;
    sharp_class *stack_sate;
    sharp_class *thread_class;
    sharp_class *exception_class;
    sharp_class *error_class;
    sharp_class *char_array_class;
    sharp_class *fiber_class;
};

extern virtual_machine vm;

/*
 * WHAT `sizeof` GIVES: how many things are IN a value - the elements of an array, the characters of
 * a string, the FIELDS of an object (its class's, those of the classes above included; for a class's
 * static object, its static fields). Never bytes: that is what the VM's memory call is for.
 *
 * An array's and a string's count is the header's length. An object's length is the words its packed
 * fields fill (memory/sharp_object.h), so its field count is its class's, as the program file gives
 * it: instanceFields / staticFields of the class record. The JITs read the same two numbers.
 */
inline Int sizeof_count(const sharp_object *o) {
    if(o == nullptr) return 0;
    object_kind kind = o->kind();
    if(kind == object_kind::instance) return vm.classes[o->class_id()].instanceFields;
    if(kind == object_kind::statics) return vm.classes[o->class_id()].staticFields;
    return o->length();
}

void main_vm_loop(sharp_function *frame);
void exec_interrupt(Int interrupt);         // interrupts/interrupt_table.cpp: dispatch an interrupt to its handler
void prepare_method(Int address);
void invoke_delegate(Int address, Int argSize, bool staticCall);
bool catch_exception();
bool return_method();
void invoke_next_frame(sharp_function *frame, bool isInterpreter);
sharp_function* get_next_frame(sharp_function *current);
sharp_function* next_rebuild_frame();

/**
 * a % b as the VM defines it (both sides cut down to whole numbers first).
 *
 * In C++ a remainder by zero is not an error value but a hardware trap: the
 * whole VM died with SIGFPE and no Sharp exception could be caught. It now
 * raises invalid_operation_exception like any other run time error.
 * (INT64_MIN % -1 traps the same way on x86; its mathematical result is 0.)
 *
 * Used by MOD / IMOD / MODL / IMODL in the interpreter.
 */
inline Int vm_remainder(Int left, Int right) {
    if(right == 0)
        throw vm_exception(vm.invalid_operation_except, "remainder of a division by zero");
    if(right == -1)
        return 0;
    return left % right;
}

/**
 * a / b on whole numbers as the VM defines it: the quotient, toward zero (-7 / 2 is -3), as
 * Java and Kotlin have it.
 *
 * A division by zero raises invalid_operation_exception (in C++ it is a hardware trap that
 * would end the whole VM). INT64_MIN / -1 traps the same way on x86: its result does not fit
 * 64 bits, and wraps round to INT64_MIN - which is what dividing by -1 does here for every number.
 *
 * Used by WDIV in the interpreter, and through jit_rt_quotient by machine code.
 */
inline Int vm_quotient(Int left, Int right) {
    if(right == 0)
        throw vm_exception(vm.invalid_operation_except, "division by zero");
    if(right == -1)
        return (Int) (0 - (uInt) left);
    return left / right;
}

#endif //SHARP_VIRTUAL_MACHINE_H
