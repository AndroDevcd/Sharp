//
// DEFLATE, decompressing (RFC 1951; sharp_native.h says what it is given and gives back).
//
// Every kind of block the format has: stored bytes, the fixed codes, codes sent with the block.
// A code is found by looking the next ten bits up in a table (most codes are that short); a
// longer one is followed bit by bit through the counts of codes per length, the way the format
// defines a code (Mark Adler's "puff" does only that; the table is in front of it for speed).
//
#include "sharp_native.h"
#include <cstring>

namespace {

const int QUICK_BITS = 10;

const uint16_t LENGTH_BASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
const uint8_t LENGTH_EXTRA[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
const uint16_t DISTANCE_BASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
                                     4097, 6145, 8193, 12289, 16385, 24577 };
const uint8_t DISTANCE_EXTRA[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
const uint8_t LENGTH_ORDER[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

/** the bits of the input, lowest first; reading past the end gives zeros and sets `short_of` */
struct bit_reader {
    const uint8_t *in;
    size_t count, at = 0;
    uint64_t held = 0;
    int bits = 0;
    bool short_of = false;

    void fill() {
        while(bits <= 56) {
            if(at < count) held |= (uint64_t) in[at++] << bits;
            else if(bits >= 64) break;
            else { at++; }                               // (zeros; counted, so that `used` can tell)
            bits += 8;
        }
    }
    uint32_t peek(int n) { if(bits < n) fill(); return (uint32_t)(held & ((1ull << n) - 1)); }
    void drop(int n) { held >>= n; bits -= n; }
    uint32_t take(int n) { if(n == 0) return 0; const uint32_t v = peek(n); drop(n); return v; }
    /** the bytes of the input taken so far (whole bytes still held back are given back) */
    size_t used() const { return at - (size_t)(bits / 8); }
};

/** a Huffman code as the format gives it: how many codes of each length, the symbols in order */
struct codes {
    uint16_t per_length[16];
    uint16_t symbols[288];
    uint16_t quick[1 << QUICK_BITS];        // by the next ten bits: (length << 12) | symbol, 0 for a longer code

    /** from the lengths of `count` symbols; false when they are no code (too many of a length) */
    bool build(const uint8_t *lengths, int count) {
        memset(per_length, 0, sizeof(per_length));
        for(int i = 0; i < count; i++) per_length[lengths[i]]++;
        per_length[0] = 0;
        int left = 1;
        for(int length = 1; length < 16; length++) {
            left = (left << 1) - per_length[length];
            if(left < 0) return false;
        }
        uint16_t first[16];
        first[1] = 0;
        for(int length = 1; length < 15; length++) first[length + 1] = (uint16_t)(first[length] + per_length[length]);
        for(int i = 0; i < count; i++) {
            if(lengths[i] != 0) symbols[first[lengths[i]]++] = (uint16_t) i;
        }
        // the table for the short codes: a code of n bits fills every place whose low n bits are it
        memset(quick, 0, sizeof(quick));
        uint32_t code = 0;
        int index = 0;
        for(int length = 1; length <= QUICK_BITS; length++) {
            for(int i = 0; i < per_length[length]; i++, index++, code++) {
                uint32_t turned = 0;
                for(int b = 0; b < length; b++) turned |= ((code >> b) & 1u) << (length - 1 - b);
                const uint16_t entry = (uint16_t)((length << 12) | symbols[index]);
                for(uint32_t place = turned; place < (1u << QUICK_BITS); place += 1u << length) quick[place] = entry;
            }
            code <<= 1;
        }
        return true;
    }

    /** the next symbol; -1 when the bits are no code */
    int next(bit_reader &from) const {
        const uint16_t entry = quick[from.peek(QUICK_BITS)];
        if(entry != 0) {
            from.drop(entry >> 12);
            return entry & 0xFFF;
        }
        // a code longer than the table: bit by bit
        int code = 0, first = 0, index = 0;
        if(from.bits < 16) from.fill();
        uint64_t stream = from.held;
        for(int length = 1; length < 16; length++) {
            code |= (int)(stream & 1);
            stream >>= 1;
            const int here = per_length[length];
            if(code - here < first) {
                from.drop(length);
                return symbols[index + (code - first)];
            }
            index += here;
            first += here;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }
};

struct fixed_codes {
    codes literals, distances;
    fixed_codes() {
        uint8_t lengths[288];
        for(int i = 0; i < 144; i++) lengths[i] = 8;
        for(int i = 144; i < 256; i++) lengths[i] = 9;
        for(int i = 256; i < 280; i++) lengths[i] = 7;
        for(int i = 280; i < 288; i++) lengths[i] = 8;
        literals.build(lengths, 288);
        for(int i = 0; i < 30; i++) lengths[i] = 5;
        distances.build(lengths, 30);
    }
};

/** the symbols of one block with these codes; 0 fine, -1 damaged, -2 no room */
int symbols_of_block(bit_reader &from, uint8_t *out, size_t room, size_t &at, const codes &literals, const codes &distances) {
    while(true) {
        if(from.at > from.count + 8) return -1;          // (reading zeros far past the end: the stream is cut off)
        const int symbol = literals.next(from);
        if(symbol < 0) return -1;
        if(symbol < 256) {
            if(at >= room) return -2;
            out[at++] = (uint8_t) symbol;
            continue;
        }
        if(symbol == 256) return from.short_of ? -1 : 0;
        if(symbol > 285) return -1;
        const int ls = symbol - 257;
        const size_t length = LENGTH_BASE[ls] + from.take(LENGTH_EXTRA[ls]);
        const int ds = distances.next(from);
        if(ds < 0 || ds > 29) return -1;
        const size_t back = DISTANCE_BASE[ds] + from.take(DISTANCE_EXTRA[ds]);
        if(back > at) return -1;
        if(at + length > room) return -2;
        // (bytes one after the other: a repeat may reach into what it is writing)
        const uint8_t *source = out + at - back;
        uint8_t *target = out + at;
        if(back >= length) memcpy(target, source, length);
        else for(size_t i = 0; i < length; i++) target[i] = source[i];
        at += length;
    }
}

}

long long sn_inflate(const uint8_t *in, size_t count, uint8_t *out, size_t room, size_t *used) {
    static const fixed_codes fixed;
    bit_reader from;
    from.in = in;
    from.count = count;
    size_t at = 0;
    bool last = false;
    while(!last) {
        last = from.take(1) != 0;
        const uint32_t kind = from.take(2);
        if(kind == 0) {
            // stored: the rest of the byte is skipped, then a length, its complement, the bytes
            from.drop(from.bits & 7);
            const uint32_t length = from.take(16), complement = from.take(16);
            if(length != (~complement & 0xFFFFu)) return -1;
            size_t start = from.used();
            if(start + length > count) return -1;
            if(at + length > room) return -2;
            memcpy(out + at, in + start, length);
            at += length;
            from.at = start + length;
            from.held = 0;
            from.bits = 0;
        } else if(kind == 1) {
            const int result = symbols_of_block(from, out, room, at, fixed.literals, fixed.distances);
            if(result != 0) return result;
        } else if(kind == 2) {
            const int literals = (int) from.take(5) + 257, distances = (int) from.take(5) + 1, orders = (int) from.take(4) + 4;
            if(literals > 286 || distances > 30) return -1;
            uint8_t lengths[320];
            memset(lengths, 0, sizeof(lengths));
            for(int i = 0; i < orders; i++) lengths[LENGTH_ORDER[i]] = (uint8_t) from.take(3);
            codes order;
            if(!order.build(lengths, 19)) return -1;
            memset(lengths, 0, sizeof(lengths));
            for(int i = 0; i < literals + distances; ) {
                const int symbol = order.next(from);
                if(symbol < 0) return -1;
                if(symbol < 16) { lengths[i++] = (uint8_t) symbol; continue; }
                int value = 0, times;
                if(symbol == 16) {
                    if(i == 0) return -1;
                    value = lengths[i - 1];
                    times = 3 + (int) from.take(2);
                } else if(symbol == 17) {
                    times = 3 + (int) from.take(3);
                } else {
                    times = 11 + (int) from.take(7);
                }
                if(i + times > literals + distances) return -1;
                while(times-- > 0) lengths[i++] = (uint8_t) value;
            }
            if(lengths[256] == 0) return -1;             // (a block must be able to end)
            codes literal_codes, distance_codes;
            if(!literal_codes.build(lengths, literals) || !distance_codes.build(lengths + literals, distances)) return -1;
            const int result = symbols_of_block(from, out, room, at, literal_codes, distance_codes);
            if(result != 0) return result;
        } else {
            return -1;
        }
        if(from.at > count + 8) return -1;
    }
    if(from.used() > count) return -1;                   // (the stream ran past the bytes given)
    if(used != nullptr) *used = from.used();
    return (long long) at;
}

long long sn_inflate_part(const uint8_t *in, size_t count, size_t start_bit, size_t dict_size, uint8_t *out, size_t room, size_t *end_bit, bool *final_block) {
    static const fixed_codes fixed;
    bit_reader from;
    from.in = in;
    from.count = count;
    from.at = start_bit >> 3;
    from.take((int)(start_bit & 7));
    size_t at = dict_size, good_at = dict_size, good_bit = start_bit;
    const size_t total_room = dict_size + room;
    bool last = false;
    while(!last) {
        int result = 0;
        last = from.take(1) != 0;
        const uint32_t kind = from.take(2);
        if(kind == 0) {
            from.drop(from.bits & 7);
            const uint32_t length = from.take(16), complement = from.take(16);
            const size_t start = from.used();
            if(from.at <= count && length != (~complement & 0xFFFFu)) result = -1;
            else if(from.at > count || start + length > count) result = -3;                 // cut off
            else if(at + length > total_room) result = -2;
            else {
                memcpy(out + at, in + start, length);
                at += length;
                from.at = start + length;
                from.held = 0;
                from.bits = 0;
            }
        } else if(kind == 1) {
            result = symbols_of_block(from, out, total_room, at, fixed.literals, fixed.distances);
        } else if(kind == 2) {
            const int literals = (int) from.take(5) + 257, distances = (int) from.take(5) + 1, orders = (int) from.take(4) + 4;
            uint8_t lengths[320];
            codes order, literal_codes, distance_codes;
            memset(lengths, 0, sizeof(lengths));
            if(literals > 286 || distances > 30) result = -1;
            else {
                for(int i = 0; i < orders; i++) lengths[LENGTH_ORDER[i]] = (uint8_t) from.take(3);
                if(!order.build(lengths, 19)) result = -1;
            }
            if(result == 0) {
                memset(lengths, 0, sizeof(lengths));
                for(int i = 0; i < literals + distances && result == 0; ) {
                    if(from.at > count + 8) { result = -3; break; }
                    const int symbol = order.next(from);
                    if(symbol < 0) { result = -1; break; }
                    if(symbol < 16) { lengths[i++] = (uint8_t) symbol; continue; }
                    int value = 0, times;
                    if(symbol == 16) {
                        if(i == 0) { result = -1; break; }
                        value = lengths[i - 1];
                        times = 3 + (int) from.take(2);
                    } else if(symbol == 17) {
                        times = 3 + (int) from.take(3);
                    } else {
                        times = 11 + (int) from.take(7);
                    }
                    if(i + times > literals + distances) { result = -1; break; }
                    while(times-- > 0) lengths[i++] = (uint8_t) value;
                }
            }
            if(result == 0 && lengths[256] == 0) result = -1;
            if(result == 0 && (!literal_codes.build(lengths, literals) || !distance_codes.build(lengths + literals, distances))) result = -1;
            if(result == 0) result = symbols_of_block(from, out, total_room, at, literal_codes, distance_codes);
        } else {
            result = -1;
        }
        const size_t bit_now = from.at * 8 - (size_t) from.bits;
        const bool past = bit_now > count * 8;
        if(result == -2 && past) result = -3;
        if(result == -1 && (past || from.at > count)) result = -3;
        if(result == 0 && past) result = -3;
        if(result == -3) { at = good_at; last = false; break; }      // the block is not all here yet: it is read again when more has come
        if(result < 0) return result;
        good_at = at;
        good_bit = bit_now;
    }
    *end_bit = good_bit;
    *final_block = last;
    return (long long)(good_at - dict_size);
}
