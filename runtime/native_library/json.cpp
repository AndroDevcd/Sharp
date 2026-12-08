//
// Reading JSON: the text walked once, and what was found written down as a list of numbers
// (sharp_native.h says what the list holds).
//
// std.data#json_parser reads a text character by character and makes a value for each thing it
// meets. Here the READING is done - where each value begins and ends, how many members an object
// has, what a number is worth - and the making is left to the parser, which goes through the
// list instead of the text. Nothing is decided differently from the parser in Sharp: the same
// white space, the same numbers worked out the same way (the ones it hands to strtod are
// handed back, marked), and a text it refuses is refused here - without a word about why: the
// parser then reads the text itself and says what is wrong and where, as it always has.
//
// A string with an escape in it is only measured (to its closing quote); the parser resolves the
// escapes, and finds the wrong ones.
//
#include "sharp_native.h"
#include <cstring>
#include <vector>

namespace {

struct open_container {
    size_t at;              // where its entry is in the list
    int64_t count;          // values in it so far
    bool is_object;
    bool plain;             // an object: every name is a shared one, and none comes twice
    int64_t serial;         // of this container among all, on this thread: for "this name twice?"
};

// The names of members, by their characters: a text of records names the same few members over
// and over, and each is given a number the first time, and named by it after.
struct known_name {
    int64_t call = 0;       // the call it was put in by (another call's: the place is free)
    uint32_t hash = 0;
    size_t start = 0, length = 0;
    int32_t id = 0;
};
const size_t NAME_PLACES = 8192, MOST_NAMES = 4096, LONGEST_SHARED_NAME = 64;

inline bool is_space(uint8_t c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }
inline bool is_digit(uint8_t c) { return c >= '0' && c <= '9'; }

}

long long sn_json_scan(const uint8_t *text, size_t n, int64_t max_depth, const double **list) {
    static thread_local std::vector<double> tape;
    static thread_local std::vector<open_container> open;
    static thread_local std::vector<known_name> names(NAME_PLACES);
    static thread_local std::vector<int64_t> seen_in(MOST_NAMES, 0);     // name id -> serial of the object it was last met in
    static thread_local int64_t calls = 0, serials = 0;
    calls++;
    tape.clear();
    open.clear();
    int32_t name_count = 0;
    size_t i = 0;

#define SKIP_SPACE while(i < n && is_space(text[i])) i++
    SKIP_SPACE;
    while(true) {
        // ---- a value begins here
        if(i >= n) return -1;
        const uint8_t c = text[i];
        bool complete = true;
        if(c == '{' || c == '[') {
            if((int64_t) open.size() >= max_depth) return -1;
            i++;
            SKIP_SPACE;
            const bool is_object = c == '{';
            tape.push_back(is_object ? SN_JSON_OBJECT : SN_JSON_ARRAY);
            tape.push_back(0);
            if(is_object) tape.push_back(1);
            if(i < n && text[i] == (is_object ? '}' : ']')) {
                i++;
            } else {
                open.push_back({ tape.size() - (is_object ? 3 : 2), 0, is_object, true, ++serials });
                complete = false;
            }
        } else if(c == '"') {
            size_t j = i + 1;
            bool escaped = false;
            while(true) {
                if(j >= n) return -1;
                const uint8_t ch = text[j];
                if(ch == '"') break;
                if(ch == '\\') { escaped = true; j += 2; continue; }
                if(ch < 32) return -1;
                j++;
            }
            if(escaped) { tape.push_back(SN_JSON_STRING_ESCAPED); tape.push_back((double) i); }
            else { tape.push_back(SN_JSON_STRING); tape.push_back((double)(i + 1)); tape.push_back((double) j); }
            i = j + 1;
        } else if(c == '-' || is_digit(c)) {
            // the parser's own way with a number, step for step (json_parser.read_number)
            const size_t start = i;
            const bool negative = c == '-';
            if(negative) i++;
            int64_t digits = 0, behind_point = 0;
            bool fits = true;
            if(i >= n || !is_digit(text[i])) return -1;
            if(text[i] == '0') {
                i++;
                if(i < n && is_digit(text[i])) return -1;
            } else {
                while(i < n && is_digit(text[i])) {
                    if(digits < 900719925474099LL) digits = digits * 10 + (text[i] - '0');
                    else fits = false;
                    i++;
                }
            }
            if(i < n && text[i] == '.') {
                i++;
                if(i >= n || !is_digit(text[i])) return -1;
                while(i < n && is_digit(text[i])) {
                    if(digits < 900719925474099LL) { digits = digits * 10 + (text[i] - '0'); behind_point++; }
                    else fits = false;
                    i++;
                }
            }
            int64_t exponent = 0;
            if(i < n && (text[i] == 'e' || text[i] == 'E')) {
                i++;
                bool exponent_negative = false;
                if(i < n && (text[i] == '+' || text[i] == '-')) { exponent_negative = text[i] == '-'; i++; }
                if(i >= n || !is_digit(text[i])) return -1;
                while(i < n && is_digit(text[i])) {
                    if(exponent < 1000) exponent = exponent * 10 + (text[i] - '0');
                    i++;
                }
                if(exponent_negative) exponent = -exponent;
            }
            const int64_t power = exponent - behind_point;
            if(fits && (digits != 0 || !negative) && power >= -22 && power <= 22) {
                volatile double result = (double) digits;       // (volatile: one multiplication or division, never fused)
                double scale = 1;
                for(int64_t s = power < 0 ? -power : power; s > 0; s--) scale = scale * 10;
                if(power < 0) result = result / scale; else result = result * scale;
                if(negative) result = 0 - result;
                tape.push_back(SN_JSON_NUMBER);
                tape.push_back((double) result);
            } else {
                tape.push_back(SN_JSON_NUMBER_HARD);
                tape.push_back((double) start);
            }
        } else if(c == 't' && n - i >= 4 && memcmp(text + i, "true", 4) == 0) {
            tape.push_back(SN_JSON_TRUE); i += 4;
        } else if(c == 'f' && n - i >= 5 && memcmp(text + i, "false", 5) == 0) {
            tape.push_back(SN_JSON_FALSE); i += 5;
        } else if(c == 'n' && n - i >= 4 && memcmp(text + i, "null", 4) == 0) {
            tape.push_back(SN_JSON_NULL); i += 4;
        } else {
            return -1;
        }

        // ---- a value is complete: it belongs to what is open, and every container that ends here ends
        while(complete) {
            if(open.empty()) {
                SKIP_SPACE;
                if(i < n) return -1;
                *list = tape.data();
                return (long long) tape.size();
            }
            open_container &in = open.back();
            in.count++;
            SKIP_SPACE;
            if(i >= n) return -1;
            if(text[i] == ',') {
                i++;
                SKIP_SPACE;
                complete = false;
            } else if(text[i] == (in.is_object ? '}' : ']')) {
                i++;
                tape[in.at + 1] = (double) in.count;
                if(in.is_object) tape[in.at + 2] = in.plain ? 1 : 0;
                open.pop_back();
            } else {
                return -1;
            }
        }

        // ---- inside an object, the name of the member comes first
        if(!open.empty() && open.back().is_object) {
            open_container &in = open.back();
            if(i >= n || text[i] != '"') return -1;
            size_t j = i + 1;
            bool escaped = false;
            uint32_t hash = 7;
            while(true) {
                if(j >= n) return -1;
                const uint8_t ch = text[j];
                if(ch == '"') break;
                if(ch == '\\') { escaped = true; j += 2; continue; }
                if(ch < 32) return -1;
                hash = hash * 31 + ch;
                j++;
            }
            const size_t start = i + 1, length = j - start;
            if(escaped) {
                tape.push_back(SN_JSON_NAME_ESCAPED); tape.push_back((double) i);
                in.plain = false;
            } else {
                int32_t id = -1;
                bool is_new = false;
                if(length >= 1 && length <= LONGEST_SHARED_NAME) {
                    size_t place = hash & (NAME_PLACES - 1);
                    for(int tries = 0; tries < 8; tries++, place = (place + 1) & (NAME_PLACES - 1)) {
                        known_name &known = names[place];
                        if(known.call != calls) {
                            if(name_count < (int32_t) MOST_NAMES) {
                                known = { calls, hash, start, length, name_count };
                                id = name_count++;
                                is_new = true;
                            }
                            break;
                        }
                        if(known.hash == hash && known.length == length && memcmp(text + known.start, text + start, length) == 0) {
                            id = known.id;
                            break;
                        }
                    }
                }
                if(id < 0) {
                    tape.push_back(SN_JSON_NAME_ALONE); tape.push_back((double) start); tape.push_back((double) j);
                    in.plain = false;
                } else {
                    if(is_new) { tape.push_back(SN_JSON_NAME_NEW); tape.push_back((double) start); tape.push_back((double) j); }
                    else { tape.push_back(SN_JSON_NAME); tape.push_back((double) id); }
                    if(seen_in[(size_t) id] == in.serial) in.plain = false;       // (the name a second time in this object)
                    seen_in[(size_t) id] = in.serial;
                }
            }
            i = j + 1;
            SKIP_SPACE;
            if(i >= n || text[i] != ':') return -1;
            i++;
            SKIP_SPACE;
        }
    }
#undef SKIP_SPACE
}

// ---- JSON, written: a text in its quotes

static inline uint8_t* escape_u(uint8_t *out, unsigned code) {
    static const char digits[] = "0123456789abcdef";
    *out++ = '\\'; *out++ = 'u';
    *out++ = (uint8_t) digits[(code >> 12) & 15]; *out++ = (uint8_t) digits[(code >> 8) & 15];
    *out++ = (uint8_t) digits[(code >> 4) & 15];  *out++ = (uint8_t) digits[code & 15];
    return out;
}

size_t sn_json_quote(const uint8_t *text, size_t n, int ascii_only, uint8_t *out) {
    uint8_t *at = out;
    *at++ = '"';
    size_t i = 0;
    while(i < n) {
        // the characters that go out as they are, as far as they reach, in one piece
        const size_t plain_from = i;
        while(i < n) {
            const uint8_t c = text[i];
            if(c < 32 || c == '"' || c == '\\' || c == 127 || (c >= 128 && ascii_only)) break;
            i++;
        }
        if(i > plain_from) {
            memcpy(at, text + plain_from, i - plain_from);
            at += i - plain_from;
            if(i >= n) break;
        }
        const unsigned ch = text[i];
        if(ch == '"') { *at++ = '\\'; *at++ = '"'; }
        else if(ch == '\\') { *at++ = '\\'; *at++ = '\\'; }
        else if(ch == 10) { *at++ = '\\'; *at++ = 'n'; }
        else if(ch == 13) { *at++ = '\\'; *at++ = 'r'; }
        else if(ch == 9) { *at++ = '\\'; *at++ = 't'; }
        else if(ch == 8) { *at++ = '\\'; *at++ = 'b'; }
        else if(ch == 12) { *at++ = '\\'; *at++ = 'f'; }
        else if(ch < 32 || ch == 127) { at = escape_u(at, ch); }
        else {
            // (only with ascii_only) one UTF-8 character: how many bytes follow the first one?
            size_t extra = 0;
            unsigned code = ch;
            if(ch >= 0xF0 && ch < 0xF8) { extra = 3; code = ch & 0x07; }
            else if(ch >= 0xE0) { extra = 2; code = ch & 0x0F; }
            else if(ch >= 0xC0) { extra = 1; code = ch & 0x1F; }
            bool valid = extra > 0 && i + extra < n;
            for(size_t k = 1; valid && k <= extra; k++) {
                const unsigned following = text[i + k];
                if(following < 0x80 || following > 0xBF) valid = false;
                else code = code * 64 + (following & 0x3F);
            }
            if(!valid) {
                // not UTF-8: the single byte as the character with that number
                at = escape_u(at, ch);
            } else {
                i += extra;
                if(code >= 0x10000) {
                    code -= 0x10000;
                    at = escape_u(at, 0xD800 + (code >> 10));
                    at = escape_u(at, 0xDC00 + (code & 0x3FF));
                } else {
                    at = escape_u(at, code);
                }
            }
        }
        i++;
    }
    *at++ = '"';
    return (size_t) (at - out);
}
