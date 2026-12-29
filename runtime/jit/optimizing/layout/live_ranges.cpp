//
// LIVE RANGES (layout.h): for every value, the stretches of the line of operations it is needed in.
//
// A value is LIVE at a place when it has been made and something further on still uses it. What uses a value:
//      an operation that has it as an input
//      an operation whose frame state names it         (the code may fall back there, and must write it)
//      a JOIN that chooses from it                     - at the END of the block that way in comes from,
//                                                        which is where the value is handed over
//
// Block by block, round and round until nothing changes (a loop feeds itself):
//      live at the end of a block   = what is live at the start of every block it leads to,
//                                     and what their JOINs take from this block
//      live at the start of a block = live at its end, without what the block makes, and what it uses first
//
// Then, for each block a value is live in, ONE STRETCH:
//      it begins   at the block's first position, when the value is live at its start (so does a JOIN: its value
//                  is put in place on the way in); else one behind the position of the operation that makes it
//      it ends     one behind the block's last position, when the value is live at its end; else at the last
//                  operation that reads it
// "At" that operation for its FIRST input, one behind it for every other input and for what its frame state names:
// so a result may share a register with the first input of the operation that makes it, and with no other. (The
// code writers rely on exactly that: they write "result = first input; result op= second input".)
//

#include "layout.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include <algorithm>
#include <cmath>

namespace optimizing {

bool live_range::overlaps(const live_range &other) const {
    size_t mine = 0, theirs = 0;
    while(mine < stretches.size() && theirs < other.stretches.size()) {
        const stretch &a = stretches[mine], &b = other.stretches[theirs];
        if(a.last < b.first) mine++;
        else if(b.last < a.first) theirs++;
        else return true;
    }
    return false;
}

namespace {

/** a set of values, a bit each: two sets are joined 64 values at a time (a large function has thousands of both) */
struct value_set {
    std::vector<uint64_t> words;

    explicit value_set(size_t values = 0) : words((values + 63) / 64, 0) {}
    bool has(size_t value) const { return ((words[value >> 6] >> (value & 63)) & 1) != 0; }
    void add(size_t value) { words[value >> 6] |= (uint64_t) 1 << (value & 63); }
    void remove(size_t value) { words[value >> 6] &= ~((uint64_t) 1 << (value & 63)); }
    void add_all_of(const value_set &other) { for(size_t w = 0; w < words.size(); w++) words[w] |= other.words[w]; }
};

struct range_finder {
    const function_form &form;
    function_layout &layout;
    size_t values;
    std::vector<value_set> live_at_start, live_at_end;              // by block

    range_finder(const function_form &form, function_layout &layout)
        : form(form), layout(layout), values(form.operations.size()) {}

    /** the positions: every reached block's operations, one behind the other */
    void number_the_line() {
        const size_t blocks = form.blocks.size();
        layout.position.assign(values, -1);
        layout.block_first.assign(blocks, -1);
        layout.block_last.assign(blocks, -1);

        int at = 0;
        for(size_t b = 0; b < blocks; b++) {
            const block &one = form.blocks[b];
            if(!one.reached) continue;
            layout.block_first[b] = at;
            for(value_id id : one.operations) {
                layout.position[(size_t) id] = at;
                at += 2;
            }
            layout.block_last[b] = at - 2;
        }
    }

    /**
     * How many loops each block is inside, counted up to 4. A LOOP is made by a jump from a block `from` to a block
     * `head` that every way to `from` passes through (form_order): its blocks are `head` and every block that
     * leads to `from` without passing `head`.
     * (Not "a jump to a block with a lower number": the blocks of a callee that was built in stand behind the
     *  caller's, and the jump out of the callee goes to a lower number without being a loop.)
     */
    void find_loop_depths() {
        const form_order order(form);
        layout.loop_depth.assign(form.blocks.size(), 0);
        for(size_t from = 0; from < form.blocks.size(); from++) {
            if(!form.blocks[from].reached) continue;
            for(block_id head : form.blocks[from].goes_to) {
                if(order.block_is_before(head, (block_id) from)) count_a_loop(head, (block_id) from);
            }
        }
    }

    /** one loop deeper: `head`, and every block that leads to `from` without passing `head` */
    void count_a_loop(block_id head, block_id from) {
        std::vector<bool> inside(form.blocks.size(), false);
        std::vector<block_id> to_look_at;
        inside[(size_t) head] = true;
        if(!inside[(size_t) from]) { inside[(size_t) from] = true; to_look_at.push_back(from); }
        while(!to_look_at.empty()) {
            const block_id one = to_look_at.back();
            to_look_at.pop_back();
            for(block_id before : form.blocks[(size_t) one].comes_from) {
                if(inside[(size_t) before]) continue;
                inside[(size_t) before] = true;
                to_look_at.push_back(before);
            }
        }
        for(size_t b = 0; b < inside.size(); b++) {
            if(inside[b] && layout.loop_depth[b] < 4) layout.loop_depth[b]++;
        }
    }

    /**
     * Calls use(value, is_first_input) for everything operation `id` reads in its own block (not what a JOIN
     * chooses from).
     */
    template<typename F> void each_use(value_id id, F use) {
        const operation &o = form.of(id);
        for(int i = 0; i < 3; i++) if(o.inputs[i] != NO_ID) use(o.inputs[i], i == 0);
        if(o.state < 0) return;

        const frame_state &state = form.states[(size_t) o.state];
        for(value_id value : state.numbers) if(value != NO_ID) use(value, false);
        for(value_id value : state.references) if(value != NO_ID) use(value, false);
        for(value_id value : state.registers) if(value != NO_ID) use(value, false);
        if(state.pointer.object != NO_ID) use(state.pointer.object, false);
        if(state.pointer.index != NO_ID) use(state.pointer.index, false);
    }

    /** what the JOINs of block `to` take from block `from` is live at the end of `from` */
    void add_what_joins_take(value_set &live, block_id from, block_id to) {
        const block &target = form.blocks[(size_t) to];
        for(value_id id : target.operations) {
            const operation &o = form.of(id);
            if(o.kind != JOIN) continue;
            for(size_t way = 0; way < target.comes_from.size(); way++) {
                if(target.comes_from[way] == from) live.add((size_t) o.joined[way]);
            }
        }
    }

    /** one block: live at its end from the blocks it leads to, then backward through it. true: something changed. */
    bool look_at_block(size_t b) {
        const block &one = form.blocks[b];
        value_set live(values);
        for(block_id to : one.goes_to) {
            live.add_all_of(live_at_start[(size_t) to]);
            add_what_joins_take(live, (block_id) b, to);
        }
        const bool end_changed = live.words != live_at_end[b].words;
        live_at_end[b] = live;

        for(size_t i = one.operations.size(); i-- > 0;) {
            const value_id id = one.operations[i];
            live.remove((size_t) id);
            each_use(id, [&](value_id used, bool) { live.add((size_t) used); });
        }
        const bool start_changed = live.words != live_at_start[b].words;
        live_at_start[b] = live;
        return end_changed || start_changed;
    }

    void find_what_is_live() {
        const size_t blocks = form.blocks.size();
        live_at_start.assign(blocks, value_set(values));
        live_at_end.assign(blocks, value_set(values));
        for(bool changed = true; changed;) {
            changed = false;
            for(size_t b = blocks; b-- > 0;) {
                if(form.blocks[b].reached && look_at_block(b)) changed = true;
            }
        }
    }

    /**
     * Is `id` a comparison that the BRANCH at the end of its block may write itself (the code writers fold it in)?
     * Then what it compares is read down there, not here.
     * A comparison of REFERENCES only when it stands right before the branch: with a safe point between them the two
     * references would wait in registers while the collector may run, named by no frame state.
     */
    bool may_be_written_by_the_branch(value_id id) {
        const operation &o = form.of(id);
        if(o.kind != COMPARE && o.kind != DECIMAL_COMPARE && o.kind != IS_ZERO && o.kind != IS_NULL && o.kind != SAME_REFERENCE)
            return false;
        const std::vector<value_id> &list = form.blocks[(size_t) o.block].operations;
        const operation &last = form.of(list.back());
        if(last.kind != BRANCH || last.inputs[0] != id) return false;
        const bool of_references = o.kind == IS_NULL || o.kind == SAME_REFERENCE;
        return !of_references || (list.size() >= 2 && list[list.size() - 2] == id);
    }

    /** the stretches of block b: where each value live in it begins and ends (see the top of this file) */
    void find_stretches_of_block(size_t b) {
        const block &one = form.blocks[b];
        const int block_start = layout.block_first[b], block_end = layout.block_last[b] + 1;
        const double weight = std::pow(8.0, layout.loop_depth[b]);
        std::vector<int> begins(values, -1), ends(values, -1);

        for(size_t v = 0; v < values; v++) {
            if(live_at_start[b].has(v)) begins[v] = block_start;
            if(live_at_end[b].has(v)) ends[v] = block_end;
        }
        for(value_id id : one.operations) {
            const operation &o = form.of(id);
            const int at = layout.position[(size_t) id];
            if(o.gives != NO_VALUE) {
                begins[(size_t) id] = o.kind == JOIN ? block_start : at + 1;
                ends[(size_t) id] = std::max(ends[(size_t) id], begins[(size_t) id]);
                layout.ranges[(size_t) id].weight += weight;
            }
            const bool read_later = may_be_written_by_the_branch(id);
            each_use(id, [&](value_id used, bool is_first_input) {
                const int read_at = read_later ? block_end : is_first_input ? at : at + 1;
                ends[(size_t) used] = std::max(ends[(size_t) used], read_at);
            });
            for(value_id input : o.inputs) if(input != NO_ID) layout.ranges[(size_t) input].weight += weight;
        }
        // (what a JOIN of a block further on takes from this one is used here, at the end)
        for(block_id to : one.goes_to) {
            for(value_id id : form.blocks[(size_t) to].operations) {
                const operation &o = form.of(id);
                if(o.kind != JOIN) continue;
                for(size_t way = 0; way < o.joined.size(); way++) {
                    if(form.blocks[(size_t) to].comes_from[way] == (block_id) b) layout.ranges[(size_t) o.joined[way]].weight += weight;
                }
            }
        }

        for(size_t v = 0; v < values; v++) {
            if(begins[v] >= 0) layout.ranges[v].stretches.push_back({ begins[v], std::max(begins[v], ends[v]) });
        }
    }

    void find_ranges() {
        layout.ranges.assign(values, live_range());
        for(size_t b = 0; b < form.blocks.size(); b++) {
            if(form.blocks[b].reached) find_stretches_of_block(b);
        }
    }
};

} // namespace

void find_live_ranges(const function_form &form, function_layout &layout) {
    range_finder finder(form, layout);
    finder.number_the_line();
    finder.find_loop_depths();
    finder.find_what_is_live();
    finder.find_ranges();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
