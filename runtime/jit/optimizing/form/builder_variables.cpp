//
// THE PICTURE OF THE VM (form_builder.h): which value each variable holds, block by block.
//
//      write(v, value)     from here on in this block, v holds `value`
//      read(v)             the value v holds here
//
// Reading in the block that wrote is a look in a table. Reading what no instruction of the block wrote asks the
// blocks that lead here:
//
//      one way in          what v holds at the end of that block
//      several ways in     a JOIN of what it holds at the end of each          (fill_join)
//      the entry           what the function was entered with                  (entry_value)
//
// A LOOP makes this a circle: the block at its top is built before the block that jumps back to it. Until every way
// into a block is finished the block is "not sealed", and a read there makes a JOIN with no inputs yet and puts it
// on the block's waiting list; seal() fills them in. A JOIN whose inputs turn out to be one and the same value - the
// loop never wrote the variable - is dropped again, and the value takes its place (drop_join_of_one).
//
// (The method is Braun, Buchwald, Hack and others, "Simple and Efficient Construction of Static Single Assignment
//  Form", 2013: no list of where each variable is written has to be made first.)
//
// A number variable can hold a whole number in one block and a decimal in another (a VM register does all the time),
// so a JOIN of numbers is always a whole number - the 64 bits as they are - and what goes into it is made one first.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

void form_builder::write(variable v, value_id value) {
    std::vector<value_id> &here = held[(size_t) now];
    if((size_t) v >= here.size()) here.resize((size_t) v + 1, NO_ID);
    here[(size_t) v] = value;
    wrote = true;
    note_write(v);
}

value_id form_builder::read(variable v) {
    note_read(v);
    return read(v, now);
}

value_id form_builder::read(variable v, block_id in) {
    const std::vector<value_id> &here = held[(size_t) in];
    if((size_t) v < here.size() && here[(size_t) v] != NO_ID) return real(here[(size_t) v]);
    return read_from_before(v, in);
}

/** v was not written in block `in`: what it held when the block was entered */
value_id form_builder::read_from_before(variable v, block_id in) {
    const std::vector<block_id> &from = form.blocks[(size_t) in].comes_from;
    value_id value;

    if(!sealed[(size_t) in]) {
        value = make_in(in, true, JOIN, is_reference(v) ? REFERENCE : WHOLE);
        waiting[(size_t) in].push_back({ v, value });
    } else if(from.empty()) {
        value = entry_value(v);
    } else if(from.size() == 1) {
        value = read(v, from[0]);
    } else {
        // (written down before its inputs are looked for: a loop inside leads back here, and must find it)
        value = make_in(in, true, JOIN, is_reference(v) ? REFERENCE : WHOLE);
        std::vector<value_id> &here = held[(size_t) in];
        if((size_t) v >= here.size()) here.resize((size_t) v + 1, NO_ID);
        here[(size_t) v] = value;
        value = fill_join(v, value);
    }

    std::vector<value_id> &here = held[(size_t) in];
    if((size_t) v >= here.size()) here.resize((size_t) v + 1, NO_ID);
    here[(size_t) v] = value;
    return value;
}

/**
 * What the function is entered with: one operation for a variable, in the entry block, made when first asked for.
 *
 * A FRAME SLOT ABOVE THE STACK'S TOP AT ENTRY holds nothing of the function's: whatever an earlier call left there,
 * until the function writes it. It is UNWRITTEN (form.h) - null or 0 to whoever asks, and a frame state that names it
 * leaves the slot alone. (Were it "the reference the slot was entered with", that stale reference could travel
 * through a JOIN into a register, stay there across a collection, and be written back as if it were an object.)
 */
value_id form_builder::entry_value(variable v) {
    if((size_t) v >= entered.size()) entered.resize((size_t) v + 1, NO_ID);
    if(entered[(size_t) v] != NO_ID) return entered[(size_t) v];

    value_id value;
    if(v < REGISTERS) {
        value = make_in(0, true, ENTRY_REGISTER, WHOLE);
        form.of(value).number = v;
    } else if((v - REGISTERS) / 2 > top_at_start[0]) {
        value = make_in(0, true, UNWRITTEN, is_reference(v) ? REFERENCE : WHOLE);
        form.of(value).detail = is_reference(v) ? 1 : 0;
    } else {
        value = make_in(0, true, is_reference(v) ? ENTRY_REFERENCE : ENTRY_NUMBER, is_reference(v) ? REFERENCE : WHOLE);
        form.of(value).number = (v - REGISTERS) / 2;
    }
    entered[(size_t) v] = value;
    return value;
}

/**
 * Gives `join` its inputs: what v holds at the end of each block that leads to the JOIN's block. A decimal is put
 * in as its bits (see the top of this file) - by an operation at the end of the block it comes from.
 */
value_id form_builder::fill_join(variable v, value_id join) {
    const block_id in = form.of(join).block;
    // (a copy: reading may make operations, and the list of operations moves when it grows)
    const std::vector<block_id> from = form.blocks[(size_t) in].comes_from;

    for(block_id before : from) {
        value_id input = read(v, before);
        if(form.of(input).gives == DECIMAL) {
            const value_id bits = make_in(before, false, BITS_AS_WHOLE, WHOLE);
            form.of(bits).inputs[0] = input;
            input = bits;
        }
        form.of(join).joined.push_back(input);
        if((size_t) input >= joins_using.size()) joins_using.resize((size_t) input + 1);
        joins_using[(size_t) input].push_back(join);
    }
    return drop_join_of_one(join);
}

/**
 * A JOIN all of whose inputs are one value (or itself, round a loop) says nothing: the value takes its place.
 * JOINs that had this one as an input may now say nothing either.
 */
value_id form_builder::drop_join_of_one(value_id join) {
    value_id only = NO_ID;
    for(value_id input : form.of(join).joined) {
        input = real(input);
        if(input == join || input == only) continue;
        if(only != NO_ID) return join;          // two different values: a real JOIN
        only = input;
    }
    if(only == NO_ID) return join;              // (no way in at all: a block that is never reached)

    form.of(join).removed = true;
    if((size_t) join >= stands_for.size()) stands_for.resize((size_t) join + 1, NO_ID);
    stands_for[(size_t) join] = only;

    if((size_t) join < joins_using.size()) {
        const std::vector<value_id> users = joins_using[(size_t) join];
        for(value_id user : users) {
            if(user != join && !form.of(user).removed) drop_join_of_one(user);
        }
    }
    return real(only);
}

/** the value itself, or the one that took its place */
value_id form_builder::real(value_id value) {
    while((size_t) value < stands_for.size() && stands_for[(size_t) value] != NO_ID) value = stands_for[(size_t) value];
    return value;
}

/** every way into the block is finished: the JOINs that waited for that get their inputs */
void form_builder::seal(block_id which) {
    sealed[(size_t) which] = true;
    const std::vector<waiting_join> joins = waiting[(size_t) which];
    waiting[(size_t) which].clear();
    for(const waiting_join &one : joins) fill_join(one.of, one.join);
}

/**
 * The last step of build(): every mention of a value that was dropped becomes the value that took its place, and
 * the dropped operations leave their blocks.
 */
void form_builder::settle_stand_ins() {
    for(operation &o : form.operations) {
        for(value_id &input : o.inputs) if(input != NO_ID) input = real(input);
        for(value_id &input : o.joined) input = real(input);
    }
    for(frame_state &state : form.states) {
        for(value_id &value : state.numbers) value = real(value);
        for(value_id &value : state.references) value = real(value);
        for(value_id &value : state.registers) value = real(value);
        if(state.pointer.object != NO_ID) state.pointer.object = real(state.pointer.object);
        if(state.pointer.index != NO_ID) state.pointer.index = real(state.pointer.index);
    }
    for(block &b : form.blocks) {
        std::vector<value_id> kept;
        for(value_id id : b.operations) if(!form.of(id).removed) kept.push_back(id);
        b.operations = kept;
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
