//
// THE INSTRUCTION FAMILIES: the VM's registers (form_builder.h). These are the older forms - an operand is loaded
// into a register, worked on there, and stored back by another instruction. In the form a register is one more
// variable: a load is a read of one variable and a write of another, and no operation at all.
//
// In the comments r, a, b, c are VM registers and k is the number in the instruction's second word.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../types/vm_register.h"
#include "../../../virtual_machine.h"

namespace optimizing {

/** left / right or left % right on whole numbers. Dividing by 0 raises: guarded, so the first compiler does that. */
value_id form_builder::whole_division(operation_kind kind, value_id left, value_id right) {
    guard(GUARD_NOT_ZERO, right);
    return make(kind, WHOLE, left, right);
}

value_id form_builder::compare(bool decimals, condition how, value_id left, value_id right) {
    const value_id made = make(decimals ? DECIMAL_COMPARE : COMPARE, WHOLE, left, right);
    form.of(made).detail = how;
    return made;
}

/** a function of the C library's (math_functions.cpp: its number) of one decimal, or of two */
value_id form_builder::decimal_math(int function_number, value_id a, value_id b) {
    const value_id made = make(DECIMAL_MATH, DECIMAL, a, b);
    form.of(made).detail = function_number;
    return made;
}

/**
 *      ADD a, b, c         regs[c] = regs[a] + regs[b]             (SUB MUL SHL SHR)
 *      MOD a, b, c         regs[c] = regs[a] % regs[b]             (WDIV: the quotient)
 *      DADD a, b, c        the same on decimals                    (DSUB DMUL DDIV; DEXP: a to the power of b)
 */
form_builder::built form_builder::build_register_arithmetic() {
    const int a = GET_Ba(word), b = GET_Bb(word), c = GET_Bc(word);

    if(op == Opcode::MOD || op == Opcode::WDIV) {
        const value_id left = whole_in_register(a);
        number_to_register(c, whole_division(op == Opcode::MOD ? REMAINDER : DIVIDE, left, whole_in_register(b)));
        return BUILT;
    }
    if(op == Opcode::DEXP) {
        const value_id left = decimal_in_register(a);
        number_to_register(c, decimal_math(0xd, left, decimal_in_register(b)));
        return BUILT;
    }

    operation_kind kind;
    bool decimals = false;
    switch(op) {
        case Opcode::ADD:  kind = ADD; break;
        case Opcode::SUB:  kind = SUBTRACT; break;
        case Opcode::MUL:  kind = MULTIPLY; break;
        case Opcode::SHL:  kind = SHIFT_LEFT; break;
        case Opcode::SHR:  kind = SHIFT_RIGHT; break;
        case Opcode::DADD: kind = DECIMAL_ADD; decimals = true; break;
        case Opcode::DSUB: kind = DECIMAL_SUBTRACT; decimals = true; break;
        case Opcode::DMUL: kind = DECIMAL_MULTIPLY; decimals = true; break;
        default:           kind = DECIMAL_DIVIDE; decimals = true; break;
    }
    const value_id left = decimals ? decimal_in_register(a) : whole_in_register(a);
    const value_id right = decimals ? decimal_in_register(b) : whole_in_register(b);
    number_to_register(c, make(kind, decimals ? DECIMAL : WHOLE, left, right));
    return BUILT;
}

/**
 *      IADD r; k           regs[r] += k                            (ISUB IMUL; IMOD: the remainder)
 *      INC r    DEC r      regs[r] += 1 / -= 1
 *      DIADD r; k          the same on decimals                    (DISUB DIMUL DIDIV; DINC DDEC)
 */
form_builder::built form_builder::build_register_arithmetic_with_constant() {
    const int r = GET_Da(word);
    const bool one = op == Opcode::INC || op == Opcode::DEC || op == Opcode::DINC || op == Opcode::DDEC;
    const int64_t k = one ? 1 : second_word();

    operation_kind kind;
    bool decimals = false;
    switch(op) {
        case Opcode::IADD: case Opcode::INC:    kind = ADD; break;
        case Opcode::ISUB: case Opcode::DEC:    kind = SUBTRACT; break;
        case Opcode::IMUL:                      kind = MULTIPLY; break;
        case Opcode::IMOD:                      kind = REMAINDER; break;
        case Opcode::DIADD: case Opcode::DINC:  kind = DECIMAL_ADD; decimals = true; break;
        case Opcode::DISUB: case Opcode::DDEC:  kind = DECIMAL_SUBTRACT; decimals = true; break;
        case Opcode::DIMUL:                     kind = DECIMAL_MULTIPLY; decimals = true; break;
        default:                                kind = DECIMAL_DIVIDE; decimals = true; break;
    }

    if(decimals) {
        const value_id left = decimal_in_register(r);
        number_to_register(r, make(kind, DECIMAL, left, decimal_constant((double) k)));
        return BUILT;
    }
    if(kind == REMAINDER && k == 0) return NOT_BUILT;       // (it raises)
    const value_id left = whole_in_register(r);
    if(kind == REMAINDER && k == -1) number_to_register(r, whole_constant(0));
    else number_to_register(r, make(kind, WHOLE, left, whole_constant(k)));
    return BUILT;
}

/**
 *      MOVI r; k           regs[r] = k                             (DMOVI: as a decimal)
 *      LDC r, n            regs[r] = the program's n-th decimal constant
 *      MOVR a, b           regs[a] = regs[b]                       (MOV64, MOVU64: the same)
 *      MOV8 a, b           regs[a] = regs[b] cut to 8 bits, with its sign      (MOV16 MOV32; MOVU8 MOVU16 MOVU32: without)
 */
form_builder::built form_builder::build_register_copies() {
    if(op == Opcode::MOVI)  { number_to_register(GET_Da(word), whole_constant(second_word())); return BUILT; }
    if(op == Opcode::DMOVI) { number_to_register(GET_Da(word), decimal_constant((double) second_word())); return BUILT; }

    const int a = GET_Ca(word), b = GET_Cb(word);
    if(op == Opcode::LDC) { number_to_register(a, decimal_constant(vm.constants[b])); return BUILT; }
    if(op == Opcode::MOVR || op == Opcode::MOV64 || op == Opcode::MOVU64) {
        number_to_register(a, read(vm_register(b)));
        return BUILT;
    }

    int bits;
    bool with_sign;
    switch(op) {
        case Opcode::MOV8:   bits = 8;  with_sign = true;  break;
        case Opcode::MOV16:  bits = 16; with_sign = true;  break;
        case Opcode::MOV32:  bits = 32; with_sign = true;  break;
        case Opcode::MOVU8:  bits = 8;  with_sign = false; break;
        case Opcode::MOVU16: bits = 16; with_sign = false; break;
        default:             bits = 32; with_sign = false; break;
    }
    const value_id made = make(NARROW, WHOLE, whole_in_register(b));
    form.of(made).detail = bits;
    form.of(made).number = with_sign ? 1 : 0;
    number_to_register(a, made);
    return BUILT;
}

/**
 *      NEG a, b            regs[a] = -regs[b]                      (DNEG: a decimal)
 *      NOT a, b            regs[a] = regs[b] == 0                  (DNOT: regs[b] == 0.0)
 *      I2D a, b            regs[a] = (double) regs[b]
 *      D2I a, b            regs[a] = decimal_to_integer(regs[b])
 *      DSQRT a, b          regs[a] = sqrt(regs[b])                 (DFLOOR DCEIL DABS)
 *      DMATH a, b, c       regs[a] = function number c of regs[b], and of regs[egx]
 */
form_builder::built form_builder::build_register_conversions() {
    if(op == Opcode::DMATH) {
        const value_id first = decimal_in_register(GET_Bb(word));
        number_to_register(GET_Ba(word), decimal_math(GET_Bc(word), first, decimal_in_register(EGX)));
        return BUILT;
    }

    const int a = GET_Ca(word), b = GET_Cb(word);
    switch(op) {
        case Opcode::NEG:    number_to_register(a, make(NEGATE, WHOLE, whole_in_register(b))); break;
        case Opcode::DNEG:   number_to_register(a, make(DECIMAL_NEGATE, DECIMAL, decimal_in_register(b))); break;
        case Opcode::NOT:    number_to_register(a, make(IS_ZERO, WHOLE, whole_in_register(b))); break;
        case Opcode::DNOT: {
            const value_id value = decimal_in_register(b);
            number_to_register(a, compare(true, EQUAL, value, decimal_constant(0)));
            break;
        }
        case Opcode::I2D:    number_to_register(a, make(WHOLE_TO_DECIMAL, DECIMAL, whole_in_register(b))); break;
        case Opcode::D2I:    number_to_register(a, make(DECIMAL_TO_WHOLE, WHOLE, decimal_in_register(b))); break;
        case Opcode::DSQRT:  number_to_register(a, decimal_math(0xe, decimal_in_register(b))); break;
        case Opcode::DFLOOR: number_to_register(a, decimal_math(0x10, decimal_in_register(b))); break;
        case Opcode::DCEIL:  number_to_register(a, decimal_math(0xf, decimal_in_register(b))); break;
        default:             number_to_register(a, decimal_math(0x11, decimal_in_register(b))); break;      // DABS
    }
    return BUILT;
}

/**
 *      LT a, b             cmt = regs[a] < regs[b]                 (GT LTE GTE; DLT ...: decimals)
 *      TEST a, b           bmr = regs[a] == regs[b]                (TNE: !=; DTEST DTNE: decimals)
 *      CMP r; k            cmt = regs[r] == k                      (DCMP: a decimal)
 *      AND a, b            bmr = regs[a] != 0 && regs[b] != 0
 *      UAND a, b           bmr = regs[a] & regs[b]                 (OR: |   XOR: ^)
 */
form_builder::built form_builder::build_register_comparisons() {
    if(op == Opcode::CMP || op == Opcode::DCMP) {
        const bool decimals = op == Opcode::DCMP;
        const value_id left = decimals ? decimal_in_register(GET_Da(word)) : whole_in_register(GET_Da(word));
        const value_id right = decimals ? decimal_constant((double) second_word()) : whole_constant(second_word());
        number_to_register(CMT, compare(decimals, EQUAL, left, right));
        return BUILT;
    }

    const int a = GET_Ca(word), b = GET_Cb(word);
    if(op == Opcode::UAND || op == Opcode::OR || op == Opcode::XOR || op == Opcode::AND) {
        value_id left = whole_in_register(a), right = whole_in_register(b);
        if(op == Opcode::AND) {
            left = compare(false, NOT_EQUAL, left, whole_constant(0));
            right = compare(false, NOT_EQUAL, right, whole_constant(0));
        }
        number_to_register(BMR, make(op == Opcode::OR ? BIT_OR : op == Opcode::XOR ? BIT_XOR : BIT_AND, WHOLE, left, right));
        return BUILT;
    }

    condition how;
    bool decimals = false;
    int into = CMT;
    switch(op) {
        case Opcode::LT:    how = LESS; break;
        case Opcode::GT:    how = GREATER; break;
        case Opcode::LTE:   how = LESS_OR_EQUAL; break;
        case Opcode::GTE:   how = GREATER_OR_EQUAL; break;
        case Opcode::TEST:  how = EQUAL; into = BMR; break;
        case Opcode::TNE:   how = NOT_EQUAL; into = BMR; break;
        case Opcode::DLT:   how = LESS; decimals = true; break;
        case Opcode::DGT:   how = GREATER; decimals = true; break;
        case Opcode::DLTE:  how = LESS_OR_EQUAL; decimals = true; break;
        case Opcode::DGTE:  how = GREATER_OR_EQUAL; decimals = true; break;
        case Opcode::DTEST: how = EQUAL; decimals = true; into = BMR; break;
        default:            how = NOT_EQUAL; decimals = true; into = BMR; break;       // DTNE
    }
    const value_id left = decimals ? decimal_in_register(a) : whole_in_register(a);
    const value_id right = decimals ? decimal_in_register(b) : whole_in_register(b);
    number_to_register(into, compare(decimals, how, left, right));
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
