//
// THE INSTRUCTION FAMILIES: jumps and returns (form_builder.h). A jump ends the block; where it leads is another
// block (connect). A jump back - to this instruction or one before it - is where a loop turns, and gets a SAFE_POINT
// before it.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../types/vm_register.h"

namespace optimizing {

/** the block ends: on to the block at target_pc */
void form_builder::jump_to(Int target_pc) {
    if(target_pc <= pc) safe_point();
    make(JUMP, NO_VALUE);
    connect(block_at(target_pc));
    ended = true;
}

/**
 * The block ends: to target_pc when (is_true != 0) == sense, else to next_pc.
 * (A BRANCH goes its first way when its input is not 0: so the two ways are put in that order.)
 * `safe_point_is_there`: the caller put the safe point of a jump back in already (build_slot_jump).
 */
void form_builder::branch_to(value_id is_true, Int target_pc, Int next_pc, bool sense, bool safe_point_is_there) {
    if(target_pc <= pc && !safe_point_is_there) safe_point();
    make(BRANCH, NO_VALUE, is_true);
    connect(block_at(sense ? target_pc : next_pc));
    connect(block_at(sense ? next_pc : target_pc));
    ended = true;
}

/**
 *      JMP t               goto t
 *      JE t                if(cmt != 0) goto t             (cmt: the VM register comparisons write)
 *      JNE t               if(cmt == 0) goto t
 */
form_builder::built form_builder::build_jump() {
    const Int target = GET_Da(word);
    if(op == Opcode::JMP) { jump_to(target); return BUILT; }
    branch_to(whole_in_register(CMT), target, pc + 1, op == Opcode::JE);
    return BUILT;
}

/**
 *      JTAB_S a; low; count        a `when` over whole numbers: the `count` instructions behind it are JMPs, one for
 *                                  each of low, low + 1 ...; fp[a] picks its own, any other number goes on behind them
 * A SWITCH: it leads to the block of each of those JMPs, in order, and last to the block behind them. (Each JMP is a
 * block of its own - an instruction behind a jump always is - and is built as any JMP.)
 */
form_builder::built form_builder::build_when_table() {
    const int64_t low = (int32_t) code[pc + 1];
    const Int entries = (Int) (uint32_t) code[pc + 2];
    if(entries <= 0 || pc + 3 + entries >= count) return NOT_BUILT;
    for(Int i = 0; i < entries; i++) {
        if(GET_OP(code[pc + 3 + i]) != Opcode::JMP) return NOT_BUILT;
    }

    const value_id made = make(SWITCH, NO_VALUE, whole_in_slot(GET_Da(word)));
    form.of(made).number = low;
    form.of(made).detail = (int32_t) entries;
    for(Int i = 0; i <= entries; i++) connect(block_at(pc + 3 + i));
    ended = true;
    return BUILT;
}

/**
 *      STREQ a, b, c       regs[a] = the objects of frame slots b and c hold the same characters: 1 or 0
 *      STRHASH a, b        regs[a] = the hash of the text in the object of frame slot b
 * Both may ask the runtime, which may raise: they have a frame state to fall back at.
 */
form_builder::built form_builder::build_texts() {
    value_id made;
    int into;
    if(op == Opcode::STREQ) {
        made = make(TEXT_SAME, WHOLE, reference_in_slot(GET_Bb(word)), reference_in_slot(GET_Bc(word)));
        into = GET_Ba(word);
    } else {
        made = make(TEXT_HASH, WHOLE, reference_in_slot(GET_Cb(word)));
        into = GET_Ca(word);
    }
    form.of(made).state = state_here();
    number_to_register(into, made);
    return BUILT;
}

/**
 * What a two-word jump of the slot forms asks: 1 or 0.
 *      JLT_S a, b          fp[a] < fp[b]                   (JGT JLE JGE JEQ JNE; DJ...: decimals)
 *      JLT_K a, k          fp[a] < k                       (the same six, and their decimal six)
 *      JNZ_S a   JZ_S a    fp[a]                           (the jump itself says which way: build_slot_jump)
 *      JNULL_S a           fp[a].obj is null
 */
value_id form_builder::slot_jump_condition() {
    if(op == Opcode::JNZ_S || op == Opcode::JZ_S) return whole_in_slot(GET_Da(word));
    if(op == Opcode::JNULL_S) return make(IS_NULL, WHOLE, reference_in_slot(GET_Ba(word)));

    const bool with_constant = op >= Opcode::JLT_K;
    const int first = with_constant ? Opcode::JLT_K : Opcode::JLT_S;        // six whole comparisons, then the six decimal
    const bool decimals = op - first >= 6;
    const condition how = (condition) ((op - first) % 6);                   // (in the order of `condition`: form.h)
    const int a = GET_Ba(word), b = GET_Bb(word);

    value_id left, right;
    if(decimals) {
        left = decimal_in_slot(a);
        right = with_constant ? decimal_constant((double) b) : decimal_in_slot(b);
    } else {
        left = whole_in_slot(a);
        right = with_constant ? whole_constant(b) : whole_in_slot(b);
    }
    const value_id made = make(decimals ? DECIMAL_COMPARE : COMPARE, WHOLE, left, right);
    form.of(made).detail = how;
    return made;
}

/**
 *      J.._S a, b, sense; t        if((condition) == sense) goto t         (slot_jump_condition says the condition)
 *      JNZ_S a; t   JZ_S a; t      if(fp[a] != 0) goto t  /  if(fp[a] == 0) goto t
 *
 * A jump back gets its safe point BEFORE the comparison, so that the comparison stands right in front of the branch:
 * the code writer then makes one compare-and-jump of the two, and nothing the comparison reads has to wait across
 * the safe point (two references could not: layout/live_ranges.cpp).
 */
form_builder::built form_builder::build_slot_jump() {
    bool sense;
    if(op == Opcode::JNZ_S) sense = true;
    else if(op == Opcode::JZ_S) sense = false;
    else sense = GET_Bc(word) != 0;

    const bool jumps_back = second_word() <= pc;
    if(jumps_back) safe_point();
    const value_id is_true = slot_jump_condition();
    branch_to(is_true, second_word(), pc + 2, sense, jumps_back);
    return BUILT;
}

/**
 *      RETURNVAL_S a       fp[0] = fp[a]                   the number the function hands back
 *      RETURNOBJ_S a       fp[0].obj = fp[a].obj           the object it hands back
 *      RET 0               the function is over            (RET 1 - it ends with an error - is the first compiler's)
 * A RETURN is given both halves of frame slot 0: that is where the caller looks. Its frame state is read for the VM
 * registers only.
 */
form_builder::built form_builder::build_return() {
    if(op == Opcode::RETURNVAL_S) { number_to_slot(0, read(number_slot(GET_Da(word)))); return BUILT; }
    if(op == Opcode::RETURNOBJ_S) { reference_to_slot(0, reference_in_slot(GET_Da(word))); return BUILT; }

    if(GET_Da(word) != 0) return NOT_BUILT;
    if(at_function != 0) { leave_built_in_callee(); return BUILT; }     // (a callee that was built in: build_calls.cpp)
    const value_id number = read(number_slot(0));
    const value_id made = make(RETURN, NO_VALUE, number, reference_in_slot(0));
    form.of(made).state = state_here();     // (for the VM registers: the caller finds them as this function left them)
    using_now->returns = true;
    ended = true;
    return BUILT;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
