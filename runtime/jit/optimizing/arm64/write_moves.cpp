//
// WHERE VALUES ARE, AND MOVING THEM (code_writer.h).
//
// An operation's writer never asks where a value lives. It says what it needs:
//
//      whole_in(v, x0)             the register v is in - or x0, after v was read into it
//      whole_result(v, x0)         the register to work v out in: its own, or x0 when v lives in memory
//      keep_whole_result(v, r)     ... and then v is put where it lives (nothing to do when r is its own register)
//
// and the same three for decimals. The second argument is always the scratch register the writer lends.
// An ARM instruction takes its operands from registers, and a small number at most (is_small_number): there is no
// "the second operand straight from memory" as on x86-64.
//
// write_moves() is for many moves that happen AT ONCE - the values of the JOINs when a block is entered, the
// fiber's stack when the code falls back (writer_plans: in_order).
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../../memory/vm_stack.h"
#include <cstring>

using namespace asmjit;

namespace optimizing {
namespace arm64 {

// (in a ring of moves: "the value that was set aside" - it is in x11)
static const location SET_ASIDE = { location::WHOLE_REGISTER, -1 };

static whole_register register_of_whole(const location &at) {
    return at.number < 0 ? x11 : WHOLE_REGISTER[at.number];
}

static decimal_register register_of_decimal(const location &at) {
    return decimal_register_of(at.number);
}

static uint64_t bits_of(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/** to = the 64 bits `value`: as few instructions as it has 16-bit pieces that are not 0 */
void code_writer::constant(const whole_register &to, uint64_t value) {
    a.movz(to, Imm(value & 0xFFFF), Imm(0));
    for(int shift = 16; shift < 64; shift += 16) {
        const uint64_t part = (value >> shift) & 0xFFFF;
        if(part != 0) a.movk(to, Imm(part), Imm(shift));
    }
}

/**
 * base + offset as the operand of a load or store of `bytes` bytes. The instruction itself takes an offset of 0 to
 * 4095 times the bytes, or -256 to 255; anything else is added up in x17 first.
 */
a64::Mem code_writer::memory(const whole_register &base, int64_t offset, int bytes) {
    const bool scaled = offset >= 0 && offset % bytes == 0 && offset / bytes < 4096;
    const bool small = offset >= -256 && offset <= 255;
    if(scaled || small) return a64::ptr(base, (int32_t) offset);
    constant(x17, (uint64_t) offset);
    a.add(x17, base, x17);
    return a64::ptr(x17);
}

/** a place of the machine frame's first part (the first compiler's shape: arm64_machine.h), `offset` bytes from its start */
a64::Mem code_writer::frame_place(int offset, int bytes) {
    return memory(sp, lowered + offset, bytes);
}

/** the 8 bytes of memory a location names (not for a register or a constant) */
a64::Mem code_writer::memory_of(const location &at) {
    switch(at.where) {
        case location::MACHINE_FRAME:  return memory(sp, lowered + body_bytes + 8 * at.number, 8);
        case location::SLOT_NUMBER:    return memory(FRAME, (int64_t) (sizeof(stack_item) * at.number + offsetof(stack_item, var)), 8);
        case location::SLOT_REFERENCE: return memory(FRAME, (int64_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj)), 8);
        default:                       return memory(VM_REGISTERS, 8 * at.number, 8);      // VM_REGISTER
    }
}

/** is the value a constant from 0 to 4095 - one an add, a subtract or a compare can carry itself? */
bool code_writer::is_small_number(value_id id, int64_t &number) {
    const operation &o = form.of(id);
    if(layout.of(id).where != location::CONSTANT) return false;
    if(o.kind == NULL_REFERENCE || o.kind == UNWRITTEN) { number = 0; return true; }     // (both are 0 to whoever asks)
    if(o.kind != WHOLE_CONSTANT || o.number < 0 || o.number > 4095) return false;
    number = o.number;
    return true;
}

/** into = the constant, as 64 bits (a decimal: its bits) */
void code_writer::load_constant(whole_register into, value_id constant_value) {
    const operation &o = form.of(constant_value);
    constant(into, o.kind == DECIMAL_CONSTANT ? bits_of(o.decimal) : o.kind == WHOLE_CONSTANT ? (uint64_t) o.number : 0);
}

/** the register the whole number (or reference, or the bits of a decimal) is in; `scratch` when it had to be read */
whole_register code_writer::whole_in(value_id id, whole_register scratch) {
    const location &at = layout.of(id);
    switch(at.where) {
        case location::WHOLE_REGISTER:   return register_of_whole(at);
        case location::DECIMAL_REGISTER: a.fmov(scratch, register_of_decimal(at)); return scratch;
        case location::CONSTANT:         load_constant(scratch, id); return scratch;
        default:                         a.ldr(scratch, memory_of(at)); return scratch;
    }
}

/** the register the decimal is in; `scratch` when it had to be read (a constant is read through x16) */
decimal_register code_writer::decimal_in(value_id id, decimal_register scratch) {
    const location &at = layout.of(id);
    switch(at.where) {
        case location::DECIMAL_REGISTER: return register_of_decimal(at);
        case location::WHOLE_REGISTER:   a.fmov(scratch, register_of_whole(at)); return scratch;
        case location::CONSTANT:         load_constant(x16, id); a.fmov(scratch, x16); return scratch;
        default:                         a.ldr(scratch, memory_of(at)); return scratch;
    }
}

whole_register code_writer::whole_result(value_id id, whole_register scratch) {
    const location &at = layout.of(id);
    return at.where == location::WHOLE_REGISTER ? register_of_whole(at) : scratch;
}

decimal_register code_writer::decimal_result(value_id id, decimal_register scratch) {
    const location &at = layout.of(id);
    return at.where == location::DECIMAL_REGISTER ? register_of_decimal(at) : scratch;
}

/** the result that was worked out in `in` goes where the value lives */
void code_writer::keep_whole_result(value_id id, whole_register in) {
    const location &at = layout.of(id);
    if(at.where == location::WHOLE_REGISTER || at.where == location::NOWHERE) return;
    if(at.where == location::DECIMAL_REGISTER) { a.fmov(register_of_decimal(at), in); return; }
    a.str(in, memory_of(at));
}

void code_writer::keep_decimal_result(value_id id, decimal_register in) {
    const location &at = layout.of(id);
    if(at.where == location::DECIMAL_REGISTER || at.where == location::NOWHERE) return;
    if(at.where == location::WHOLE_REGISTER) { a.fmov(register_of_whole(at), in); return; }
    a.str(in, memory_of(at));
}

/** v = from, wherever v lives */
void code_writer::set_whole(value_id id, whole_register from) {
    const whole_register own = whole_result(id, from);
    if(own.id() != from.id()) a.mov(own, from);
    keep_whole_result(id, from);
}

/**
 * to = from: 64 bits, whatever they are.
 *      register <- register        mov / fmov
 *      register <- memory          ldr                         and the other way round: str
 *      memory <- memory            through x16
 *      anything <- a constant      the number built in the register; into memory through x16 (0: the zero register)
 */
void code_writer::write_move(const location &to, const location &from, value_id constant_value) {
    const bool to_whole = to.where == location::WHOLE_REGISTER, to_decimal = to.where == location::DECIMAL_REGISTER;

    if(from.where == location::CONSTANT) {
        const operation &o = form.of(constant_value);
        const bool is_zero = o.kind == NULL_REFERENCE || o.kind == UNWRITTEN || (o.kind == WHOLE_CONSTANT && o.number == 0);
        if(to_whole) load_constant(register_of_whole(to), constant_value);
        else if(to_decimal) { load_constant(x16, constant_value); a.fmov(register_of_decimal(to), x16); }
        else if(is_zero) a.str(xzr, memory_of(to));
        else { load_constant(x16, constant_value); a.str(x16, memory_of(to)); }
        return;
    }

    if(from.where == location::WHOLE_REGISTER) {
        if(to_whole) a.mov(register_of_whole(to), register_of_whole(from));
        else if(to_decimal) a.fmov(register_of_decimal(to), register_of_whole(from));
        else a.str(register_of_whole(from), memory_of(to));
    } else if(from.where == location::DECIMAL_REGISTER) {
        if(to_whole) a.fmov(register_of_whole(to), register_of_decimal(from));
        else if(to_decimal) a.fmov(register_of_decimal(to), register_of_decimal(from));
        else a.str(register_of_decimal(from), memory_of(to));
    } else {
        if(to_whole) a.ldr(register_of_whole(to), memory_of(from));
        else if(to_decimal) a.ldr(register_of_decimal(to), memory_of(from));
        else { a.ldr(x16, memory_of(from)); a.str(x16, memory_of(to)); }
    }
}

/**
 * All of `moves` at once: every target ends up with what its source held BEFORE any of them. The order is
 * writer_plans' (in_order); a value that has to be set aside meanwhile goes to x11.
 */
void code_writer::write_moves(const std::vector<move> &moves) {
    in_order(moves, SET_ASIDE, [&](const location &to, const location &from, value_id constant_value) { write_move(to, from, constant_value); });
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
