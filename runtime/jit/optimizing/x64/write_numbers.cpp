//
// WHOLE NUMBERS AND DECIMALS (code_writer.h). In the comments v is the value the operation makes, a and b its inputs.
//
// The layout never puts a result in the register of one of its inputs (register_allocator.cpp), so "result = a;
// result op= b" can always be written in that order.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../x64/constant_division.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

/** v = from, wherever v lives */
void code_writer::set_whole(value_id id, whole_register from) {
    const whole_register own = whole_result(id, from);
    if(own.id() != from.id()) a.mov(own, from);
    keep_whole_result(id, from);
}

/**
 *      v = a + b;          (SUBTRACT MULTIPLY BIT_AND BIT_OR BIT_XOR)
 *
 *      result = a;
 *      result += b;        b: a register, a place in memory, or the number itself
 *
 * IN 32 BITS (detail 32: passes/narrow_numbers.cpp) the same instruction on the low halves of the registers: it
 * leaves the low 32 bits of the result and clears the upper half - the cut is part of the instruction.
 */
void code_writer::write_whole_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const bool in_32_bits = o.detail == 32;
    const whole_register result = whole_result(id, rax);
    const whole_register left = whole_in(o.inputs[0], result);
    if(left.id() != result.id()) a.mov(result, left);

    const Operand right = in_32_bits ? low_half_of(whole_operand(o.inputs[1], rdx)) : whole_operand(o.inputs[1], rdx);
    const whole_register into = in_32_bits ? result.r32() : result;
    switch(o.kind) {
        case ADD:       a.emit(x86::Inst::kIdAdd, into, right); break;
        case SUBTRACT:  a.emit(x86::Inst::kIdSub, into, right); break;
        case BIT_AND:   a.emit(x86::Inst::kIdAnd, into, right); break;
        case BIT_OR:    a.emit(x86::Inst::kIdOr, into, right); break;
        case BIT_XOR:   a.emit(x86::Inst::kIdXor, into, right); break;
        default:        // MULTIPLY (by a number: the three-operand form)
            if(right.isImm()) a.emit(x86::Inst::kIdImul, into, into, right);
            else a.emit(x86::Inst::kIdImul, into, right);
            break;
    }
    keep_whole_result(id, result);
}

/** the low 32 bits of an operand: the register's low half, the first 4 bytes of the place in memory, the number as it is */
Operand code_writer::low_half_of(const Operand &whole) {
    if(whole.isReg()) return whole.as<x86::Gp>().r32();
    if(whole.isMem()) {
        x86::Mem place = whole.as<x86::Mem>();
        place.setSize(4);
        return place;
    }
    return whole;
}

/**
 *      v = the 32 bits of a, turned right by b places          (b is a constant)
 *
 *      result = a;  ror result (32 bits), b;                   the upper half is cleared
 */
void code_writer::write_rotate(value_id id) {
    const operation &o = form.of(id);
    const whole_register result = whole_result(id, rax);
    const whole_register from = whole_in(o.inputs[0], result);
    if(from.id() != result.id()) a.mov(result.r32(), from.r32());
    a.ror(result.r32(), Imm(form.of(o.inputs[1]).number & 31));
    keep_whole_result(id, result);
}

/**
 *      v = a << b;         (SHIFT_RIGHT: >>, with the sign)        the count is taken modulo 64, as the processor does
 *
 *      result = a;
 *      rcx = b;  result <<= cl;        or the count in the instruction, when b is a constant
 */
void code_writer::write_shift(value_id id) {
    const operation &o = form.of(id);
    const x86::Inst::Id shift = o.kind == SHIFT_LEFT ? x86::Inst::kIdShl : x86::Inst::kIdSar;
    const whole_register result = whole_result(id, rax);
    const whole_register left = whole_in(o.inputs[0], result);
    if(left.id() != result.id()) a.mov(result, left);

    if(o.detail == 32) {            // (a shift left in 32 bits, by a constant below 32: narrow_numbers.cpp)
        a.emit(shift, result.r32(), Imm(form.of(o.inputs[1]).number & 31));
    } else if(layout.of(o.inputs[1]).where == location::CONSTANT) {
        a.emit(shift, result, Imm(form.of(o.inputs[1]).number & 63));
    } else {
        const whole_register count = whole_in(o.inputs[1], rcx);
        if(count.id() != rcx.id()) a.mov(rcx, count);
        a.emit(shift, result, x86::cl);
    }
    keep_whole_result(id, result);
}

/**
 *      v = a / b;          (REMAINDER: a % b)      b is not 0: a guard before this said so
 *
 *      rax = a;  rcx = b;
 *      if(rcx == -1) { rax = -rax;  rdx = 0; }                 // the smallest number by -1 is itself, and leaves 0:
 *      else          { rdx:rax = rax;  rax, rdx = rdx:rax / rcx, rdx:rax % rcx; }      // the processor would stop on it
 *      v = rax;            (REMAINDER: rdx)
 * The test is left out when b is a constant other than -1.
 *
 * BY A CONSTANT there is no division at all: shifts for a power of two, a multiplication for any other number -
 * what the first compiler writes for a divisor that stands in the instruction (jit/x64/constant_division.h).
 */
void code_writer::write_division(value_id id) {
    const operation &o = form.of(id);
    const whole_register left = whole_in(o.inputs[0], rax);
    if(left.id() != rax.id()) a.mov(rax, left);
    if(layout.of(o.inputs[1]).where == location::CONSTANT && form.of(o.inputs[1]).kind == WHOLE_CONSTANT) {
        const int64_t divisor = form.of(o.inputs[1]).number;
        if(o.kind == DIVIDE ? x64jit::constant_quotient(a, divisor) : x64jit::constant_remainder(a, divisor)) {
            set_whole(id, o.kind == DIVIDE ? rax : rdx);
            return;
        }
    }
    const whole_register right = whole_in(o.inputs[1], rcx);
    if(right.id() != rcx.id()) a.mov(rcx, right);

    const bool known_divisor = layout.of(o.inputs[1]).where == location::CONSTANT && form.of(o.inputs[1]).number != -1;
    Label minus_one = a.newLabel(), done = a.newLabel();
    if(!known_divisor) {
        a.cmp(rcx, -1);
        a.je(minus_one);
    }
    a.cqo();
    a.idiv(rcx);
    if(!known_divisor) {
        a.jmp(done);
        a.bind(minus_one);
        a.neg(rax);
        a.xor_(x86::edx, x86::edx);
        a.bind(done);
    }
    set_whole(id, o.kind == DIVIDE ? rax : rdx);
}

/**
 *      v = -a;
 */
void code_writer::write_negate(value_id id) {
    const whole_register result = whole_result(id, rax);
    const whole_register from = whole_in(form.of(id).inputs[0], result);
    if(from.id() != result.id()) a.mov(result, from);
    a.neg(result);
    keep_whole_result(id, result);
}

/**
 *      v = (int8_t) a;     (16, 32 bits; number == 0: without the sign - uint8_t ...)
 */
void code_writer::write_narrow(value_id id) {
    const operation &o = form.of(id);
    const whole_register result = whole_result(id, rax);
    const whole_register from = whole_in(o.inputs[0], rax);
    const bool with_sign = o.number != 0;

    if(o.detail == 8) {
        if(with_sign) a.movsx(result, from.r8()); else a.movzx(result.r32(), from.r8());
    } else if(o.detail == 16) {
        if(with_sign) a.movsx(result, from.r16()); else a.movzx(result.r32(), from.r16());
    } else {
        if(with_sign) a.movsxd(result, from.r32()); else a.mov(result.r32(), from.r32());     // (a 32-bit move clears the upper half)
    }
    keep_whole_result(id, result);
}

/** cmp left, right - the flags say how the two whole numbers (or references) compare */
void code_writer::compare_whole(value_id left, value_id right) {
    const whole_register first = whole_in(left, rax);
    a.emit(x86::Inst::kIdCmp, first, whole_operand(right, rdx));
}

static x86::CondCode code_of(condition how) {
    switch(how) {
        case LESS:              return x86::CondCode::kL;
        case GREATER:           return x86::CondCode::kG;
        case LESS_OR_EQUAL:     return x86::CondCode::kLE;
        case GREATER_OR_EQUAL:  return x86::CondCode::kGE;
        case EQUAL:             return x86::CondCode::kE;
        default:                return x86::CondCode::kNE;
    }
}

/**
 *      v = a < b;          (the six of `condition`; SAME_REFERENCE: a == b on two references)
 *
 *      cmp a, b;  al = the flag;  v = al;
 * Nothing is written here when the only use is the BRANCH right behind: that writes the cmp and jumps on the flag.
 */
void code_writer::write_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    compare_whole(o.inputs[0], o.inputs[1]);
    a.set(o.kind == SAME_REFERENCE ? x86::CondCode::kE : code_of((condition) o.detail), x86::al);
    const whole_register result = whole_result(id, rax);
    a.movzx(result.r32(), x86::al);
    keep_whole_result(id, result);
}

/**
 *      v = a == 0;         (IS_NULL: a reference that is null)
 */
void code_writer::write_is_zero(value_id id) {
    if(is_folded_into_branch(id)) return;
    const whole_register from = whole_in(form.of(id).inputs[0], rax);
    a.test(from, from);
    a.setz(x86::al);
    const whole_register result = whole_result(id, rax);
    a.movzx(result.r32(), x86::al);
    keep_whole_result(id, result);
}

/**
 *      v = a + b;          on decimals (DECIMAL_SUBTRACT, _MULTIPLY, _DIVIDE)
 *
 *      result = a;
 *      result += b;
 *
 * A processor that has the three-register forms does it in one instruction when a is in a register of its own:
 *      result = a + b;
 */
void code_writer::write_decimal_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const decimal_register result = decimal_result(id, xmm0);
    const decimal_register left = decimal_in(o.inputs[0], result);
    const decimal_register right = decimal_in(o.inputs[1], xmm1);

    static const bool three_registers = CpuInfo::host().hasFeature(CpuFeatures::X86::kAVX);
    if(three_registers && left.id() != result.id()) {
        switch(o.kind) {
            case DECIMAL_ADD:       a.vaddsd(result, left, right); break;
            case DECIMAL_SUBTRACT:  a.vsubsd(result, left, right); break;
            case DECIMAL_MULTIPLY:  a.vmulsd(result, left, right); break;
            default:                a.vdivsd(result, left, right); break;
        }
        keep_decimal_result(id, result);
        return;
    }
    if(left.id() != result.id()) a.movaps(result, left);

    switch(o.kind) {
        case DECIMAL_ADD:       a.addsd(result, right); break;
        case DECIMAL_SUBTRACT:  a.subsd(result, right); break;
        case DECIMAL_MULTIPLY:  a.mulsd(result, right); break;
        default:                a.divsd(result, right); break;
    }
    keep_decimal_result(id, result);
}

/**
 *      v = -a;             a decimal: its sign bit turned over
 */
void code_writer::write_decimal_negate(value_id id) {
    const whole_register bits = whole_in(form.of(id).inputs[0], rax);
    if(bits.id() != rax.id()) a.mov(rax, bits);
    a.btc(rax, 63);
    const decimal_register result = decimal_result(id, xmm0);
    a.movq(result, rax);
    keep_decimal_result(id, result);
}

/**
 * ucomisd, the right way round for `how`, and the flag to test after it. Only for < > <= >=: with a "not a number"
 * on either side the flag then says "no", as the comparison must.
 *
 *      a <  b      ucomisd b, a;   above               a >  b      ucomisd a, b;   above
 *      a <= b      ucomisd b, a;   above or equal      a >= b      ucomisd a, b;   above or equal
 */
x86::CondCode code_writer::compare_decimals(condition how, value_id left, value_id right) {
    const bool swapped = how == LESS || how == LESS_OR_EQUAL;
    const decimal_register first = decimal_in(swapped ? right : left, xmm0);
    const decimal_register second = decimal_in(swapped ? left : right, xmm1);
    a.ucomisd(first, second);
    return how == LESS || how == GREATER ? x86::CondCode::kA : x86::CondCode::kAE;
}

/**
 *      result = a `how` b;         two decimals: 1 or 0
 * == and != need two flags: equal, and "both are numbers" (parity is set when one is not).
 *      a == b      ucomisd a, b;   equal && !parity
 *      a != b      ucomisd a, b;   !equal || parity
 */
void code_writer::decimal_compare_into(whole_register result, condition how, value_id left, value_id right) {
    if(how == EQUAL || how == NOT_EQUAL) {
        const decimal_register first = decimal_in(left, xmm0);
        const decimal_register second = decimal_in(right, xmm1);
        a.ucomisd(first, second);
        if(how == EQUAL) { a.sete(x86::al); a.setnp(x86::dl); a.and_(x86::al, x86::dl); }
        else             { a.setne(x86::al); a.setp(x86::dl); a.or_(x86::al, x86::dl); }
    } else {
        a.set(compare_decimals(how, left, right), x86::al);
    }
    a.movzx(result.r32(), x86::al);
}

/**
 *      v = a < b;          two decimals (the six of `condition`): 1 or 0
 */
void code_writer::write_decimal_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    const whole_register result = whole_result(id, rax);
    decimal_compare_into(result, (condition) o.detail, o.inputs[0], o.inputs[1]);
    keep_whole_result(id, result);
}

/**
 *      WHOLE_TO_DECIMAL    v = (double) a;
 *      BITS_AS_DECIMAL     v = the 64 bits of a, as a decimal
 *      BITS_AS_WHOLE       v = the 64 bits of a, as a whole number
 *
 * WHOLE_TO_DECIMAL clears the result's register first: the conversion writes only the low half of it and keeps the
 * rest, so the processor would wait for whatever wrote that register last - in a loop, for the pass before.
 */
void code_writer::write_conversion(value_id id) {
    const operation &o = form.of(id);
    if(o.kind == BITS_AS_WHOLE) {
        const whole_register result = whole_result(id, rax);
        const whole_register from = whole_in(o.inputs[0], result);      // (whole_in hands a decimal over as its bits)
        if(from.id() != result.id()) a.mov(result, from);
        keep_whole_result(id, result);
        return;
    }

    const decimal_register result = decimal_result(id, xmm0);
    if(o.kind == WHOLE_TO_DECIMAL) {
        const whole_register from = whole_in(o.inputs[0], rax);
        a.xorps(result, result);
        a.cvtsi2sd(result, from);
    } else {
        const decimal_register from = decimal_in(o.inputs[0], result);  // (decimal_in hands a whole number over as its bits)
        if(from.id() != result.id()) a.movaps(result, from);
    }
    keep_decimal_result(id, result);
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
