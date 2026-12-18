//
// Function values: what `fn : (int)(int)` holds at run time.
// The description is in function_value.h.
//

#include "function_value.h"
#include "sharp_object.h"
#include "memory_helpers.h"
#include "type_check.h"
#include "../virtual_machine.h"
#include "../error/vm_exception.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../multitasking/fiber/fiber.h"
#include "../types/sharp_class.h"
#include "../types/sharp_field.h"
#include "../reflect/reflect_helpers.h"

// Where the fields of platform.kernel#function_value are (their byte offsets), found by name at
// startup: the compiler puts fields where they pack best. Both take a whole word: `address` is a
// long, `captured` a reference.
static sharp_class *functionValueClass = nullptr;
static Int addressOffset = 0;
static Int capturedOffset = 8;

void setup_function_values() {
    functionValueClass = locate_class("platform.kernel#function_value");
    if(functionValueClass == nullptr) return;
    addressOffset = field_of_class(functionValueClass, "address").address;
    capturedOffset = field_of_class(functionValueClass, "captured").address;
}

Int function_value_address_offset() { return addressOffset; }
Int function_value_captured_offset() { return capturedOffset; }

Int function_value_address(sharp_object *functionValue) {
    if(functionValue == nullptr)
        throw vm_exception(vm.nullptr_except, "attempting to call a function value that is null");

    Int address = functionValue->cell_field(addressOffset).i;
    if(address <= 0 || address >= vm.mf.methods) {
        stringstream ss;
        ss << "invalid call to method (@" << address << ") out of range!";
        throw vm_exception(ss.str());
    }
    return address;
}

void call_function_value(Int argumentCount) {
    fiber *task = thread_self->task;
    stack_item *slot = task->sp - argumentCount;     // where the function value sits
    sharp_object *functionValue = slot->obj.o;

    Int address = function_value_address(functionValue);
    sharp_object *captured = functionValue->ref_field(capturedOffset);

    // the arguments close the gap the function value leaves
    for(Int i = 0; i < argumentCount; i++) {
        slot[i] = slot[i + 1];
        TC(TC_ST(slot + i) = TC_ST(slot + i + 1);)
    }

    if(captured != nullptr) {
        // the hidden last parameter of a lambda that captures: the top slot
        // is free now, the captured object goes there
        task->sp->obj.o = captured;
    } else {
        task->sp->obj.o = nullptr;      // the old top no longer refers to anything
        task->sp--;
    }

    prepare_method(address);
}
