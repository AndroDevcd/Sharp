//
// The ARM generator's own part: walking the bytecode, decoding an instruction, and the building
// blocks the sections/ and opcode/ files are written with. arm_generator.h has the map.
//
#include "arm_generator.h"
#include <cstring>

static_assert(sizeof(stack_item) == 16, "arm jit: a stack slot is 16 bytes");
static_assert(sizeof(object) == 8, "arm jit: an object slot is 8 bytes");
static_assert(sizeof(vm_cell) == 8, "arm jit: a VM number is 8 bytes");

namespace armjit {

int instruction_length(int op) {
    return ::instruction_length(op);     // the one list: opcode/opcode.h
}

int64_t bits_of(double value) {
    int64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

ArmGenerator::ArmGenerator(ArmMachine &machine, sharp_function *fn, jit_compiled_function *out, bool looking)
    : count(fn->bytecodeSize), m(machine), function(fn), record(out), code(fn->bytecode), survey(looking) {}

// ---------------------------------------------------------------------------------
// The whole function
// ---------------------------------------------------------------------------------

/**
 * The layout of a compiled function (the same as on x86-64):
 *
 *      entry                       sections/entry.cpp
 *      instruction 0               opcode/...
 *      instruction 1
 *      ...
 *      slow paths                  sections/slow_paths.cpp
 *      resume check + dispatch     sections/dispatch.cpp
 *      exception                   sections/exception.cpp
 *      exits                       sections/exits.cpp
 */
bool ArmGenerator::generate() {
    starts.assign(count, false);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at])))
        starts[at] = true;

    labels.resize(count);
    for(Int at = 0; at < count; at++)
        labels[at] = m.label();

    directEntry = m.label();
    doorEntry = m.label();
    callNotFinished = m.label();
    fallBackEntry = m.label();
    resumeEntry = m.label();
    resumeCheck = m.label();
    dispatch = m.label();
    exception = m.label();
    exitSwitch = m.label();
    exitKill = m.label();
    leave = m.label();
    decline = m.label();

    pick_local_homes();
    find_proven_elements();
    FiberPlaces places;
    places.function = (uintptr_t) function;
    places.code = (uintptr_t) code;
    places.current = (int32_t) offsetof(fiber, current);
    places.rom = (int32_t) offsetof(fiber, rom);
    places.fp = (int32_t) offsetof(fiber, fp);
    places.callFramePtr = (int32_t) offsetof(fiber, callFramePtr);
    places.calls = (int32_t) offsetof(fiber, calls);
    lazyState = m.keeps_fiber_state(places);
    lazyDepth = lazyState && m.keeps_call_depth();
    emit_entry();

    // (from here to the end of the slow paths FP is this function's frame and the homes hold its locals: a machine
    //  whose homes own their numbers writes them back by itself before C++ runs - arm_machine.h, instructions_begin)
    // A TEST IS NOT MADE TWICE (what jit/x64 does by tracking its registers, [REG-TRACK]: here by remembering what
    // was tested). An instruction that reads a field or an element tests its object for null and its index against
    // the length; the next one that works on the same object, or the same element, would test again:
    //          total = a[i] + total;  a[i] = total;         o.x = o.x + o.y;
    // What an instruction tested is remembered for the instructions that follow it IN LINE (knownObjects,
    // knownElements: by slot), and forgotten when a slot it speaks of is written - and wholly at every instruction
    // that is not a plain slot form (remember_after_instruction keeps the list), so nothing has to be known about
    // what a call or the runtime may change.
    // That is only true for code that arrives from the instruction before. A compiled function is entered at an
    // instruction from many places - a jump, the jump table when a fiber is continued or a handler is found or the
    // interpreter hands a loop over - and there nothing is known. So WHILE ANYTHING IS KNOWN, every instruction is
    // written TWICE: in line, with no label - only the instruction before leads there - and leaving out what is
    // known; and in full behind the function, where its label is - every jump and the jump table lead there -
    // ending with a jump to the instruction after it. An instruction whose label is in line (nothing was known
    // before it, or it is no plain slot form) starts with nothing known. So nothing needs to be known about where
    // a function can be entered: what is known is only ever used by code no label leads into.
    // Not in a function that writes a local behind the generator's back: through `ptr` pointed at a slot (MOVL,
    // MOVSL, TLS_MOVL) or through sp or the fiber's stack (SMOVR, ISADD, DISADD, MOV_ABS).
    // SHARP_ARM_REMEMBER=0 in the environment: every test is made (to compare).
    static const bool wanted = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_REMEMBER");
        return text == nullptr || text[0] != '0';
    }();
    remembering = wanted;
    for(Int at = 0; remembering && at < count; at += instruction_length(GET_OP(code[at]))) {
        const int o = GET_OP(code[at]);
        if(o == Opcode::MOVL || o == Opcode::MOVSL || o == Opcode::TLS_MOVL || o == Opcode::SMOVR || o == Opcode::ISADD
           || o == Opcode::DISADD || o == Opcode::MOV_ABS) remembering = false;
    }

    m.instructions_begin();
    cppCallsBefore = m.cppCallsMade;
    for(pc = 0; pc < count; pc = next) {
        decode();
        usesWhatIsKnown = remembering && (!knownObjects.empty() || !knownElements.empty()) && is_plain_slot_form();
        if(usesWhatIsKnown) checkedTwins.push_back(pc);     // (its label: with the full form, behind the function)
        else {
            knownObjects.clear();                           // (code may arrive here from anywhere)
            knownElements.clear();
            m.bind(labels[pc]);
        }
        if(!emit_instruction())
            return false;
        if(remembering) remember_after_instruction();
    }

    // running off the end of the bytecode cannot happen in a well formed function (it ends in
    // RET); if it does, hand back to the interpreter
    m.jump(decline);

    // the full form of every instruction that left a test out in line: where its label is
    usesWhatIsKnown = false;
    for(size_t i = 0; i < checkedTwins.size(); i++) {
        pc = checkedTwins[i];
        decode();
        m.bind(labels[pc]);
        if(!emit_instruction())
            return false;
        m.jump(next < count ? labels[next] : decline);
    }

    // (before the slow paths: what they call is the rare way)
    if(m.cppCallsMade > cppCallsBefore) leavesRegisterMode = true;
    if(record != nullptr) record->leavesRegisterMode = leavesRegisterMode;

    emit_slow_paths();
    m.instructions_end();
    emit_dispatch();
    emit_exception();
    emit_exits();
    return !m.failed();
}

// ---------------------------------------------------------------------------------
// What the last instructions already tested (generate() says how it is used: "A TEST IS NOT MADE TWICE")
// ---------------------------------------------------------------------------------

bool ArmGenerator::object_is_known(Int slot) const {
    if(!usesWhatIsKnown) return false;
    for(Int known : knownObjects) if(known == slot) return true;
    return false;
}

bool ArmGenerator::element_is_known(Int array, Int index) const {
    if(!usesWhatIsKnown) return false;
    for(const std::pair<Int, Int> &known : knownElements) if(known.first == array && known.second == index) return true;
    return false;
}

/** the number of this slot changes: what was known about it as an index is gone */
void ArmGenerator::forget_number(Int slot) {
    for(size_t i = 0; i < knownElements.size(); )
        if(knownElements[i].second == slot) knownElements.erase(knownElements.begin() + (long) i); else i++;
}

/** the object of this slot changes: it may be null, and another array */
void ArmGenerator::forget_object(Int slot) {
    for(size_t i = 0; i < knownObjects.size(); )
        if(knownObjects[i] == slot) knownObjects.erase(knownObjects.begin() + (long) i); else i++;
    for(size_t i = 0; i < knownElements.size(); )
        if(knownElements[i].first == slot) knownElements.erase(knownElements.begin() + (long) i); else i++;
}

/**
 * The instructions what is known may be carried across: the slot forms whose every effect on a local
 * remember_after_instruction() spells out. (None of them asks the runtime on its usual way.)
 */
bool ArmGenerator::is_plain_slot_form() const {
    switch(op) {
        case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S:
        case Opcode::OR_S: case Opcode::XOR_S: case Opcode::SHL_S: case Opcode::SHR_S:
        case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S:
        case Opcode::I2D_S:
        case Opcode::JLT_S: case Opcode::JGT_S: case Opcode::JLE_S: case Opcode::JGE_S: case Opcode::JEQ_S: case Opcode::JNE_S:
        case Opcode::DJLT_S: case Opcode::DJGT_S: case Opcode::DJLE_S: case Opcode::DJGE_S: case Opcode::DJEQ_S: case Opcode::DJNE_S:
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
        case Opcode::GETF_S: case Opcode::PUTF_S: case Opcode::SIZEOF_S:
        case Opcode::AGETOBJ_S: case Opcode::GETOBJ_S: case Opcode::PUTOBJ_S: case Opcode::MOVOBJ_S:
        case Opcode::JNZ_S: case Opcode::JZ_S: case Opcode::JNULL_S: case Opcode::ISNULL_S: case Opcode::NOT_S:
        case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
        case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S:
        case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S:
        case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S:
        case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K: case Opcode::JEQ_K: case Opcode::JNE_K:
        case Opcode::DJLT_K: case Opcode::DJGT_K: case Opcode::DJLE_K: case Opcode::DJGE_K: case Opcode::DJEQ_K: case Opcode::DJNE_K:
            return true;
        default:
            return false;
    }
}

/**
 * After the instruction at pc is written in line: what it changed is forgotten, what it tested is remembered.
 *
 *      an instruction that is no plain slot form       everything is forgotten
 *      a jump backwards                                everything (its safe point may run anything)
 *      a number written to slot d                      what was known of d as an index
 *      an object written to slot d                     what was known of d's object, and of its elements
 *      a field of slot o read or written               o's object is not null
 *      an element (a, i) read or written               a's object is not null, and i is inside it
 * (In the order: forget first, then remember - and what an instruction tested is not remembered when the instruction
 *  itself then changed the slot it tested.)
 */
void ArmGenerator::remember_after_instruction() {
    if(!is_plain_slot_form()) {
        knownObjects.clear();
        knownElements.clear();
        return;
    }
    auto know_object = [&](Int slot) {
        for(Int known : knownObjects) if(known == slot) return;
        knownObjects.push_back(slot);
    };
    auto know_element = [&](Int array, Int index) {
        know_object(array);
        for(const std::pair<Int, Int> &known : knownElements) if(known.first == array && known.second == index) return;
        knownElements.push_back(std::make_pair(array, index));
    };
    switch(op) {
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:        // fp[a] = fp[b].obj[fp[c]]
            forget_number(triple1);
            if(triple1 != triple3) know_element(triple2, triple3); else know_object(triple2);
            break;
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:      // fp[a].obj[fp[b]] = fp[c]
            know_element(triple1, triple2);
            break;
        case Opcode::GETF_S:        // fp[a] = (fp[b].obj).<field>
            forget_number(triple1);
            know_object(triple2);
            break;
        case Opcode::PUTF_S: case Opcode::PUTOBJ_S:     // (fp[a].obj).<field> = ...
            know_object(triple1);
            break;
        case Opcode::AGETOBJ_S:     // fp[a].obj = fp[b].obj[fp[c]]
            forget_object(triple1);
            if(triple1 != triple2) know_element(triple2, triple3);
            break;
        case Opcode::GETOBJ_S:      // fp[a].obj = (fp[b].obj).<field>
            forget_object(triple1);
            if(triple1 != triple2) know_object(triple2);
            break;
        case Opcode::MOVOBJ_S:      // fp[a].obj = fp[b].obj
            forget_object(triple1);
            break;
        case Opcode::JNULL_S: case Opcode::JNZ_S: case Opcode::JZ_S:        // (the jumps write nothing)
        case Opcode::JLT_S: case Opcode::JGT_S: case Opcode::JLE_S: case Opcode::JGE_S: case Opcode::JEQ_S: case Opcode::JNE_S:
        case Opcode::DJLT_S: case Opcode::DJGT_S: case Opcode::DJLE_S: case Opcode::DJGE_S: case Opcode::DJEQ_S: case Opcode::DJNE_S:
        case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K: case Opcode::JEQ_K: case Opcode::JNE_K:
        case Opcode::DJLT_K: case Opcode::DJGT_K: case Opcode::DJLE_K: case Opcode::DJGE_K: case Opcode::DJEQ_K: case Opcode::DJNE_K:
            break;
        default:                    // every other plain slot form: fp[a] = a number
            forget_number(triple1);
            break;
    }
    // a jump backwards is a loop's safe point: the thread may have looked at its signals there
    const bool jumps = op == Opcode::JNULL_S || op == Opcode::JNZ_S || op == Opcode::JZ_S
                       || (op >= Opcode::JLT_S && op <= Opcode::DJNE_S) || (op >= Opcode::JLT_K && op <= Opcode::DJNE_K);
    if(jumps && raw <= pc) {
        knownObjects.clear();
        knownElements.clear();
    }
}

/**
 * The local numbers for the machine to keep in CPU registers (ArmMachine::home_locals), picked as
 * the x64 JIT picks them (X64Generator::pick_slot_homes): every use of a slot as a number is
 * counted, a use inside a loop eight times, inside two loops sixty-four times (a loop is what a
 * backward jump encloses); the heaviest that are mostly whole numbers and the heaviest that are
 * mostly decimals are named, the heaviest first - as many of each as the machine says it can keep.
 */
void ArmGenerator::pick_local_homes() {
    const int mostWhole = m.most_whole_homes(), mostDecimal = m.most_decimal_homes();   // (the machine says how many it can keep)

    // how deep in loops each instruction is
    std::vector<uint8_t> depth((size_t) count, 0);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int o = GET_OP(word);
        Int target = -1;
        if(o == Opcode::JMP || o == Opcode::JE || o == Opcode::JNE) target = GET_Da(word);
        else if(((o >= Opcode::JLT_S && o <= Opcode::DJNE_S) || o == Opcode::JNZ_S || o == Opcode::JZ_S || o == Opcode::JNULL_S
                 || (o >= Opcode::JLT_K && o <= Opcode::DJNE_K))
                && at + 1 < count) target = (int32_t) code[at + 1];
        if(target >= 0 && target <= at)
            for(Int q = target; q <= at; q++) if(depth[(size_t) q] < 3) depth[(size_t) q]++;
    }

    struct weight { double whole = 0, decimal = 0, either = 0; };
    std::vector<weight> weights;
    double now = 1;
    double reloads = 0;         // how often the homes are read again: after every call out of the function
    auto use = [&](Int slot, int kind) {         // kind 0: either, 1: whole, 2: decimal
        if(slot < 0 || slot > 1000) return;
        if((size_t) slot >= weights.size()) weights.resize((size_t) slot + 1);
        if(kind == 1) weights[(size_t) slot].whole += now;
        else if(kind == 2) weights[(size_t) slot].decimal += now;
        else weights[(size_t) slot].either += now;
    };
    std::vector<double> objectWeights;          // per slot: how much its OBJECT is read by the slot forms
    bool refsAllowed = true;
    auto useObject = [&](Int slot) {
        if(slot < 0 || slot > 1000) return;
        if((size_t) slot >= objectWeights.size()) objectWeights.resize((size_t) slot + 1, 0);
        objectWeights[(size_t) slot] += now;
    };
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int o = GET_OP(word);
        now = (double) (1 << (3 * depth[(size_t) at]));
        switch(o) {
            // (after each of these fp is loaded again, and the homes with it)
            case Opcode::CALL: case Opcode::CALLD: case Opcode::INVOKE_DELEGATE: case Opcode::INT:
            case Opcode::NEWCLASS: case Opcode::NEWARRAY: case Opcode::NEWOBJARRAY: case Opcode::NEWCLASSARRAY:
            case Opcode::NEWSTRING: case Opcode::VARCAST:
                reloads += now;
                break;
            // (a cast, `is`, the hash and the comparison of strings are answered in the code itself, the runtime only
            //  in their rare cases: not counted. A division is the runtime's on a processor that has none.)
            case Opcode::MOD: case Opcode::IMOD: case Opcode::WDIV:
                if(!m.can_divide()) reloads += now;
                break;
            // a number written through sp or the fiber's stack at a place the instruction names
            // could be one of our locals: no homes (arm_machine.h, what home_locals is promised)
            case Opcode::SMOVR: case Opcode::ISADD: case Opcode::DISADD: case Opcode::MOV_ABS:
                return;
            case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S:
            case Opcode::OR_S: case Opcode::XOR_S: case Opcode::SHL_S: case Opcode::SHR_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1); use(GET_Bc(word), 1);
                break;
            case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S:
                use(GET_Ba(word), 2); use(GET_Bb(word), 2); use(GET_Bc(word), 2);
                break;
            case Opcode::I2D_S: use(GET_Ba(word), 2); use(GET_Bb(word), 1); break;
            case Opcode::DMATH_S: use(GET_Ba(word), 2); use(GET_Bb(word), 2); break;
            case Opcode::D2I_S: use(GET_Ba(word), 1); use(GET_Bb(word), 2); break;
            case Opcode::JLT_S: case Opcode::JGT_S: case Opcode::JLE_S: case Opcode::JGE_S:
            case Opcode::JEQ_S: case Opcode::JNE_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1);
                break;
            case Opcode::DJLT_S: case Opcode::DJGT_S: case Opcode::DJLE_S: case Opcode::DJGE_S:
            case Opcode::DJEQ_S: case Opcode::DJNE_S:
                use(GET_Ba(word), 2); use(GET_Bb(word), 2);
                break;
            case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
            case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:
                use(GET_Ba(word), 0); use(GET_Bc(word), 1); useObject(GET_Bb(word));
                break;
            case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
                use(GET_Bb(word), 1); use(GET_Bc(word), 0); useObject(GET_Ba(word));
                break;
            case Opcode::GETF_S: use((word >> 11u) & BA_MAX, 0); useObject((word >> 18u) & BA_MAX); break;      // (unsigned operands: see decode())
            case Opcode::PUTF_S: use((word >> 25u) & BA_MAX, 0); useObject((word >> 11u) & BA_MAX); break;
            case Opcode::GETOBJ_S: useObject(GET_Bb(word)); break;
            case Opcode::PUTOBJ_S: useObject(GET_Ba(word)); break;
            // `ptr` points at a slot's object, or at the stack: a later write through it changes a slot in a way the
            // machine does not see (no objects in registers in this function)
            case Opcode::MOVL: case Opcode::MOVSL: case Opcode::TLS_MOVL:
                refsAllowed = false;
                break;
            case Opcode::SIZEOF_S: use(GET_Ba(word), 1); break;
            case Opcode::AGETOBJ_S: use(GET_Bc(word), 1); useObject(GET_Bb(word)); break;
            case Opcode::JNZ_S: case Opcode::JZ_S: use(GET_Da(word), 1); break;
            case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1);
                break;
            case Opcode::IDIV_S: case Opcode::IMOD_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1);
                if(!m.can_divide()) reloads += now;
                break;
            case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K:
            case Opcode::JEQ_K: case Opcode::JNE_K:
                use(GET_Ba(word), 1);
                break;
            case Opcode::JTAB_S: use(GET_Da(word), 1); break;
            case Opcode::CLASSOF_S: use(GET_Da(word), 1); break;
            case Opcode::VTAB_S: use(GET_Da(word), 1); if(at + 1 < count) use((int32_t) code[at + 1], 1); break;
            case Opcode::DJLT_K: case Opcode::DJGT_K: case Opcode::DJLE_K: case Opcode::DJGE_K:
            case Opcode::DJEQ_K: case Opcode::DJNE_K:
                use(GET_Ba(word), 2);
                break;
            case Opcode::ISNULL_S: use(GET_Ba(word), 1); break;
            case Opcode::NOT_S: case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
            case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S:
            case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1);
                break;
            case Opcode::RETURNVAL_S: use(GET_Da(word), 0); break;
            case Opcode::LOADL: case Opcode::SMOVR_2: use(GET_Cb(word), 0); break;
            case Opcode::SMOVR_4: use(GET_Da(word), 0); if(at + 1 < count) use((int32_t) code[at + 1], 0); break;
            case Opcode::IPUSHL: case Opcode::IPOPL: use(GET_Da(word), 0); break;
            case Opcode::ISTOREL: case Opcode::IADDL: case Opcode::ISUBL: case Opcode::IMULL: case Opcode::IMODL:
                use(GET_Da(word), 1);
                break;
            case Opcode::DISTOREL: case Opcode::DIADDL: case Opcode::DISUBL: case Opcode::DIMULL: case Opcode::DIDIVL:
                use(GET_Da(word), 2);
                break;
            case Opcode::ADDL: case Opcode::SUBL: case Opcode::MULL: case Opcode::MODL:
            case Opcode::ANDL: case Opcode::ORL: case Opcode::XORL:
                use(GET_Cb(word), 1);
                break;
            case Opcode::DADDL: case Opcode::DSUBL: case Opcode::DMULL: case Opcode::DDIVL:
                use(GET_Cb(word), 2);
                break;
            default:
                break;
        }
    }

    std::vector<int32_t> whole, decimal;
    // THE OBJECTS LOCALS HOLD, IN CPU REGISTERS TOO (jit/x64: [REF-HOMES], and here every object a slot form reads, not
    // only arrays): the address of the array a loop walks, of the object whose fields it reads
    // (ArmMachine::home_objects says what is promised for them). Not in a function that points `ptr` at a slot or
    // at the stack: a later write through it would change a slot's object behind its home.
    // A machine may have registers that go to EITHER a whole number or an object (shared_homes: the 64-bit machine's
    // borrowed ones): a whole number past the machine's own homes and an object each take one, and the heavier is
    // served first - numbers and objects are picked in one round.
    std::vector<int32_t> objects;
    const int mostObjects = refsAllowed ? m.most_object_homes() : 0;
    const int ownWhole = m.own_whole_homes();
    int shared = m.shared_homes();
    for(int round = 0; round < mostWhole + mostDecimal + mostObjects; round++) {
        int best = -1;
        bool bestIsObject = false;
        // a home saves a read per use and costs one per reload: it must be used clearly more often than
        // it is reloaded (and a slot named once gains nothing)
        double bestTotal = 1.5 + 0.5 * reloads;
        for(size_t slot = 0; slot < weights.size(); slot++) {
            const weight &w = weights[slot];
            double total = w.whole + w.decimal + w.either;
            bool asDecimal = w.decimal > w.whole;
            if(asDecimal ? decimal.size() >= (size_t) mostDecimal : whole.size() >= (size_t) mostWhole) continue;
            if(!asDecimal && whole.size() >= (size_t) ownWhole && shared <= 0) continue;
            if(total > bestTotal) { bestTotal = total; best = (int) slot; }
        }
        // (an object's home saves less than a number's - a move between registers stays where the load was, and
        //  nothing is saved on a write - and costs the same read after every call: it has to be used far more often
        //  than it is read again, which is a loop that walks an array or works on one object)
        // So: in a function that calls nothing and never asks the runtime (reloads == 0: the loops that walk arrays
        // and work on one object, which is where it pays - measured: with calls in the function it cost more than it
        // saved), and there a number and an object take turns by how much each is used.
        if(reloads == 0 && objects.size() < (size_t) mostObjects && shared > 0)
            for(size_t slot = 0; slot < objectWeights.size(); slot++)
                if(objectWeights[slot] > bestTotal) { bestTotal = objectWeights[slot]; best = (int) slot; bestIsObject = true; }
        if(best < 0) break;
        if(bestIsObject) {
            objects.push_back(slot_object(best));
            objectWeights[(size_t) best] = 0;
            shared--;
            continue;
        }
        weight &w = weights[(size_t) best];
        if(w.decimal > w.whole) decimal.push_back(slot_number(best));
        else {
            if(whole.size() >= (size_t) ownWhole) shared--;
            whole.push_back(slot_number(best));
        }
        w.whole = w.decimal = w.either = 0;
    }
    m.home_locals(whole, decimal);
    m.home_objects(objects);
}

/**
 * [PROVEN-ELEMENT] Which element instructions follow a PROVEN_ELEMENT nop (X64Generator::find_proven_elements: the
 * same rule). The nop must be an instruction of its own - not the second word of one, and not a number of a VTAB_S
 * table, which sits in the same bits.
 *
 *      for(each instruction `at` that is ALOAD8_S .. ASTORE64_S)
 *          provenElement[at] = code[at - 1] is an instruction && is NOP && its 24 bits == PROVEN_ELEMENT
 */
void ArmGenerator::find_proven_elements() {
    static const bool wanted = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_ARM_UNCHECKED");
        return text == nullptr || text[0] != '0';
    }();
    provenElement.assign((size_t) count + 1, false);
    if(!wanted) return;
    std::vector<bool> tableWord((size_t) count + 1, false);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        if(GET_OP(code[at]) != Opcode::VTAB_S || at + 4 >= count) continue;
        const Int entries = (Int) (uint32_t) code[at + 3];
        for(Int i = 0; i < entries && at + 5 + i < count; i++) tableWord[(size_t) (at + 5 + i)] = true;
    }
    for(Int at = 1; at < count; at++) {
        if(!starts[(size_t) at] || !starts[(size_t) (at - 1)] || tableWord[(size_t) (at - 1)]) continue;
        const int o = GET_OP(code[at]);
        if(o < Opcode::ALOAD8_S || o > Opcode::ASTORE64_S) continue;
        const uint32_t before = (uint32_t) code[at - 1];
        if(GET_OP(before) == Opcode::NOP && (before >> 8) == Opcode::PROVEN_ELEMENT) provenElement[(size_t) at] = true;
    }
}

/** take the instruction at `pc` apart (the interpreter's single_arg, dual_arg1 ... macros) */
void ArmGenerator::decode() {
    const uint32_t word = code[pc];
    op = GET_OP(word);
    single = GET_Da(word);
    dual1 = GET_Ca(word);
    dual2 = GET_Cb(word);
    triple1 = GET_Ba(word);
    triple2 = GET_Bb(word);
    triple3 = GET_Bc(word);
    // a number field: its byte offset and its kind (memory/sharp_object.h, THE FIELDS OF A CLASS INSTANCE)
    if(op == Opcode::GETF_S || op == Opcode::PUTF_S) {
        triple1 = (word >> 11u) & BA_MAX;           // (never negative: the kind is where the signs would be)
        triple2 = (word >> 18u) & BA_MAX;
        triple3 = (word >> 25u) & BA_MAX;
        fieldKind = (int)((word >> 8u) & 7u);
        fieldOffset = (op == Opcode::GETF_S ? triple3 : triple2) * field_size(fieldKind);
    } else if(op == Opcode::GETF || op == Opcode::PUTF) {
        fieldKind = (int) FIELD_KIND(dual2);
        fieldOffset = FIELD_OFFSET(dual2);
    }
    raw = pc + 1 < count ? (int32_t)code[pc + 1] : 0;
    next = pc + instruction_length(op);
}

/** ask each kind in turn; an instruction nobody knows blocks the function */
bool ArmGenerator::emit_instruction() {
    emit_result (ArmGenerator::*kinds[])() = {
        &ArmGenerator::emit_integer_math,
        &ArmGenerator::emit_decimal_math,
        &ArmGenerator::emit_stack_and_locals,
        &ArmGenerator::emit_objects,
        &ArmGenerator::emit_fields_and_arrays,
        &ArmGenerator::emit_allocation,
        &ArmGenerator::emit_casts_and_locks,
        &ArmGenerator::emit_control_flow,
        &ArmGenerator::emit_calls,
        &ArmGenerator::emit_console,
        &ArmGenerator::emit_slot_forms
    };

    for(auto kind : kinds) {
        emit_result result = (this->*kind)();
        if(result == emitted) return true;
        if(result == cannot_compile) break;
    }

    // HLT, anything unknown
    blockedBy = op;
    return false;
}

// ---------------------------------------------------------------------------------
// The fiber's copies of fp / sp / ptr, and where it is
// ---------------------------------------------------------------------------------

void ArmGenerator::save_stack_registers() {
    m.p_store(SP, TASK, (int32_t) offsetof(fiber, sp));
    m.p_store(PTR, TASK, (int32_t) offsetof(fiber, ptr));
}

void ArmGenerator::load_stack_registers() {
    m.p_load(FP, TASK, (int32_t) offsetof(fiber, fp));
    m.p_load(SP, TASK, (int32_t) offsetof(fiber, sp));
    m.p_load(PTR, TASK, (int32_t) offsetof(fiber, ptr));
}

void ArmGenerator::set_current_instruction(Int at) {
    m.p_constant(PA, (uintptr_t) (code + at));
    m.p_store(PA, TASK, (int32_t) offsetof(fiber, pc));
}

// ---------------------------------------------------------------------------------
// Calling C++
//
//      prepare_runtime_call();                                 // the fiber is current
//      call_checked(jit_rt_..., { Arg::constant(n), ... });    // (or m.call())
//      m.result_to_value(V0);                                  // the result
//
// A call destroys every scratch register: what is needed after it is loaded again.
// ---------------------------------------------------------------------------------

void ArmGenerator::prepare_runtime_call() {         // jit_runtime.h, rule 2
    set_current_instruction(pc);
    save_stack_registers();
}

void ArmGenerator::jump_if_signal(int label) {
    m.p_load_32(PC, THREAD, (int32_t) offsetof(sharp_thread, signal));      // (its low half: every bit is there)
    m.p_jump_if_not_zero(PC, label);
}

void ArmGenerator::jump_if_exception(int label) {
    m.p_load_32(PC, THREAD, (int32_t) offsetof(sharp_thread, signal));      // (its low half: the bit is there)
    m.p_jump_if_bits(PC, 1u << tsig_except, true, label);     // (hasSignal: the flag's NUMBER is the bit)
}

void ArmGenerator::call_checked(void *target, const std::vector<Arg> &arguments) {
    m.call(target, arguments);
    // (the result is still where the call left it: only PC is used to look at the signal)
    jump_if_exception(exception);
}

// ---------------------------------------------------------------------------------
// The stack
// ---------------------------------------------------------------------------------

int ArmGenerator::request_slow_path(slow_kind kind, Int at, int back) {
    slow_path_request path;
    path.kind = kind;
    path.entry = m.label();
    path.back = back;
    path.pc = at;
    path.data = nullptr;
    path.objectSlot = -1;
    path.indexSlot = -1;
    slowPaths.push_back(path);
    return path.entry;
}

/**
 * (++sp): room for one more slot, like grow_stack + stack_overflow_check.
 * task->growAt is the last slot that can be filled without growing.
 */
void ArmGenerator::push_stack_slot() {
    int back = m.label();
    m.p_load(PC, TASK, (int32_t) offsetof(fiber, growAt));
    m.p_jump_if(SP, PC, P_HIGHER_OR_SAME, request_slow_path(slow_grow, pc, back));
    m.bind(back);
    m.p_add(SP, SP, 16);
}

void ArmGenerator::pop_stack_slot() {
    m.p_add(SP, SP, -16);
}

// ---------------------------------------------------------------------------------
// The object pointer
// ---------------------------------------------------------------------------------

/** to = ptr->o, or a nullptr_exception (the interpreter's require_object_with_value) */
void ArmGenerator::load_object_or_throw(PReg to) {
    int null = request_slow_path(slow_null, pc);
    m.p_jump_if_zero(PTR, null);
    m.p_load(to, PTR, 0);
    m.p_jump_if_zero(to, null);
}

/** to = ptr ? ptr->o : null   (what copy_object(to, ptr) stores) */
void ArmGenerator::load_object_or_null(PReg to) {
    int done = m.label();
    m.p_constant(to, 0);
    m.p_jump_if_zero(PTR, done);
    m.p_load(to, PTR, 0);
    m.bind(done);
}

// ---------------------------------------------------------------------------------
// Whole numbers
// ---------------------------------------------------------------------------------

void ArmGenerator::integer_operation(VOp how, Int left, Int right, Int result) {
    load_register(V0, left);
    load_register(V1, right);
    m.v_operation(how, V0, V0, V1);
    store_register(result, V0);
}

void ArmGenerator::integer_operation_with_constant(VOp how, Int n, int64_t value) {
    load_register(V0, n);
    m.v_constant(V1, value);
    m.v_operation(how, V0, V0, V1);
    store_register(n, V0);
}

void ArmGenerator::integer_compare(Int left, Int right, Int out, Cond how) {
    load_register(V0, left);
    load_register(V1, right);
    m.v_compare(V0, V0, V1, how);
    store_register(out, V0);
}

void ArmGenerator::local_operation(VOp how, Int local, Int n) {
    m.v_load(V0, FP, slot_number(local));
    load_register(V1, n);
    m.v_operation(how, V0, V0, V1);
    m.v_store(V0, FP, slot_number(local));
}

void ArmGenerator::local_operation_with_constant(VOp how, Int local, int64_t value) {
    m.slot_operation_constant(how, slot_number(local), slot_number(local), value);
}

/**
 * V0 = vm_remainder(V0, V1) / vm_quotient(V0, V1) (virtual_machine.h). A processor that divides does it itself; the
 * runtime is asked for a divisor of 0 (it raises the exception), and for everything on a processor that does not.
 * `divisor`: the divisor when the instruction names it (then V1 holds it and nothing is tested), else 0.
 *
 *      if(the processor divides) {
 *          if(V1 != 0) { V0 = remainder ? V0 % V1 : V0 / V1;  goto done; }
 *      }
 *      V0 = jit_rt_remainder(V0, V1) / jit_rt_quotient(V0, V1);        // raises for 0
 *      done:
 */
void ArmGenerator::divide_into_v0(bool remainder, int64_t divisor) {
    int done = m.label();
    if(m.can_divide()) {
        if(divisor != 0) {
            // (the processor's division also for a divisor that is known: shifts or a multiplication in its place - what
            //  x86-64 does, where a division is 20 to 40 times an addition - were tried here and ran MORE instructions
            //  for no time won: 64-bit ARM divides in a few cycles)
            m.v_divide(V0, V0, V1, remainder);
            return;
        }
        int zero = m.label();
        m.v_jump_if_zero(V1, zero);
        m.v_divide(V0, V0, V1, remainder);
        m.jump(done);
        m.bind(zero);
    }
    prepare_runtime_call();
    call_checked(remainder ? reinterpret_cast<void*>(jit_rt_remainder) : reinterpret_cast<void*>(jit_rt_quotient),
                 { Arg::value(V0), Arg::value(V1) });
    m.result_to_value(V0);
    m.bind(done);
}

void ArmGenerator::remainder_into_v0(int64_t divisor) { divide_into_v0(true, divisor); }
void ArmGenerator::quotient_into_v0(int64_t divisor) { divide_into_v0(false, divisor); }

/**
 * `to` = the class number of the object whose first header word is in `header`, or on to `none` when the object has
 * no class: it has one when its element type is type_class (an instance, statics, an array of a class) or it is a
 * string (sharp_object::has_class). `scratch` is used up; `header` is kept.
 *
 *      if(((header >> OBJECT_ELEMENT_TYPE_SHIFT) & OBJECT_ELEMENT_TYPE_MASK) != type_class
 *         && ((header >> OBJECT_KIND_SHIFT) & OBJECT_KIND_MASK) != object_kind::string) goto none;
 */
void ArmGenerator::jump_unless_has_class(PReg header, PReg scratch, int none) {
    int has = m.label();
    m.p_move(scratch, header);
    m.p_shift_right(scratch, OBJECT_ELEMENT_TYPE_SHIFT);
    m.p_and(scratch, OBJECT_ELEMENT_TYPE_MASK);
    m.p_jump_if_equals(scratch, (int32_t) type_class, has);
    m.p_move(scratch, header);
    m.p_shift_right(scratch, OBJECT_KIND_SHIFT);
    m.p_and(scratch, OBJECT_KIND_MASK);
    m.p_jump_if_equals(scratch, (int32_t) object_kind::string, has);
    m.jump(none);
    m.bind(has);
}

/**
 * if(the object in `object` (not null) is not a string) goto `no`.   `scratch` is used up.
 *
 *      if(((object->header >> OBJECT_KIND_SHIFT) & OBJECT_KIND_MASK) != object_kind::string) goto no;
 */
void ArmGenerator::jump_unless_string(PReg object, PReg scratch, int no) {
    int is = m.label();
    m.p_load_32(scratch, object, OBJECT_CLASS_OFFSET);
    m.p_shift_right(scratch, OBJECT_KIND_SHIFT);
    m.p_and(scratch, OBJECT_KIND_MASK);
    m.p_jump_if_equals(scratch, (int32_t) object_kind::string, is);
    m.jump(no);
    m.bind(is);
}

/**
 * One bit of the table of class relations (types/sharp_class.h): is the class whose number is in PA the class
 * `row`, or one that inherits or implements it? Comes back in bit 0 of PA. PB, PC, V0, V1 are used up.
 *
 *      PA = (class_relations[row * class_relation_row_bytes + (PA >> 3)] >> (PA & 7));     // bit 0: the answer
 */
void ArmGenerator::class_relation_bit(Int row) {
    m.p_move(PB, PA);
    m.p_shift_right(PB, 3);
    m.p_low_bits(PA, 3);
    m.p_constant(PC, (uintptr_t) (class_relations + (size_t) row * class_relation_row_bytes));
    m.p_add_scaled(PC, PC, PB, 0);
    m.p_load_8(PC, PC, 0);
    m.v_from_pointer(V0, PC);
    m.v_from_pointer(V1, PA);
    m.v_operation(V_SAR, V0, V0, V1);
    m.v_to_pointer(PA, V0);
}

// ---------------------------------------------------------------------------------
// Decimals
// ---------------------------------------------------------------------------------

void ArmGenerator::decimal_operation(DOp how, Int left, Int right, Int result) {
    load_decimal(D0, left);
    load_decimal(D1, right);
    m.d_operation(how, D0, D0, D1);
    store_decimal(result, D0);
}

void ArmGenerator::decimal_operation_with_constant(DOp how, Int n, double value) {
    load_decimal(D0, n);
    m.d_constant(D1, value);
    m.d_operation(how, D0, D0, D1);
    store_decimal(n, D0);
}

void ArmGenerator::decimal_compare(Int left, Int right, Int out, Cond how) {
    load_decimal(D0, left);
    load_decimal(D1, right);
    m.d_compare(V0, D0, D1, how);
    store_register(out, V0);
}

void ArmGenerator::local_decimal_operation(DOp how, Int local, Int n) {
    m.d_load(D0, FP, slot_number(local));
    load_decimal(D1, n);
    m.d_operation(how, D0, D0, D1);
    m.d_store(D0, FP, slot_number(local));
}

void ArmGenerator::local_decimal_operation_with_constant(DOp how, Int local, double value) {
    m.d_load(D0, FP, slot_number(local));
    m.d_constant(D1, value);
    m.d_operation(how, D0, D0, D1);
    m.d_store(D0, FP, slot_number(local));
}

// ---------------------------------------------------------------------------------
// Jumps and calls
// ---------------------------------------------------------------------------------

/** jump to the instruction at `target`; false when there is none */
bool ArmGenerator::jump_to_instruction(Int target) {
    if(target < 0 || target >= count || !starts[target]) return false;

    // a jump backwards is the bottom of a loop: the place a running thread looks at its signals
    // (the interpreter's check_state after a jump)
    if(target <= pc) jump_if_signal(request_slow_path(slow_safepoint, target));
    m.jump(labels[target]);
    return true;
}

/**
 * A jump that compares and jumps in one (the slot forms) calls this first, then compares, then
 * jumps straight to labels[target]. For a jump BACKWARDS - the bottom of a loop - it is the safe
 * point: the thread looks at its signals here, before the comparison, and comes back to THIS
 * instruction when it has dealt with them. So the loop's own path is: one look at the signal
 * word, the comparison, one jump taken.   false: `target` is not an instruction.
 */
bool ArmGenerator::before_conditional_jump(Int target) {
    if(target < 0 || target >= count || !starts[target]) return false;
    if(target <= pc) jump_if_signal(request_slow_path(slow_safepoint, pc));
    return true;
}

/**
 * After a helper that ran other Sharp code (jit_rt_call ...). The callee has already moved task->pc.
 *      if(task->current != this function) return JIT_CONTEXT_SWITCH;   // it did not finish
 *      if(thread->signal) -> the resume check (exception, safe point, then dispatch)
 * continuesHere = false: the code after the call is wherever task->pc points (invoke_delegate),
 * not the next instruction.
 */
void ArmGenerator::check_after_runtime_call(bool continuesHere) {
    m.p_load(PA, TASK, (int32_t) offsetof(fiber, current));
    m.p_constant(PB, (uintptr_t) function);
    m.p_jump_if(PA, PB, P_NE, exitSwitch);
    load_stack_registers();
    if(continuesHere) jump_if_signal(resumeCheck);
    else m.jump(resumeCheck);
}

} // namespace armjit
