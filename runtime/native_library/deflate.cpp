//
// DEFLATE, compressing (RFC 1951; sharp_native.h says what it is given and gives back).
//
// Two steps, as in every DEFLATE compressor:
//
//   1. REPEATS. Each place of the input is looked up in a table of "where were these three bytes
//      seen before" (a hash of them -> the last place; every place remembers the one before it
//      with the same hash - a chain). The longest repeat found on the chain, up to 32,768 bytes
//      back and 258 long, is written as (length, distance); what is no repeat as a plain byte.
//      A repeat is put off by one byte when the next place has a longer one ("lazy matching").
//   2. CODES. Bytes, lengths and distances are written in Huffman codes built FOR THE BLOCK -
//      what is frequent in it gets the short codes - and the code lengths themselves are sent
//      ahead of the block, run-length coded and Huffman coded once more.
//
// A block is at most 32,768 symbols; each gets codes of its own. `level` sets how far a chain
// is followed (1: a few places, 9: thousands) and whether repeats are put off.
//
#include "sharp_native.h"
#include <cstring>
#include <vector>
#include <algorithm>

namespace {

const int WINDOW = 32768;
const int HASH_BITS = 15;
const int MIN_MATCH = 3, MAX_MATCH = 258;
const int BLOCK_SYMBOLS = 32768;

const uint16_t LENGTH_BASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
const uint8_t LENGTH_EXTRA[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
const uint16_t DISTANCE_BASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073,
                                     4097, 6145, 8193, 12289, 16385, 24577 };
const uint8_t DISTANCE_EXTRA[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
const uint8_t LENGTH_ORDER[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };

/** bits written lowest first, as DEFLATE wants them */
struct bit_writer {
    uint8_t *out;
    size_t room, at = 0;
    uint64_t held = 0;
    int count = 0;
    bool full = false;

    void put(uint32_t value, int bits) {
        held |= (uint64_t) value << count;
        count += bits;
        while(count >= 8) {
            if(at >= room) { full = true; count = 0; return; }
            out[at++] = (uint8_t) held;
            held >>= 8;
            count -= 8;
        }
    }
    void finish() {
        if(count > 0) put(0, 8 - count);
    }
};

uint32_t reversed(uint32_t code, int bits) {
    uint32_t r = 0;
    for(int i = 0; i < bits; i++) { r = (r << 1) | (code & 1); code >>= 1; }
    return r;
}

/**
 * Code lengths for `count` symbols with these frequencies, none longer than `longest`: a Huffman
 * tree, then - where it came out deeper than allowed - the lengths evened out the way zlib and
 * miniz do it (counted per length, the overflow pushed down), and handed to the symbols most
 * frequent first. A symbol that never occurs gets length 0; at least two symbols get a code, so
 * that the code is complete.
 */
void code_lengths(const uint32_t *frequency, int count, int longest, uint8_t *lengths) {
    struct node { uint64_t weight; int left, right; };
    std::vector<int> used;
    for(int i = 0; i < count; i++) { lengths[i] = 0; if(frequency[i] > 0) used.push_back(i); }
    // a code needs two symbols: the first one or two that do not occur stand in
    for(int i = 0; used.size() < 2 && i < count; i++) {
        if(frequency[i] == 0) used.push_back(i);
    }
    std::sort(used.begin(), used.end(), [&](int a, int b) {
        const uint32_t fa = frequency[a] ? frequency[a] : 1, fb = frequency[b] ? frequency[b] : 1;
        return fa != fb ? fa < fb : a < b;
    });
    const int leaves = (int) used.size();
    std::vector<node> nodes((size_t) leaves * 2);
    for(int i = 0; i < leaves; i++) nodes[(size_t) i] = { frequency[used[(size_t) i]] ? frequency[used[(size_t) i]] : 1, -1, -1 };
    // two queues: the leaves (sorted) and the nodes made (made in rising order of weight)
    int next_leaf = 0, next_made = leaves, made = leaves;
    auto take = [&]() {
        if(next_leaf < leaves && (next_made >= made || nodes[(size_t) next_leaf].weight <= nodes[(size_t) next_made].weight)) return next_leaf++;
        return next_made++;
    };
    while(leaves - next_leaf + made - next_made > 1) {
        const int a = take(), b = take();
        nodes[(size_t) made] = { nodes[(size_t) a].weight + nodes[(size_t) b].weight, a, b };
        made++;
    }
    // how deep each leaf is
    std::vector<int> depth((size_t) made, 0);
    int per_length[64] = { 0 };
    for(int i = made - 1; i >= 0; i--) {
        if(nodes[(size_t) i].left >= 0) {
            depth[(size_t) nodes[(size_t) i].left] = depth[(size_t) i] + 1;
            depth[(size_t) nodes[(size_t) i].right] = depth[(size_t) i] + 1;
        } else {
            per_length[depth[(size_t) i] < 63 ? depth[(size_t) i] : 63]++;
        }
    }
    // none longer than allowed
    for(int i = longest + 1; i < 64; i++) { per_length[longest] += per_length[i]; per_length[i] = 0; }
    uint32_t total = 0;
    for(int i = longest; i > 0; i--) total += (uint32_t) per_length[i] << (longest - i);
    while(total > (1u << longest)) {
        per_length[longest]--;
        for(int i = longest - 1; i > 0; i--) {
            if(per_length[i] > 0) { per_length[i]--; per_length[i + 1] += 2; break; }
        }
        total--;
    }
    // the longest codes to the rarest symbols (`used` is rarest first)
    int at = 0;
    for(int length = longest; length > 0; length--) {
        for(int i = 0; i < per_length[length]; i++) lengths[used[(size_t) at++]] = (uint8_t) length;
    }
}

/** the codes of the lengths (canonical: by length, then by symbol), each written the way it is sent */
void codes_of(const uint8_t *lengths, int count, uint16_t *codes) {
    int per_length[16] = { 0 };
    uint32_t next[16] = { 0 };
    for(int i = 0; i < count; i++) per_length[lengths[i]]++;
    per_length[0] = 0;
    uint32_t code = 0;
    for(int bits = 1; bits < 16; bits++) {
        code = (code + (uint32_t) per_length[bits - 1]) << 1;
        next[bits] = code;
    }
    for(int i = 0; i < count; i++) {
        codes[i] = lengths[i] ? (uint16_t) reversed(next[lengths[i]]++, lengths[i]) : 0;
    }
}

int length_symbol(int length) {
    int s = 0;
    while(s < 28 && LENGTH_BASE[s + 1] <= length) s++;
    return s;
}
int distance_symbol(int distance) {
    int s = 0;
    while(s < 29 && DISTANCE_BASE[s + 1] <= distance) s++;
    return s;
}

struct compressor {
    const uint8_t *in;
    size_t count;
    bit_writer out;
    // a symbol is a byte (distance 0) or a repeat (its length in `literal_or_length`)
    std::vector<uint16_t> literal_or_length, distance;
    uint8_t length_symbols[259], distance_symbols_low[513];

    compressor(const uint8_t *in, size_t count, uint8_t *to, size_t room) : in(in), count(count) {
        out.out = to;
        out.room = room;
        literal_or_length.reserve(BLOCK_SYMBOLS);
        distance.reserve(BLOCK_SYMBOLS);
        for(int l = 3; l <= 258; l++) length_symbols[l] = (uint8_t) length_symbol(l);
        for(int d = 1; d <= 512; d++) distance_symbols_low[d] = (uint8_t) distance_symbol(d);
    }

    int symbol_of_distance(int d) const {
        if(d <= 512) return distance_symbols_low[d];
        return distance_symbol(d);
    }

    /** the symbols gathered so far as one block with codes of its own */
    void write_block(bool last) {
        uint32_t literal_frequency[286] = { 0 }, distance_frequency[30] = { 0 };
        const size_t symbols = literal_or_length.size();
        for(size_t i = 0; i < symbols; i++) {
            if(distance[i] == 0) literal_frequency[literal_or_length[i]]++;
            else {
                literal_frequency[257 + length_symbols[literal_or_length[i]]]++;
                distance_frequency[symbol_of_distance(distance[i])]++;
            }
        }
        literal_frequency[256] = 1;                 // the end of the block
        uint8_t literal_lengths[286], distance_lengths[30];
        uint16_t literal_codes[286], distance_codes[30];
        code_lengths(literal_frequency, 286, 15, literal_lengths);
        code_lengths(distance_frequency, 30, 15, distance_lengths);
        codes_of(literal_lengths, 286, literal_codes);
        codes_of(distance_lengths, 30, distance_codes);

        // ---- the lengths, run-length coded: 16 "the one before, 3-6 times", 17 "zero, 3-10 times", 18 "zero, 11-138 times"
        int literals = 286, distances = 30;
        while(literals > 257 && literal_lengths[literals - 1] == 0) literals--;
        while(distances > 1 && distance_lengths[distances - 1] == 0) distances--;
        uint8_t all[316];
        memcpy(all, literal_lengths, (size_t) literals);
        memcpy(all + literals, distance_lengths, (size_t) distances);
        const int total = literals + distances;
        uint8_t sent[316], sent_extra[316];
        int sent_count = 0;
        uint32_t order_frequency[19] = { 0 };
        for(int i = 0; i < total; ) {
            int run = 1;
            while(i + run < total && all[i + run] == all[i]) run++;
            const int value = all[i];
            int left = run;
            if(value == 0) {
                while(left >= 11) { const int n = left > 138 ? 138 : left; sent[sent_count] = 18; sent_extra[sent_count++] = (uint8_t)(n - 11); left -= n; }
                if(left >= 3) { sent[sent_count] = 17; sent_extra[sent_count++] = (uint8_t)(left - 3); left = 0; }
                while(left > 0) { sent[sent_count] = 0; sent_extra[sent_count++] = 0; left--; }
            } else {
                sent[sent_count] = (uint8_t) value; sent_extra[sent_count++] = 0; left--;
                while(left >= 3) { const int n = left > 6 ? 6 : left; sent[sent_count] = 16; sent_extra[sent_count++] = (uint8_t)(n - 3); left -= n; }
                while(left > 0) { sent[sent_count] = (uint8_t) value; sent_extra[sent_count++] = 0; left--; }
            }
            i += run;
        }
        for(int i = 0; i < sent_count; i++) order_frequency[sent[i]]++;
        uint8_t order_lengths[19];
        uint16_t order_codes[19];
        code_lengths(order_frequency, 19, 7, order_lengths);
        codes_of(order_lengths, 19, order_codes);
        int orders = 19;
        while(orders > 4 && order_lengths[LENGTH_ORDER[orders - 1]] == 0) orders--;

        // ---- the block: its head, the lengths, the symbols, the end
        out.put(last ? 1 : 0, 1);
        out.put(2, 2);
        out.put((uint32_t)(literals - 257), 5);
        out.put((uint32_t)(distances - 1), 5);
        out.put((uint32_t)(orders - 4), 4);
        for(int i = 0; i < orders; i++) out.put(order_lengths[LENGTH_ORDER[i]], 3);
        for(int i = 0; i < sent_count; i++) {
            out.put(order_codes[sent[i]], order_lengths[sent[i]]);
            if(sent[i] == 16) out.put(sent_extra[i], 2);
            else if(sent[i] == 17) out.put(sent_extra[i], 3);
            else if(sent[i] == 18) out.put(sent_extra[i], 7);
        }
        for(size_t i = 0; i < symbols && !out.full; i++) {
            if(distance[i] == 0) {
                out.put(literal_codes[literal_or_length[i]], literal_lengths[literal_or_length[i]]);
            } else {
                const int length = literal_or_length[i], ls = length_symbols[length];
                out.put(literal_codes[257 + ls], literal_lengths[257 + ls]);
                if(LENGTH_EXTRA[ls]) out.put((uint32_t)(length - LENGTH_BASE[ls]), LENGTH_EXTRA[ls]);
                const int ds = symbol_of_distance(distance[i]);
                out.put(distance_codes[ds], distance_lengths[ds]);
                if(DISTANCE_EXTRA[ds]) out.put((uint32_t)(distance[i] - DISTANCE_BASE[ds]), DISTANCE_EXTRA[ds]);
            }
        }
        out.put(literal_codes[256], literal_lengths[256]);
        literal_or_length.clear();
        distance.clear();
    }

    void add(int literal_or_len, int dist, bool more_follows) {
        literal_or_length.push_back((uint16_t) literal_or_len);
        distance.push_back((uint16_t) dist);
        if(literal_or_length.size() >= (size_t) BLOCK_SYMBOLS && more_follows) write_block(false);
    }

    /** `start`: the first `start` bytes of the input are history (an earlier part of the stream): repeats may point into them, they are not written again; `last_block` false ends with an empty stored block (a sync flush) instead of the end of the stream */
    size_t run(int level, bool last_block = true, int64_t start = 0) {
        if(level < 1) level = 1;
        if(level > 9) level = 9;
        // per level, as zlib sets them: a repeat this long is "good" (the next look is a quarter as
        // long), one shorter than this is put off when the next byte has a longer one, one this long
        // ends a look, and so many places of a chain are looked at
        static const int good_lengths[10] = { 0, 4, 4, 4, 4, 8, 8, 8, 32, 32 };
        static const int put_off_below[10] = { 0, 0, 0, 0, 4, 16, 16, 32, 128, 258 };
        static const int nice_lengths[10] = { 0, 8, 16, 32, 16, 32, 128, 128, 258, 258 };
        static const int chains[10] = { 0, 4, 8, 32, 16, 32, 128, 256, 1024, 4096 };
        const int good = good_lengths[level], lazy_below = put_off_below[level], enough = nice_lengths[level];
        int chain = chains[level];

        std::vector<int32_t> head((size_t) 1 << HASH_BITS, -1), before((size_t) WINDOW, -1);
        const int64_t n = (int64_t) count;
        auto hash = [&](int64_t p) {
            const uint32_t three = (uint32_t) in[p] | ((uint32_t) in[p + 1] << 8) | ((uint32_t) in[p + 2] << 16);
            return (three * 0x1E35A7BDu) >> (32 - HASH_BITS);
        };
        auto note = [&](int64_t p) {
            if(p + 2 >= n) return;
            const uint32_t h = hash(p);
            before[(size_t)(p & (WINDOW - 1))] = head[h];
            head[h] = (int32_t) p;
        };
        // the longest repeat for place p (which is not noted yet): its length, 0 for none
        auto longest = [&](int64_t p, int &back) {
            if(p + 2 >= n) return 0;
            const int64_t most = n - p < MAX_MATCH ? n - p : MAX_MATCH;
            int best = 0;
            int64_t candidate = head[hash(p)];
            for(int tries = chain; candidate >= 0 && tries > 0; tries--) {
                if(p - candidate > WINDOW) break;
                if(in[candidate + best] == in[p + best] && in[candidate] == in[p]) {
                    int length = 0;
                    // eight bytes at a time while they are the same, then the last few one by one
                    while(length + 8 <= most) {
                        uint64_t here, there;
                        memcpy(&here, in + p + length, 8);
                        memcpy(&there, in + candidate + length, 8);
                        if(here != there) break;
                        length += 8;
                    }
                    while(length < most && in[candidate + length] == in[p + length]) length++;
                    if(length > best) {
                        best = length;
                        back = (int)(p - candidate);
                        if(length >= enough || length == most) break;
                    }
                }
                const int64_t earlier = before[(size_t)(candidate & (WINDOW - 1))];
                if(earlier >= candidate) break;          // (an entry written over by a later place)
                candidate = earlier;
            }
            return best >= MIN_MATCH ? best : 0;
        };

        for(int64_t q = 0; q < start; q++) note(q);
        int64_t p = start;
        int ahead_length = -1, ahead_back = 0;           // the repeat found for p already (lazy), -1: not looked yet
        while(p < n) {
            int back = 0, length;
            if(ahead_length >= 0) { length = ahead_length; back = ahead_back; ahead_length = -1; }
            else { length = longest(p, back); note(p); }
            if(length >= MIN_MATCH && length < lazy_below && p + 1 < n) {
                // a longer repeat one byte on? then this byte goes out plain (a short look when this one is good)
                int next_back = 0;
                const int whole_chain = chain;
                if(length >= good) chain = chain / 4 + 1;
                const int next_length = longest(p + 1, next_back);
                chain = whole_chain;
                note(p + 1);
                if(next_length > length) {
                    add(in[p], 0, true);
                    p++;
                    ahead_length = next_length;
                    ahead_back = next_back;
                    continue;
                }
                add(length, back, true);
                for(int64_t q = p + 2; q < p + length; q++) note(q);
                p += length;
                continue;
            }
            if(length >= MIN_MATCH) {
                add(length, back, true);
                for(int64_t q = p + 1; q < p + length; q++) note(q);
                p += length;
            } else {
                add(in[p], 0, true);
                p++;
            }
        }
        write_block(last_block);
        if(!last_block) {
            out.put(0, 3);                                  // an empty stored block that is not the last: the bytes so far can be read
            out.finish();
            out.put(0, 16);
            out.put(0xFFFF, 16);
        } else out.finish();
        return out.full ? 0 : out.at;
    }
};

}

size_t sn_deflate_bound(size_t count) {
    // codes of a block never make a byte longer than 15 bits, and what cannot be compressed comes
    // out at about 8 bits and a little: this leaves room for both, and for the heads of the blocks
    return count + count / 4 + (count / BLOCK_SYMBOLS + 1) * 400 + 64;
}

size_t sn_deflate(const uint8_t *in, size_t count, uint8_t *out, size_t room, int level) {
    compressor work(in, count, out, room);
    return work.run(level);
}

size_t sn_deflate_part(const uint8_t *in, size_t total, size_t start, uint8_t *out, size_t room, int level, bool last_block) {
    compressor work(in, total, out, room);
    return work.run(level, last_block, (int64_t) start);
}
