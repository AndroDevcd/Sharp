//
// WHAT CLASS AN OBJECT IS OF (code_writer.h): casts, `is`, and the guard a guessed virtual call stands on.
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

#ifdef SHARP_OPTIMIZING_X64

#include "../../jit_runtime.h"
#include "../../../memory/sharp_object.h"
#include "../../../types/sharp_class.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include "../../../virtual_machine.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

/**
 *      if(!has_class(header)) goto none;
 * `header`: the first 32 bits of the object's header, kept. `scratch` is used up.
 */
void code_writer::jump_unless_has_class(whole_register header, whole_register scratch, const Label &none) {
    Label has = a.newLabel();
    a.mov(scratch.r32(), header.r32());
    a.shr(scratch.r32(), OBJECT_ELEMENT_TYPE_SHIFT);
    a.and_(scratch.r32(), OBJECT_ELEMENT_TYPE_MASK);
    a.cmp(scratch.r32(), (int) type_class);
    a.je(has);
    a.mov(scratch.r32(), header.r32());
    a.shr(scratch.r32(), OBJECT_KIND_SHIFT);
    a.and_(scratch.r32(), OBJECT_KIND_MASK);
    a.cmp(scratch.r32(), (int) object_kind::string);
    a.jne(none);
    a.bind(has);
}

/**
 *      GUARD_IS_OF_CLASS a     if(a == null || !has_class(a) || !(a's class is `number` or made from it)) fall back;
 *      GUARD_IS_EXACTLY a      if(a == null || !has_class(a) || a's class != `number`) fall back;
 */
void code_writer::write_class_guard(value_id id) {
    const operation &o = form.of(id);
    fall_back_now_and_then(o.state);
    const Label back = fall_back_at(o.state);
    const whole_register object = whole_in(o.inputs[0], rax);

    a.test(object, object);
    a.jz(back);
    a.mov(x86::ecx, x86::dword_ptr(object, OBJECT_CLASS_OFFSET));
    jump_unless_has_class(rcx, rdx, back);
    a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);

    if(o.kind == GUARD_IS_EXACTLY) {
        a.cmp(x86::ecx, (int32_t) o.number);
        a.jne(back);
    } else {
        a.mov(rdx, (uint64_t) (uintptr_t) (class_relations + (size_t) o.number * class_relation_row_bytes));
        a.bt(x86::dword_ptr(rdx), x86::ecx);
        a.jnc(back);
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
    const whole_register object = whole_in(o.inputs[0], rax);

    const uint32_t kind_and_type = (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT) | (OBJECT_ELEMENT_TYPE_MASK << OBJECT_ELEMENT_TYPE_SHIFT);
    const uint32_t wanted = ((uint32_t) object_kind::number_array << OBJECT_KIND_SHIFT) | ((uint32_t) o.number << OBJECT_ELEMENT_TYPE_SHIFT);

    a.test(object, object);
    a.jz(back);
    a.mov(x86::ecx, x86::dword_ptr(object, OBJECT_CLASS_OFFSET));
    a.and_(x86::ecx, Imm(kind_and_type));
    a.cmp(x86::ecx, Imm(wanted));
    a.jne(back);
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
    Label done = a.newLabel(), with_class = a.newLabel();
    const whole_register object = whole_in(o.inputs[0], rcx);
    if(object.id() != rcx.id()) a.mov(rcx, object);

    a.xor_(x86::eax, x86::eax);
    a.test(rcx, rcx);
    a.jz(done);
    a.mov(x86::ecx, x86::dword_ptr(rcx, OBJECT_CLASS_OFFSET));
    a.mov(x86::edx, x86::ecx);
    a.shr(x86::edx, OBJECT_KIND_SHIFT);
    a.and_(x86::edx, OBJECT_KIND_MASK);
    a.cmp(x86::edx, (int) object_kind::number_array);
    a.jne(with_class);
    a.mov(x86::edx, x86::ecx);
    a.shr(x86::edx, OBJECT_ELEMENT_TYPE_SHIFT);
    a.and_(x86::edx, OBJECT_ELEMENT_TYPE_MASK);
    a.cmp(x86::edx, Imm(o.number));
    a.sete(x86::al);
    a.jmp(done);

    a.bind(with_class);
    if(o.number >= 0 && o.number < (int64_t) vm.mf.classes) {
        jump_unless_has_class(rcx, rdx, done);
        a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);
        a.mov(rdx, (uint64_t) (uintptr_t) (class_relations + (size_t) o.number * class_relation_row_bytes));
        a.bt(x86::dword_ptr(rdx), x86::ecx);
        a.setc(x86::al);
    }
    a.bind(done);
    set_whole(id, rax);
}

/**
 * rax = function(a, b), a C++ function of the runtime that looks at one or two texts and may raise: the layout's
 * registers are saved around it, and when it raised the code falls back at the operation's frame state - the first
 * compiler's code runs the instruction again and the exception goes its way.
 */
void code_writer::ask_runtime_about_text(void *function, value_id id) {
    const operation &o = form.of(id);
    call_runtime_keeping_registers(function, [&] {
        saved_whole(FIRST_ARGUMENT, o.inputs[0]);
        if(o.inputs[1] != NO_ID) saved_whole(SECOND_ARGUMENT, o.inputs[1]);
    });
    a.test(x86::qword_ptr(THREAD, offsetof(sharp_thread, signal)), 1 << tsig_except);
    a.jnz(fall_back_at(o.state, false));
}

/** if(the object whose header's first 32 bits are in `header` is no string) goto no_string;     (`header` is used up) */
static void jump_unless_string(x86::Assembler &a, whole_register header, const Label &no_string) {
    a.and_(header.r32(), Imm((int32_t) (OBJECT_KIND_MASK << OBJECT_KIND_SHIFT)));
    a.cmp(header.r32(), Imm((int32_t) ((uint32_t) object_kind::string << OBJECT_KIND_SHIFT)));
    a.jne(no_string);
}

/**
 *      v = a and b hold the same characters            (TEXT_SAME; null is a text of no characters)
 *
 * As the first compiler's code decides it (jit/x64/opcode/slot_forms.cpp, STREQ), each step ending the matter when
 * it can:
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

    const whole_register left = whole_in(o.inputs[0], rax);
    if(left.id() != rax.id()) a.mov(rax, left);
    const whole_register right = whole_in(o.inputs[1], rdx);
    if(right.id() != rdx.id()) a.mov(rdx, right);

    a.cmp(rax, rdx);
    a.je(same);
    a.test(rax, rax);
    a.jz(runtime);
    a.test(rdx, rdx);
    a.jz(runtime);
    a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_COUNT_OFFSET));
    a.cmp(x86::ecx, x86::dword_ptr(rdx, OBJECT_COUNT_OFFSET));
    a.jne(differ);
    a.test(x86::ecx, x86::ecx);
    a.jz(same);
    a.cmp(x86::ecx, 8);
    a.ja(longer);
    a.mov(rax, x86::qword_ptr(rax, OBJECT_ELEMENTS_OFFSET));
    a.xor_(rax, x86::qword_ptr(rdx, OBJECT_ELEMENTS_OFFSET));
    a.shl(x86::ecx, 3);                         // 8 * the count of characters ...
    a.neg(x86::ecx);                            // ... shifted by 64 - that (the processor takes the count modulo 64)
    a.shl(rax, x86::cl);
    a.test(rax, rax);
    a.jz(same);
    a.jmp(differ);

    a.bind(longer);
    a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, rcx, runtime);
    a.mov(x86::ecx, x86::dword_ptr(rdx, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, rcx, runtime);
    a.mov(x86::ecx, x86::dword_ptr(rax, object_layout::hash));
    a.test(x86::ecx, x86::ecx);
    a.jz(runtime);                              // (not worked out yet)
    a.cmp(x86::ecx, x86::dword_ptr(rdx, object_layout::hash));
    a.je(runtime);
    a.cmp(x86::dword_ptr(rdx, object_layout::hash), 0);
    a.je(runtime);

    a.bind(differ);
    a.xor_(x86::eax, x86::eax);
    a.jmp(done);
    a.bind(same);
    a.mov(x86::eax, 1);
    a.jmp(done);
    a.bind(runtime);
    ask_runtime_about_text(reinterpret_cast<void*>(jit_rt_text_same), id);
    a.bind(done);
    set_whole(id, rax);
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

    const whole_register text = whole_in(o.inputs[0], rax);
    if(text.id() != rax.id()) a.mov(rax, text);
    a.test(rax, rax);
    a.jz(runtime);
    a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
    jump_unless_string(a, rcx, runtime);
    a.movsxd(rax, x86::dword_ptr(rax, object_layout::hash));
    a.test(x86::eax, x86::eax);
    a.jnz(done);
    a.bind(runtime);
    ask_runtime_about_text(reinterpret_cast<void*>(jit_rt_text_hash), id);
    a.bind(done);
    set_whole(id, rax);
}

/**
 *      v = function `detail` of a, and of b for the functions of two numbers       (the C library's: sin, pow ...)
 *
 *      sqrt                            the processor's own instruction
 *      every other one                 xmm0 = jit_rt_math(a, b, which);        three decimals, on every system
 * The layout's registers are saved around the call (the third argument travels in one of them).
 */
void code_writer::write_decimal_math(value_id id) {
    const operation &o = form.of(id);
    const int SQUARE_ROOT = 0xe, ABSOLUTE_VALUE = 0x11;         // (interrupts/native/math_functions.cpp)

    if(o.detail == SQUARE_ROOT) {
        const decimal_register result = decimal_result(id, xmm0);
        a.sqrtsd(result, decimal_in(o.inputs[0], xmm0));
        keep_decimal_result(id, result);
        return;
    }
    if(o.detail == ABSOLUTE_VALUE) {    // the sign bit cleared
        const decimal_register result = decimal_result(id, xmm0);
        const decimal_register from = decimal_in(o.inputs[0], xmm0);
        if(result.id() != from.id()) a.movaps(result, from);
        a.mov(rax, (uint64_t) 0x7fffffffffffffffULL);
        a.movq(xmm1, rax);
        a.andpd(result, xmm1);
        keep_decimal_result(id, result);
        return;
    }

    const decimal_register first = decimal_in(o.inputs[0], xmm0);
    if(first.id() != xmm0.id()) a.movaps(xmm0, first);
    if(o.inputs[1] != NO_ID) {
        const decimal_register second = decimal_in(o.inputs[1], xmm1);
        if(second.id() != xmm1.id()) a.movaps(xmm1, second);
    } else {
        a.xorps(xmm1, xmm1);
    }
    double which = (double) o.detail;
    uint64_t which_bits;
    memcpy(&which_bits, &which, sizeof(which_bits));
    call_runtime_keeping_registers(reinterpret_cast<void*>(jit_rt_math), [&] {
        a.mov(rax, which_bits);
        a.movq(x86::xmm2, rax);
    }, id);

    const decimal_register result = decimal_result(id, xmm0);
    if(result.id() != xmm0.id()) a.movaps(result, xmm0);
    keep_decimal_result(id, result);
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
