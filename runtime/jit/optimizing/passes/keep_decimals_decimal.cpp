//
// A DECIMAL STAYS A DECIMAL (passes.h).
//
// The bytecode moves a number without saying what kind it is, so the builder makes every number that is only moved
// - one read from the fiber's stack, one that comes out of a JOIN - a whole number: 64 bits as they are. A decimal
// that goes through such a place is turned into its bits on the way in and back into a decimal on the way out:
//
//      v20 = join v12, v31                 a sum of decimals, round a loop
//      v21 = bits_as_decimal v20
//      v30 = decimal_add v21, v9
//      v31 = bits_as_whole v30
//
// - two moves between a decimal register and a whole-number one, every time round. But nothing ever looks at the bits:
// the JOIN only takes decimals turned into bits, and is only read as a decimal. Such a value IS a decimal:
//
//      v20 = join v12', v30                (a decimal)
//      v30 = decimal_add v20, v9
//
// A value can become a decimal when it is one of these kinds (can_be_either): a JOIN, what the function was entered
// with or a call left behind, a 64-bit read of a field or an element. It does, when
//      every operation that uses it reads it as a decimal      bits_as_decimal, or a JOIN that becomes one too
//      (a JOIN) everything it chooses from is a decimal        made into bits, or a value that becomes one too
// JOINs round a loop depend on each other, so the pass starts by believing all of them and takes back the ones
// that do not hold, until nothing changes. A frame state may name the value either way: it writes 64 bits.
//
// THE SAME WITHOUT A JOIN: a decimal that is put into a slot before a loop and read inside it never changes, so no
// JOIN stands between - only the two turns:
//
//      v5 = bits_as_whole v4               (before the loop)
//      v9 = bits_as_decimal v5             (inside it: a move from a whole-number register, every time round)
//
// v9 is v4. And when nothing but such reads and frame states use v5, v5 is not needed either (drop_round_trips).
//

#include "passes.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

namespace {

struct decimal_finder {
    function_form &form;
    std::vector<bool> becomes_decimal;

    explicit decimal_finder(function_form &form) : form(form), becomes_decimal(form.operations.size(), false) {}

    /** a whole number that is only moved, never worked on: nothing says its 64 bits are not a decimal's */
    static bool can_be_either(const operation &o) {
        if(o.gives != WHOLE) return false;
        switch(o.kind) {
            case JOIN: case ENTRY_NUMBER: case AFTER_CALL_NUMBER:
                return true;
            case READ_FIELD:    return o.detail == 7;       // (FK_CELL: 8 bytes as they are)
            case READ_ELEMENT:  return o.detail == 64;
            default:            return false;
        }
    }

    /** is the input of a JOIN a decimal - one that was made into bits, or a value that becomes a decimal? */
    bool is_decimal_input(value_id input) {
        const operation &o = form.of(input);
        return o.kind == BITS_AS_WHOLE || becomes_decimal[(size_t) input];
    }

    /** one round: every believed value that does not hold after all is taken back. true: one was. */
    bool take_back_what_does_not_hold() {
        std::vector<bool> holds = becomes_decimal;
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                // an operation that reads a believed value as anything but a decimal - but for the ones that only
                // put its 64 bits somewhere (the number a store writes, the number a function hands back)
                for(int i = 0; i < 3; i++) {
                    if(o.inputs[i] == NO_ID || o.kind == BITS_AS_DECIMAL) continue;
                    const bool only_stores_it = (o.kind == WRITE_FIELD && i == 1 && o.detail == 7)
                                             || (o.kind == WRITE_ELEMENT && i == 2 && o.detail == 64)
                                             || (o.kind == RETURN && i == 0);
                    if(!only_stores_it) holds[(size_t) o.inputs[i]] = false;
                }
                if(o.kind == JOIN) {
                    for(value_id input : o.joined) {
                        if(!becomes_decimal[(size_t) id]) holds[(size_t) input] = false;         // a JOIN that stays whole reads bits
                        else if(!is_decimal_input(input)) holds[(size_t) id] = false;            // a believed JOIN with a whole input
                    }
                }
            }
        }
        const bool changed = holds != becomes_decimal;
        becomes_decimal = holds;
        return changed;
    }

    /**
     * Believe every value that can be either, take back what does not hold - and then keep only the values something
     * SAYS are decimals: a whole number that is only passed along (a count handed from slot to slot) could "be either"
     * too, and gains nothing from a decimal register.
     */
    void find() {
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) becomes_decimal[(size_t) id] = can_be_either(form.of(id));
        }
        while(take_back_what_does_not_hold()) {}

        const std::vector<bool> said = find_what_is_said_to_be_decimal();
        for(size_t v = 0; v < becomes_decimal.size(); v++) becomes_decimal[v] = becomes_decimal[v] && said[v];
        while(take_back_what_does_not_hold()) {}
    }

    /**
     * A believed value is said to be a decimal when an operation reads it as one, or (a JOIN) when it takes a decimal
     * that was made into bits - and then so is every believed value it is joined with, up and down: they are one
     * variable of the program.
     */
    std::vector<bool> find_what_is_said_to_be_decimal() {
        std::vector<bool> said(form.operations.size(), false);
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                if(o.kind == BITS_AS_DECIMAL) said[(size_t) o.inputs[0]] = true;
                for(value_id input : o.joined) if(form.of(input).kind == BITS_AS_WHOLE) said[(size_t) id] = true;
            }
        }
        for(bool changed = true; changed;) {
            changed = false;
            for(const block &one : form.blocks) {
                for(value_id id : one.operations) {
                    const operation &o = form.of(id);
                    if(o.kind != JOIN || !becomes_decimal[(size_t) id]) continue;
                    for(value_id input : o.joined) {
                        if(!becomes_decimal[(size_t) input] || said[(size_t) input] == said[(size_t) id]) continue;
                        said[(size_t) input] = said[(size_t) id] = true;
                        changed = true;
                    }
                }
            }
        }
        return said;
    }

    /**
     * The values that become decimals say so; a JOIN takes the decimals themselves, not their bits; and every
     * "the bits of this, as a decimal" of such a value is the value.
     */
    void change() {
        std::vector<value_id> stands_for(form.operations.size(), NO_ID);
        for(size_t v = 0; v < form.operations.size(); v++) {
            operation &o = form.operations[v];
            if(becomes_decimal[v]) {
                o.gives = DECIMAL;
                for(value_id &input : o.joined) {
                    if(form.of(input).kind == BITS_AS_WHOLE) input = form.of(input).inputs[0];
                }
            } else if(o.kind == BITS_AS_DECIMAL && !o.removed && becomes_decimal[(size_t) o.inputs[0]]) {
                stands_for[v] = o.inputs[0];
            }
        }
        drop_round_trips(stands_for);
        replace_values(form, stands_for);
    }

    /**
     * A decimal made into bits and read back as a decimal is the decimal:
     *      v9 = bits_as_decimal (bits_as_whole v4)         ->  v9 is v4
     * and the bits themselves stand for the decimal when no operation works on them as bits - what is left are
     * frame states, which write 64 bits either way.
     */
    void drop_round_trips(std::vector<value_id> &stands_for) {
        const std::vector<bool> used_as_bits = find_what_is_used_as_bits();
        for(size_t v = 0; v < form.operations.size(); v++) {
            const operation &o = form.operations[v];
            if(o.removed || stands_for[v] != NO_ID) continue;
            if(o.kind == BITS_AS_DECIMAL && form.of(o.inputs[0]).kind == BITS_AS_WHOLE && !form.of(o.inputs[0]).removed) {
                stands_for[v] = form.of(o.inputs[0]).inputs[0];
            } else if(o.kind == BITS_AS_WHOLE && !used_as_bits[v] && form.of(o.inputs[0]).gives == DECIMAL) {
                stands_for[v] = o.inputs[0];
            }
        }
    }

    /** by value: some operation other than "the bits of this, as a decimal" takes it - an input, or one a JOIN chooses from */
    std::vector<bool> find_what_is_used_as_bits() {
        std::vector<bool> used(form.operations.size(), false);
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                if(o.kind == BITS_AS_DECIMAL) continue;
                for(int i = 0; i < 3; i++) if(o.inputs[i] != NO_ID) used[(size_t) o.inputs[i]] = true;
                for(value_id input : o.joined) used[(size_t) input] = true;
            }
        }
        return used;
    }
};

} // namespace

void keep_decimals_decimal(function_form &form) {
    decimal_finder finder(form);
    finder.find();
    finder.change();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
