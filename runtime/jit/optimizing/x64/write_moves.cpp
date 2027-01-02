//
// WHERE VALUES ARE, AND MOVING THEM (code_writer.h).
//
// An operation's writer never asks where a value lives. It says what it needs:
//
//      whole_in(v, rax)            the register v is in - or rax, after v was read into it
//      whole_operand(v, rdx)       v as the second operand of an instruction: its register, its place in memory,
//                                  or the number itself when v is a small constant
//      whole_result(v, rax)        the register to work v out in: its own, or rax when v lives in memory
//      keep_whole_result(v, r)     ... and then v is put where it lives (nothing to do when r is its own register)
//
// and the same four for decimals. The second argument is always the scratch register the writer lends.
//
// write_moves() is for many moves that happen AT ONCE - the values of the JOINs when a block is entered, the
// fiber's stack when the code falls back. One move's target may be another's source, so the order matters, and a
// ring of them (a and b change places) needs a third place.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

#include "../../../memory/vm_stack.h"

using namespace asmjit;

namespace optimizing {
namespace x64 {

// (in a ring of moves: "the value that was set aside" - it is in rdx)
static const location SET_ASIDE = { location::WHOLE_REGISTER, -1 };

static whole_register register_of_whole(const location &at) {
    return at.number < 0 ? rdx : WHOLE_REGISTER[at.number];
}

static decimal_register register_of_decimal(const location &at) {
    return x86::xmm(2 + at.number);
}

static uint64_t bits_of(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

/** the 8 bytes of memory a location names (not for a register or a constant) */
x86::Mem code_writer::memory_of(const location &at) {
    switch(at.where) {
        case location::MACHINE_FRAME:  return x86::qword_ptr(x86::rsp, lowered + 8 * at.number);
        case location::SLOT_NUMBER:    return x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, var)));
        case location::SLOT_REFERENCE: return x86::qword_ptr(FRAME, (int32_t) (sizeof(stack_item) * at.number + offsetof(stack_item, obj)));
        default:                       return x86::qword_ptr(VM_REGISTERS, 8 * at.number);      // VM_REGISTER
    }
}

/** is the value a constant an instruction can carry (32 bits, with its sign)? */
bool code_writer::fits_in_32_bits(value_id id) {
    const operation &o = form.of(id);
    if(layout.of(id).where != location::CONSTANT) return false;
    if(o.kind == NULL_REFERENCE || o.kind == UNWRITTEN) return true;        // (both are 0 to whoever asks)
    return o.kind == WHOLE_CONSTANT && o.number >= INT32_MIN && o.number <= INT32_MAX;
}

/** the constant as 64 bits (a decimal: its bits) */
uint64_t code_writer::bits_of_constant(value_id constant) {
    const operation &o = form.of(constant);
    return o.kind == DECIMAL_CONSTANT ? bits_of(o.decimal) : o.kind == NULL_REFERENCE ? 0 : (uint64_t) o.number;
}

/** into = the constant, as 64 bits */
void code_writer::load_constant(whole_register into, value_id constant) {
    const uint64_t bits = bits_of_constant(constant);
    if(bits == 0) a.xor_(into.r32(), into.r32());
    else a.mov(into, bits);
}

/**
 * into = the constant, in a decimal register: one read from memory behind the code, where its 64 bits are kept
 * (0.0 needs no memory). Through a whole-number register it would be two instructions, and the second one waits.
 */
void code_writer::load_decimal_constant(decimal_register into, value_id constant) {
    const uint64_t bits = bits_of_constant(constant);
    if(bits == 0) a.xorps(into, into);
    else a.movsd(into, place_of_kept(bits));
}

/** where these 64 bits stand behind the code (write_kept_constants) */
x86::Mem code_writer::place_of_kept(uint64_t bits) {
    for(const kept_constant &one : kept_constants) {
        if(one.bits == bits) return x86::qword_ptr(one.label);
    }
    kept_constants.push_back({ a.newLabel(), bits });
    return x86::qword_ptr(kept_constants.back().label);
}

/** behind everything that runs: the 64 bits of every constant load_decimal_constant read */
void code_writer::write_kept_constants() {
    if(kept_constants.empty()) return;
    a.align(AlignMode::kData, 8);
    for(const kept_constant &one : kept_constants) {
        a.bind(one.label);
        a.embedUInt64(one.bits);
    }
}

/** the register the whole number (or reference, or the bits of a decimal) is in; `scratch` when it had to be read */
whole_register code_writer::whole_in(value_id id, whole_register scratch) {
    const location &at = layout.of(id);
    switch(at.where) {
        case location::WHOLE_REGISTER:   return register_of_whole(at);
        case location::DECIMAL_REGISTER: a.movq(scratch, register_of_decimal(at)); return scratch;
        case location::CONSTANT:         load_constant(scratch, id); return scratch;
        default:                         a.mov(scratch, memory_of(at)); return scratch;
    }
}

/** the register the decimal is in; `scratch` when it had to be read */
decimal_register code_writer::decimal_in(value_id id, decimal_register scratch) {
    const location &at = layout.of(id);
    switch(at.where) {
        case location::DECIMAL_REGISTER: return register_of_decimal(at);
        case location::WHOLE_REGISTER:   a.movq(scratch, register_of_whole(at)); return scratch;
        case location::CONSTANT:         load_decimal_constant(scratch, id); return scratch;
        default:                         a.movsd(scratch, memory_of(at)); return scratch;
    }
}

/** the whole number as an instruction's second operand: a register, memory, or the number itself */
Operand code_writer::whole_operand(value_id id, whole_register scratch) {
    const location &at = layout.of(id);
    if(at.where == location::CONSTANT && fits_in_32_bits(id)) return Imm(form.of(id).kind == NULL_REFERENCE ? 0 : form.of(id).number);
    if(at.where == location::WHOLE_REGISTER || at.where == location::DECIMAL_REGISTER || at.where == location::CONSTANT)
        return whole_in(id, scratch);
    return memory_of(at);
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
    a.mov(memory_of(at), in);
}

void code_writer::keep_decimal_result(value_id id, decimal_register in) {
    const location &at = layout.of(id);
    if(at.where == location::DECIMAL_REGISTER || at.where == location::NOWHERE) return;
    a.movsd(memory_of(at), in);
}

/**
 * to = from: 64 bits, whatever they are.
 *      register <- register        mov / movaps / movq
 *      register <- memory          mov / movsd                     and the other way round
 *      memory <- memory            through rax
 *      anything <- a constant      the number in the instruction, or through rax when it is too long for one;
 *                                  a decimal register reads it from behind the code (load_decimal_constant)
 */
void code_writer::write_move(const location &to, const location &from, value_id constant) {
    const bool to_whole = to.where == location::WHOLE_REGISTER, to_decimal = to.where == location::DECIMAL_REGISTER;

    if(from.where == location::CONSTANT) {
        if(to_whole) load_constant(register_of_whole(to), constant);
        else if(to_decimal) load_decimal_constant(register_of_decimal(to), constant);
        else if(fits_in_32_bits(constant)) a.mov(memory_of(to), Imm(form.of(constant).kind == NULL_REFERENCE ? 0 : form.of(constant).number));
        else { load_constant(rax, constant); a.mov(memory_of(to), rax); }
        return;
    }

    if(from.where == location::WHOLE_REGISTER) {
        if(to_whole) a.mov(register_of_whole(to), register_of_whole(from));
        else if(to_decimal) a.movq(register_of_decimal(to), register_of_whole(from));
        else a.mov(memory_of(to), register_of_whole(from));
    } else if(from.where == location::DECIMAL_REGISTER) {
        if(to_whole) a.movq(register_of_whole(to), register_of_decimal(from));
        else if(to_decimal) a.movaps(register_of_decimal(to), register_of_decimal(from));
        else a.movsd(memory_of(to), register_of_decimal(from));
    } else {
        if(to_whole) a.mov(register_of_whole(to), memory_of(from));
        else if(to_decimal) a.movsd(register_of_decimal(to), memory_of(from));
        else { a.mov(rax, memory_of(from)); a.mov(memory_of(to), rax); }
    }
}

/**
 * All of `moves` at once: every target ends up with what its source held BEFORE any of them. The order is
 * writer_plans' (in_order); a value that has to be set aside meanwhile goes to rdx.
 */
void code_writer::write_moves(const std::vector<move> &moves) {
    in_order(moves, SET_ASIDE, [&](const location &to, const location &from, value_id constant) { write_move(to, from, constant); });
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
