//
// FRAME STATES, GUARDS AND FALLING BACK (form_builder.h).
//
// The optimized code gives up at the START of a bytecode instruction: the first compiler's code then runs that
// instruction itself, from the beginning. So the frame state of an instruction is the picture of the VM BEFORE the
// instruction changed anything, and one state serves every guard of the instruction. That holds only while the
// guards of an instruction come before its writes - guard() says so when one does not.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

/** the frame state of the instruction being built: every frame slot up to the top of the stack, every VM register */
int form_builder::state_here() {
    if(state_of_instruction >= 0) return state_of_instruction;

    // The state is of the function being built AND of every function it was built into: the slots are the outermost
    // function's, from its slot 0 up to the top of the stack (form.h, built_function).
    frame_state state;
    state.of_function = at_function;
    state.pc = pc;
    state.top = first_slot + top;
    state.pointer = pointer;
    // (the object pointer can stand on a slot that was popped - POPOBJ_2: that slot is still part of the picture)
    int last = state.top;
    if(pointer.where == place::IN_SLOT && pointer.number > last) last = (int) pointer.number;
    // (read(v, now), not read(v): the state is not something the instruction reads)
    for(int slot = 0; slot <= last; slot++) {
        state.numbers.push_back(read(number_of_slot(slot), now));
        state.references.push_back(read(reference_of_slot(slot), now));
    }
    for(int n = 0; n < REGISTERS; n++) state.registers.push_back(read(vm_register(n), now));

    form.states.push_back(state);
    state_of_instruction = (int) form.states.size() - 1;
    return state_of_instruction;
}

/** "this is so - or fall back": the operation, with the instruction's frame state. Returns the guard. */
value_id form_builder::guard(operation_kind kind, value_id a, value_id b) {
    if(wrote && refused_because.empty())
        refused_because = "a guard behind a write in one instruction (the builder's own mistake)";
    const int state = state_here();
    const value_id made = make(kind, NO_VALUE, a, b);
    form.of(made).state = state;
    return made;
}

/** the reference, known not to be null from here on */
value_id form_builder::not_null(value_id reference) {
    guard(GUARD_NOT_NULL, reference);
    return reference;
}

/** the block ends here: the first compiler's code carries on at this instruction */
void form_builder::fall_back() {
    const int state = state_here();
    const value_id made = make(FALL_BACK, NO_VALUE);
    form.of(made).state = state;
    ended = true;
}

/** before a jump back: where the VM may stop this thread, switch the fiber, collect */
void form_builder::safe_point() {
    const int state = state_here();
    const value_id made = make(SAFE_POINT, NO_VALUE);
    form.of(made).state = state;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
