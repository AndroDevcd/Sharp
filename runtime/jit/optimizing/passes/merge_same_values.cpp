//
// ONE VALUE FOR WHAT IS WORKED OUT TWICE (passes.h).
//
//      v12 = length_of v3                      v12 = length_of v3
//      ...                             ->      ...
//      v20 = length_of v3                      (v20 is gone: whoever used it uses v12)
//
// Two operations give the same value when they are of the same kind, have the same inputs and the same details, and
// the kind is one whose answer depends on nothing else (can_be_merged: arithmetic, comparisons, the length of an
// array - which never changes - but not a read of a field, which a store in between may have changed). The later
// one is dropped when the earlier one has always run by then (form_order).
//
// Two JOINs of one block that choose from the same values, way for way, are one JOIN.
//
// Dropping one operation can make two others the same (their inputs were v12 and v20), so the pass goes round until
// a round drops nothing.
//
// A comparison is only merged with one in its own block: the code writers fold a comparison into the branch that
// ends its block, and one that had moved to another block would have to be kept as a 1 or 0 instead.
//

#include "passes.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include <map>
#include <tuple>
#include <cstring>

namespace optimizing {

static bool is_comparison(operation_kind kind) {
    return kind == COMPARE || kind == DECIMAL_COMPARE || kind == IS_ZERO || kind == IS_NULL || kind == SAME_REFERENCE;
}

static bool can_be_merged(operation_kind kind) {
    switch(kind) {
        case WHOLE_CONSTANT: case DECIMAL_CONSTANT: case NULL_REFERENCE: case UNWRITTEN:
        case ADD: case SUBTRACT: case MULTIPLY: case DIVIDE: case REMAINDER:
        case BIT_AND: case BIT_OR: case BIT_XOR: case SHIFT_LEFT: case SHIFT_RIGHT: case ROTATE_RIGHT:
        case NEGATE: case NARROW: case COMPARE: case IS_ZERO:
        case DECIMAL_ADD: case DECIMAL_SUBTRACT: case DECIMAL_MULTIPLY: case DECIMAL_DIVIDE:
        case DECIMAL_NEGATE: case DECIMAL_COMPARE: case DECIMAL_MATH:
        case WHOLE_TO_DECIMAL: case DECIMAL_TO_WHOLE: case BITS_AS_DECIMAL: case BITS_AS_WHOLE:
        case IS_NULL: case SAME_REFERENCE: case CLASS_OF: case IS_OF_TYPE: case STATICS_OF: case LENGTH_OF:
        case JOIN:
            return true;
        default:
            return false;
    }
}

namespace {

// everything that makes two operations "the same": kind, inputs, details (a decimal by its bits; a JOIN also by
// its block and what it chooses from)
typedef std::tuple<int, value_id, value_id, value_id, int64_t, int64_t, int32_t, block_id, std::vector<value_id>> signature;

signature signature_of(const operation &o) {
    int64_t decimal_bits;
    memcpy(&decimal_bits, &o.decimal, sizeof(decimal_bits));
    return signature((int) o.kind, o.inputs[0], o.inputs[1], o.inputs[2], o.number, decimal_bits, o.detail,
                     o.kind == JOIN ? o.block : -1, o.joined);
}

/** one round: every operation that an earlier one can stand in for. Returns how many were found. */
int find_stand_ins(const function_form &form, std::vector<value_id> &stands_for) {
    const form_order order(form);
    std::map<signature, std::vector<value_id>> seen;
    int found = 0;

    for(const block &one : form.blocks) {
        for(value_id id : one.operations) {
            const operation &o = form.of(id);
            if(!can_be_merged(o.kind)) continue;

            std::vector<value_id> &same = seen[signature_of(o)];
            value_id earlier = NO_ID;
            for(value_id candidate : same) {
                if(is_comparison(o.kind) && form.of(candidate).block != o.block) continue;
                if(o.kind == JOIN || order.is_before(candidate, id)) { earlier = candidate; break; }
            }
            if(earlier == NO_ID) { same.push_back(id); continue; }
            stands_for[(size_t) id] = earlier;
            found++;
        }
    }
    return found;
}

} // namespace

void replace_values(function_form &form, const std::vector<value_id> &stands_for) {
    auto real = [&](value_id value) {
        while(value != NO_ID && stands_for[(size_t) value] != NO_ID) value = stands_for[(size_t) value];
        return value;
    };
    for(operation &o : form.operations) {
        for(value_id &input : o.inputs) input = real(input);
        for(value_id &input : o.joined) input = real(input);
    }
    for(frame_state &state : form.states) {
        for(value_id &value : state.numbers) value = real(value);
        for(value_id &value : state.references) value = real(value);
        for(value_id &value : state.registers) value = real(value);
        state.pointer.object = real(state.pointer.object);
        state.pointer.index = real(state.pointer.index);
    }
    for(block &one : form.blocks) {
        std::vector<value_id> kept;
        for(value_id id : one.operations) {
            if(stands_for[(size_t) id] == NO_ID) kept.push_back(id);
            else form.of(id).removed = true;
        }
        one.operations = kept;
    }
}

void merge_same_values(function_form &form) {
    for(;;) {
        std::vector<value_id> stands_for(form.operations.size(), NO_ID);
        if(find_stand_ins(form, stands_for) == 0) return;
        replace_values(form, stands_for);
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
