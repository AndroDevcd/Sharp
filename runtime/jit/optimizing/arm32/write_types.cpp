//
// WHAT CLASS AN OBJECT IS OF (code_writer.h): casts, `is`, the guard a guessed virtual call stands on; strings; the C
// library's math functions.
//
// THE FIRST 32 BITS OF AN OBJECT'S HEADER (memory/sharp_object.h) hold
//      the number of its class             the low 24 bits (OBJECT_CLASS_ID_MASK) - meaningful when it "has a class"
//      the type of its elements            type_class for an instance and for an array of a class
//      its kind                            instance, array of references, array of numbers, string ...
// An object HAS A CLASS when its elements are of a class, or it is a string (sharp_object::has_class).
//
// "IS OF CLASS c, OR OF A CLASS MADE FROM IT" is one bit of the table of class relations (types/sharp_class.h):
//      class_relations[c * class_relation_row_bytes]   bit (the object's class)
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../jit_runtime.h"
#include "../../../memory/sharp_object.h"
#include "../../../types/sharp_class.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include "../../../virtual_machine.h"
#include <cstring>

namespace optimizing {
namespace arm32 {

typedef assembler as;

/**
 *      if(!has_class(header)) goto none;
 * `header`: the first 32 bits of the object's header, kept. `scratch` and ADDRESS are used up.
 */
void code_writer::jump_unless_has_class(int header, int scratch, int none) {
    const int has = a.new_label();
    shift_right_to(scratch, header, OBJECT_ELEMENT_TYPE_SHIFT);
    mask_to(scratch, scratch, (uint32_t) OBJECT_ELEMENT_TYPE_MASK);
    compare_to(scratch, (uint32_t) type_class);
    a.branch_to(as::C_EQ, has);
    shift_right_to(scratch, header, OBJECT_KIND_SHIFT);
    mask_to(scratch, scratch, (uint32_t) OBJECT_KIND_MASK);
    compare_to(scratch, (uint32_t) object_kind::string);
    a.branch_to(as::C_NE, none);
    a.place_label(has);
}

/**
 *      TEMP = bit `of_class` of the row of class `row` in the table of class relations: 1 or 0
 * `of_class`: the register a class's number is in, kept. ADDRESS is used up.
 */
void code_writer::class_relation_bit(int64_t row, int of_class) {
    a.constant(ADDRESS, (uint32_t) (uintptr_t) (class_relations + (size_t) row * class_relation_row_bytes));
    a.data(as::ALWAYS, as::O_MOV, false, TEMP, 0, of_class, as::LSR, 3);            // which byte
    a.memory_indexed(true, true, TEMP, ADDRESS, TEMP, 0);
    a.data_constant(as::ALWAYS, as::O_AND, false, ADDRESS, of_class, 7);            // which bit of it
    a.data_shifted_by_register(as::ALWAYS, as::O_MOV, TEMP, TEMP, as::LSR, ADDRESS);
    a.data_constant(as::ALWAYS, as::O_AND, false, TEMP, TEMP, 1);
}

/**
 *      GUARD_IS_OF_CLASS a     if(a == null || !has_class(a) || !(a's class is `number` or made from it)) fall back;
 *      GUARD_IS_EXACTLY a      if(a == null || !has_class(a) || a's class != `number`) fall back;
 */
void code_writer::write_class_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const int back = fall_back_at(o.state);
    const int object = low_in(o.inputs[0], A.low);

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, object, 0);
    a.branch_to(as::C_EQ, back);
    a.memory(true, false, B.low, object, OBJECT_CLASS_OFFSET);
    jump_unless_has_class(B.low, B.high, back);
    mask_to(B.low, B.low, (uint32_t) OBJECT_CLASS_ID_MASK);

    if(o.kind == GUARD_IS_EXACTLY) {
        compare_to(B.low, (uint32_t) o.number);
        a.branch_to(as::C_NE, back);
    } else {
        class_relation_bit(o.number, B.low);
        a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
        a.branch_to(as::C_EQ, back);
    }
}

/**
 *      GUARD_IS_NUMBER_ARRAY a     if(a == null || a is not an array of numbers || its element type != `number`) fall back;
 *
 * The kind and the element type stand in the same 32 bits of the header: both are cut out and compared at once.
 */
void code_writer::write_number_array_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const int back = fall_back_at(o.state);
    const int object = low_in(o.inputs[0], A.low);

    const uint32_t kind_and_type = (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT) | (OBJECT_ELEMENT_TYPE_MASK << OBJECT_ELEMENT_TYPE_SHIFT);
    const uint32_t wanted = ((uint32_t) object_kind::number_array << OBJECT_KIND_SHIFT) | ((uint32_t) o.number << OBJECT_ELEMENT_TYPE_SHIFT);

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, object, 0);
    a.branch_to(as::C_EQ, back);
    a.memory(true, false, B.low, object, OBJECT_CLASS_OFFSET);
    mask_to(B.low, B.low, kind_and_type);
    compare_to(B.low, wanted);
    a.branch_to(as::C_NE, back);
}

/**
 *      v = is_type(a, t);          (types/sharp_type.cpp)
 *
 *      a == null                   0
 *      an array of numbers         its element type == t
 *      an object with a class      a's class is t, or made from it         (t a class of the program; else 0)
 *      anything else               0
 */
void code_writer::write_is_of_type(value_id id) {
    const operation &o = form.of(id);
    const int done = a.new_label(), with_class = a.new_label(), no = a.new_label();
    const int object = low_in(o.inputs[0], A.low);

    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, object, 0);
    a.branch_to(as::C_EQ, no);
    a.memory(true, false, B.low, object, OBJECT_CLASS_OFFSET);
    shift_right_to(B.high, B.low, OBJECT_KIND_SHIFT);
    mask_to(B.high, B.high, (uint32_t) OBJECT_KIND_MASK);
    compare_to(B.high, (uint32_t) object_kind::number_array);
    a.branch_to(as::C_NE, with_class);
    shift_right_to(B.high, B.low, OBJECT_ELEMENT_TYPE_SHIFT);
    mask_to(B.high, B.high, (uint32_t) OBJECT_ELEMENT_TYPE_MASK);
    if(o.number < 0 || o.number > 0xFFFFFFFFll) {       // (no element type has such a number)
        a.branch_to(as::ALWAYS, no);
    } else {
        compare_to(B.high, (uint32_t) o.number);
        a.constant(A.low, 0);
        a.data_constant(as::C_EQ, as::O_MOV, false, A.low, 0, 1);
        a.branch_to(as::ALWAYS, done);
    }

    a.place_label(with_class);
    if(o.number >= 0 && o.number < (int64_t) vm.mf.classes) {
        jump_unless_has_class(B.low, B.high, no);
        mask_to(B.low, B.low, (uint32_t) OBJECT_CLASS_ID_MASK);
        class_relation_bit(o.number, B.low);
        a.move(A.low, TEMP);
        a.branch_to(as::ALWAYS, done);
    }
    a.place_label(no);
    a.constant(A.low, 0);
    a.place_label(done);
    a.constant(A.high, 0);
    set_whole(id, A);
}

/**
 * r0:r1 = function(a, b), a C++ function of the runtime that looks at one or two texts and may raise. The first
 * text is in r0 already, the second - when there is one - in r2. When the function raised the code falls back at
 * the operation's frame state: the first compiler's code runs the instruction again and the exception goes its way.
 */
void code_writer::ask_runtime_about_text(void *function, value_id id) {
    const operation &o = form.of(id);
    if(o.inputs[1] != NO_ID) a.move(as::R1, as::R2);
    call_cpp(function);
    jump_if_exception(fall_back_at(o.state, false));
}

/** if(the object whose header's first 32 bits are in `header` is no string) goto no_string;     (`header`, ADDRESS are used up) */
void code_writer::jump_unless_string(int header, int no_string) {
    mask_to(header, header, (uint32_t) (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT));
    compare_to(header, (uint32_t) ((uint32_t) object_kind::string << OBJECT_KIND_SHIFT));
    a.branch_to(as::C_NE, no_string);
}

/**
 *      v = a and b hold the same characters            (TEXT_SAME; null is a text of no characters)
 *
 * As the first compiler's code decides it, each step ending the matter when it can (a in r0, b in r2):
 *      the same object, or both null                       1
 *      one of them null                                    the runtime
 *      different lengths                                   0
 *      no characters                                       1
 *      up to 8 characters                                  the first 4 bytes of each and the next 4, the bytes behind
 *                                                          the end shifted out
 *      two strings with different hashes, both known       0
 *      anything else                                       the runtime (it compares the characters)
 */
void code_writer::write_text_same(value_id id) {
    const operation &o = form.of(id);
    const int same = a.new_label(), differ = a.new_label(), runtime = a.new_label(), longer = a.new_label(),
              more_than_four = a.new_label(), done = a.new_label();
    uint32_t eight = 8, four = 4;

    a.move(as::R0, low_in(o.inputs[0], as::R0));
    a.move(as::R2, low_in(o.inputs[1], as::R2));

    a.data(as::ALWAYS, as::O_CMP, true, 0, as::R0, as::R2);
    a.branch_to(as::C_EQ, same);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R0, 0);
    a.branch_to(as::C_EQ, runtime);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R2, 0);
    a.branch_to(as::C_EQ, runtime);
    a.memory(true, false, as::R1, as::R0, OBJECT_COUNT_OFFSET);
    a.memory(true, false, as::R3, as::R2, OBJECT_COUNT_OFFSET);
    a.data(as::ALWAYS, as::O_CMP, true, 0, as::R1, as::R3);
    a.branch_to(as::C_NE, differ);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R1, 0);
    a.branch_to(as::C_EQ, same);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R1, eight);
    a.branch_to(as::C_HI, longer);

    // r3 = what differs in the first 4 bytes, TEMP = in the next 4; r1 = the count of characters, 1 .. 8
    a.memory(true, false, TEMP, as::R0, OBJECT_ELEMENTS_OFFSET);
    a.memory(true, false, ADDRESS, as::R2, OBJECT_ELEMENTS_OFFSET);
    a.data(as::ALWAYS, as::O_EOR, false, as::R3, TEMP, ADDRESS);
    a.memory(true, false, TEMP, as::R0, OBJECT_ELEMENTS_OFFSET + 4);
    a.memory(true, false, ADDRESS, as::R2, OBJECT_ELEMENTS_OFFSET + 4);
    a.data(as::ALWAYS, as::O_EOR, false, TEMP, TEMP, ADDRESS);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R1, four);
    a.branch_to(as::C_HI, more_than_four);
    a.data_constant(as::ALWAYS, as::O_RSB, false, as::R1, as::R1, four);           // up to 4: the first word alone,
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, as::R1, as::LSL, 3);           // its top 8 * (4 - count) bits shifted out
    a.data_shifted_by_register(as::ALWAYS, as::O_MOV, as::R3, as::R3, as::LSL, as::R1);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R3, 0);
    a.branch_to(as::C_EQ, same);
    a.branch_to(as::ALWAYS, differ);
    a.place_label(more_than_four);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R3, 0);                    // more: the first word whole,
    a.branch_to(as::C_NE, differ);
    a.data_constant(as::ALWAYS, as::O_RSB, false, as::R1, as::R1, eight);          // the second without its top 8 * (8 - count) bits
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, as::R1, as::LSL, 3);
    a.data_shifted_by_register(as::ALWAYS, as::O_MOV, TEMP, TEMP, as::LSL, as::R1);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
    a.branch_to(as::C_EQ, same);
    a.branch_to(as::ALWAYS, differ);

    a.place_label(longer);
    a.memory(true, false, as::R3, as::R0, OBJECT_CLASS_OFFSET);
    jump_unless_string(as::R3, runtime);
    a.memory(true, false, as::R3, as::R2, OBJECT_CLASS_OFFSET);
    jump_unless_string(as::R3, runtime);
    a.memory(true, false, as::R3, as::R0, object_layout::hash);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R3, 0);
    a.branch_to(as::C_EQ, runtime);                 // (not worked out yet)
    a.memory(true, false, TEMP, as::R2, object_layout::hash);
    a.data(as::ALWAYS, as::O_CMP, true, 0, as::R3, TEMP);
    a.branch_to(as::C_EQ, runtime);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
    a.branch_to(as::C_EQ, runtime);

    a.place_label(differ);
    a.constant(as::R0, 0);
    a.branch_to(as::ALWAYS, done);
    a.place_label(same);
    a.constant(as::R0, 1);
    a.branch_to(as::ALWAYS, done);
    a.place_label(runtime);
    ask_runtime_about_text(reinterpret_cast<void*>(jit_rt_text_same), id);
    a.place_label(done);
    a.constant(as::R1, 0);
    set_whole(id, A);
}

/**
 *      v = the hash of the text in a                   (TEXT_HASH: what string.hash_code() gives)
 *
 * A string keeps its hash in its header once it is worked out (0: not yet): one read. The runtime works it out the
 * first time, and for null and for an object that is no string.
 */
void code_writer::write_text_hash(value_id id) {
    const operation &o = form.of(id);
    const int runtime = a.new_label(), kept = a.new_label(), done = a.new_label();

    a.move(as::R2, low_in(o.inputs[0], as::R2));
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R2, 0);
    a.branch_to(as::C_EQ, runtime);
    a.memory(true, false, as::R3, as::R2, OBJECT_CLASS_OFFSET);
    jump_unless_string(as::R3, runtime);
    a.memory(true, false, as::R0, as::R2, object_layout::hash);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R0, 0);
    a.branch_to(as::C_NE, kept);
    a.place_label(runtime);
    a.move(as::R0, as::R2);
    call_cpp(reinterpret_cast<void*>(jit_rt_text_hash));
    jump_if_exception(fall_back_at(o.state, false));
    a.branch_to(as::ALWAYS, done);
    a.place_label(kept);
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, as::R0, as::ASR, 31);          // (the kept hash is 32 bits with a sign)
    a.place_label(done);
    set_whole(id, A);
}

/**
 *      v = function `detail` of a, and of b for the functions of two numbers       (the C library's: sin, pow ...)
 *
 *      sqrt, the value without its sign    the processor's own instructions
 *      every other one                     d0 = jit_rt_math(a, b, which);          three decimals, on every system
 */
void code_writer::write_decimal_math(value_id id) {
    const operation &o = form.of(id);
    const int SQUARE_ROOT = 0xe, ABSOLUTE_VALUE = 0x11;         // (interrupts/native/math_functions.cpp)

    if(o.detail == SQUARE_ROOT || o.detail == ABSOLUTE_VALUE) {
        const int result = decimal_result(id, D0);
        const int from = decimal_in(o.inputs[0], D0);
        a.word(as::ALWAYS, (o.detail == SQUARE_ROOT ? 0x0EB10BC0u : 0x0EB00BC0u) | ((uint32_t) result << 12) | (uint32_t) from);
        keep_decimal_result(id, result);
        return;
    }

    a.decimal_move(D0, decimal_in(o.inputs[0], D0));
    if(o.inputs[1] != NO_ID) {
        a.decimal_move(D1, decimal_in(o.inputs[1], D1));
    } else {
        a.constant(TEMP, 0);
        a.decimal_from_halves(D1, TEMP, TEMP);
    }
    double which = (double) o.detail;
    uint64_t which_bits;
    memcpy(&which_bits, &which, sizeof(which_bits));
    whole_constant({ TEMP, ADDRESS }, which_bits);
    a.decimal_from_halves(D2, TEMP, ADDRESS);
    call_cpp(reinterpret_cast<void*>(jit_rt_math));

    const int result = decimal_result(id, D0);
    a.decimal_move(result, D0);
    keep_decimal_result(id, result);
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
