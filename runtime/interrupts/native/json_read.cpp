//
// AN OBJECT OF A CLASS WITH `@json`, READ HERE: the text is gone through once and every value
// goes straight into its field - strings and arrays are made here, nothing of the program runs
// for a value.
//
// WHAT ONLY THE PROGRAM CAN DO is making an object of one of its classes (its constructor has
// to run) or a list, putting a number into an object that holds one (`int`, `_int64?`), and
// checking the rules of a class. For each of those this returns with a request, the program does
// it and calls again. So nothing here calls into the program, and everything that has to live
// across a call is in two arrays of the program (std.data#json_filling):
//
//      at     decimal[]    0 the field asked about     1 a number handed over
//                          2 where in the text         3 how many objects and lists are open
//                          4 what was asked for        then 4 for each open one:
//                          0 object or list, 1 object: the member read last / list: its field in the owner,
//                          2 nothing read in it yet, 3 object: the @required members that were there
//
//      held   object[]     0 what the program made     1 the plan asked     2 the object asked about
//                          3 the object that is read   then 2 for each open one: the object or list,
//                          and its plan (a list: the plan of the class it is a field of)
//
// THE PLAN of a class is a std.data#json_read_plan, its fields by their places:
//      0 keys (string[])  1 kinds (string[])  2 plans (json_read_plan[])  3 enums (object[])  4 rules
// and a kind is: "-" never read, "s" text, "b" bool, "n" number, "x" an object that holds a
// number, "e" enum, "o" a class with a plan, "l" + one of s n b e o (with "?" in front of it:
// an item may be null) a list. "!" in front of it all: @required.
//
// ANYTHING ELSE - text that is not JSON, a value of the wrong kind, a number that does not fit
// its field, something nested too deeply - answers "not read", and the reader in Sharp
// (std.data#json_reader) reads the text from the start: it says what is wrong, and where.
// What is accepted here is exactly what that reader accepts.
//
// THE COLLECTOR MAY RUN whenever memory is asked for. An object never moves, and every new one
// is stored into its place before the next is made.
//
#include "../../types/field_places.h"
#include "../../reflect/reflect_helpers.h"
#include "json_read.h"
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace {

constexpr Int FIXED_AT = 8, FRAME_AT = 4, FIXED_HELD = 4, FRAME_HELD = 2;
constexpr Int ASKED_NOTHING = 0, ASKED_OBJECT = 1, ASKED_LIST = 2, ASKED_NUMBER = 3, ASKED_CHECK = 4;
constexpr Int NOT_READ = -1;

struct plan_view {
    sharp_object *keys = nullptr, *kinds = nullptr, *plans = nullptr, *enums = nullptr;
    Int count = 0;
    bool rules = false;

    bool of(sharp_object *plan) {
        // the fields of a std.data#json_read_plan, by name (types/field_places.h)
        static const char *const PLAN_NAMES[5] = { "keys", "kinds", "plans", "enums", "rules" };
        static thread_local field_places<5> plan_fields;
        if(plan == nullptr || !plan->is_instance() || !plan_fields.of_class(vm.classes + plan->class_id(), PLAN_NAMES)) return false;
        keys = plan->ref_field(plan_fields.at[0].offset);
        kinds = plan->ref_field(plan_fields.at[1].offset);
        plans = plan->ref_field(plan_fields.at[2].offset);
        enums = plan->ref_field(plan_fields.at[3].offset);
        rules = plan->whole_field_at(plan_fields.at[4].offset, plan_fields.at[4].kind) != 0;
        if(keys != nullptr && !keys->is_object_array()) return false;
        count = keys == nullptr ? 0 : (Int) keys->length();
        if(count > 0 && (kinds == nullptr || !kinds->is_object_array() || (Int) kinds->length() != count
                      || plans == nullptr || !plans->is_object_array() || (Int) plans->length() != count
                      || enums == nullptr || !enums->is_object_array() || (Int) enums->length() != count)) return false;
        return true;
    }

    /** the kind of field i, without its "!"; empty when there is none */
    std::string_view kind(Int i) const {
        sharp_object *k = kinds->object_at(i);
        if(k == nullptr || !k->is_string()) return std::string_view();
        std::string_view letters = k->text();
        if(!letters.empty() && letters[0] == '!') letters.remove_prefix(1);
        return letters;
    }

    bool needed(Int i) const {
        sharp_object *k = kinds->object_at(i);
        return k != nullptr && k->is_string() && k->length() > 0 && k->text()[0] == '!';
    }
};

inline void put_object(sharp_object *owner, object *slot, sharp_object *value) {
    store_object(slot, value);
    write_barrier(owner, value, slot);
}

// the fields of a std#list and of an enum value, by name (types/field_places.h)
static const char *const LIST_NAMES[2] = { "n_elements", "data" };
static thread_local field_places<2> list_fields;
static const char *const ENUM_NAMES[2] = { "name", "ordinal" };
static thread_local field_places<2> enum_fields;

/** is this a std#list (a count and an array where a list has them)? */
inline bool list_like(sharp_object *o) {
    return o != nullptr && o->is_instance() && list_fields.of_class(vm.classes + o->class_id(), LIST_NAMES)
           && !list_fields.at[0].reference && list_fields.at[1].reference;
}
inline Int list_count(sharp_object *list) { return list->whole_field_at(list_fields.at[0].offset, list_fields.at[0].kind); }
inline void set_list_count(sharp_object *list, Int count) { list->set_whole_field_at(list_fields.at[0].offset, list_fields.at[0].kind, count); }

/** field number `n` of the class of `o`: where it is, and its kind */
inline const sharp_field& field_number(sharp_object *o, Int n) { return vm.classes[o->class_id()].fields[n]; }

/** the text, and where in it: every function answers false for what the reader in Sharp would refuse */
struct reader {
    const char *chars;
    Int count;
    Int pos;
    std::string unescaped;      // a string that has escapes is put together here

    void skip_space() {
        while(pos < count) {
            const char c = chars[pos];
            if(c != ' ' && c != '\n' && c != '\r' && c != '\t') return;
            pos++;
        }
    }

    /** the character the next thing starts with, space stepped over; 0 at the end */
    char look() {
        skip_space();
        return pos < count ? chars[pos] : 0;
    }

    static bool is_digit(char c) { return c >= '0' && c <= '9'; }

    bool word(const char *w, Int n) {
        if(pos + n > count) return false;
        for(Int i = 0; i < n; i++) { if(chars[pos + i] != w[i]) return false; }
        if(pos + n < count) {
            const unsigned char after = (unsigned char) chars[pos + n];
            // ("nullx" or "true1" are not values; what is a letter beyond ASCII is left to Sharp)
            if(after >= 128 || (after >= 'a' && after <= 'z') || (after >= 'A' && after <= 'Z') || is_digit((char) after)) return false;
        }
        pos += n;
        return true;
    }

    int hex4(Int at) const {
        if(at + 4 > count) return -1;
        int code = 0;
        for(Int i = 0; i < 4; i++) {
            const char c = chars[at + i];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if(digit < 0) return -1;
            code = code * 16 + digit;
        }
        return code;
    }

    void append_utf8(uint32_t code) {
        if(code < 0x80) {
            unescaped.push_back((char) code);
        } else if(code < 0x800) {
            unescaped.push_back((char) (0xC0 + (code >> 6)));
            unescaped.push_back((char) (0x80 + (code & 0x3F)));
        } else if(code < 0x10000) {
            unescaped.push_back((char) (0xE0 + (code >> 12)));
            unescaped.push_back((char) (0x80 + ((code >> 6) & 0x3F)));
            unescaped.push_back((char) (0x80 + (code & 0x3F)));
        } else {
            unescaped.push_back((char) (0xF0 + (code >> 18)));
            unescaped.push_back((char) (0x80 + ((code >> 12) & 0x3F)));
            unescaped.push_back((char) (0x80 + ((code >> 6) & 0x3F)));
            unescaped.push_back((char) (0x80 + (code & 0x3F)));
        }
    }

    /** the string that starts at `pos` (a `"`): its content - in the text itself, or in `unescaped` */
    bool string(std::string_view &out) {
        pos++;
        Int scan = pos;
        while(scan < count && chars[scan] != '"' && chars[scan] != '\\' && (unsigned char) chars[scan] >= 32) scan++;
        if(scan >= count) return false;
        if(chars[scan] == '"') {
            out = std::string_view(chars + pos, (size_t) (scan - pos));
            pos = scan + 1;
            return true;
        }
        unescaped.assign(chars + pos, (size_t) (scan - pos));
        pos = scan;
        for(;;) {
            if(pos >= count) return false;
            const unsigned char c = (unsigned char) chars[pos];
            if(c == '"') { pos++; break; }
            if(c < 32) return false;
            if(c != '\\') { unescaped.push_back((char) c); pos++; continue; }
            if(pos + 1 >= count) return false;
            const char escape = chars[pos + 1];
            if(escape == '"' || escape == '\\' || escape == '/') { unescaped.push_back(escape); pos += 2; }
            else if(escape == 'b') { unescaped.push_back('\b'); pos += 2; }
            else if(escape == 'f') { unescaped.push_back('\f'); pos += 2; }
            else if(escape == 'n') { unescaped.push_back('\n'); pos += 2; }
            else if(escape == 'r') { unescaped.push_back('\r'); pos += 2; }
            else if(escape == 't') { unescaped.push_back('\t'); pos += 2; }
            else if(escape == 'u') {
                int code = hex4(pos + 2);
                if(code < 0 || (code >= 0xDC00 && code <= 0xDFFF)) return false;
                if(code >= 0xD800 && code <= 0xDBFF) {
                    if(pos + 7 >= count || chars[pos + 6] != '\\' || chars[pos + 7] != 'u') return false;
                    const int low = hex4(pos + 8);
                    if(low < 0xDC00 || low > 0xDFFF) return false;
                    code = 0x10000 + (code - 0xD800) * 1024 + (low - 0xDC00);
                    pos += 12;
                } else {
                    pos += 6;
                }
                append_utf8((uint32_t) code);
            } else {
                return false;
            }
        }
        out = std::string_view(unescaped);
        return true;
    }

    /**
     * The number at `pos`, in the form JSON prescribes - worked out as json_parser's
     * read_number() does it: when the digits fit a whole number below 2^53 and the power of
     * ten is at most 22, both are exact as decimals and one multiplication or division gives
     * the correctly rounded result. (strtod, much slower, for the others only.)
     */
    bool number(double &out) {
        const Int start = pos;
        bool negative = false;
        if(pos < count && chars[pos] == '-') { negative = true; pos++; }
        if(pos >= count || !is_digit(chars[pos])) return false;
        uint64_t digits = 0;
        bool exact = true;
        Int behind_point = 0, exponent = 0;
        constexpr uint64_t FULL = 900719925474099ull;
        if(chars[pos] == '0') {
            pos++;
            if(pos < count && is_digit(chars[pos])) return false;
        } else {
            while(pos < count && is_digit(chars[pos])) {
                if(digits < FULL) digits = digits * 10 + (uint64_t) (chars[pos] - '0');
                else exact = false;
                pos++;
            }
        }
        if(pos < count && chars[pos] == '.') {
            pos++;
            if(pos >= count || !is_digit(chars[pos])) return false;
            while(pos < count && is_digit(chars[pos])) {
                if(digits < FULL) { digits = digits * 10 + (uint64_t) (chars[pos] - '0'); behind_point++; }
                else exact = false;
                pos++;
            }
        }
        if(pos < count && (chars[pos] == 'e' || chars[pos] == 'E')) {
            pos++;
            bool down = false;
            if(pos < count && (chars[pos] == '+' || chars[pos] == '-')) { down = chars[pos] == '-'; pos++; }
            if(pos >= count || !is_digit(chars[pos])) return false;
            while(pos < count && is_digit(chars[pos])) {
                if(exponent < 1000) exponent = exponent * 10 + (chars[pos] - '0');
                pos++;
            }
            if(down) exponent = -exponent;
        }

        const Int power = exponent - behind_point;
        if(exact && (digits != 0 || !negative) && power >= -22 && power <= 22) {
            static const double tens[] = { 1e0, 1e1, 1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9, 1e10, 1e11,
                                           1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22 };
            double result = (double) digits;
            result = power < 0 ? result / tens[-power] : result * tens[power];
            out = negative ? -result : result;
            return true;
        }
        char small[64];
        const Int length = pos - start;
        if(length >= (Int) sizeof(small)) return false;
        for(Int i = 0; i < length; i++) small[i] = chars[start + i];
        small[length] = 0;
        errno = 0;
        char *end = nullptr;
        out = strtod(small, &end);
        // (out of range, or a locale with another decimal point: Sharp's reader decides)
        return end == small + length && errno == 0;
    }

    /**
     * The WHOLE number at `pos` - digits with no point and no exponent, that fit 64 bits with a
     * sign - read exactly: 9007199254740993 is that number, which as a `double` it is not.
     * False, with `pos` where it was, for any other number: number() reads those.
     */
    bool whole(int64_t &out) {
        Int at = pos;
        bool negative = false;
        if(at < count && chars[at] == '-') { negative = true; at++; }
        if(at >= count || !is_digit(chars[at])) return false;
        if(chars[at] == '0' && at + 1 < count && is_digit(chars[at + 1])) return false;
        const uint64_t limit = negative ? 9223372036854775808ull : 9223372036854775807ull;
        uint64_t value = 0;
        while(at < count && is_digit(chars[at])) {
            const uint64_t digit = (uint64_t) (chars[at] - '0');
            if(value > (limit - digit) / 10) return false;
            value = value * 10 + digit;
            at++;
        }
        if(at < count && (chars[at] == '.' || chars[at] == 'e' || chars[at] == 'E')) return false;
        out = negative ? (int64_t) (0 - value) : (int64_t) value;
        pos = at;
        return true;
    }

    /** step over the value here, as far as json_reader.skip() checks it */
    bool skip() {
        const char c = look();
        if(c == '"') return skip_string();
        if(c == 't') return word("true", 4);
        if(c == 'f') return word("false", 5);
        if(c == 'n') return word("null", 4);
        if(c != '{' && c != '[') {
            double ignored;
            return (c == '-' || is_digit(c)) && number(ignored);
        }
        Int depth = 0;
        while(pos < count) {
            const char at = chars[pos];
            if(at == '"') { if(!skip_string()) return false; continue; }
            pos++;
            if(at == '{' || at == '[') depth++;
            else if(at == '}' || at == ']') {
                if(--depth == 0) return true;
            }
        }
        return false;
    }

    bool skip_string() {
        pos++;
        while(pos < count) {
            const char c = chars[pos];
            if(c == '"') { pos++; return true; }
            if(c == '\\') pos++;
            pos++;
        }
        return false;
    }
};

/** does `d` go into a whole number of this type as it is? */
bool fits(double d, data_type held) {
    if(d != std::floor(d)) return false;
    switch(held) {
        case type_int8:   return d >= -128 && d <= 127;
        case type_int16:  return d >= -32768 && d <= 32767;
        case type_int32:  return d >= -2147483648.0 && d <= 2147483647.0;
        case type_int64:  return d >= -9223372036854775808.0 && d < 9223372036854775807.0;
        case type_uint8:  return d >= 0 && d <= 255;
        case type_uint16: return d >= 0 && d <= 65535;
        case type_uint32: return d >= 0 && d <= 4294967295.0;
        case type_uint64: return d >= 0 && d < 9223372036854775807.0;
        default:          return false;
    }
}

/** does the whole number `w` go into a whole number of this type as it is? */
bool fits_whole(int64_t w, data_type held) {
    switch(held) {
        case type_int8:   return w >= -128 && w <= 127;
        case type_int16:  return w >= -32768 && w <= 32767;
        case type_int32:  return w >= -2147483648ll && w <= 2147483647ll;
        case type_int64:  return true;
        case type_uint8:  return w >= 0 && w <= 255;
        case type_uint16: return w >= 0 && w <= 65535;
        case type_uint32: return w >= 0 && w <= 4294967295ll;
        case type_uint64: return w >= 0;
        default:          return false;
    }
}

/** the value of the enum whose name this is, of the values an enum has; null for none */
sharp_object* enum_value(sharp_object *values, std::string_view name) {
    if(values == nullptr || !values->is_object_array()) return nullptr;
    for(Int i = 0; i < (Int) values->length(); i++) {
        sharp_object *value = values->object_at(i);
        if(value == nullptr || !value->is_instance()) continue;
        if(!enum_fields.of_class(vm.classes + value->class_id(), ENUM_NAMES) || !enum_fields.at[0].reference) continue;
        sharp_object *own = value->ref_field(enum_fields.at[0].offset);
        if(own != nullptr && own->holds_numbers() && own->holds_bytes() && own->text() == name) return value;
    }
    return nullptr;
}

struct filling {
    reader r;
    sharp_object *at, *held;
    double *state;
    Int depth = 0, deepest = 0;

    double &frame_at(Int frame, Int which) { return state[FIXED_AT + frame * FRAME_AT + which]; }
    object* frame_slot(Int frame, Int which) { return held->slot_at(FIXED_HELD + frame * FRAME_HELD + which); }
    sharp_object* frame_object(Int frame, Int which) { return held->object_at(FIXED_HELD + frame * FRAME_HELD + which); }
    sharp_object* slot(Int i) { return held->object_at(i); }
    void set_slot(Int i, sharp_object *value) { put_object(held, held->slot_at(i), value); }

    Int ask(Int what, sharp_object *plan, sharp_object *about, Int field) {
        set_slot(1, plan);
        set_slot(2, about);
        state[0] = (double) field;
        state[2] = (double) r.pos;
        state[3] = (double) depth;
        state[4] = (double) what;
        return what;
    }

    bool push(bool list, sharp_object *what, sharp_object *plan, Int field) {
        if(depth >= deepest) return false;
        put_object(held, frame_slot(depth, 0), what);
        put_object(held, frame_slot(depth, 1), plan);
        frame_at(depth, 0) = list ? 1 : 0;
        frame_at(depth, 1) = list ? (double) field : -1;
        frame_at(depth, 2) = 1;
        frame_at(depth, 3) = 0;
        depth++;
        return true;
    }

    /** the array of a std#list with room for one more item; null when `list` is not what it should be */
    static sharp_object* room_in(sharp_object *list, Int &used) {
        if(!list_like(list)) return nullptr;
        used = list_count(list);
        sharp_object *data = list->ref_field(list_fields.at[1].offset);
        if(data == nullptr && used == 0) {
            // a list nothing was added to yet has no array (an array of no elements is null): its first,
            // of the type its `data` field holds, as the list's own add() makes it (std/list.sharp)
            const sharp_field &kept = field_of_class(vm.classes + list->class_id(), "data");
            if(kept.type == nullptr || !kept.isArray) return nullptr;
            if(kept.type->type == type_class && kept.type->sc != nullptr) data = create_object(kept.type->sc, (Int) 4);
            else if(kept.type->type <= type_var) data = create_object((Int) 4, (data_type) kept.type->type);
            else data = create_object((Int) 4);
            put_object(list, list->field_ref(list_fields.at[1].offset), data);
            return data;
        }
        if(used < 0 || data == nullptr || !data->is_array() || used > (Int) data->length()) return nullptr;
        if(used == (Int) data->length()) {
            sharp_object *bigger = create_resized(data, used < 5 ? 10 : used * 2);
            put_object(list, list->field_ref(list_fields.at[1].offset), bigger);
            data = bigger;
        }
        return data;
    }

    static bool is_list(sharp_object *made) {
        return list_like(made);
    }

    /** what the program made for the request: into its place */
    bool take(Int asked) {
        sharp_object *made = slot(0);
        if(made == nullptr || !made->is_instance()) return false;

        if(depth == 0) {
            // the object that is read
            plan_view plan;
            sharp_object *p = slot(1);
            if(asked != ASKED_OBJECT || !plan.of(p)) return false;
            if((vm.classes + made->class_id())->instanceFields != plan.count) return false;
            set_slot(3, made);
            if(!push(false, made, p, 0)) return false;
            set_slot(0, nullptr);
            return true;
        }

        const Int frame = depth - 1;
        const bool in_list = frame_at(frame, 0) != 0;
        sharp_object *owner = frame_object(frame, 0), *owner_plan = frame_object(frame, 1);
        plan_view plan;
        if(!plan.of(owner_plan)) return false;
        const Int field = (Int) frame_at(frame, 1);
        if(field < 0 || field >= plan.count) return false;

        sharp_object *inner = nullptr;
        if(asked == ASKED_OBJECT) {
            inner = plan.plans->object_at(field);
            plan_view of_made;
            if(!of_made.of(inner)) return false;
            if((vm.classes + made->class_id())->instanceFields != of_made.count) return false;
        } else if(!is_list(made) || list_count(made) != 0) {
            return false;
        }

        if(in_list) {
            if(asked != ASKED_OBJECT) return false;
            Int used;
            sharp_object *data = room_in(owner, used);
            if(data == nullptr || !data->is_object_array()) return false;
            put_object(data, data->slot_at(used), made);
            set_list_count(owner, used + 1);
        } else {
            put_object(owner, owner->field_ref(field_number(owner, field).address), made);
        }
        if(!push(asked == ASKED_LIST, made, asked == ASKED_LIST ? owner_plan : inner, field)) return false;
        set_slot(0, nullptr);
        return true;
    }

    /** the next member of the object that is open, or its end */
    Int member() {
        const Int frame = depth - 1;
        sharp_object *target = frame_object(frame, 0), *own_plan = frame_object(frame, 1);
        plan_view plan;
        if(!plan.of(own_plan)) return NOT_READ;

        char c = r.look();
        if(c == '}') {
            r.pos++;
            const uint64_t there = (uint64_t) frame_at(frame, 3);
            for(Int i = 0; i < plan.count; i++) {
                if(plan.needed(i) && (i >= 52 || (there & (1ull << i)) == 0)) return NOT_READ;
            }
            depth--;
            if(plan.rules) {
                const Int answer = ask(ASKED_CHECK, own_plan, target, 0);
                put_object(held, frame_slot(depth, 0), nullptr);
                put_object(held, frame_slot(depth, 1), nullptr);
                return answer;
            }
            put_object(held, frame_slot(depth, 0), nullptr);
            put_object(held, frame_slot(depth, 1), nullptr);
            return 0;
        }
        if(frame_at(frame, 2) != 0) {
            frame_at(frame, 2) = 0;
        } else {
            if(c != ',') return NOT_READ;
            r.pos++;
            c = r.look();
        }
        if(c != '"') return NOT_READ;
        std::string_view name;
        if(!r.string(name)) return NOT_READ;

        // which field is it: the one after the last first, since text mostly keeps the order
        const Int guess = (Int) frame_at(frame, 1) + 1;
        Int field = -1;
        if(guess >= 0 && guess < plan.count) {
            sharp_object *key = plan.keys->object_at(guess);
            if(key != nullptr && key->is_string() && key->text() == name) field = guess;
        }
        for(Int i = 0; field < 0 && i < plan.count; i++) {
            sharp_object *key = plan.keys->object_at(i);
            if(key != nullptr && key->is_string() && key->text() == name) field = i;
        }
        if(r.look() != ':') return NOT_READ;
        r.pos++;
        frame_at(frame, 1) = (double) field;
        if(field < 0) return r.skip() ? 0 : NOT_READ;

        const std::string_view kind = plan.kind(field);
        if(kind.empty()) return NOT_READ;
        if(kind[0] == '-') return r.skip() ? 0 : NOT_READ;

        c = r.look();
        if(c == 'n') return r.word("null", 4) ? 0 : NOT_READ;      // (the field stays as the constructor made it)
        if(plan.needed(field)) {
            if(field >= 52) return NOT_READ;
            frame_at(frame, 3) = (double) ((uint64_t) frame_at(frame, 3) | (1ull << field));
        }

        sharp_class *sc = vm.classes + target->class_id();
        const sharp_field &info = sc->fields[field];
        if(info.type == nullptr || info.isArray) return NOT_READ;
        const data_type type = info.type->type;
        const bool reference = type == type_class || type == type_object;

        switch(kind[0]) {
            case 's': {
                std::string_view text;
                if(!reference || c != '"' || !r.string(text)) return NOT_READ;
                put_object(target, target->field_ref(info.address), create_string(text));
                return 0;
            }
            case 'b': {
                bool value;
                if(c == 't' && r.word("true", 4)) value = true;
                else if(c == 'f' && r.word("false", 5)) value = false;
                else return NOT_READ;
                if(type > type_var) return NOT_READ;
                if(type == type_var) target->set_decimal_field_at(info.address, value ? 1 : 0);
                else target->set_whole_field_at(info.address, info.kind, value ? 1 : 0);
                return 0;
            }
            case 'n': {
                // a whole number into a field of whole numbers: exactly, not through a `double`
                int64_t w;
                if(type < type_var && (c == '-' || reader::is_digit(c)) && r.whole(w)) {
                    if(!fits_whole(w, type)) return NOT_READ;
                    target->set_whole_field_at(info.address, info.kind, w);
                    return 0;
                }
                double d;
                if((c != '-' && !reader::is_digit(c)) || !r.number(d) || type > type_var) return NOT_READ;
                if(type == type_var) target->set_decimal_field_at(info.address, d);
                else if(fits(d, type)) target->set_whole_field_at(info.address, info.kind, (int64_t) d);
                else return NOT_READ;
                return 0;
            }
            case 'x': {
                // (a number carried in an object goes to Sharp as a `double`: a whole number that is not
                //  one exactly - past 2^53 - is left to Sharp's reader, which reads a `long` digit for digit)
                int64_t w;
                const Int before = r.pos;
                if(reference && (c == '-' || reader::is_digit(c)) && r.whole(w)) {
                    if(w > 9007199254740992ll || w < -9007199254740992ll) return NOT_READ;
                    r.pos = before;
                }
                double d;
                if(!reference || (c != '-' && !reader::is_digit(c)) || !r.number(d)) return NOT_READ;
                state[1] = d;
                return ask(ASKED_NUMBER, own_plan, target, field);
            }
            case 'e': {
                std::string_view text;
                if(!reference || c != '"' || !r.string(text)) return NOT_READ;
                sharp_object *value = enum_value(plan.enums->object_at(field), text);
                if(value != nullptr) put_object(target, target->field_ref(info.address), value);
                return 0;
            }
            case 'o':
                if(!reference || c != '{') return NOT_READ;
                r.pos++;
                return ask(ASKED_OBJECT, plan.plans->object_at(field), nullptr, field);
            case 'l':
                if(!reference || c != '[') return NOT_READ;
                r.pos++;
                return ask(ASKED_LIST, own_plan, nullptr, field);
            default:
                return NOT_READ;
        }
    }

    /** the next item of the list that is open, or its end */
    Int item() {
        const Int frame = depth - 1;
        sharp_object *list = frame_object(frame, 0), *owner_plan = frame_object(frame, 1);
        plan_view plan;
        const Int field = (Int) frame_at(frame, 1);
        if(!plan.of(owner_plan) || field < 0 || field >= plan.count || !is_list(list)) return NOT_READ;

        char c = r.look();
        if(c == ']') {
            r.pos++;
            depth--;
            put_object(held, frame_slot(depth, 0), nullptr);
            put_object(held, frame_slot(depth, 1), nullptr);
            return 0;
        }
        if(frame_at(frame, 2) != 0) {
            frame_at(frame, 2) = 0;
        } else {
            if(c != ',') return NOT_READ;
            r.pos++;
            c = r.look();
        }

        std::string_view kind = plan.kind(field);
        if(kind.size() < 2 || kind[0] != 'l') return NOT_READ;
        kind.remove_prefix(1);
        bool may_be_null = false;
        if(kind[0] == '?') {
            may_be_null = true;
            kind.remove_prefix(1);
            if(kind.empty()) return NOT_READ;
        }
        const char each = kind[0];

        if(c == 'n') {
            if(!may_be_null || !r.word("null", 4)) return NOT_READ;
            Int used;
            sharp_object *data = room_in(list, used);
            if(data == nullptr || !data->is_object_array()) return NOT_READ;
            put_object(data, data->slot_at(used), nullptr);
            set_list_count(list, used + 1);
            return 0;
        }
        if(each == 'o') {
            if(c != '{') return NOT_READ;
            r.pos++;
            return ask(ASKED_OBJECT, plan.plans->object_at(field), nullptr, field);
        }

        Int used;
        sharp_object *data = room_in(list, used);
        if(data == nullptr) return NOT_READ;
        if(each == 'n' || each == 'b') {
            if(!data->is_number_array()) return NOT_READ;
            double d;
            int64_t w;
            if(each == 'n' && !data->holds_decimals() && (c == '-' || reader::is_digit(c)) && r.whole(w)) {
                // a whole number into a list of whole numbers: exactly
                if(!fits_whole(w, (data_type) data->element_type())) return NOT_READ;
                data->set_whole_at(used, w);
                set_list_count(list, used + 1);
                return 0;
            }
            if(each == 'b') {
                if(c == 't' && r.word("true", 4)) d = 1;
                else if(c == 'f' && r.word("false", 5)) d = 0;
                else return NOT_READ;
            } else if((c != '-' && !reader::is_digit(c)) || !r.number(d)
                      || (!data->holds_decimals() && !fits(d, (data_type) data->element_type()))) {
                return NOT_READ;
            }
            data->set_decimal_at(used, d);
        } else {
            std::string_view text;
            if(!data->is_object_array() || c != '"' || !r.string(text)) return NOT_READ;
            if(each == 's') {
                sharp_object *made = create_string(text);
                put_object(data, data->slot_at(used), made);
            } else if(each == 'e') {
                sharp_object *value = enum_value(plan.enums->object_at(field), text);
                if(value == nullptr) return NOT_READ;
                put_object(data, data->slot_at(used), value);
            } else {
                return NOT_READ;
            }
        }
        set_list_count(list, used + 1);
        return 0;
    }

    Int run() {
        const Int asked = (Int) state[4];
        r.pos = (Int) state[2];
        depth = (Int) state[3];
        if(depth < 0 || depth > deepest || r.pos < 0 || r.pos > r.count) return NOT_READ;

        if(asked == ASKED_NOTHING) {
            if(r.look() != '{') return NOT_READ;
            r.pos++;
            return ask(ASKED_OBJECT, slot(1), nullptr, 0);
        }
        if(asked == ASKED_OBJECT || asked == ASKED_LIST) {
            if(!take(asked)) return NOT_READ;
        }

        while(depth > 0) {
            const Int answer = frame_at(depth - 1, 0) != 0 ? item() : member();
            if(answer != 0) return answer;
        }
        // only space may follow
        r.skip_space();
        return r.pos < r.count ? NOT_READ : 0;
    }
};

}

Int json_read_step(sharp_object *text, sharp_object *at, sharp_object *held) {
    if(text == nullptr || !text->is_string() || at == nullptr || !at->is_number_array() || !at->holds_decimals()
       || held == nullptr || !held->is_object_array()) return NOT_READ;
    const Int frames_at = ((Int) at->length() - FIXED_AT) / FRAME_AT;
    const Int frames_held = ((Int) held->length() - FIXED_HELD) / FRAME_HELD;

    static thread_local filling f;
    const std::string_view view = text->text();
    f.r.chars = view.data();
    f.r.count = (Int) view.size();
    f.at = at;
    f.held = held;
    f.state = at->elements<double>();
    f.deepest = frames_at < frames_held ? frames_at : frames_held;
    if(f.deepest <= 0) return NOT_READ;

    return f.run();
}
