//
// THE INSTRUCTION FAMILIES: new objects (form_builder.h). Each instruction makes an object and pushes it; in the
// form that is one operation whose value is the object, and a write of the slot above the top.
//
// In the comments r is a VM register.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../virtual_machine.h"

namespace optimizing {

/** a new object of `kind`: `number` says which class, type or string; `size` how many elements (an array) */
value_id form_builder::new_object(operation_kind kind, int64_t number, value_id size) {
    const int state = state_here();
    const value_id made = make(kind, REFERENCE, size);
    form.of(made).number = number;
    form.of(made).state = state;
    return made;
}

/**
 *      NEWCLASS; c         push a new instance of class c
 *      NEWARRAY r, t       push a new array of regs[r] numbers of type t
 *      NEWOBJARRAY r       push a new array of regs[r] references
 *      NEWCLASSARRAY r; c  push a new array of regs[r] objects of class c
 *      NEWSTRING n         push the program's string constant n
 */
form_builder::built form_builder::build_allocation() {
    switch(op) {
        case Opcode::NEWCLASS: {
            const int64_t class_address = second_word();
            if(class_address < 0 || class_address >= (int64_t) vm.mf.classes) return NOT_BUILT;
            push_reference(new_object(NEW_OBJECT, class_address));
            break;
        }
        case Opcode::NEWARRAY:
            push_reference(new_object(NEW_NUMBER_ARRAY, GET_Cb(word), whole_in_register(GET_Ca(word))));
            break;
        case Opcode::NEWOBJARRAY:
            push_reference(new_object(NEW_REFERENCE_ARRAY, 0, whole_in_register(GET_Da(word))));
            break;
        case Opcode::NEWCLASSARRAY:
            push_reference(new_object(NEW_CLASS_ARRAY, second_word(), whole_in_register(GET_Da(word))));
            break;
        default:                // NEWSTRING
            push_reference(new_object(NEW_STRING, GET_Da(word)));
            break;
    }
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
