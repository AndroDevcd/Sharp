//
// THE INSTRUCTION FAMILIES: the object pointer (form_builder.h).
//
// The bytecode's `ptr` is the address of a place that holds a reference: a frame slot, a field of an object, an
// element of an array, a class's statics. One instruction points it (MOVL, MOVN ...), the next works on what it
// points at (PUSHOBJ, GETF ...). The form has no addresses. The builder keeps WHERE the pointer is (`pointer`, a
// place: form.h) and each instruction that uses it becomes the operation on that place:
//
//      MOVL 3                  pointer = slot 3                        (no operation)
//      MOVN 16                 guard_not_null v8; pointer = byte 16 of v8
//      PUSHOBJ                 v20 = read_reference_field v8 [byte 16]; push v20
//
// Where two ways meet with the pointer in different places, it is "not known" from there on; a function that uses it
// then is refused (the compiler's own code never does: it points and uses in one run of instructions).
//
// In the comments r is a VM register, a a frame slot, k the number in the instruction's second word.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../types/vm_register.h"
#include "../../../types/sharp_class.h"
#include "../../../virtual_machine.h"

namespace optimizing {

/** *ptr: the reference the pointer points at */
value_id form_builder::reference_at_pointer() {
    note_pointer_read();
    switch(pointer.where) {
        case place::IN_SLOT:            // (a place names its slot as the outermost function's: form.h)
            return read(reference_of_slot((int) pointer.number));
        case place::IN_STATICS: {
            const value_id made = make(STATICS_OF, REFERENCE);
            form.of(made).number = pointer.number;
            return made;
        }
        case place::IN_FIELD: {
            const value_id made = make(READ_REFERENCE_FIELD, REFERENCE, pointer.object);
            form.of(made).number = pointer.number;
            return made;
        }
        case place::IN_ELEMENT:
            return make(READ_REFERENCE_ELEMENT, REFERENCE, pointer.object, pointer.index);
        default:
            refused_because = "the object pointer is used where it is not known";
            return NO_ID;
    }
}

/** *ptr = value. false: not built (the statics of a class are not replaced by this compiler's code) */
bool form_builder::store_at_pointer(value_id value) {
    note_pointer_read();
    switch(pointer.where) {
        case place::IN_SLOT:
            write(reference_of_slot((int) pointer.number), value);
            return true;
        case place::IN_FIELD: {
            const value_id made = make(WRITE_REFERENCE_FIELD, NO_VALUE, pointer.object, value);
            form.of(made).number = pointer.number;
            return true;
        }
        case place::IN_ELEMENT:
            make(WRITE_REFERENCE_ELEMENT, NO_VALUE, pointer.object, pointer.index, value);
            return true;
        case place::IN_STATICS:
            return false;
        default:
            refused_because = "the object pointer is used where it is not known";
            return true;
    }
}

/**
 *      MOVL a              ptr = &fp[a].obj                MOVSL k             ptr = &sp[k].obj
 *      MOVG c              ptr = the statics of class c
 *      MOVN k              ptr = the reference field at byte k of the object ptr points at
 *      MOVND r             ptr = element regs[r] of the array of references ptr points at
 *      POPOBJ_2            ptr = the slot that was on top (it is popped)
 */
form_builder::built form_builder::build_pointer_moves() {
    place to;
    switch(op) {
        case Opcode::MOVL:      point_at_slot(GET_Da(word)); return BUILT;
        case Opcode::MOVSL:     point_at_slot(top + GET_Da(word)); return BUILT;
        case Opcode::POPOBJ_2:  point_at_slot(top); top--; return BUILT;
        case Opcode::MOVG:      to.where = place::IN_STATICS; to.number = GET_Da(word); break;
        case Opcode::MOVN:
            to.where = place::IN_FIELD;
            to.object = not_null(reference_at_pointer());
            to.number = second_word();
            break;
        default:                // MOVND
            to.where = place::IN_ELEMENT;
            to.object = not_null(reference_at_pointer());
            to.index = whole_in_register(GET_Da(word));
            break;
    }
    point_at(to);
    return BUILT;
}

/**
 *      PUSHOBJ             push *ptr                       POPOBJ              *ptr = pop      (the collector is told)
 *      SMOVR_3 a           fp[a].obj = *ptr                DEL                 *ptr = null
 *      RETURNOBJ           fp[0].obj = *ptr                the object the function hands back
 *      CHECKNULL r         regs[r] = *ptr is null
 *      CHECKLEN r          regs[r] is a position of the array *ptr, or an exception: two guards
 */
form_builder::built form_builder::build_pointer_uses() {
    switch(op) {
        case Opcode::PUSHOBJ:   push_reference(reference_at_pointer()); return BUILT;
        case Opcode::POPOBJ:    return store_at_pointer(pop_reference()) ? BUILT : NOT_BUILT;
        case Opcode::SMOVR_3:   reference_to_slot(GET_Da(word), reference_at_pointer()); return BUILT;
        case Opcode::DEL:       return store_at_pointer(make(NULL_REFERENCE, REFERENCE)) ? BUILT : NOT_BUILT;
        case Opcode::RETURNOBJ: reference_to_slot(0, reference_at_pointer()); return BUILT;
        case Opcode::CHECKNULL:
            number_to_register(GET_Da(word), make(IS_NULL, WHOLE, reference_at_pointer()));
            return BUILT;
        default: {              // CHECKLEN
            const value_id array = not_null(reference_at_pointer());
            const value_id length = make(LENGTH_OF, WHOLE, array);
            form.of(length).number = 1;         // (the array is there: the guard said so)
            guard(GUARD_INSIDE, whole_in_register(GET_Da(word)), length);
            return BUILT;
        }
    }
}

/**
 *      GETF r, field       regs[r] = (*ptr).<number field>             PUTF r, field       ... = regs[r]
 *      ALOAD8 r, i         regs[r] = (*ptr)[regs[i]], numbers          (U8 16 U16 32 U32 64)
 *      ASTORE8 i, r        (*ptr)[regs[i]] = regs[r]                   (16 32 64)
 * A field's operand is its byte offset * 8 + its kind (opcode_macros.h). The element forms do not test the
 * position: a CHECKLEN before them did.
 */
form_builder::built form_builder::build_pointer_numbers() {
    const int first = GET_Ca(word), second = GET_Cb(word);

    if(op == Opcode::GETF || op == Opcode::PUTF) {
        const value_id object = not_null(reference_at_pointer());
        value_id made;
        if(op == Opcode::GETF) {
            made = make(READ_FIELD, WHOLE, object);
            number_to_register(first, made);
        } else {
            made = make(WRITE_FIELD, NO_VALUE, object, read(vm_register(first)));
        }
        form.of(made).number = FIELD_OFFSET(second);
        form.of(made).detail = FIELD_KIND(second);
        return BUILT;
    }

    const value_id array = reference_at_pointer();
    guard(GUARD_HOLDS_NUMBERS, array);

    int bits;
    bool with_sign = false;
    switch(op) {
        case Opcode::ALOAD8:   bits = 8;  with_sign = true; break;
        case Opcode::ALOADU8:  case Opcode::ASTORE8:  bits = 8;  break;
        case Opcode::ALOAD16:  bits = 16; with_sign = true; break;
        case Opcode::ALOADU16: case Opcode::ASTORE16: bits = 16; break;
        case Opcode::ALOAD32:  bits = 32; with_sign = true; break;
        case Opcode::ALOADU32: case Opcode::ASTORE32: bits = 32; break;
        default:               bits = 64; break;
    }

    value_id made;
    if(op >= Opcode::ASTORE8 && op <= Opcode::ASTORE64) {
        const value_id index = whole_in_register(first);
        made = make(WRITE_ELEMENT, NO_VALUE, array, index, read(vm_register(second)));
    } else {
        made = make(READ_ELEMENT, WHOLE, array, whole_in_register(second));
        number_to_register(first, made);
    }
    form.of(made).detail = bits;
    form.of(made).number = with_sign ? 1 : 0;
    return BUILT;
}

/**
 *      CAST c              *ptr must be an object of class c (or of a class made from it), or an exception: a guard
 *      IS r; t             regs[r] = is_type(*ptr, t)
 *      VARCAST t           *ptr must be an array of numbers of type t (`as double[]`), or an exception: a guard
 * The first two are answered from the table of class relations (types/sharp_class.h); a program too large to have
 * one keeps those two in the first compiler's code.
 * (VARCAST also lets a string through as the _int8[] of its bytes: the guard does not, and the first compiler's code
 *  runs that cast.)
 */
form_builder::built form_builder::build_pointer_types() {
    if(op == Opcode::VARCAST) {
        form.of(guard(GUARD_IS_NUMBER_ARRAY, reference_at_pointer())).number = GET_Ca(word);
        return BUILT;
    }
    if(class_relations == nullptr) return NOT_BUILT;

    if(op == Opcode::CAST) {
        const Int class_address = GET_Da(word);
        if(class_address < 0 || class_address >= (Int) vm.mf.classes) return NOT_BUILT;
        form.of(guard(GUARD_IS_OF_CLASS, reference_at_pointer())).number = class_address;
        return BUILT;
    }
    const value_id made = make(IS_OF_TYPE, WHOLE, reference_at_pointer());
    form.of(made).number = second_word();
    number_to_register(GET_Da(word), made);
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
