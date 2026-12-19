//
// WHAT THE SCRATCH REGISTERS HOLD - register tracking (tag [REG-TRACK]).
//
// Every bytecode instruction becomes machine code on its own. Without tracking, each one starts from
// memory, so reading two fields of the same object loads the object twice, tests it for null twice and
// works out where its fields start twice:
//
//      getf_s  k, o, kind      mov rax,[fp+o]  test rax,rax  jz null  lea rcx,[rax+16]  mov r8,[rcx+kind]
//      getf_s  v, o, val       mov rax,[fp+o]  test rax,rax  jz null  lea rcx,[rax+16]  mov r9,[rcx+val]
//
// With tracking, the generator remembers what the first instruction left behind ("rcx holds o's field
// block"), and the second one is a single instruction:
//
//      getf_s  v, o, val       mov r9,[rcx+val]
//
// What is remembered (register_facts in x64_generator.h):
//      rax     the object of a slot, and whether it was checked for null
//      rcx     where the fields of a slot's object start (object + 16), or the number of an index slot
//      rdx     the object of a slot, or where the elements of an array slot start (array + 16)
//      and     "this array was checked at the index in rcx" - so a[i] = a[i] + x checks once
//
// WHEN IT IS FORGOTTEN. Forgetting is the default; nothing is kept unless it is known to be right:
//   - at an ENTRY POINT: a pc that can be reached other than by falling through from the instruction
//     before it - pc 0, every jump target, and a backward conditional jump's own pc (its safe point
//     comes back there);
//   - after every instruction that is not one of the short lists below (after_instruction) - calls,
//     anything that goes to C++, safe points, most of the older instruction forms;
//   - when a slot is written, everything known about that slot.
// The garbage collector never moves objects and only runs inside C++ calls, which forget everything.
//
// THE JUMP TABLE still has an entry for every instruction (the promise in x64_compiler.h). An
// instruction that relies on something remembered gets a small REBUILD STUB as its entry: it loads and
// checks what the instruction expects, then jumps in. No known path enters there; if a check in a stub
// fails it is `ud2` - a crash with a stack trace, never a wrong answer.
//
// LEFT OUT FOR NOW: functions with a `try` (the VM enters a handler in the middle of a run) and
// functions with BRH / IFE / IFNE (a computed jump can land anywhere).
//
// SWITCHES:
//      SHARP_X64_REG_TRACK=0       off, to compare
//      SHARP_X64_REG_TRACK=check   on, and every remembered value is compared with memory where it is
//                                  used (a difference is ud2): running the suite this way proves nothing
//                                  stale is ever used
// It is also off when homes_may_own_slots() says no - the debugger's switch: a debugger that changes a
// local in memory needs the next instruction to read it again.
//
// What rcx and rdx hold cannot go stale behind this code's back: an object never moves, its fields
// and elements are right behind its header (rcx and rdx are the object + 16), and an array never
// changes its length (growing one makes a new array).
//

#include "x64_generator.h"
#include <cstring>

using namespace asmjit;

namespace x64jit {

// ---------------------------------------------------------------------------------
// Which instructions are which
// ---------------------------------------------------------------------------------

/** the slot forms of objects and arrays: their code keeps `known` up to date itself (opcode/slot_forms.cpp) */
static bool is_object_slot_form(int op) {
    switch(op) {
        case Opcode::GETF_S: case Opcode::PUTF_S: case Opcode::GETOBJ_S: case Opcode::AGETOBJ_S:
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
        case Opcode::MOVOBJ_S: case Opcode::RETURNOBJ_S:
            return true;
        default:
            return false;
    }
}

/** the slot forms that compare and jump: they write no slot */
static bool is_slot_jump(int op) {
    return (op >= Opcode::JLT_S && op <= Opcode::DJNE_S) || (op >= Opcode::JLT_K && op <= Opcode::DJNE_K)
           || op == Opcode::JNZ_S || op == Opcode::JZ_S || op == Opcode::JNULL_S;
}

/** the number slot forms whose code uses no scratch register but rax (and xmm0, xmm1) */
static bool is_number_slot_form(int op) {
    switch(op) {
        case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S: case Opcode::OR_S: case Opcode::XOR_S:
        case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S:
        case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S:
        case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S: case Opcode::I2D_S:
        case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
        case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S:
        case Opcode::NOT_S: case Opcode::ISNULL_S:
            return true;
        default:
            return false;
    }
}

/**
 * The older forms that only change a local number in place (opcode/stack_and_locals.cpp): `i++` is
 * iaddl, `k = 1` is istorel. They use no scratch register - except a constant that goes into a decimal
 * home, which passes through rax.
 */
static bool is_local_number_write(int op) {
    return op == Opcode::IADDL || op == Opcode::ISUBL || op == Opcode::ISTOREL || op == Opcode::DISTOREL;
}

// ---------------------------------------------------------------------------------
// Turning it on, and where it must start from nothing
// ---------------------------------------------------------------------------------

void X64Generator::decide_tracking() {
    static const int wanted = [] {
        const char *text = getenv("SHARP_X64_REG_TRACK");
        if(text == nullptr) return 1;
        if(text[0] == '0') return 0;
        if(strcmp(text, "check") == 0) return 2;
        return 1;
    }();
    tracking = wanted;
    if(tracking == 0) return;

    if(!homes_may_own_slots()) { tracking = 0; return; }           // the debugger's switch
    if(function->tryCatchTable.size > 0) { tracking = 0; return; }   // handlers are entered mid-run

    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const int instruction = GET_OP(code[at]);
        if(instruction == Opcode::BRH || instruction == Opcode::IFE || instruction == Opcode::IFNE) {
            tracking = 0;                                               // a computed jump can land anywhere
            return;
        }
    }
}

/** enteredFromElsewhere[pc]: the instruction can be reached other than from the one before it */
void X64Generator::find_entry_points() {
    enteredFromElsewhere.assign((size_t)count + 1, false);
    enteredFromElsewhere[0] = true;

    auto mark = [&](Int target) {
        if(target >= 0 && target < count) enteredFromElsewhere[(size_t)target] = true;
    };

    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int instruction = GET_OP(word);

        if(instruction == Opcode::JMP || instruction == Opcode::JE || instruction == Opcode::JNE) {
            mark(GET_Da(word));
        } else if(instruction == Opcode::SKIP) {
            mark(at + instruction_length(instruction) + GET_Da(word));
        } else if(instruction == Opcode::SKPE || instruction == Opcode::SKNE) {
            mark(at + GET_Cb(word));
        } else if(is_slot_jump(instruction) && at + 1 < count) {
            const Int target = (int32_t)code[at + 1];
            mark(target);
            // a jump backwards has a safe point that comes back to the jump itself
            if(target <= at) enteredFromElsewhere[(size_t)at] = true;
        } else if(instruction == Opcode::JTAB_S && at + 2 < count) {
            // every jump of its table, and the instruction behind them
            const Int entries = (Int)(uint32_t)code[at + 2];
            for(Int i = 0; i <= entries; i++) mark(at + 3 + i);
        }
    }
}

// ---------------------------------------------------------------------------------
// Forgetting
// ---------------------------------------------------------------------------------

void X64Generator::forget_everything() {
    known = register_facts();
}

/** the object half of a slot was written: nothing about its old object is true any more */
void X64Generator::slot_object_changed(Int slot) {
    if(known.objectInRax == slot) { known.objectInRax = -1; known.raxObjectNotNull = false; }
    if(known.fieldsInRcx == slot) known.fieldsInRcx = -1;
    if(known.objectInRdx == slot) known.objectInRdx = -1;
    if(known.elementsInRdx == slot) { known.elementsInRdx = -1; known.checkedArray = -1; }
    if(known.checkedArray == slot) known.checkedArray = -1;
}

/** the number half of a slot was written: an index read from it is old */
void X64Generator::slot_number_changed(Int slot) {
    if(known.indexInRcx == slot) { known.indexInRcx = -1; known.checkedArray = -1; }
}

/** called after every instruction: forget what it may have changed */
void X64Generator::after_instruction() {
    if(op == Opcode::NOP || op == Opcode::JNULL_S) return;          // these touch no register
    if(is_object_slot_form(op)) return;                             // these kept `known` right themselves

    if(is_number_slot_form(op) || is_slot_jump(op)) {
        known.objectInRax = -1;                                     // rax may hold a number now
        known.raxObjectNotNull = false;
        if(!is_slot_jump(op)) slot_number_changed(triple1);         // (the slot it wrote)
        return;
    }
    if(is_local_number_write(op)) {                                 // writes slot `single`
        const bool throughRax = op == Opcode::DISTOREL || (op == Opcode::ISTOREL && decimal_home(single) >= 0);
        if(throughRax) {
            known.objectInRax = -1;
            known.raxObjectNotNull = false;
        }
        slot_number_changed(single);
        return;
    }
    if(op == Opcode::RETURNVAL_S) {                                 // writes slot 0, through rax
        known.objectInRax = -1;
        known.raxObjectNotNull = false;
        slot_number_changed(0);
        return;
    }
    if(op == Opcode::SIZEOF_S) {                                    // uses rax and rcx - and rdx unless it is an array by its type (c = 1) - writes triple1
        known.objectInRax = -1;
        known.raxObjectNotNull = false;
        known.fieldsInRcx = -1;
        known.indexInRcx = -1;
        if(triple3 != 1) {
            known.objectInRdx = -1;
            known.elementsInRdx = -1;
        }
        known.checkedArray = -1;
        slot_number_changed(triple1);
        return;
    }
    forget_everything();                                            // everything else
}

// ---------------------------------------------------------------------------------
// Using what is known
// ---------------------------------------------------------------------------------

/**
 * A register holding the slot's object: rax or rdx if one holds it already, else rax, loaded.
 * With mustNotBeNull, a null object goes to the null exception, as slot_object_or_throw does.
 */
x86::Gp X64Generator::object_of_slot(Int slot, bool mustNotBeNull) {
    auto null_check = [&](const x86::Gp &reg) {
        a.test(reg, reg);
        a.jz(request_slow_path(slow_null, pc));
        slowPaths.back().objectSlot = slot;
    };

    if(known.objectInRax == slot) {
        if(tracking == 2) verify_object(rax, slot);
        if(mustNotBeNull && !known.raxObjectNotNull) {
            null_check(rax);
            known.raxObjectNotNull = true;
        }
        return rax;
    }
    if(known.objectInRdx == slot) {
        if(tracking == 2) verify_object(rdx, slot);
        if(mustNotBeNull) null_check(rdx);
        return rdx;
    }

    a.mov(rax, local_object(slot));
    if(mustNotBeNull) null_check(rax);
    known.objectInRax = slot;
    known.raxObjectNotNull = mustNotBeNull;
    return rax;
}

/** rcx = where the fields of the slot's object start: the object + 16 (a null object goes to the null exception) */
x86::Gp X64Generator::fields_of_slot(Int slot) {
    if(known.fieldsInRcx == slot) {
        if(tracking == 2) verify_fields(slot);
        return rcx;
    }
    x86::Gp object = object_of_slot(slot, true);
    a.lea(rcx, x86::qword_ptr(object, OBJECT_DATA_OFFSET));   // (no load: the fields are right behind the header)
    known.fieldsInRcx = slot;
    known.indexInRcx = -1;              // rcx held that before
    known.checkedArray = -1;
    return rcx;
}

// ---------------------------------------------------------------------------------
// SHARP_X64_REG_TRACK=check: compare every remembered value with memory where it is used
// ---------------------------------------------------------------------------------

void X64Generator::verify_object(const x86::Gp &reg, Int slot) {
    a.cmp(reg, local_object(slot));
    a.jne(factWasWrong);
}

void X64Generator::verify_fields(Int slot) {
    a.push(rax);
    a.mov(rax, local_object(slot));
    a.add(rax, OBJECT_DATA_OFFSET);
    a.cmp(rcx, rax);
    a.pop(rax);                         // (pop leaves the flags alone)
    a.jne(factWasWrong);
}

void X64Generator::verify_elements(Int array, bool alsoTheIndex) {
    a.push(rax);
    a.mov(rax, local_object(array));
    a.add(rax, OBJECT_DATA_OFFSET);
    a.cmp(rdx, rax);
    a.pop(rax);
    a.jne(factWasWrong);
    if(alsoTheIndex) {                  // the index is still inside the array
        a.push(rax);
        a.mov(rax, local_object(array));
        a.mov(x86::eax, x86::dword_ptr(rax, OBJECT_COUNT_OFFSET));
        a.cmp(rcx, rax);
        a.pop(rax);
        a.jae(factWasWrong);
    }
}

void X64Generator::verify_index(Int slot) {
    a.emit(x86::Inst::kIdCmp, rcx, slot_operand(slot));
    a.jne(factWasWrong);
}

// ---------------------------------------------------------------------------------
// Rebuild stubs: the jump table's way into an instruction that relies on what is known
// ---------------------------------------------------------------------------------

/**
 * For every instruction that starts with something known, the jump table gets a stub that loads it
 * from memory - checked: an object that should not be null, an index that should be inside its array -
 * and then jumps into the instruction. Entered from dispatch, so the homes are loaded. rdx first, then
 * rcx, then rax: the stub uses rax as scratch until its own value goes in last.
 */
void X64Generator::emit_rebuild_stubs() {
    tableEntries.assign((size_t)count, Label());
    for(Int at = 0; at < count; at++) {
        if(!starts[(size_t)at]) continue;
        tableEntries[(size_t)at] = labels[(size_t)at];
        if(tracking == 0 || !knownAtStart[(size_t)at].knows_anything()) continue;

        const register_facts &f = knownAtStart[(size_t)at];
        Label stub = a.newLabel();
        tableEntries[(size_t)at] = stub;
        a.bind(stub);

        if(f.elementsInRdx >= 0) {
            a.mov(rdx, local_object(f.elementsInRdx));
            a.test(rdx, rdx);
            a.jz(factWasWrong);
            if(f.checkedArray >= 0 && f.indexInRcx >= 0) {
                a.emit(x86::Inst::kIdMov, rcx, slot_operand(f.indexInRcx));
                a.mov(x86::eax, x86::dword_ptr(rdx, OBJECT_COUNT_OFFSET));
                a.cmp(rcx, rax);
                a.jae(factWasWrong);
            }
            a.add(rdx, OBJECT_DATA_OFFSET);     // the elements: right behind the header
        } else if(f.objectInRdx >= 0) {
            a.mov(rdx, local_object(f.objectInRdx));
        }

        if(f.fieldsInRcx >= 0) {
            a.mov(rcx, local_object(f.fieldsInRcx));
            a.test(rcx, rcx);
            a.jz(factWasWrong);
            a.add(rcx, OBJECT_DATA_OFFSET);
        } else if(f.indexInRcx >= 0) {
            a.emit(x86::Inst::kIdMov, rcx, slot_operand(f.indexInRcx));
        }

        if(f.objectInRax >= 0) {
            a.mov(rax, local_object(f.objectInRax));
            if(f.raxObjectNotNull) {
                a.test(rax, rax);
                a.jz(factWasWrong);
            }
        }
        a.jmp(labels[(size_t)at]);
    }
}

} // namespace x64jit
