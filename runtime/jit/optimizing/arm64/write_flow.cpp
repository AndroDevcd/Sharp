//
// JUMPS, BRANCHES, THE WAYS BETWEEN BLOCKS, SAFE POINTS (code_writer.h).
//
// A JOIN writes nothing where it stands. Its value is put in place ON THE WAY into its block: the block that
// leads there moves, for each JOIN, the value that JOIN takes from it into the JOIN's place - all of them at once
// (writer_plans: moves_into; write_moves). Where a block ends in a jump the moves stand before the jump. Where it
// ends in a branch they cannot: they belong to one of the two ways only. That way gets a few instructions of its own
// behind the function's blocks (a way_with_moves), and the branch jumps there.
// A comparison whose only use is the branch behind it is written by the branch (writer_plans: is_folded_into_branch).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../../multitasking/thread_state.h"
#include "../../../multitasking/thread/sharp_thread.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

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

    if(form.of(id).gives == DECIMAL) {          // (a number that is only ever read as a decimal: keep_decimals_decimal.cpp)
        const decimal_register into = decimal_result(id, d0);
        a.ldr(into, memory_of(home));
        keep_decimal_result(id, into);
        return;
    }
    const whole_register into = whole_result(id, x0);
    a.ldr(into, memory_of(home));
    keep_whole_result(id, into);
}

/** on from block `from` to block `to`: the moves, then a jump - none when `to` stands next in the line */
void code_writer::go_to(block_id from, block_id to, block_id next_in_line) {
    write_moves(moves_into(from, to));
    if(to != next_in_line) a.b(block_labels[(size_t) to]);
}

/**
 *      JUMP                goto the block it leads to;
 */
void code_writer::write_jump(value_id id) {
    const block_id here = form.of(id).block;
    go_to(here, form.blocks[(size_t) here].goes_to[0], next_block_after(here));
}

/** jump to `to` when the flags say `holds` - or, !when, when they say the opposite */
static void jump_on_flags(a64::Assembler &a, a64::CondCode holds, bool when, const Label &to) {
    const a64::CondCode code = when ? holds : a64::negateCond(holds);
    a.b(code, to);
}

/**
 *      if((value != 0) == when) goto to;
 * With a comparison that was folded in (is_folded_into_branch): the comparison itself, and a jump on its flags -
 * the opposite flags for when == false. (A decimal comparison that is asked the other way round also jumps when one
 * side is "not a number": the comparison is false then, so its opposite holds - the conditions are picked for that.)
 */
void code_writer::jump_if(value_id value, bool when, const Label &to) {
    const operation &o = form.of(value);

    if(!is_folded_into_branch(value)) {
        const whole_register tested = whole_in(value, x0);
        if(when) a.cbnz(tested, to); else a.cbz(tested, to);
    } else if(o.kind == IS_ZERO || o.kind == IS_NULL) {
        const whole_register tested = whole_in(o.inputs[0], x0);
        if(when) a.cbz(tested, to); else a.cbnz(tested, to);
    } else if(o.kind == DECIMAL_COMPARE) {
        const decimal_register left = decimal_in(o.inputs[0], d0);
        a.fcmp(left, decimal_in(o.inputs[1], d1));
        // (only < > <= >= come here: mi, gt, ls, ge - each is false when one side is not a number)
        const a64::CondCode holds = o.detail == LESS ? a64::CondCode::kMI : o.detail == GREATER ? a64::CondCode::kGT
                                  : o.detail == LESS_OR_EQUAL ? a64::CondCode::kLS : a64::CondCode::kGE;
        jump_on_flags(a, holds, when, to);
    } else {
        compare_whole(o.inputs[0], o.inputs[1]);
        static const a64::CondCode codes[] = { a64::CondCode::kLT, a64::CondCode::kGT, a64::CondCode::kLE,
                                               a64::CondCode::kGE, a64::CondCode::kEQ, a64::CondCode::kNE };
        jump_on_flags(a, o.kind == SAME_REFERENCE ? a64::CondCode::kEQ : codes[o.detail], when, to);
    }
}

/** where a jump to block `to` goes: the block itself, or - when that way has moves to make - the way's own piece */
Label code_writer::label_of_way(block_id from, block_id to) {
    if(!way_has_moves(from, to)) return block_labels[(size_t) to];
    way_with_moves way;
    way.label = a.newLabel();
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
 *      x0 = a - number;
 *      if(x0 >= detail) goto the last block it leads to;       // (without a sign: a number below `number` too)
 *      goto table[x0];                                         // one jump through a table of the ways
 * The table stands right behind the jump, in the code: for each way, how far it is from the table. A way with moves
 * to make leads to its own piece first (label_of_way), like a branch's.
 */
void code_writer::write_switch(value_id id) {
    const operation &o = form.of(id);
    const block_id here = o.block;
    const std::vector<block_id> &ways_out = form.blocks[(size_t) here].goes_to;
    const int entries = o.detail;

    const whole_register value = whole_in(o.inputs[0], x0);
    constant(x9, (uint64_t) o.number);
    a.sub(x0, value, x9);
    constant(x9, (uint64_t) entries);
    a.cmp(x0, x9);
    a.b_hs(label_of_way(here, ways_out[(size_t) entries]));

    Label table = a.newLabel();
    a.adr(x16, table);
    a.ldrsw(x9, a64::ptr(x16, x0, a64::lsl(2)));
    a.add(x16, x16, x9);
    a.br(x16);
    a.bind(table);
    for(int i = 0; i < entries; i++) a.embedLabelDelta(label_of_way(here, ways_out[(size_t) i]), table, 4);
}

/**
 *      SAFE_POINT          if(thread->signal != 0) look at it;         (the look itself: write_signal_looks)
 */
void code_writer::write_safe_point(value_id id) {
    signal_look look;
    look.label = a.newLabel();
    look.back = a.newLabel();
    look.state = form.of(id).state;
    signal_looks.push_back(look);

    a.ldr(x16, memory(THREAD, offsetof(sharp_thread, signal), 8));
    a.cbnz(x16, look.label);
    a.bind(look.back);
}

/**
 * Behind the blocks: what a SAFE_POINT does when the signal word is not 0.
 *
 *      thread->signal &= ~"which function are you in?";        // (hot_functions.h) this code is as far up as a
 *      if(thread->signal == 0) go on;                          //  function goes: the question needs no answer
 *      let the VM look, and go on - or fall back               // let_the_vm_look (write_runtime.cpp)
 *
 * The question is asked every millisecond: it must cost a loop next to nothing.
 * (The other bits of the word belong to other threads, who change them at any moment: the bit is taken out with
 *  the processor's "load, and store only if nobody wrote in between", tried again until that works.)
 */
void code_writer::write_signal_looks() {
    for(const signal_look &look : signal_looks) {
        Label again = a.newLabel();
        a.bind(look.label);
        constant(x9, ~(uint64_t) ((uint64_t) 1 << tsig_sample));
        a.add(x16, THREAD, Imm(offsetof(sharp_thread, signal)));
        a.bind(again);
        a.ldxr(x17, a64::ptr(x16));
        a.and_(x17, x17, x9);
        a.stxr(x10.w(), x17, a64::ptr(x16));
        a.cbnz(x10.w(), again);
        a.cbz(x17, look.back);
        let_the_vm_look(look.state, look.back);
    }
}

/** behind the blocks: each way that a branch could not go straight (write_branch) - its moves, then the jump */
void code_writer::write_ways_with_moves() {
    // (by number: the list does not grow here, but a way's moves are written through it)
    for(size_t i = 0; i < ways.size(); i++) {
        const way_with_moves way = ways[i];
        a.bind(way.label);
        go_to(way.from, way.to, -1);
    }
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
