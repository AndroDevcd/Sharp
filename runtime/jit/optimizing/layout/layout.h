//
// THE LAYOUT: where every value of a form lives while the machine code runs (optimizing_compiler.h).
// Nothing here knows a processor: a processor says how many registers of each kind it gives (register_counts) and
// gets back, for every value, a location - "whole-number register 3", "place 2 of the machine frame".
//
//      live_ranges.cpp             for every value, the stretches of the function it is needed in
//      register_allocator.cpp      a register for every value, the busiest values first
//
// THE LINE. The blocks are written one behind the other as they stand in the form, and so are their operations.
// Each operation has a POSITION in that line, an even number: 0, 2, 4 ... An operation at position p reads its
// inputs AT p and its value exists FROM p + 1. So a value that is read for the last time by the very operation that
// makes another does not overlap it - and the two may share a register (`i = i + 1` in one place).
//
// A value is needed in STRETCHES, one for each block it is live in: from where it is made (or the block's start)
// to where it is last read (or the block's end). Two values may share a register when none of their stretches
// overlap.
//
// WHERE A VALUE CAN LIVE
//      a register                  wherever it is needed (a value is never moved from one place to another)
//      the machine frame           a place of its own, when no register was free
//      where it was found          what the function was entered with stays in the fiber's stack or the VM's
//                                  register array until it gets a register - that costs nothing
//      nowhere                     a constant is written into the instruction that uses it
//

#ifndef SHARP_OPTIMIZING_LAYOUT_H
#define SHARP_OPTIMIZING_LAYOUT_H

#include "../form/form.h"

namespace optimizing {

struct location {
    enum kind : uint8_t {
        NOWHERE,                // the value is never needed
        WHOLE_REGISTER,         // whole-number register `number` (of the ones the processor gave)
        DECIMAL_REGISTER,       // decimal register `number`
        MACHINE_FRAME,          // place `number` of the function's own part of the machine stack, 8 bytes each
        SLOT_NUMBER,            // the number half of frame slot `number`, in the fiber's stack
        SLOT_REFERENCE,         // the reference half of frame slot `number`
        VM_REGISTER,            // VM register `number`, in the fiber's register array
        CONSTANT                // a constant: the operation that makes the value says which
    } where = NOWHERE;
    int number = 0;

    bool operator==(const location &other) const { return where == other.where && number == other.number; }
    bool operator!=(const location &other) const { return !(*this == other); }
    bool is_register() const { return where == WHOLE_REGISTER || where == DECIMAL_REGISTER; }
};

/** one stretch a value is needed in: positions first .. last of the line, both counted */
struct stretch {
    int first, last;
};

/** every stretch of one value, and how much it is used (a use in a loop counts eight times one outside it) */
struct live_range {
    std::vector<stretch> stretches;
    double weight = 0;

    bool is_needed() const { return !stretches.empty(); }
    bool overlaps(const live_range &other) const;
};

struct function_layout {
    std::vector<int> position;              // by value: its position in the line (-1: not in the form)
    std::vector<int> block_first;           // by block: the position of its first operation
    std::vector<int> block_last;            // by block: the position of its last operation
    std::vector<int> loop_depth;            // by block: how many loops it is inside (3 at most)
    std::vector<live_range> ranges;         // by value
    std::vector<location> locations;        // by value
    // by value: the fiber's memory still holds it, wherever it is needed, in the place it was read from
    // (fiber_home_of) - also when the value lives in a register. Then nobody has to write it back there.
    std::vector<bool> still_at_home;
    int frame_places = 0;                   // how many places of the machine frame are used
    // by register (the whole ones, then the decimal ones): the place of the machine frame where it waits while a
    // callee runs - for a register that holds a value across some call; -1 for one that never does
    std::vector<int> call_save_of;
    int whole_registers = 0;                // (how many of call_save_of's entries are whole registers)
    std::string problem;                    // not empty: the function cannot be laid out, and why (it is not compiled)

    const location &of(value_id id) const { return locations[(size_t) id]; }
    /** the machine frame's place where `the_register` waits while a callee runs (call_save_of) */
    int place_while_called(const location &the_register) const {
        const int index = the_register.where == location::DECIMAL_REGISTER ? whole_registers + the_register.number : the_register.number;
        return call_save_of[(size_t) index];
    }
};

/**
 * How many registers the processor gives the allocator, of each kind.
 * `for_references_only`: how many of the whole registers - the LAST ones - can hold a reference and nothing else.
 * None on a 64-bit processor. On a 32-bit one a whole number is two processor registers and a reference is one: a
 * register that is left over after the pairs still holds a reference.
 * `few`: there are too few whole registers for a loop's own values and for the values that live for a moment
 * between them. Then registers are handed out by how much a value is used FOR AS LONG AS IT HOLDS ONE, not by how
 * much it is used (register_allocator.cpp, turn_of).
 */
struct register_counts {
    int whole = 0;
    int decimal = 0;
    int for_references_only = 0;
    bool few = false;
};

/**
 * Where in the fiber's memory the value of an ENTRY_... or AFTER_CALL_... operation is found (a frame slot's number or
 * reference, a VM register); NOWHERE for every other operation.
 */
location fiber_home_of(const operation &o);

/** the line of operations, and every value's range in it (live_ranges.cpp) */
void find_live_ranges(const function_form &form, function_layout &layout);

/** a location for every value (register_allocator.cpp) */
void allocate_registers(const function_form &form, const register_counts &registers, function_layout &layout);

/** the layout as text: each value's stretches and location (the debug VM) */
std::string print_layout(const function_form &form, const function_layout &layout);

} // namespace optimizing

#endif //SHARP_OPTIMIZING_LAYOUT_H
