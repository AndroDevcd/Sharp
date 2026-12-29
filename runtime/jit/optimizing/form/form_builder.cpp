//
// See form_builder.h. This file: build() - the blocks in order, each instruction handed to its family - and how an
// operation is made.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

namespace optimizing {

form_builder::form_builder(sharp_function *function)
    : function(function), code(function->bytecode), count((Int) function->bytecodeSize) {
    form.function = function;
}

/** from here on the instructions being built are those of function `which` of the form (form_builder.h) */
void form_builder::work_on_function(int which) {
    const built_function &it = form.functions[(size_t) which];
    at_function = which;
    function = const_cast<sharp_function*>(it.function);
    code = function->bytecode;
    count = (Int) function->bytecodeSize;
    first_slot = it.first_slot;
}

bool form_builder::build() {
    if(!find_blocks()) return false;

    const size_t blocks = form.blocks.size();
    held.assign(blocks, {});
    sealed.assign(blocks, false);
    waiting.assign(blocks, {});
    top_at_start.assign(blocks, -1);
    pointer_at_start.assign(blocks, place());
    instructions_of.assign(blocks, {});

    // the entry: sp stands on the function's last frame slot (prepare_method: fp = sp - fpOffset, sp += frameStackOffset)
    top_at_start[0] = (int) (function->fpOffset + function->frameStackOffset);
    form.blocks[0].reached = true;
    seal(0);

    for(block_id which : order) {
        if(!build_block(which)) return false;
        finish(which);
    }
    if(!refused_because.empty()) return false;

    drop_dead_values_from_states();
    settle_stand_ins();
    forget_what_was_never_written();
    return true;
}

/**
 * One block: its instructions from first_pc to the one that ends it, or to where the next block starts.
 * A block no finished block leads to is left empty. false: the function is refused.
 */
bool form_builder::build_block(block_id which) {
    block &b = form.blocks[(size_t) which];
    if(!b.reached) return true;

    now = which;
    work_on_function(function_of_block[(size_t) which]);
    top = top_at_start[(size_t) which];
    // (a block built before all its ways in - the top of a loop - cannot know where the pointer is left by the others)
    pointer = sealed[(size_t) which] ? pointer_at_start[(size_t) which] : place();
    ended = false;
    next_element_is_proven = false;
    safe_point_wanted = false;

    if(which == 0) {                            // the entry holds no instruction: on to the first
        make(JUMP, NO_VALUE);
        connect(block_at(0));
        ended = true;
        return true;
    }

    for(pc = form.blocks[(size_t) which].first_pc; !ended; pc += instruction_length(op)) {
        if(pc >= count) { refused_because = "the function runs off its end"; return false; }
        const bool next_block_starts = pc != form.blocks[(size_t) which].first_pc && block_at(pc) >= 0;
        state_of_instruction = -1;
        wrote = false;
        instructions_of[(size_t) which].emplace_back();
        using_now = &instructions_of[(size_t) which].back();
        if(safe_point_wanted) {                 // (a call came back: build_calls.cpp)
            safe_point_wanted = false;
            safe_point();
        }
        if(next_block_starts) {
            using_now->state = state_of_instruction;
            make(JUMP, NO_VALUE);               // this block runs on into the next
            connect(block_at(pc));
            ended = true;
            break;
        }

        word = code[pc];
        op = GET_OP(word);
        reached_count++;

        const built result = build_instruction();
        if(result == REFUSED || !refused_because.empty()) return false;
        if(result == NOT_BUILT) {
            if(first_unbuilt_op < 0) first_unbuilt_op = op;
            using_now->falls_back = true;
            fall_back();
        } else built_count++;
        using_now->state = state_of_instruction;
    }
    using_now = nullptr;
    return true;
}

/**
 * The block being built leads to `to` (the last operation of the block says how). `top_there`: where the stack
 * stands when `to` is entered, counted in the function `to` belongs to (the same as here, but into and out of a
 * callee that was built in).
 */
void form_builder::connect(block_id to, int top_there) {
    form.blocks[(size_t) now].goes_to.push_back(to);
    block &target = form.blocks[(size_t) to];
    target.comes_from.push_back(now);
    target.reached = true;

    if(top_at_start[(size_t) to] < 0) {
        top_at_start[(size_t) to] = top_there;
        pointer_at_start[(size_t) to] = pointer;
    } else {
        if(top_at_start[(size_t) to] != top_there)
            refused_because = "the stack stands at two heights where two ways meet";
        if(!(pointer_at_start[(size_t) to] == pointer)) pointer_at_start[(size_t) to] = place();
    }
}

/** block `which` is done (built, or found unreachable): one way into each block it may lead to is finished */
void form_builder::finish(block_id which) {
    for(block_id to : may_go_to[(size_t) which]) {
        if(++ways_in_done[(size_t) to] == ways_in[(size_t) to]) seal(to);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// making operations
// ---------------------------------------------------------------------------------------------------------------------

static bool ends_a_block(operation_kind kind) {
    return kind == JUMP || kind == BRANCH || kind == SWITCH || kind == RETURN || kind == FALL_BACK;
}

/** a new operation at the end of the block being built */
value_id form_builder::make(operation_kind kind, value_kind gives, value_id a, value_id b, value_id c) {
    const value_id id = make_in(now, false, kind, gives);
    operation &made = form.of(id);
    made.inputs[0] = a == NO_ID ? NO_ID : real(a);
    made.inputs[1] = b == NO_ID ? NO_ID : real(b);
    made.inputs[2] = c == NO_ID ? NO_ID : real(c);
    return id;
}

/**
 * A new operation in block `in`: at its top (a JOIN, what the function is entered with), or at its end - before
 * the operation that ends the block, when it has one already.
 */
value_id form_builder::make_in(block_id in, bool at_top, operation_kind kind, value_kind gives) {
    const value_id id = (value_id) form.operations.size();
    form.operations.emplace_back();
    operation &made = form.operations.back();
    made.kind = kind;
    made.gives = gives;
    made.pc = pc;
    made.block = in;

    std::vector<value_id> &list = form.blocks[(size_t) in].operations;
    if(at_top) list.insert(list.begin(), id);
    else if(!list.empty() && ends_a_block(form.of(list.back()).kind)) list.insert(list.end() - 1, id);
    else list.push_back(id);
    return id;
}

value_id form_builder::whole_constant(int64_t number) {
    const value_id id = make(WHOLE_CONSTANT, WHOLE);
    form.of(id).number = number;
    return id;
}

value_id form_builder::decimal_constant(double decimal) {
    const value_id id = make(DECIMAL_CONSTANT, DECIMAL);
    form.of(id).decimal = decimal;
    return id;
}

value_id form_builder::as_whole(value_id value) {
    const operation &o = form.of(value);
    if(o.gives != DECIMAL) return value;
    if(o.kind == BITS_AS_DECIMAL) return o.inputs[0];       // (there and back: the whole number it was)
    return make(BITS_AS_WHOLE, WHOLE, value);
}

value_id form_builder::as_decimal(value_id value) {
    const operation &o = form.of(value);
    if(o.gives == DECIMAL) return value;
    if(o.kind == BITS_AS_WHOLE) return o.inputs[0];
    return make(BITS_AS_DECIMAL, DECIMAL, value);
}

// ---------------------------------------------------------------------------------------------------------------------
// one instruction
// ---------------------------------------------------------------------------------------------------------------------

form_builder::built form_builder::refuse(const std::string &why) {
    refused_because = why;
    return REFUSED;
}

/** the instruction at pc (word, op) to the family that builds it. NOT_BUILT: nobody does yet. */
form_builder::built form_builder::build_instruction() {
    // (a NOP that says "the element instruction behind me needs no check": opcode.h, PROVEN_ELEMENT)
    element_is_proven = next_element_is_proven;
    next_element_is_proven = false;

    // a call whose callee was built into the form (builder_blocks.cpp decided): no call is made
    if(built_in_at(pc) >= 0) return enter_built_in_callee(built_in_at(pc), instruction_length(op));

    switch(op) {
        case Opcode::NOP:
            next_element_is_proven = (word >> 8u) == Opcode::PROVEN_ELEMENT;
            return BUILT;

        case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S:
        case Opcode::OR_S: case Opcode::XOR_S: case Opcode::SHL_S: case Opcode::SHR_S:
            return build_slot_arithmetic();
        case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S: case Opcode::IAND_S: case Opcode::IOR_S:
        case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S: case Opcode::IDIV_S: case Opcode::IMOD_S:
            return build_slot_arithmetic_with_constant();
        case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S:
        case Opcode::I2D_S: case Opcode::D2I_S: case Opcode::DMATH_S:
            return build_slot_decimals();
        case Opcode::NOT_S: case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
        case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S:
            return build_slot_copies();

        case Opcode::JMP: case Opcode::JE: case Opcode::JNE:
            return build_jump();
        case Opcode::JTAB_S:
            return build_when_table();
        case Opcode::STREQ: case Opcode::STRHASH:
            return build_texts();
        case Opcode::RET: case Opcode::RETURNVAL_S: case Opcode::RETURNOBJ_S:
            return build_return();

        case Opcode::CALL:
            return build_call();
        case Opcode::INVOKE_DELEGATE:
            return build_virtual_call();
        case Opcode::CAST: case Opcode::IS: case Opcode::VARCAST:
            return build_pointer_types();
        case Opcode::NEWCLASS: case Opcode::NEWARRAY: case Opcode::NEWOBJARRAY: case Opcode::NEWCLASSARRAY:
        case Opcode::NEWSTRING:
            return build_allocation();

        case Opcode::GETF_S: case Opcode::PUTF_S: case Opcode::GETOBJ_S: case Opcode::PUTOBJ_S:
            return build_slot_fields();
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
        case Opcode::AGETOBJ_S:
            return build_slot_elements();
        case Opcode::ATOMIC_S:
            return build_atomic_step();
        case Opcode::ISNULL_S: case Opcode::MOVOBJ_S: case Opcode::SIZEOF_S: case Opcode::CLASSOF_S:
            return build_slot_references();

        case Opcode::ADD: case Opcode::SUB: case Opcode::MUL: case Opcode::SHL: case Opcode::SHR:
        case Opcode::MOD: case Opcode::WDIV:
        case Opcode::DADD: case Opcode::DSUB: case Opcode::DMUL: case Opcode::DDIV: case Opcode::DEXP:
            return build_register_arithmetic();
        case Opcode::IADD: case Opcode::ISUB: case Opcode::IMUL: case Opcode::IMOD: case Opcode::INC: case Opcode::DEC:
        case Opcode::DIADD: case Opcode::DISUB: case Opcode::DIMUL: case Opcode::DIDIV: case Opcode::DINC: case Opcode::DDEC:
            return build_register_arithmetic_with_constant();
        case Opcode::MOVI: case Opcode::DMOVI: case Opcode::LDC: case Opcode::MOVR:
        case Opcode::MOV8: case Opcode::MOV16: case Opcode::MOV32: case Opcode::MOV64:
        case Opcode::MOVU8: case Opcode::MOVU16: case Opcode::MOVU32: case Opcode::MOVU64:
            return build_register_copies();
        case Opcode::NEG: case Opcode::DNEG: case Opcode::NOT: case Opcode::DNOT: case Opcode::I2D: case Opcode::D2I:
        case Opcode::DSQRT: case Opcode::DFLOOR: case Opcode::DCEIL: case Opcode::DABS: case Opcode::DMATH:
            return build_register_conversions();
        case Opcode::LT: case Opcode::GT: case Opcode::LTE: case Opcode::GTE: case Opcode::TEST: case Opcode::TNE:
        case Opcode::DLT: case Opcode::DGT: case Opcode::DLTE: case Opcode::DGTE: case Opcode::DTEST: case Opcode::DTNE:
        case Opcode::CMP: case Opcode::DCMP: case Opcode::AND: case Opcode::UAND: case Opcode::OR: case Opcode::XOR:
            return build_register_comparisons();

        case Opcode::LOADL: case Opcode::SMOVR_2: case Opcode::SMOV: case Opcode::SMOVR: case Opcode::SMOVR_4:
        case Opcode::ISTOREL: case Opcode::DISTOREL: case Opcode::RETURNVAL:
            return build_local_moves();
        case Opcode::ADDL: case Opcode::SUBL: case Opcode::MULL: case Opcode::MODL: case Opcode::ANDL:
        case Opcode::ORL: case Opcode::XORL: case Opcode::DADDL: case Opcode::DSUBL: case Opcode::DMULL: case Opcode::DDIVL:
            return build_local_arithmetic();
        case Opcode::IADDL: case Opcode::ISUBL: case Opcode::IMULL: case Opcode::IMODL: case Opcode::ISADD:
        case Opcode::DIADDL: case Opcode::DISUBL: case Opcode::DIMULL: case Opcode::DIDIVL: case Opcode::DISADD:
            return build_local_arithmetic_with_constant();
        case Opcode::RSTORE: case Opcode::LOADVAL: case Opcode::IPUSHL: case Opcode::IPOPL: case Opcode::ISTORE:
        case Opcode::DISTORE: case Opcode::PUSHL: case Opcode::POPL: case Opcode::PUSHNULL: case Opcode::POP:
        case Opcode::DUP: case Opcode::SWAP: case Opcode::ITEST:
            return build_pushes_and_pops();

        case Opcode::MOVL: case Opcode::MOVSL: case Opcode::MOVG: case Opcode::MOVN: case Opcode::MOVND:
        case Opcode::POPOBJ_2:
            return build_pointer_moves();
        case Opcode::PUSHOBJ: case Opcode::POPOBJ: case Opcode::SMOVR_3: case Opcode::DEL: case Opcode::RETURNOBJ:
        case Opcode::CHECKNULL: case Opcode::CHECKLEN:
            return build_pointer_uses();
        case Opcode::GETF: case Opcode::PUTF:
        case Opcode::ALOAD8: case Opcode::ALOADU8: case Opcode::ALOAD16: case Opcode::ALOADU16:
        case Opcode::ALOAD32: case Opcode::ALOADU32: case Opcode::ALOAD64:
        case Opcode::ASTORE8: case Opcode::ASTORE16: case Opcode::ASTORE32: case Opcode::ASTORE64:
            return build_pointer_numbers();

        default:
            if(is_jump_with_second_word(op)) return build_slot_jump();
            return NOT_BUILT;
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
