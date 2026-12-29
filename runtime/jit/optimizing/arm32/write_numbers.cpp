//
// WHOLE NUMBERS AND DECIMALS (code_writer.h).
//
// A whole number is 64 bits in a pair of 32-bit registers, and so is everything done to one:
//
//      a + b       adds the low halves, then the high halves and what was carried        (- : the same, borrowing)
//      a & b       each half by itself                                                    (| ^ the same)
//      a * b       the low halves give 64 bits; each low half times the other's high half is added to the upper 32
//      a << b      what leaves one half enters the other
//      a < b       a - b over both halves, for the flags alone
//      a / b       the runtime: this processor has no instruction that divides
// IN 32 BITS (an operation's detail 32: passes/narrow_numbers.cpp) only the low halves are worked on, and the high
// half of the result is 0.
//
// A decimal is one register of the floating point unit, which adds, multiplies and compares by itself; turning a
// whole number into a decimal and back is the runtime's.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../jit_runtime.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

/** (what WHOLE_TO_DECIMAL calls: the processor converts 32-bit whole numbers only) */
static double whole_to_decimal(int64_t value) { return (double) value; }

/**
 *      v = a + b;          (SUBTRACT, MULTIPLY, BIT_AND, BIT_OR, BIT_XOR the same way)
 *
 * b in the instruction itself when it is a small number and the operation is + or -.
 */
void code_writer::write_whole_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const bool in_32_bits = o.detail == 32;
    const pair left = whole_in(o.inputs[0], A);

    uint32_t small = 0;
    if((o.kind == ADD || o.kind == SUBTRACT) && is_small_number(o.inputs[1], small)) {
        const pair result = whole_result(id, A);
        a.data_constant(as::ALWAYS, o.kind == ADD ? as::O_ADD : as::O_SUB, !in_32_bits, result.low, left.low, small);
        if(in_32_bits) a.constant(result.high, 0);
        else a.data_constant(as::ALWAYS, o.kind == ADD ? as::O_ADC : as::O_SBC, false, result.high, left.high, 0);
        keep_whole_result(id, result);
        return;
    }

    const pair right = whole_in(o.inputs[1], B);
    if(o.kind == MULTIPLY && !in_32_bits) {
        // TEMP:ADDRESS = left.low * right.low (all 64 bits);  the upper half += left.low * right.high + left.high * right.low
        a.multiply_long(TEMP, ADDRESS, left.low, right.low);
        a.multiply_add(ADDRESS, left.low, right.high, ADDRESS);
        a.multiply_add(ADDRESS, left.high, right.low, ADDRESS);
        const pair result = whole_result(id, A);
        a.move(result.low, TEMP);
        a.move(result.high, ADDRESS);
        keep_whole_result(id, result);
        return;
    }

    const pair result = whole_result(id, A);
    switch(o.kind) {
        case ADD:
            a.data(as::ALWAYS, as::O_ADD, !in_32_bits, result.low, left.low, right.low);
            if(!in_32_bits) a.data(as::ALWAYS, as::O_ADC, false, result.high, left.high, right.high);
            break;
        case SUBTRACT:
            a.data(as::ALWAYS, as::O_SUB, !in_32_bits, result.low, left.low, right.low);
            if(!in_32_bits) a.data(as::ALWAYS, as::O_SBC, false, result.high, left.high, right.high);
            break;
        case MULTIPLY:
            a.multiply(result.low, left.low, right.low);
            break;
        default: {
            const int operation = o.kind == BIT_AND ? as::O_AND : o.kind == BIT_OR ? as::O_ORR : as::O_EOR;
            a.data(as::ALWAYS, operation, false, result.low, left.low, right.low);
            if(!in_32_bits) a.data(as::ALWAYS, operation, false, result.high, left.high, right.high);
            break;
        }
    }
    if(in_32_bits) a.constant(result.high, 0);
    keep_whole_result(id, result);
}

/**
 *      v = the 32 bits of a, turned right by b places          (b is a constant); the upper half is 0
 */
void code_writer::write_rotate(value_id id) {
    const operation &o = form.of(id);
    const int from = low_in(o.inputs[0], A.low);
    const pair result = whole_result(id, A);
    const int places = (int) (form.of(o.inputs[1]).number & 31);
    if(places == 0) a.move(result.low, from);
    else a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from, as::ROR, places);
    a.constant(result.high, 0);
    keep_whole_result(id, result);
}

/**
 *      v = a << b;         (SHIFT_RIGHT: >>, with the sign)        the count is taken modulo 64
 *
 * BY A CONSTANT n:
 *      << below 32     high = (high << n) | (low >> (32 - n));  low <<= n;
 *      << 32 or more   high = low << (n - 32);  low = 0;
 *      >> below 32     low = (low >> n) | (high << (32 - n));  high >>= n;         (high: with the sign)
 *      >> 32 or more   low = high >> (n - 32);  high = its sign;
 * BY A NUMBER THAT IS ONLY KNOWN WHEN THE CODE RUNS both cases are written, each instruction running only "if
 * minus" or "if plus" after n - 32 (as the first compiler writes it: jit/arm/arm32/arm32_machine.cpp, V_SHL, V_SAR).
 * It works in r0 and r1, and leaves the result there.
 */
void code_writer::write_shift(value_id id) {
    const operation &o = form.of(id);
    const bool left_shift = o.kind == SHIFT_LEFT;

    if(o.detail == 32) {            // (a shift left in 32 bits, by a constant below 32: narrow_numbers.cpp)
        const int from = low_in(o.inputs[0], A.low);
        const pair result = whole_result(id, A);
        const int count = (int) (form.of(o.inputs[1]).number & 31);
        if(count == 0) a.move(result.low, from);
        else a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from, as::LSL, count);
        a.constant(result.high, 0);
        keep_whole_result(id, result);
        return;
    }

    if(layout.of(o.inputs[1]).where == location::CONSTANT) {
        const int count = (int) (form.of(o.inputs[1]).number & 63);
        const pair from = whole_in(o.inputs[0], A);
        const pair result = whole_result(id, A);
        if(count == 0) {
            a.move(result.low, from.low);
            a.move(result.high, from.high);
        } else if(left_shift && count < 32) {
            a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, from.high, as::LSL, count);
            a.data(as::ALWAYS, as::O_ORR, false, result.high, result.high, from.low, as::LSR, 32 - count);
            a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from.low, as::LSL, count);
        } else if(left_shift) {
            if(count == 32) a.move(result.high, from.low);
            else a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, from.low, as::LSL, count - 32);
            a.constant(result.low, 0);
        } else if(count < 32) {
            a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from.low, as::LSR, count);
            a.data(as::ALWAYS, as::O_ORR, false, result.low, result.low, from.high, as::LSL, 32 - count);
            a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, from.high, as::ASR, count);
        } else {
            if(count == 32) a.move(result.low, from.high);
            else a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from.high, as::ASR, count - 32);
            a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, from.high, as::ASR, 31);
        }
        keep_whole_result(id, result);
        return;
    }

    const pair from = whole_in(o.inputs[0], B);
    const int count = low_in(o.inputs[1], TEMP);
    uint32_t sixty_three = 0, thirty_two = 0;
    as::as_constant(63, sixty_three);
    as::as_constant(32, thirty_two);
    a.data_constant(as::ALWAYS, as::O_AND, false, as::R0, count, sixty_three);         // r0 = n
    a.data_constant(as::ALWAYS, as::O_SUB, true, as::R1, as::R0, thirty_two);          // r1 = n - 32, and its sign in the flags
    if(left_shift) {
        a.data_shifted_by_register(as::C_PL, as::O_MOV, as::R1, from.low, as::LSL, as::R1);       // 32 or more: high = low << (n - 32)
        a.data_constant(as::C_PL, as::O_MOV, false, as::R0, 0, 0);                                 //             low = 0
        a.data_constant(as::C_MI, as::O_RSB, false, as::R1, as::R0, thirty_two);                   // below 32: r1 = 32 - n
        a.data_shifted_by_register(as::C_MI, as::O_MOV, as::R1, from.low, as::LSR, as::R1);       //           high = low >> (32 - n)
        a.data_shifted_by_register(as::C_MI, as::O_ORR, as::R1, from.high, as::LSL, as::R0);      //                | high << n
        a.data_shifted_by_register(as::C_MI, as::O_MOV, as::R0, from.low, as::LSL, as::R0);       //           low = low << n
    } else {
        a.data_shifted_by_register(as::C_PL, as::O_MOV, as::R0, from.high, as::ASR, as::R1);      // 32 or more: low = high >> (n - 32)
        a.data(as::C_PL, as::O_MOV, false, as::R1, 0, from.high, as::ASR, 31);                    //             high = its sign
        a.data_constant(as::C_MI, as::O_RSB, false, as::R1, as::R0, thirty_two);                   // below 32: r1 = 32 - n
        a.data_shifted_by_register(as::C_MI, as::O_MOV, as::R1, from.high, as::LSL, as::R1);      //           r1 = high << (32 - n)
        a.data_shifted_by_register(as::C_MI, as::O_ORR, as::R1, from.low, as::LSR, as::R0);       //              | low >> n      (the low half)
        a.data_shifted_by_register(as::C_MI, as::O_MOV, as::R0, from.high, as::ASR, as::R0);      //           r0 = high >> n     (the high half)
        a.data(as::C_MI, as::O_MOV, false, TEMP, 0, as::R0);                                       //           ... the two change places
        a.data(as::C_MI, as::O_MOV, false, as::R0, 0, as::R1);
        a.data(as::C_MI, as::O_MOV, false, as::R1, 0, TEMP);
    }
    set_whole(id, A);
}

/**
 *      v = a / b;          (REMAINDER: a % b)      b is not 0: a guard before this said so
 *
 *      r0:r1 = jit_rt_quotient(a, b);      // (jit_rt_remainder) toward zero; the smallest number by -1 is itself
 * The runtime's function looks at nothing but its two numbers: the fiber is not made right for it.
 */
void code_writer::write_division(value_id id) {
    const operation &o = form.of(id);
    const pair left = whole_in(o.inputs[0], A);
    a.move(A.low, left.low);
    a.move(A.high, left.high);
    const pair right = whole_in(o.inputs[1], B);
    a.move(B.low, right.low);
    a.move(B.high, right.high);
    call_cpp(reinterpret_cast<void*>(o.kind == REMAINDER ? jit_rt_remainder : jit_rt_quotient));
    set_whole(id, A);
}

/**
 *      v = -a;             0 - a over both halves
 */
void code_writer::write_negate(value_id id) {
    const pair from = whole_in(form.of(id).inputs[0], A);
    const pair result = whole_result(id, A);
    a.data_constant(as::ALWAYS, as::O_RSB, true, result.low, from.low, 0);
    a.data_constant(as::ALWAYS, as::O_RSC, false, result.high, from.high, 0);
    keep_whole_result(id, result);
}

/**
 *      v = (int8_t) a;     (16, 32 bits; number == 0: without the sign - uint8_t ...)
 *
 * The low half goes to the top of its register and back down - with the sign, or with zeros - and the high half
 * is that sign, or 0.
 */
void code_writer::write_narrow(value_id id) {
    const operation &o = form.of(id);
    const int from = low_in(o.inputs[0], A.low);
    const pair result = whole_result(id, A);
    const bool with_sign = o.number != 0;

    if(o.detail < 32) {
        a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, from, as::LSL, 32 - o.detail);
        a.data(as::ALWAYS, as::O_MOV, false, result.low, 0, result.low, with_sign ? as::ASR : as::LSR, 32 - o.detail);
    } else {
        a.move(result.low, from);
    }
    if(with_sign) a.data(as::ALWAYS, as::O_MOV, false, result.high, 0, result.low, as::ASR, 31);
    else a.constant(result.high, 0);
    keep_whole_result(id, result);
}

/**
 * The flags of "left `how` right" on two whole numbers, 64 bits wide. Gives back the condition that holds when it
 * is so.
 *      == !=       compare the low halves; if they are equal, the high halves                 eq / ne
 *      <  >=       left - right over both halves, for the flags only                          lt / ge
 *      >  <=       the same the other way round: right - left                                 lt / ge
 * A right side that is a small number rides in the instructions. Uses A, B and TEMP.
 */
int code_writer::compare_whole(value_id left, value_id right, condition how) {
    uint32_t small = 0;
    const bool right_is_small = is_small_number(right, small);
    const pair first = whole_in(left, A);

    if(how == EQUAL || how == NOT_EQUAL) {
        if(right_is_small) {
            a.data_constant(as::ALWAYS, as::O_CMP, true, 0, first.low, small);
            a.data_constant(as::C_EQ, as::O_CMP, true, 0, first.high, 0);
        } else {
            const pair second = whole_in(right, B);
            a.data(as::ALWAYS, as::O_CMP, true, 0, first.low, second.low);
            a.data(as::C_EQ, as::O_CMP, true, 0, first.high, second.high);
        }
        return how == EQUAL ? as::C_EQ : as::C_NE;
    }

    const bool as_it_stands = how == LESS || how == GREATER_OR_EQUAL;
    if(right_is_small) {
        if(as_it_stands) {
            a.data_constant(as::ALWAYS, as::O_CMP, true, 0, first.low, small);
            a.data_constant(as::ALWAYS, as::O_SBC, true, TEMP, first.high, 0);
        } else {
            a.data_constant(as::ALWAYS, as::O_RSB, true, TEMP, first.low, small);
            a.data_constant(as::ALWAYS, as::O_RSC, true, TEMP, first.high, 0);
        }
    } else {
        const pair second = whole_in(right, B);
        const pair from = as_it_stands ? first : second, taken = as_it_stands ? second : first;
        a.data(as::ALWAYS, as::O_CMP, true, 0, from.low, taken.low);
        a.data(as::ALWAYS, as::O_SBC, true, TEMP, from.high, taken.high);
    }
    return how == LESS || how == GREATER ? as::C_LT : as::C_GE;
}

/**
 * The flags of "a == 0" (IS_ZERO: a whole number, both halves) or "a == null" (IS_NULL: a reference) - for the
 * value `id`, which is one of the two operations. The condition that holds when it is so: eq.
 */
int code_writer::test_zero(value_id id) {
    const operation &o = form.of(id);
    if(o.kind == IS_NULL) {
        a.data_constant(as::ALWAYS, as::O_CMP, true, 0, low_in(o.inputs[0], A.low), 0);
    } else {
        const pair tested = whole_in(o.inputs[0], A);
        a.data(as::ALWAYS, as::O_ORR, true, TEMP, tested.low, tested.high);
    }
    return as::C_EQ;
}

/**
 *      v = a < b;          (the six of `condition`; SAME_REFERENCE: a == b on two references)
 *
 * Nothing is written here when the only use is the BRANCH right behind: that writes the comparison and jumps on
 * the flags (write_flow.cpp, jump_if).
 */
void code_writer::write_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    if(o.kind == SAME_REFERENCE) {
        const int first = low_in(o.inputs[0], A.low);
        a.data(as::ALWAYS, as::O_CMP, true, 0, first, low_in(o.inputs[1], B.low));
        set_to_flag(id, as::C_EQ);
        return;
    }
    set_to_flag(id, compare_whole(o.inputs[0], o.inputs[1], (condition) o.detail));
}

/**
 *      v = a == 0;         (IS_NULL: a reference that is null)
 */
void code_writer::write_is_zero(value_id id) {
    if(is_folded_into_branch(id)) return;
    set_to_flag(id, test_zero(id));
}

/** to = left + right on decimals (- * / the same way: kind is the operation of the form) */
void code_writer::decimal_operation(operation_kind kind, int to, int left, int right) {
    const uint32_t bits = kind == DECIMAL_ADD ? 0x0E300B00u : kind == DECIMAL_SUBTRACT ? 0x0E300B40u
                        : kind == DECIMAL_MULTIPLY ? 0x0E200B00u : 0x0E800B00u;
    a.word(as::ALWAYS, bits | ((uint32_t) left << 16) | ((uint32_t) to << 12) | (uint32_t) right);
}

/**
 *      v = a + b;          on decimals (DECIMAL_SUBTRACT, _MULTIPLY, _DIVIDE)
 */
void code_writer::write_decimal_arithmetic(value_id id) {
    const operation &o = form.of(id);
    const int result = decimal_result(id, D0);
    const int left = decimal_in(o.inputs[0], D0);
    const int right = decimal_in(o.inputs[1], D1);
    decimal_operation(o.kind, result, left, right);
    keep_decimal_result(id, result);
}

/**
 *      v = -a;             a decimal: its sign bit turned over
 */
void code_writer::write_decimal_negate(value_id id) {
    const int result = decimal_result(id, D0);
    const int from = decimal_in(form.of(id).inputs[0], D0);
    a.word(as::ALWAYS, 0x0EB10B40u | ((uint32_t) result << 12) | (uint32_t) from);         // vneg
    keep_decimal_result(id, result);
}

/**
 * The flags of "left `how` right" on two decimals; gives back the condition that holds when it is so. How two
 * decimals compare gives four answers: less, equal, greater, "one is not a number". These conditions are picked so
 * that the last one makes every comparison false - and != true (as the first compiler's code picks them).
 */
int code_writer::compare_decimals(value_id left, value_id right, condition how) {
    const int first = decimal_in(left, D0);
    a.decimal_compare(first, decimal_in(right, D1));
    switch(how) {
        case LESS:              return as::C_MI;
        case GREATER:           return as::C_GT;
        case LESS_OR_EQUAL:     return as::C_LS;
        case GREATER_OR_EQUAL:  return as::C_GE;
        case EQUAL:             return as::C_EQ;
        default:                return as::C_NE;
    }
}

/**
 *      v = a < b;          two decimals (the six of `condition`): 1 or 0
 */
void code_writer::write_decimal_compare(value_id id) {
    if(is_folded_into_branch(id)) return;
    const operation &o = form.of(id);
    set_to_flag(id, compare_decimals(o.inputs[0], o.inputs[1], (condition) o.detail));
}

/**
 *      WHOLE_TO_DECIMAL    v = (double) a;                         the runtime: d0 = whole_to_decimal(r0:r1)
 *      BITS_AS_DECIMAL     v = the 64 bits of a, as a decimal
 *      BITS_AS_WHOLE       v = the 64 bits of a, as a whole number
 */
void code_writer::write_conversion(value_id id) {
    const operation &o = form.of(id);
    if(o.kind == BITS_AS_WHOLE) {
        const pair result = whole_result(id, A);
        const pair from = whole_in(o.inputs[0], result);        // (whole_in hands a decimal over as its bits)
        a.move(result.low, from.low);
        a.move(result.high, from.high);
        keep_whole_result(id, result);
        return;
    }

    if(o.kind == WHOLE_TO_DECIMAL) {
        const pair from = whole_in(o.inputs[0], A);
        a.move(A.low, from.low);
        a.move(A.high, from.high);
        call_cpp(reinterpret_cast<void*>(whole_to_decimal));
        const int result = decimal_result(id, D0);
        a.decimal_move(result, D0);
        keep_decimal_result(id, result);
        return;
    }

    const int result = decimal_result(id, D0);
    const int from = decimal_in(o.inputs[0], result);           // (decimal_in hands a whole number over as its bits)
    a.decimal_move(result, from);
    keep_decimal_result(id, result);
}

/**
 *      v = decimal_to_integer(a);          (stdimports.h: toward zero; "not a number" 0; too large the largest ...)
 *
 * The runtime: the processor's own conversion gives 32 bits.
 */
void code_writer::write_decimal_to_whole(value_id id) {
    const int from = decimal_in(form.of(id).inputs[0], D0);
    a.decimal_move(D0, from);
    call_cpp(reinterpret_cast<void*>(jit_rt_decimal_to_integer));
    set_whole(id, A);
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
