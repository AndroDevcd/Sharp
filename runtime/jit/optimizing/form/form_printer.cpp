//
// THE FORM AS TEXT (form.h), one operation a line:
//
//      block 2   (from pc 14)   comes from: 1, 3
//          v21 = join v7, v30
//          v24 = read_element v3, v21   [64 bits]
//          v25 = add v21, v24
//          guard_inside v21, v9   {state 4}
//          branch v26 -> block 3, block 5
//
// and behind the blocks the frame states: for each, the instruction to carry on at and which value belongs where.
//

#include "form.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../virtual_machine.h"
#include <sstream>

namespace optimizing {

const char *name_of(operation_kind kind) {
    switch(kind) {
        case WHOLE_CONSTANT: return "whole";
        case DECIMAL_CONSTANT: return "decimal";
        case NULL_REFERENCE: return "null";
        case UNWRITTEN: return "unwritten";
        case ENTRY_NUMBER: return "entry_number";
        case ENTRY_REFERENCE: return "entry_reference";
        case ENTRY_REGISTER: return "entry_register";
        case JOIN: return "join";
        case ADD: return "add";
        case SUBTRACT: return "subtract";
        case MULTIPLY: return "multiply";
        case DIVIDE: return "divide";
        case REMAINDER: return "remainder";
        case BIT_AND: return "bit_and";
        case BIT_OR: return "bit_or";
        case BIT_XOR: return "bit_xor";
        case SHIFT_LEFT: return "shift_left";
        case SHIFT_RIGHT: return "shift_right";
        case ROTATE_RIGHT: return "rotate_right";
        case NEGATE: return "negate";
        case NARROW: return "narrow";
        case COMPARE: return "compare";
        case IS_ZERO: return "is_zero";
        case DECIMAL_ADD: return "decimal_add";
        case DECIMAL_SUBTRACT: return "decimal_subtract";
        case DECIMAL_MULTIPLY: return "decimal_multiply";
        case DECIMAL_DIVIDE: return "decimal_divide";
        case DECIMAL_NEGATE: return "decimal_negate";
        case DECIMAL_COMPARE: return "decimal_compare";
        case DECIMAL_MATH: return "decimal_math";
        case WHOLE_TO_DECIMAL: return "whole_to_decimal";
        case DECIMAL_TO_WHOLE: return "decimal_to_whole";
        case BITS_AS_DECIMAL: return "bits_as_decimal";
        case BITS_AS_WHOLE: return "bits_as_whole";
        case IS_NULL: return "is_null";
        case SAME_REFERENCE: return "same_reference";
        case CLASS_OF: return "class_of";
        case STATICS_OF: return "statics_of";
        case READ_FIELD: return "read_field";
        case WRITE_FIELD: return "write_field";
        case READ_REFERENCE_FIELD: return "read_reference_field";
        case WRITE_REFERENCE_FIELD: return "write_reference_field";
        case LENGTH_OF: return "length_of";
        case READ_ELEMENT: return "read_element";
        case WRITE_ELEMENT: return "write_element";
        case READ_REFERENCE_ELEMENT: return "read_reference_element";
        case WRITE_REFERENCE_ELEMENT: return "write_reference_element";
        case GUARD_NOT_NULL: return "guard_not_null";
        case GUARD_HOLDS_NUMBERS: return "guard_holds_numbers";
        case GUARD_INSIDE: return "guard_inside";
        case GUARD_NOT_ZERO: return "guard_not_zero";
        case GUARD_IS_OF_CLASS: return "guard_is_of_class";
        case GUARD_IS_EXACTLY: return "guard_is_exactly";
        case GUARD_IS_NUMBER_ARRAY: return "guard_is_number_array";
        case GUARD_ROOM_FOR_CALLERS: return "guard_room_for_callers";
        case IS_OF_TYPE: return "is_of_type";
        case JUMP: return "jump";
        case BRANCH: return "branch";
        case SWITCH: return "switch";
        case TEXT_SAME: return "text_same";
        case TEXT_HASH: return "text_hash";
        case ATOMIC_STEP: return "atomic_step";
        case RETURN: return "return";
        case FALL_BACK: return "fall_back";
        case SAFE_POINT: return "safe_point";
        case CALL: return "call";
        case AFTER_CALL_NUMBER: return "after_call_number";
        case AFTER_CALL_REFERENCE: return "after_call_reference";
        case AFTER_CALL_REGISTER: return "after_call_register";
        case NEW_OBJECT: return "new_object";
        case NEW_NUMBER_ARRAY: return "new_number_array";
        case NEW_REFERENCE_ARRAY: return "new_reference_array";
        case NEW_CLASS_ARRAY: return "new_class_array";
        case NEW_STRING: return "new_string";
    }
    return "?";
}

static const char *name_of(condition how) {
    switch(how) {
        case LESS: return "<";
        case GREATER: return ">";
        case LESS_OR_EQUAL: return "<=";
        case GREATER_OR_EQUAL: return ">=";
        case EQUAL: return "==";
        case NOT_EQUAL: return "!=";
    }
    return "?";
}

/** what the operation carries besides its inputs: " [slot 3]", " [64 bits, signed]" ... or nothing */
static std::string details_of(const operation &o) {
    std::ostringstream out;
    switch(o.kind) {
        case WHOLE_CONSTANT: out << " " << o.number; break;
        case DECIMAL_CONSTANT: out << " " << o.decimal; break;
        case ENTRY_NUMBER: case ENTRY_REFERENCE: case AFTER_CALL_NUMBER: case AFTER_CALL_REFERENCE:
            out << " [slot " << o.number << "]"; break;
        case ENTRY_REGISTER: case AFTER_CALL_REGISTER: out << " [register " << o.number << "]"; break;
        case ADD: case SUBTRACT: case MULTIPLY: case BIT_AND: case BIT_OR: case BIT_XOR: case SHIFT_LEFT:
            if(o.detail == 32) out << " [in 32 bits]";
            break;
        case CALL:
            out << " " << vm.methods[o.number].fullName;
            if(o.inputs[0] != NO_ID) out << " (or another, by the object's class)";
            break;
        case NEW_OBJECT: case NEW_CLASS_ARRAY: case GUARD_IS_OF_CLASS: case GUARD_IS_EXACTLY:
            out << " " << vm.classes[o.number].fullName; break;
        case IS_OF_TYPE: case GUARD_IS_NUMBER_ARRAY: out << " [type " << o.number << "]"; break;
        case NEW_NUMBER_ARRAY: out << " [type " << o.number << "]"; break;
        case NEW_STRING: out << " [string " << o.number << "]"; break;
        case STATICS_OF: out << " [class " << o.number << "]"; break;
        case COMPARE: case DECIMAL_COMPARE: out << " [" << name_of((condition) o.detail) << "]"; break;
        case DECIMAL_MATH: out << " [function " << o.detail << "]"; break;
        case NARROW: case READ_ELEMENT: case WRITE_ELEMENT:
            out << " [" << o.detail << " bits" << (o.number != 0 ? ", signed" : "") << "]"; break;
        case READ_FIELD: case WRITE_FIELD: out << " [byte " << o.number << ", kind " << o.detail << "]"; break;
        case READ_REFERENCE_FIELD: case WRITE_REFERENCE_FIELD: out << " [byte " << o.number << "]"; break;
        default: break;
    }
    return out.str();
}

static std::string print_operation(const function_form &form, value_id id) {
    const operation &o = form.of(id);
    std::ostringstream out;
    out << "    ";
    if(o.gives != NO_VALUE) out << "v" << id << " = ";
    out << name_of(o.kind);

    const char *between = " ";
    for(value_id input : o.inputs) {
        if(input == NO_ID) continue;
        out << between << "v" << input;
        between = ", ";
    }
    for(value_id input : o.joined) {
        out << between << "v" << input;
        between = ", ";
    }
    out << details_of(o);
    if(o.state >= 0) out << "   {state " << o.state << "}";

    const block &in = form.blocks[(size_t) o.block];
    if(o.kind == JUMP && !in.goes_to.empty()) out << " -> block " << in.goes_to[0];
    if(o.kind == BRANCH && in.goes_to.size() == 2) out << " -> block " << in.goes_to[0] << ", else block " << in.goes_to[1];
    if(o.kind == SWITCH) {
        out << " [from " << o.number << "] ->";
        for(block_id to : in.goes_to) out << " " << to;
    }
    return out.str();
}

static std::string print_place(const place &at) {
    std::ostringstream out;
    switch(at.where) {
        case place::NOWHERE: out << "not known"; break;
        case place::IN_SLOT: out << "slot " << at.number; break;
        case place::IN_STATICS: out << "statics of class " << at.number; break;
        case place::IN_FIELD: out << "byte " << at.number << " of v" << at.object; break;
        case place::IN_ELEMENT: out << "element v" << at.index << " of v" << at.object; break;
    }
    return out.str();
}

/**
 * One frame state, with only what it says: "state 4: carry on at pc 22; slot 1 number: v5; slot 3 reference: v8;
 * register 3: v9; pointer: slot 3". A slot or register that is not named is not read again.
 */
static std::string print_state(const function_form &form, const frame_state &state, size_t number) {
    std::ostringstream out;
    out << "state " << number << ": carry on at pc " << state.pc;
    // (in a callee that was built in: which, where its frame starts, and the state of its caller at the call)
    if(state.of_function != 0) {
        const built_function &in = form.functions[(size_t) state.of_function];
        out << " of " << in.function->fullName << " (its frame from slot " << in.first_slot << ", called at state " << in.call_state << ")";
    }
    out << ", the stack up to slot " << state.top;
    for(size_t slot = 0; slot < state.numbers.size(); slot++) {
        if(state.numbers[slot] != NO_ID) out << "; slot " << slot << " number: v" << state.numbers[slot];
        if(state.references[slot] != NO_ID) out << "; slot " << slot << " reference: v" << state.references[slot];
    }
    for(size_t n = 0; n < state.registers.size(); n++) {
        if(state.registers[n] != NO_ID) out << "; register " << n << ": v" << state.registers[n];
    }
    if(state.pointer.where != place::NOWHERE) out << "; pointer: " << print_place(state.pointer);
    return out.str();
}

std::string print_form(const function_form &form) {
    std::ostringstream out;
    out << "the form of " << form.function->fullName << "\n";
    for(size_t b = 0; b < form.blocks.size(); b++) {
        const block &one = form.blocks[b];
        if(!one.reached) continue;
        out << "block " << b;
        if(one.first_pc >= 0) out << "   (from pc " << one.first_pc << ")";
        else out << "   (the entry)";
        if(!one.comes_from.empty()) {
            out << "   comes from:";
            for(block_id from : one.comes_from) out << " " << from;
        }
        out << "\n";
        for(value_id id : one.operations) out << print_operation(form, id) << "\n";
    }
    for(size_t s = 0; s < form.states.size(); s++) out << print_state(form, form.states[s], s) << "\n";
    return out.str();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
