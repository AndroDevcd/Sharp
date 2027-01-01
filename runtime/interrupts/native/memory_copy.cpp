//
// Created by BNunnally on 5/27/2020.
//
#include "memory_copy.h"
#include "../../opcode/opcode_macros.h"
#include "../../multitasking/thread/sharp_thread.h"
#include "../../types/sharp_class.h"
#include "../../virtual_machine.h"
#include "../../error/vm_exception.h"
#include "../../memory/garbage_collector.h"

void copy() {
    auto task = thread_self->task;
    Int end = pop_stack_number.i;
    Int start = pop_stack_number.i;
    auto from = pop_stack_object.o;
    Int copyLen = end - start, index=0;

    if(from != NULL) {
        if(copyLen < 0 || end > from->length() || end < 0 || start < 0 || start >= from->length()) {
            stringstream ss;
            ss << "invalid call to copy() start: " << start << ", end: " << end
               << ", size: " << from->length();
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }

        if(from->holds_numbers()) { // var[] (a string: its bytes, as an _int8[])
            auto newArray = create_object(copyLen, (data_type) from->element_type());

            // same element type on both sides: copy the bytes of the range.
            // (An empty range has no array at all: create_object gives null for
            // a size of 0, and null is what the caller gets.)
            (void)index;
            if(newArray != nullptr) {
                size_t width = (size_t)element_size((data_type) from->element_type());
                memcpy(newArray->elements<char>(), from->elements<char>() + (size_t)start * width, (size_t)copyLen * width);
            }

            copy_object(&push_stack_object, newArray);
        } else { // object? maybe...
            sharp_object *newArray;
            if(from->has_class()) {
                newArray = create_object(&vm.classes[from->class_id()], copyLen);
            } else
                newArray = create_object(copyLen);

            for (Int i = start; i < end; i++) {
                copy_object(newArray->slot_at(index++), from->object_at(i));
            }

            copy_object(&push_stack_object, newArray);
        }
    } else
        throw vm_exception(vm.nullptr_except, "");
}

void memcopy() {
    auto task = thread_self->task;
    Int srcEnd = pop_stack_number.i;
    Int srcStart = pop_stack_number.i;
    Int destStart = pop_stack_number.i;
    Int copyLen = srcEnd - srcStart;
    auto from = pop_stack_object.o;
    auto to = pop_stack_object.o;

    /*
     * Copying nothing does nothing, whatever the arrays are. An empty array is
     * null on this VM (`new _int8[0]` gives null), so `string.append` of an
     * empty array copies 0 items into a null `data`; that raised
     * nullptr_exception - and an empty command-line argument stopped every
     * program in platform.srt_init. Only an empty copy is let through: a
     * copy of 1 item or more into or out of null still raises below.
     *
     * C++ comparison: memcpy(dest, src, 0) is valid for any pointers.
     */
    if(copyLen == 0 && srcStart >= 0 && destStart >= 0)
        return;

    if(from != NULL && to != NULL) {
        if(srcEnd > from->length() || srcEnd < 0 || srcStart < 0 || srcStart >= from->length()
            || copyLen < 0) {
            stringstream ss;
            ss << "invalid call to memcopy(); start: " << srcStart << ", end: " << srcEnd
               << ", size: " << from->length();
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }

        if(destStart >= to->length() || destStart < 0) {
            stringstream ss;
            ss << "invalid call to memcopy(); dest start: " << destStart
               << ", dest size: " << to->length();
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }

        if( (destStart + copyLen) > to->length()) {
            stringstream ss;
            ss << "invalid call to memcopy() array is not large enough to receive all data; copy size: "
                << (copyLen) << ", starting at: " << destStart << ", dest len: " << to->length();
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }

        // the usual case - both arrays hold the same kind of element -
        // is one block copy. Only a copy within ONE array to a HIGHER position
        // keeps the loop below: it reads elements it has already overwritten,
        // and that result is left exactly as it was.
        bool forwardOverlap = from == to && destStart > srcStart && destStart < srcEnd;
        if(from->holds_numbers() && to->holds_numbers() && to->element_type() == from->element_type() && !forwardOverlap) {
            size_t width = (size_t)element_size((data_type) from->element_type());
            memmove(to->elements<char>() + (size_t)destStart * width, from->elements<char>() + (size_t)srcStart * width, (size_t)copyLen * width);
        } else if(!from->holds_numbers() && !to->holds_numbers() && !forwardOverlap) {
            memmove(to->slot_at(destStart), from->slot_at(srcStart), (size_t)copyLen * sizeof(object));
            write_barrier_range(to, destStart, copyLen);    // references were stored into `to` (memory/sharp_object.h)
        } else if(from->holds_numbers()) { // var[]
            // element by element through the accessors: the two arrays may hold
            // different number types (an _int8[] copied into an _int32[])
            for (Int i = srcStart; i < srcEnd; i++) {
                if(to->holds_decimals() || from->holds_decimals()) to->set_decimal_at(destStart++, from->decimal_at(i));
                else to->set_whole_at(destStart++, from->whole_at(i));
            }
        } else {
            for (Int i = srcStart; i < srcEnd; i++) {
                copy_object(to->slot_at(destStart++), from->object_at(i));
            }
        }

    } else
        throw vm_exception(vm.nullptr_except, "");
}

/*
 * resized(array, length): a NEW array of `length` elements of the same kind, the first ones copied
 * from `array` (as many as fit) and the rest 0, 0.0 or null. The array itself is not changed.
 *
 * It is how an array "grows" (a list, a string_builder): an array keeps the length it was made
 * with, so its elements are always right behind its header in one block of the heap and never
 * have to move.
 *
 *      C++ comparison: std::vector's reallocation - a new buffer, the elements moved over.
 */
void resized() {
    auto task = thread_self->task;
    // (before anything is taken off the stack: for a large array that does not fit a collection
    //  runs here, and it finds the array being grown through its stack slot - make_room_for_array)
    sharp_object *grown = (task->sp - 1)->obj.o;
    if(grown != NULL && (grown->is_array() || grown->is_string()))
        make_room_for_array(task->sp->var.i, grown->holds_numbers() ? (size_t) grown->element_bytes() : sizeof(object));

    Int length = pop_stack_number.i;
    auto from = pop_stack_object.o;

    if(from == NULL)
        throw vm_exception(vm.nullptr_except, "");
    if(length < 1) {
        stringstream ss;
        ss << "invalid call to resized(): length " << length << " (it must be at least 1)";
        throw vm_exception(vm.invalid_operation_except, ss.str());
    }
    // (an instance has number fields among its references: copied into an object array, the
    //  collector would follow those numbers as references)
    if(!from->is_array() && !from->is_string())
        throw vm_exception(vm.invalid_operation_except, "invalid call to resized(): it takes an array");

    // (memory/sharp_object.cpp: the copied part is written once, only the rest cleared)
    copy_object(&push_stack_object, create_resized(from, length));
}

void invert() {
    auto task = thread_self->task;
    Int len = pop_stack_number.i;
    Int start = pop_stack_number.i;
    auto from = pop_stack_object.o;

    if(from != NULL) {
        if((start+len) > from->length() || len < 0 || start < 0 || start >= from->length()) {
            stringstream ss;
            ss << "invalid call to invert() start: " << start << ", len: " << len
               << ", size: " << from->length();
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }

        if(from->length() <= 1) return;

        if(from->holds_numbers()) { // var[] (a string: its bytes, as an _int8[])
            auto newArray = create_object(len, (data_type) from->element_type());

            Int iter = 0;
            const int width = element_size((data_type) from->element_type());
            for (Int i = (start + len) - 1; i >= start; i--) {
                memcpy(newArray->elements<char>() + (size_t)(iter++) * width, from->elements<char>() + (size_t)i * width, width);
            }

            copy_object(&push_stack_object, newArray);
        } else {
            sharp_object *newArray;
            if(from->has_class()) {
                newArray = create_object(&vm.classes[from->class_id()], len);
            } else
                newArray = create_object(len);

            Int iter = 0;
            for (Int i = (start + len) - 1; i >= start; i--) {
                copy_object(newArray->slot_at(iter++), from->object_at(i));
            }
        }

    } else
        throw vm_exception(vm.nullptr_except, "");
}
