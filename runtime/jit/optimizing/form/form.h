//
// THE FORM: a function as the optimizing compiler sees it (optimizing_compiler.h).
//
// The bytecode says where every number is put: this slot of the frame, that VM register. The form does not. It says
// what is worked out from what:
//
//      total += values[i];             ALOAD64_S 7, 2, 4         v12 = read_element v3, v9
//                                      ADD_S 3, 3, 7             v13 = add v10, v12
//
// A VALUE is made by exactly one OPERATION and never changes; "slot 3" is not in the form at all, only v10 (what the
// slot held before) and v13 (what it holds after). Where two ways through the function meet and a slot may hold one
// value or another, a JOIN operation stands for "whichever it is" - one input for each way in.
//
// Operations are kept in BLOCKS: a stretch that is entered at its top only and left at its bottom only. The last
// operation of a block says where it goes (JUMP, BRANCH, RETURN, FALL_BACK).
//
// An operation that may have to give up (a GUARD: "this is not null") or may let the rest of the VM look (a
// SAFE_POINT) has a FRAME STATE: which value belongs in each frame slot and VM register at that bytecode
// instruction. With it the fiber's stack can be written as the first compiler keeps it, to carry on there.
//

#ifndef SHARP_OPTIMIZING_FORM_H
#define SHARP_OPTIMIZING_FORM_H

#include "../../jit_compiler.h"
#include <vector>
#include <string>
#include <map>

namespace optimizing {

/** what a value is */
enum value_kind : uint8_t {
    NO_VALUE,       // the operation makes none (a store, a jump)
    WHOLE,          // a 64-bit whole number
    DECIMAL,        // a 64-bit decimal
    REFERENCE       // an object, or null
};

typedef int32_t value_id;       // a value is named by the number of the operation that makes it
typedef int32_t block_id;
static const value_id NO_ID = -1;

enum operation_kind : uint8_t {
    // ---- values that are simply there
    WHOLE_CONSTANT,             // number
    DECIMAL_CONSTANT,           // decimal
    NULL_REFERENCE,
    // UNWRITTEN: "nobody wrote this half of the slot". A push writes one half of a frame slot - the number or the
    // reference - and the other half holds whatever was there. That half gets this value (detail: 0 the number
    // half, 1 the reference half). A frame state that names it writes nothing; anything else that asks gets 0 / null.
    UNWRITTEN,
    ENTRY_NUMBER,              // the number in frame slot `number` when the function was entered, as 64 bits
    ENTRY_REFERENCE,            // the reference in frame slot `number` when the function was entered
    ENTRY_REGISTER,             // VM register `number` when the function was entered, as 64 bits
    JOIN,                       // whichever of `joined` the way in gives (one for each block in comes_from, in order)

    // ---- whole numbers                                     a = inputs[0], b = inputs[1]
    // (ADD SUBTRACT MULTIPLY BIT_AND BIT_OR BIT_XOR SHIFT_LEFT with detail 32: done in 32 bits - the value is the
    //  low 32 bits of the result, without a sign. passes/narrow_numbers.cpp says when.)
    ADD, SUBTRACT, MULTIPLY,    // a op b, wrapping
    DIVIDE, REMAINDER,          // a / b toward zero, a % b, as vm_quotient / vm_remainder give them (the smallest
                                // number by -1 is itself, and leaves 0); b is never 0 here: a guard before it says so
    BIT_AND, BIT_OR, BIT_XOR,
    SHIFT_LEFT, SHIFT_RIGHT,    // a << b, a >> b (with the sign)
    ROTATE_RIGHT,               // the 32 bits of a turned right by b places (b a constant, 1 .. 31)
    NEGATE,                     // -a
    NARROW,                     // a cut to `detail` bits (8, 16, 32); number != 0: with its sign
    COMPARE,                    // a `condition(detail)` b: 1 or 0
    IS_ZERO,                    // a == 0: 1 or 0

    // ---- decimals
    DECIMAL_ADD, DECIMAL_SUBTRACT, DECIMAL_MULTIPLY, DECIMAL_DIVIDE,
    DECIMAL_NEGATE,
    DECIMAL_COMPARE,            // a `condition(detail)` b: 1 or 0 (a whole number)
    DECIMAL_MATH,               // function `detail` of a - and of b, for the functions of two numbers (math_functions.h)
    WHOLE_TO_DECIMAL,           // (double) a
    DECIMAL_TO_WHOLE,           // decimal_to_integer(a)
    BITS_AS_DECIMAL,            // the same 64 bits, read as a decimal
    BITS_AS_WHOLE,              // the same 64 bits, read as a whole number

    // ---- references
    IS_NULL,                    // a == null: 1 or 0
    SAME_REFERENCE,             // a and b are the same object (or both null): 1 or 0
    CLASS_OF,                   // the number of a's class, -1 for null and for an object that has none
    IS_OF_TYPE,                 // is_type(a, `number`): a class it is of (or made from), or a number array's element type; 1 or 0
    STATICS_OF,                 // the object that holds the static fields of class `number`
    TEXT_SAME,                  // a and b hold the same characters (null is a text of none): 1 or 0
    TEXT_HASH,                  // the hash of the text in a     (both may ask the runtime, which may raise: they
                                //                                have a frame state to fall back at)

    // ---- memory                                           (the object is never null here: a guard before it says so)
    READ_FIELD,                 // the number field at byte `number` of object a, kind `detail` (field_kind)
    WRITE_FIELD,                // ... = b
    READ_REFERENCE_FIELD,       // the reference field at byte `number` of object a
    WRITE_REFERENCE_FIELD,      // ... = b, and the collector is told (the write barrier)
    LENGTH_OF,                  // how many elements array a has; 0 for null
    READ_ELEMENT,               // a[b]: `detail` bits wide, number != 0: with its sign
    WRITE_ELEMENT,              // a[b] = inputs[2], cut to `detail` bits
    READ_REFERENCE_ELEMENT,     // a[b] of an array of references
    WRITE_REFERENCE_ELEMENT,    // a[b] = inputs[2], and the collector is told
    ATOMIC_STEP,                // step `detail` (atomic_step, interrupts/atomics.h) on the atomic whole number in item 0
                                // of array a, with the values b and inputs[2]: one step no other thread gets into.
                                // Its value is the step's answer. It has a frame state: for null, or an array
                                // without an item, it falls back BEFORE doing anything

    // ---- guards: when it is not so, fall back (they have a frame state)
    GUARD_NOT_NULL,             // a != null
    GUARD_HOLDS_NUMBERS,        // a is an array of numbers (and so not null)
    GUARD_INSIDE,               // 0 <= a < b
    GUARD_NOT_ZERO,             // a != 0
    GUARD_IS_OF_CLASS,          // a is an object of class `number` or of a class made from it (what a cast asks)
    GUARD_IS_EXACTLY,           // a is an object of class `number` itself: then the function a virtual call runs is known
    GUARD_IS_NUMBER_ARRAY,      // a is an array of numbers of type `number` (what a cast to double[], long[] ... asks)
    GUARD_ROOM_FOR_CALLERS,     // the fiber's list of callers has room for `number` more: before a callee that was
                                // built in is entered, so that falling back inside it can write them down

    // ---- the end of a block
    JUMP,                       // -> goes_to[0]
    BRANCH,                     // a != 0 -> goes_to[0], else goes_to[1]
    SWITCH,                     // a `when` table: a - `number` is 0 .. `detail` - 1 -> goes_to[that]; any other
                                // number -> goes_to[`detail`], the last
    RETURN,                     // the function is over (its result is in frame slot 0, as the bytecode put it)
    FALL_BACK,                  // carry on in the first compiler's code (frame state): what is not built yet

    // ---- letting the VM look
    SAFE_POINT,                 // if(thread->signal) the VM does what it must (frame state)

    // ---- calls
    // CALL: function `number` is called. Its frame state is the picture BEFORE the call: the whole of it is written
    // to the fiber's stack first (the callee finds its arguments there, the collector the references), and it is
    // where the code falls back to when the call cannot be made from here (the callee has no machine code yet ...).
    // What the call leaves behind is read by the three operations below, which stand right behind it.
    CALL,
    AFTER_CALL_NUMBER,          // the number in frame slot `number` now: what the callee handed back
    AFTER_CALL_REFERENCE,       // the reference in frame slot `number` now
    AFTER_CALL_REGISTER,        // VM register `number` now: every one of them may have been changed

    // ---- new objects (each has a frame state: when the runtime cannot make the object it raises an exception, and
    //      the first compiler's code deals with that)
    NEW_OBJECT,                 // an instance of class `number`, its fields all zero
    NEW_NUMBER_ARRAY,           // a elements of numbers of type `number` (data_type)
    NEW_REFERENCE_ARRAY,        // a elements of references
    NEW_CLASS_ARRAY,            // a elements of class `number`
    NEW_STRING                  // the program's string constant `number` (a negative number: the one shared text)
};

/** does the operation make a new object? */
inline bool makes_an_object(operation_kind kind) { return kind >= NEW_OBJECT && kind <= NEW_STRING; }

/** how two numbers are compared (COMPARE, DECIMAL_COMPARE) */
enum condition : uint8_t { LESS, GREATER, LESS_OR_EQUAL, GREATER_OR_EQUAL, EQUAL, NOT_EQUAL };

struct operation {
    operation_kind kind;
    value_kind gives = NO_VALUE;
    value_id inputs[3] = { NO_ID, NO_ID, NO_ID };
    int64_t number = 0;             // a constant, a slot, a byte offset ... (see the kind)
    double decimal = 0;
    int32_t detail = 0;             // a width, a field kind, a condition ... (see the kind)
    int32_t state = -1;             // its frame state (function_form::states), -1: none
    Int pc = 0;                     // the bytecode instruction it was built from
    block_id block = -1;
    std::vector<value_id> joined;   // JOIN only
    bool removed = false;           // taken out of the form (its number is not given to another)
};

/**
 * WHERE THE OBJECT POINTER IS (the bytecode's `ptr`: MOVL, MOVN, MOVG ... point it, PUSHOBJ, GETF ... use it).
 * In the form it is not a value: it is known, instruction by instruction, while the form is built.
 */
struct place {
    enum where : uint8_t {
        NOWHERE,        // not known (two ways in that left it in different places): nothing may use it
        IN_SLOT,        // the reference half of frame slot `number`
        IN_STATICS,     // the statics object of class `number`
        IN_FIELD,       // the reference field at byte `number` of object `object`
        IN_ELEMENT      // element `index` of the array of references `object`
    } where = NOWHERE;
    int64_t number = 0;
    value_id object = NO_ID;
    value_id index = NO_ID;

    bool operator==(const place &other) const {
        return where == other.where && number == other.number && object == other.object && index == other.index;
    }
};

/**
 * A function whose bytecode is in the form: the function the form is of, and every function that was BUILT INTO it
 * where it is called (form_builder.h, "building a callee in"). A callee's frame lies in its caller's: the arguments
 * the caller pushed are the callee's first slots. So every function of the form uses the SAME frame slots, numbered
 * from the outermost function's frame, and a callee's slot n is slot first_slot + n.
 */
struct built_function {
    const sharp_function *function = nullptr;
    int first_slot = 0;                 // its frame slot 0, as a slot of the outermost function's frame
    int caller = -1;                    // the built_function that calls it (-1: this is the outermost)
    int call_state = -1;                // the caller's frame state at the call: the picture BEFORE it
    int call_words = 1;                 // how long the calling instruction is
};

/** what the fiber's stack and the VM registers hold at one bytecode instruction, in values */
struct frame_state {
    int of_function = 0;                // which function of the form the instruction is in (function_form::functions)
    Int pc = 0;                         // the instruction the first compiler carries on at, in that function
    int top = 0;                        // the frame slot sp points at (a slot of the outermost function's frame)
    std::vector<value_id> numbers;      // by frame slot, 0 .. top: the number half
    std::vector<value_id> references;   // by frame slot, 0 .. top: the reference half
    std::vector<value_id> registers;    // by VM register
    place pointer;                      // where the object pointer is
};

struct block {
    Int first_pc = -1;                  // the bytecode instruction it starts at (-1: the entry, which has none)
    std::vector<value_id> operations;   // in order; the last one ends the block
    std::vector<block_id> comes_from;
    std::vector<block_id> goes_to;      // JUMP: one; BRANCH: where to when true, then when false
    bool reached = false;               // false: nothing leads here, it holds nothing
};

/** one way a virtual call can go: an object of exactly this class runs this function */
struct call_way {
    Int class_address;
    Int function_address;
};

struct function_form {
    sharp_function *function = nullptr;
    std::vector<built_function> functions;      // [0] is `function` itself; the others were built into it

    // A CALL THAT GOES BY THE CLASS OF AN OBJECT (a virtual call that has met several classes): the CALL has the
    // object as its input, and here are the ways it can go - one function for each class it has met. An object of
    // another class falls back. (The CALL's own `number` is the first way's function: all of them take the same
    // arguments and leave the stack the same.) A CALL that is not in here calls the one function it names.
    std::map<value_id, std::vector<call_way>> ways_of_call;

    /** how many callers of the form itself the function has: 0 for the outermost */
    int depth_of(int which) const {
        int depth = 0;
        for(int at = functions[(size_t) which].caller; at >= 0; at = functions[(size_t) at].caller) depth++;
        return depth;
    }
    std::vector<operation> operations;  // by value_id
    std::vector<block> blocks;          // blocks[0] is where the function is entered
    std::vector<frame_state> states;

    operation &of(value_id id) { return operations[(size_t) id]; }
    const operation &of(value_id id) const { return operations[(size_t) id]; }
};

/**
 * What comes before what in a form (form_order.cpp). It is worked out when it is made: a pass that changed which
 * block leads where, or moved operations, makes a new one.
 */
struct form_order {
    explicit form_order(const function_form &form);

    /** has operation `first` always run by the time `second` does? */
    bool is_before(value_id first, value_id second) const;
    /** does every way to block `second` pass through block `first`? (a block is before itself) */
    bool block_is_before(block_id first, block_id second) const;

    const function_form &form;
    std::vector<std::vector<bool>> passes_through;      // by block, by block
    std::vector<int> place_in_block;                    // by value: where in its block's list it stands (-1: nowhere)
};

/** the form as text, one operation a line (the debug VM: SHARP_OPTIMIZE_FORM) */
std::string print_form(const function_form &form);
const char *name_of(operation_kind kind);

/** "" when the form keeps its own rules, else what is wrong with it (the debug VM checks after every step) */
std::string check_form(const function_form &form);

} // namespace optimizing

#endif //SHARP_OPTIMIZING_FORM_H
