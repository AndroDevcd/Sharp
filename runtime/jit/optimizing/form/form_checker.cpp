//
// THE RULES OF THE FORM, CHECKED (form.h). The debug VM runs this after the form is built and after every pass on
// it; a form that breaks a rule is not compiled, and the rule is said.
//
//      1. A block that is reached ends in one of JUMP, BRANCH, RETURN, FALL_BACK, and has none of them before.
//      2. It leads to as many blocks as that operation says, and each of those names it under comes_from.
//      3. A JOIN has one input for each block its block comes from.
//      4. Every input is a value that exists, was not removed, and is a value at all.
//      5. A value is made before it is used: earlier in the same block, or in a block every way here passes through.
//         (A JOIN's input: by the end of the block that way in comes from.)
//      6. The same holds for every value a frame state names.
//

#include "form.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include <sstream>

namespace optimizing {

namespace {

struct checker {
    const function_form &form;
    std::ostringstream wrong;

    explicit checker(const function_form &form) : form(form) {}

    bool is_wrong() { return wrong.tellp() != std::streampos(0); }

    static bool ends_block(operation_kind kind) {
        return kind == JUMP || kind == BRANCH || kind == SWITCH || kind == RETURN || kind == FALL_BACK;
    }

    /** rules 1 and 2 */
    void check_block_ends() {
        for(size_t b = 0; b < form.blocks.size(); b++) {
            const block &one = form.blocks[b];
            if(!one.reached) continue;
            if(one.operations.empty()) { wrong << "block " << b << " is empty; "; continue; }

            for(size_t i = 0; i + 1 < one.operations.size(); i++) {
                if(ends_block(form.of(one.operations[i]).kind)) wrong << "block " << b << " goes on behind its end; ";
            }
            const operation_kind last = form.of(one.operations.back()).kind;
            const size_t ways = last == JUMP ? 1 : last == BRANCH ? 2
                              : last == SWITCH ? (size_t) form.of(one.operations.back()).detail + 1 : 0;
            if(!ends_block(last)) wrong << "block " << b << " does not end; ";
            else if(one.goes_to.size() != ways) wrong << "block " << b << " leads to the wrong number of blocks; ";

            for(block_id to : one.goes_to) {
                bool named = false;
                for(block_id from : form.blocks[(size_t) to].comes_from) named = named || from == (block_id) b;
                if(!named) wrong << "block " << to << " does not know it comes from block " << b << "; ";
            }
        }
    }

    /** rule 4 */
    bool exists(const form_order &order, value_id value, value_id user) {
        if(value < 0 || (size_t) value >= form.operations.size() || form.of(value).removed
           || form.of(value).gives == NO_VALUE || order.place_in_block[(size_t) value] < 0) {
            wrong << "v" << user << " (" << name_of(form.of(user).kind) << ") uses v" << value << ", which is no value; ";
            return false;
        }
        return true;
    }

    void say_too_early(value_id value, value_id user) {
        wrong << "v" << user << " (" << name_of(form.of(user).kind) << ") uses v" << value << " before it is made; ";
    }

    /** rules 4 and 5, for a value an operation reads where it stands */
    void check_use(const form_order &order, value_id value, value_id user) {
        if(exists(order, value, user) && !order.is_before(value, user)) say_too_early(value, user);
    }

    /** rules 3 to 6, for one operation */
    void check_operation(const form_order &order, value_id id) {
        const operation &o = form.of(id);
        const block &in = form.blocks[(size_t) o.block];
        for(value_id input : o.inputs) if(input != NO_ID) check_use(order, input, id);

        if(o.kind == JOIN) {
            if(o.joined.size() != in.comes_from.size()) { wrong << "v" << id << " joins the wrong number of values; "; return; }
            for(size_t way = 0; way < o.joined.size(); way++) {
                // (made by the end of the block that way in comes from: in it, or in a block before it)
                const value_id input = o.joined[way];
                if(!exists(order, input, id)) continue;
                if(!order.block_is_before(form.of(input).block, in.comes_from[way])) say_too_early(input, id);
            }
        }

        if(o.state < 0) return;
        // (NO_ID: the state does not say - nothing reads that slot or register again)
        const frame_state &state = form.states[(size_t) o.state];
        for(value_id value : state.numbers) if(value != NO_ID) check_use(order, value, id);
        for(value_id value : state.references) if(value != NO_ID) check_use(order, value, id);
        for(value_id value : state.registers) if(value != NO_ID) check_use(order, value, id);
        if(state.pointer.object != NO_ID) check_use(order, state.pointer.object, id);
        if(state.pointer.index != NO_ID) check_use(order, state.pointer.index, id);
    }

    std::string check() {
        check_block_ends();
        if(is_wrong()) return wrong.str();

        const form_order order(form);
        for(const block &one : form.blocks) {
            if(!one.reached) continue;
            for(value_id id : one.operations) check_operation(order, id);
        }
        return wrong.str();
    }
};

} // namespace

std::string check_form(const function_form &form) {
    return checker(form).check();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
