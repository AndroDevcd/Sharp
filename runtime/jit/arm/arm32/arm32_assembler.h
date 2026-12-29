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
    /** what decimal_arithmetic does */
    enum decimal_operation_kind { DECIMAL_PLUS, DECIMAL_MINUS, DECIMAL_TIMES, DECIMAL_BY };
    void decimal_arithmetic(decimal_operation_kind kind, int to, int left, int right);     // to = left <kind> right
    void decimal_negate(int to, int from);                                      // to = -from
    void decimal_absolute(int to, int from);                                    // to = from without its sign
    void decimal_square_root(int to, int from);
    /** the bit of register `r` in what push and pop take: several are or-ed together */
    static uint32_t one(int r) { return 1u << r; }
    /** registers first .. last, as push and pop take them */
    static uint32_t from_to(int first, int last) { uint32_t all = 0; for(int r = first; r <= last; r++) all |= one(r); return all; }
    void push(uint32_t registers);
    void pop(uint32_t registers);                                               // (popping PROGRAM is a return)
    void push_decimals(int first, int count);                                   // d<first> .. d<first + count - 1>
    void pop_decimals(int first, int count);
    void call_register(int target);                                             // blx: the target may be "Thumb" code
    void jump_register(int target);
    /** the program counter = table[index]: a jump to the address in a table of 4-byte addresses */
    void jump_through_table_at(int table, int index);

private:
    // ---- WHAT AN INSTRUCTION IS MADE OF. Every instruction is one 32-bit word: its top four bits say when it runs
    //      (the condition), the rest says which kind of instruction it is and names its registers. Each number
    //      below is the fixed part of one kind - the bits that make the word THAT instruction; the functions above
    //      put the registers, offsets and constants into the bits left free. (The names in brackets are the
    //      processor manual's.)
    enum instruction_bits : uint32_t {
        // a calculation on whole numbers:  to = left <operation> right     ("data processing")
        OPERAND_IS_A_CONSTANT   = 0x02000000u,      // right is a number written in the instruction, not a register
        SHIFTED_BY_A_REGISTER   = 0x00000010u,      // right is a register shifted by as many places as another holds
        // memory
        LOAD_OR_STORE_A_WORD    = 0x05000000u,      // 4 bytes or 1 at register + offset                 [ldr, str, ldrb, strb]
        LOAD_OR_STORE_A_WORD_INDEXED = 0x07800000u, // ... at register + (register << places)
        LOAD_OR_STORE_A_HALF    = 0x01400090u,      // 2 bytes, or 1 with its sign, at register + offset [ldrh, strh, ldrsb, ldrsh]
        LOAD_OR_STORE_A_HALF_INDEXED = 0x01800090u, // ... at register + register
        LOAD_OR_STORE_A_DECIMAL = 0x0D000B00u,      // 8 bytes to or from a decimal register             [vldr, vstr]
        // jumps and calls
        JUMP                    = 0x0A000000u,      // to a place so many words from here                [b]
        CALL                    = 0x0B000000u,      // ... leaving the way back in lr                    [bl]
        CALL_A_REGISTER         = 0x012FFF30u,      // the address is in a register                      [blx]
        JUMP_TO_A_REGISTER      = 0x012FFF10u,      //                                                   [bx]
        // multiplying
        MULTIPLY                = 0x00000090u,      // the low 32 bits of the product                    [mul]
        MULTIPLY_AND_ADD        = 0x00200090u,      //                                                   [mla]
        MULTIPLY_TO_64_BITS     = 0x00800090u,      // without signs, into two registers                 [umull]
        // several registers to and from the machine stack
        PUSH                    = 0x092D0000u,      //                                                   [stmdb sp!]
        POP                     = 0x08BD0000u,      //                                                   [ldmia sp!]
        PUSH_DECIMALS           = 0x0D2D0B00u,      //                                                   [vpush]
        POP_DECIMALS            = 0x0CBD0B00u,      //                                                   [vpop]
        // decimals (the floating point unit)
        DECIMAL_ADD             = 0x0E300B00u,      //                                                   [vadd]
        DECIMAL_SUBTRACT        = 0x0E300B40u,      //                                                   [vsub]
        DECIMAL_MULTIPLY        = 0x0E200B00u,      //                                                   [vmul]
        DECIMAL_DIVIDE          = 0x0E800B00u,      //                                                   [vdiv]
        DECIMAL_MOVE            = 0x0EB00B40u,      //                                                   [vmov d, d]
        DECIMAL_NEGATE          = 0x0EB10B40u,      //                                                   [vneg]
        DECIMAL_ABSOLUTE        = 0x0EB00BC0u,      //                                                   [vabs]
        DECIMAL_SQUARE_ROOT     = 0x0EB10BC0u,      //                                                   [vsqrt]
        DECIMAL_COMPARE         = 0x0EB40B40u,      //                                                   [vcmp]
        DECIMAL_FLAGS_TO_PROCESSOR = 0x0EF1FA10u,   // what vcmp found, into the flags jumps go by       [vmrs]
        DECIMAL_FROM_TWO_REGISTERS = 0x0C400B10u,   // its 64 bits from a low and a high register        [vmov d, r, r]
        DECIMAL_TO_TWO_REGISTERS   = 0x0C500B10u    //                                                   [vmov r, r, d]
    };
public:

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
