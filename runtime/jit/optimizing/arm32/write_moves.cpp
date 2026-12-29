//
// WHERE VALUES ARE, AND MOVING THEM (code_writer.h).
//
// An operation's writer never asks where a value lives. It says what it needs:
//
//      whole_in(v, A)              the pair of registers v is in - or A, after v was read into it
//      whole_result(v, A)          the pair to work v out in: its own, or A when v lives in memory
//      keep_whole_result(v, p)     ... and then v is put where it lives (nothing to do when p is its own pair)
//
// - for a whole number, which is two registers here. A REFERENCE is one: low_in(v, r), low_result(v, r),
// keep_reference_result(v, r) - and low_in also gives the low half of a whole number to whoever needs no more of it
// (an index, a count). A decimal: decimal_in, decimal_result, keep_decimal_result. The second argument is always
// the scratch the writer lends.
//
// MEMORY. An instruction reaches a place up to 4095 bytes from a register (a decimal: 1020, a half word: 255). For
// anything farther the address is made in ADDRESS (lr) first: reach(). A VM register is reached through the VM's
// register array, whose address waits in the machine frame and is read into ADDRESS too: base_of().
//
// write_moves() is for many moves that happen AT ONCE - the values of the JOINs when a block is entered, the
// fiber's stack when the code falls back (writer_plans: in_order).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../arm/arm32/arm32_machine.h"
#include "../../../memory/vm_stack.h"
#include <cstring>

namespace optimizing {
namespace arm32 {

// (in a ring of moves: "the value that was set aside" - it is in the pair B)
static const location SET_ASIDE = { location::WHOLE_REGISTER, -1 };

/** the pair a whole register of the layout stands for (not for one that holds references only) */
static pair pair_of(const location &at) {
    return at.number < 0 ? B : WHOLE_PAIR[at.number];
}

/** the register a reference in a whole register of the layout is in - which is also the low half of a number there */
static int low_register_of(const location &at) {
    return at.number < 0 ? B.low : at.number < WHOLE_PAIRS ? WHOLE_PAIR[at.number].low : REFERENCE_REGISTER[at.number - WHOLE_PAIRS];
}

static uint64_t bits_of(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/** the 64 bits a constant of the form stands for (a decimal: its bits; null and "nobody wrote this": 0) */
static uint64_t bits_of_constant(const operation &o) {
    return o.kind == DECIMAL_CONSTANT ? bits_of(o.decimal) : o.kind == WHOLE_CONSTANT ? (uint64_t) o.number : 0;
}

/**
 * The register to use as the base of a load or store at base + offset, when the instruction takes offsets up to
 * `limit` (in_words: multiples of 4 only). Too far: the address is made in ADDRESS, and the offset is 0.
 */
int code_writer::reach(int base, int32_t &offset, int limit, bool in_words) {
    if(offset >= -limit && offset <= limit && (!in_words || offset % 4 == 0)) return base;
    a.add_constant(ADDRESS, base, offset);
    offset = 0;
    return ADDRESS;
}

void code_writer::read_word(int into, int base, int32_t offset) {
    const int from = reach(base, offset, 4095);
    a.memory(true, false, into, from, offset);
}

void code_writer::write_word(int from, int base, int32_t offset) {
    const int to = reach(base, offset, 4095);
    a.memory(false, false, from, to, offset);
}

/** (the half whose register is the base goes last: the first load would take the base away) */
void code_writer::read_pair(pair into, int base, int32_t offset) {
    const int from = reach(base, offset, 4091);
    if(into.low == from) {
        a.memory(true, false, into.high, from, offset + 4);
        a.memory(true, false, into.low, from, offset);
    } else {
        a.memory(true, false, into.low, from, offset);
        a.memory(true, false, into.high, from, offset + 4);
    }
}

void code_writer::write_pair(pair from, int base, int32_t offset) {
    const int to = reach(base, offset, 4091);
    a.memory(false, false, from.low, to, offset);
    a.memory(false, false, from.high, to, offset + 4);
}

void code_writer::read_decimal(int into, int base, int32_t offset) {
    const int from = reach(base, offset, 1020, true);
    a.memory_decimal(true, into, from, offset);
}

void code_writer::write_decimal(int from, int base, int32_t offset) {
    const int to = reach(base, offset, 1020, true);
    a.memory_decimal(false, from, to, offset);
}

/** into = the thread: it is in the machine frame, where a body of the first compiler keeps it */
void code_writer::read_thread(int into) {
    read_word(into, assembler::STACK, armjit::ARM32_FRAME_THREAD);
}

/** into = the fiber: this code keeps it in the machine frame (code_writer.h, "THE REGISTERS") */
void code_writer::read_task(int into) {
    read_word(into, assembler::STACK, task_place());
}

/** cmp tested, number - for any 32 bits (a number no instruction can carry goes through ADDRESS) */
void code_writer::compare_to(int tested, uint32_t number) {
    uint32_t encoded = 0;
    if(assembler::as_constant(number, encoded)) { a.data_constant(assembler::ALWAYS, assembler::O_CMP, true, 0, tested, encoded); return; }
    a.constant(ADDRESS, number);
    a.data(assembler::ALWAYS, assembler::O_CMP, true, 0, tested, ADDRESS);
}

/** to = from & mask - for any 32 bits (through ADDRESS, as compare_to) */
void code_writer::mask_to(int to, int from, uint32_t mask) {
    uint32_t encoded = 0;
    if(assembler::as_constant(mask, encoded)) { a.data_constant(assembler::ALWAYS, assembler::O_AND, false, to, from, encoded); return; }
    a.constant(ADDRESS, mask);
    a.data(assembler::ALWAYS, assembler::O_AND, false, to, from, ADDRESS);
}

/** the flags of tested & bits: "ne" when one of the bits is set (through ADDRESS, as compare_to) */
void code_writer::test_bits(int tested, uint32_t bits) {
    uint32_t encoded = 0;
    if(assembler::as_constant(bits, encoded)) { a.data_constant(assembler::ALWAYS, assembler::O_TST, true, 0, tested, encoded); return; }
    a.constant(ADDRESS, bits);
    a.data(assembler::ALWAYS, assembler::O_TST, true, 0, tested, ADDRESS);
}

/** to = from >> places, zeros coming in (places: 0 to 31) */
void code_writer::shift_right_to(int to, int from, int places) {
    if(places == 0) a.move(to, from);
    else a.data(assembler::ALWAYS, assembler::O_MOV, false, to, 0, from, assembler::LSR, places);
}

/**
 * The 8 bytes of memory a location names (not for a register or a constant): the register they are reached from,
 * and how far from it. A VM register: the address of the VM's register array is read into ADDRESS first.
 */
int code_writer::base_of(const location &at, int32_t &offset) {
    switch(at.where) {
        case location::MACHINE_FRAME:
            offset = body_bytes + 8 * at.number;
            return assembler::STACK;
        case location::SLOT_NUMBER:
            offset = (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, var));
            return FRAME;
        case location::SLOT_REFERENCE:
            offset = (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj));
            return FRAME;
        default:        // VM_REGISTER
            read_word(ADDRESS, assembler::STACK, registers_place());
            offset = 8 * at.number;
            return ADDRESS;
    }
}

void code_writer::whole_constant(pair into, uint64_t value) {
    a.constant(into.low, (uint32_t) (value & 0xFFFFFFFFu));
    a.constant(into.high, (uint32_t) (value >> 32));
}

/** into = the constant, as 64 bits (a decimal: its bits) */
void code_writer::load_constant(pair into, value_id constant_value) {
    whole_constant(into, bits_of_constant(form.of(constant_value)));
}

/**
 * Is the value a constant an instruction can carry itself - 32 bits that are 8 bits turned by an even number of
 * places (arm32_assembler.h, as_constant), the upper half 0? `encoded`: how the instruction carries it.
 */
bool code_writer::is_small_number(value_id id, uint32_t &encoded) {
    const operation &o = form.of(id);
    if(layout.of(id).where != location::CONSTANT) return false;
    if(o.kind == NULL_REFERENCE || o.kind == UNWRITTEN) { encoded = 0; return true; }      // (both are 0 to whoever asks)
    if(o.kind != WHOLE_CONSTANT || o.number < 0 || o.number > 0xFFFFFFFFll) return false;
    return assembler::as_constant((uint32_t) o.number, encoded);
}

/**
 * The pair of registers the whole number (or the bits of a decimal) is in; `scratch` when it had to be read.
 * A reference that is asked for as a number: its register, and 0 as the high half (in scratch.high).
 */
pair code_writer::whole_in(value_id id, pair scratch) {
    const location &at = layout.of(id);
    int32_t offset = 0;
    switch(at.where) {
        case location::WHOLE_REGISTER:
            if(!is_reference_only(at) && !is_reference(id)) return pair_of(at);
            a.constant(scratch.high, 0);
            return { low_register_of(at), scratch.high };
        case location::DECIMAL_REGISTER:
            a.decimal_to_halves(scratch.low, scratch.high, decimal_register_of(at.number));
            return scratch;
        case location::CONSTANT:
            load_constant(scratch, id);
            return scratch;
        default: {
            const int base = base_of(at, offset);
            if(is_reference(id)) {
                read_word(scratch.low, base, offset);
                a.constant(scratch.high, 0);
            } else {
                read_pair(scratch, base, offset);
            }
            return scratch;
        }
    }
}

/** the register a reference is in - or the low half of a whole number; `scratch` when it had to be read */
int code_writer::low_in(value_id id, int scratch) {
    const location &at = layout.of(id);
    int32_t offset = 0;
    switch(at.where) {
        case location::WHOLE_REGISTER:
            return low_register_of(at);
        case location::DECIMAL_REGISTER:
            a.decimal_to_halves(scratch, TEMP, decimal_register_of(at.number));
            return scratch;
        case location::CONSTANT:
            a.constant(scratch, (uint32_t) (bits_of_constant(form.of(id)) & 0xFFFFFFFFu));
            return scratch;
        default: {
            const int base = base_of(at, offset);
            read_word(scratch, base, offset);
            return scratch;
        }
    }
}

/** the register the decimal is in; `scratch` when it had to be read (a constant is put together in TEMP and ADDRESS) */
int code_writer::decimal_in(value_id id, int scratch) {
    const location &at = layout.of(id);
    int32_t offset = 0;
    switch(at.where) {
        case location::DECIMAL_REGISTER:
            return decimal_register_of(at.number);
        case location::WHOLE_REGISTER: {
            const pair bits = pair_of(at);
            a.decimal_from_halves(scratch, bits.low, bits.high);
            return scratch;
        }
        case location::CONSTANT:
            load_constant({ TEMP, ADDRESS }, id);
            a.decimal_from_halves(scratch, TEMP, ADDRESS);
            return scratch;
        default: {
            const int base = base_of(at, offset);
            read_decimal(scratch, base, offset);
            return scratch;
        }
    }
}

pair code_writer::whole_result(value_id id, pair scratch) {
    const location &at = layout.of(id);
    return at.where == location::WHOLE_REGISTER && !is_reference_only(at) ? pair_of(at) : scratch;
}

int code_writer::low_result(value_id id, int scratch) {
    const location &at = layout.of(id);
    return at.where == location::WHOLE_REGISTER ? low_register_of(at) : scratch;
}

int code_writer::decimal_result(value_id id, int scratch) {
    const location &at = layout.of(id);
    return at.where == location::DECIMAL_REGISTER ? decimal_register_of(at.number) : scratch;
}

/** the whole number that was worked out in `in` goes where the value lives */
void code_writer::keep_whole_result(value_id id, pair in) {
    const location &at = layout.of(id);
    if(at.where == location::WHOLE_REGISTER || at.where == location::NOWHERE) return;
    if(at.where == location::DECIMAL_REGISTER) { a.decimal_from_halves(decimal_register_of(at.number), in.low, in.high); return; }
    int32_t offset = 0;
    const int base = base_of(at, offset);
    write_pair(in, base, offset);
}

/** the reference that was worked out in `in` goes where the value lives */
void code_writer::keep_reference_result(value_id id, int in) {
    const location &at = layout.of(id);
    if(at.where == location::WHOLE_REGISTER || at.where == location::NOWHERE) return;
    int32_t offset = 0;
    const int base = base_of(at, offset);
    write_word(in, base, offset);
}

void code_writer::keep_decimal_result(value_id id, int in) {
    const location &at = layout.of(id);
    if(at.where == location::DECIMAL_REGISTER || at.where == location::NOWHERE) return;
    if(at.where == location::WHOLE_REGISTER) {
        const pair bits = pair_of(at);
        a.decimal_to_halves(bits.low, bits.high, in);
        return;
    }
    int32_t offset = 0;
    const int base = base_of(at, offset);
    write_decimal(in, base, offset);
}

/** v = from, wherever v lives: a whole number */
void code_writer::set_whole(value_id id, pair from) {
    const pair own = whole_result(id, from);
    if(own.low != from.low) {
        a.move(own.low, from.low);
        a.move(own.high, from.high);
    }
    keep_whole_result(id, from);
}

/** v = from, wherever v lives: a reference */
void code_writer::set_reference(value_id id, int from) {
    const int own = low_result(id, from);
    a.move(own, from);
    keep_reference_result(id, from);
}

/**
 *      v = the flags say `condition` ? 1 : 0;
 * (Neither move changes the flags, and the result's registers are written only now: they may be the ones that were
 *  compared.)
 */
void code_writer::set_to_flag(value_id id, int condition) {
    const pair result = whole_result(id, A);
    a.data_constant(assembler::ALWAYS, assembler::O_MOV, false, result.low, 0, 0);
    a.data_constant(condition, assembler::O_MOV, false, result.low, 0, 1);
    a.data_constant(assembler::ALWAYS, assembler::O_MOV, false, result.high, 0, 0);
    keep_whole_result(id, result);
}

/**
 * to = from. `moved`: the value that is on its way (NO_ID: whatever a ring of moves set aside).
 *
 * A REFERENCE - `moved` is one, or one end is a place only a reference can be in - is 32 bits:
 *      register <- register        mov
 *      register <- memory          ldr                         and the other way round: str
 *      memory <- memory            through TEMP
 *      anything <- null            0; into memory through TEMP
 * ANYTHING ELSE is 64 bits, whatever they are:
 *      pair <- pair                two movs;       pair <-> decimal register: vmov
 *      pair <- memory              two loads                   and the other way round: two stores
 *      decimal register <- memory  vldr                        and the other way round: vstr
 *      memory <- memory            8 bytes at once, through d7
 *      anything <- a constant      built in the pair; into a decimal register through TEMP and ADDRESS; into
 *                                  memory a half at a time through TEMP
 */
void code_writer::write_move(const location &to, const location &from, value_id moved) {
    const bool to_register = to.where == location::WHOLE_REGISTER, to_decimal = to.where == location::DECIMAL_REGISTER;
    const bool reference = is_reference(moved) || is_reference_only(to) || is_reference_only(from)
                           || to.where == location::SLOT_REFERENCE || from.where == location::SLOT_REFERENCE;
    int32_t offset = 0;

    if(reference) {
        if(from.where == location::CONSTANT) {
            if(to_register) { a.constant(low_register_of(to), 0); return; }
            a.constant(TEMP, 0);
            const int base = base_of(to, offset);
            write_word(TEMP, base, offset);
        } else if(from.where == location::WHOLE_REGISTER) {
            if(to_register) { a.move(low_register_of(to), low_register_of(from)); return; }
            const int base = base_of(to, offset);
            write_word(low_register_of(from), base, offset);
        } else {
            const int base = base_of(from, offset);
            if(to_register) { read_word(low_register_of(to), base, offset); return; }
            read_word(TEMP, base, offset);
            const int target = base_of(to, offset);
            write_word(TEMP, target, offset);
        }
        return;
    }

    if(from.where == location::CONSTANT) {
        const uint64_t bits = bits_of_constant(form.of(moved));
        if(to_register) {
            whole_constant(pair_of(to), bits);
        } else if(to_decimal) {
            whole_constant({ TEMP, ADDRESS }, bits);
            a.decimal_from_halves(decimal_register_of(to.number), TEMP, ADDRESS);
        } else {
            int base = base_of(to, offset);
            base = reach(base, offset, 4091);
            a.constant(TEMP, (uint32_t) (bits & 0xFFFFFFFFu));
            a.memory(false, false, TEMP, base, offset);
            if((uint32_t) (bits >> 32) != (uint32_t) (bits & 0xFFFFFFFFu)) a.constant(TEMP, (uint32_t) (bits >> 32));
            a.memory(false, false, TEMP, base, offset + 4);
        }
    } else if(from.where == location::WHOLE_REGISTER) {
        const pair source = pair_of(from);
        if(to_register) {
            a.move(pair_of(to).low, source.low);
            a.move(pair_of(to).high, source.high);
        } else if(to_decimal) {
            a.decimal_from_halves(decimal_register_of(to.number), source.low, source.high);
        } else {
            const int base = base_of(to, offset);
            write_pair(source, base, offset);
        }
    } else if(from.where == location::DECIMAL_REGISTER) {
        const int source = decimal_register_of(from.number);
        if(to_register) {
            a.decimal_to_halves(pair_of(to).low, pair_of(to).high, source);
        } else if(to_decimal) {
            a.decimal_move(decimal_register_of(to.number), source);
        } else {
            const int base = base_of(to, offset);
            write_decimal(source, base, offset);
        }
    } else {
        const int base = base_of(from, offset);
        if(to_register) {
            read_pair(pair_of(to), base, offset);
        } else if(to_decimal) {
            read_decimal(decimal_register_of(to.number), base, offset);
        } else {
            read_decimal(DECIMAL_ON_ITS_WAY, base, offset);
            const int target = base_of(to, offset);
            write_decimal(DECIMAL_ON_ITS_WAY, target, offset);
        }
    }
}

/**
 * All of `moves` at once: every target ends up with what its source held BEFORE any of them. The order is
 * writer_plans' (in_order); a value that has to be set aside meanwhile goes to the pair B.
 */
void code_writer::write_moves(const std::vector<move> &moves) {
    in_order(moves, SET_ASIDE, [&](const location &to, const location &from, value_id moved) { write_move(to, from, moved); });
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
