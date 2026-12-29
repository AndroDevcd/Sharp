//
// WHOLE NUMBERS AND DECIMALS (code_writer.h). In the comments v is the value the operation makes, a and b its inputs.
//
// An ARM instruction names its result and its two operands apart, so "v = a op b" is one instruction wherever the
// three live.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

using namespace asmjit;

namespace optimizing {
namespace arm64 {

/**
 *      v = a + b;          (SUBTRACT MULTIPLY BIT_AND BIT_OR BIT_XOR)
 *
 * b in the instruction itself when it is a number from 0 to 4095 and the operation is + or -.
 * IN 32 BITS (detail 32: passes/narrow_numbers.cpp) the same instruction on the low halves of the registers: it
 * leaves the low 32 bits of the result and clears the upper half - the cut is part of the instruction.
 */
void code_writer::write_whole_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const bool in_32_bits = o.detail == 32;
    const whole_register result = whole_result(id, x0);
    const whole_register left = whole_in(o.inputs[0], x0);
    const whole_register into = in_32_bits ? result.w() : result, first = in_32_bits ? left.w() : left;

    int64_t number = 0;
    if((o.kind == ADD || o.kind == SUBTRACT) && is_small_number(o.inputs[1], number)) {
        if(o.kind == ADD) a.add(into, first, Imm(number)); else a.sub(into, first, Imm(number));
        keep_whole_result(id, result);
        return;
    }

    const whole_register right = whole_in(o.inputs[1], x9);
    const whole_register second = in_32_bits ? right.w() : right;
    switch(o.kind) {
        case ADD:       a.add(into, first, second); break;
        case SUBTRACT:  a.sub(into, first, second); break;
        case BIT_AND:   a.and_(into, first, second); break;
        case BIT_OR:    a.orr(into, first, second); break;
        case BIT_XOR:   a.eor(into, first, second); break;
        default:        a.mul(into, first, second); break;      // MULTIPLY
    }
    keep_whole_result(id, result);
}

/**
 *      v = the 32 bits of a, turned right by b places          (b is a constant); the upper half is cleared
 */
void code_writer::write_rotate(value_id id) {
    const operation &o = form.of(id);
    const whole_register result = whole_result(id, x0);
    const whole_register from = whole_in(o.inputs[0], x0);
    a.ror(result.w(), from.w(), Imm(form.of(o.inputs[1]).number & 31));
    keep_whole_result(id, result);
}

/**
 *      v = a << b;         (SHIFT_RIGHT: >>, with the sign)        the count is taken modulo 64, as the processor does
 */
void code_writer::write_shift(value_id id) {
    const operation &o = form.of(id);
    const bool left_shift = o.kind == SHIFT_LEFT;
    const whole_register result = whole_result(id, x0);
    const whole_register from = whole_in(o.inputs[0], x0);

    if(o.detail == 32) {            // (a shift left in 32 bits, by a constant below 32: narrow_numbers.cpp)
        a.lsl(result.w(), from.w(), Imm(form.of(o.inputs[1]).number & 31));
    } else if(layout.of(o.inputs[1]).where == location::CONSTANT) {
        const int64_t count = form.of(o.inputs[1]).number & 63;
        if(left_shift) a.lsl(result, from, Imm(count)); else a.asr(result, from, Imm(count));
    } else {
        const whole_register count = whole_in(o.inputs[1], x9);
        if(left_shift) a.lsl(result, from, count); else a.asr(result, from, count);
    }
    keep_whole_result(id, result);
}

/**
 *      v = a / b;          (REMAINDER: a % b)      b is not 0: a guard before this said so
 *
 *      x16 = a / b;                    // sdiv: toward zero; the smallest number by -1 is itself, and nothing stops
 *      v = x16;                        (REMAINDER: v = a - x16 * b, which is 0 for that one case)
 */
void code_writer::write_division(value_id id) {
    const operation &o = form.of(id);
    const whole_register left = whole_in(o.inputs[0], x0);
    const whole_register right = whole_in(o.inputs[1], x9);
    const whole_register result = whole_result(id, x0);
    a.sdiv(x16, left, right);
    if(o.kind == REMAINDER) a.msub(result, x16, right, left);
    else a.mov(result, x16);
    keep_whole_result(id, result);
}

/**
 *      v = -a;
 */
void code_writer::write_negate(value_id id) {
    const whole_register result = whole_result(id, x0);
    a.neg(result, whole_in(form.of(id).inputs[0], x0));
    keep_whole_result(id, result);
}

/**
 *      v = (int8_t) a;     (16, 32 bits; number == 0: without the sign - uint8_t ...)
 */
void code_writer::write_narrow(value_id id) {
    const operation &o = form.of(id);
    const whole_register result = whole_result(id, x0);
    const whole_register from = whole_in(o.inputs[0], x0);
    const bool with_sign = o.number != 0;

    if(o.detail == 8) {
        if(with_sign) a.sxtb(result, from.w()); else a.uxtb(result.w(), from.w());
    } else if(o.detail == 16) {
        if(with_sign) a.sxth(result, from.w()); else a.uxth(result.w(), from.w());
    } else {
        if(with_sign) a.sxtw(result, from.w()); else a.mov(result.w(), from.w());     // (writing the low half clears the upper one)
    }
    keep_whole_result(id, result);
}

/** cmp left, right - the flags say how the two whole numbers (or references) compare */
void code_writer::compare_whole(value_id left, value_id right) {
    const whole_register first = whole_in(left, x0);
    int64_t number = 0;
    if(is_small_number(right, number)) a.cmp(first, Imm(number));
    else a.cmp(first, whole_in(right, x9));
}

static a64::CondCode code_of(condition how) {
    switch(how) {
        case LESS:              return a64::CondCode::kLT;
        case GREATER:           return a64::CondCode::kGT;
        case LESS_OR_EQUAL:     return a64::CondCode::kLE;
        case GREATER_OR_EQUAL:  return a64::CondCode::kGE;
        case EQUAL:             return a64::CondCode::kEQ;
        default:                return a64::CondCode::kNE;
    }
}

/**
 * How two decimals compare gives four answers: less, equal, greater, "one is not a number". These conditions are
 * picked so that the last one makes every comparison false - and != true (as the first compiler's code picks them:
 * jit/arm/arm64/arm64_machine.cpp, d_compare).
 */
static a64::CondCode decimal_code_of(condition how) {
    switch(how) {
        case LESS:              return a64::CondCode::kMI;
        case GREATER:           return a64::CondCode::kGT;
        case LESS_OR_EQUAL:     return a64::CondCode::kLS;
        case GREATER_OR_EQUAL:  return a64::CondCode::kGE;
        case EQUAL:             return a64::CondCode::kEQ;
        default:                return a64::CondCode::kNE;
    }
}

/**
 *      v = a < b;          (the six of `condition`; SAME_REFERENCE: a == b on two references)
 *
 *      cmp a, b;  v = the flag;
 * Nothing is written here when the only use is the BRANCH right behind: that writes the cmp and jumps on the flag.
 */
void code_writer::write_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    compare_whole(o.inputs[0], o.inputs[1]);
    const whole_register result = whole_result(id, x0);
    a.cset(result, Imm((uint32_t) (o.kind == SAME_REFERENCE ? a64::CondCode::kEQ : code_of((condition) o.detail))));
    keep_whole_result(id, result);
}

/**
 *      v = a == 0;         (IS_NULL: a reference that is null)
 */
void code_writer::write_is_zero(value_id id) {
    if(is_folded_into_branch(id)) return;
    a.cmp(whole_in(form.of(id).inputs[0], x0), Imm(0));
    const whole_register result = whole_result(id, x0);
    a.cset(result, Imm((uint32_t) a64::CondCode::kEQ));
    keep_whole_result(id, result);
}

/**
 *      v = a + b;          on decimals (DECIMAL_SUBTRACT, _MULTIPLY, _DIVIDE)
 */
void code_writer::write_decimal_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const decimal_register result = decimal_result(id, d0);
    const decimal_register left = decimal_in(o.inputs[0], d0);
    const decimal_register right = decimal_in(o.inputs[1], d1);

    switch(o.kind) {
        case DECIMAL_ADD:       a.fadd(result, left, right); break;
        case DECIMAL_SUBTRACT:  a.fsub(result, left, right); break;
        case DECIMAL_MULTIPLY:  a.fmul(result, left, right); break;
        default:                a.fdiv(result, left, right); break;
    }
    keep_decimal_result(id, result);
}

/**
 *      v = -a;             a decimal: its sign bit turned over
 */
void code_writer::write_decimal_negate(value_id id) {
    const decimal_register result = decimal_result(id, d0);
    a.fneg(result, decimal_in(form.of(id).inputs[0], d0));
    keep_decimal_result(id, result);
}

/**
 *      v = a < b;          two decimals (the six of `condition`): 1 or 0
 */
void code_writer::write_decimal_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    const decimal_register left = decimal_in(o.inputs[0], d0);
    a.fcmp(left, decimal_in(o.inputs[1], d1));
    const whole_register result = whole_result(id, x0);
    a.cset(result, Imm((uint32_t) decimal_code_of((condition) o.detail)));
    keep_whole_result(id, result);
}

/**
 *      WHOLE_TO_DECIMAL    v = (double) a;
 *      BITS_AS_DECIMAL     v = the 64 bits of a, as a decimal
 *      BITS_AS_WHOLE       v = the 64 bits of a, as a whole number
 */
void code_writer::write_conversion(value_id id) {
    const operation &o = form.of(id);
    if(o.kind == BITS_AS_WHOLE) {
        const whole_register result = whole_result(id, x0);
        const whole_register from = whole_in(o.inputs[0], result);      // (whole_in hands a decimal over as its bits)
        if(from.id() != result.id()) a.mov(result, from);
        keep_whole_result(id, result);
        return;
    }

    const decimal_register result = decimal_result(id, d0);
    if(o.kind == WHOLE_TO_DECIMAL) {
        a.scvtf(result, whole_in(o.inputs[0], x0));
    } else {
        const decimal_register from = decimal_in(o.inputs[0], result);  // (decimal_in hands a whole number over as its bits)
        if(from.id() != result.id()) a.fmov(result, from);
    }
    keep_decimal_result(id, result);
}

/**
 *      v = decimal_to_integer(a);          (stdimports.h: toward zero; "not a number" 0; too large the largest ...)
 *
 * fcvtzs answers exactly like that for every value - no call of the runtime, as x86-64 needs for what its own
 * conversion cannot do.
 */
void code_writer::write_decimal_to_whole(value_id id) {
    const whole_register result = whole_result(id, x0);
    a.fcvtzs(result, decimal_in(form.of(id).inputs[0], d0));
    keep_whole_result(id, result);
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
