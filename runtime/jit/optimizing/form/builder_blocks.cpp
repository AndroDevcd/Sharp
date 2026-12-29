//
// WHERE THE BLOCKS ARE (form_builder.h). A block starts at a function's first instruction, at every instruction a
// jump leads to, and behind every instruction that jumps or ends the function. This file finds them from the
// bytecode alone, and from each which others the bytecode's jumps can lead to - before a single operation is made.
//
// WHICH CALLEES ARE BUILT IN is decided here too, because it changes where blocks are: a call whose callee is built
// in ends its block and leads into the callee's first block, and the callee's returns lead to the block behind the
// call. A callee is built in (callee_to_build_in) when
//      it is known         a CALL names it; a virtual call has met exactly one class so far (build_calls.cpp)
//      it is small         MOST_WORDS_BUILT_IN of bytecode, MOST_WORDS_IN_ALL for all callees of one form together
//      it can be left      the first compiler has compiled it, and the caller: code built in here may have to fall
//                          back in the middle of the callee, into the first compiler's code of both
//      it is not already being built in further out (a function that calls itself), nor MOST_CALLERS_DEEP down
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../hot_functions.h"
#include "../../../virtual_machine.h"
#include <algorithm>

namespace optimizing {

static const int MOST_WORDS_BUILT_IN = 60;
static const int MOST_WORDS_IN_ALL = 320;
static const int MOST_CALLERS_DEEP = 3;

/** the two-word jumps of the slot forms: the target is the second word */
bool form_builder::is_jump_with_second_word(int op) {
    return (op >= Opcode::JLT_S && op <= Opcode::DJNE_S) || op == Opcode::JNZ_S || op == Opcode::JZ_S
           || op == Opcode::JNULL_S || (op >= Opcode::JLT_K && op <= Opcode::DJNE_K);
}

/** an instruction the one behind it does not simply follow */
bool form_builder::ends_block(int op) {
    return op == Opcode::JMP || op == Opcode::JE || op == Opcode::JNE || is_jump_with_second_word(op)
           || op == Opcode::JTAB_S || op == Opcode::RET || op == Opcode::THROW || op == Opcode::HLT;
}

/** a function with a jump through a register, or one of the old relative jumps, is never taken into a form */
bool form_builder::has_only_jumps_we_take(const sharp_function *of) {
    for(Int at = 0; at < (Int) of->bytecodeSize; at += instruction_length(GET_OP(of->bytecode[at]))) {
        const int o = GET_OP(of->bytecode[at]);
        if(o == Opcode::BRH || o == Opcode::IFE || o == Opcode::IFNE
           || o == Opcode::SKIP || o == Opcode::SKPE || o == Opcode::SKNE) return false;
    }
    return true;
}

/**
 * Does the function hold an instruction no family builds (form_builder.cpp, build_instruction)? Such a function is
 * not BUILT INTO a caller: the caller's optimized code would fall back at that instruction, inside the callee, and
 * be out of optimized code for the rest of its own call. Called, the same function costs the caller nothing - its
 * own code falls back, or is the first compiler's.
 * (THROW is not one of them: a throw is where a function gives up, and falling back there loses nothing. A small
 *  function that checks and throws is exactly what should be built in.)
 */
bool form_builder::has_an_instruction_nobody_builds(const sharp_function *of) {
    for(Int at = 0; at < (Int) of->bytecodeSize; at += instruction_length(GET_OP(of->bytecode[at]))) {
        const int o = GET_OP(of->bytecode[at]);
        if(o == Opcode::INT || o == Opcode::CALLD || o == Opcode::VTAB_S
           || o == Opcode::LOCK || o == Opcode::ULOCK || o == Opcode::HLT) return true;
    }
    return false;
}

/** the callee of the calling instruction at at_pc of function `caller` of the form, when it is to be built in; else null */
const sharp_function *form_builder::callee_to_build_in(int caller, Int at_pc, Int &guarded_class) {
    // (the debug VM's SHARP_OPTIMIZE_INLINE=0: no callee is built in - to compare, and to find a fault)
    static const char *setting = DEBUG_VM_SETTING("SHARP_OPTIMIZE_INLINE");
    if(setting != nullptr && setting[0] == '0') return nullptr;

    const sharp_function *calls = form.functions[(size_t) caller].function;
    const opcode_instr first = calls->bytecode[at_pc];
    const sharp_function *callee = nullptr;
    guarded_class = -1;

    if(GET_OP(first) == Opcode::CALL) {
        const Int address = GET_Da(first);
        if(address <= 0 || address >= (Int) vm.mf.methods) return nullptr;
        callee = vm.methods + address;
    } else {
        Int class_address = 0, function_address = 0;
        const opcode_instr second = calls->bytecode[at_pc + 1];
        if(GET_Ca(second) != 0 || !only_class_met(calls, at_pc, class_address, function_address)) return nullptr;
        callee = vm.methods + function_address;
        if(callee->fpOffset != GET_Cb(second)) return nullptr;
        guarded_class = class_address;
    }

    if(!can_be_called(callee) || callee->bytecodeSize > MOST_WORDS_BUILT_IN) return nullptr;
    if(words_built_in + (int) callee->bytecodeSize > MOST_WORDS_IN_ALL || form.depth_of(caller) + 1 > MOST_CALLERS_DEEP) return nullptr;
    for(int at = caller; at >= 0; at = form.functions[(size_t) at].caller) {
        if(form.functions[(size_t) at].function == callee) return nullptr;
    }
    // the first compiler's code of both, to fall back into: the callee's, and the place in the caller's it returns to
    if(!callee->isHighFrequency || callee->jfunc == nullptr || callee->jfunc->fallBackEntry == nullptr) return nullptr;
    if(calls->jfunc == nullptr || calls->jfunc->afterCallTable == nullptr || calls->jfunc->afterCallTable[at_pc] == nullptr) return nullptr;
    return has_only_jumps_we_take(callee) && !has_an_instruction_nobody_builds(callee) ? callee : nullptr;
}

/**
 * Marks every instruction of function `which` of the form that a block starts at, and takes the callees that are
 * built in into the form (each is looked through the same way, at once). false (refused_because): a jump this
 * compiler never takes, or one that leads outside the function or into the middle of an instruction.
 */
bool form_builder::find_block_starts(int which) {
    const sharp_function *of = form.functions[(size_t) which].function;
    const opcode_instr *words = of->bytecode;
    const Int length = (Int) of->bytecodeSize;

    std::vector<bool> starts_block((size_t) length + 1, false), starts_instruction((size_t) length + 1, false);
    std::vector<int> built_in((size_t) length + 1, -1);
    std::vector<Int> targets;
    starts_block[0] = true;

    for(Int at = 0; at < length; at += instruction_length(GET_OP(words[at]))) {
        const int o = GET_OP(words[at]);
        const Int next = at + instruction_length(o);
        starts_instruction[(size_t) at] = true;

        if(o == Opcode::BRH || o == Opcode::IFE || o == Opcode::IFNE
           || o == Opcode::SKIP || o == Opcode::SKPE || o == Opcode::SKNE) {
            refused_because = "a jump through a register, or one of the old relative jumps";
            return false;
        }
        if(o == Opcode::JMP || o == Opcode::JE || o == Opcode::JNE) targets.push_back(GET_Da(words[at]));
        if(is_jump_with_second_word(o)) targets.push_back((int32_t) words[at + 1]);
        if(ends_block(o) && next < length) starts_block[(size_t) next] = true;

        if((o == Opcode::CALL || o == Opcode::INVOKE_DELEGATE) && next < length) {
            Int guarded_class = -1;
            const sharp_function *callee = callee_to_build_in(which, at, guarded_class);
            if(callee == nullptr) continue;

            built_function built_in_function;
            built_in_function.function = callee;
            built_in_function.caller = which;
            built_in_function.call_words = instruction_length(o);
            form.functions.push_back(built_in_function);
            blocks_of.emplace_back();
            blocks_of.back().call_pc = at;
            blocks_of.back().guarded_class = guarded_class;
            words_built_in += (int) callee->bytecodeSize;
            built_in[(size_t) at] = (int) form.functions.size() - 1;
            starts_block[(size_t) next] = true;         // the block behind the call: where the callee's returns lead
            if(!find_block_starts(built_in[(size_t) at])) return false;
        }
    }

    for(Int target : targets) {
        if(target < 0 || target >= length || !starts_instruction[(size_t) target]) {
            refused_because = "a jump that leads outside the function";
            return false;
        }
        starts_block[(size_t) target] = true;
    }
    blocks_of[(size_t) which].starts_block = starts_block;
    blocks_of[(size_t) which].built_in_at = built_in;
    return true;
}

/** the blocks of function `which` of the form: one for every instruction a block starts at */
void form_builder::make_blocks_of(int which) {
    function_blocks &its = blocks_of[(size_t) which];
    its.block_at.assign(its.starts_block.size(), -1);
    for(size_t at = 0; at + 1 < its.starts_block.size(); at++) {
        if(!its.starts_block[at]) continue;
        its.block_at[at] = (block_id) form.blocks.size();
        form.blocks.emplace_back();
        form.blocks.back().first_pc = (Int) at;
        function_of_block.push_back(which);
    }
}

/**
 * Where the bytecode can lead from block `from`: what its last instruction says.
 *      JMP t                       t
 *      JE t, a slot jump           t, and the instruction behind it
 *      JTAB_S; n jumps             each of the n jumps, and the instruction behind the last
 *      a call that is built in     the callee's first block
 *      RET in a built-in callee    the caller's block behind the call
 *      RET, THROW, HLT             nowhere
 *      anything else               the block behind it (the block ended because another starts)
 */
void form_builder::find_ways(block_id from) {
    const int which = function_of_block[(size_t) from];
    const function_blocks &its = blocks_of[(size_t) which];
    const sharp_function *of = form.functions[(size_t) which].function;
    const opcode_instr *words = of->bytecode;
    const Int length = (Int) of->bytecodeSize;

    Int at = form.blocks[(size_t) from].first_pc;
    int o = GET_OP(words[at]);
    Int next = at + instruction_length(o);
    while(!ends_block(o) && its.built_in_at[(size_t) at] < 0 && next < length && its.block_at[(size_t) next] < 0) {
        at = next;
        o = GET_OP(words[at]);
        next = at + instruction_length(o);
    }

    std::vector<block_id> &ways = may_go_to[(size_t) from];
    auto add = [&](Int target) { if(target < length) ways.push_back(its.block_at[(size_t) target]); };

    if(its.built_in_at[(size_t) at] >= 0) ways.push_back(blocks_of[(size_t) its.built_in_at[(size_t) at]].block_at[0]);
    else if(o == Opcode::JMP) add(GET_Da(words[at]));
    else if(o == Opcode::JE || o == Opcode::JNE) { add(GET_Da(words[at])); add(next); }
    else if(is_jump_with_second_word(o)) { add((int32_t) words[at + 1]); add(next); }
    else if(o == Opcode::JTAB_S) {
        const Int entries = (uint32_t) words[at + 2];
        for(Int i = 0; i <= entries; i++) add(at + 3 + i);
    }
    else if(o == Opcode::RET) { if(which != 0 && GET_Da(words[at]) == 0) ways.push_back(its.continues_at); }
    else if(!ends_block(o)) add(next);
}

/**
 * The order the blocks are built in: a block after every block that leads to it, except along the jump back of a
 * loop ("reverse postorder" from the entry). A block nothing leads to is not in it. Counts the ways into each.
 */
void form_builder::order_blocks() {
    const size_t blocks = form.blocks.size();
    std::vector<int> next_way(blocks, 0);
    std::vector<bool> seen(blocks, false);
    std::vector<block_id> path = { 0 };
    seen[0] = true;

    while(!path.empty()) {
        const block_id at = path.back();
        const std::vector<block_id> &ways = may_go_to[(size_t) at];
        if(next_way[(size_t) at] < (int) ways.size()) {
            const block_id to = ways[(size_t) next_way[(size_t) at]++];
            ways_in[(size_t) to]++;
            if(!seen[(size_t) to]) { seen[(size_t) to] = true; path.push_back(to); }
        } else {
            order.push_back(at);
            path.pop_back();
        }
    }
    std::reverse(order.begin(), order.end());
}

bool form_builder::find_blocks() {
    built_function itself;
    itself.function = function;
    form.functions.push_back(itself);
    blocks_of.emplace_back();
    if(!find_block_starts(0)) return false;

    // block 0 is the entry: it holds what the function is entered with, and leads to the first instruction
    // (which may be the top of a loop, with ways in of its own)
    form.blocks.emplace_back();
    function_of_block.push_back(0);
    for(size_t which = 0; which < form.functions.size(); which++) make_blocks_of((int) which);
    for(size_t which = 1; which < form.functions.size(); which++) {
        const built_function &built_in = form.functions[which];
        blocks_of[which].continues_at = blocks_of[(size_t) built_in.caller].block_at[(size_t) (blocks_of[which].call_pc + built_in.call_words)];
    }

    const size_t blocks = form.blocks.size();
    may_go_to.assign(blocks, {});
    ways_in.assign(blocks, 0);
    ways_in_done.assign(blocks, 0);
    may_go_to[0].push_back(blocks_of[0].block_at[0]);
    for(block_id b = 1; b < (block_id) blocks; b++) find_ways(b);
    order_blocks();
    return true;
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
