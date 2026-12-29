//
// REMOVE WHAT NOTHING USES (passes.h).
//
// An operation is NEEDED when it does something (has_effect: a store, a guard, a jump), or when a needed operation
// uses its value - as an input, as one of the values a JOIN chooses from, or in its frame state. Everything else is
// taken out. Needed is found from the operations that do something, outward; so two JOINs round a loop that only
// feed each other are both found unneeded.
//

#include "passes.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

bool has_effect(operation_kind kind) {
    switch(kind) {
        case WRITE_FIELD: case WRITE_REFERENCE_FIELD: case WRITE_ELEMENT: case WRITE_REFERENCE_ELEMENT:
        case ATOMIC_STEP:
        case GUARD_NOT_NULL: case GUARD_HOLDS_NUMBERS: case GUARD_INSIDE: case GUARD_NOT_ZERO:
        case GUARD_IS_OF_CLASS: case GUARD_IS_EXACTLY: case GUARD_IS_NUMBER_ARRAY: case GUARD_ROOM_FOR_CALLERS:
        case JUMP: case BRANCH: case SWITCH: case RETURN: case FALL_BACK: case SAFE_POINT: case CALL:
            return true;
        default:
            return false;
    }
}

namespace {

struct needed_finder {
    const function_form &form;
    std::vector<bool> needed;
    std::vector<value_id> to_look_at;

    explicit needed_finder(const function_form &form) : form(form), needed(form.operations.size(), false) {}

    void need(value_id id) {
        if(id == NO_ID || needed[(size_t) id]) return;
        needed[(size_t) id] = true;
        to_look_at.push_back(id);
    }

    /** everything operation `id` uses is needed too */
    void need_what_it_uses(value_id id) {
        const operation &o = form.of(id);
        for(value_id input : o.inputs) need(input);
        for(value_id input : o.joined) need(input);
        if(o.state < 0) return;

        const frame_state &state = form.states[(size_t) o.state];
        for(value_id value : state.numbers) need(value);
        for(value_id value : state.references) need(value);
        for(value_id value : state.registers) need(value);
        need(state.pointer.object);
        need(state.pointer.index);
    }

    void find() {
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) if(has_effect(form.of(id).kind)) need(id);
        }
        while(!to_look_at.empty()) {
            const value_id id = to_look_at.back();
            to_look_at.pop_back();
            need_what_it_uses(id);
        }
    }
};

} // namespace

void remove_unused(function_form &form) {
    needed_finder finder(form);
    finder.find();

    for(block &one : form.blocks) {
        std::vector<value_id> kept;
        for(value_id id : one.operations) {
            if(finder.needed[(size_t) id]) kept.push_back(id);
            else form.of(id).removed = true;
        }
        one.operations = kept;
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
