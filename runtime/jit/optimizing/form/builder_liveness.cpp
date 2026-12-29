//
// WHAT A FRAME STATE NEED NOT SAY (form_builder.h).
//
// A frame state is first written with every frame slot and every VM register in it. Most of that is never looked at
// again: a temporary that was used up, a register the next instruction overwrites. A value that is only named by
// frame states has to be kept somewhere for as long as they can be used - a processor register, mostly - so the
// states are cut down to what the bytecode can still READ from that instruction on:
//
//      a variable is LIVE at an instruction    when some way on from there reads it before writing it
//
// While the form was built, read() and write() noted for every instruction which variables it reads and writes
// (instruction_uses). From those, block by block and backward:
//
//      live before an instruction = (live after it, without what it writes) and what it reads
//      live at the end of a block = what is live at the start of any block it leads to
//
// round and round until nothing changes (a loop feeds itself). An instruction that falls back keeps everything live:
// the first compiler's code carries on there, and it may read anything. A return keeps the function's result
// (frame slot 0) and the VM registers the function writes: the caller reads those. So does a call, for the callee.
//
// A frame state then names only the live variables; where it says NO_ID, nothing is written when the code falls back.
// (For a reference that is safe: the slot keeps what it held, which is still a real object or null.)
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include <algorithm>

namespace optimizing {

void form_builder::note_read(variable v) {
    if(using_now != nullptr) using_now->reads.push_back(v);
}

void form_builder::note_write(variable v) {
    if(using_now != nullptr) using_now->writes.push_back(v);
    // (a call's "every VM register is new now" is not the function writing one: build_calls.cpp)
    if(v < REGISTERS && !a_call_is_writing) register_is_written[(size_t) v] = true;
}

/** the instructions use the object pointer through these two */
void form_builder::point_at(const place &to) {
    pointer = to;
    if(using_now != nullptr) using_now->writes_pointer = true;
}

/** (a place names its slot as the outermost function's: form.h) */
void form_builder::point_at_slot(int n) {
    place to;
    to.where = place::IN_SLOT;
    to.number = first_slot + n;
    point_at(to);
}

void form_builder::note_pointer_read() {
    if(using_now != nullptr) using_now->reads_pointer = true;
}

namespace {

/** a set of variables: one bit each, and the last bit for the object pointer */
struct variable_set {
    std::vector<bool> has;

    explicit variable_set(size_t size, bool all = false) : has(size, all) {}

    bool add_all(const variable_set &other) {
        bool changed = false;
        for(size_t i = 0; i < has.size(); i++) {
            if(other.has[i] && !has[i]) { has[i] = true; changed = true; }
        }
        return changed;
    }
};

} // namespace

/**
 * Live before the instruction, from what is live after it (see the top of this file).
 * `written_registers`: the VM registers some instruction of the function writes. A return keeps those: the caller
 * finds every VM register as this function left it. One the function never writes is in the fiber's register array
 * all along, as it was found or as the last call left it, and needs nobody to keep it.
 * `slots_in_use`: how many frame slots the stack holds at the instruction (the outermost function's count). An
 * instruction that falls back keeps those live and no slot above them: nothing reads a slot above the stack's top
 * before writing it. (Without this, a fall back anywhere kept the never-written slots of a callee that was built in
 * live all the way up to the function's entry.)
 */
static void step_back(variable_set &live, const form_builder::instruction_uses &uses, const std::vector<bool> &written_registers,
                      size_t slots_in_use) {
    const size_t pointer_bit = live.has.size() - 1;
    if(uses.falls_back) {
        // (the variables: the VM registers, then a number and a reference for every slot - form_builder.h)
        const size_t first_unused = written_registers.size() + 2 * slots_in_use;
        for(size_t v = 0; v < pointer_bit; v++) live.has[v] = v < first_unused;
        live.has[pointer_bit] = true;
        return;
    }
    if(uses.returns) live.has.assign(live.has.size(), false);
    for(int v : uses.writes) live.has[(size_t) v] = false;
    if(uses.writes_pointer) live.has[pointer_bit] = false;
    if(uses.returns || uses.calls) {            // (the callee finds the VM registers as we left them, too)
        for(size_t n = 0; n < written_registers.size(); n++) if(written_registers[n]) live.has[n] = true;
    }
    for(int v : uses.reads) live.has[(size_t) v] = true;
    if(uses.reads_pointer) live.has[pointer_bit] = true;
}

/**
 * THE FIRST COMPILER'S CODE READS MORE THAN THE BYTECODE DOES. Entered at an instruction, it loads back what it
 * remembers at that place about a few frame slots - the object of one, the number of another - and stops the program
 * when what it finds is not what it remembered (jit/x64/register_tracking.cpp, the rebuild stubs). It may remember a
 * slot the bytecode never reads again. So a frame state keeps those slots too, whatever the bytecode says: the first
 * compiler's record of the function names them for every instruction (jit_compiled_function::entrySlots).
 * `live`: the variables live before the state's instruction, one bit each (the last bit is the object pointer's) -
 * the kept ones are added.
 */
void form_builder::keep_what_the_first_compiler_reads(const frame_state &state, std::vector<bool> &live) {
    const built_function &in = form.functions[(size_t) state.of_function];
    const jit_compiled_function *first_compilers = in.function->jfunc;
    if(first_compilers == nullptr || first_compilers->entrySlots == nullptr) return;

    const int32_t *slots = first_compilers->entrySlots + 4 * state.pc;      // three objects, then one number
    for(int i = 0; i < 4; i++) {
        if(slots[i] < 0) continue;
        const variable kept = i == 3 ? number_of_slot(in.first_slot + slots[i]) : reference_of_slot(in.first_slot + slots[i]);
        if((size_t) kept + 1 < live.size()) live[(size_t) kept] = true;
    }
}

/** how many frame slots the stack holds at an instruction: its frame state says (all of them, when it has none) */
static size_t slots_in_use_at(const function_form &form, const form_builder::instruction_uses &uses) {
    if(uses.state < 0) return (size_t) 1 << 20;
    return form.states[(size_t) uses.state].numbers.size();
}

/**
 * AN EXCEPTION HANDLER READS WHAT NO WAY ON FROM THE INSTRUCTION READS. `catch` and `finally` are entered from
 * anywhere inside their `try` - by the instruction the first compiler's code carries on at when it throws, or by a
 * call that comes back with an exception - and the liveness above follows the jumps of the bytecode only: a variable
 * that nothing but a handler reads looked dead, its state said NO_ID, and the handler found in the slot whatever
 * an earlier use had left there. So a state of a function with handlers is not cut down at all - nor one of a callee
 * built into such a function, on any level: an exception the callee lets through arrives in that handler.
 * (The first compiler is as careful with these functions: jit/x64/register_tracking.cpp.)
 */
static bool a_handler_may_read(const function_form &form, const frame_state &state) {
    for(int at = state.of_function; at >= 0; at = form.functions[(size_t) at].caller) {
        if(form.functions[(size_t) at].function->tryCatchTable.size > 0) return true;
    }
    return false;
}

void form_builder::drop_dead_values_from_states() {
    // how many variables there are: the highest one any instruction or state names, and one more bit for the pointer
    size_t variables = (size_t) REGISTERS;
    for(const frame_state &state : form.states) variables = std::max(variables, (size_t) reference_of_slot((int) state.numbers.size()) + 1);
    for(const std::vector<instruction_uses> &list : instructions_of) {
        for(const instruction_uses &uses : list) {
            for(variable v : uses.reads) variables = std::max(variables, (size_t) v + 1);
            for(variable v : uses.writes) variables = std::max(variables, (size_t) v + 1);
        }
    }
    const size_t bits = variables + 1;

    // ---- live at the start of each block, round and round
    const size_t blocks = form.blocks.size();
    std::vector<variable_set> live_at_start(blocks, variable_set(bits));
    for(bool changed = true; changed;) {
        changed = false;
        for(size_t b = blocks; b-- > 0;) {
            if(!form.blocks[b].reached) continue;
            variable_set live(bits);
            for(block_id to : form.blocks[b].goes_to) live.add_all(live_at_start[(size_t) to]);
            for(size_t i = instructions_of[b].size(); i-- > 0;) {
                const instruction_uses &uses = instructions_of[b][i];
                step_back(live, uses, register_is_written, slots_in_use_at(form, uses));
            }
            if(live_at_start[b].add_all(live)) changed = true;
        }
    }

    // ---- once more through every block, cutting each instruction's frame state down to what is live before it
    for(size_t b = 0; b < blocks; b++) {
        if(!form.blocks[b].reached) continue;
        variable_set live(bits);
        for(block_id to : form.blocks[b].goes_to) live.add_all(live_at_start[(size_t) to]);
        for(size_t i = instructions_of[b].size(); i-- > 0;) {
            const instruction_uses &uses = instructions_of[b][i];
            step_back(live, uses, register_is_written, slots_in_use_at(form, uses));
            if(uses.state < 0) continue;

            frame_state &state = form.states[(size_t) uses.state];
            keep_what_the_first_compiler_reads(state, live.has);
            if(a_handler_may_read(form, state)) {
                // (every slot the stack holds, every VM register, the object pointer - as for a fall back, step_back)
                const size_t first_unused = (size_t) REGISTERS + 2 * state.numbers.size();
                for(size_t v = 0; v + 1 < bits; v++) if(v < first_unused) live.has[v] = true;
                live.has[bits - 1] = true;
            }
            for(size_t slot = 0; slot < state.numbers.size(); slot++) {
                if(!live.has[(size_t) number_of_slot((int) slot)]) state.numbers[slot] = NO_ID;
                if(!live.has[(size_t) reference_of_slot((int) slot)]) state.references[slot] = NO_ID;
            }
            // (a VM register no instruction of the function writes is right in the register array all along - as it
            //  was found, or as the last call left it: no state has to say what it holds)
            for(size_t n = 0; n < state.registers.size(); n++) {
                if(!live.has[n] || !register_is_written[n]) state.registers[n] = NO_ID;
            }
            if(!live.has[bits - 1]) state.pointer = place();
        }
    }
}

/**
 * A frame slot above the ones the function was entered with holds whatever an earlier call left there, until the
 * function writes it. Bytecode may still "read" such a half - a call takes both halves of every argument slot, and
 * only one was pushed. The form has a value for that (ENTRY_... of the slot), but there is nothing to keep: a state
 * that names it for its own slot says "leave the slot as it is", which is what NO_ID says.
 */
void form_builder::forget_what_was_never_written() {
    const int entered_top = top_at_start[0];
    for(frame_state &state : form.states) {
        // (the half of a slot a push left alone: form.h, UNWRITTEN)
        for(value_id &number : state.numbers) if(number != NO_ID && form.of(number).kind == UNWRITTEN) number = NO_ID;
        for(value_id &reference : state.references) if(reference != NO_ID && form.of(reference).kind == UNWRITTEN) reference = NO_ID;

        for(size_t slot = (size_t) entered_top + 1; slot < state.numbers.size(); slot++) {
            const value_id number = state.numbers[slot], reference = state.references[slot];
            if(number != NO_ID && form.of(number).kind == ENTRY_NUMBER && form.of(number).number == (int64_t) slot)
                state.numbers[slot] = NO_ID;
            if(reference != NO_ID && form.of(reference).kind == ENTRY_REFERENCE && form.of(reference).number == (int64_t) slot)
                state.references[slot] = NO_ID;
        }
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
