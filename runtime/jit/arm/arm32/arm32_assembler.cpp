//
// See arm32_assembler.h.
//
#include "arm32_assembler.h"
#include "../../jit_compiler.h"

#ifdef SHARP_JIT_ARM32

#include <cstring>
#include <mutex>
#include <sys/mman.h>

namespace armjit {

void Arm32Assembler::word(int condition, uint32_t bits) {
    words.push_back(((uint32_t) condition << 28) | bits);
}

void Arm32Assembler::data(int condition, int operation, bool flags, int to, int left, int right, int shift_kind, int shift_by) {
    word(condition, ((uint32_t) operation << 21) | ((uint32_t) flags << 20) | ((uint32_t) left << 16) | ((uint32_t) to << 12)
                    | ((uint32_t) shift_by << 7) | ((uint32_t) shift_kind << 5) | (uint32_t) right);
}

/** (0 to 255: past 31 a shift gives 0, or the sign) */
void Arm32Assembler::data_shifted_by_register(int condition, int operation, int to, int right, int shift_kind, int by) {
    // (operation: O_MOV, or O_ORR with `to` as the left side)
    int left = operation == O_MOV ? 0 : to;
    word(condition, ((uint32_t) operation << 21) | ((uint32_t) left << 16) | ((uint32_t) to << 12)
                    | ((uint32_t) by << 8) | ((uint32_t) shift_kind << 5) | SHIFTED_BY_A_REGISTER | (uint32_t) right);
}

bool Arm32Assembler::as_constant(uint32_t value, uint32_t &encoded) {
    for(uint32_t turn = 0; turn < 16; turn++) {
        uint32_t back = turn == 0 ? value : (value << (2 * turn)) | (value >> (32 - 2 * turn));
        if(back <= 0xFF) { encoded = (turn << 8) | back; return true; }
    }
    return false;
}

void Arm32Assembler::data_constant(int condition, int operation, bool flags, int to, int left, uint32_t encoded) {
    word(condition, OPERAND_IS_A_CONSTANT |((uint32_t) operation << 21) | ((uint32_t) flags << 20) | ((uint32_t) left << 16)
                    | ((uint32_t) to << 12) | encoded);
}

void Arm32Assembler::move(int to, int from) {
    if(to != from) data(ALWAYS, O_MOV, false, to, 0, from);
}

void Arm32Assembler::constant(int to, uint32_t value) {
    uint32_t encoded;
    if(as_constant(value, encoded)) { data_constant(ALWAYS, O_MOV, false, to, 0, encoded); return; }
    if(as_constant(~value, encoded)) { data_constant(ALWAYS, O_MVN, false, to, 0, encoded); return; }
    bool first = true;
    for(int shift = 0; shift < 32; shift += 8) {
        uint32_t part = value & (0xFFu << shift);
        if(part == 0) continue;
        as_constant(part, encoded);
        if(first) data_constant(ALWAYS, O_MOV, false, to, 0, encoded);
        else data_constant(ALWAYS, O_ORR, false, to, to, encoded);
        first = false;
    }
}

/** (a byte of it at a time when it does not fit in one instruction) */
void Arm32Assembler::add_constant(int to, int from, int32_t amount) {
    if(amount == 0) { move(to, from); return; }
    int operation = amount > 0 ? O_ADD : O_SUB;
    uint32_t size = amount > 0 ? (uint32_t) amount : 0u - (uint32_t) amount;
    uint32_t encoded;
    if(as_constant(size, encoded)) { data_constant(ALWAYS, operation, false, to, from, encoded); return; }
    for(int shift = 0; shift < 32; shift += 8) {
        uint32_t part = size & (0xFFu << shift);
        if(part == 0) continue;
        as_constant(part, encoded);
        data_constant(ALWAYS, operation, false, to, from, encoded);
        from = to;
    }
}

void Arm32Assembler::memory(bool load, bool byte, int reg, int base, int32_t offset) {
    uint32_t up = offset >= 0 ? 1u : 0u, size = (uint32_t) (offset >= 0 ? offset : -offset);
    word(ALWAYS, LOAD_OR_STORE_A_WORD |(up << 23) | ((uint32_t) byte << 22) | ((uint32_t) load << 20)
                 | ((uint32_t) base << 16) | ((uint32_t) reg << 12) | size);
}

void Arm32Assembler::memory_half(bool load, int kind, int reg, int base, int32_t offset) {
    uint32_t up = offset >= 0 ? 1u : 0u, size = (uint32_t) (offset >= 0 ? offset : -offset);
    word(ALWAYS, LOAD_OR_STORE_A_HALF |(up << 23) | ((uint32_t) load << 20) | ((uint32_t) base << 16) | ((uint32_t) reg << 12)
                 | ((uint32_t) kind << 5) | ((size >> 4) << 8) | (size & 15));
}

void Arm32Assembler::memory_decimal(bool load, int reg, int base, int32_t offset) {
    uint32_t up = offset >= 0 ? 1u : 0u, size = (uint32_t) (offset >= 0 ? offset : -offset);
    word(ALWAYS, LOAD_OR_STORE_A_DECIMAL |(up << 23) | ((uint32_t) load << 20) | ((uint32_t) base << 16) | ((uint32_t) reg << 12) | (size >> 2));
}

void Arm32Assembler::branch_to(int condition, int which, bool link) {
    jump_to_fill fill; fill.at = words.size(); fill.label = which;
    jumps.push_back(fill);
    word(condition, link ? CALL : JUMP);
}

void Arm32Assembler::memory_indexed(bool load, bool byte, int reg, int base, int index, int shift) {
    word(ALWAYS, LOAD_OR_STORE_A_WORD_INDEXED |((uint32_t) byte << 22) | ((uint32_t) load << 20) | ((uint32_t) base << 16) | ((uint32_t) reg << 12)
                 | ((uint32_t) shift << 7) | (uint32_t) index);
}

void Arm32Assembler::memory_half_indexed(bool load, int kind, int reg, int base, int index) {
    word(ALWAYS, LOAD_OR_STORE_A_HALF_INDEXED |((uint32_t) load << 20) | ((uint32_t) base << 16) | ((uint32_t) reg << 12)
                 | ((uint32_t) kind << 5) | (uint32_t) index);
}

void Arm32Assembler::multiply(int to, int left, int right) {
    word(ALWAYS, MULTIPLY |((uint32_t) to << 16) | ((uint32_t) right << 8) | (uint32_t) left);
}

void Arm32Assembler::multiply_add(int to, int left, int right, int add) {
    word(ALWAYS, MULTIPLY_AND_ADD |((uint32_t) to << 16) | ((uint32_t) add << 12) | ((uint32_t) right << 8) | (uint32_t) left);
}

void Arm32Assembler::multiply_long(int to_low, int to_high, int left, int right) {
    word(ALWAYS, MULTIPLY_TO_64_BITS |((uint32_t) to_high << 16) | ((uint32_t) to_low << 12) | ((uint32_t) right << 8) | (uint32_t) left);
}

void Arm32Assembler::decimal_move(int to, int from) {
    if(to != from) word(ALWAYS, DECIMAL_MOVE |((uint32_t) to << 12) | (uint32_t) from);
}

void Arm32Assembler::decimal_from_halves(int to, int low, int high) {
    word(ALWAYS, DECIMAL_FROM_TWO_REGISTERS |((uint32_t) high << 16) | ((uint32_t) low << 12) | (uint32_t) to);
}

void Arm32Assembler::decimal_to_halves(int low, int high, int from) {
    word(ALWAYS, DECIMAL_TO_TWO_REGISTERS |((uint32_t) high << 16) | ((uint32_t) low << 12) | (uint32_t) from);
}

void Arm32Assembler::decimal_compare(int left, int right) {
    word(ALWAYS, DECIMAL_COMPARE | ((uint32_t) left << 12) | (uint32_t) right);
    word(ALWAYS, DECIMAL_FLAGS_TO_PROCESSOR);
}

void Arm32Assembler::decimal_arithmetic(decimal_operation_kind kind, int to, int left, int right) {
    const uint32_t which = kind == DECIMAL_PLUS ? DECIMAL_ADD : kind == DECIMAL_MINUS ? DECIMAL_SUBTRACT
                         : kind == DECIMAL_TIMES ? DECIMAL_MULTIPLY : DECIMAL_DIVIDE;
    word(ALWAYS, which | ((uint32_t) left << 16) | ((uint32_t) to << 12) | (uint32_t) right);
}

void Arm32Assembler::decimal_negate(int to, int from) { word(ALWAYS, DECIMAL_NEGATE | ((uint32_t) to << 12) | (uint32_t) from); }
void Arm32Assembler::decimal_absolute(int to, int from) { word(ALWAYS, DECIMAL_ABSOLUTE | ((uint32_t) to << 12) | (uint32_t) from); }
void Arm32Assembler::decimal_square_root(int to, int from) { word(ALWAYS, DECIMAL_SQUARE_ROOT | ((uint32_t) to << 12) | (uint32_t) from); }

void Arm32Assembler::push(uint32_t registers) { word(ALWAYS, PUSH | registers); }
void Arm32Assembler::pop(uint32_t registers) { word(ALWAYS, POP | registers); }
/** (the instruction names the first register and how many words follow: two for each decimal) */
void Arm32Assembler::push_decimals(int first, int count) { word(ALWAYS, PUSH_DECIMALS | ((uint32_t) first << 12) | (uint32_t) (2 * count)); }
void Arm32Assembler::pop_decimals(int first, int count) { word(ALWAYS, POP_DECIMALS | ((uint32_t) first << 12) | (uint32_t) (2 * count)); }
void Arm32Assembler::call_register(int target) { word(ALWAYS, CALL_A_REGISTER | (uint32_t) target); }
void Arm32Assembler::jump_register(int target) { word(ALWAYS, JUMP_TO_A_REGISTER | (uint32_t) target); }

/** (a load of a word at table + (index << 2), with the program counter as the register it goes into) */
void Arm32Assembler::jump_through_table_at(int table, int index) { memory_indexed(true, false, PROGRAM, table, index, 2); }

int Arm32Assembler::new_label() {
    places.push_back(-1);
    return (int) places.size() - 1;
}

void Arm32Assembler::place_label(int which) {
    places[(size_t) which] = (int) words.size();
}

// ---------------------------------------------------------------------------------
// Memory the processor may run. It is taken from the system a block at a time and handed out from
// the front; nothing is given back (compiled functions live as long as the program).
// ---------------------------------------------------------------------------------

static std::mutex memory_lock;
static uint8_t *block_at = nullptr;
static size_t block_left = 0;

static void *executable_memory(size_t bytes) {
    std::lock_guard<std::mutex> guard(memory_lock);
    bytes = (bytes + 15) & ~(size_t) 15;
    if(bytes > block_left) {
        size_t size = bytes > 256 * 1024 ? ((bytes + 4095) & ~(size_t) 4095) : 256 * 1024;
        void *got = mmap(nullptr, size, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if(got == MAP_FAILED) return nullptr;
        block_at = (uint8_t*) got;
        block_left = size;
    }
    void *result = block_at;
    block_at += bytes;
    block_left -= bytes;
    return result;
}

void *Arm32Assembler::install() {
    if(bad) return nullptr;
    // a jump holds the distance in words from two instructions after itself
    for(const jump_to_fill &fill : jumps) {
        int place = places[(size_t) fill.label];
        if(place < 0) return nullptr;
        int32_t distance = place - ((int32_t) fill.at + 2);
        words[fill.at] |= (uint32_t) distance & 0x00FFFFFFu;
    }
    void *code = executable_memory(words.size() * 4);
    if(code == nullptr) return nullptr;
    memcpy(code, words.data(), words.size() * 4);
    // the processor keeps instructions it has read: tell it these are new
    __builtin___clear_cache((char*) code, (char*) code + words.size() * 4);
    return code;
}

} // namespace armjit

#endif // SHARP_JIT_ARM32
