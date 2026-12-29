//
// FIELDS, ELEMENTS, GUARDS (code_writer.h).
//
// An object looks the same on every machine (memory/sharp_object.h): 8 bytes of header, a field or an element of
// references 8 bytes wide. Only the address in it is 4 bytes here - a reference is read and written as one word, and
// nothing reads the other four.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"
#include "../../../multitasking/thread/sharp_thread.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

/**
 * The label of frame state `state`'s way back to the first compiler's code (write_fall_backs writes it).
 * counted = false: the fall back is no fault of this code (a SAFE_POINT's) and is not counted against it.
 */
int code_writer::fall_back_at(int state, bool counted) {
    fall_back_wanted[(size_t) state] = true;
    return counted ? fall_back_labels[(size_t) state] : quiet_fall_back_labels[(size_t) state];
}

/**
 * THE DEBUG VM, FOR TESTING: SHARP_OPTIMIZE_FALL_BACK=n makes every n-th guard that is reached fall back although it
 * holds (x64/write_objects.cpp says why that is always allowed, and what it is for).
 *
 *      if(--guards_until_one_fails == 0) { guards_until_one_fails = n;  fall back (not counted against the code); }
 * Written in front of a guard. Nothing is written without the setting (the VM people run never has it).
 */
void code_writer::fall_back_now_and_then(int state) {
    static const char *setting = DEBUG_VM_SETTING("SHARP_OPTIMIZE_FALL_BACK");
    static int32_t guards_until_one_fails = setting != nullptr ? atoi(setting) : 0;
    if(setting == nullptr || atoi(setting) <= 0) return;

    const int holds = a.new_label();
    a.constant(TEMP, (uint32_t) (uintptr_t) &guards_until_one_fails);
    a.memory(true, false, ADDRESS, TEMP, 0);
    a.data_constant(as::ALWAYS, as::O_SUB, true, ADDRESS, ADDRESS, 1);
    a.memory(false, false, ADDRESS, TEMP, 0);
    a.branch_to(as::C_NE, holds);
    a.constant(ADDRESS, (uint32_t) atoi(setting));
    a.memory(false, false, ADDRESS, TEMP, 0);
    a.branch_to(as::ALWAYS, fall_back_at(state, false));
    a.place_label(holds);
}

/** result = the `bits` wide number at base + offset, made 64 bits wide with its sign or without */
void code_writer::read_narrow(pair result, int base, int32_t offset, int bits, bool with_sign) {
    if(bits == 64) { read_pair(result, base, offset); return; }
    if(bits == 32) {
        read_word(result.low, base, offset);
    } else if(bits == 16) {
        const int from = reach(base, offset, 255);
        a.memory_half(true, with_sign ? 3 : 1, result.low, from, offset);
    } else if(with_sign) {
        const int from = reach(base, offset, 255);
        a.memory_half(true, 2, result.low, from, offset);
    } else {
        const int from = reach(base, offset, 4095);
        a.memory(true, true, result.low, from, offset);
    }
    if(with_sign) a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, result.low, as::ASR, 31);
    else a.constant(result.high, 0);
}

/** the `bits` wide place at base + offset = the low bits of `from` (below 64 bits: only from.low is read) */
void code_writer::store_narrow(int base, int32_t offset, pair from, int bits) {
    if(bits == 64) { write_pair(from, base, offset); return; }
    if(bits == 32) { write_word(from.low, base, offset); return; }
    if(bits == 16) {
        const int to = reach(base, offset, 255);
        a.memory_half(false, 1, from.low, to, offset);
        return;
    }
    const int to = reach(base, offset, 4095);
    a.memory(false, true, from.low, to, offset);
}

static int bits_of_field(int kind) { return field_size(kind) * 8; }
static bool field_has_sign(int kind) { return kind == FK_INT8 || kind == FK_INT16 || kind == FK_INT32; }

/**
 *      v = a.<number field>;           the field at byte `number`, as wide as its kind says
 * (a value that is a decimal - a number only ever read as one, passes/keep_decimals_decimal.cpp - is read straight
 *  into a decimal register)
 */
void code_writer::write_read_field(value_id id) {
    const operation &o = form.of(id);
    const int object = low_in(o.inputs[0], A.low);
    const int32_t field = (int32_t) (OBJECT_FIELDS_OFFSET + o.number);
    if(o.gives == DECIMAL) {
        const int result = decimal_result(id, D0);
        read_decimal(result, object, field);
        keep_decimal_result(id, result);
        return;
    }
    const pair result = whole_result(id, A);
    read_narrow(result, object, field, bits_of_field(o.detail), field_has_sign(o.detail));
    keep_whole_result(id, result);
}

/**
 *      a.<number field> = b;           cut to the field's width (a decimal goes in as its 64 bits)
 */
void code_writer::write_write_field(value_id id) {
    const operation &o = form.of(id);
    const int bits = bits_of_field(o.detail);
    const int object = low_in(o.inputs[0], A.low);
    const int32_t field = (int32_t) (OBJECT_FIELDS_OFFSET + o.number);
    if(bits == 64 && layout.of(o.inputs[1]).where == location::DECIMAL_REGISTER) {
        write_decimal(decimal_in(o.inputs[1], D0), object, field);
        return;
    }
    const pair value = bits == 64 ? whole_in(o.inputs[1], B) : pair{ low_in(o.inputs[1], B.low), B.high };
    store_narrow(object, field, value, bits);
}

/**
 *      v = a.<reference field>;        the field at byte `number`
 */
void code_writer::write_read_reference_field(value_id id) {
    const operation &o = form.of(id);
    const int object = low_in(o.inputs[0], A.low);
    const int result = low_result(id, A.low);
    read_word(result, object, (int32_t) (OBJECT_FIELDS_OFFSET + o.number));
    keep_reference_result(id, result);
}

/**
 *      v = a == null ? 0 : a->count;           (number != 0: a is known to be there, no test)
 */
void code_writer::write_length_of(value_id id) {
    const operation &o = form.of(id);
    const int array = low_in(o.inputs[0], A.low);
    const pair result = whole_result(id, B);

    if(o.number != 0) {
        read_word(result.low, array, OBJECT_COUNT_OFFSET);
    } else {
        const int none = a.new_label();
        a.constant(TEMP, 0);            // (through TEMP: the result may be in the array's own register)
        a.data_constant(as::ALWAYS, as::O_CMP, true, 0, array, 0);
        a.branch_to(as::C_EQ, none);
        a.memory(true, false, TEMP, array, OBJECT_COUNT_OFFSET);
        a.place_label(none);
        a.move(result.low, TEMP);
    }
    a.constant(result.high, 0);
    keep_whole_result(id, result);
}

/**
 * Where element `index` of `array` is, the elements being `bytes` wide: array + 16 + index * bytes - the register
 * to reach it from, and `offset` from that. An index that is a constant: array + what it comes to. Else
 *      ADDRESS = array + (index << what the width says);       and the element is 16 from there
 * Uses TEMP and ADDRESS - never A or B, where the caller may have the value it stores.
 */
int code_writer::element_of(value_id array, value_id index, int bytes, int32_t &offset) {
    if(layout.of(index).where == location::CONSTANT && form.of(index).kind == WHOLE_CONSTANT
       && form.of(index).number >= 0 && form.of(index).number < 0x1000000) {
        offset = (int32_t) (OBJECT_ELEMENTS_OFFSET + form.of(index).number * bytes);
        return low_in(array, ADDRESS);
    }
    // (the index first: reading it from a far place uses ADDRESS, where the array may be read into next)
    const int position = low_in(index, TEMP);
    const int base = low_in(array, ADDRESS);
    a.data(as::ALWAYS, as::O_ADD, false, ADDRESS, base, position, as::LSL, bytes == 8 ? 3 : bytes == 4 ? 2 : bytes == 2 ? 1 : 0);
    offset = OBJECT_ELEMENTS_OFFSET;
    return ADDRESS;
}

/**
 *      v = a[b];           an array of numbers `detail` bits wide (number != 0: with their sign)
 */
void code_writer::write_read_element(value_id id) {
    const operation &o = form.of(id);
    int32_t offset = 0;
    const int base = element_of(o.inputs[0], o.inputs[1], o.detail / 8, offset);
    if(o.gives == DECIMAL) {
        const int result = decimal_result(id, D0);
        read_decimal(result, base, offset);
        keep_decimal_result(id, result);
        return;
    }
    const pair result = whole_result(id, A);
    read_narrow(result, base, offset, o.detail, o.number != 0);
    keep_whole_result(id, result);
}

/**
 *      a[b] = c;           cut to `detail` bits
 * (the value is read first, into B: the element's address is the last thing worked out - it uses TEMP and ADDRESS)
 */
void code_writer::write_write_element(value_id id) {
    const operation &o = form.of(id);
    int32_t offset = 0;
    if(o.detail == 64 && layout.of(o.inputs[2]).where == location::DECIMAL_REGISTER) {
        const int value = decimal_in(o.inputs[2], D0);
        const int base = element_of(o.inputs[0], o.inputs[1], 8, offset);
        write_decimal(value, base, offset);
        return;
    }
    const pair value = o.detail == 64 ? whole_in(o.inputs[2], B) : pair{ low_in(o.inputs[2], B.low), B.high };
    const int base = element_of(o.inputs[0], o.inputs[1], o.detail / 8, offset);
    store_narrow(base, offset, value, o.detail);
}

/**
 *      v = a[b];           an array of references
 */
void code_writer::write_read_reference_element(value_id id) {
    const operation &o = form.of(id);
    int32_t offset = 0;
    const int base = element_of(o.inputs[0], o.inputs[1], 8, offset);
    const int result = low_result(id, A.low);
    read_word(result, base, offset);
    keep_reference_result(id, result);
}

/**
 *      v = vm.staticHeap[class `number`].o;        the object that holds the class's static fields
 */
void code_writer::write_statics_of(value_id id) {
    const int result = low_result(id, A.low);
    a.constant(TEMP, (uint32_t) (uintptr_t) (vm.staticHeap + form.of(id).number));
    a.memory(true, false, result, TEMP, 0);
    keep_reference_result(id, result);
}

/**
 *      GUARD_NOT_NULL a        if(a == null) fall back;        (GUARD_HOLDS_NUMBERS: the same test - the first
 *      GUARD_NOT_ZERO a        if(a == 0) fall back;            compiler's code asks no more of an array either)
 *      GUARD_INSIDE a, b       if(!(0 <= a < b)) fall back;    one comparison over both halves: as numbers without
 *                                                              a sign, a negative a is larger than any b
 */
void code_writer::write_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const int back = fall_back_at(o.state);

    if(o.kind == GUARD_INSIDE) {
        uint32_t small = 0;
        const bool bound_is_small = is_small_number(o.inputs[1], small);
        const pair index = whole_in(o.inputs[0], A);
        if(bound_is_small) {
            a.data_constant(as::ALWAYS, as::O_CMP, true, 0, index.low, small);
            a.data_constant(as::ALWAYS, as::O_SBC, true, TEMP, index.high, 0);
        } else {
            const pair bound = whole_in(o.inputs[1], B);
            a.data(as::ALWAYS, as::O_CMP, true, 0, index.low, bound.low);
            a.data(as::ALWAYS, as::O_SBC, true, TEMP, index.high, bound.high);
        }
        a.branch_to(as::C_HS, back);
        return;
    }
    if(o.kind == GUARD_NOT_ZERO) {
        const pair tested = whole_in(o.inputs[0], A);
        a.data(as::ALWAYS, as::O_ORR, true, TEMP, tested.low, tested.high);
    } else {
        a.data_constant(as::ALWAYS, as::O_CMP, true, 0, low_in(o.inputs[0], A.low), 0);
    }
    a.branch_to(as::C_EQ, back);
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
