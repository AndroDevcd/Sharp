//
// THE INSTRUCTION FAMILIES: the frame's locals and the operand stack, through VM registers (form_builder.h).
//
// The operand stack is frame slots: `top` is the slot sp points at, a push writes slot top + 1, a pop reads slot top.
// "sp[k]" in a comment is the slot k above the top (k is 0 or negative).
//
// In the comments r is a VM register, a and b are frame slots, k is the number in the instruction's second word.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../types/vm_register.h"

namespace optimizing {

/** the value of the half of a slot that a push leaves alone (form.h, UNWRITTEN) */
value_id form_builder::unwritten(bool reference_half) {
    const value_id made = make(UNWRITTEN, reference_half ? REFERENCE : WHOLE);
    form.of(made).detail = reference_half ? 1 : 0;
    return made;
}

/** push a number: the slot above the top gets it - and its reference half is nobody's */
void form_builder::push_number(value_id value) {
    top++;
    number_to_slot(top, value);
    reference_to_slot(top, unwritten(true));
}

/** push a reference: the slot above the top gets it - and its number half is nobody's */
void form_builder::push_reference(value_id value) {
    top++;
    reference_to_slot(top, value);
    number_to_slot(top, unwritten(false));
}

value_id form_builder::pop_number() {
    const value_id value = read(number_slot(top));
    top--;
    return value;
}

value_id form_builder::pop_reference() {
    const value_id value = reference_in_slot(top);
    top--;
    return value;
}

/**
 *      LOADL r, a          regs[r] = fp[a]                 SMOVR_2 r, a        fp[a] = regs[r]
 *      SMOV r, k           regs[r] = sp[k]                 SMOVR r, k          sp[k] = regs[r]
 *      SMOVR_4 a; b        fp[a] = fp[b]
 *      ISTOREL a; k        fp[a] = k                       DISTOREL a; k       fp[a] = k as a decimal
 *      RETURNVAL r         fp[0] = regs[r]                 the number the function hands back
 * None of the copies asks what kind of number it moves, and none makes an operation.
 */
form_builder::built form_builder::build_local_moves() {
    switch(op) {
        case Opcode::LOADL:     number_to_register(GET_Ca(word), read(number_slot(GET_Cb(word)))); break;
        case Opcode::SMOVR_2:   number_to_slot(GET_Cb(word), read(vm_register(GET_Ca(word)))); break;
        case Opcode::SMOV:      number_to_register(GET_Ca(word), read(number_slot(top + GET_Cb(word)))); break;
        case Opcode::SMOVR:     number_to_slot(top + GET_Cb(word), read(vm_register(GET_Ca(word)))); break;
        case Opcode::SMOVR_4:   number_to_slot(GET_Da(word), read(number_slot(second_word()))); break;
        case Opcode::ISTOREL:   number_to_slot(GET_Da(word), whole_constant(second_word())); break;
        case Opcode::DISTOREL:  number_to_slot(GET_Da(word), decimal_constant((double) second_word())); break;
        default:                number_to_slot(0, read(vm_register(GET_Da(word)))); break;         // RETURNVAL
    }
    return BUILT;
}

/**
 *      ADDL r, a           fp[a] += regs[r]                (SUBL MULL ANDL ORL XORL; MODL: the remainder)
 *      DADDL r, a          the same on decimals            (DSUBL DMULL DDIVL)
 */
form_builder::built form_builder::build_local_arithmetic() {
    const int r = GET_Ca(word), a = GET_Cb(word);
    if(op == Opcode::MODL) {
        const value_id left = whole_in_slot(a);
        number_to_slot(a, whole_division(REMAINDER, left, whole_in_register(r)));
        return BUILT;
    }

    operation_kind kind;
    bool decimals = false;
    switch(op) {
        case Opcode::ADDL:  kind = ADD; break;
        case Opcode::SUBL:  kind = SUBTRACT; break;
        case Opcode::MULL:  kind = MULTIPLY; break;
        case Opcode::ANDL:  kind = BIT_AND; break;
        case Opcode::ORL:   kind = BIT_OR; break;
        case Opcode::XORL:  kind = BIT_XOR; break;
        case Opcode::DADDL: kind = DECIMAL_ADD; decimals = true; break;
        case Opcode::DSUBL: kind = DECIMAL_SUBTRACT; decimals = true; break;
        case Opcode::DMULL: kind = DECIMAL_MULTIPLY; decimals = true; break;
        default:            kind = DECIMAL_DIVIDE; decimals = true; break;      // DDIVL
    }
    const value_id left = decimals ? decimal_in_slot(a) : whole_in_slot(a);
    const value_id right = decimals ? decimal_in_register(r) : whole_in_register(r);
    number_to_slot(a, make(kind, decimals ? DECIMAL : WHOLE, left, right));
    return BUILT;
}

/**
 *      IADDL a; k          fp[a] += k                      (ISUBL IMULL; IMODL: the remainder)
 *      DIADDL a; k         the same on decimals            (DISUBL DIMULL DIDIVL)
 *      ISADD s; k          sp[s] += k                      (DISADD: a decimal)
 */
form_builder::built form_builder::build_local_arithmetic_with_constant() {
    const bool on_stack = op == Opcode::ISADD || op == Opcode::DISADD;
    const int a = on_stack ? top + GET_Da(word) : GET_Da(word);
    const int64_t k = second_word();

    operation_kind kind;
    bool decimals = false;
    switch(op) {
        case Opcode::IADDL: case Opcode::ISADD:     kind = ADD; break;
        case Opcode::ISUBL:                         kind = SUBTRACT; break;
        case Opcode::IMULL:                         kind = MULTIPLY; break;
        case Opcode::IMODL:                         kind = REMAINDER; break;
        case Opcode::DIADDL: case Opcode::DISADD:   kind = DECIMAL_ADD; decimals = true; break;
        case Opcode::DISUBL:                        kind = DECIMAL_SUBTRACT; decimals = true; break;
        case Opcode::DIMULL:                        kind = DECIMAL_MULTIPLY; decimals = true; break;
        default:                                    kind = DECIMAL_DIVIDE; decimals = true; break;      // DIDIVL
    }

    if(decimals) {
        const value_id left = decimal_in_slot(a);
        number_to_slot(a, make(kind, DECIMAL, left, decimal_constant((double) k)));
        return BUILT;
    }
    if(kind == REMAINDER && k == 0) return NOT_BUILT;       // (it raises)
    const value_id left = whole_in_slot(a);
    if(kind == REMAINDER && k == -1) number_to_slot(a, whole_constant(0));
    else number_to_slot(a, make(kind, WHOLE, left, whole_constant(k)));
    return BUILT;
}

/**
 *      RSTORE r            push regs[r]                    LOADVAL r           regs[r] = pop
 *      IPUSHL a            push fp[a]                      IPOPL a             fp[a] = pop
 *      ISTORE k            push k                          DISTORE k           push k as a decimal
 *      PUSHL a             push fp[a].obj                  POPL a              fp[a].obj = pop
 *      PUSHNULL            push null                       POP                 drop the top
 *      DUP                 push the reference on top once more
 *      SWAP                the two on top change places, both halves
 *      ITEST r             regs[r] = (pop is the same object as pop)
 */
form_builder::built form_builder::build_pushes_and_pops() {
    switch(op) {
        case Opcode::RSTORE:    push_number(read(vm_register(GET_Da(word)))); break;
        case Opcode::LOADVAL:   number_to_register(GET_Da(word), pop_number()); break;
        case Opcode::IPUSHL:    push_number(read(number_slot(GET_Da(word)))); break;
        case Opcode::IPOPL:     number_to_slot(GET_Da(word), pop_number()); break;
        case Opcode::ISTORE:    push_number(whole_constant(second_word())); break;
        case Opcode::DISTORE:   push_number(decimal_constant((double) second_word())); break;
        case Opcode::PUSHL:     push_reference(reference_in_slot(GET_Da(word))); break;
        case Opcode::POPL:      reference_to_slot(GET_Da(word), pop_reference()); break;
        case Opcode::PUSHNULL:  push_reference(make(NULL_REFERENCE, REFERENCE)); break;
        case Opcode::POP:       reference_to_slot(top, make(NULL_REFERENCE, REFERENCE)); top--; break;      // (the interpreter clears it)
        case Opcode::DUP:       push_reference(reference_in_slot(top)); break;
        case Opcode::SWAP: {
            // (the interpreter raises when fewer than two slots are on the whole stack: with two of our own frame it cannot be)
            if(top < 2) return NOT_BUILT;
            const value_id number = read(number_slot(top)), reference = reference_in_slot(top);
            number_to_slot(top, read(number_slot(top - 1)));
            reference_to_slot(top, reference_in_slot(top - 1));
            number_to_slot(top - 1, number);
            reference_to_slot(top - 1, reference);
            break;
        }
        default: {              // ITEST
            const value_id first = pop_reference();
            number_to_register(GET_Da(word), make(SAME_REFERENCE, WHOLE, first, pop_reference()));
            break;
        }
    }
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
