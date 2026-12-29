//
// NUMBERS NARROWER THAN 64 BITS (passes.h).
//
// Every whole number of the VM is 64 bits wide. A program's `int`, `uint`, `short`, `char` ... are kept that narrow by
// cutting: after each piece of arithmetic the bytecode has a NARROW, and it has one again every time such a variable
// is handed from one place to another.
//
//      v10 = add v8, v9                    v10 = add v8, v9  [in 32 bits]
//      v11 = narrow v10 [32 bits]   ->
//      v12 = narrow v11 [32 bits]          (both gone: v10 is the cut number)
//
// Three things are done here, all from one piece of knowledge - HOW LARGE EACH NUMBER CAN BE (its range):
//
//   1. A NARROW OF A NUMBER THAT FITS ALREADY is that number. `h = g` on two uint variables cuts nothing.
//   2. ARITHMETIC WHOSE RESULT IS ONLY EVER CUT TO 32 BITS (without a sign) IS DONE IN 32 BITS: the processor's
//      32-bit add, subtract, multiply, and, or, xor and shift-left give exactly the low 32 bits of the 64-bit ones,
//      with the upper half cleared. The operation says so (detail 32) and the NARROW is gone.
//   3. A ROTATION WRITTEN WITH TWO SHIFTS is one instruction:  (x >> n) | (x << (32 - n))  on a 32-bit x.
//
// THE RANGE OF A NUMBER is found from what makes it: a constant is itself, a NARROW or a read of a narrow field or
// element is what that width holds, a comparison is 0 or 1, `and` with a number that is not negative is no larger
// than it, a JOIN is everything its inputs can be - and so on (range_of). A JOIN in a loop depends on itself: all
// ranges start as "nothing yet" and grow, round by round, until they stand still; a number that keeps growing (a
// counter) is given up as "anything".
//

#include "passes.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../../memory/sharp_object.h"
#include <cstdint>

namespace optimizing {

namespace {

/** every number from low to high; low > high: nothing yet */
struct range {
    int64_t low, high;

    bool is_nothing() const { return low > high; }
    bool is_inside(const range &other) const { return !is_nothing() && low >= other.low && high <= other.high; }
    bool operator==(const range &other) const { return low == other.low && high == other.high; }
};

const range ANYTHING = { INT64_MIN, INT64_MAX };
const range NOTHING_YET = { INT64_MAX, INT64_MIN };
const range ZERO_OR_ONE = { 0, 1 };

/** what `bits` bits hold, with a sign or without (64: anything) */
range range_of_width(int bits, bool with_sign) {
    if(bits >= 64) return ANYTHING;
    if(with_sign) return { -((int64_t) 1 << (bits - 1)), ((int64_t) 1 << (bits - 1)) - 1 };
    return { 0, ((int64_t) 1 << bits) - 1 };
}

range range_of_field(int kind) {
    switch(kind) {
        case FK_INT8:   return range_of_width(8, true);
        case FK_UINT8:  return range_of_width(8, false);
        case FK_INT16:  return range_of_width(16, true);
        case FK_UINT16: return range_of_width(16, false);
        case FK_INT32:  return range_of_width(32, true);
        case FK_UINT32: return range_of_width(32, false);
        default:        return ANYTHING;
    }
}

/** the narrowest of 8, 16, 32, 64 bits with a sign that holds all of r */
int signed_width_of(const range &r) {
    for(int bits : { 8, 16, 32 }) {
        if(r.is_inside(range_of_width(bits, true))) return bits;
    }
    return 64;
}

/** the smallest 2^n - 1 that is not below n (for a number that is not negative: every bit it can have set) */
int64_t all_bits_up_to(int64_t n) {
    int64_t bits = 0;
    while(bits < n) bits = bits * 2 + 1;
    return bits;
}

struct narrower {
    function_form &form;
    std::vector<range> ranges;          // by value
    std::vector<int> uses;              // by value: how many operations, JOINs and frame states name it

    explicit narrower(function_form &form) : form(form) {}

    bool is_constant(value_id id, int64_t &number) const {
        if(id == NO_ID || form.of(id).kind != WHOLE_CONSTANT) return false;
        number = form.of(id).number;
        return true;
    }

    /** a op b on two ranges, for the three operations on bits: no wider than the wider of the two */
    range range_of_bits(operation_kind kind, const range &a, const range &b) const {
        const bool a_positive = a.low >= 0, b_positive = b.low >= 0;
        if(kind == BIT_AND) {
            if(a_positive && b_positive) return { 0, a.high < b.high ? a.high : b.high };
            if(a_positive) return { 0, a.high };
            if(b_positive) return { 0, b.high };
        } else if(a_positive && b_positive) {
            return { 0, all_bits_up_to(a.high > b.high ? a.high : b.high) };
        }
        const int a_bits = signed_width_of(a), b_bits = signed_width_of(b);
        return range_of_width(a_bits > b_bits ? a_bits : b_bits, true);
    }

    /** what the operation's value can be, from the ranges of its inputs as they stand (see the top of this file) */
    range range_of(const operation &o) const {
        const range a = o.inputs[0] != NO_ID ? ranges[(size_t) o.inputs[0]] : ANYTHING;
        const range b = o.inputs[1] != NO_ID ? ranges[(size_t) o.inputs[1]] : ANYTHING;
        int64_t count = 0;

        switch(o.kind) {
            case WHOLE_CONSTANT:    return { o.number, o.number };
            case UNWRITTEN:         return { 0, 0 };
            case COMPARE: case IS_ZERO: case IS_NULL: case SAME_REFERENCE: case IS_OF_TYPE: case DECIMAL_COMPARE:
            case TEXT_SAME:
                return ZERO_OR_ONE;
            case TEXT_HASH:         return range_of_width(32, true);
            case ATOMIC_STEP:       return ANYTHING;
            case LENGTH_OF:         return range_of_width(32, false);
            case READ_FIELD:        return range_of_field(o.detail);
            case READ_ELEMENT:      return range_of_width(o.detail, o.number != 0);
            case ROTATE_RIGHT:      return range_of_width(32, false);
            case JOIN: {
                range all = NOTHING_YET;
                for(value_id input : o.joined) {
                    const range &one = ranges[(size_t) input];
                    if(one.is_nothing()) continue;
                    if(all.is_nothing()) all = one;
                    else all = { one.low < all.low ? one.low : all.low, one.high > all.high ? one.high : all.high };
                }
                return all;
            }
            default: break;
        }

        // ---- the ones that work on a (and b): nothing is known before their inputs are
        if(a.is_nothing() || (o.inputs[1] != NO_ID && b.is_nothing())) return NOTHING_YET;
        switch(o.kind) {
            case NARROW: {
                const range width = range_of_width(o.detail, o.number != 0);
                return a.is_inside(width) ? a : width;
            }
            case ADD: case SUBTRACT: case MULTIPLY: case BIT_AND: case BIT_OR: case BIT_XOR: case SHIFT_LEFT:
                if(o.detail == 32) return range_of_width(32, false);        // (done in 32 bits: point 2)
                break;
            default: break;
        }
        switch(o.kind) {
            case BIT_AND: case BIT_OR: case BIT_XOR:
                return range_of_bits(o.kind, a, b);
            case ADD: {
                int64_t low, high;
                if(__builtin_add_overflow(a.low, b.low, &low) || __builtin_add_overflow(a.high, b.high, &high)) return ANYTHING;
                return { low, high };
            }
            case SUBTRACT: {
                int64_t low, high;
                if(__builtin_sub_overflow(a.low, b.high, &low) || __builtin_sub_overflow(a.high, b.low, &high)) return ANYTHING;
                return { low, high };
            }
            case SHIFT_RIGHT:           // (with the sign: both ends move the same way)
                if(!is_constant(o.inputs[1], count)) return a.low >= 0 ? range{ 0, a.high } : ANYTHING;
                return { a.low >> (count & 63), a.high >> (count & 63) };
            case SHIFT_LEFT:
                if(!is_constant(o.inputs[1], count) || a.low < 0 || (count & 63) > 62) return ANYTHING;
                if(a.high > (INT64_MAX >> (count & 63))) return ANYTHING;
                return { a.low << (count & 63), a.high << (count & 63) };
            case REMAINDER:
                if(a.low >= 0 && b.low > 0) return { 0, b.high - 1 };
                return ANYTHING;
            default:
                return ANYTHING;
        }
    }

    /** the ranges of all values: round and round until they stand still (a number still growing after a few: anything) */
    void find_ranges() {
        const int PATIENT_ROUNDS = 8;
        ranges.assign(form.operations.size(), NOTHING_YET);
        bool changed = true;
        for(int round = 0; changed; round++) {
            changed = false;
            for(const block &one : form.blocks) {
                for(value_id id : one.operations) {
                    const operation &o = form.of(id);
                    if(o.gives != WHOLE) continue;
                    range found = range_of(o);
                    if(found == ranges[(size_t) id]) continue;
                    if(round >= PATIENT_ROUNDS) {           // still moving: given up, and it stays given up
                        if(ranges[(size_t) id] == ANYTHING) continue;
                        found = ANYTHING;
                    }
                    ranges[(size_t) id] = found;
                    changed = true;
                }
            }
        }
        // (what never got a range - a value that is not a whole number, a ring of JOINs nothing leads into)
        for(range &one : ranges) if(one.is_nothing()) one = ANYTHING;
    }

    void count_uses() {
        uses.assign(form.operations.size(), 0);
        auto use = [&](value_id id) { if(id != NO_ID) uses[(size_t) id]++; };
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                for(value_id input : o.inputs) use(input);
                for(value_id input : o.joined) use(input);
            }
        }
        for(const frame_state &state : form.states) {
            for(value_id id : state.numbers) use(id);
            for(value_id id : state.references) use(id);
            for(value_id id : state.registers) use(id);
            use(state.pointer.object);
            use(state.pointer.index);
        }
    }

    /** can the operation be done in 32 bits and give the low 32 bits of its 64-bit self? (a shift: by less than 32) */
    bool works_in_32_bits(const operation &o) const {
        int64_t count = 0;
        switch(o.kind) {
            case ADD: case SUBTRACT: case MULTIPLY: case BIT_AND: case BIT_OR: case BIT_XOR:
                return true;
            case SHIFT_LEFT:
                return is_constant(o.inputs[1], count) && count >= 0 && count < 32;
            default:
                return false;
        }
    }

    /**
     * Points 1 and 2 for every NARROW: it is its input when that fits already, or when the input is arithmetic that
     * nothing else reads and is now done in 32 bits. true: some NARROW went.
     */
    bool drop_narrows() {
        find_ranges();
        count_uses();
        std::vector<value_id> stands_for(form.operations.size(), NO_ID);
        bool dropped = false;

        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                const operation &o = form.of(id);
                if(o.kind != NARROW) continue;
                operation &input = form.of(o.inputs[0]);
                const bool to_32_unsigned = o.detail == 32 && o.number == 0;

                if(ranges[(size_t) o.inputs[0]].is_inside(range_of_width(o.detail, o.number != 0))) {
                    stands_for[(size_t) id] = o.inputs[0];
                } else if(to_32_unsigned && uses[(size_t) o.inputs[0]] == 1 && works_in_32_bits(input)) {
                    input.detail = 32;
                    stands_for[(size_t) id] = o.inputs[0];
                } else {
                    continue;
                }
                dropped = true;
            }
        }
        if(dropped) replace_values(form, stands_for);
        return dropped;
    }

    /**
     * Point 3:     v = (x << (32 - n)) | (x >> n)      in 32 bits, x a 32-bit number without a sign
     *      ->      v = rotate_right x, n
     * The two shifts are left for remove_unused, when nothing else reads them.
     */
    void find_rotations() {
        find_ranges();
        for(const block &one : form.blocks) {
            for(value_id id : one.operations) {
                operation &o = form.of(id);
                if(o.kind != BIT_OR || o.detail != 32) continue;
                const operation &first = form.of(o.inputs[0]), &second = form.of(o.inputs[1]);
                const bool left_first = first.kind == SHIFT_LEFT && second.kind == SHIFT_RIGHT;
                const bool right_first = first.kind == SHIFT_RIGHT && second.kind == SHIFT_LEFT;
                if(!left_first && !right_first) continue;
                const operation &to_left = left_first ? first : second, &to_right = left_first ? second : first;

                int64_t left_by = 0, right_by = 0;
                if(to_left.inputs[0] != to_right.inputs[0]) continue;
                if(!is_constant(to_left.inputs[1], left_by) || !is_constant(to_right.inputs[1], right_by)) continue;
                if(right_by <= 0 || right_by >= 32 || left_by + right_by != 32) continue;
                if(!ranges[(size_t) to_right.inputs[0]].is_inside(range_of_width(32, false))) continue;

                const value_id rotated = to_right.inputs[0], by = to_right.inputs[1];
                o.kind = ROTATE_RIGHT;
                o.detail = 0;
                o.inputs[0] = rotated;
                o.inputs[1] = by;
            }
        }
    }
};

} // namespace

void narrow_numbers(function_form &form) {
    narrower work(form);
    for(int round = 0; round < 4 && work.drop_narrows(); round++) {}
    work.find_rotations();
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
