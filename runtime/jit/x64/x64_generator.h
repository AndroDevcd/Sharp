//
// The code generator of the x86-64 JIT: the object that turns ONE function's
// bytecode into machine code. x64_compiler.cpp creates one per compile and
// drives it; the pieces live in the folders next to this file.
//
//      x64_compiler.h / .cpp       the JitCompiler the VM talks to: drives a
//                                  generator, installs the result (jump table)
//      x64_generator.h / .cpp      this class: state, operands, and the small
//                                  building blocks every instruction uses
//                                  (sync / reload / push / null checks ...)
//
//      sections/                   the parts every compiled function has ONCE
//          entry.cpp                   prologue, continuing a fiber, entering mid-function
//          dispatch.cpp                the resume check and the jump through the jump table
//          exception.cpp               "an exception is pending": find the handler or leave
//          exits.cpp                   context switch / kill exits and the epilogue
//          slow_paths.cpp              rare code kept out of line: grow the stack,
//                                      null pointer, out of bounds, loop safe point
//
//      opcode/                     one file per KIND of instruction
//          integer_math.cpp            add sub mul mod, compares, bit ops, mov8..movu64
//          decimal_math.cpp            dadd dsub dmul div exp, compares, i2d / d2i, ldc
//          stack_and_locals.cpp        numbers moving between registers, locals, the stack
//          objects.cpp                 the object pointer and references
//          fields_and_arrays.cpp       getf / putf, aload* / astore*
//          allocation.cpp              newclass, newarray, newstring ...
//          casts_and_locks.cpp         cast, is, swap, lock / ulock
//          control_flow.cpp            jumps and branches
//          calls.cpp                   call, calld, invoke_delegate, ret, throw, int
//          direct_calls.cpp            the fast CALL / RET: compiled code calling
//                                      compiled code without going through C++
//          console.cpp                 put, putc, get, sleep
//
// ADDING AN INSTRUCTION: add its case to the opcode/ file of its kind (create a
// new file + emit_<kind>() for a new kind and list it in emit_instruction()).
// If it takes two words, add it to instruction_length() (opcode/opcode.h). Each case shows the
// interpreter's statement it stands for - when the interpreter's handler
// changes (virtual_machine.cpp, main_vm_loop) change the case too.
//
// The register plan and how compiled code is entered and left are described in
// x64_compiler.h.
//

#ifndef SHARP_X64_GENERATOR_H
#define SHARP_X64_GENERATOR_H

#include "../jit_compiler.h"
#include "../jit_runtime.h"
#include "../../virtual_machine.h"
#include "../../multitasking/thread/sharp_thread.h"
#include "../../multitasking/fiber/fiber.h"
#include "../../memory/vm_stack.h"
#include "../../memory/garbage_collector.h"
#include "../../opcode/opcode.h"
#include "../../opcode/opcode_macros.h"
#include "../../multitasking/thread_state.h"
#include "../../types/vm_register.h"
#include "../asmjit/src/asmjit/x86.h"
#include <cstddef>
#include <vector>

// Direct calls do prepare_method()'s work in machine code. Builds where
// prepare_method() checks more than that keep every call on the slow way
// through the runtime. (The debug VM, SHARP_DEBUG_VM, keeps them direct: it
// measures what the other VM runs.)
#if !defined(SAFE_EXECUTION) && !defined(SHARP_TYPE_CHECK)
#define SHARP_JIT_DIRECT_CALLS
#endif

namespace x64jit {

// ---- the reserved CPU registers (callee-saved: C++ calls do not disturb them) ----
const asmjit::x86::Gp THREAD = asmjit::x86::r12;    // sharp_thread*
const asmjit::x86::Gp TASK   = asmjit::x86::r13;    // fiber*
const asmjit::x86::Gp REGS   = asmjit::x86::r14;    // vm_cell*     the VM registers
const asmjit::x86::Gp FP     = asmjit::x86::r15;    // stack_item*  copy of task->fp
const asmjit::x86::Gp SP     = asmjit::x86::rbx;    // stack_item*  copy of task->sp
const asmjit::x86::Gp PTR    = asmjit::x86::rbp;    // object*      copy of task->ptr

// ---- scratch registers, free inside one instruction ----
const asmjit::x86::Gp rax = asmjit::x86::rax, rcx = asmjit::x86::rcx, rdx = asmjit::x86::rdx;
const asmjit::x86::Xmm xmm0 = asmjit::x86::xmm0, xmm1 = asmjit::x86::xmm1;

// ---- argument registers of a C++ call (only used after save_vm_registers(), see below) ----
const asmjit::x86::Gp rdi = asmjit::x86::rdi, rsi = asmjit::x86::rsi;

// ---- THE VM REGISTERS THAT LIVE IN CPU REGISTERS ("homes") ----
// The two VM registers compiled programs still use most are kept in a CPU
// register for as long as machine code runs; the other eight stay in the
// fiber's register array.
//
//      ebx  rsi       cmt  rdi
//
// (There were six, with egx, ecx, cx and bmr in r8 .. r11. Since the compiler
// writes the slot forms - opcode/slot_forms.cpp - a function's numbers live in
// its frame slots and hardly pass through VM registers; r8 .. r11 now hold the
// slots a function uses most: "LOCAL NUMBERS IN CPU REGISTERS" in x64_generator.cpp.)
//
// EVERY compiled function uses the same assignment. The VM registers are
// shared by all functions of a fiber (arguments and results travel in them), so
// a direct call from compiled code to compiled code passes them along with no
// work at all.
//
// These six CPU registers are NOT preserved by C++ functions. So there are two
// states, and each piece of code is written for one of them:
//
//      REGISTER MODE   the homes hold the values; the register array is stale.
//                      All instruction code (opcode/) runs in this mode.
//      MEMORY MODE     the register array holds the values; the homes are
//                      garbage. C++ sees this mode: helpers, the interpreter,
//                      and the sections that talk to them (dispatch, exception,
//                      exits).
//
//      save_vm_registers()         register mode -> memory mode   (6 stores)
//      load_vm_registers()       memory mode -> register mode   (6 loads)
//
// A VM register holds 64 bits that are an integer or a decimal. The homes are
// general purpose registers, so integer instructions use them directly and
// decimal instructions move the bits to an XMM register and back (movq).
const int HOME_COUNT = 2;
const int HOME_VM_REGISTER[HOME_COUNT] = { EBX, CMT };
const asmjit::x86::Gp HOME_CPU_REGISTER[HOME_COUNT] = { asmjit::x86::rsi, asmjit::x86::rdi };

// ---- the homes of a function's own numbers (frame slots): four whole numbers, four decimals ----
const int SLOT_HOME_COUNT = 4;
// ... and six whole numbers in a function that takes rsi and rdi for its numbers too: its two VM
// registers then live in the register array ("SIX WHOLE NUMBERS" in x64_generator.cpp)
const int MOST_WHOLE_HOMES = 6;
// ... and ten decimals, xmm2 .. xmm11 [TEN-DECIMALS]. On Windows xmm6 .. xmm15 belong to the caller: the C++ door
// (sections/entry.cpp) saves xmm6 .. xmm11 when it is entered from C++ and puts them back when it returns, once per
// entry from C++ - a call from one compiled function to another saves nothing. (C++ itself keeps them across a call out.)
const int DECIMAL_HOME_COUNT = 10;
#ifdef _WIN32
const int WINDOWS_SAVED_XMM = 6;        // xmm6 .. xmm11
#endif

// ---- our slot in the machine frame (sections/entry.cpp) ----
// (Three slots: with the return address a direct call takes 32 bytes of the thread's machine
//  stack, and rsp stays a multiple of 16 at our calls. Every slot more costs recursion depth.)
const int FRAME_SCRATCH = 0;        // a value kept across a helper call (opcode/allocation.cpp) ...
const int FRAME_CALLEE = 0;         // ... or the function a virtual or function-value call found, while it runs: never both at once
const int FRAME_INDEX = 8;          // [LAZY-STATE] this call's place in the list of callers: what task->callFramePtr is while
                                    // the function runs (the record of ITS caller; -1 for a fiber's first function).
                                    // The place is the LOW 32 bits; the high 32 say whether that record is written:
const int FRAME_RECORDED = 12;      // [LAZY-RECORD] 1: task->frames[place] is right; 0: it is still to be written (fill_frames)
const int FRAME_FP_BELOW_SP = 16;   // how far our fp is below sp, while a function we called directly runs
const int FRAME_SIZE = 24;
const int FRAME_RETURN = 24;        // where the caller goes on (the machine call put it there): the call site's mark follows it
const int FRAME_OF_CALLER = 32;     // the caller's machine frame, when the caller is compiled code that called directly

// ---- the mark after a direct call ([LAZY-RECORD], opcode/direct_calls.cpp) ----
// `nop dword ptr [rax + <number>]`: seven bytes that do nothing; the number says which call this is (jit_call_site)
const int CALL_MARK_BYTES = 7;

/** [LAZY-RECORD] writes the frame records direct calls left out, from this machine frame up: the long way (opcode/direct_calls.cpp) */
void jit_rt_fill_frames(fiber *task, uintptr_t *machineFrame, sharp_function *callee, stack_item *calleeFp);

// ---- for the optimizing compiler's own direct calls (opcode/direct_calls.cpp says what each is) ----

// (`builtInCallers`: the callers of this call that have no machine frame of their own - jit_compiler.h,
//  jit_built_in_caller; jit_rt_fill_frames writes their records with the record of the call itself)
void jit_call_mark(uint8_t mark[CALL_MARK_BYTES], const sharp_function *caller, opcode_instr *callPc, int32_t callerFrameExtra,
                   int32_t callerFirstSlot = 0, const std::vector<jit_built_in_caller> &builtInCallers = {});
int32_t jit_frame_limit();
bool jit_call_writes_record(const sharp_function *caller, const sharp_function *callee);

/** what an emit_<kind>() function says about the current instruction */
enum emit_result {
    emitted,            // machine code written
    not_mine,           // not an instruction of this kind: ask the next file
    cannot_compile      // of this kind, but not compilable (the function stays interpreted)
};

/** rare code that is placed after the function (sections/slow_paths.cpp) */
enum slow_kind { slow_grow, slow_null, slow_bounds, slow_safepoint, slow_call, slow_virtual_call, slow_found_call,
                 slow_function_value_call, slow_barrier, slow_after_call };

struct slow_path_request {
    slow_kind kind;
    asmjit::Label entry;    // jumped to from the fast path
    asmjit::Label back;     // slow_grow, slow_call: where the fast path continues
    Int pc;                 // the instruction (slow_safepoint: the jump's target)
    void *data = nullptr;   // slow_virtual_call: the place's cache
    Int objectSlot = -1;    // slow_null, slow_bounds of a slot form: the frame slot whose object it was
};

/** how many words an instruction takes (1 or 2): opcode/opcode.h keeps the list */
int instruction_length(int op);

/** the 64 bits of a decimal, to load it as an immediate */
uint64_t bits_of(double value);

class X64Generator {
public:
    X64Generator(asmjit::x86::Assembler &assembler, sharp_function *fn, jit_compiled_function *record);

    /** the whole function; false = it cannot be compiled (see blockedBy) */
    bool generate();

    /** where the rare code behind the instructions begins: the slow paths and the sections (the code map of x64_compiler.cpp) */
    asmjit::Label rare_code_label() const { return factWasWrong; }
    asmjit::Label call_not_finished_label() const { return callNotFinished; }   // (for the optimized code: jit_compiled_function::callNotFinishedEntry)
    /**
     * The frame slots the jump table's entry of the instruction at `at` reads back from memory before the instruction
     * runs ([REG-TRACK], emit_rebuild_stubs): up to three whose OBJECT it loads, and one whose NUMBER; -1 for none.
     * Whoever enters this code at `at` must have those slots right in the fiber's stack - also one the bytecode itself
     * never reads again. (For the optimized code, which writes only what is still read: jit_compiled_function::entrySlots.)
     */
    void slots_read_at_entry(Int at, int32_t slots[4]) const {
        slots[0] = slots[1] = slots[2] = slots[3] = -1;
        if(tracking == 0 || (size_t)at >= knownAtStart.size()) return;
        const register_facts &f = knownAtStart[(size_t)at];
        slots[0] = (int32_t)f.objectInRdx;
        slots[1] = (int32_t)f.fieldsInRcx;
        slots[2] = (int32_t)f.objectInRax;
        slots[3] = (int32_t)f.indexInRcx;
    }

    // ---- results, read by X64Compiler ----
    std::vector<asmjit::Label> labels;  // machine code of each instruction, by pc
    std::vector<asmjit::Label> tableEntries;    // the jump table's entry for each pc: its label, or a rebuild stub [REG-TRACK]
    std::vector<bool> starts;           // is this word the start of an instruction?
    asmjit::Label decline;              // "this pc is not an instruction" exit
    asmjit::Label directEntry;          // where compiled code calls this function
    asmjit::Label doorEntry;            // the same door for the C++ door: the function then returns the long way
    asmjit::Label declineFromRegisters; // what the jump table holds for a word that is no instruction
    asmjit::Label fallBackEntry;        // where the optimized code of this function carries on in this code (sections/exits.cpp)    // by pc of a calling instruction: where the function it calls directly returns to (not set: the instruction makes
    // no direct call). For the optimizing compiler, which builds callees into their callers: when such code falls
    // back in the middle of a callee, the callee's own code must find a caller to return to - this place in the
    // caller's code (jit_compiled_function::afterCallTable; opcode/direct_calls.cpp binds them).
    std::vector<asmjit::Label> returnsHere;
    Int count;                          // number of bytecode words
    int blockedBy = -1;                 // the opcode that could not be compiled

private:
    asmjit::x86::Assembler &a;
    sharp_function *function;
    jit_compiled_function *record;      // where the result goes (dispatch reads its jump table)
    uint32_t *code;                     // the bytecode

    // ---- the instruction being compiled (set by decode()) ----
    Int pc = 0;
    int op = 0;
    Int single = 0;                             // single_arg
    Int dual1 = 0, dual2 = 0;                   // dual_arg1, dual_arg2
    Int triple1 = 0, triple2 = 0, triple3 = 0;  // triple_arg1..3
    Int fieldOffset = 0;                        // GETF / PUTF / GETF_S / PUTF_S: the field's byte offset
    int fieldKind = 7;                          // ... and its kind (field_kind, memory/sharp_object.h)
    int32_t raw = 0;                            // raw_arg2 (the second word)
    Int next = 0;                               // pc of the instruction after it

    std::vector<slow_path_request> slowPaths;

    // ---- labels of the sections ----
    // entered in memory mode: resumeEntry, resumeCheck, dispatch, exception,
    //                         exitSwitch, exitKill, leave
    // entered in register mode: directEntry, epilogue, every instruction
    asmjit::Label resumeEntry, resumeCheck, dispatch, exception, exitSwitch, exitKill, leave, epilogue;
    // register mode -> save_vm_registers() -> a memory mode section
    asmjit::Label resumeFromRegisters;
    // a direct call came back with something other than JIT_OK
    asmjit::Label callNotFinished;
    // [LAZY-RECORD] writes the frame records that direct calls left out (keeps every register; opcode/direct_calls.cpp)
    asmjit::Label fillFrames;
    void emit_fill_frames();
    // THE OPTIMIZING COMPILER (jit/optimizing): a door goes on in the optimized code once there is some (sections/entry.cpp)
    asmjit::Label toOptimized;
    void enter_optimized_code_if_any(size_t entryField);
    void call_site_mark(opcode_instr *callPc);
    bool inInstructions = false;    // the instructions are being written (not the doors, the slow paths, the sections)
    bool leavesRegisterMode = false;        // an instruction's own code can leave register mode, or calls a function whose
                                            // record it writes: jit_compiled_function::leavesRegisterMode

    void decode();
    bool emit_instruction();
#ifdef SHARP_DEBUG_VM
    void count_instruction();           // SHARP_JIT_COUNT: for measuring (x64_generator.cpp)
#endif

    // ---- sections/ ----
    void emit_entry();
    void emit_dispatch();
    void emit_exception();
    void emit_exits();
    void emit_slow_paths();
    bool emit_new_class_inline(Int classAddress, asmjit::Label slow, asmjit::Label done);     // opcode/allocation.cpp

    // ---- opcode/ ----
    emit_result emit_integer_math();
    emit_result emit_decimal_math();
    emit_result emit_stack_and_locals();
    emit_result emit_objects();
    emit_result emit_fields_and_arrays();
    emit_result emit_allocation();
    emit_result emit_casts_and_locks();
    emit_result emit_control_flow();
    emit_result emit_calls();
    void direct_call(Int address);      // opcode/direct_calls.cpp
    void virtual_call(Int argumentCount);
    void function_value_call(Int argumentCount);
    void call_function_in_rax(Int instructionWords, const asmjit::Label &slowCall, const asmjit::Label &afterCall);
    void direct_return();
    void return_to_cpp();               // the rest of a RET when C++ is the caller (the C++ door, sections/entry.cpp)
    emit_result emit_console();
    emit_result emit_slot_forms();      // opcode/slot_forms.cpp
    void slot_jump_integers(int how, Int left, Int right, bool when, const asmjit::Label &to);
    void slot_jump_decimals(int how, Int left, Int right, bool when, const asmjit::Label &to);
    void slot_jump_integer_constant(int how, Int slot, Int constant, bool when, const asmjit::Label &to);
    void slot_jump_decimal_constant(int how, Int slot, Int constant, bool when, const asmjit::Label &to);
    void jump_after_integer_compare(int how, bool when, const asmjit::Label &to);   // after `cmp left, right`
    void jump_after_decimal_compare(int how, bool when, const asmjit::Label &to);   // after `ucomisd`, see slot_jump_decimals
    void slot_object_or_throw(Int slot);                // ptr on the slot, rax = its object
    void emit_has_class(const asmjit::x86::Gp &header, const asmjit::x86::Gp &scratch, const asmjit::Label &none);  // goes to `none` unless the header is of an object with a class
    void slot_element_or_throw(Int array, Int index);   // ... and rcx = the index, inside the array

    // ---- WHAT THE SCRATCH REGISTERS HOLD (register_tracking.cpp, tag [REG-TRACK]) ----
    // Inside a straight run of instructions, the next instruction can use what the last one left in
    // rax, rcx and rdx instead of loading it and checking it again. -1 means "nothing known".
    struct register_facts {
        Int objectInRax = -1;           // rax holds the object of this slot
        bool raxObjectNotNull = false;  //     ... and it was checked: not null
        Int fieldsInRcx = -1;           // rcx holds where the fields of this slot's object start: the object + 16 (not null)
        Int indexInRcx = -1;            // rcx holds the number of this slot (an index)
        Int objectInRdx = -1;           // rdx holds the object of this slot (maybe null)
        Int checkedArray = -1;          // this array, at the index in rcx, was checked: the index is inside it (the array itself is in rax, not null)

        bool knows_anything() const {
            return objectInRax >= 0 || fieldsInRcx >= 0 || indexInRcx >= 0 || objectInRdx >= 0;
        }
    };
    register_facts known;                       // what is known right now
    int tracking = 0;                           // 0 off, 1 on, 2 on and checked (SHARP_X64_REG_TRACK=check)
    std::vector<bool> enteredFromElsewhere;     // per pc: can be reached other than from the instruction before
    std::vector<register_facts> knownAtStart;   // per pc: what is known when its instruction starts
    asmjit::Label factWasWrong;                // ud2 - only reached if a fact turns out wrong

    // ---- elements the compiler proved (opcode.h, PROVEN_ELEMENT): no null test, no length test [PROVEN-ELEMENT] ----
    std::vector<bool> loopHead;                 // per pc: the target of a jump back: where a loop begins [LOOP-ALIGN]
    static int loop_alignment();                // SHARP_X64_LOOP_ALIGN (bytes; default 0 = off: a tool for measuring how much the place of a loop matters)
    std::vector<bool> provenElement;            // per pc: the element instruction there follows a PROVEN_ELEMENT nop
    void find_proven_elements();
    bool is_proven_element() const { return (size_t)pc < provenElement.size() && provenElement[(size_t)pc]; }
    static int unchecked_mode();                // SHARP_X64_UNCHECKED: 1 on (default), 0 off, 2 check
    void decide_tracking();
    void find_entry_points();
    void forget_everything();
    void slot_object_changed(Int slot);
    void slot_number_changed(Int slot);
    void after_instruction();
    void emit_rebuild_stubs();
    asmjit::x86::Gp object_of_slot(Int slot, bool mustNotBeNull);
    asmjit::x86::Gp fields_of_slot(Int slot);
    // the register that holds the array, and in `indexRegister` the one that holds the index (the index's own home when
    // the element is proven and it has one, else rcx): the element is [array + index * size + OBJECT_ELEMENTS_OFFSET]
    asmjit::x86::Gp element_ready(Int array, Int index, asmjit::x86::Gp &indexRegister);
    // the slot forms of objects and arrays, written to use and keep what is known (opcode/tracked_slot_forms.cpp)
    void tracked_field_read();              // getf_s
    void tracked_field_write();             // putf_s
    void tracked_reference_field_read();    // getobj_s
    void tracked_element_read();            // aload*_s, agetobj_s
    void tracked_element_write();           // astore*_s
    void tracked_object_copy(Int to, Int from);   // movobj_s, returnobj_s
    void verify_object(const asmjit::x86::Gp &reg, Int slot);
    void verify_fields(Int slot);
    void verify_elements(Int array, const asmjit::x86::Gp &base);
    void verify_index(Int slot);

    // ---- VM registers (x64_generator.cpp) ----
    bool has_cpu_register(Int vmRegister);
    asmjit::x86::Gp cpu_register_of(Int vmRegister);                               // its CPU register (has_home only)
    asmjit::x86::Mem vm_register_in_memory(Int vmRegister);                       // its place in the register array
    asmjit::Operand vm_register(Int vmRegister);                                // home or memory, for a.emit()
    asmjit::x86::Gp vm_register_value(Int vmRegister, const asmjit::x86::Gp &scratch);     // the value in A register: its home, or loaded into scratch
    void load_field(const asmjit::x86::Gp &to, const asmjit::x86::Gp &base, int32_t at, int kind);   // to = the field at base + at, widened
    void sizeof_into_eax(const asmjit::x86::Gp &o);     // rax = sizeof the object in o (not null); uses rdx
    void store_field(const asmjit::x86::Gp &base, int32_t at, const asmjit::x86::Gp &from, int kind); // the field at base + at = from, cut to its size
    void load_vm_register(const asmjit::x86::Gp &to, Int vmRegister);               // to = regs[n]
    void store_vm_register(Int vmRegister, const asmjit::x86::Gp &from);            // regs[n] = from
    void store_vm_register_constant(Int vmRegister, uint64_t bits);                 // regs[n] = bits
    asmjit::x86::Xmm vm_register_decimal(Int vmRegister, const asmjit::x86::Xmm &scratch);  // the decimal, in scratch
    void store_vm_register_decimal(Int vmRegister, const asmjit::x86::Xmm &from);   // regs[n].d = from
    void save_vm_registers();                                                       // the homes of the VM registers -> the array
    void enter_memory_mode();                                                       // register mode -> memory mode: the slot homes, the VM registers AND the frame state
    void save_frame_state(bool withCallDepth = true);                               // [LAZY-STATE] task->current / rom / fp / sp (and callFramePtr / calls) = this function's
    void load_vm_registers();                                                     // memory mode -> register mode (and the slot homes)
    void load_vm_registers_only();                                                // ... when the frame is no longer ours (leaving)
    // [SIX-HOMES] the border with other compiled code, where ebx and cmt are in rsi and rdi whatever this function does inside
    bool vmRegistersAtHome = true;                                                  // false: rsi and rdi hold two of this function's numbers
    void load_agreed_registers();                                                   // rsi, rdi = ebx, cmt from the array - always
    void to_agreed_registers();                                                     // ... only where this function keeps them in the array
    void from_agreed_registers();                                                   // the array = rsi, rdi, where this function keeps them there

    // ---- LOCAL NUMBERS IN CPU REGISTERS: the slot homes (x64_generator.cpp) ----
    Int wholeHomes[MOST_WHOLE_HOMES];       // the slots in r8 .. r11 (and rsi, rdi: [SIX-HOMES])
    int wholeHomeCount = 0;
    Int decimalHomes[DECIMAL_HOME_COUNT];   // the slots in xmm2 .. xmm5 (.. xmm11 where there are ten)
    int decimalHomeCount = 0;
    // [REF-HOMES] the arrays a loop reads and writes: the address of an array a slot holds stays in a CPU register (the
    // registers after the whole numbers' in the same list). It is a COPY: the slot in memory is always right, and every
    // store the compiled code makes to a slot's object (store_object) writes the copy too. See "ADDRESSES IN CPU REGISTERS".
    Int refHomes[MOST_WHOLE_HOMES];
    int refHomeCount = 0;
    int ref_home(Int slot);                 // which one, -1: none
    asmjit::x86::Gp ref_home_register(int home);
    void store_object(Int slot, const asmjit::x86::Gp &from);   // the slot's object in memory, and its home when it has one
    void pick_slot_homes();                 // which slots, from the bytecode
    int whole_home(Int slot);               // which home (0 .. 3), -1: none
    int decimal_home(Int slot);
    asmjit::x86::Gp whole_home_register(int home);
    asmjit::x86::Xmm decimal_home_register(int home);
    // [HOMES-OWN] true: a write goes to the home only, and the homes are written back at the points
    // x64_generator.cpp lists. false (homes_may_own_slots(): SHARP_X64_WRITE_THROUGH=1, and what a
    // debugger needs): every write goes to memory too, the old way. Read "FOR A DEBUGGER" there.
    bool homesOwnSlots = true;
    static bool homes_may_own_slots();
    void load_slot_homes();                 // every home = its slot (after C++ ran, or with a new fp)
    void load_parameter_homes();            // ... only the homes of parameters (a call just made: nothing else has a value yet)
    void sync_slot_home(Int slot);          // one home = its slot (after a write that went to memory only)
    void flush_slot_homes();                // every slot = its home (before anything else reads the frame)
    void flush_slot_home(Int slot);         // one slot = its home (before an instruction reads or changes the slot in memory)
    void write_through(Int slot, const asmjit::x86::Gp &home);    // after a change made in the home: memory too, the old way only
    asmjit::x86::Gp slot_in_register(Int slot, const asmjit::x86::Gp &scratch);            // to READ: its home, or loaded into scratch
    asmjit::Operand slot_operand(Int slot);                                                // its whole-number home, or memory
    asmjit::x86::Xmm slot_in_decimal_register(Int slot, const asmjit::x86::Xmm &scratch);
    asmjit::Operand slot_decimal_operand(Int slot);                                        // its decimal home, or memory
    asmjit::x86::Gp whole_result_register(Int slot, Int unlessSlot = -1);                  // where to compute a result for `slot`: its home, or rax
    asmjit::x86::Xmm decimal_result_register(Int slot, Int unlessSlot = -1);              // ... its decimal home, or xmm0
    void store_slot(Int slot, const asmjit::x86::Gp &from);                                // memory and home
    void store_slot_decimal(Int slot, const asmjit::x86::Xmm &from);
    void store_slot_constant(Int slot, uint64_t bits);                                     // (uses rax)

    // ---- other operands ----
    asmjit::x86::Mem local_number(Int n);              // (fp+n)->var
    asmjit::x86::Mem local_object(Int n);        // (fp+n)->obj.o
    asmjit::x86::Mem stack_number(Int n = 0);            // (sp+n)->var
    asmjit::x86::Mem stack_object(Int n = 0);      // (sp+n)->obj.o
    asmjit::x86::Mem fiber_field(size_t offset);       // a field of the fiber
    asmjit::x86::Mem thread_signal();                  // thread->signal
    asmjit::x86::Mem machine_frame_slot(int slot);           // FRAME_SCRATCH

    // ---- building blocks (x64_generator.cpp) ----
    void save_stack_registers();                    // task->sp = sp; task->ptr = ptr;
    void load_stack_registers();                  // fp = task->fp; sp = task->sp; ptr = task->ptr;
    void set_current_instruction(Int at);          // task->pc = task->rom + at;
    void call_runtime(void *target);        // call a C++ function (arguments already placed)
    void call_runtime_checked(void *target);// ... and go to the exception section if it raised one
    void divide_for_remainder(const asmjit::Label &zero);     // rdx = rax % rcx the way vm_remainder gives it; to `zero` when rcx is 0
    void divide_for_quotient(const asmjit::Label &zero);        // rax = rax / rcx the way vm_quotient gives it
    bool constant_remainder(int64_t divisor);                 // rdx = rax % divisor; false: not here (0 - the runtime raises)
    bool constant_quotient(int64_t divisor);                  // rax = rax / divisor; false: not here (0 and -1: the runtime's)
    void quotient_by_magic(uint64_t d);                       // rdx = rax / d and rcx = rax, for a d that is no power of two
    void prepare_runtime_call();          // set_current_instruction(pc) + save_stack_registers() + save_vm_registers(): what a jit_rt_ helper relies on
    asmjit::Label request_slow_path(slow_kind kind, Int at, asmjit::Label back = asmjit::Label());
    void push_stack_slot();                    // ++sp, growing the stack when it is full
    void pop_stack_slot();                     // --sp
    void load_object_or_throw();           // rax = ptr->o, or nullptr_exception
    void load_object_or_null();   // rax = ptr ? ptr->o : null
    void load_decimal_constant(double value);
    bool jump_to_instruction(Int target);       // jmp to an instruction (loop safe point when backwards)
    bool before_conditional_jump(Int target);   // the safe point of a jump backwards, BEFORE its comparison; false: no such instruction
    void jump_to_computed_instruction();             // goto the instruction whose pc is in the adx register
    void check_after_runtime_call(bool continuesHere);     // after jit_rt_call & co (memory mode)

    // ---- arithmetic on VM registers ----
    void integer_operation(asmjit::InstId inst, Int left, Int right, Int result);          // result = left op right
    void integer_compare(Int left, Int right, Int out, void (X64Generator::*set)());    // out = left ? right
    void decimal_operation(asmjit::InstId inst, Int left, Int right, Int result);
    void decimal_operation_with_constant(asmjit::InstId inst, Int vmRegister, double value);    // regs[n] op= value
    void decimal_compare(Int left, Int right);                                          // the flags of left ? right

    // regs[out] = (flags) ? 1 : 0   after a comparison
    void store_condition(Int out, void (X64Generator::*set)());
    void condition_less();  void condition_greater();  void condition_less_or_equal(); void condition_greater_or_equal();
    void condition_equal();  void condition_not_equal(); void condition_above();  void condition_above_or_equal();
    void condition_decimal_equal();           // == of decimals (a NaN is not equal)
    void condition_decimal_not_equal();          // != of decimals (a NaN is not equal)
};

} // namespace x64jit

#endif //SHARP_X64_GENERATOR_H
