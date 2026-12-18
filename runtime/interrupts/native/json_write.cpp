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
#include "../../types/field_places.h"
#include "json_write.h"
#include <cstring>
#include <vector>

#include "../../console_helper.h"            // natural_number_chars: the fewest digits that read back the same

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

// the fields of a std.data#json_value, by name (types/field_places.h)
static const char *const JSON_VALUE_NAMES[8] = { "value_kind", "number", "text", "items", "names", "count", "whole", "is_whole" };
enum { JV_KIND, JV_NUMBER, JV_TEXT, JV_ITEMS, JV_NAMES, JV_COUNT, JV_WHOLE, JV_IS_WHOLE };
static thread_local field_places<8> json_value_fields;

static inline bool json_value_like(sharp_object *v) {
    return v != nullptr && v->is_instance() && json_value_fields.of_class(vm.classes + v->class_id(), JSON_VALUE_NAMES);
}

static inline Int jv_whole(sharp_object *v, int which) { return v->whole_field_at(json_value_fields.at[which].offset, json_value_fields.at[which].kind); }
static inline double jv_decimal(sharp_object *v, int which) { return v->decimal_field_at(json_value_fields.at[which].offset); }
static inline sharp_object* jv_ref(sharp_object *v, int which) { return v->ref_field(json_value_fields.at[which].offset); }

/** a whole number as its digits: every one of them (a `double` keeps about sixteen) */
static void json_whole(std::string &out, int64_t number) {
    char digits[24];
    out.append(digits, (size_t) snprintf(digits, sizeof(digits), "%lld", (long long) number));
}

static void json_unsigned(std::string &out, uint64_t number) {
    char digits[24];
    out.append(digits, (size_t) snprintf(digits, sizeof(digits), "%llu", (unsigned long long) number));
}

static void json_new_line(std::string &out, Int indent, size_t depth) {
    if(indent > 0) {
        out.push_back('\n');
        out.append(depth * (size_t) indent, ' ');
    }
}

/** do these 8 bytes need no escaping? (a byte below 32, a quote, a backslash, 127 - and with `ascii_only` one above 127) */
static inline bool json_plain8(uint64_t x, bool ascii_only) {
    const uint64_t ones = 0x0101010101010101ULL, highs = 0x8080808080808080ULL;
    const uint64_t quote = x ^ (ones * '"'), slash = x ^ (ones * '\\'), del = x ^ (ones * 127);
    const uint64_t found = ((x - ones * 32) & ~x)                 // a byte below 32
                         | ((quote - ones) & ~quote)
                         | ((slash - ones) & ~slash)
                         | ((del - ones) & ~del);
    return ((found & highs) | (ascii_only ? (x & highs) : 0)) == 0;
}

/** how many of the first bytes of the text go out as they are (all of them: the text is plain) */
static inline size_t json_plain_run(const uint8_t *text, size_t n, bool ascii_only) {
    size_t i = 0;
    for(; i + 8 <= n; i += 8) {
        uint64_t x;
        memcpy(&x, text + i, 8);
        if(!json_plain8(x, ascii_only)) break;
    }
    for(; i < n; i++) {
        const uint8_t c = text[i];
        if(c < 32 || c == '"' || c == '\\' || c == 127 || (c >= 128 && ascii_only)) break;
    }
    return i;
}

static void json_quoted(std::string &out, sharp_object *text, bool ascii_only) {
    const std::string_view characters = text->text();
    if(json_plain_run((const uint8_t*) characters.data(), characters.size(), ascii_only) == characters.size()) {
        out.push_back('"');
        out.append(characters.data(), characters.size());
        out.push_back('"');
        return;
    }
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
            const Int kind = jv_whole(v, JV_KIND);
            if(kind == 0) {
                out.append("null");
            } else if(kind == 1) {
                out.append(jv_decimal(v, JV_NUMBER) != 0 ? "true" : "false");
            } else if(kind == 2 && jv_whole(v, JV_IS_WHOLE) != 0) {
                json_whole(out, (int64_t) jv_whole(v, JV_WHOLE));       // (a whole number: its digits, all of them)
            } else if(kind == 2) {
                const double number = jv_decimal(v, JV_NUMBER);
                if(number - number != 0) return false;              // (not a number, or endless: Sharp says so)
                char digits[48];
                out.append(digits, natural_number_chars(number, digits));
            } else if(kind == 3) {
                sharp_object *text = jv_ref(v, JV_TEXT);
                if(text == nullptr || !text->is_string()) return false;
                json_quoted(out, text, ascii_only);
            } else if(kind == 4 || kind == 5) {
                const Int total = jv_whole(v, JV_COUNT);
                if(total == 0) {
                    out.append(kind == 4 ? "[]" : "{}");
                } else {
                    sharp_object *items = jv_ref(v, JV_ITEMS);
                    if(total < 0 || items == nullptr || !items->is_object_array() || (Int) items->length() < total) return false;
                    if(kind == 5) {
                        sharp_object *names = jv_ref(v, JV_NAMES);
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
            sharp_object *name = jv_ref(top.container, JV_NAMES)->object_at(position);
            if(name == nullptr || !name->is_string()) return false;
            json_quoted(out, name, ascii_only);
            out.push_back(':');
            if(indent > 0) out.push_back(' ');
        }
        current = jv_ref(top.container, JV_ITEMS)->object_at(position);
        if(current == nullptr) return false;
    }
}

// ---- AN OBJECT OF A CLASS with `@json`, written straight from its slots
//
// The plan is a std.data#json_plan, made once for each class by the code std.json's generator
// writes; its fields, in the order the class declares them:
//
//      0  string[]     for every field of the class, in the order of the slots, what goes in front
//                      of its value: `{"id":` for the first, `,"name":` for the others
//      1  string[]     for every field, what it is:
//                          "n" a number    "b" a bool    "s" text    "e" an enum (its name)
//                          "o" an object of a class with a plan
//                          "xn" / "xb" a number or bool carried in an object (int, long?, _int64?)
//                          "l" in front of one of these: a list of them ("ls", "lo", "lln")
//      2  json_plan[]  for every field, the plan of the class an "o" in it stands for
//      3  string       what ends the object: `}`, or `{}` for a class without fields
//                      (an array of none is null)
//
// Field number i of the plan is field i of the class (sc->fields[i], at its own offset and of its
// own kind): the generator makes plans only for classes without a class above them. Everything is checked before it is read - the number of slots, what
// each slot holds, that an object is of exactly the class the field (or the list) is declared with
// (a class below it may write more) - and whatever does not fit answers "could not": the Sharp
// code the generator wrote then does the writing. So a field the compiler left out, or a plan
// another thread has not finished making, costs speed and nothing else.
//
// A program can `mutate` a class of the library and give it more fields (a test of the suite
// does that to std#list): those come after the class's own, so lists, enums and number objects
// may have more slots than are read here.
//
// As above, nothing of the VM is made during the walk.

static const int JSON_DEEPEST = 200;    // (objects within objects: past this, Sharp writes it - or finds the cycle)

static void json_number(std::string &out, double number) {
    char digits[48];
    out.append(digits, natural_number_chars(number, digits));
}

/** a number or a bool in a cell of this type; false for a number JSON cannot express (Sharp says so) */
static bool json_cell(std::string &out, vm_cell cell, data_type held, bool flag) {
    if(flag) {
        out.append((held == type_var ? cell.d != 0 : cell.i != 0) ? "true" : "false");
        return true;
    }
    if(held == type_uint64) { json_unsigned(out, (uint64_t) cell.i); return true; }
    if(held != type_var) { json_whole(out, (int64_t) cell.i); return true; }
    const double number = cell.d;
    if(number - number != 0) return false;          // (not a number, or endless)
    json_number(out, number);
    return true;
}

static bool json_object_into(sharp_object *v, sharp_object *plan, sharp_class *declared, std::string &out, int depth);

/**
 * A value that is a reference. `type` is its letters in the plan; `declared` is the class the
 * field or the array says it holds (null when it does not say).
 */
static bool json_reference(sharp_object *v, std::string_view type, sharp_object *plan, sharp_class *declared, std::string &out, int depth) {
    if(v == nullptr) { out.append("null"); return true; }
    if(type.empty() || depth >= JSON_DEEPEST) return false;

    if(type[0] == 's') {
        if(!v->is_string()) return false;
        json_quoted(out, v, false);
        return true;
    }
    if(!v->is_instance()) return false;
    sharp_class *sc = vm.classes + v->class_id();

    if(type[0] == 'o') return declared != nullptr && json_object_into(v, plan, declared, out, depth + 1);

    if(type[0] == 'e') {
        // a value of an enum is a std#_enum_: its name and its place
        static const char *const ENUM_NAMES[2] = { "name", "ordinal" };
        static thread_local field_places<2> enum_fields;
        if(declared != nullptr && sc != declared && sc != declared->base) return false;
        if(!enum_fields.of_class(sc, ENUM_NAMES) || !enum_fields.at[0].reference || enum_fields.at[1].reference) return false;
        sharp_object *name = v->ref_field(enum_fields.at[0].offset);
        if(name == nullptr || !name->holds_numbers() || !name->holds_bytes()) return false;
        json_quoted(out, name, false);
        return true;
    }

    if(type[0] == 'x') {
        // an object that is one number: its field `value`
        if(type.size() < 2 || (declared != nullptr && sc != declared) || sc->instanceFields < 1) return false;
        const sharp_field &held = sc->fields[0];
        if(held.type == nullptr || held.isArray || held.type->type > type_var) return false;
        return json_cell(out, v->get_field(held.address, held.kind), held.type->type, type[1] == 'b');
    }

    // a std#list: how many, and the array
    static const char *const LIST_NAMES[2] = { "n_elements", "data" };
    static thread_local field_places<2> list_fields;
    if(type[0] != 'l' || type.size() < 2 || (declared != nullptr && sc != declared)) return false;
    if(!list_fields.of_class(sc, LIST_NAMES) || list_fields.at[0].reference || !list_fields.at[1].reference) return false;
    const Int count = v->whole_field_at(list_fields.at[0].offset, list_fields.at[0].kind);
    sharp_object *items = v->ref_field(list_fields.at[1].offset);
    if(count == 0) { out.append("[]"); return true; }
    if(count < 0 || items == nullptr || (Int) items->length() < count) return false;

    const char each = type[1];
    out.push_back('[');
    if(each == 'n' || each == 'b') {
        if(!items->is_number_array()) return false;
        const bool unsigned_whole = items->element_type() == number_type::uint64;
        for(Int i = 0; i < count; i++) {
            if(i > 0) out.push_back(',');
            if(each == 'b') { out.append(items->decimal_at(i) != 0 ? "true" : "false"); continue; }
            if(unsigned_whole) { json_unsigned(out, (uint64_t) items->whole_at(i)); continue; }
            if(!items->holds_decimals()) { json_whole(out, items->whole_at(i)); continue; }
            const double number = items->decimal_at(i);
            if(number - number != 0) return false;
            json_number(out, number);
        }
    } else {
        if(!items->is_object_array()) return false;
        sharp_class *of = items->has_class() ? vm.classes + items->class_id() : nullptr;
        // (the elements are asked of memory a few ahead of the one that is written: see json_object_into)
        for(Int i = 0; i < count && i < 8; i++) __builtin_prefetch(items->object_at(i));
        for(Int i = 0; i < count; i++) {
            if(i + 8 < count) __builtin_prefetch(items->object_at(i + 8));
            if(i > 0) out.push_back(',');
            if(!json_reference(items->object_at(i), type.substr(1), plan, of, out, depth + 1)) return false;
        }
    }
    out.push_back(']');
    return true;
}

/** `declared`: the class `v` has to be exactly; null for the object that was asked for */
static bool json_object_into(sharp_object *v, sharp_object *plan, sharp_class *declared, std::string &out, int depth) {
    if(depth >= JSON_DEEPEST || v == nullptr || !v->is_instance()) return false;
    static const char *const PLAN_NAMES[4] = { "names", "kinds", "plans", "end" };
    static thread_local field_places<4> plan_fields;
    if(plan == nullptr || !plan->is_instance() || !plan_fields.of_class(vm.classes + plan->class_id(), PLAN_NAMES)) return false;
    sharp_object *names = plan->ref_field(plan_fields.at[0].offset), *types = plan->ref_field(plan_fields.at[1].offset),
                 *plans = plan->ref_field(plan_fields.at[2].offset), *end = plan->ref_field(plan_fields.at[3].offset);
    if(end == nullptr || !end->is_string()) return false;
    if(names != nullptr && !names->is_object_array()) return false;
    const Int count = names == nullptr ? 0 : (Int) names->length();
    if(count > 0 && (types == nullptr || !types->is_object_array() || (Int) types->length() != count
                  || plans == nullptr || !plans->is_object_array() || (Int) plans->length() != count)) return false;

    sharp_class *sc = vm.classes + v->class_id();
    if(declared != nullptr && sc != declared) return false;
    // (a class below the one the plan is of has more fields, and may write more)
    if(sc->instanceFields != count) return false;

    // THE OBJECTS THIS ONE POINTS TO are asked of memory all together, before the first of them is read. A server
    // writes pages of objects that nothing has touched for a while (a store of many thousands of them): they are not in the
    // processor's cache, and read one after the other each waits for its own trip to memory - about 40% of the time
    // of a page of users, measured. Asked together, the trips overlap.
    for(Int i = 0; i < count; i++) {
        const sharp_field &field = sc->fields[i];
        if(field.type != nullptr && !field.isArray && (field.type->type == type_class || field.type->type == type_object)) {
            __builtin_prefetch(v->ref_field(field.address));
        }
    }

    for(Int i = 0; i < count; i++) {
        sharp_object *name = names->object_at(i), *type = types->object_at(i);
        if(name == nullptr || !name->is_string() || type == nullptr || !type->is_string() || type->length() == 0) return false;
        out.append(name->text());

        const std::string_view letters = type->text();
        const sharp_field &field = sc->fields[i];
        if(field.type == nullptr || field.isArray) return false;
        const data_type held = field.type->type;
        if(letters[0] == 'n' || letters[0] == 'b') {
            if(held > type_var || !json_cell(out, v->get_field(field.address, field.kind), held, letters[0] == 'b')) return false;
        } else {
            // (a number that may be null is a field of `object`)
            if(held != type_class && held != type_object) return false;
            sharp_class *of = held == type_class ? field.type->sc : nullptr;
            if(!json_reference(v->ref_field(field.address), letters, plans->object_at(i), of, out, depth)) return false;
        }
    }
    out.append(end->text());
    return true;
}

bool json_write_object(sharp_object *root, sharp_object *plan, std::string &out) {
    return json_object_into(root, plan, nullptr, out, 0);
}

bool json_write_list(sharp_object *root, sharp_object *plan, std::string &out) {
    // (a list of objects, the way a field of that type is written: "lo")
    if(root == nullptr) return false;
    return json_reference(root, "lo", plan, nullptr, out, 0);
}
