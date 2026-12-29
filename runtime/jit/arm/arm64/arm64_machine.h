//
// The ARM JIT on 64-bit ARM: arm64_machine.cpp has the register plan and the how.
//
#pragma once

#include "../arm_machine.h"
#include "../../jit_compiler.h"

#ifdef SHARP_JIT_ARM64

#include "../../asmjit/src/asmjit/a64.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../memory/vm_stack.h"

namespace armjit {

/**
 * WHAT A FIRST PASS OVER A FUNCTION FOUND (arm_compiler.cpp writes every function twice: once to look, once for
 * good). Machine code is written front to back, and some things are only known at the end - which homes the function
 * ever writes, which VM registers it ever reads. The second pass is handed the first one's answers and leaves out
 * what they make pointless:
 *      written     the local numbers some instruction writes, by slot (the offset from FP / 16). A local that is
 *                  never written holds what memory holds: its home is never written back.
 *      vm_read     the VM registers some instruction reads from their home (bit n: register n). A home that is
 *                  never read is neither loaded (after a call, at the doors) nor kept up to date - and its CPU
 *                  register is free: the second pass gives it to one more local ("THE BORROWED HOMES").
 */
struct Arm64Facts {
    enum { SLOTS = 1024 };
    bool known = false;         // false: the first pass - everything is written as if every local were written, every register read
    bool written[SLOTS] = {};
    bool any_written = false;   // a local past the table was written: every local counts as written
    uint32_t vm_read = 0;
    bool is_written(int32_t offset) const {
        return !known || any_written || offset < 0 || offset % 16 != 0 || offset / 16 >= SLOTS || written[offset / 16];
    }
};

/**
 * Where a direct call returns to -> the function that made it, the calling instruction's last word, the bytes of the
 * machine frame the call was made from: what the record of a caller is made from when it is written late
 * (arm64_machine.cpp, "THE LIST OF CALLERS IS BEHIND").
 * A call the optimizing compiler's code makes FROM A CALLEE IT BUILT IN says three more things: whose machine frame
 * that is (`frameFunction`: the outermost function), where the calling function's frame starts in the outermost
 * one's (`firstSlot`), and the records of the calls that were never made (`builtInCallers`: jit_compiler.h).
 */
void arm64_register_call_site(uintptr_t returnAddress, void *function, uintptr_t pc, int frameBytes,
                              void *frameFunction = nullptr, int32_t firstSlot = 0,
                              const std::vector<jit_built_in_caller> &builtInCallers = {});

// THE BODY'S FRAME, for the optimizing compiler's code (jit/optimizing/arm64): it keeps a frame that starts like a
// body's - the same things at the same offsets from sp - so that the walk below reads it like any other, and so that
// taking its own part away leaves a body's frame when it falls back (arm64_machine.cpp, body_enter and "THE LIST OF
// CALLERS IS BEHIND").
//      0   x29, x30            what was there when the function was entered: x30 is where it returns to
//      16  three slots         FRAME_KEPT, FRAME_FP_BELOW_SP, FRAME_DIRECT (arm_machine.h, FrameSlot), 8 bytes each
//      40  4 bytes             1: the fiber's current / rom / fp are this function's
//      44  4 bytes             the call's index + 1, and ARM64_RECORDED when the record of the caller is written
//      48  ...                 the borrowed homes, around a call into C++ (as many as the function has)
const int ARM64_FRAME_SLOTS = 16, ARM64_FRAME_STATE_RIGHT = 40, ARM64_FRAME_CALL_INDEX = 44;
const uint32_t ARM64_RECORDED = 0x80000000u;

/** is what runs, how deep, and who called written late? (it is, but for the debug VM's SHARP_ARM_LAZY_STATE=0 - then
    the optimizing compiler, which goes by it, compiles nothing) */
bool arm64_state_is_lazy();

/** the records of the callers that are not written yet, from the frame at `frameBase` upward (arm64_machine.cpp) */
void arm64_fill_frames(::fiber *task, uint8_t *frameBase, sharp_function *function, ::stack_item *fp, int64_t frameBytes);

class Arm64Machine : public ArmMachine {
public:
    Arm64Machine(asmjit::a64::Assembler &assembler, JitErrorHandler &errors, const Arm64Facts &earlier = Arm64Facts());

    /** what this pass found, for the next one */
    Arm64Facts facts() const { Arm64Facts found = seen; found.known = true; return found; }

    /** the assembler's own label of one of ours (the compiler asks where it ended up) */
    asmjit::Label place(int label) { return labels[(size_t) label]; }

    int label() override;
    void bind(int label) override;
    void jump(int label) override;

    void v_constant(VReg to, int64_t value) override;
    void v_load(VReg to, PReg base, int32_t offset) override;
    void v_store(VReg from, PReg base, int32_t offset) override;
    void v_operation(VOp op, VReg to, VReg left, VReg right) override;
    void v_negate(VReg r) override;
    void v_flip_sign(VReg r) override;
    void v_extend(VReg r, int bits, bool is_signed) override;
    void v_compare(VReg to, VReg left, VReg right, Cond how) override;
    void v_not_zero(VReg r) override;
    void v_jump_if_not_below(VReg index, PReg size, int label) override;
    void v_jump_if_zero(VReg r, int label) override;
    void v_jump_if_not_zero(VReg r, int label) override;
    void v_jump_if(VReg left, VReg right, Cond how, bool holds, int label) override;
    void v_from_pointer(VReg to, PReg from) override;
    void v_to_pointer(PReg to, VReg from) override;
    bool can_divide() override { return true; }
    void v_divide(VReg to, VReg left, VReg right, bool remainder) override;
    bool v_from_decimal(VReg to, DReg from) override;

    void d_constant(DReg to, double value) override;
    void d_load(DReg to, PReg base, int32_t offset) override;
    void d_store(DReg from, PReg base, int32_t offset) override;
    void d_operation(DOp op, DReg to, DReg left, DReg right) override;
    void d_compare(VReg to, DReg left, DReg right, Cond how) override;
    void d_jump_if(DReg left, DReg right, Cond how, bool holds, int label) override;
    void d_from_whole(DReg to, VReg from) override;
    void d_square_root(DReg to, DReg from) override;
    void d_absolute(DReg to, DReg from) override;
    bool d_round(DReg to, DReg from, bool up) override;

    void p_constant(PReg to, uintptr_t value) override;
    void p_load(PReg to, PReg base, int32_t offset) override;
    void p_store(PReg from, PReg base, int32_t offset) override;
    void p_store_object(PReg from, PReg base, int32_t offset) override;
    void p_load_32(PReg to, PReg base, int32_t offset) override;
    void p_load_8(PReg to, PReg base, int32_t offset) override;
    void p_load_int(PReg to, PReg base, int32_t offset) override;
    void p_store_32(PReg from, PReg base, int32_t offset) override;
    void p_store_8(PReg from, PReg base, int32_t offset) override;
    void p_multiply(PReg r, uint32_t by) override;
    void p_and(PReg r, uint32_t mask) override;
    void p_move(PReg to, PReg from) override;
    void p_add(PReg to, PReg from, int32_t amount) override;
    void p_add_scaled(PReg to, PReg base, PReg index, int shift) override;
    void p_subtract(PReg to, PReg left, PReg right) override;
    void p_shift_right(PReg r, int bits) override;
    void p_low_bits(PReg r, int bits) override;
    void p_jump_if_zero(PReg r, int label) override;
    void p_jump_if_not_zero(PReg r, int label) override;
    void p_jump_if(PReg left, PReg right, PCond how, int label) override;
    void p_jump_if_equals(PReg r, int32_t value, int label) override;
    void p_jump_if_bits(PReg r, uint32_t mask, bool any_set, int label) override;
    void p_jump_if_machine_stack_below(PReg limit, int label) override;

    void item_load(VReg to, PReg base, PReg index, int bytes, bool is_signed) override;
    void item_store(VReg from, PReg base, PReg index, int bytes) override;
    void narrow_load(VReg to, PReg base, int32_t offset, int bytes, bool is_signed) override;
    void narrow_store(VReg from, PReg base, int32_t offset, int bytes) override;

    void call(void *function, const std::vector<Arg> &arguments) override;
    void result_to_value(VReg to) override;
    void result_to_pointer(PReg to) override;
    void result_to_decimal(DReg to) override;

    void door_enter() override;
    void door_leave() override;
    void body_enter() override;
    void body_return() override;
    void call_label(int label) override;
    void frame_store(int slot, PReg from) override;
    void frame_load(PReg to, int slot) override;
    void call_compiled(PReg target) override;
    void call_compiled_label(int label) override;
    int most_decimal_homes() override { return 8; }
    int most_whole_homes() override { return (int) whole_regs.size(); }
    int most_object_homes() override { return idle.size() < (size_t) MOST_OBJECT_HOMES ? (int) idle.size() : (int) MOST_OBJECT_HOMES; }
    int own_whole_homes() override { return OWN_WHOLE_HOMES; }
    int shared_homes() override { return (int) idle.size(); }
    void home_objects(const std::vector<int32_t> &offsets) override;
    void parameters_arrived(int32_t last) override;
    void return_code(int code) override;
    void jump_through_table(PReg table, PReg index) override;
    void enter_optimized_code_if_any(void *entry) override;
    void optimized_code_fell_back() override;

    void home_locals(const std::vector<int32_t> &whole, const std::vector<int32_t> &decimal) override;
    void stack_numbers_changed() override;
    void instructions_begin() override;
    void instructions_end() override;
    void write_homes_back() override;
    void write_home_back(int32_t offset) override;
    bool keeps_fiber_state(const FiberPlaces &places) override;
    void fiber_state_is_right() override;
    void fiber_state_is_behind() override;
    bool keeps_call_depth() override { return lazy_state; }
    void frame_index(VReg to) override;
    void next_call_is(uintptr_t pc) override { next_call_pc = pc; }
    void fiber_state_wanted() override;
    void callers_wanted() override;
    void next_call_is_recorded() override { next_recorded = true; }

    /** a direct call this function makes: the label right behind it (where the callee returns to) and the address of the
        calling instruction's last word; the compiler registers them once the code has its place (arm64_register_call_site) */
    struct call_site { asmjit::Label behind; uintptr_t pc; };
    const std::vector<call_site> &call_sites() const { return sites; }
    int body_frame_bytes() const { return body_frame; }
    void slot_operation(VOp op, int32_t to, int32_t left, int32_t right) override;
    void slot_operation_constant(VOp op, int32_t to, int32_t left, int64_t right) override;
    void slot_jump_if(int32_t left, int32_t right, Cond how, bool holds, int label) override;
    void slot_jump_if_constant(int32_t left, int64_t right, Cond how, bool holds, int label) override;
    void slot_jump_if_zero(int32_t slot, bool is_zero, int label) override;
    void slot_decimal_operation(DOp op, int32_t to, int32_t left, int32_t right) override;
    void slot_decimal_jump_if(int32_t left, int32_t right, Cond how, bool holds, int label) override;
    void slot_decimal_jump_if_constant(int32_t left, double right, Cond how, bool holds, int label) override;
    void slot_whole_to_decimal(int32_t to, int32_t from) override;
    bool keeps_whole_homes() override { return true; }
    void slot_load(int32_t to, PReg base, int32_t offset) override;
    void slot_narrow_load(int32_t to, PReg base, int32_t offset, int bytes, bool is_signed) override;
    void slot_store(int32_t from, PReg base, int32_t offset) override;
    void slot_narrow_store(int32_t from, PReg base, int32_t offset, int bytes) override;
    void slot_jump_if_not_below(int32_t index, PReg size, int label) override;
    void slot_item_load(int32_t to, PReg base, int32_t index, int bytes, bool is_signed) override;
    void slot_item_store(int32_t from, PReg base, int32_t index, int bytes) override;

    bool failed() override;

private:
    asmjit::a64::Assembler &a;
    JitErrorHandler &errors;
    std::vector<asmjit::Label> labels;

    asmjit::a64::Gp p(PReg r);
    asmjit::a64::Gp v(VReg r);
    asmjit::a64::Vec d(DReg r);
    void constant(const asmjit::a64::Gp &to, uint64_t value);
    asmjit::a64::Mem at(PReg base, int32_t offset, int size);

    // ---- homes (arm64_machine.cpp, "NUMBERS THAT LIVE IN CPU REGISTERS")
    int homes;                              // 0: none, 1: the VM registers, 2: and local numbers
    std::vector<int32_t> whole_homes;       // the FP offsets of the locals in x25 .. x28
    std::vector<int32_t> decimal_homes;     // the FP offsets of the locals in d8 .. d11
    int vm_home(PReg base, int32_t offset);         // which home, -1: none
    int whole_home(PReg base, int32_t offset);
    int decimal_home(PReg base, int32_t offset);
    void reload_vm_homes();
    void reload_local_homes();

    // ---- the homes of the locals own their numbers (arm64_machine.cpp, "THE HOME OWNS THE NUMBER")
    // A home is named by a bit: whole home i is bit i, decimal home i is bit DECIMAL_BIT + i.
    enum { DECIMAL_BIT = 16 };
    bool owning;                            // false (SHARP_ARM_WRITE_THROUGH=1): every write goes to memory too
    bool frame_live = false;                // between instructions_begin() and instructions_end()
    uint32_t clean = 0;                     // the homes KNOWN to hold what memory holds, at the place being written
    Arm64Facts seen;                        // what THIS pass finds (for the next one)
    Arm64Facts earlier;                     // what the pass before this one found
    bool passes_differ = false;             // this pass did what the one before said never happens: the code is not used
    /** a local's number is written (with a home or without: the next pass may give it one) */
    void local_written(int32_t offset) {
        if(offset < 0 || offset % 16 != 0 || offset / 16 >= Arm64Facts::SLOTS) seen.any_written = true;
        else seen.written[offset / 16] = true;
        if(!earlier.is_written(offset)) passes_differ = true;
    }
    void home_written(int home) { clean &= ~(1u << home); }
    void write_back(int home);
    bool vm_home_is_read(int n) const { return !earlier.known || (earlier.vm_read & (1u << n)) != 0; }

    // ---- the registers of the whole homes: x25 .. x28, and behind them THE BORROWED HOMES (arm64_machine.cpp)
    std::vector<asmjit::a64::Gp> whole_regs;
    enum { OWN_WHOLE_HOMES = 4, MOST_WHOLE_HOMES = 12, MOST_OBJECT_HOMES = 4 };
    std::vector<asmjit::a64::Gp> idle;      // the registers of the VM registers this function never reads: the ones lent out
    // ---- the objects locals hold, in borrowed registers (arm64_machine.cpp, "THE OBJECT A LOCAL HOLDS")
    std::vector<asmjit::a64::Gp> object_regs;
    std::vector<int32_t> object_homes;      // the FP offsets of the object slots kept in them
    int object_home(PReg base, int32_t offset);
    void reload_object_homes_after_cpp();
    // ---- the fiber's state, written when somebody looks (arm64_machine.cpp, "THE FIBER'S STATE IS BEHIND")
    bool lazy_state = false;
    FiberPlaces state = {};
    uintptr_t next_call_pc = 0;             // next_call_is(): for the call that is written next
    bool next_recorded = false;             // next_call_is_recorded(): the generator wrote that call's record itself
    std::vector<call_site> sites;
    void note_call_site();                  // right behind a `bl` / `blr` to a direct door
    void hand_over_call_index();            // x17 = the index of the call about to be made, for the callee's frame
    void make_fiber_state_right();          // if(!frame.state_right) { task->current, rom, fp = ours; frame.state_right = 1; }
    int body_frame = 48;                  // the bytes of the body's frame (body_enter): 48, and the places of the borrowed homes
    void save_borrowed_homes();             // around a call into C++, which is free to use those registers
    void restore_borrowed_homes();

    // ---- a local number where it can be worked on (arm64_machine.cpp, "WORKING IN THE HOMES")
    asmjit::a64::Gp whole_local(int32_t offset, const asmjit::a64::Gp &scratch);
    asmjit::a64::Gp whole_result(int32_t offset, const asmjit::a64::Gp &scratch);
    void whole_local_written(int32_t offset, const asmjit::a64::Gp &from);
    asmjit::a64::Vec decimal_local(int32_t offset, const asmjit::a64::Vec &scratch);
    asmjit::a64::Vec decimal_result(int32_t offset, const asmjit::a64::Vec &scratch);
    void decimal_local_written(int32_t offset, const asmjit::a64::Vec &from);
    void whole_operation(VOp op, const asmjit::a64::Gp &to, const asmjit::a64::Gp &left, const asmjit::a64::Gp &right);
    void jump_if_whole(Cond how, bool holds, int label);        // (after a cmp)
    void jump_if_decimal(Cond how, bool holds, int label);      // (after an fcmp)
};

} // namespace armjit

#endif // SHARP_JIT_ARM64
