//
// The code generator's own part: walking the bytecode, decoding an instruction,
// and the building blocks the sections/ and opcode/ files are written with.
// See x64_generator.h for the map of the whole JIT and for REGISTER MODE /
// MEMORY MODE, which most of the functions here are about.
//

#include "x64_generator.h"
#include <cstring>
#include <algorithm>

using namespace asmjit;

static_assert(sizeof(stack_item) == 16, "x64 jit: a stack slot is 16 bytes");
static_assert(sizeof(object) == 8, "x64 jit: an object slot is 8 bytes");
static_assert(sizeof(vm_cell) == 8, "x64 jit: a VM number is 8 bytes");

namespace x64jit {

int instruction_length(int op) {
    return ::instruction_length(op);     // the one list: opcode/opcode.h
}

uint64_t bits_of(double value) {
    uint64_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

X64Generator::X64Generator(x86::Assembler &assembler, sharp_function *fn, jit_compiled_function *out)
    : count(fn->bytecodeSize), a(assembler), function(fn), record(out), code(fn->bytecode) {}

// ---------------------------------------------------------------------------------
// The whole function
// ---------------------------------------------------------------------------------

/**
 * The layout of a compiled function:
 *
 *      entry                       sections/entry.cpp
 *      instruction 0               opcode/...
 *      instruction 1
 *      ...
 *      slow paths                  sections/slow_paths.cpp
 *      resume check + dispatch     sections/dispatch.cpp
 *      exception                   sections/exception.cpp
 *      exits + epilogue            sections/exits.cpp
 */
#ifdef SHARP_DEBUG_VM
/**
 * THE DEBUG VM, FOR MEASURING: every bytecode instruction counts itself.
 *
 *      SHARP_JIT_COUNT=<file> sharp --debug program
 *
 * puts, in front of the machine code of each instruction,
 *
 *      counts[this instruction's number]++;        // (the flags and rax are kept: the instruction may rely on either)
 *
 * and writes `<number> <times>` for every instruction that ran to the file when the program ends. Together with the
 * samples the code map gives (SHARP_JIT_MAP, x64_compiler.cpp) that is what ONE instruction of a kind costs. The
 * program runs slower with it - it is for counting, not for timing - and not at all slower without the variable.
 * (Threads count into the same numbers without a lock: with several running, a few counts are lost.)
 */
void X64Generator::count_instruction() {
    static uint64_t counts[256];
    static const char *path = getenv("SHARP_JIT_COUNT");
    static const bool counting = path != nullptr && (atexit([] {
        if(FILE *out = fopen(getenv("SHARP_JIT_COUNT"), "w")) {
            for(int i = 0; i < 256; i++) if(counts[i] != 0) fprintf(out, "%d %llu\n", i, (unsigned long long) counts[i]);
            fclose(out);
        }
    }), true);
    if(!counting) return;
    a.pushfq();
    a.push(rax);
    a.mov(rax, (uint64_t) &counts[op & 255]);
    a.inc(x86::qword_ptr(rax));
    a.pop(rax);
    a.popfq();
}
#endif // SHARP_DEBUG_VM

bool X64Generator::generate() {
    // where the instructions start (a two word instruction's second word is not one)
    starts.assign(count, false);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at])))
        starts[at] = true;

    labels.resize(count);
    for(Int at = 0; at < count; at++)
        labels[at] = a.newLabel();
    returnsHere.assign((size_t)count, Label());
    find_proven_elements();
    // [LOOP-ALIGN] where a loop begins: the target of a jump back (the same walk as pick_slot_homes' loop depths)
    loopHead.assign((size_t)count + 1, false);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int o = GET_OP(word);
        Int target = -1;
        if(o == Opcode::JMP || o == Opcode::JE || o == Opcode::JNE) target = GET_Da(word);
        else if(((o >= Opcode::JLT_S && o <= Opcode::DJNE_S) || o == Opcode::JNZ_S || o == Opcode::JZ_S || o == Opcode::JNULL_S
                 || (o >= Opcode::JLT_K && o <= Opcode::DJNE_K)) && at + 1 < count) target = (int32_t)code[at + 1];
        if(target >= 0 && target <= at) loopHead[(size_t)target] = true;
    }

    directEntry = a.newLabel();
    doorEntry = a.newLabel();
    resumeEntry = a.newLabel();
    resumeCheck = a.newLabel();
    dispatch = a.newLabel();
    exception = a.newLabel();
    exitSwitch = a.newLabel();
    exitKill = a.newLabel();
    leave = a.newLabel();
    epilogue = a.newLabel();
    decline = a.newLabel();
    resumeFromRegisters = a.newLabel();
    declineFromRegisters = a.newLabel();
    callNotFinished = a.newLabel();
    fillFrames = a.newLabel();
    fallBackEntry = a.newLabel();
    toOptimized = a.newLabel();

    // FOR MEASURING: SHARP_X64_SHIFT=n puts n nops in front of everything, so every loop of the function lands n bytes further on
    // (where a loop lies in the fetch lines changes its speed by up to 20 %, whatever the code is: compare the average of several shifts)
    // (the debug VM: sharp --debug)
    static const int shift = DEBUG_VM_SETTING("SHARP_X64_SHIFT") ? atoi(DEBUG_VM_SETTING("SHARP_X64_SHIFT")) : 0;
    for(int i = 0; i < shift; i++) a.nop();
    pick_slot_homes();
    decide_tracking();                         // [REG-TRACK] register_tracking.cpp
    factWasWrong = a.newLabel();
    if(tracking != 0) {
        find_entry_points();
        knownAtStart.assign((size_t)count, register_facts());
    }
    emit_entry();

    inInstructions = true;
    for(pc = 0; pc < count; pc = next) {
        decode();
        if(tracking != 0) {
            // an instruction that can be reached from elsewhere starts knowing nothing
            if(enteredFromElsewhere[(size_t)pc]) forget_everything();
            knownAtStart[(size_t)pc] = known;
        }
        // [LOOP-ALIGN] a loop that begins in the middle of a fetch line runs slower than the same code that does not (measured: the
        // same machine code, 0.37 and 0.73 ns an element); the few nops in front are run once, on the way in
        if(loopHead[(size_t)pc] && loop_alignment() > 0) a.align(asmjit::AlignMode::kCode, (uint32_t)loop_alignment());
        a.bind(labels[pc]);
#ifdef SHARP_DEBUG_VM
        count_instruction();
#endif
        if(!emit_instruction())
            return false;
        if(tracking != 0) after_instruction();
    }

    inInstructions = false;
    record->leavesRegisterMode = leavesRegisterMode;     // [LAZY-RECORD] what callers compiled after this go by (direct_call)

    // running off the end of the bytecode cannot happen in a well formed
    // function (it ends in RET); if it does, hand back to the interpreter
    a.jmp(declineFromRegisters);

    emit_rebuild_stubs();                       // (every jump table entry; a stub where one is needed)
    a.bind(factWasWrong);
    a.ud2();

    emit_slow_paths();
    emit_dispatch();
    emit_exception();
    emit_exits();
    emit_fill_frames();
    return true;
}

/**
 * [PROVEN-ELEMENT] Which element instructions follow a PROVEN_ELEMENT nop (opcode.h). The nop must be an instruction
 * of its own - not the second word of one, and not a number of a VTAB_S table, which sits in the same bits.
 */
void X64Generator::find_proven_elements() {
    provenElement.assign((size_t)count + 1, false);
    if(unchecked_mode() == 0) return;
    std::vector<bool> tableWord((size_t)count + 1, false);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        if(GET_OP(code[at]) != Opcode::VTAB_S || at + 4 >= count) continue;
        const Int entries = (Int)(uint32_t)code[at + 3];
        for(Int i = 0; i < entries && at + 5 + i < count; i++) tableWord[(size_t)(at + 5 + i)] = true;
    }
    for(Int at = 1; at < count; at++) {
        if(!starts[(size_t)at] || !starts[(size_t)(at - 1)] || tableWord[(size_t)(at - 1)]) continue;
        const int o = GET_OP(code[at]);
        if(o < Opcode::ALOAD8_S || o > Opcode::ASTORE64_S) continue;
        const uint32_t before = (uint32_t)code[at - 1];
        if(GET_OP(before) == Opcode::NOP && (before >> 8) == Opcode::PROVEN_ELEMENT) provenElement[(size_t)at] = true;
    }
}

int X64Generator::loop_alignment() {
    static const int bytes = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_X64_LOOP_ALIGN");
        return text == nullptr ? 0 : atoi(text);
    }();
    return bytes;
}

int X64Generator::unchecked_mode() {
    static const int mode = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_X64_UNCHECKED");
        if(text == nullptr) return 1;
        if(text[0] == '0') return 0;
        if(text[0] == 'c') return 2;
        return 1;
    }();
    return mode;
}

/** take the instruction at `pc` apart (the interpreter's single_arg, dual_arg1 ... macros) */
void X64Generator::decode() {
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
bool X64Generator::emit_instruction() {
    emit_result (X64Generator::*kinds[])() = {
        &X64Generator::emit_integer_math,
        &X64Generator::emit_decimal_math,
        &X64Generator::emit_stack_and_locals,
        &X64Generator::emit_objects,
        &X64Generator::emit_fields_and_arrays,
        &X64Generator::emit_allocation,
        &X64Generator::emit_casts_and_locks,
        &X64Generator::emit_control_flow,
        &X64Generator::emit_calls,
        &X64Generator::emit_console,
        &X64Generator::emit_slot_forms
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
// VM registers: homes, and the two modes
// ---------------------------------------------------------------------------------

bool X64Generator::has_cpu_register(Int vmRegister) {
    if(!vmRegistersAtHome) return false;            // [SIX-HOMES] this function keeps them in the array
    for(int i = 0; i < HOME_COUNT; i++)
        if(HOME_VM_REGISTER[i] == vmRegister) return true;
    return false;
}

x86::Gp X64Generator::cpu_register_of(Int vmRegister) {
    for(int i = 0; i < HOME_COUNT; i++)
        if(HOME_VM_REGISTER[i] == vmRegister) return HOME_CPU_REGISTER[i];
    return x86::Gp();   // not reached when has_cpu_register() was asked first
}

x86::Mem X64Generator::vm_register_in_memory(Int vmRegister) {
    return x86::qword_ptr(REGS, (int32_t)(vmRegister * 8));
}

/** the operand of an instruction that takes "register or memory" (a.emit(...)) */
Operand X64Generator::vm_register(Int vmRegister) {
    if(has_cpu_register(vmRegister)) return cpu_register_of(vmRegister);
    return vm_register_in_memory(vmRegister);
}

/**
 * The value of a VM register in a CPU register, to read it: its home when it
 * has one (nothing is emitted), otherwise it is loaded into `scratch`.
 * Do not write to the result - use store_vm_register().
 */
x86::Gp X64Generator::vm_register_value(Int vmRegister, const x86::Gp &scratch) {
    if(has_cpu_register(vmRegister)) return cpu_register_of(vmRegister);
    a.mov(scratch, vm_register_in_memory(vmRegister));
    return scratch;
}

void X64Generator::load_vm_register(const x86::Gp &to, Int vmRegister) {
    if(has_cpu_register(vmRegister)) a.mov(to, cpu_register_of(vmRegister));
    else a.mov(to, vm_register_in_memory(vmRegister));
}

void X64Generator::store_vm_register(Int vmRegister, const x86::Gp &from) {
    if(has_cpu_register(vmRegister)) {
        if(cpu_register_of(vmRegister).id() != from.id()) a.mov(cpu_register_of(vmRegister), from);
    }
    else a.mov(vm_register_in_memory(vmRegister), from);
}

void X64Generator::store_vm_register_constant(Int vmRegister, uint64_t bits) {
    if(has_cpu_register(vmRegister)) {
        if(bits == 0) a.xor_(cpu_register_of(vmRegister).r32(), cpu_register_of(vmRegister).r32());
        else a.mov(cpu_register_of(vmRegister), bits);
    } else if((int64_t)bits == (int64_t)(int32_t)bits) {
        a.mov(vm_register_in_memory(vmRegister), (int32_t)bits);      // sign-extended to 64 bits
    } else {
        a.mov(rax, bits);
        a.mov(vm_register_in_memory(vmRegister), rax);
    }
}

/** the decimal in a VM register, in `scratch` (the bits move, nothing is converted) */
x86::Xmm X64Generator::vm_register_decimal(Int vmRegister, const x86::Xmm &scratch) {
    if(has_cpu_register(vmRegister)) a.movq(scratch, cpu_register_of(vmRegister));
    else a.movsd(scratch, vm_register_in_memory(vmRegister));
    return scratch;
}

void X64Generator::store_vm_register_decimal(Int vmRegister, const x86::Xmm &from) {
    if(has_cpu_register(vmRegister)) a.movq(cpu_register_of(vmRegister), from);
    else a.movsd(vm_register_in_memory(vmRegister), from);
}

void X64Generator::save_vm_registers() {
    if(!vmRegistersAtHome) return;                  // [SIX-HOMES] the array is where they are
    for(int i = 0; i < HOME_COUNT; i++)
        a.mov(vm_register_in_memory(HOME_VM_REGISTER[i]), HOME_CPU_REGISTER[i]);
}

/**
 * [HOMES-OWN] [LAZY-STATE] register mode -> memory mode from instruction code: the frame (the homes
 * written back), the register array and the fiber's idea of what runs made right for C++
 */
void X64Generator::enter_memory_mode() {
    if(inInstructions) leavesRegisterMode = true;   // [LAZY-RECORD] (a slow path does not count: it is the rare way)
    flush_slot_homes();
    save_vm_registers();
    save_frame_state();
}

// ---------------------------------------------------------------------------------
// WHAT RUNS, IN REGISTERS ONLY: the lazy frame state (tag [LAZY-STATE])
//
// The fiber says which function runs and where its frame is: task->current, task->rom, task->fp,
// task->sp (and task->pc), and how deep the call is: task->callFramePtr, task->calls. The
// interpreter keeps them right after every instruction. A direct call (opcode/direct_calls.cpp)
// used to write all of them on the way in and again on the way back - a dozen stores a call that
// nobody read, since machine code has fp and sp in registers and knows its own function; and the
// two counters, added to in memory by every call and taken from by every return, made each call
// wait for the one before it.
//
// So, like the slot homes: WHILE MACHINE CODE RUNS IN REGISTER MODE THE FIBER'S current / rom /
// fp / sp / pc / callFramePtr / calls ARE BEHIND, and they are written the moment anything else
// can look - enter_memory_mode(), the one way from an instruction to C++, to a memory mode
// section, to a slow path. task->pc is set next to it by whoever knows the instruction
// (set_current_instruction).
//
// How deep the call is, is kept in the machine frame (FRAME_INDEX): the caller hands it over in
// rcx at a direct call (its own + 1), the C++ door takes it from the fiber. task->calls is always
// callFramePtr + 2 while a function runs (the first function of a fiber has no record: -1 and 1).
//
// THE LIST OF CALLERS IS BEHIND TOO (tag [LAZY-RECORD]). A direct call used to write the frame
// record of its caller (task->frames: five fields, about fifteen instructions) - for a list that
// is only read when C++ pops a frame, for a stack trace, by an exception going up and when a
// fiber is continued. A direct call writes nothing now. What the record would say is still there:
//
//      which call it was       the machine call left the address it returns to in the callee's
//                              machine frame, and the seven bytes there are the call site's mark
//                              (call_site_mark, opcode/direct_calls.cpp): a number that names the
//                              calling function and the instruction
//      the caller's fp and sp  the callee's fp, the callee's fpOffset and spOffset, and the distance
//                              the caller keeps in its machine frame (FRAME_FP_BELOW_SP)
//
// Every machine frame says whether the record of its caller is written (FRAME_RECORDED): a function
// that C++ entered starts with 1 (prepare_method wrote it), one that a direct call entered with 0.
// save_frame_state - the one way out of register mode - looks at its own: at 0 it has the records
// written, from its own frame up to the first frame that says 1 (fillFrames, opcode/direct_calls.cpp).
// So whenever anything but machine code in register mode can look, the list is complete, as it
// always was; and a frame's record is written at most once, however often its function leaves
// register mode. (A call whose record is sure to be read still writes it itself: direct_call.)
//
// (Keeps every register: rax and rcx carry values into some slow paths and into the computed jump.
//  withCallDepth = false: where there is no machine frame of the body - the C++ door.)
// ---------------------------------------------------------------------------------
void X64Generator::save_frame_state(bool withCallDepth) {
    a.push(rax);
    a.mov(rax, (uint64_t)function);
    a.mov(fiber_field(offsetof(fiber, current)), rax);
    a.mov(rax, (uint64_t)code);
    a.mov(fiber_field(offsetof(fiber, rom)), rax);
    if(withCallDepth) {
        a.movsxd(rax, x86::dword_ptr(x86::rsp, FRAME_INDEX + 8));  // (+ 8: the push above; the place is the low half)
        a.mov(fiber_field(offsetof(fiber, callFramePtr)), rax);
        a.add(rax, 2);
        a.mov(fiber_field(offsetof(fiber, calls)), rax);
    }
    a.pop(rax);
    a.mov(fiber_field(offsetof(fiber, fp)), FP);
    a.mov(fiber_field(offsetof(fiber, sp)), SP);
    if(withCallDepth) {
        // [LAZY-RECORD] our caller's record, and those above it that are not written yet
        Label recorded = a.newLabel();
        a.cmp(x86::dword_ptr(x86::rsp, FRAME_RECORDED), 0);
        a.jne(recorded);
        a.call(fillFrames);
        a.bind(recorded);
    }
}

// (fillFrames itself: emit_fill_frames, opcode/direct_calls.cpp)

void X64Generator::load_vm_registers() {
    load_vm_registers_only();
    load_slot_homes();          // C++ ran: it is free to use their registers
}

void X64Generator::load_vm_registers_only() {
    if(!vmRegistersAtHome) return;                  // [SIX-HOMES] the array is where they are
    for(int i = 0; i < HOME_COUNT; i++)
        a.mov(HOME_CPU_REGISTER[i], vm_register_in_memory(HOME_VM_REGISTER[i]));
}

// ---------------------------------------------------------------------------------
// SIX WHOLE NUMBERS: a function that takes rsi and rdi for its own numbers (tag [SIX-HOMES])
//
// Four registers for a function's whole numbers are not many: the loop of a checksum keeps eight
// numbers going, a loop over a table in two dimensions six. rsi and rdi hold the VM registers ebx
// and cmt - which code built with -O hardly uses inside a loop, since its numbers live in slots.
// So a function whose loops have more than four busy whole numbers (pick_slot_homes decides) keeps
// ITS ebx and cmt in the register array, like the other eight VM registers, and has six homes:
//
//      r8 r9 r10 r11 rsi rdi
//
// Every compiled function still agrees on where ebx and cmt are AT THE BORDER between two of
// them - in rsi and rdi (opcode/direct_calls.cpp: nothing is passed, a result in ebx is simply
// still there). Such a function therefore
//
//      - at its direct door writes rsi and rdi to the array            (from_agreed_registers)
//      - before a direct call loads them from the array, and writes them back when the callee
//        returns                                                       (to_ / from_agreed_registers)
//      - before it returns loads them from the array                   (to_agreed_registers; the
//        exits that leave in memory mode load them for every function: load_agreed_registers)
//
// - two loads or two stores at each, where its numbers are written back and read again anyway.
// Everything else needs no change: C++ is only ever called in memory mode, with every home
// written back first, and its arguments are taken from memory - rsi and rdi are free there,
// as they were when they held VM registers.
//
// SHARP_X64_SIX_HOMES=0 in the environment: four homes for every function (to compare).
// ---------------------------------------------------------------------------------
void X64Generator::load_agreed_registers() {
    for(int i = 0; i < HOME_COUNT; i++)
        a.mov(HOME_CPU_REGISTER[i], vm_register_in_memory(HOME_VM_REGISTER[i]));
}

void X64Generator::to_agreed_registers() {
    if(!vmRegistersAtHome) load_agreed_registers();
}

void X64Generator::from_agreed_registers() {
    if(vmRegistersAtHome) return;
    for(int i = 0; i < HOME_COUNT; i++)
        a.mov(vm_register_in_memory(HOME_VM_REGISTER[i]), HOME_CPU_REGISTER[i]);
}

// ---------------------------------------------------------------------------------
// LOCAL NUMBERS IN CPU REGISTERS: the slot homes
//
// The numbers of a function live in its frame slots, (fp+n)->var. The slots it uses most - found
// by pick_slot_homes(), inner loops first - get a CPU register each for as long as the function's
// machine code runs:
//
//      r8 r9 r10 r11           four slots used as whole numbers (rsi, rdi: six, see below)
//      xmm2 .. xmm11          ten slots used as decimals (on Windows xmm6 .. xmm11 are saved by the C++ door: [TEN-DECIMALS])
//
// THE HOME OWNS THE NUMBER while the function's machine code runs: a write goes to the home only
// (store_slot, store_slot_decimal, store_slot_constant), and the slot in memory is behind until
// the homes are written back. A loop then neither reads nor writes `i` and `total` in memory.
//
// The homes are WRITTEN BACK (flush_slot_homes) wherever anything else may read the frame - that
// is, wherever the code leaves register mode or the frame:
//      - before C++ runs: enter_memory_mode(), which prepare_runtime_call() and every other way from
//        an instruction to C++ use, and the start of every slow path
//      - before a direct call (the callee uses the same registers), and at RET (the caller reads
//        the result in slot 0 from memory)
//      - before the computed jump (dispatch loads the homes from memory) and before declining
// So whatever reads the frame - C++, the collector, a handler, the interpreter after a decline,
// the function continued after a context switch - finds memory right: a compiled function never
// has to be continued by the interpreter in the middle of a stretch the homes own.
// An instruction that reads or changes a slot IN MEMORY (the older register forms: addl, ipushl
// ...) writes that slot's home back first (flush_slot_home) and reads the home again after
// (sync_slot_home).
//
// The homes are read again (load_slot_homes) whenever memory may have changed behind them or the
// registers were given away:
//      - after C++ ran: load_vm_registers(), which every return to register mode goes through
//      - when fp is loaded: load_stack_registers() (the stack moved, another frame ran)
//      - at the direct door, and after a direct call comes back (the callee has homes of its own
//        in the same registers) - before anything else, so a home is never written back with the
//        callee's number in it
//
// SHARP_X64_WRITE_THROUGH=1 in the environment: every write goes to memory as well, and nothing
// is written back - the way it was before the homes owned the numbers (to compare).
//
// FOR A DEBUGGER (sdb running compiled code - not built yet, read this first). While the homes own
// the numbers, the frame in memory is RIGHT ONLY at the write-back points listed above, not after
// every instruction: a debugger that stops at an instruction in the middle of a loop and reads a
// local from the frame would see an old value, and one that changes a local in memory would have
// the change overwritten by the next write-back. The one switch is homes_may_own_slots() (below):
// when it answers false for a function, that function is compiled the old way - every write goes
// to memory too, every write-back emits nothing - so memory is right after EVERY instruction, as
// the interpreter keeps it. A debugger that compiles code must make it answer false (a session
// flag, set before anything is compiled), or write the homes back itself at every stop.
// Every place that depends on the homes owning the numbers carries the tag [HOMES-OWN]:
//      grep -rn "HOMES-OWN" runtime/jit/x64
// Register tracking (register_tracking.cpp, tag [REG-TRACK]) also remembers, from one instruction
// to the next, an object, its fields or a checked element it already has in rax/rcx/rdx - so a
// local a debugger changes in memory between two instructions could go unnoticed. It is off
// whenever homes_may_own_slots() answers false, so the same one switch covers both.
//
// A slot is 64 bits that are a whole number or a decimal; a home holds the bits either way, the
// kind only decides which register is the cheaper one. A function with an instruction that writes
// a slot's number through sp or the fiber's stack (smovr, isadd, disadd, mov_abs: asm blocks) has
// no homes at all: such a write could be to one of its own slots.
//
// SHARP_X64_SLOT_HOMES=0 in the environment: no homes (to compare).
// ---------------------------------------------------------------------------------

static const x86::Gp WHOLE_HOME[MOST_WHOLE_HOMES] = { x86::r8, x86::r9, x86::r10, x86::r11, x86::rsi, x86::rdi };
static const x86::Xmm DECIMAL_HOME[10] = { x86::xmm2, x86::xmm3, x86::xmm4, x86::xmm5, x86::xmm6, x86::xmm7,
                                             x86::xmm8, x86::xmm9, x86::xmm10, x86::xmm11 };

int X64Generator::whole_home(Int slot) {
    for(int i = 0; i < wholeHomeCount; i++) if(wholeHomes[i] == slot) return i;
    return -1;
}

int X64Generator::decimal_home(Int slot) {
    for(int i = 0; i < decimalHomeCount; i++) if(decimalHomes[i] == slot) return i;
    return -1;
}

x86::Gp X64Generator::whole_home_register(int home) { return WHOLE_HOME[home]; }
x86::Xmm X64Generator::decimal_home_register(int home) { return DECIMAL_HOME[home]; }

int X64Generator::ref_home(Int slot) {
    for(int i = 0; i < refHomeCount; i++) if(refHomes[i] == slot) return i;
    return -1;
}

x86::Gp X64Generator::ref_home_register(int home) { return WHOLE_HOME[wholeHomeCount + home]; }

void X64Generator::store_object(Int slot, const x86::Gp &from) {
    a.mov(local_object(slot), from);
    int home = ref_home(slot);
    if(home >= 0 && ref_home_register(home).id() != from.id()) a.mov(ref_home_register(home), from);
}

void X64Generator::load_slot_homes() {
    for(int i = 0; i < refHomeCount; i++) a.mov(ref_home_register(i), local_object(refHomes[i]));
    for(int i = 0; i < wholeHomeCount; i++) a.mov(WHOLE_HOME[i], local_number(wholeHomes[i]));
    for(int i = 0; i < decimalHomeCount; i++) a.movsd(DECIMAL_HOME[i], local_number(decimalHomes[i]));
}

/**
 * At the two doors of a fresh call: only the parameters have a value - they are the slots up to
 * fpOffset, which the caller filled (fp = sp - fpOffset, prepare_method()). Every other slot of
 * the new frame holds what an earlier call left there, and the function writes it before it reads
 * it; its home is not loaded.
 */
void X64Generator::load_parameter_homes() {
    for(int i = 0; i < refHomeCount; i++)
        if(refHomes[i] <= function->fpOffset) a.mov(ref_home_register(i), local_object(refHomes[i]));
    for(int i = 0; i < wholeHomeCount; i++)
        if(wholeHomes[i] <= function->fpOffset) a.mov(WHOLE_HOME[i], local_number(wholeHomes[i]));
    for(int i = 0; i < decimalHomeCount; i++)
        if(decimalHomes[i] <= function->fpOffset) a.movsd(DECIMAL_HOME[i], local_number(decimalHomes[i]));
}

void X64Generator::sync_slot_home(Int slot) {
    int reference = ref_home(slot);
    if(reference >= 0) a.mov(ref_home_register(reference), local_object(slot));
    int home = whole_home(slot);
    if(home >= 0) a.mov(WHOLE_HOME[home], local_number(slot));
    home = decimal_home(slot);
    if(home >= 0) a.movsd(DECIMAL_HOME[home], local_number(slot));
}

/**
 * [HOMES-OWN] May the slot homes own their numbers in the code compiled now? THE switch a debugger
 * turns off (see FOR A DEBUGGER above): false = the old way, memory right after every instruction.
 * Today only the environment decides: SHARP_X64_WRITE_THROUGH=1 is false.
 */
bool X64Generator::homes_may_own_slots() {
    static const bool writeThrough = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_X64_WRITE_THROUGH");
        return text != nullptr && text[0] == '1';
    }();
    return !writeThrough;
}

// [HOMES-OWN] the write-backs: they emit nothing when the homes do not own the numbers
void X64Generator::flush_slot_homes() {
    if(!homesOwnSlots) return;
    for(int i = 0; i < wholeHomeCount; i++) a.mov(local_number(wholeHomes[i]), WHOLE_HOME[i]);
    for(int i = 0; i < decimalHomeCount; i++) a.movsd(local_number(decimalHomes[i]), DECIMAL_HOME[i]);
}

void X64Generator::flush_slot_home(Int slot) {
    if(!homesOwnSlots) return;
    int home = whole_home(slot);
    if(home >= 0) a.mov(local_number(slot), WHOLE_HOME[home]);
    home = decimal_home(slot);
    if(home >= 0) a.movsd(local_number(slot), DECIMAL_HOME[home]);
}

void X64Generator::write_through(Int slot, const x86::Gp &home) {
    if(!homesOwnSlots) a.mov(local_number(slot), home);
}

x86::Gp X64Generator::slot_in_register(Int slot, const x86::Gp &scratch) {
    int home = whole_home(slot);
    if(home >= 0) return WHOLE_HOME[home];
    // a slot with a decimal home: its bits from there, not from memory - the value was written a
    // moment ago as a rule, and a load that has to wait for that store holds up everything after it
    home = decimal_home(slot);
    if(home >= 0) a.movq(scratch, DECIMAL_HOME[home]);
    else a.mov(scratch, local_number(slot));
    return scratch;
}

Operand X64Generator::slot_operand(Int slot) {
    int home = whole_home(slot);
    if(home >= 0) return WHOLE_HOME[home];
    flush_slot_home(slot);          // [HOMES-OWN] a decimal home: memory is behind it (a store the read that follows waits for)
    return local_number(slot);
}

x86::Xmm X64Generator::slot_in_decimal_register(Int slot, const x86::Xmm &scratch) {
    int home = decimal_home(slot);
    if(home >= 0) return DECIMAL_HOME[home];
    home = whole_home(slot);                    // (the same the other way round)
    if(home >= 0) a.movq(scratch, WHOLE_HOME[home]);
    else a.movsd(scratch, local_number(slot));
    return scratch;
}

Operand X64Generator::slot_decimal_operand(Int slot) {
    int home = decimal_home(slot);
    if(home >= 0) return DECIMAL_HOME[home];
    flush_slot_home(slot);          // [HOMES-OWN] (the same, the other way round)
    return local_number(slot);
}

/**
 * The register to compute the result for `slot` in: the slot's own home, so that it is not
 * computed in rax and moved - or rax when the slot has none. `unlessSlot`: an operand that is
 * still to be read AFTER the result register is first written (the right side of `d = a op b`);
 * when that is the same slot, its home cannot be written yet, and rax it is.
 */
x86::Gp X64Generator::whole_result_register(Int slot, Int unlessSlot) {
    int home = whole_home(slot);
    return home >= 0 && slot != unlessSlot ? WHOLE_HOME[home] : rax;
}

x86::Xmm X64Generator::decimal_result_register(Int slot, Int unlessSlot) {
    int home = decimal_home(slot);
    return home >= 0 && slot != unlessSlot ? DECIMAL_HOME[home] : xmm0;
}

// [HOMES-OWN] the three stores: a slot with a home is written in the home only (memory too when the homes do not own the numbers)
void X64Generator::store_slot(Int slot, const x86::Gp &from) {
    int whole = whole_home(slot), decimal = decimal_home(slot);
    if(!homesOwnSlots || (whole < 0 && decimal < 0)) a.mov(local_number(slot), from);
    if(whole >= 0 && WHOLE_HOME[whole].id() != from.id()) a.mov(WHOLE_HOME[whole], from);
    if(decimal >= 0) a.movq(DECIMAL_HOME[decimal], from);
}

void X64Generator::store_slot_decimal(Int slot, const x86::Xmm &from) {
    int whole = whole_home(slot), decimal = decimal_home(slot);
    if(!homesOwnSlots || (whole < 0 && decimal < 0)) a.movsd(local_number(slot), from);
    if(decimal >= 0 && DECIMAL_HOME[decimal].id() != from.id()) a.movaps(DECIMAL_HOME[decimal], from);
    if(whole >= 0) a.movq(WHOLE_HOME[whole], from);
}

void X64Generator::store_slot_constant(Int slot, uint64_t bits) {
    int whole = whole_home(slot), decimal = decimal_home(slot);
    if(homesOwnSlots && (whole >= 0 || decimal >= 0)) {         // the home only
        if(whole >= 0) {
            if(bits == 0) a.xor_(WHOLE_HOME[whole].r32(), WHOLE_HOME[whole].r32());
            else a.mov(WHOLE_HOME[whole], bits);
        } else {
            if(bits == 0) a.xorps(DECIMAL_HOME[decimal], DECIMAL_HOME[decimal]);
            else { a.mov(rax, bits); a.movq(DECIMAL_HOME[decimal], rax); }
        }
        return;
    }
    if((int64_t)bits == (int64_t)(int32_t)bits && decimal < 0) {
        a.mov(local_number(slot), (int32_t)bits);       // sign-extended to 64 bits
        if(whole >= 0) {
            if(bits == 0) a.xor_(WHOLE_HOME[whole].r32(), WHOLE_HOME[whole].r32());
            else a.mov(WHOLE_HOME[whole], bits);
        }
        return;
    }
    a.mov(rax, bits);
    a.mov(local_number(slot), rax);
    if(whole >= 0) a.mov(WHOLE_HOME[whole], rax);
    if(decimal >= 0) a.movq(DECIMAL_HOME[decimal], rax);
}

/**
 * Which slots get a home: every use of a slot as a number is counted, a use inside a loop eight
 * times, inside two loops sixty-four times (a loop is what a backward jump encloses); the four
 * heaviest that are mostly whole numbers and the four heaviest that are mostly decimals win.
 */
void X64Generator::pick_slot_homes() {
    wholeHomeCount = decimalHomeCount = refHomeCount = 0;
    vmRegistersAtHome = true;
    static const bool wanted = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_X64_SLOT_HOMES");
        return text == nullptr || text[0] != '0';
    }();
    homesOwnSlots = homes_may_own_slots();
    if(!wanted) return;

    // how deep in loops each instruction is
    std::vector<uint8_t> depth((size_t)count, 0);
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int o = GET_OP(word);
        Int target = -1;
        if(o == Opcode::JMP || o == Opcode::JE || o == Opcode::JNE) target = GET_Da(word);
        else if(((o >= Opcode::JLT_S && o <= Opcode::DJNE_S) || o == Opcode::JNZ_S || o == Opcode::JZ_S || o == Opcode::JNULL_S
                 || (o >= Opcode::JLT_K && o <= Opcode::DJNE_K))
                && at + 1 < count) target = (int32_t)code[at + 1];
        if(target >= 0 && target <= at)
            for(Int q = target; q <= at; q++) if(depth[(size_t)q] < 3) depth[(size_t)q]++;
    }

    struct weight { double whole = 0, decimal = 0, either = 0, ref = 0; };
    bool refsAllowed = homesOwnSlots;       // [REF-HOMES] (not when the debugger needs memory right after every instruction)
    std::vector<weight> weights;
    double now = 1;
    double reloads = 0;         // how often the homes are read again: once per call into the function, and after every call out of it
    double borders = 1;         // [SIX-HOMES] how often compiled code is entered or left: this call, and every call out of it
    double throughRegisters = 0;    // [SIX-HOMES] the instructions that are no slot form: they may use ebx or cmt
    auto use = [&](Int slot, int kind) {         // kind 0: either, 1: whole, 2: decimal, 3: the array a slot holds
        if(slot < 0 || slot > 1000) return;
        if((size_t)slot >= weights.size()) weights.resize((size_t)slot + 1);
        if(kind == 1) weights[(size_t)slot].whole += now;
        else if(kind == 2) weights[(size_t)slot].decimal += now;
        else if(kind == 3) weights[(size_t)slot].ref += now;
        else weights[(size_t)slot].either += now;
    };
    for(Int at = 0; at < count; at += instruction_length(GET_OP(code[at]))) {
        const uint32_t word = code[at];
        const int o = GET_OP(word);
        now = (double)(1 << (3 * depth[(size_t)at]));
        switch(o) {
            // (after each of these the homes are loaded again: C++ ran, or another function)
            case Opcode::CALL: case Opcode::CALLD: case Opcode::INVOKE_DELEGATE: case Opcode::INT:
            case Opcode::NEWCLASS: case Opcode::NEWARRAY: case Opcode::NEWOBJARRAY: case Opcode::NEWCLASSARRAY:
            case Opcode::NEWSTRING: case Opcode::CAST: case Opcode::VARCAST: case Opcode::IS:
            case Opcode::WDIV:
                reloads += now;
                if(o == Opcode::CALL || o == Opcode::CALLD || o == Opcode::INVOKE_DELEGATE) borders += now;
                throughRegisters += now;
                break;
            // a number written through sp or the fiber's stack could be one of our slots: no homes
            case Opcode::SMOVR: case Opcode::ISADD: case Opcode::DISADD: case Opcode::MOV_ABS:
                return;
            // `ptr` points at a slot's object, or at the stack: a later write through it changes a slot in a way store_object
            // does not see [REF-HOMES]
            case Opcode::MOVL: case Opcode::MOVSL: case Opcode::TLS_MOVL:
                refsAllowed = false;
                throughRegisters += now;
                break;
            case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S:
            case Opcode::OR_S: case Opcode::XOR_S: case Opcode::SHL_S: case Opcode::SHR_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1); use(GET_Bc(word), 1);
                break;
            case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S:
                use(GET_Ba(word), 2); use(GET_Bb(word), 2); use(GET_Bc(word), 2);
                break;
            case Opcode::I2D_S: use(GET_Ba(word), 2); use(GET_Bb(word), 1); break;
            case Opcode::DMATH_S: {
                const int which = GET_Bc(word);     // (all but sqrt, ceil, floor and abs call the C library)
                if(which < 0xe || which > 0x11) reloads += now;
                use(GET_Ba(word), 2); use(GET_Bb(word), 2);
                break;
            }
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
                use(GET_Ba(word), 0); use(GET_Bb(word), 3); use(GET_Bc(word), 1);
                break;
            case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
                use(GET_Ba(word), 3); use(GET_Bb(word), 1); use(GET_Bc(word), 0);
                break;
            case Opcode::GETF_S: use((word >> 11u) & BA_MAX, 0); break;      // (unsigned operands: see decode())
            case Opcode::PUTF_S: use((word >> 25u) & BA_MAX, 0); break;
            case Opcode::SIZEOF_S: use(GET_Ba(word), 1); break;
            case Opcode::AGETOBJ_S: use(GET_Bb(word), 3); use(GET_Bc(word), 1); break;
            case Opcode::JNZ_S: case Opcode::JZ_S: use(GET_Da(word), 1); break;
            case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S:
            case Opcode::IDIV_S: case Opcode::IMOD_S:
                use(GET_Ba(word), 1); use(GET_Bb(word), 1);
                break;
            case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K:
            case Opcode::JEQ_K: case Opcode::JNE_K:
                use(GET_Ba(word), 1);
                break;
            case Opcode::JTAB_S: use(GET_Da(word), 1); break;
            case Opcode::CLASSOF_S: use(GET_Da(word), 1); break;
            case Opcode::ATOMIC_S:      // the answer, and the two values of the second word
                use(GET_Ba(word), 1);
                if(at + 1 < count) { use(GET_Ba(code[at + 1]), 1); use(GET_Bb(code[at + 1]), 1); }
                break;
            case Opcode::STRHASH: case Opcode::STREQ: throughRegisters += now; break;
            case Opcode::VTAB_S: use(GET_Da(word), 1); if(at + 1 < count) use((int32_t)code[at + 1], 1); break;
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
            case Opcode::LOADL: case Opcode::SMOVR_2: use(GET_Cb(word), 0); throughRegisters += now; break;
            case Opcode::SMOVR_4: use(GET_Da(word), 0); if(at + 1 < count) use((int32_t)code[at + 1], 0); break;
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
                throughRegisters += now;
                break;
            case Opcode::DADDL: case Opcode::DSUBL: case Opcode::DMULL: case Opcode::DDIVL:
                use(GET_Cb(word), 2);
                throughRegisters += now;
                break;
            case Opcode::NOP: case Opcode::JMP:
                break;
            default:
                throughRegisters += now;
                break;
        }
    }

    // [SIX-HOMES] Is a fifth and a sixth whole number in a register worth ebx and cmt in memory?
    // What is gained: the uses of the fifth and sixth busiest whole numbers. What it costs: an
    // instruction that works through the VM registers may now go through memory, and every
    // border with other compiled code is four loads or stores more. Only a clear gain counts.
    int wholeLimit = SLOT_HOME_COUNT;
    static const bool sixWanted = [] {
        const char *text = DEBUG_VM_SETTING("SHARP_X64_SIX_HOMES");
        return text == nullptr || text[0] != '0';
    }();
    if(sixWanted) {
        std::vector<double> wholes;
        for(const weight &w : weights)
            if(w.decimal <= w.whole && w.whole + w.either > 1.5 + 0.5 * reloads) wholes.push_back(w.whole + w.decimal + w.either);
        std::sort(wholes.begin(), wholes.end(), [](double x, double y) { return x > y; });
        double gained = 0;
        for(size_t i = SLOT_HOME_COUNT; i < wholes.size() && i < (size_t)MOST_WHOLE_HOMES; i++) gained += wholes[i];
        const double cost = throughRegisters + 4 * borders + 2 * reloads;
        if(gained > 2 * cost) {
            vmRegistersAtHome = false;
            wholeLimit = MOST_WHOLE_HOMES;
        }
    }

    if(!refsAllowed) for(weight &w : weights) w.ref = 0;
    for(int round = 0; round < wholeLimit + DECIMAL_HOME_COUNT; round++) {
        int best = -1;
        // a home saves a read per use and costs one per reload: it must be used clearly more often than
        // it is reloaded (and a slot named once gains nothing)
        double bestTotal = 1.5 + 0.5 * reloads;
        for(size_t slot = 0; slot < weights.size(); slot++) {
            const weight &w = weights[slot];
            double total = w.whole + w.decimal + w.either + w.ref;
            bool asRef = w.ref > w.whole + w.decimal + w.either;
            bool asDecimal = !asRef && w.decimal > w.whole;
            if(asDecimal ? decimalHomeCount >= DECIMAL_HOME_COUNT : wholeHomeCount + refHomeCount >= wholeLimit) continue;
            if(total > bestTotal) { bestTotal = total; best = (int)slot; }
        }
        if(best < 0) break;
        weight &w = weights[(size_t)best];
        if(w.ref > w.whole + w.decimal + w.either) refHomes[refHomeCount++] = best;
        else if(w.decimal > w.whole) decimalHomes[decimalHomeCount++] = best;
        else wholeHomes[wholeHomeCount++] = best;
        w.whole = w.decimal = w.either = w.ref = 0;
    }
}

// ---------------------------------------------------------------------------------
// Other operands
// ---------------------------------------------------------------------------------

x86::Mem X64Generator::local_number(Int n)         { return x86::qword_ptr(FP, (int32_t)(n * 16)); }
x86::Mem X64Generator::local_object(Int n)   { return x86::qword_ptr(FP, (int32_t)(n * 16 + 8)); }
x86::Mem X64Generator::stack_number(Int n)           { return x86::qword_ptr(SP, (int32_t)(n * 16)); }
x86::Mem X64Generator::stack_object(Int n)     { return x86::qword_ptr(SP, (int32_t)(n * 16 + 8)); }
x86::Mem X64Generator::fiber_field(size_t offset)  { return x86::qword_ptr(TASK, (int32_t)offset); }
x86::Mem X64Generator::thread_signal()             { return x86::qword_ptr(THREAD, offsetof(sharp_thread, signal)); }
x86::Mem X64Generator::machine_frame_slot(int slot)      { return x86::qword_ptr(x86::rsp, slot); }

// ---------------------------------------------------------------------------------
// The fiber's copies of fp / sp / ptr
// ---------------------------------------------------------------------------------

void X64Generator::save_stack_registers() {
    a.mov(fiber_field(offsetof(fiber, sp)), SP);
    a.mov(fiber_field(offsetof(fiber, ptr)), PTR);
}

void X64Generator::load_stack_registers() {
    a.mov(FP, fiber_field(offsetof(fiber, fp)));
    a.mov(SP, fiber_field(offsetof(fiber, sp)));
    a.mov(PTR, fiber_field(offsetof(fiber, ptr)));
    load_slot_homes();          // a new fp: the frame moved, or other code ran on this stack
}

void X64Generator::set_current_instruction(Int at) {
    a.mov(rax, (uint64_t)(code + at));
    a.mov(fiber_field(offsetof(fiber, pc)), rax);
}

// ---------------------------------------------------------------------------------
// Calling C++
//
//      prepare_runtime_call();                   // -> memory mode, fiber current
//      a.mov(rdi, vm_register_in_memory(n)); ...     // arguments: from MEMORY, the homes
//                                          // include rdi and rsi themselves
//      call_runtime_checked(jit_rt_...);           // (or call_runtime())
//      load_vm_registers();                          // -> register mode
//      store_vm_register(n, rax);                      // the result
// ---------------------------------------------------------------------------------

//
// TWO WAYS A C++ FUNCTION TAKES ITS ARGUMENTS on x86-64, by system:
//
//      Linux, macOS (System V)     rdi, rsi, rdx, rcx
//      Windows                     rcx, rdx, r8,  r9  - and the caller leaves 32 bytes
//                                  of stack free above the return address for the callee
//
// Everything in opcode/ and sections/ places arguments the first way. On
// Windows this is the ONE place that knows the difference: the four registers
// are moved over (in an order that reads each before it is written), the 32
// bytes are made, and they are given back after the call. r8 and r9 are homes
// of frame slots (x64_generator.cpp, LOCAL NUMBERS IN CPU REGISTERS), and free
// here: memory is always right for those, and they are read again after the call.
//
// (Decimals need nothing: a helper takes either whole numbers or decimals, and
// the first two decimals are in xmm0 and xmm1 on both systems.)
//
void X64Generator::call_runtime(void *target) {
#ifdef _WIN32
    a.mov(x86::r9, rcx);
    a.mov(x86::r8, rdx);
    a.mov(rdx, rsi);
    a.mov(rcx, rdi);
    a.mov(rax, (uint64_t)target);
    a.sub(x86::rsp, 32);
    a.call(rax);
    a.add(x86::rsp, 32);
#else
    a.mov(rax, (uint64_t)target);
    a.call(rax);
#endif
}

void X64Generator::call_runtime_checked(void *target) {
    call_runtime(target);
    a.test(thread_signal(), 1 << tsig_except);
    a.jnz(exception);                       // memory mode, as the exception section expects
}

// THE REMAINDER, `%` on whole numbers, in machine code. vm_remainder (virtual_machine.h) says what
// it is: an exception for a divisor of 0 - that case goes to the runtime, which raises it - and 0
// for a divisor of -1 (the processor's division faults on the smallest number divided by -1).
// Every other case is the processor's own signed division: its remainder is left in rdx.
void X64Generator::divide_for_remainder(const Label &zero) {
    Label minus_one = a.newLabel(), done = a.newLabel();
    a.test(rcx, rcx);
    a.jz(zero);
    a.cmp(rcx, -1);
    a.je(minus_one);
    a.cqo();
    a.idiv(rcx);
    a.jmp(done);
    a.bind(minus_one);
    a.xor_(x86::edx, x86::edx);
    a.bind(done);
}

// THE QUOTIENT, `/` on two whole numbers, the same way (vm_quotient): a divisor of 0 goes to the
// runtime, which raises; a divisor of -1 is a change of sign, which wraps round for the smallest
// number where the processor's division would fault. The quotient is left in rax.
void X64Generator::divide_for_quotient(const Label &zero) {
    Label minus_one = a.newLabel(), done = a.newLabel();
    a.test(rcx, rcx);
    a.jz(zero);
    a.cmp(rcx, -1);
    a.je(minus_one);
    a.cqo();
    a.idiv(rcx);
    a.jmp(done);
    a.bind(minus_one);
    a.neg(rax);
    a.bind(done);
}

// A DIVISOR WRITTEN IN THE INSTRUCTION needs no division (the processor's takes 20 to 40 times as
// long as an addition). The remainder has the sign of the number divided and does not depend on
// the divisor's sign (-7 % 2 and -7 % -2 are both -1), so the divisor is taken without its sign: d.
//
//      d a power of two        the remainder is the low bits; for a negative number d - 1 is added
//                              first, so that the cut is toward zero:
//                                  r = n - ((n + ((n >> 63) & (d - 1))) & -d)
//
//      any other d             the quotient by multiplying with a "magic" number M - about 2^(64+s) / d -
//                              and keeping the high half of the product (Granlund & Montgomery;
//                              Hacker's Delight 10-1, what every C compiler writes for n / 7):
//                                  q = high64(M * n) (+ n when M does not fit a signed number)
//                                  q = (q >> s) + (1 when q is negative)
//                                  r = n - q * d
bool X64Generator::constant_remainder(int64_t divisor) {
    if(divisor == 0) return false;
    if(divisor == -1 || divisor == 1) { a.xor_(x86::edx, x86::edx); return true; }
    if(divisor == INT64_MIN) {              // (no instruction can hold it - the number is 32 bits - but a division is always right)
        a.mov(rcx, divisor);
        a.cqo();
        a.idiv(rcx);
        return true;
    }
    uint64_t d = divisor < 0 ? (uint64_t)0 - (uint64_t)divisor : (uint64_t)divisor;

    if((d & (d - 1)) == 0 && d <= 0x40000000) {
        a.mov(rdx, rax);
        a.sar(rdx, 63);
        a.and_(rdx, Imm((int64_t)(d - 1)));
        a.add(rdx, rax);
        a.and_(rdx, Imm(-(int64_t)d));
        a.neg(rdx);
        a.add(rdx, rax);
        return true;
    }
    if(d > 0x7fffffff) {                    // (d is multiplied back as a 32-bit number below)
        a.mov(rcx, divisor);
        a.cqo();
        a.idiv(rcx);
        return true;
    }

    quotient_by_magic(d);
    a.imul(rdx, rdx, Imm((int64_t)d));
    a.mov(rax, rcx);
    a.sub(rax, rdx);
    a.mov(rdx, rax);                        // n - q * d
    return true;
}

/**
 * rax = rax / divisor, toward zero. A division by -d is the division by d with the other sign.
 *
 *      d a power of two        a shift rounds down, so a negative number first gets d - 1 added:
 *                                  q = (n + ((n >> 63) & (d - 1))) >> log2(d)
 *      any other d             the multiplication above
 */
bool X64Generator::constant_quotient(int64_t divisor) {
    if(divisor == 0 || divisor == -1 || divisor == INT64_MIN) return false;
    if(divisor == 1) return true;
    uint64_t d = divisor < 0 ? (uint64_t)0 - (uint64_t)divisor : (uint64_t)divisor;
    if(d > 0x7fffffff) return false;

    if((d & (d - 1)) == 0) {
        int places = 0;
        while(((uint64_t)1 << places) < d) places++;
        a.mov(rdx, rax);
        a.sar(rdx, 63);
        a.and_(rdx, Imm((int64_t)(d - 1)));
        a.add(rax, rdx);
        a.sar(rax, places);
    } else {
        quotient_by_magic(d);
        a.mov(rax, rdx);
    }
    if(divisor < 0) a.neg(rax);
    return true;
}

/** rdx = rax / d and rcx = rax (the number divided), for 2 < d < 2^31 that is no power of two */
void X64Generator::quotient_by_magic(uint64_t d) {
    // the magic number and its shift (Hacker's Delight, figure 10-1, for 64 bits)
    const uint64_t two63 = (uint64_t)1 << 63;
    uint64_t anc = two63 - 1 - two63 % d;
    uint64_t q1 = two63 / anc, r1 = two63 - q1 * anc;
    uint64_t q2 = two63 / d, r2 = two63 - q2 * d;
    uint64_t delta;
    int p = 63;
    do {
        p++;
        q1 = 2 * q1; r1 = 2 * r1;
        if(r1 >= anc) { q1++; r1 -= anc; }
        q2 = 2 * q2; r2 = 2 * r2;
        if(r2 >= d) { q2++; r2 -= d; }
        delta = d - r2;
    } while(q1 < delta || (q1 == delta && r1 == 0));
    int64_t magic = (int64_t)(q2 + 1);
    int shift = p - 64;

    a.mov(rcx, rax);                        // n
    a.mov(rdx, magic);
    a.imul(rdx);                            // rdx = high64(n * M)
    if(magic < 0) a.add(rdx, rcx);
    if(shift > 0) a.sar(rdx, shift);
    a.mov(rax, rdx);
    a.shr(rax, 63);
    a.add(rdx, rax);                        // q
}

void X64Generator::prepare_runtime_call() {       // jit_runtime.h, rule 2
    set_current_instruction(pc);
    save_stack_registers();
    enter_memory_mode();                            // [HOMES-OWN] (the homes written back)
}

// ---------------------------------------------------------------------------------
// The stack
// ---------------------------------------------------------------------------------

Label X64Generator::request_slow_path(slow_kind kind, Int at, Label back) {
    slow_path_request path;
    path.kind = kind;
    path.entry = a.newLabel();
    path.back = back;
    path.pc = at;
    slowPaths.push_back(path);
    return path.entry;
}

/**
 * (++sp): room for one more slot, like grow_stack + stack_overflow_check.
 * task->growAt is the last slot that can be filled without growing.
 */
void X64Generator::push_stack_slot() {
    Label back = a.newLabel();
    a.cmp(SP, fiber_field(offsetof(fiber, growAt)));
    a.jae(request_slow_path(slow_grow, pc, back));
    a.bind(back);
    a.add(SP, 16);
}

void X64Generator::pop_stack_slot() {
    a.sub(SP, 16);
}

// ---------------------------------------------------------------------------------
// The object pointer
// ---------------------------------------------------------------------------------

/** rax = ptr->o, or a nullptr_exception (the interpreter's require_object_with_value) */
void X64Generator::load_object_or_throw() {
    Label null = request_slow_path(slow_null, pc);
    a.test(PTR, PTR);
    a.jz(null);
    a.mov(rax, x86::qword_ptr(PTR));
    a.test(rax, rax);
    a.jz(null);
}

/** rax = ptr ? ptr->o : null   (what copy_object(to, ptr) stores) */
void X64Generator::load_object_or_null() {
    Label done = a.newLabel();
    a.xor_(x86::eax, x86::eax);
    a.test(PTR, PTR);
    a.jz(done);
    a.mov(rax, x86::qword_ptr(PTR));
    a.bind(done);
}

// ---------------------------------------------------------------------------------
// Integers
// ---------------------------------------------------------------------------------

/**
 * result = left op right, for add / sub / imul / and / or / xor.
 *
 * With the result in a home and result == left this is ONE instruction:
 *      add ebx, ecx -> ebx         add rsi, [r14 + ecx*8]
 * otherwise it goes through rax:
 *      add ecx, ebx -> bmr         mov rax, [r14 + ecx*8] / add rax, rsi / mov [r14 + bmr*8], rax
 * (These are the register forms. What the compiler writes for `d = a + b` today is the slot
 *  form add_s: opcode/slot_forms.cpp.)
 */
void X64Generator::integer_operation(InstId inst, Int left, Int right, Int result) {
    if(has_cpu_register(result) && result == left) {
        a.emit(inst, cpu_register_of(result), vm_register(right));
        return;
    }

    load_vm_register(rax, left);
    a.emit(inst, rax, vm_register(right));
    store_vm_register(result, rax);
}

/** out = (left ? right) as 0 or 1; `set` picks the comparison */
void X64Generator::integer_compare(Int left, Int right, Int out, void (X64Generator::*set)()) {
    a.emit(x86::Inst::kIdCmp, vm_register_value(left, rax), vm_register(right));
    store_condition(out, set);
}

void X64Generator::store_condition(Int out, void (X64Generator::*set)()) {
    (this->*set)();
    a.movzx(x86::eax, x86::al);
    store_vm_register(out, rax);
}

void X64Generator::condition_less()  { a.setl(x86::al); }
void X64Generator::condition_greater()  { a.setg(x86::al); }
void X64Generator::condition_less_or_equal() { a.setle(x86::al); }
void X64Generator::condition_greater_or_equal() { a.setge(x86::al); }
void X64Generator::condition_equal()  { a.sete(x86::al); }
void X64Generator::condition_not_equal() { a.setne(x86::al); }
void X64Generator::condition_above()  { a.seta(x86::al); }
void X64Generator::condition_above_or_equal() { a.setae(x86::al); }
// ucomisd marks "one of them is a NaN" with the parity flag
void X64Generator::condition_decimal_equal()  { a.setnp(x86::cl); a.sete(x86::al);  a.and_(x86::al, x86::cl); }
void X64Generator::condition_decimal_not_equal() { a.setp(x86::cl);  a.setne(x86::al); a.or_(x86::al, x86::cl); }

// ---------------------------------------------------------------------------------
// Decimals
// ---------------------------------------------------------------------------------

void X64Generator::load_decimal_constant(double value) {
    a.mov(rax, bits_of(value));
    a.movq(xmm1, rax);
}

/** result = left op right, for addsd / subsd / mulsd / divsd */
void X64Generator::decimal_operation(InstId inst, Int left, Int right, Int result) {
    vm_register_decimal(left, xmm0);
    if(has_cpu_register(right)) a.emit(inst, xmm0, vm_register_decimal(right, xmm1));
    else a.emit(inst, xmm0, vm_register_in_memory(right));
    store_vm_register_decimal(result, xmm0);
}

/** regs[n] = regs[n] op value */
void X64Generator::decimal_operation_with_constant(InstId inst, Int vmRegister, double value) {
    load_decimal_constant(value);
    vm_register_decimal(vmRegister, xmm0);
    a.emit(inst, xmm0, xmm1);
    store_vm_register_decimal(vmRegister, xmm0);
}

/** the flags of comparing two decimals (ucomisd left, right) */
void X64Generator::decimal_compare(Int left, Int right) {
    vm_register_decimal(left, xmm0);
    if(has_cpu_register(right)) a.ucomisd(xmm0, vm_register_decimal(right, xmm1));
    else a.ucomisd(xmm0, vm_register_in_memory(right));
}

// ---------------------------------------------------------------------------------
// Jumps and calls
// ---------------------------------------------------------------------------------

/** jump to the instruction at `target`; false when there is none */
bool X64Generator::jump_to_instruction(Int target) {
    if(target < 0 || target >= count || !starts[target]) return false;

    // a jump backwards is the bottom of a loop: the place a running thread
    // looks at its signals (the interpreter's check_state after a jump)
    if(target <= pc) {
        a.cmp(thread_signal(), 0);
        a.jne(request_slow_path(slow_safepoint, target));
    }
    a.jmp(labels[target]);
    return true;
}

/**
 * A jump that compares and jumps in one (the slot forms) calls this first, then compares, then
 * jumps straight to labels[target]. For a jump BACKWARDS - the bottom of a loop - it is the safe
 * point: the thread looks at its signals here, before the comparison (afterwards it would spoil
 * the comparison's flags), and comes back to THIS instruction when it has dealt with them. So
 * the loop's own path is: one test of the signal word, the comparison, one jump taken.
 * false: `target` is not an instruction.
 */
bool X64Generator::before_conditional_jump(Int target) {
    if(target < 0 || target >= count || !starts[target]) return false;
    if(target <= pc) {
        a.cmp(thread_signal(), 0);
        a.jne(request_slow_path(slow_safepoint, pc));
    }
    return true;
}

/** goto the instruction whose pc is in the adx register (IFE / IFNE) */
void X64Generator::jump_to_computed_instruction() {
    set_current_instruction(pc);                        // [LAZY-STATE] a pc that is no instruction declines: the interpreter takes this jump again
    load_vm_register(rax, ADX);
    enter_memory_mode();                                // [HOMES-OWN] dispatch is a memory mode section (and loads the homes from memory)
    a.jmp(dispatch);
}

/**
 * After a helper that ran other Sharp code (jit_rt_call ...). Memory mode; the
 * callee has already moved task->pc.
 *      if(task->current != this function) return JIT_CONTEXT_SWITCH;   // it did not finish
 *      if(thread->signal) -> the resume check (exception, safe point, then dispatch)
 * continuesHere = false: the code after the call is wherever task->pc points
 * (invoke_delegate), not the next instruction.
 */
void X64Generator::check_after_runtime_call(bool continuesHere) {
    a.mov(rax, fiber_field(offsetof(fiber, current)));
    a.mov(rcx, (uint64_t)function);
    a.cmp(rax, rcx);
    a.jne(exitSwitch);
    load_stack_registers();
    if(continuesHere) {
        a.cmp(thread_signal(), 0);
        a.jne(resumeCheck);
        load_vm_registers();
    } else {
        a.jmp(resumeCheck);
    }
}

} // namespace x64jit
