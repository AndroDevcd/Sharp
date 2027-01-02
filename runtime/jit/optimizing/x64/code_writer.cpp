//
// See code_writer.h. This file: write() - what is written in which order - and the one place that says which
// writer an operation goes to.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

using namespace asmjit;

namespace optimizing {
namespace x64 {

code_writer::code_writer(x86::Assembler &a, const function_form &form, const function_layout &layout,
                         jit_compiled_function *first_compilers)
    : writer_plans(form, layout), a(a), first_compilers(first_compilers) {
    // (a multiple of 16: with the first compiler's 24 bytes and the return address, rsp stays one too)
    // (the layout's places, and one more for the VM's object pointer: pointer_place)
    own_bytes = (8 * (layout.frame_places + 1) + 15) & ~15;
}

/**
 * The whole function:
 *
 *      the two entries                     (they run on into the first block)
 *      the blocks, in the form's order
 *      the ways between blocks that have moves to make, each behind a label of its own
 *      one piece for every frame state a guard can fall back to
 *      the decimal constants the code reads (write_moves.cpp)
 */
bool code_writer::write() {
    count_uses();
    direct_entry = a.newLabel();
    door_entry = a.newLabel();
    no_room = a.newLabel();
    for(size_t b = 0; b < form.blocks.size(); b++) block_labels.push_back(a.newLabel());
    for(size_t s = 0; s < form.states.size(); s++) fall_back_labels.push_back(a.newLabel());
    for(size_t s = 0; s < form.states.size(); s++) quiet_fall_back_labels.push_back(a.newLabel());
    fall_back_wanted.assign(form.states.size(), false);

    note_what_comes("(the entries)");
    write_entries();
    for(size_t b = 0; b < form.blocks.size() && !failed; b++) {
        if(form.blocks[b].reached) write_block((block_id) b);
    }
    note_what_comes("(the ways between blocks)");
    write_ways_with_moves();
    note_what_comes("(the looks at a signal)");
    write_signal_looks();
    note_what_comes("(telling the collector)");
    write_collector_calls();
    note_what_comes("(objects the runtime makes)");
    write_runtime_made_objects();
    note_what_comes("(calls that did not finish)");
    write_calls_not_finished();
    note_what_comes("(the fall backs)");
    write_fall_backs();
    note_what_comes("(the decimal constants)");
    write_kept_constants();
    return !failed;
}

/** for the debug VM's map of the code (x64_code.cpp, SHARP_OPTIMIZE_MAP): from here on, `what` is being written */
void code_writer::note_what_comes(const char *what) {
#ifdef SHARP_DEBUG_VM
    written_at.emplace_back((size_t) a.offset(), what);
#else
    (void) what;
#endif
}

void code_writer::write_block(block_id which) {
    a.bind(block_labels[(size_t) which]);
    for(value_id id : form.blocks[(size_t) which].operations) {
        if(failed) return;
        note_what_comes(name_of(form.of(id).kind));
        write_operation(id);
    }
}

void code_writer::cannot_write(operation_kind kind) {
    failed = true;
    not_written = kind;
}

void code_writer::write_operation(value_id id) {
    const operation_kind kind = form.of(id).kind;
    switch(kind) {
        // ---- nothing is written where these stand: a constant is in the instruction that uses it, a JOIN was
        //      filled in on the way into its block
        case WHOLE_CONSTANT: case DECIMAL_CONSTANT: case NULL_REFERENCE: case UNWRITTEN: case JOIN:
            return;
        case ENTRY_NUMBER: case ENTRY_REFERENCE: case ENTRY_REGISTER:
        case AFTER_CALL_NUMBER: case AFTER_CALL_REFERENCE: case AFTER_CALL_REGISTER:
            return write_fiber_value(id);
        case CALL:                              return write_call(id);

        case ADD: case SUBTRACT: case MULTIPLY: case BIT_AND: case BIT_OR: case BIT_XOR:
            return write_whole_arithmetic(id);
        case SHIFT_LEFT: case SHIFT_RIGHT:      return write_shift(id);
        case ROTATE_RIGHT:                      return write_rotate(id);
        case DIVIDE: case REMAINDER:            return write_division(id);
        case NEGATE:                            return write_negate(id);
        case NARROW:                            return write_narrow(id);
        case COMPARE: case SAME_REFERENCE:      return write_compare(id);
        case IS_ZERO: case IS_NULL:             return write_is_zero(id);

        case DECIMAL_ADD: case DECIMAL_SUBTRACT: case DECIMAL_MULTIPLY: case DECIMAL_DIVIDE:
            return write_decimal_arithmetic(id);
        case DECIMAL_NEGATE:                    return write_decimal_negate(id);
        case DECIMAL_COMPARE:                   return write_decimal_compare(id);
        case WHOLE_TO_DECIMAL: case BITS_AS_DECIMAL: case BITS_AS_WHOLE:
            return write_conversion(id);

        case READ_FIELD:                        return write_read_field(id);
        case WRITE_FIELD:                       return write_write_field(id);
        case READ_REFERENCE_FIELD:              return write_read_reference_field(id);
        case LENGTH_OF:                         return write_length_of(id);
        case READ_ELEMENT:                      return write_read_element(id);
        case WRITE_ELEMENT:                     return write_write_element(id);
        case ATOMIC_STEP:                       return write_atomic_step(id);
        case READ_REFERENCE_ELEMENT:            return write_read_reference_element(id);
        case STATICS_OF:                        return write_statics_of(id);

        case GUARD_NOT_NULL: case GUARD_HOLDS_NUMBERS: case GUARD_INSIDE: case GUARD_NOT_ZERO:
            return write_guard(id);
        case SAFE_POINT:                        return write_safe_point(id);

        case JUMP:                              return write_jump(id);
        case BRANCH:                            return write_branch(id);
        case SWITCH:                            return write_switch(id);
        case TEXT_SAME:                         return write_text_same(id);
        case TEXT_HASH:                         return write_text_hash(id);
        case RETURN:                            return write_return(id);
        case FALL_BACK:                         a.jmp(fall_back_at(form.of(id).state)); return;

        case NEW_OBJECT: case NEW_NUMBER_ARRAY: case NEW_REFERENCE_ARRAY: case NEW_CLASS_ARRAY: case NEW_STRING:
            return write_new_object(id);
        case WRITE_REFERENCE_FIELD:             return write_write_reference_field(id);
        case WRITE_REFERENCE_ELEMENT:           return write_write_reference_element(id);
        case DECIMAL_TO_WHOLE:                  return write_decimal_to_whole(id);
        case CLASS_OF:                          return write_class_of(id);
        case IS_OF_TYPE:                        return write_is_of_type(id);
        case GUARD_IS_OF_CLASS: case GUARD_IS_EXACTLY:
            return write_class_guard(id);
        case GUARD_IS_NUMBER_ARRAY:             return write_number_array_guard(id);
        case GUARD_ROOM_FOR_CALLERS:            return write_room_guard(id);
        case DECIMAL_MATH:                      return write_decimal_math(id);
    }
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
