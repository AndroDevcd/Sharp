//
// System interrupts for annotations: the objects a program hangs on its classes,
// fields and functions (`@json("name")` in the source, `annotate(...)` at run
// time) and reads back through std.reflect.
//
// THE VM KEEPS THE LISTS AND KNOWS NOTHING ABOUT WHAT IS IN THEM. For every
// class, field and function it holds one reference: null, or the array of
// annotation objects the library put there. The library (stdlib
// std/reflect/annotations.sharp) does everything else - no annotation twice,
// where one may go, finding one by its class.
//
//      reflect_notes       the list of a class, a field or a function
//      reflect_note        put a list there (null takes it away)
//
// What is named:
//
//      kind 1, a           the class with the number a
//      kind 2, a, b        the field with the place b in the class a - the class
//                          that DECLARES the field, so that the field is the same
//                          one from every class below it
//      kind 4, a           the function with the number a
//      kind 16, a, b       the parameter with the place b of the function a
//
// The lists are held from C++, outside every object, so the collector is told
// about them: annotations_mark() is one of its roots (tracing_collector.cpp,
// mark_roots). The tables are made the first time something is put in one; a
// program without annotations pays for nothing.
//
// See interrupt_internal.h for what a handler is.
//
#include "interrupt_internal.h"
#include "annotations.h"
#include <mutex>

static std::mutex notes_mut;
static object *class_notes = nullptr;       // one per class
static object *function_notes = nullptr;    // one per function
static object **field_notes = nullptr;      // per class: one per field of it, made when the first is put
static object **param_notes = nullptr;      // per function: one per parameter of it, made when the first is put

/** where the list of what is named is kept; nullptr when nothing was ever put there and `make` is false */
static object* note_slot(Int kind, Int a, Int b, bool make) {
    if(kind == 1) {
        if(a < 0 || a >= (Int)vm.mf.classes)
            throw vm_exception(vm.ill_state_except, "annotations: there is no class number " + std::to_string(a));
        if(class_notes == nullptr) {
            if(!make) return nullptr;
            class_notes = (object*)calloc(vm.mf.classes, sizeof(object));
        }
        return class_notes + a;
    }
    if(kind == 2) {
        if(a < 0 || a >= (Int)vm.mf.classes)
            throw vm_exception(vm.ill_state_except, "annotations: there is no class number " + std::to_string(a));
        sharp_class *sc = vm.classes + a;
        if(b < 0 || b >= sc->totalFieldCount)
            throw vm_exception(vm.ill_state_except, "annotations: `" + sc->fullName + "` has no field number " + std::to_string(b));
        if(field_notes == nullptr) {
            if(!make) return nullptr;
            field_notes = (object**)calloc(vm.mf.classes, sizeof(object*));
        }
        if(field_notes[a] == nullptr) {
            if(!make) return nullptr;
            field_notes[a] = (object*)calloc(sc->totalFieldCount, sizeof(object));
        }
        return field_notes[a] + b;
    }
    if(kind == 4) {
        if(a < 0 || a >= (Int)vm.mf.methods)
            throw vm_exception(vm.ill_state_except, "annotations: there is no function number " + std::to_string(a));
        if(function_notes == nullptr) {
            if(!make) return nullptr;
            function_notes = (object*)calloc(vm.mf.methods, sizeof(object));
        }
        return function_notes + a;
    }
    if(kind == 16) {
        if(a < 0 || a >= (Int)vm.mf.methods)
            throw vm_exception(vm.ill_state_except, "annotations: there is no function number " + std::to_string(a));
        sharp_function *sf = vm.methods + a;
        if(b < 0 || b >= sf->paramSize)
            throw vm_exception(vm.ill_state_except, "annotations: `" + sf->fullName + "` has no parameter number " + std::to_string(b));
        if(param_notes == nullptr) {
            if(!make) return nullptr;
            param_notes = (object**)calloc(vm.mf.methods, sizeof(object*));
        }
        if(param_notes[a] == nullptr) {
            if(!make) return nullptr;
            param_notes[a] = (object*)calloc(sf->paramSize, sizeof(object));
        }
        return param_notes[a] + b;
    }
    throw vm_exception(vm.ill_state_except, "annotations: " + std::to_string(kind) + " names no kind of declaration");
}

//
// reflect_notes(kind, a, b): the list, or null.
//
void op_reflect_notes(Int interrupt) {
    auto task = thread_self->task;
    Int b = (Int)(task->sp--)->var.i;
    Int a = (Int)(task->sp--)->var.i;
    Int kind = (Int)(task->sp)->var.i;

    std::lock_guard<std::mutex> guard(notes_mut);
    object *slot = note_slot(kind, a, b, false);
    copy_object(&task->sp->obj, slot ? slot->o : nullptr);
}

//
// reflect_note(kind, a, b, list): put the list there.
//
void op_reflect_note(Int interrupt) {
    auto task = thread_self->task;
    auto list = (task->sp--)->obj.o;
    Int b = (Int)(task->sp--)->var.i;
    Int a = (Int)(task->sp--)->var.i;
    Int kind = (Int)(task->sp--)->var.i;

    std::lock_guard<std::mutex> guard(notes_mut);
    object *slot = note_slot(kind, a, b, list != nullptr);
    if(slot != nullptr)
        copy_object(slot, list);
}

void annotations_mark(void (*mark)(sharp_object *o)) {
    std::lock_guard<std::mutex> guard(notes_mut);
    if(class_notes != nullptr) {
        for(Int i = 0; i < (Int)vm.mf.classes; i++)
            if(class_notes[i].o) mark(class_notes[i].o);
    }
    if(function_notes != nullptr) {
        for(Int i = 0; i < (Int)vm.mf.methods; i++)
            if(function_notes[i].o) mark(function_notes[i].o);
    }
    if(field_notes != nullptr) {
        for(Int i = 0; i < (Int)vm.mf.classes; i++) {
            object *fields = field_notes[i];
            if(fields == nullptr) continue;
            Int count = vm.classes[i].totalFieldCount;
            for(Int j = 0; j < count; j++)
                if(fields[j].o) mark(fields[j].o);
        }
    }
    if(param_notes != nullptr) {
        for(Int i = 0; i < (Int)vm.mf.methods; i++) {
            object *params = param_notes[i];
            if(params == nullptr) continue;
            Int count = vm.methods[i].paramSize;
            for(Int j = 0; j < count; j++)
                if(params[j].o) mark(params[j].o);
        }
    }
}
