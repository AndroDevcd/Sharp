//
// JUMPS, BRANCHES, THE WAYS BETWEEN BLOCKS, SAFE POINTS (code_writer.h).
//
// A block ends in a JUMP, a BRANCH or a SWITCH (or leaves the function). On the way into the next block the values
// its JOINs take are moved into place (writer_plans: moves_into) - in line when the way is the one that follows
// here, else in a piece of its own behind the blocks, which the branch jumps to.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../../multitasking/thread/sharp_thread.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

/**
 *      v = what the fiber's memory holds here      (a frame slot's number or reference, a VM register)
 * What the function was entered with (ENTRY_...) and what a call left behind (AFTER_CALL_...). Nothing is written
 * when the layout lets the value live right there; else it is read into its register, or copied to its place in
 * the machine frame (a value that must outlive the next call's writing of the fiber's stack).
 */
void code_writer::write_fiber_value(value_id id) {
    const location home = fiber_home_of(form.of(id));
    const location &at = layout.of(id);
    if(at == home || at.where == location::NOWHERE) return;

    int32_t offset = 0;
    if(form.of(id).gives == DECIMAL) {          // (a number that is only ever read as a decimal: keep_decimals_decimal.cpp)
        const int into = decimal_result(id, D0);
        const int base = base_of(home, offset);
        read_decimal(into, base, offset);
        keep_decimal_result(id, into);
    } else if(form.of(id).gives == REFERENCE) {
        const int into = low_result(id, A.low);
        const int base = base_of(home, offset);
        read_word(into, base, offset);
        keep_reference_result(id, into);
    } else {
        const pair into = whole_result(id, A);
        const int base = base_of(home, offset);
        read_pair(into, base, offset);
        keep_whole_result(id, into);
    }
}

/** on from block `from` to block `to`: the moves, then a jump - none when `to` stands next in the line */
void code_writer::go_to(block_id from, block_id to, block_id next_in_line) {
    write_moves(moves_into(from, to));
    if(to != next_in_line) a.branch_to(as::ALWAYS, block_labels[(size_t) to]);
}

/**
 *      JUMP                goto the block it leads to;
 */
void code_writer::write_jump(value_id id) {
    const block_id here = form.of(id).block;
    go_to(here, form.blocks[(size_t) here].goes_to[0], next_block_after(here));
}

/**
 *      if((value != 0) == when) goto to;
 * With a comparison that was folded in (is_folded_into_branch): the comparison itself, and a jump on its flags -
 * the opposite flags for when == false. (A decimal comparison that is asked the other way round also jumps when one
 * side is "not a number": the comparison is false then, so its opposite holds - the conditions are picked for that.)
 */
void code_writer::jump_if(value_id value, bool when, int to) {
    const operation &o = form.of(value);
    int holds;

    if(!is_folded_into_branch(value)) {
        const pair tested = whole_in(value, A);
        a.data(as::ALWAYS, as::O_ORR, true, TEMP, tested.low, tested.high);
        holds = as::C_NE;
    } else if(o.kind == IS_ZERO || o.kind == IS_NULL) {
        holds = test_zero(value);
    } else if(o.kind == DECIMAL_COMPARE) {
        holds = compare_decimals(o.inputs[0], o.inputs[1], (condition) o.detail);
    } else if(o.kind == SAME_REFERENCE) {
        const int first = low_in(o.inputs[0], A.low);
        a.data(as::ALWAYS, as::O_CMP, true, 0, first, low_in(o.inputs[1], B.low));
        holds = as::C_EQ;
    } else {
        holds = compare_whole(o.inputs[0], o.inputs[1], (condition) o.detail);
    }
    a.branch_to(when ? holds : as::opposite(holds), to);
}

/** where a jump to block `to` goes: the block itself, or - when that way has moves to make - the way's own piece */
int code_writer::label_of_way(block_id from, block_id to) {
    if(!way_has_moves(from, to)) return block_labels[(size_t) to];
    way_with_moves way;
    way.label = a.new_label();
    way.from = from;
    way.to = to;
    ways.push_back(way);
    return way.label;
}

/**
 *      BRANCH a            if(a != 0) goto the first block it leads to;  else goto the second;
 *
 * One of the two ways is jumped to and the other follows here. The one that follows is the block that stands next
 * in the line, when that is one of them and needs no moves (then no jump is written for it at all); else the second.
 * A way that is jumped to and has moves to make gets a piece of its own (write_ways_with_moves).
 */
void code_writer::write_branch(value_id id) {
    const block_id here = form.of(id).block;
    const block_id when_true = form.blocks[(size_t) here].goes_to[0], when_false = form.blocks[(size_t) here].goes_to[1];
    const block_id next = next_block_after(here);

    if(when_true == next && when_true != when_false && !way_has_moves(here, when_true)) {
        jump_if(form.of(id).inputs[0], false, label_of_way(here, when_false));
        return;
    }
    jump_if(form.of(id).inputs[0], true, label_of_way(here, when_true));
    go_to(here, when_false, next);
}

/**
 *      SWITCH a            a `when` table over the numbers `number` .. `number` + `detail` - 1
 *
 *      r0:r1 = a - number;
 *      if(r1 != 0 || r0 >= detail) goto the last block it leads to;    // (without a sign: a number below `number` too)
 *      pc += 4 * r0;                                                   // into a table of jumps, one for each way
 * The table stands right behind that instruction but one: the program counter reads as two instructions ahead. A
 * way with moves to make leads to its own piece first (label_of_way), like a branch's.
 */
void code_writer::write_switch(value_id id) {
    const operation &o = form.of(id);
    const block_id here = o.block;
    const std::vector<block_id> &ways_out = form.blocks[(size_t) here].goes_to;
    const int entries = o.detail;
    const int no_way = label_of_way(here, ways_out[(size_t) entries]);

    const pair value = whole_in(o.inputs[0], A);
    whole_constant(B, (uint64_t) o.number);
    a.data(as::ALWAYS, as::O_SUB, true, A.low, value.low, B.low);
    a.data(as::ALWAYS, as::O_SBC, false, A.high, value.high, B.high);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, A.high, 0);
    a.branch_to(as::C_NE, no_way);
    compare_to(A.low, (uint32_t) entries);
    a.branch_to(as::C_HS, no_way);

    a.data(as::ALWAYS, as::O_ADD, false, as::PROGRAM, as::PROGRAM, A.low, as::LSL, 2);
    a.branch_to(as::ALWAYS, no_way);            // (never run: the table starts behind it)
    for(int i = 0; i < entries; i++) a.branch_to(as::ALWAYS, label_of_way(here, ways_out[(size_t) i]));
}

/**
 *      SAFE_POINT          if(thread->signal != 0) look at it;         (the look itself: write_signal_looks)
 * (the thread is read from the machine frame; the signals are in the low half of the word)
 */
void code_writer::write_safe_point(value_id id) {
    signal_look look;
    look.label = a.new_label();
    look.back = a.new_label();
    look.state = form.of(id).state;
    signal_looks.push_back(look);

    read_thread(TEMP);
    read_word(TEMP, TEMP, (int32_t) offsetof(sharp_thread, signal));
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, TEMP, 0);
    a.branch_to(as::C_NE, look.label);
    a.place_label(look.back);
}

/**
 * Behind the blocks: what a SAFE_POINT does when the signal word is not 0 - the VM looks, and the code goes on or
 * falls back (let_the_vm_look, write_runtime.cpp). Also for "which function are you in?" (hot_functions.h), which
 * the other writers answer without the VM: asked once a millisecond, it is not worth instructions of its own here.
 */
void code_writer::write_signal_looks() {
    for(size_t i = 0; i < signal_looks.size(); i++) {
        const signal_look look = signal_looks[i];
        a.place_label(look.label);
        let_the_vm_look(look.state, look.back);
    }
}

/** behind the blocks: each way that a branch could not go straight (write_branch) - its moves, then the jump */
void code_writer::write_ways_with_moves() {
    // (by number: the list does not grow here, but a way's moves are written through it)
    for(size_t i = 0; i < ways.size(); i++) {
        const way_with_moves way = ways[i];
        a.place_label(way.label);
        go_to(way.from, way.to, -1);
    }
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
