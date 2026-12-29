//
// THE INSTRUCTION FAMILIES: whole numbers and decimals (form_builder.h). Each function here builds the instructions
// its comment lists; d, a, b are the instruction's three operands, k the number in its second word.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

value_id form_builder::whole_operation(operation_kind kind, value_id a, value_id b) {
    return make(kind, WHOLE, a, b);
}

/**
 *      ADD_S d, a, b       fp[d] = fp[a] + fp[b]           (SUB MUL AND OR XOR SHL SHR)
 */
form_builder::built form_builder::build_slot_arithmetic() {
    operation_kind kind;
    switch(op) {
        case Opcode::ADD_S: kind = ADD; break;
        case Opcode::SUB_S: kind = SUBTRACT; break;
        case Opcode::MUL_S: kind = MULTIPLY; break;
        case Opcode::AND_S: kind = BIT_AND; break;
        case Opcode::OR_S:  kind = BIT_OR; break;
        case Opcode::XOR_S: kind = BIT_XOR; break;
        case Opcode::SHL_S: kind = SHIFT_LEFT; break;
        default:            kind = SHIFT_RIGHT; break;
    }
    const int d = GET_Ba(word), a = GET_Bb(word), b = GET_Bc(word);
    number_to_slot(d, whole_operation(kind, whole_in_slot(a), whole_in_slot(b)));
    return BUILT;
}

/**
 *      IADD_S d, a; k      fp[d] = fp[a] + k               (ISUB IMUL IAND IOR IXOR ISHL ISHR)
 *      IDIV_S d, a; k      fp[d] = fp[a] / k, toward zero  (IMOD: the remainder)
 * A division by 0 raises: that is left to the first compiler. By -1 no division is made at all - the smallest
 * number divided by -1 is itself in Sharp, and the processor's division would stop the program on it.
 */
form_builder::built form_builder::build_slot_arithmetic_with_constant() {
    const int d = GET_Ba(word), a = GET_Bb(word);
    const int64_t k = second_word();

    if(op == Opcode::IDIV_S || op == Opcode::IMOD_S) {
        if(k == 0) return NOT_BUILT;
        const value_id left = whole_in_slot(a);
        if(k == -1) number_to_slot(d, op == Opcode::IDIV_S ? make(NEGATE, WHOLE, left) : whole_constant(0));
        else number_to_slot(d, whole_operation(op == Opcode::IDIV_S ? DIVIDE : REMAINDER, left, whole_constant(k)));
        return BUILT;
    }

    operation_kind kind;
    switch(op) {
        case Opcode::IADD_S: kind = ADD; break;
        case Opcode::ISUB_S: kind = SUBTRACT; break;
        case Opcode::IMUL_S: kind = MULTIPLY; break;
        case Opcode::IAND_S: kind = BIT_AND; break;
        case Opcode::IOR_S:  kind = BIT_OR; break;
        case Opcode::IXOR_S: kind = BIT_XOR; break;
        case Opcode::ISHL_S: kind = SHIFT_LEFT; break;
        default:             kind = SHIFT_RIGHT; break;
    }
    const value_id left = whole_in_slot(a);
    number_to_slot(d, whole_operation(kind, left, whole_constant(k)));
    return BUILT;
}

/**
 *      DADD_S d, a, b      fp[d] = fp[a] + fp[b], decimals     (DSUB DMUL DDIV)
 *      I2D_S d, a          fp[d] = (double) fp[a]
 *      D2I_S d, a          fp[d] = decimal_to_integer(fp[a])
 *      DMATH_S d, a, c     fp[d] = function number c of fp[a]
 */
form_builder::built form_builder::build_slot_decimals() {
    const int d = GET_Ba(word), a = GET_Bb(word), b = GET_Bc(word);

    if(op == Opcode::I2D_S) { number_to_slot(d, make(WHOLE_TO_DECIMAL, DECIMAL, whole_in_slot(a))); return BUILT; }
    if(op == Opcode::D2I_S) { number_to_slot(d, make(DECIMAL_TO_WHOLE, WHOLE, decimal_in_slot(a))); return BUILT; }
    if(op == Opcode::DMATH_S) {
        const value_id made = make(DECIMAL_MATH, DECIMAL, decimal_in_slot(a));
        form.of(made).detail = b;
        number_to_slot(d, made);
        return BUILT;
    }

    operation_kind kind;
    switch(op) {
        case Opcode::DADD_S: kind = DECIMAL_ADD; break;
        case Opcode::DSUB_S: kind = DECIMAL_SUBTRACT; break;
        case Opcode::DMUL_S: kind = DECIMAL_MULTIPLY; break;
        default:             kind = DECIMAL_DIVIDE; break;
    }
    const value_id left = decimal_in_slot(a);
    number_to_slot(d, make(kind, DECIMAL, left, decimal_in_slot(b)));
    return BUILT;
}

/**
 *      NOT_S d, a          fp[d] = !fp[a]
 *      MOV8_S d, a         fp[d] = fp[a] cut to 8 bits, with its sign      (MOV16 MOV32; MOVU8 MOVU16 MOVU32: without)
 */
form_builder::built form_builder::build_slot_copies() {
    const int d = GET_Ba(word), a = GET_Bb(word);
    if(op == Opcode::NOT_S) { number_to_slot(d, make(IS_ZERO, WHOLE, whole_in_slot(a))); return BUILT; }

    int bits;
    bool with_sign;
    switch(op) {
        case Opcode::MOV8_S:   bits = 8;  with_sign = true;  break;
        case Opcode::MOV16_S:  bits = 16; with_sign = true;  break;
        case Opcode::MOV32_S:  bits = 32; with_sign = true;  break;
        case Opcode::MOVU8_S:  bits = 8;  with_sign = false; break;
        case Opcode::MOVU16_S: bits = 16; with_sign = false; break;
        default:               bits = 32; with_sign = false; break;
    }
    const value_id made = make(NARROW, WHOLE, whole_in_slot(a));
    form.of(made).detail = bits;
    form.of(made).number = with_sign ? 1 : 0;
    number_to_slot(d, made);
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
