//
// WHAT EVERY PROCESSOR'S CODE WRITER WORKS OUT THE SAME WAY (machine_code.h). No instruction is written here.
//
// A code writer turns each operation of the form into its processor's instructions (x64/code_writer.h). Around that
// stand questions whose answers come from the form and the layout alone, whatever the processor:
//
//      which block stands next in the line                             next_block_after
//      what has to move on the way from one block into another         moves_into, way_has_moves
//      is this comparison written by the branch behind it              is_folded_into_branch
//      which registers hold a value on both sides of an operation      register_is_needed_across, waits_across_call
//      what a fall back writes to the fiber                            moves_of_state, holds_already,
//                                                                      highest_slot_written
//      in which order moves that happen at once are made               in_order
//      which records a call made from a built-in callee stands for     built_in_callers_of
//
// A processor's writer is a class made from this one: it asks, and writes the instructions.
//

#ifndef SHARP_OPTIMIZING_WRITER_PLANS_H
#define SHARP_OPTIMIZING_WRITER_PLANS_H

#include "../form/form.h"
#include "../layout/layout.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

/** one move of many that happen at once (in_order) */
struct move {
    location to;
    location from;
    value_id constant = NO_ID;      // from.where == CONSTANT: the value whose operation says which
};

class writer_plans {
protected:
    writer_plans(const function_form &form, const function_layout &layout) : form(form), layout(layout) {}

    const function_form &form;
    const function_layout &layout;
    std::vector<int> uses;                  // by value: how many operations and frame states use it (count_uses)
    bool makes_calls = false;               // the form has a CALL (count_uses)

    void count_uses();
    block_id next_block_after(block_id which) const;

    std::vector<move> moves_into(block_id from, block_id to) const;
    bool way_has_moves(block_id from, block_id to) const;
    bool is_folded_into_branch(value_id id) const;

    bool register_is_needed_across(const location &the_register, value_id around) const;
    location waits_across_call(const location &the_register, int save_place, value_id call) const;

    std::vector<move> moves_of_state(const frame_state &state) const;
    bool holds_already(const location &to, value_id value) const;
    int highest_slot_written() const;

    std::vector<jit_built_in_caller> built_in_callers_of(int of_function) const;

    template<typename F> void in_order(const std::vector<move> &moves, const location &aside, F write_one) const;
};

/**
 * All of `moves` at once: every target ends up with what its source held BEFORE any of them - the values of the
 * JOINs when a block is entered, the fiber's stack when the code falls back. One move's target may be another's
 * source, so the order matters, and a ring of them (a and b change places) needs a third place.
 * write_one(to, from, constant) is called for one move after the other, in an order that works:
 *
 *      while(moves are left) {
 *          a move whose target no other move still reads?      it is written, and done
 *          none (a ring: a <- b, b <- a)?                      one target's value is set aside in `aside`, and the
 *                                                              moves that read that target read `aside` instead
 *      }
 * `aside`: a place of the writer's own that no move names (a scratch register).
 */
template<typename F> void writer_plans::in_order(const std::vector<move> &moves, const location &aside, F write_one) const {
    std::vector<move> left;
    for(const move &one : moves) {
        if(one.to != one.from) left.push_back(one);
    }

    while(!left.empty()) {
        bool wrote_one = false;
        for(size_t i = 0; i < left.size(); i++) {
            bool still_read = false;
            for(size_t other = 0; other < left.size(); other++) {
                if(other != i && left[other].from == left[i].to) still_read = true;
            }
            if(still_read) continue;

            write_one(left[i].to, left[i].from, left[i].constant);
            left.erase(left.begin() + (std::ptrdiff_t) i);
            wrote_one = true;
            break;
        }
        if(wrote_one) continue;

        const location in_the_way = left[0].to;
        write_one(aside, in_the_way, NO_ID);
        for(move &one : left) {
            if(one.from == in_the_way) one.from = aside;
        }
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
#endif //SHARP_OPTIMIZING_WRITER_PLANS_H
