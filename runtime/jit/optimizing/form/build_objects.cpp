//
// THE INSTRUCTION FAMILIES: fields, elements, references (form_builder.h).
//
// The bytecode raises an exception for a null object and for a position outside an array. The form does not raise:
// it GUARDS. Where the guard does not hold the optimized code falls back, and the first compiler's code runs the
// instruction and raises as it always did.
//
// These instructions also leave the object pointer somewhere (as the interpreter's handlers do: virtual_machine.cpp,
// "the slot forms"). Nothing built so far reads it, but a frame state says where it is.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../memory/sharp_object.h"

namespace optimizing {

/**
 *      GETF_S d, object, field     fp[d] = (fp[object].obj).<number field>
 *      PUTF_S object, field, v     (fp[object].obj).<number field> = fp[v]
 *      GETOBJ_S d, object, field   fp[d].obj = (fp[object].obj).<reference field>
 *      PUTOBJ_S object, field, v   (fp[object].obj).<reference field> = fp[v].obj      and the collector is told
 * A number field is counted in units of its own size, and its kind is where the operands' signs would be
 * (opcode_macros.h, field_kind_arg); a reference field is counted in words.
 */
form_builder::built form_builder::build_slot_fields() {
    if(op == Opcode::GETF_S || op == Opcode::PUTF_S) {
        const int kind = (int) ((word >> 8u) & 7u);
        const int first = (int) ((word >> 11u) & BA_MAX), second = (int) ((word >> 18u) & BA_MAX), third = (int) ((word >> 25u) & BA_MAX);
        const int object_slot = op == Opcode::GETF_S ? second : first;
        const int field = op == Opcode::GETF_S ? third : second;

        const value_id object = not_null(reference_in_slot(object_slot));
        value_id made;
        if(op == Opcode::GETF_S) {
            made = make(READ_FIELD, WHOLE, object);
            number_to_slot(first, made);
        } else {
            made = make(WRITE_FIELD, NO_VALUE, object, read(number_slot(third)));
        }
        form.of(made).number = (int64_t) field * field_size(kind);
        form.of(made).detail = kind;
        point_at_slot(object_slot);
        return BUILT;
    }

    const int first = GET_Ba(word), second = GET_Bb(word), third = GET_Bc(word);
    if(op == Opcode::GETOBJ_S) {
        const value_id object = not_null(reference_in_slot(second));
        const value_id made = make(READ_REFERENCE_FIELD, REFERENCE, object);
        form.of(made).number = (int64_t) third * 8;
        reference_to_slot(first, made);
        point_at_slot(second);
        return BUILT;
    }

    // PUTOBJ_S
    const value_id object = not_null(reference_in_slot(first));
    const value_id made = make(WRITE_REFERENCE_FIELD, NO_VALUE, object, reference_in_slot(third));
    form.of(made).number = (int64_t) second * 8;
    place field;
    field.where = place::IN_FIELD;
    field.number = (int64_t) second * 8;
    field.object = object;
    point_at(field);
    return BUILT;
}

/**
 *      ALOAD8_S d, array, index    fp[d] = array[index], an array of numbers   (U8 16 U16 32 U32 64)
 *      ASTORE8_S array, index, v   array[index] = fp[v]                        (16 32 64)
 *      AGETOBJ_S d, array, index   fp[d].obj = array[index], an array of references
 * The array is fp[array].obj. It must be there, hold numbers (the first two), and have the position: three guards -
 * none when the compiler proved them (element_is_proven).
 */
form_builder::built form_builder::build_slot_elements() {
    const int first = GET_Ba(word), second = GET_Bb(word), third = GET_Bc(word);
    const bool store = op >= Opcode::ASTORE8_S && op <= Opcode::ASTORE64_S;
    const bool of_references = op == Opcode::AGETOBJ_S;
    const int array_slot = store ? first : second;
    const int index_slot = store ? second : third;

    const value_id array = reference_in_slot(array_slot);
    const value_id index = whole_in_slot(index_slot);
    if(!element_is_proven) {
        guard(of_references ? GUARD_NOT_NULL : GUARD_HOLDS_NUMBERS, array);
        const value_id length = make(LENGTH_OF, WHOLE, array);
        form.of(length).number = 1;             // (the array is there: the guard said so)
        guard(GUARD_INSIDE, index, length);
    }
    point_at_slot(array_slot);

    if(of_references) {
        reference_to_slot(first, make(READ_REFERENCE_ELEMENT, REFERENCE, array, index));
        return BUILT;
    }

    int bits;
    bool with_sign = false;
    switch(op) {
        case Opcode::ALOAD8_S:   bits = 8;  with_sign = true; break;
        case Opcode::ALOADU8_S:  case Opcode::ASTORE8_S:  bits = 8;  break;
        case Opcode::ALOAD16_S:  bits = 16; with_sign = true; break;
        case Opcode::ALOADU16_S: case Opcode::ASTORE16_S: bits = 16; break;
        case Opcode::ALOAD32_S:  bits = 32; with_sign = true; break;
        case Opcode::ALOADU32_S: case Opcode::ASTORE32_S: bits = 32; break;
        default:                 bits = 64; break;
    }

    value_id made;
    if(store) {
        made = make(WRITE_ELEMENT, NO_VALUE, array, index, read(number_slot(third)));
    } else {
        made = make(READ_ELEMENT, WHOLE, array, index);
        number_to_slot(first, made);
    }
    form.of(made).detail = bits;
    form.of(made).number = with_sign ? 1 : 0;
    return BUILT;
}

/**
 *      ATOMIC_S d, cell, step; first, second       fp[d] = one step on the atomic number in fp[cell].obj (opcode.h)
 * The step tests its cell itself (null, or an array without an item: it falls back before anything is done), so it
 * has a frame state. Only the x86-64 writer writes it yet: on the others the first compiler's code goes on from here.
 */
form_builder::built form_builder::build_atomic_step() {
#ifdef SHARP_OPTIMIZING_X64
    const int into = GET_Ba(word), step = GET_Bc(word);
    const uint32_t values = (uint32_t) second_word();
    const value_id cell = reference_in_slot(GET_Bb(word));
    const value_id made = make(ATOMIC_STEP, WHOLE, cell, whole_in_slot(GET_Ba(values)), whole_in_slot(GET_Bb(values)));
    form.of(made).detail = step;
    form.of(made).state = state_here();
    if(into >= 0) number_to_slot(into, made);
    return BUILT;
#else
    return NOT_BUILT;
#endif
}

/**
 *      ISNULL_S d, a       fp[d] = fp[a].obj is null
 *      MOVOBJ_S d, a       fp[d].obj = fp[a].obj
 *      SIZEOF_S d, a, 1    fp[d] = how many elements the array fp[a].obj has, 0 for null
 *                          (without the 1 it may be an object, whose fields are counted: not built yet)
 *      CLASSOF_S d; a      fp[d] = the number of the class of fp[a].obj, -1 when it has none
 */
form_builder::built form_builder::build_slot_references() {
    const int d = GET_Ba(word), a = GET_Bb(word);
    if(op == Opcode::ISNULL_S) { number_to_slot(d, make(IS_NULL, WHOLE, reference_in_slot(a))); return BUILT; }
    if(op == Opcode::MOVOBJ_S) { reference_to_slot(d, reference_in_slot(a)); return BUILT; }
    if(op == Opcode::SIZEOF_S) {
        if(GET_Bc(word) != 1) return NOT_BUILT;
        number_to_slot(d, make(LENGTH_OF, WHOLE, reference_in_slot(a)));
        return BUILT;
    }
    // CLASSOF_S: d is the instruction's one operand, a the second word
    number_to_slot(GET_Da(word), make(CLASS_OF, WHOLE, reference_in_slot(second_word())));
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
