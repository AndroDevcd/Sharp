//
// System interrupt `native_library`: the door between Sharp arrays and the native library
// (runtime/native_library/sharp_native.h - fingerprints, CRC-32, DEFLATE, regular expressions, JSON).
//
// THE ONE FILE THAT KNOWS BOTH SIDES. The native library takes bytes and lengths and knows
// nothing of the VM; this handler takes the arrays off the fiber's stack, checks them, and
// calls it. To move the native library into a shared library, this is the file that changes:
// it would look the `sn_...` functions up there, and answer "not there" (ebx = -1) when the
// library is missing - the standard library then does the work in Sharp (std.crypto,
// std.compress keep their own code for that).
//
//      ebx: which function                  what is on the stack, and what comes back
//      0   is the library there?            ebx: 1
//      1   SHA-256, 2 SHA-1, 3 MD5          pop: the data, the state (an _int64[]); ecx: the first byte,
//                                           egx: how many blocks of 64 bytes; ebx: 1
//      10  CRC-32                           pop: the data; ecx: the checksum so far; ebx: the checksum
//      20  DEFLATE, compress                pop: the data; ecx: the level (1-9); push: the stream (null: nothing written)
//      21  DEFLATE, decompress              pop: the stream; ecx: its first byte, egx: how long the result is
//                                           likely to be (0: not known); push: the data (null: none);
//                                           ebx: the bytes of the stream taken, -1 when it is damaged
//      30  a regular expression, searched   pop: the numbers (an _int64[8]: steps, ignore case, the text's length,
//                                           from, whole, capture slots, and the two "touched" numbers, which
//                                           come back changed), the memory (an _int8[]), the captures, the text,
//                                           the sets (an _int8[]), arg_b, arg_a, ops (decimal arrays); ebx: 1 found, 0 not
//      31  ... every place it fits         pop: as 30; ecx: at most so many (0: all); push: the places of the groups
//                                           of every match, one match after the other (a decimal[]; null: none);
//                                           ebx: how many matches
//      (32 and 33: native/regex_pcre2.h - the library PCRE2, runtime/interrupts/native/pcre2)
//      32  a pattern for PCRE2             pop: the pattern (a string); ecx: 1 to ignore case; ebx: its groups, the
//                                           whole match counted - or -1: no pattern; push: what is wrong then
//                                           (a string; null for a pattern), ecx: at which character
//      33  ... searched                    pop: the text, the pattern; ecx: where from, egx: at most so many (0: all),
//                                           + 1,000,000,000 to ignore case, + 2,000,000,000 for "the whole text";
//                                           push: the places of the groups of every match (a decimal[]; null: none);
//                                           ebx: how many matches; -1: no pattern; -2: given up
//      40  JSON, read                       pop: the text; ecx: how deep it may be nested; push: the list of what
//                                           is in it (a decimal[]; null when it is not JSON); ebx: 1, or -1 then
//      41  JSON, written                    pop: the document (a std.data#json_value); ecx: spaces a level is indented
//                                           by (0: all on one line), egx: 1 for nothing but ASCII; push: the text
//                                           (a string; null when this could not write it); ebx: 1, or -1 then
//      anything else                        ebx: -1
//
// A function given what it cannot use (a state too short, bytes past the end) throws
// illegal_state_exception. Nothing of the VM is made while the native library works on an
// array: an object never moves, and the collector runs only when memory is asked for - here
// that is after the work, when the result is copied into its array.
//
#include "interrupt_internal.h"
#include "../native_library/sharp_native.h"
#include "native/regex_pcre2.h"
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

std::string natural_number(double value);      // console_helper.cpp: the fewest digits that read back the same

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
    const size_t written = sn_json_quote((const uint8_t*) characters.data(), characters.size(), ascii_only,
                                         (uint8_t*) out.data() + before);
    out.resize(before + written);
}

/** the text of the document `root` into `out`; false when it could not be written here */
static bool json_written(sharp_object *root, Int indent, bool ascii_only, std::string &out) {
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

/** the bytes of an array of 1-byte numbers (or a string) and how many (null: none) */
static const uint8_t* bytes_of(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the native library works on an array of bytes (an _int8[])");
    count = data->length();
    return data->elements<uint8_t>();
}

/** a new _int8[] holding these bytes, pushed (null for no bytes) */
static void push_bytes(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

void op_native_library(Int interrupt) {
    auto task = thread_self->task;
    const Int which = registers[EBX].i;

    if(which == 0) {
        registers[EBX].i = 1;
        return;
    }
    if(which >= 1 && which <= 3) {
        size_t count;
        const uint8_t *data = bytes_of(pop_stack_object.o, count);
        sharp_object *state = pop_stack_object.o;
        const Int from = registers[ECX].i, blocks = registers[EGX].i;
        const size_t words = which == 1 ? 8 : which == 2 ? 5 : 4;
        if(state == nullptr || !state->is_number_array() || state->element_bytes() != 8 || state->length() < words)
            throw vm_exception(vm.ill_state_except, "the state of a hash is an _int64[] of its numbers");
        if(from < 0 || blocks < 0 || (size_t) from + (size_t) blocks * 64 > count)
            throw vm_exception(vm.ill_state_except, "the blocks of a hash reach past the end of the data");
        int64_t *numbers = state->elements<int64_t>();
        if(which == 1) sn_sha256_blocks(numbers, data + from, (size_t) blocks);
        else if(which == 2) sn_sha1_blocks(numbers, data + from, (size_t) blocks);
        else sn_md5_blocks(numbers, data + from, (size_t) blocks);
        registers[EBX].i = 1;
        return;
    }
    if(which == 10) {
        size_t count;
        const uint8_t *data = bytes_of(pop_stack_object.o, count);
        registers[EBX].i = (Int) sn_crc32((uint32_t) registers[ECX].i, data, count);
        return;
    }
    if(which == 20) {
        size_t count;
        const uint8_t *data = bytes_of(pop_stack_object.o, count);
        const size_t room = sn_deflate_bound(count);
        uint8_t *stream = (uint8_t*) malloc(room);
        if(stream == nullptr) throw vm_exception(vm.ill_state_except, "no memory to compress into");
        const size_t written = sn_deflate(data, count, stream, room, (int) registers[ECX].i);
        // (the data is no longer needed: from here on memory may be asked of the VM)
        try {
            push_bytes(stream, written);
        } catch(...) {
            free(stream);
            throw;
        }
        free(stream);
        registers[EBX].i = 1;
        return;
    }
    if(which == 21) {
        size_t count;
        const uint8_t *stream = bytes_of(pop_stack_object.o, count);
        const Int from = registers[ECX].i, likely = registers[EGX].i;
        if(from < 0 || (size_t) from > count)
            throw vm_exception(vm.ill_state_except, "the stream begins past the end of the data");
        size_t room = likely > 0 ? (size_t) likely : (count - (size_t) from) * 4 + 1024;
        uint8_t *data = nullptr;
        long long made = -2;
        size_t used = 0;
        while(made == -2) {
            free(data);
            data = (uint8_t*) malloc(room);
            if(data == nullptr) throw vm_exception(vm.ill_state_except, "no memory to decompress into");
            made = sn_inflate(stream + from, count - (size_t) from, data, room, &used);
            // (DEFLATE makes a byte into 1,032 at the very most: a stream that wants more room than that is damaged)
            if(made == -2 && room > (count - (size_t) from) * 1032 + 4096) made = -1;
            room = room * 2 + 4096;
        }
        if(made < 0) {
            free(data);
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        try {
            push_bytes(data, (size_t) made);
        } catch(...) {
            free(data);
            throw;
        }
        free(data);
        registers[EBX].i = (Int) used;
        return;
    }
    if(which == 30 || which == 31) {
        sharp_object *numbers = pop_stack_object.o;
        sharp_object *memory = pop_stack_object.o;
        sharp_object *captures = pop_stack_object.o;
        sharp_object *text = pop_stack_object.o;
        sharp_object *sets = pop_stack_object.o;
        sharp_object *second = pop_stack_object.o;
        sharp_object *first = pop_stack_object.o;
        sharp_object *ops = pop_stack_object.o;
        auto decimals = [](sharp_object *o, size_t least) {
            return o != nullptr && o->is_number_array() && o->holds_decimals() && o->length() >= least;
        };
        if(numbers == nullptr || !numbers->is_number_array() || numbers->element_bytes() != 8 || numbers->length() < 8)
            throw vm_exception(vm.ill_state_except, "a regular expression's numbers are an _int64[8]");
        int64_t *about = numbers->elements<int64_t>();
        const int64_t steps = about[0], n = about[2], from = about[3], slots = about[5];
        size_t count;
        const uint8_t *characters = bytes_of(text, count);
        size_t room;
        const uint8_t *tried = bytes_of(memory, room);
        size_t set_bytes;
        const uint8_t *members = bytes_of(sets, set_bytes);
        const size_t set_count = set_bytes / 256;
        if(steps < 1 || n < 0 || (size_t) n > count || from < 0 || from > n || slots < 0
           || !decimals(ops, (size_t) steps) || !decimals(first, (size_t) steps) || !decimals(second, (size_t) steps)
           || !decimals(captures, (size_t) slots) || tried == nullptr
           || (size_t)(((n + 1) * steps) / 8 + 1) > room
           || about[6] < 0 || about[7] >= (int64_t) room)
            throw vm_exception(vm.ill_state_except, "a regular expression's program, text or memory does not fit together");
        if(which == 31) {
            const double *list = nullptr;
            const long long matches = sn_regex_search_all(ops->elements<double>(), first->elements<double>(), second->elements<double>(), steps,
                                                          members, (int64_t) set_count, about[1] != 0,
                                                          characters, n, from, registers[ECX].i, slots,
                                                          memory->elements<uint8_t>(), about + 6, &list);
            if(matches < 0)
                throw vm_exception(vm.ill_state_except, "a regular expression's program names a step, a set or a group that is not there");
            // (the list is the native library's own memory: the text is no longer needed, and memory may be asked of the VM)
            if(matches == 0) {
                copy_object(&push_stack_object, (sharp_object*) nullptr);
            } else {
                sharp_object *made = create_object((Int) (matches * slots), type_var);
                memcpy(made->elements<double>(), list, (size_t) (matches * slots) * sizeof(double));
                copy_object(&push_stack_object, made);
            }
            registers[EBX].i = (Int) matches;
            return;
        }
        const int answer = sn_regex_search(ops->elements<double>(), first->elements<double>(), second->elements<double>(), steps,
                                           members, (int64_t) set_count, about[1] != 0,
                                           characters, n, from, about[4] != 0, captures->elements<double>(), slots,
                                           memory->elements<uint8_t>(), about + 6);
        if(answer < 0)
            throw vm_exception(vm.ill_state_except, "a regular expression's program names a step, a set or a group that is not there");
        registers[EBX].i = answer;
        return;
    }
    if(which == 32) {
        size_t count;
        const uint8_t *pattern = bytes_of(pop_stack_object.o, count);
        char why[256];
        int64_t where = 0;
        static const uint8_t nothing = 0;
        const long long groups = sn_pcre2_groups(pattern == nullptr ? &nothing : pattern, count, registers[ECX].i == 1, why, sizeof(why), &where);
        if(groups < 0) {
            copy_object(&push_stack_object, create_string(std::string_view(why)));
            registers[ECX].i = (Int) where;
        } else {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
        }
        registers[EBX].i = (Int) groups;
        return;
    }
    if(which == 33) {
        size_t count, pattern_count;
        const uint8_t *text = bytes_of(pop_stack_object.o, count);
        const uint8_t *pattern = bytes_of(pop_stack_object.o, pattern_count);
        const Int from = registers[ECX].i;
        Int limit = registers[EGX].i;
        const bool whole = limit >= 2000000000;
        if(whole) limit -= 2000000000;
        const bool ignore_case = limit >= 1000000000;
        if(ignore_case) limit -= 1000000000;
        if(from < 0 || (size_t) from > count)
            throw vm_exception(vm.ill_state_except, "a regular expression is searched from past the end of the text");
        static const uint8_t nothing = 0;
        const double *list = nullptr;
        int64_t slots = 0;
        const long long matches = sn_pcre2_search(pattern == nullptr ? &nothing : pattern, pattern_count, ignore_case,
                                                  text, (int64_t) count, from, whole, limit, &list, &slots);
        // (the list is the native library's own memory: the text is no longer needed, and memory may be asked of the VM)
        if(matches <= 0) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
        } else {
            sharp_object *made = create_object((Int) (matches * slots), type_var);
            memcpy(made->elements<double>(), list, (size_t) (matches * slots) * sizeof(double));
            copy_object(&push_stack_object, made);
        }
        registers[EBX].i = (Int) matches;
        return;
    }
    if(which == 40) {
        size_t count;
        const uint8_t *text = bytes_of(pop_stack_object.o, count);
        const double *list = nullptr;
        const long long entries = text == nullptr ? -1 : sn_json_scan(text, count, registers[ECX].i, &list);
        if(entries < 0) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        // (the list is the native library's own memory: the text is no longer needed, and memory may be asked of the VM)
        sharp_object *made = create_object((Int) entries, type_var);
        memcpy(made->elements<double>(), list, (size_t) entries * sizeof(double));
        copy_object(&push_stack_object, made);
        registers[EBX].i = 1;
        return;
    }
    if(which == 41) {
        static thread_local std::string text;
        text.clear();
        sharp_object *root = pop_stack_object.o;
        const Int indent = registers[ECX].i;
        if(indent < 0 || indent > 64 || !json_written(root, indent, registers[EGX].i == 1, text)) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        // (the document is no longer needed: from here on memory may be asked of the VM)
        copy_object(&push_stack_object, create_string(std::string_view(text)));
        registers[EBX].i = 1;
        return;
    }
    registers[EBX].i = -1;
}
