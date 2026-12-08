//
// JSON, WRITTEN: the walk over a document's values. THE ONE PLACE OF THE VM THAT KNOWS HOW A
// std.data#json_value IS LAID OUT - its fields, in the order the class declares them:
//
//      0  value_kind   0 null, 1 bool, 2 number, 3 string, 4 array, 5 object
//      1  number       the number of a number; 1 / 0 for a boolean
//      2  text         the text of a string
//      3  items        the elements of an array, the values of an object's members
//      4  names        the names of an object's members
//      5  count        how many of them
//
// What does not look like that (the class was changed, and this was not) is not written: the
// answer is "could not", and json_writer writes the document in Sharp, as it does for a number
// JSON cannot express (which it then says). tests/suite/library/native_library.sharp holds the
// two against each other, so a change of the class that this misses fails there.
//
// Nothing of the VM is made during the walk (no object moves): the text grows in memory of
// this thread's own, and becomes a string at the end.
//
#include "json_write.h"
#include <cstring>
#include <vector>

std::string natural_number(double value);      // console_helper.cpp: the fewest digits that read back the same

// ---- a text in its quotes, with everything escaped that has to be, as std.data#json_writer writes
// it: `"` and `\`, the control characters (\n \r \t \b \f, the others and 127 as \u00XX) - and with
// `ascii_only` every character outside ASCII as \uXXXX (a pair of them above 0xFFFF; a byte that is
// not UTF-8 as the character with its number). `out` needs room for 6 * n + 2 bytes; how many were
// written comes back.

static inline uint8_t* escape_u(uint8_t *out, unsigned code) {
    static const char digits[] = "0123456789abcdef";
    *out++ = '\\'; *out++ = 'u';
    *out++ = (uint8_t) digits[(code >> 12) & 15]; *out++ = (uint8_t) digits[(code >> 8) & 15];
    *out++ = (uint8_t) digits[(code >> 4) & 15];  *out++ = (uint8_t) digits[code & 15];
    return out;
}

static size_t json_quote(const uint8_t *text, size_t n, int ascii_only, uint8_t *out) {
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

// ---- the walk

struct json_open { sharp_object *container; Int done; Int total; bool array; };

static inline bool json_value_like(sharp_object *v) {
    return v != nullptr && v->is_instance() && v->length() >= 6;
}

static void json_new_line(std::string &out, Int indent, size_t depth) {
    if(indent > 0) {
        out.push_back('\n');
        out.append(depth * (size_t) indent, ' ');
    }
}

static void json_quoted(std::string &out, sharp_object *text, bool ascii_only) {
    const std::string_view characters = text->text();
    const size_t before = out.size();
    out.resize(before + characters.size() * 6 + 2);
    const size_t written = json_quote((const uint8_t*) characters.data(), characters.size(), ascii_only,
                                         (uint8_t*) out.data() + before);
    out.resize(before + written);
}

bool json_write_text(sharp_object *root, Int indent, bool ascii_only, std::string &out) {
    static thread_local std::vector<json_open> open;
    open.clear();
    sharp_object *current = root;
    for(;;) {
        if(current != nullptr) {
            sharp_object *v = current;
            current = nullptr;
            if(!json_value_like(v)) return false;
            const Int kind = v->number_field(0).i;
            if(kind == 0) {
                out.append("null");
            } else if(kind == 1) {
                out.append(v->number_field(1).d != 0 ? "true" : "false");
            } else if(kind == 2) {
                const double number = v->number_field(1).d;
                if(number - number != 0) return false;              // (not a number, or endless: Sharp says so)
                if(number > -1e15 && number < 1e15 && number == (double) (int64_t) number) {
                    char digits[24];
                    char *at = digits + sizeof(digits);
                    int64_t whole = (int64_t) number;
                    const bool negative = whole < 0;
                    uint64_t left = negative ? (uint64_t) 0 - (uint64_t) whole : (uint64_t) whole;
                    do { *--at = (char) ('0' + left % 10); left /= 10; } while(left != 0);
                    if(negative) *--at = '-';
                    out.append(at, (size_t) (digits + sizeof(digits) - at));
                } else {
                    out.append(natural_number(number));
                }
            } else if(kind == 3) {
                sharp_object *text = v->field_slot(2)->o;
                if(text == nullptr || !text->is_string()) return false;
                json_quoted(out, text, ascii_only);
            } else if(kind == 4 || kind == 5) {
                const Int total = v->number_field(5).i;
                if(total == 0) {
                    out.append(kind == 4 ? "[]" : "{}");
                } else {
                    sharp_object *items = v->field_slot(3)->o;
                    if(total < 0 || items == nullptr || !items->is_object_array() || (Int) items->length() < total) return false;
                    if(kind == 5) {
                        sharp_object *names = v->field_slot(4)->o;
                        if(names == nullptr || !names->is_object_array() || (Int) names->length() < total) return false;
                    }
                    out.push_back(kind == 4 ? '[' : '{');
                    open.push_back({ v, 0, total, kind == 4 });
                }
            } else {
                return false;
            }
            continue;
        }
        if(open.empty()) return true;

        // on with the innermost open array or object
        json_open &top = open.back();
        if(top.done >= top.total) {
            const bool array = top.array;
            open.pop_back();
            json_new_line(out, indent, open.size());
            out.push_back(array ? ']' : '}');
            continue;
        }
        if(top.done > 0) out.push_back(',');
        json_new_line(out, indent, open.size());
        const Int position = top.done++;
        if(!top.array) {
            sharp_object *name = top.container->field_slot(4)->o->object_at(position);
            if(name == nullptr || !name->is_string()) return false;
            json_quoted(out, name, ascii_only);
            out.push_back(':');
            if(indent > 0) out.push_back(' ');
        }
        current = top.container->field_slot(3)->o->object_at(position);
        if(current == nullptr) return false;
    }
}
