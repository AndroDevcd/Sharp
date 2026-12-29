//
// 32-BIT ARM INSTRUCTIONS, PUT TOGETHER BIT BY BIT.
//
// The assembler library the other machines use (AsmJit) does not know this processor. Both compilers that write
// for it - the first one (arm32_machine.cpp) and the optimizing one (jit/optimizing/arm32) - put their instructions
// together with this: every instruction is one 32-bit word ("ARM" instructions, not the shorter "Thumb" ones), and
// only instructions an ARMv6 with a floating point unit has are written - a Pi Zero runs them.
//
//      registers       r0 .. r12, STACK (r13), LR (r14), PROGRAM (r15: the program counter); decimals d0 .. d15
//      a label         new_label() gives its number, place_label() says "here"; a jump to it may be written before
//                      it is placed - install() fills the distances in
//      install()       the code, copied into memory the processor may run
//
#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>

namespace armjit {

class Arm32Assembler {
public:
    // registers
    enum { R0 = 0, R1 = 1, R2 = 2, R3 = 3, R4 = 4, R5 = 5, R6 = 6, R7 = 7, R8 = 8, R9 = 9, R10 = 10, R11 = 11, R12 = 12,
           STACK = 13, LR = 14, PROGRAM = 15 };
    // conditions
    enum { C_EQ = 0, C_NE = 1, C_HS = 2, C_LO = 3, C_MI = 4, C_PL = 5, C_HI = 8, C_LS = 9, C_GE = 10, C_LT = 11, C_GT = 12, C_LE = 13, ALWAYS = 14 };
    // operations on whole numbers ("data processing")
    enum { O_AND = 0, O_EOR = 1, O_SUB = 2, O_RSB = 3, O_ADD = 4, O_ADC = 5, O_SBC = 6, O_RSC = 7,
           O_TST = 8, O_CMP = 10, O_CMN = 11, O_ORR = 12, O_MOV = 13, O_BIC = 14, O_MVN = 15 };
    // shifts
    enum { LSL = 0, LSR = 1, ASR = 2, ROR = 3 };

    std::vector<uint32_t> words;            // the machine code: every instruction is one 32-bit word
    bool bad = false;                       // something that cannot be written was asked for: install() gives null

    /** the condition that holds exactly when `condition` does not */
    static int opposite(int condition) { return condition ^ 1; }
    /** A constant inside an instruction is 8 bits turned right by an even number of places. true: `value` can be
        written so, and `encoded` is how. */
    static bool as_constant(uint32_t value, uint32_t &encoded);

    int new_label();
    void place_label(int label);
    bool is_placed(int label) const { return places[(size_t) label] >= 0; }
    /** where a label ended up, in bytes from the start of the code */
    size_t label_offset(int label) const { return (size_t) places[(size_t) label] * 4; }

    void word(int condition, uint32_t bits);
    /** to = left <operation> (right shifted by a constant) */
    void data(int condition, int operation, bool flags, int to, int left, int right, int shift_kind = 0, int shift_by = 0);
    /** to = right shifted by the register `by` (O_MOV), or to |= that (O_ORR) */
    void data_shifted_by_register(int condition, int operation, int to, int right, int shift_kind, int by);
    void data_constant(int condition, int operation, bool flags, int to, int left, uint32_t encoded);
    void move(int to, int from);
    /** any 32 bits into a register: one instruction when they fit, else a byte at a time */
    void constant(int to, uint32_t value);
    /** to = from + amount, for any amount */
    void add_constant(int to, int from, int32_t amount);
    /** a load or store of 4 bytes or of 1 (unsigned); offset: -4095 to 4095 */
    void memory(bool load, bool byte, int reg, int base, int32_t offset);
    /** kind 1: 2 bytes unsigned (load or store), 2: 1 byte signed (load), 3: 2 bytes signed (load); offset: -255 to 255 */
    void memory_half(bool load, int kind, int reg, int base, int32_t offset);
    /** a decimal; offset: a multiple of 4, -1020 to 1020 */
    void memory_decimal(bool load, int reg, int base, int32_t offset);
    /** a jump (link: a call that comes back) - its distance is filled in by install() */
    void branch_to(int condition, int label, bool link = false);

    // ---- what the optimizing compiler's writer needs besides
    /** a load or store of 4 bytes or of 1 at base + (index << shift) */
    void memory_indexed(bool load, bool byte, int reg, int base, int index, int shift);
    /** as memory_half, at base + index */
    void memory_half_indexed(bool load, int kind, int reg, int base, int index);
    void multiply(int to, int left, int right);                                 // the low 32 bits
    void multiply_add(int to, int left, int right, int add);                    // to = left * right + add
    void multiply_long(int to_low, int to_high, int left, int right);           // all 64 bits, without signs
    void decimal_move(int to, int from);
    void decimal_from_halves(int to, int low, int high);                        // the 64 bits of a decimal from two registers
    void decimal_to_halves(int low, int high, int from);
    void decimal_compare(int left, int right);                                  // ... and its flags to the processor's
    void push(uint32_t registers);                                              // bit n: register n
    void pop(uint32_t registers);
    void call_register(int target);                                             // blx: the target may be "Thumb" code
    void jump_register(int target);

    /**
     * When the function is written: the jumps get their distances, the code is copied into memory the processor may
     * run, and its address comes back (null: it could not be done).
     */
    void *install();

private:
    struct jump_to_fill { size_t at; int label; };
    std::vector<int> places;                // each label: the word it is at, -1 while it is not placed
    std::vector<jump_to_fill> jumps;        // jumps whose distance is filled in by install()
};

} // namespace armjit
