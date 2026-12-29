//
// The ARM JIT on 32-bit ARM: arm32_machine.cpp has the register plan and the how.
//
#pragma once

#include "../arm_machine.h"
#include "arm32_assembler.h"
#include "../../jit_compiler.h"
#include "../../../multitasking/fiber/fiber.h"
#include "../../../memory/vm_stack.h"

#ifdef SHARP_JIT_ARM32

namespace armjit {

// THE BODY'S FRAME, for the optimizing compiler's code (jit/optimizing/arm32): it keeps a frame that starts like a
// body's - the same things at the same offsets from sp - so that the walk that writes callers' records late reads it
// like any other, and so that taking its own part away leaves a body's frame when it falls back (arm32_machine.cpp,
// "THE BODY'S FRAME" and "WHAT RUNS IS BEHIND").
//      0, 4, 8     the three slots     FRAME_KEPT, FRAME_FP_BELOW_SP, FRAME_DIRECT (arm_machine.h, FrameSlot)
//      12          the thread
//      16          1: the fiber's current / rom / fp, depth and callers are this function's
//      20          the call's index + 1, and ARM32_RECORDED when the record of the caller is written
//      28          where to return to (lr)
const int ARM32_BODY_FRAME = 32, ARM32_FRAME_THREAD = 12, ARM32_FRAME_STATE_RIGHT = 16, ARM32_FRAME_CALL_INDEX = 20,
          ARM32_FRAME_RETURNS_TO = 28;
const uint32_t ARM32_RECORDED = 0x80000000u;

/**
 * Where a direct call returns to -> the function that made it, the calling instruction's last word, the bytes of the
 * machine frame the call was made from: what the record of a caller is made from when it is written late
 * (arm32_machine.cpp, "WHAT RUNS IS BEHIND").
 * A call the optimizing compiler's code makes FROM A CALLEE IT BUILT IN says three more things: whose machine frame
 * that is (`frameFunction`: the outermost function), where the calling function's frame starts in the outermost
 * one's (`firstSlot`), and the records of the calls that were never made (`builtInCallers`: jit_compiler.h).
 */
void arm32_register_call_site(uintptr_t returnAddress, void *function, uintptr_t pc, int frameBytes = ARM32_BODY_FRAME,
                              void *frameFunction = nullptr, int32_t firstSlot = 0,
                              const std::vector<jit_built_in_caller> &builtInCallers = {});

/** is what runs, how deep, and who called written late? (it is, but for the debug VM's SHARP_ARM_LAZY_STATE=0 - then
    the optimizing compiler, which goes by it, compiles nothing) */
bool arm32_state_is_lazy();

/** the records of the callers that are not written yet, from the frame at `frameBase` - `frameBytes` long - upward
    (arm32_machine.cpp) */
void arm32_fill_frames(::fiber *task, uint8_t *frameBase, sharp_function *function, ::stack_item *fp, int32_t frameBytes);

class Arm32Machine : public ArmMachine, protected Arm32Assembler {
public:
    /** when the function is written: the code in memory the processor may run, or null (arm32_assembler.h) */
    using Arm32Assembler::install;
    size_t code_bytes() { return words.size() * 4; }
    /** the instructions as they were written (the debug VM prints them: arm_compiler.cpp, SHARP_ARM_CODE) */
    const std::vector<uint32_t> &code_words() const { return words; }
    /** where a label ended up, in bytes from the start of the code */
    size_t offset_of(int label) { return label_offset(label); }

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
    void return_code(int code) override;
    void jump_through_table(PReg table, PReg index) override;

    void home_locals(const std::vector<int32_t> &whole, const std::vector<int32_t> &decimal) override;
    void stack_numbers_changed() override;
    void instructions_begin() override { frame_live = true; clean = 0; }
    void instructions_end() override { frame_live = false; }
    void write_homes_back() override;
    void write_home_back(int32_t offset) override;
    int most_decimal_homes() override { return 8; }
    bool keeps_fiber_state(const FiberPlaces &places) override;
    void fiber_state_is_right() override;
    void fiber_state_is_behind() override;
    bool keeps_call_depth() override { return lazy_state; }
    void frame_index(VReg to) override;
    void next_call_is(uintptr_t pc) override { next_call_pc = pc; }
    void fiber_state_wanted() override;
    void callers_wanted() override;
    void next_call_is_recorded() override { next_recorded = true; }
    void enter_optimized_code_if_any(void *entry) override;
    void optimized_code_fell_back() override;

    /** a direct call this function makes: the word right behind it (where the callee returns to) and the address of the
        calling instruction's last word; the compiler registers them once the code has its place (arm32_register_call_site) */
    struct call_site { size_t behind; uintptr_t pc; };
    const std::vector<call_site> &call_sites() const { return sites; }
    void slot_decimal_operation(DOp op, int32_t to, int32_t left, int32_t right) override;
    void slot_decimal_jump_if(int32_t left, int32_t right, Cond how, bool holds, int label) override;
    void slot_decimal_jump_if_constant(int32_t left, double right, Cond how, bool holds, int label) override;

    bool failed() override { return bad; }

private:
    // (the instructions, the labels, and `bad` - something that cannot be written was asked for: arm32_assembler.h)
    bool in_body = false;                  // the code being written runs with the body's frame on the stack
    int lowered = 0;                        // bytes the stack pointer is below its usual place (inside call())

    int p(PReg r);
    static int lo(VReg r);
    static int hi(VReg r);
    static int d(DReg r);
    int thread_offset() { return (in_body ? 12 : 0) + lowered; }

    int base_for(PReg base, int32_t &offset, int limit, bool in_words, int temp);
    void one_or_zero(int condition, VReg to);

    // ---- decimals in registers of the floating point unit, by their number (d0 .. d15)
    void decimal_operation(DOp op, int to, int left, int right);
    void decimal_jump_if(int left, int right, Cond how, bool holds, int label);

    // ---- homes (arm32_machine.cpp, "LOCAL DECIMALS THAT LIVE IN REGISTERS")
    std::vector<int32_t> decimal_homes;     // the FP offsets of the locals in d8 .. d15
    int decimal_home(PReg base, int32_t offset);        // the home's register, -1: none
    void reload_decimal_homes();
    // THE HOME OWNS THE DECIMAL (arm32_machine.cpp, "LOCAL DECIMALS THAT LIVE IN REGISTERS"): written back before C++
    // runs, before a direct call, the result at RET
    bool owning = true;                     // false (SHARP_ARM_WRITE_THROUGH=1): every write goes to memory too
    bool frame_live = false;                // between instructions_begin() and instructions_end()
    uint32_t clean = 0;                     // bit i: home i is KNOWN to hold what memory holds, at the place being written
    void home_written(int home_register) { clean &= ~(1u << (home_register - 8)); }

    // ---- the fiber's state and the list of callers, written when somebody looks (arm32_machine.cpp, "WHAT RUNS IS BEHIND")
    bool lazy_state = false;
    FiberPlaces state = {};
    uintptr_t next_call_pc = 0;
    bool next_recorded = false;             // next_call_is_recorded(): the generator wrote that call's record itself
    std::vector<call_site> sites;
    void make_fiber_state_right();
    void hand_over_call_index();            // r1 = the index of the call about to be made, for the callee's frame
    void note_call_site();                  // right behind a `bl` / `blx` to a direct door
    void bind_quietly(int label) { place_label(label); }      // (a label inside one straight piece: nothing about the homes changes)
    int decimal_local(int32_t offset, int scratch);     // the register a local decimal is read from
    void decimal_local_written(int32_t offset, int from);
};

} // namespace armjit

#endif // SHARP_JIT_ARM32
