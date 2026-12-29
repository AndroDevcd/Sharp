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

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../jit_runtime.h"
#include "../../../memory/sharp_object.h"
#include "../../../types/sharp_class.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include "../../../virtual_machine.h"
#include <cstring>

using namespace asmjit;

namespace optimizing {
namespace arm64 {

/**
 *      if(!has_class(header)) goto none;
 * `header`: the first 32 bits of the object's header, kept. `scratch` and x16 are used up.
 */
void code_writer::jump_unless_has_class(whole_register header, whole_register scratch, const Label &none) {
    Label has = a.newLabel();
    a.lsr(scratch.w(), header.w(), Imm(OBJECT_ELEMENT_TYPE_SHIFT));
    constant(x16, (uint64_t) OBJECT_ELEMENT_TYPE_MASK);
    a.and_(scratch.w(), scratch.w(), x16.w());
    a.cmp(scratch.w(), Imm((int) type_class));
    a.b_eq(has);
    a.lsr(scratch.w(), header.w(), Imm(OBJECT_KIND_SHIFT));
    constant(x16, (uint64_t) OBJECT_KIND_MASK);
    a.and_(scratch.w(), scratch.w(), x16.w());
    a.cmp(scratch.w(), Imm((int) object_kind::string));
    a.b_ne(none);
    a.bind(has);
}

/**
 *      x16 = bit `of_class` of the row of class `row` in the table of class relations: 1 or 0
 * `of_class`: a class's number, kept. x17 and x10 are used up.
 */
static void class_relation_bit(a64::Assembler &a, int64_t row, const whole_register &of_class) {
    const uint64_t row_at = (uint64_t) (uintptr_t) (class_relations + (size_t) row * class_relation_row_bytes);
    a.movz(x17, Imm(row_at & 0xFFFF), Imm(0));
    for(int shift = 16; shift < 64; shift += 16) {
        if(((row_at >> shift) & 0xFFFF) != 0) a.movk(x17, Imm((row_at >> shift) & 0xFFFF), Imm(shift));
    }
    a.lsr(x16.w(), of_class.w(), Imm(3));               // which byte
    a.ldrb(x16.w(), a64::ptr(x17, x16));
    a.and_(x10.w(), of_class.w(), Imm(7));              // which bit of it
    a.lsr(x16.w(), x16.w(), x10.w());
    a.and_(x16.w(), x16.w(), Imm(1));
}

/**
 *      GUARD_IS_OF_CLASS a     if(a == null || !has_class(a) || !(a's class is `number` or made from it)) fall back;
 *      GUARD_IS_EXACTLY a      if(a == null || !has_class(a) || a's class != `number`) fall back;
 */
void code_writer::write_class_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const Label back = fall_back_at(o.state);
    const whole_register object = whole_in(o.inputs[0], x0);

    a.cbz(object, back);
    a.ldr(x9.w(), a64::ptr(object, OBJECT_CLASS_OFFSET));
    jump_unless_has_class(x9, x10, back);
    constant(x16, (uint64_t) OBJECT_CLASS_ID_MASK);
    a.and_(x9.w(), x9.w(), x16.w());

    if(o.kind == GUARD_IS_EXACTLY) {
        constant(x16, (uint64_t) o.number);
        a.cmp(x9.w(), x16.w());
        a.b_ne(back);
    } else {
        class_relation_bit(a, o.number, x9);
        a.cbz(x16.w(), back);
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
    const Label back = fall_back_at(o.state);
    const whole_register object = whole_in(o.inputs[0], x0);

    const uint32_t kind_and_type = (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT) | (OBJECT_ELEMENT_TYPE_MASK << OBJECT_ELEMENT_TYPE_SHIFT);
    const uint32_t wanted = ((uint32_t) object_kind::number_array << OBJECT_KIND_SHIFT) | ((uint32_t) o.number << OBJECT_ELEMENT_TYPE_SHIFT);

    a.cbz(object, back);
    a.ldr(x9.w(), a64::ptr(object, OBJECT_CLASS_OFFSET));
    constant(x16, kind_and_type);
    a.and_(x9.w(), x9.w(), x16.w());
    constant(x16, wanted);
    a.cmp(x9.w(), x16.w());
    a.b_ne(back);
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
    Label done = a.newLabel(), with_class = a.newLabel(), no = a.newLabel();
    const whole_register object = whole_in(o.inputs[0], x0);

    a.cbz(object, no);
    a.ldr(x9.w(), a64::ptr(object, OBJECT_CLASS_OFFSET));
    a.lsr(x10.w(), x9.w(), Imm(OBJECT_KIND_SHIFT));
    constant(x16, (uint64_t) OBJECT_KIND_MASK);
    a.and_(x10.w(), x10.w(), x16.w());
    a.cmp(x10.w(), Imm((int) object_kind::number_array));
    a.b_ne(with_class);
    a.lsr(x10.w(), x9.w(), Imm(OBJECT_ELEMENT_TYPE_SHIFT));
    constant(x16, (uint64_t) OBJECT_ELEMENT_TYPE_MASK);
    a.and_(x10.w(), x10.w(), x16.w());
    constant(x16, (uint64_t) o.number);
    a.cmp(x10, x16);
    a.cset(x0, Imm((uint32_t) a64::CondCode::kEQ));
    a.b(done);

    a.bind(with_class);
    if(o.number >= 0 && o.number < (int64_t) vm.mf.classes) {
        jump_unless_has_class(x9, x10, no);
        constant(x16, (uint64_t) OBJECT_CLASS_ID_MASK);
        a.and_(x9.w(), x9.w(), x16.w());
        class_relation_bit(a, o.number, x9);
        a.mov(x0, x16);
        a.b(done);
    }
    a.bind(no);
    constant(x0, 0);
    a.bind(done);
    set_whole(id, x0);
}

/**
 * x0 = function(a, b), a C++ function of the runtime that looks at one or two texts and may raise: the layout's
 * registers are saved around it, and when it raised the code falls back at the operation's frame state - the first
 * compiler's code runs the instruction again and the exception goes its way.
 */
void code_writer::ask_runtime_about_text(void *function, value_id id) {
    const operation &o = form.of(id);
    save_layout_registers();
    saved_whole(x0, o.inputs[0]);
    if(o.inputs[1] != NO_ID) saved_whole(a64::x1, o.inputs[1]);
    call_cpp(function);
    restore_layout_registers();
    a.ldr(x16, memory(THREAD, offsetof(sharp_thread, signal), 8));
    constant(x17, (uint64_t) 1 << tsig_except);
    a.tst(x16, x17);
    a.b_ne(fall_back_at(o.state, false));
}

/** if(the object whose header's first 32 bits are in `header` is no string) goto no_string;     (`header`, x17 are used up) */
static void jump_unless_string(a64::Assembler &a, const whole_register &header, const Label &no_string) {
    const uint32_t kind_bits = (uint32_t) (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT);
    const uint32_t string_bits = (uint32_t) ((uint32_t) object_kind::string << OBJECT_KIND_SHIFT);
    a.movz(x17, Imm(kind_bits & 0xFFFF), Imm(0));
    if((kind_bits >> 16) != 0) a.movk(x17, Imm(kind_bits >> 16), Imm(16));
    a.and_(header.w(), header.w(), x17.w());
    a.movz(x17, Imm(string_bits & 0xFFFF), Imm(0));
    if((string_bits >> 16) != 0) a.movk(x17, Imm(string_bits >> 16), Imm(16));
    a.cmp(header.w(), x17.w());
    a.b_ne(no_string);
}

/**
 *      v = a and b hold the same characters            (TEXT_SAME; null is a text of no characters)
 *
 * As the first compiler's code decides it, each step ending the matter when it can:
 *      the same object, or both null                       1
 *      one of them null                                    the runtime
 *      different lengths                                   0
 *      no characters                                       1
 *      up to 8 characters                                  one 8-byte read of each, the bytes behind the end shifted out
 *      two strings with different hashes, both known       0
 *      anything else                                       the runtime (it compares the characters)
 */
void code_writer::write_text_same(value_id id) {
    const operation &o = form.of(id);
    Label same = a.newLabel(), differ = a.newLabel(), runtime = a.newLabel(), longer = a.newLabel(), done = a.newLabel();

    const whole_register left = whole_in(o.inputs[0], x0);
    if(left.id() != x0.id()) a.mov(x0, left);
    const whole_register right = whole_in(o.inputs[1], x9);
    if(right.id() != x9.id()) a.mov(x9, right);

    a.cmp(x0, x9);
    a.b_eq(same);
    a.cbz(x0, runtime);
    a.cbz(x9, runtime);
    a.ldr(x10.w(), a64::ptr(x0, OBJECT_COUNT_OFFSET));
    a.ldr(x16.w(), a64::ptr(x9, OBJECT_COUNT_OFFSET));
    a.cmp(x10.w(), x16.w());
    a.b_ne(differ);
    a.cbz(x10.w(), same);
    a.cmp(x10.w(), Imm(8));
    a.b_hi(longer);
    a.ldr(x16, a64::ptr(x0, OBJECT_ELEMENTS_OFFSET));
    a.ldr(x17, a64::ptr(x9, OBJECT_ELEMENTS_OFFSET));
    a.eor(x16, x16, x17);
    a.lsl(x10.w(), x10.w(), Imm(3));            // 8 * the count of characters ...
    a.neg(x10.w(), x10.w());                    // ... shifted by 64 - that (the processor takes the count modulo 64)
    a.lsl(x16, x16, x10);
    a.cbz(x16, same);
    a.b(differ);

    a.bind(longer);
    a.ldr(x16.w(), a64::ptr(x0, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, x16, runtime);
    a.ldr(x16.w(), a64::ptr(x9, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, x16, runtime);
    a.ldr(x16.w(), a64::ptr(x0, object_layout::hash));
    a.cbz(x16.w(), runtime);                    // (not worked out yet)
    a.ldr(x17.w(), a64::ptr(x9, object_layout::hash));
    a.cmp(x16.w(), x17.w());
    a.b_eq(runtime);
    a.cbz(x17.w(), runtime);

    a.bind(differ);
    constant(x0, 0);
    a.b(done);
    a.bind(same);
    constant(x0, 1);
    a.b(done);
    a.bind(runtime);
    ask_runtime_about_text(reinterpret_cast<void*>(jit_rt_text_same), id);
    a.bind(done);
    set_whole(id, x0);
}

/**
 *      v = the hash of the text in a                   (TEXT_HASH: what string.hash_code() gives)
 *
 * A string keeps its hash in its header once it is worked out (0: not yet): one read. The runtime works it out the
 * first time, and for null and for an object that is no string.
 */
void code_writer::write_text_hash(value_id id) {
    const operation &o = form.of(id);
    Label runtime = a.newLabel(), done = a.newLabel();

    const whole_register text = whole_in(o.inputs[0], x9);
    a.cbz(text, runtime);
    a.ldr(x16.w(), a64::ptr(text, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, x16, runtime);
    a.ldrsw(x0, a64::ptr(text, object_layout::hash));
    a.cbnz(x0.w(), done);
    a.bind(runtime);
    ask_runtime_about_text(reinterpret_cast<void*>(jit_rt_text_hash), id);
    a.bind(done);
    set_whole(id, x0);
}

/**
 *      v = function `detail` of a, and of b for the functions of two numbers       (the C library's: sin, pow ...)
 *
 *      sqrt, the value without its sign    the processor's own instructions
 *      every other one                     d0 = jit_rt_math(a, b, which);          three decimals, on every system
 * The layout's registers are saved around the call.
 */
void code_writer::write_decimal_math(value_id id) {
    const operation &o = form.of(id);
    const int SQUARE_ROOT = 0xe, ABSOLUTE_VALUE = 0x11;         // (interrupts/native/math_functions.cpp)

    if(o.detail == SQUARE_ROOT || o.detail == ABSOLUTE_VALUE) {
        const decimal_register result = decimal_result(id, d0);
        const decimal_register from = decimal_in(o.inputs[0], d0);
        if(o.detail == SQUARE_ROOT) a.fsqrt(result, from); else a.fabs(result, from);
        keep_decimal_result(id, result);
        return;
    }

    const decimal_register first = decimal_in(o.inputs[0], d0);
    if(first.id() != d0.id()) a.fmov(d0, first);
    if(o.inputs[1] != NO_ID) {
        const decimal_register second = decimal_in(o.inputs[1], d1);
        if(second.id() != d1.id()) a.fmov(d1, second);
    } else {
        constant(x16, 0);
        a.fmov(d1, x16);
    }
    double which = (double) o.detail;
    uint64_t which_bits;
    memcpy(&which_bits, &which, sizeof(which_bits));
    save_layout_registers(id);
    constant(x16, which_bits);
    a.fmov(a64::d2, x16);
    call_cpp(reinterpret_cast<void*>(jit_rt_math));
    restore_layout_registers();

    const decimal_register result = decimal_result(id, d0);
    if(result.id() != d0.id()) a.fmov(result, d0);
    keep_decimal_result(id, result);
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
