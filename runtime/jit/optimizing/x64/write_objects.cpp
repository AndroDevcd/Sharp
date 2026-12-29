//
// FIELDS, ELEMENTS, GUARDS (code_writer.h). In the comments v is the value the operation makes, a, b, c its inputs.
//
// WHERE THINGS ARE IN AN OBJECT (memory/sharp_object.h, object_layout)
//      an instance             its fields from byte 8 (OBJECT_FIELDS_OFFSET)
//      an array                how many elements at byte 8, 32 bits (OBJECT_COUNT_OFFSET); the elements from byte 16
//                              (OBJECT_ELEMENTS_OFFSET), each as wide as the instruction says
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../../memory/sharp_object.h"
#include "../../../interrupts/atomics.h"
#include "../../../virtual_machine.h"
#include "../../../multitasking/thread/sharp_thread.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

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
 * holds. Falling back is always allowed - the first compiler's code runs the instruction itself - so a program must
 * give the same answers; and the pieces that fall back, which a guard that holds never reaches, get run.
 *
 *      if(--guards_until_one_fails == 0) { guards_until_one_fails = n;  fall back (not counted against the code); }
 * Written in front of a guard. Nothing is written without the setting (the VM people run never has it).
 */
void code_writer::fall_back_now_and_then(int state) {
    static const char *setting = DEBUG_VM_SETTING("SHARP_OPTIMIZE_FALL_BACK");
    static int32_t guards_until_one_fails = setting != nullptr ? atoi(setting) : 0;
    if(setting == nullptr || atoi(setting) <= 0) return;

    Label holds = a.newLabel();
    a.mov(rax, (uint64_t) &guards_until_one_fails);
    a.dec(x86::dword_ptr(rax));
    a.jnz(holds);
    a.mov(x86::dword_ptr(rax), atoi(setting));
    a.jmp(fall_back_at(state, false));
    a.bind(holds);
}

/**
 * result = the `bits` wide number at `from`, made 64 bits wide with its sign or without.
 */
static void read_narrow(x86::Assembler &a, whole_register result, x86::Mem from, int bits, bool with_sign) {
    from.setSize((uint32_t) bits / 8);
    if(bits == 64) a.mov(result, from);
    else if(bits == 32 && with_sign) a.movsxd(result, from);
    else if(bits == 32) a.mov(result.r32(), from);
    else if(with_sign) a.movsx(result, from);
    else a.movzx(result.r32(), from);
}

/**
 * The `bits` wide place at `to` = the low bits of `value`: the number itself in the instruction when it is a small
 * constant, else from the register the value is in (`scratch`, when it had to be read).
 */
void code_writer::store_narrow(x86::Mem to, value_id value, int bits, whole_register scratch) {
    to.setSize((uint32_t) bits / 8);
    if(fits_in_32_bits(value)) {
        const int64_t number = form.of(value).kind == NULL_REFERENCE ? 0 : form.of(value).number;
        // (cut here to the width: the instruction takes the number with its sign)
        a.mov(to, Imm(bits == 8 ? (int64_t) (int8_t) number : bits == 16 ? (int64_t) (int16_t) number : number));
        return;
    }
    if(bits == 64 && layout.of(value).where == location::DECIMAL_REGISTER) {       // (a decimal: straight from its register)
        a.movsd(to, decimal_in(value, xmm0));
        return;
    }
    const whole_register from = whole_in(value, scratch);
    if(bits == 64) a.mov(to, from);
    else if(bits == 32) a.mov(to, from.r32());
    else if(bits == 16) a.mov(to, from.r16());
    else a.mov(to, from.r8());
}

static int bits_of_field(int kind) { return field_size(kind) * 8; }
static bool field_has_sign(int kind) { return kind == FK_INT8 || kind == FK_INT16 || kind == FK_INT32; }

/**
 * v = the 64 bits at `from`, for a value that is a decimal (a number only ever read as one:
 * passes/keep_decimals_decimal.cpp): read straight into a decimal register.
 */
void code_writer::read_decimal(value_id id, x86::Mem from) {
    from.setSize(8);
    const decimal_register result = decimal_result(id, xmm0);
    a.movsd(result, from);
    keep_decimal_result(id, result);
}

/**
 *      v = a.<number field>;           the field at byte `number`, as wide as its kind says
 */
void code_writer::write_read_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register object = whole_in(o.inputs[0], rax);
    const x86::Mem field = x86::ptr(object, OBJECT_FIELDS_OFFSET + (int32_t) o.number);
    if(o.gives == DECIMAL) { read_decimal(id, field); return; }
    const whole_register result = whole_result(id, rax);
    read_narrow(a, result, field, bits_of_field(o.detail), field_has_sign(o.detail));
    keep_whole_result(id, result);
}

/**
 *      a.<number field> = b;           cut to the field's width (a decimal goes in as its 64 bits)
 */
void code_writer::write_write_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register object = whole_in(o.inputs[0], rax);
    store_narrow(x86::ptr(object, OBJECT_FIELDS_OFFSET + (int32_t) o.number), o.inputs[1], bits_of_field(o.detail), rdx);
}

/**
 *      v = a.<reference field>;        the field at byte `number`
 */
void code_writer::write_read_reference_field(value_id id) {
    const operation &o = form.of(id);
    const whole_register object = whole_in(o.inputs[0], rax);
    const whole_register result = whole_result(id, rax);
    a.mov(result, x86::qword_ptr(object, OBJECT_FIELDS_OFFSET + (int32_t) o.number));
    keep_whole_result(id, result);
}

/**
 *      v = a == null ? 0 : a->count;           (number != 0: a is known to be there, no test)
 */
void code_writer::write_length_of(value_id id) {
    const operation &o = form.of(id);
    const whole_register array = whole_in(o.inputs[0], rax);
    const whole_register result = whole_result(id, rdx);

    if(o.number != 0) {
        a.mov(result.r32(), x86::dword_ptr(array, OBJECT_COUNT_OFFSET));
    } else {
        Label none = a.newLabel();
        // (the result may be in the array's own register: then a null array is the 0 already)
        if(result.id() != array.id()) a.xor_(result.r32(), result.r32());
        a.test(array, array);
        a.jz(none);
        a.mov(result.r32(), x86::dword_ptr(array, OBJECT_COUNT_OFFSET));
        a.bind(none);
    }
    keep_whole_result(id, result);
}

/**
 * Where element `index` of `array` is, the elements being `bytes` wide: array + 16 + index * bytes.
 * The two scratch registers are for an array or an index that lives in memory.
 */
x86::Mem code_writer::element_of(value_id array, value_id index, int bytes, whole_register index_scratch, whole_register array_scratch) {
    const whole_register base = whole_in(array, array_scratch);
    if(fits_in_32_bits(index))
        return x86::ptr(base, OBJECT_ELEMENTS_OFFSET + (int32_t) form.of(index).number * bytes);
    const whole_register position = whole_in(index, index_scratch);
    const uint32_t shift = bytes == 8 ? 3 : bytes == 4 ? 2 : bytes == 2 ? 1 : 0;
    return x86::ptr(base, position, shift, OBJECT_ELEMENTS_OFFSET);
}

/**
 *      v = a[b];           an array of numbers `detail` bits wide (number != 0: with their sign)
 */
void code_writer::write_read_element(value_id id) {
    const operation &o = form.of(id);
    const x86::Mem element = element_of(o.inputs[0], o.inputs[1], o.detail / 8, rdx, rax);
    if(o.gives == DECIMAL) { read_decimal(id, element); return; }
    const whole_register result = whole_result(id, rax);
    read_narrow(a, result, element, o.detail, o.number != 0);
    keep_whole_result(id, result);
}

/**
 *      a[b] = c;           cut to `detail` bits
 */
void code_writer::write_write_element(value_id id) {
    const operation &o = form.of(id);
    const x86::Mem element = element_of(o.inputs[0], o.inputs[1], o.detail / 8, rdx, rax);
    store_narrow(element, o.inputs[2], o.detail, rcx);
}

/**
 *      v = one step on the atomic number in item 0 of array a, with the values b and c       (ATOMIC_STEP, form.h)
 *
 *      if(a == null || a has no item) fall back;       the first compiler's code raises what there is to raise
 *      load                mov  rax, [item]
 *      store, exchange     xchg [item], rax                (an xchg with memory locks by itself)
 *      compare_and_set     lock cmpxchg [item], c          (rax: the expected value b; "equal": it was)
 *      add                 lock xadd [item], rax           (rax: the value before)
 */
void code_writer::write_atomic_step(value_id id) {
    const operation &o = form.of(id);
    const Label back = fall_back_at(o.state);

    const whole_register cell = whole_in(o.inputs[0], rdx);
    a.test(cell, cell);
    a.jz(back);
    a.cmp(x86::dword_ptr(cell, OBJECT_COUNT_OFFSET), 0);
    a.je(back);
    const x86::Mem item = x86::qword_ptr(cell, OBJECT_ELEMENTS_OFFSET);

    switch(o.detail) {
        case step_load:
            a.mov(rax, item);
            break;
        case step_store: case step_exchange: {
            const whole_register value = whole_in(o.inputs[1], rax);
            if(value.id() != rax.id()) a.mov(rax, value);
            a.xchg(item, rax);
            if(o.detail == step_store) a.xor_(x86::eax, x86::eax);
            break;
        }
        case step_compare_and_set: {
            const whole_register wanted = whole_in(o.inputs[2], rcx);
            const whole_register expected = whole_in(o.inputs[1], rax);
            if(expected.id() != rax.id()) a.mov(rax, expected);
            a.lock().cmpxchg(item, wanted);
            a.sete(x86::al);
            a.movzx(x86::eax, x86::al);
            break;
        }
        case step_add: {
            const whole_register amount = whole_in(o.inputs[1], rax);
            if(amount.id() != rax.id()) a.mov(rax, amount);
            a.mov(rcx, rax);
            a.lock().xadd(item, rax);
            a.add(rax, rcx);
            break;
        }
        default:            // a step that is none: the first compiler's code asks the runtime, which raises
            a.jmp(back);
            break;
    }
    set_whole(id, rax);
}

/**
 *      v = a[b];           an array of references
 */
void code_writer::write_read_reference_element(value_id id) {
    const operation &o = form.of(id);
    const x86::Mem element = element_of(o.inputs[0], o.inputs[1], 8, rdx, rax);
    const whole_register result = whole_result(id, rax);
    a.mov(result, element);
    keep_whole_result(id, result);
}

/**
 *      v = vm.staticHeap[class `number`].o;        the object that holds the class's static fields
 */
void code_writer::write_statics_of(value_id id) {
    const whole_register result = whole_result(id, rax);
    a.mov(result, (uint64_t) (vm.staticHeap + form.of(id).number));
    a.mov(result, x86::qword_ptr(result));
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
        const whole_register position = whole_in(o.inputs[0], rax);
        a.emit(x86::Inst::kIdCmp, position, whole_operand(o.inputs[1], rdx));
        a.jae(back);
        return;
    }
    const whole_register tested = whole_in(o.inputs[0], rax);
    a.test(tested, tested);
    a.jz(back);
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
