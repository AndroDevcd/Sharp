//
// See writer_plans.h.
//

#include "writer_plans.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../virtual_machine.h"
#include <algorithm>

namespace optimizing {

/** how often each value is used, by operations and by frame states (is_folded_into_branch asks) */
void writer_plans::count_uses() {
    uses.assign(form.operations.size(), 0);
    for(const block &one : form.blocks) {
        for(value_id id : one.operations) {
            const operation &o = form.of(id);
            if(o.kind == CALL) makes_calls = true;
            for(value_id input : o.inputs) if(input != NO_ID) uses[(size_t) input]++;
            for(value_id input : o.joined) uses[(size_t) input]++;
            if(o.state < 0) continue;
            const frame_state &state = form.states[(size_t) o.state];
            for(value_id value : state.numbers) if(value != NO_ID) uses[(size_t) value]++;
            for(value_id value : state.references) if(value != NO_ID) uses[(size_t) value]++;
            for(value_id value : state.registers) if(value != NO_ID) uses[(size_t) value]++;
        }
    }
}

/** the block that stands behind `which` in the line (a jump to it needs no instruction), or -1 */
block_id writer_plans::next_block_after(block_id which) const {
    for(size_t b = (size_t) which + 1; b < form.blocks.size(); b++) {
        if(form.blocks[b].reached) return (block_id) b;
    }
    return -1;
}

/**
 * The moves on the way from block `from` into block `to`: every JOIN of `to` gets what it takes from `from`.
 * (A JOIN writes nothing where it stands. Its value is put in place ON THE WAY into its block, all of them at once.)
 */
std::vector<move> writer_plans::moves_into(block_id from, block_id to) const {
    std::vector<move> moves;
    const block &target = form.blocks[(size_t) to];
    for(value_id id : target.operations) {
        const operation &o = form.of(id);
        if(o.kind != JOIN || layout.of(id).where == location::NOWHERE) continue;
        for(size_t way = 0; way < target.comes_from.size(); way++) {
            if(target.comes_from[way] != from) continue;
            move one;
            one.to = layout.of(id);
            one.from = layout.of(o.joined[way]);
            one.constant = o.joined[way];
            moves.push_back(one);
            break;
        }
    }
    return moves;
}

/**
 * Is there anything to move on the way from `from` into `to`? Not when every JOIN of `to` lives in the very place
 * the value it takes from `from` is in already - which is what the layout tries for.
 */
bool writer_plans::way_has_moves(block_id from, block_id to) const {
    for(const move &one : moves_into(from, to)) {
        if(one.to != one.from) return true;
    }
    return false;
}

/**
 * Is `id` a comparison whose only use is the BRANCH that ends its block, with nothing between them that could
 * change what it compares (a SAFE_POINT may stand there)? Then the comparison is written by the branch itself:
 * a compare and a jump on its outcome, with no 1 or 0 made in between.
 * (Decimals: only < > <= >= - their == and != need two outcomes looked at.)
 */
bool writer_plans::is_folded_into_branch(value_id id) const {
    const operation &o = form.of(id);
    if(uses[(size_t) id] != 1) return false;
    if(o.kind == DECIMAL_COMPARE && (o.detail == EQUAL || o.detail == NOT_EQUAL)) return false;
    if(o.kind != COMPARE && o.kind != SAME_REFERENCE && o.kind != IS_ZERO && o.kind != IS_NULL && o.kind != DECIMAL_COMPARE)
        return false;

    const std::vector<value_id> &list = form.blocks[(size_t) o.block].operations;
    const operation &last = form.of(list.back());
    if(last.kind != BRANCH || last.inputs[0] != id) return false;

    const size_t at = (size_t) (layout.position[(size_t) id] - layout.block_first[(size_t) o.block]) / 2;
    if(at + 2 == list.size()) return true;
    // (references do not wait across a safe point, where the collector may run: layout/live_ranges.cpp)
    if(o.kind == IS_NULL || o.kind == SAME_REFERENCE) return false;
    return at + 3 == list.size() && form.of(list[at + 1]).kind == SAFE_POINT;
}

/**
 * Does the register hold a value that is needed both before and behind operation `around`? (What the operation
 * itself reads is needed before it only, and its own result behind it only.) Always, for NO_ID.
 */
bool writer_plans::register_is_needed_across(const location &the_register, value_id around) const {
    if(around == NO_ID) return true;
    const int at = layout.position[(size_t) around];
    for(size_t v = 0; v < layout.locations.size(); v++) {
        if(layout.locations[v] != the_register) continue;
        for(const stretch &one : layout.ranges[v].stretches) {
            if(one.first <= at && one.last >= at + 2) return true;
        }
    }
    return false;
}

/**
 * Where the value that `the_register` holds across call `call` waits while the callee runs.
 *
 * The call's frame state is written to the fiber's stack before the call. A value it names in a frame slot BELOW the
 * callee's frame is in that slot already, and the callee cannot reach it: that slot is where it waits - nothing more
 * to store, and it is read back from there. Any other value has a place of its own in the machine frame: `save_place`.
 */
location writer_plans::waits_across_call(const location &the_register, int save_place, value_id call) const {
    const operation &o = form.of(call);
    const frame_state &state = form.states[(size_t) o.state];
    const int at = layout.position[(size_t) call];
    const int callee_frame = state.top - (int) vm.methods[o.number].fpOffset;

    for(size_t v = 0; v < layout.locations.size(); v++) {
        if(layout.locations[v] != the_register) continue;
        bool across = false;
        for(const stretch &one : layout.ranges[v].stretches) across = across || (one.first <= at && one.last >= at + 2);
        if(!across) continue;

        for(int slot = 0; slot < callee_frame && slot < (int) state.numbers.size(); slot++) {
            if(state.numbers[(size_t) slot] == (value_id) v) return { location::SLOT_NUMBER, slot };
            if(state.references[(size_t) slot] == (value_id) v) return { location::SLOT_REFERENCE, slot };
        }
    }
    return { location::MACHINE_FRAME, save_place };
}

/**
 * The fiber's stack and the register array, as the frame state says they are - from wherever the layout put the
 * values. What a fall back writes first, and a call:
 *
 *      fp[slot] = its number;  fp[slot].obj = its reference;       for every slot the state names
 *      registers[n] = its value;                                   for every VM register it names
 * (what is there already is left out: holds_already)
 */
std::vector<move> writer_plans::moves_of_state(const frame_state &state) const {
    std::vector<move> moves;
    auto add = [&](location to, value_id value) {
        if(value == NO_ID || holds_already(to, value)) return;
        move one;
        one.to = to;
        one.from = layout.of(value);
        one.constant = value;
        moves.push_back(one);
    };
    for(int slot = 0; slot < (int) state.numbers.size(); slot++) {
        add({ location::SLOT_NUMBER, slot }, state.numbers[(size_t) slot]);
        add({ location::SLOT_REFERENCE, slot }, state.references[(size_t) slot]);
    }
    for(int n = 0; n < (int) state.registers.size(); n++) add({ location::VM_REGISTER, n }, state.registers[(size_t) n]);
    return moves;
}

/**
 * Does the place `to` in the fiber's memory hold `value` already? It does when that is where the value was read
 * from, and nothing else was written there since (the layout knows: still_at_home) - also when the value itself
 * lives in a register.
 */
bool writer_plans::holds_already(const location &to, value_id value) const {
    return layout.still_at_home[(size_t) value] && fiber_home_of(form.of(value)) == to;
}

/** the highest frame slot a fall back writes: the fiber's stack must reach that far */
int writer_plans::highest_slot_written() const {
    int highest = 0;
    for(const frame_state &state : form.states) highest = std::max(highest, (int) state.numbers.size() - 1);
    return highest;
}

/**
 * A call made by function `of_function` of the form stands for more calls of the program when that function was
 * built into its caller: the calls that were never made, each of which the list of callers has a record for. What
 * each of those records holds (jit_compiler.h, jit_built_in_caller), for a record that is written LATER - by the
 * walk that writes the record of the call itself. Outermost first; none for the outermost function.
 */
std::vector<jit_built_in_caller> writer_plans::built_in_callers_of(int of_function) const {
    std::vector<int> on_the_way;
    for(int at = of_function; at > 0; at = form.functions[(size_t) at].caller) on_the_way.insert(on_the_way.begin(), at);
    const int callee_place = form.depth_of(of_function) + 1;        // the place of the function that is called, from ours

    std::vector<jit_built_in_caller> callers;
    for(int which : on_the_way) {
        const built_function &callee = form.functions[(size_t) which];
        const built_function &caller = form.functions[(size_t) callee.caller];
        const frame_state &at_call = form.states[(size_t) callee.call_state];

        jit_built_in_caller one;
        one.below = callee_place - form.depth_of(which);
        one.function = (int32_t) caller.function->address;
        one.pc = caller.function->bytecode + at_call.pc + callee.call_words - 1;
        one.fpSlot = caller.first_slot;
        one.spSlot = at_call.top - (int) callee.function->spOffset;
        callers.push_back(one);
    }
    return callers;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
