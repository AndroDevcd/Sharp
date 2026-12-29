//
// FIELDS, ELEMENTS, GUARDS (code_writer.h). In the comments v is the value the operation makes, a, b, c its inputs.
//
// WHERE THINGS ARE IN AN OBJECT (memory/sharp_object.h, object_layout)
//      an instance             its fields from byte 8 (OBJECT_FIELDS_OFFSET)
//      an array                how many elements at byte 8, 32 bits (OBJECT_COUNT_OFFSET); the elements from byte 16
//                              (OBJECT_ELEMENTS_OFFSET), each as wide as the instruction says
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../../memory/sharp_object.h"
#include "../../../virtual_machine.h"
#include "../../../multitasking/thread/sharp_thread.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

/**
 * The label of frame state `state`'s way back to the first compiler's code (write_fall_backs writes it).
 * counted = false: the fall back is no fault of this code (a SAFE_POINT's) and is not counted against it.
 */
Label code_writer::fall_back_at(int state, bool counted) {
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

    Label holds = a.newLabel();
    constant(x16, (uint64_t) (uintptr_t) &guards_until_one_fails);
    a.ldr(x17.w(), a64::ptr(x16));
    a.subs(x17.w(), x17.w(), Imm(1));
    a.str(x17.w(), a64::ptr(x16));
    a.b_ne(holds);
    constant(x17, (uint64_t) atoi(setting));
    a.str(x17.w(), a64::ptr(x16));
    a.b(fall_back_at(state, false));
    a.bind(holds);
}

/** result = the `bits` wide number at `from`, made 64 bits wide with its sign or without */
void code_writer::read_narrow(whole_register result, const a64::Mem &from, int bits, bool with_sign) {
    if(bits == 64) a.ldr(result, from);
    else if(bits == 32) { if(with_sign) a.ldrsw(result, from); else a.ldr(result.w(), from); }
    else if(bits == 16) { if(with_sign) a.ldrsh(result, from); else a.ldrh(result.w(), from); }
    else { if(with_sign) a.ldrsb(result, from); else a.ldrb(result.w(), from); }
}

/** the `bits` wide place at `to` = the low bits of `from` */
void code_writer::store_narrow(const a64::Mem &to, whole_register from, int bits) {
    if(bits == 64) a.str(from, to);
    else if(bits == 32) a.str(from.w(), to);
    else if(bits == 16) a.strh(from.w(), to);
    else a.strb(from.w(), to);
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
    const whole_register object = whole_in(o.inputs[0], x0);
    const int bits = bits_of_field(o.detail);
    const a64::Mem field = memory(object, OBJECT_FIELDS_OFFSET + o.number, bits / 8);
    if(o.gives == DECIMAL) {
        const decimal_register result = decimal_result(id, d0);
        a.ldr(result, field);
        keep_decimal_result(id, result);
        return;
    }
    const whole_register result = whole_result(id, x0);
    read_narrow(result, field, bits, field_has_sign(o.detail));
    keep_whole_result(id, result);
}

/**
 *      a.<number field> = b;           cut to the field's width (a decimal goes in as its 64 bits)
 */
void code_writer::write_write_field(value_id id) {
    const operation &o = form.of(id);
    const int bits = bits_of_field(o.detail);
    const whole_register object = whole_in(o.inputs[0], x0);
    // (the value first, into x9: the field's address may need x17, and must be the last thing worked out)
    if(bits == 64 && layout.of(o.inputs[1]).where == location::DECIMAL_REGISTER) {
        a.str(decimal_in(o.inputs[1], d0), memory(object, OBJECT_FIELDS_OFFSET + o.number, 8));
        return;
    }
    const whole_register value = whole_in(o.inputs[1], x9);
    store_narrow(memory(object, OBJECT_FIELDS_OFFSET + o.number, bits / 8), value, bits);
}

/**
 *      v = a.<reference field>;        the field at byte `number`
 */
void code_writer::write_read_reference_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register object = whole_in(o.inputs[0], x0);
    const whole_register result = whole_result(id, x0);
    a.ldr(result, memory(object, OBJECT_FIELDS_OFFSET + o.number, 8));
    keep_whole_result(id, result);
}

/**
 *      v = a == null ? 0 : a->count;           (number != 0: a is known to be there, no test)
 */
void code_writer::write_length_of(value_id id) {
    const operation &o = form.of(id);
    const whole_register array = whole_in(o.inputs[0], x0);
    const whole_register result = whole_result(id, x9);

    if(o.number != 0) {
        a.ldr(result.w(), a64::ptr(array, OBJECT_COUNT_OFFSET));
    } else {
        Label none = a.newLabel();
        constant(x16, 0);       // (through x16: the result may be in the array's own register)
        a.cbz(array, none);
        a.ldr(x16.w(), a64::ptr(array, OBJECT_COUNT_OFFSET));
        a.bind(none);
        a.mov(result, x16);
    }
    keep_whole_result(id, result);
}

/**
 * Where element `index` of `array` is, the elements being `bytes` wide: array + 16 + index * bytes.
 * An index that is a small number: in the instruction. Else the elements' start goes to x16 and the index is
 * scaled by the instruction. Uses x10 (an index from memory), x16, x17 - never x0 or x9.
 */
a64::Mem code_writer::element_of(value_id array, value_id index, int bytes) {
    const whole_register base = whole_in(array, x16);
    int64_t number = 0;
    if(is_small_number(index, number)) return memory(base, OBJECT_ELEMENTS_OFFSET + number * bytes, bytes);

    const whole_register position = whole_in(index, x10);
    a.add(x16, base, Imm(OBJECT_ELEMENTS_OFFSET));
    if(bytes == 1) return a64::ptr(x16, position);
    return a64::ptr(x16, position, a64::lsl(bytes == 8 ? 3u : bytes == 4 ? 2u : 1u));
}

/**
 *      v = a[b];           an array of numbers `detail` bits wide (number != 0: with their sign)
 */
void code_writer::write_read_element(value_id id) {
    const operation &o = form.of(id);
    const a64::Mem element = element_of(o.inputs[0], o.inputs[1], o.detail / 8);
    if(o.gives == DECIMAL) {
        const decimal_register result = decimal_result(id, d0);
        a.ldr(result, element);
        keep_decimal_result(id, result);
        return;
    }
    const whole_register result = whole_result(id, x0);
    read_narrow(result, element, o.detail, o.number != 0);
    keep_whole_result(id, result);
}

/**
 *      a[b] = c;           cut to `detail` bits
 * (the value is read first, into x9: the element's address is the last thing worked out - it may need x10, x16, x17)
 */
void code_writer::write_write_element(value_id id) {
    const operation &o = form.of(id);
    if(o.detail == 64 && layout.of(o.inputs[2]).where == location::DECIMAL_REGISTER) {
        const decimal_register value = decimal_in(o.inputs[2], d0);
        a.str(value, element_of(o.inputs[0], o.inputs[1], 8));
        return;
    }
    const whole_register value = whole_in(o.inputs[2], x9);
    store_narrow(element_of(o.inputs[0], o.inputs[1], o.detail / 8), value, o.detail);
}

/**
 *      v = a[b];           an array of references
 */
void code_writer::write_read_reference_element(value_id id) {
    const operation &o = form.of(id);
    const a64::Mem element = element_of(o.inputs[0], o.inputs[1], 8);
    const whole_register result = whole_result(id, x0);
    a.ldr(result, element);
    keep_whole_result(id, result);
}

/**
 *      v = vm.staticHeap[class `number`].o;        the object that holds the class's static fields
 */
void code_writer::write_statics_of(value_id id) {
    const whole_register result = whole_result(id, x0);
    constant(x16, (uint64_t) (uintptr_t) (vm.staticHeap + form.of(id).number));
    a.ldr(result, a64::ptr(x16));
    keep_whole_result(id, result);
}

/**
 *      GUARD_NOT_NULL a        if(a == null) fall back;        (GUARD_HOLDS_NUMBERS: the same test - the first
 *      GUARD_NOT_ZERO a        if(a == 0) fall back;            compiler's code asks no more of an array either)
 *      GUARD_INSIDE a, b       if(!(0 <= a < b)) fall back;    one comparison: as numbers without a sign, a
 *                                                              negative a is larger than any b
 */
void code_writer::write_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const Label back = fall_back_at(o.state);

    if(o.kind == GUARD_INSIDE) {
        compare_whole(o.inputs[0], o.inputs[1]);
        a.b_hs(back);
        return;
    }
    a.cbz(whole_in(o.inputs[0], x0), back);
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
