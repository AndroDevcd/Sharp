//
// System interrupt `native_library`: the door between Sharp arrays and the native library
// (runtime/native_library/sharp_native.h - fingerprints, CRC-32, DEFLATE) and the libraries of
// others beside this folder's native/ (PCRE2: regular expressions; yyjson: the reading of JSON).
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
//      (32 and 33: native/regex_pcre2.h - the library PCRE2, runtime/interrupts/native/pcre2)
//      32  a pattern for PCRE2             pop: the pattern (a string); ecx: 1 to ignore case; ebx: its groups, the
//                                           whole match counted - or -1: no pattern; push: what is wrong then
//                                           (a string; null for a pattern), ecx: at which character
//      33  ... searched                    pop: the text, the pattern; ecx: where from, egx: at most so many (0: all),
//                                           + 1,000,000,000 to ignore case, + 2,000,000,000 for "the whole text";
//                                           push: the places of the groups of every match (a decimal[]; null: none);
//                                           ebx: how many matches; -1: no pattern; -2: given up
//      (41: native/json_write.h - the VM walks the document and writes the text)
//      41  JSON, written                    pop: the document (a std.data#json_value); ecx: spaces a level is indented
//                                           by (0: all on one line), egx: 1 for nothing but ASCII; push: the text
//                                           (a string; null when this could not write it); ebx: 1, or -1 then
//      42  JSON, read into its values       pop: the text, a json_value (any: its class is what is made); ecx: how
//                                           deep it may be nested; push: the document (a json_value; null when it
//                                           was not read here); ebx: 1, or -1 then.  (native/json_yyjson.h: the
//                                           library yyjson reads, and the values are made in the VM)
//      43  JSON, an object of a class       pop: the plan of its class (a std.data#json_plan), the object;
//                                           push: the text (a string; null when this could not write it); ebx: 1, or -1 then
//      44  JSON, an object of a class read  pop: held (object[]), at (decimal[]), the text (a string); ebx: what
//                                           is needed next - json_read.h says it (0: read, -1: not read here)
//      46  JSON, a list of objects          pop: the plan of their class, the list; push: the text, as 43
//      50  random bytes                     pop: an _int8[], filled with the operating system's random bytes;
//                                           ebx: 1, or -1 when the system gave none (native_library/random.cpp)
//      (60 to 63: the magnitudes of std.math#big_integer - arrays of limbs of 9 decimal digits, native_library/bigint.cpp;
//       the divisor of 63 is not zero, the subtrahend of 61 is not the larger)
//      60  add                              pop: b, a (_int64[]); push: a + b; ebx: 1
//      61  subtract                         pop: b, a; push: a - b; ebx: 1
//      62  multiply                         pop: b, a; push: a * b; ebx: 1
//      63  divide                           pop: b, a; push: the remainder, then the quotient; ebx: 1
//      anything else                        ebx: -1
//
// A function given what it cannot use (a state too short, bytes past the end) throws
// illegal_state_exception. Nothing of the VM is made while the native library works on an
// array: an object never moves, and the collector runs only when memory is asked for - here
// that is after the work, when the result is copied into its array.
//
#include "interrupt_internal.h"
#include "native_areas.h"
#include "../native_library/sharp_native.h"
#include "native/regex_pcre2.h"
#include "native/json_yyjson.h"
#include "native/json_read.h"
#include "native/json_write.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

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

/** the limbs of a big integer's magnitude (an _int64[]) and how many are in use: leading zero limbs do not count */
static const int64_t* limbs_of(sharp_object *data, size_t &count) {
    if(data == nullptr || !data->is_number_array() || data->element_bytes() != 8 || data->length() == 0)
        throw vm_exception(vm.ill_state_except, "the limbs of a big integer are an _int64[] of at least one limb");
    const int64_t *limbs = data->elements<int64_t>();
    count = data->length();
    while(count > 1 && limbs[count - 1] == 0) count--;
    return limbs;
}

/** a new _int64[] holding these limbs, pushed */
static void push_limbs(const int64_t *limbs, size_t count) {
    auto task = thread_self->task;
    sharp_object *made = create_object((Int) count, type_int64);
    memcpy(made->elements<int64_t>(), limbs, count * sizeof(int64_t));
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
    if(which == 42) {
        sharp_object *text = pop_stack_object.o;
        sharp_object *sample = pop_stack_object.o;
        object *first = &push_stack_object;
        copy_object(first, (sharp_object*) nullptr);
        registers[EBX].i = json_read_into_values(text, sample, registers[ECX].i, first) ? 1 : -1;
        return;
    }
    if(which == 41) {
        static thread_local std::string text;
        text.clear();
        sharp_object *root = pop_stack_object.o;
        const Int indent = registers[ECX].i;
        if(indent < 0 || indent > 64 || !json_write_text(root, indent, registers[EGX].i == 1, text)) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        // (the document is no longer needed: from here on memory may be asked of the VM)
        copy_object(&push_stack_object, create_string(std::string_view(text)));
        registers[EBX].i = 1;
        return;
    }
    if(which == 43) {
        static thread_local std::string text;
        text.clear();
        sharp_object *plan = pop_stack_object.o;
        sharp_object *root = pop_stack_object.o;
        if(!json_write_object(root, plan, text)) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        // (the object is no longer needed: from here on memory may be asked of the VM)
        copy_object(&push_stack_object, create_string(std::string_view(text)));
        registers[EBX].i = 1;
        return;
    }
    if(which == 46) {
        // (as 43, for a std#list of the objects the plan is of)
        static thread_local std::string text;
        text.clear();
        sharp_object *plan = pop_stack_object.o;
        sharp_object *root = pop_stack_object.o;
        if(!json_write_list(root, plan, text)) {
            copy_object(&push_stack_object, (sharp_object*) nullptr);
            registers[EBX].i = -1;
            return;
        }
        copy_object(&push_stack_object, create_string(std::string_view(text)));
        registers[EBX].i = 1;
        return;
    }
    if(which == 44) {
        sharp_object *held = pop_stack_object.o;
        sharp_object *at = pop_stack_object.o;
        sharp_object *text = pop_stack_object.o;
        // (the three are the program's own variables too: they stay while this makes objects)
        registers[EBX].i = json_read_step(text, at, held);
        return;
    }
    if(which == 50) {
        sharp_object *into = pop_stack_object.o;
        if(into == nullptr || !into->holds_numbers() || !into->holds_bytes())
            throw vm_exception(vm.ill_state_except, "random bytes are written into an array of bytes (an _int8[])");
        registers[EBX].i = sn_random_bytes(into->elements<uint8_t>(), into->length()) ? 1 : -1;
        return;
    }
    if(which >= 60 && which <= 63) {
        size_t nb, na;
        const int64_t *b = limbs_of(pop_stack_object.o, nb);
        const int64_t *a = limbs_of(pop_stack_object.o, na);
        std::vector<int64_t> out;
        if(which == 60) {
            out.resize(std::max(na, nb) + 1);
            push_limbs(out.data(), sn_big_add(a, na, b, nb, out.data()));
        } else if(which == 61) {
            if(na < nb) throw vm_exception(vm.ill_state_except, "a big integer is subtracted from a smaller one");
            out.resize(na);
            push_limbs(out.data(), sn_big_subtract(a, na, b, nb, out.data()));
        } else if(which == 62) {
            out.resize(na + nb);
            push_limbs(out.data(), sn_big_multiply(a, na, b, nb, out.data()));
        } else {
            if(nb == 1 && b[0] == 0) throw vm_exception(vm.ill_state_except, "a big integer is divided by zero");
            std::vector<int64_t> rest(std::max(na, nb));
            out.resize(na);
            size_t quotient_limbs = 0, rest_limbs = 0;
            sn_big_divide(a, na, b, nb, out.data(), &quotient_limbs, rest.data(), &rest_limbs);
            // (the remainder goes onto the stack first: it is safe there while the quotient is made)
            push_limbs(rest.data(), rest_limbs);
            push_limbs(out.data(), quotient_limbs);
        }
        registers[EBX].i = 1;
        return;
    }
    // the areas, one file each (runtime/interrupts/native_areas.h)
    if(which >= 100 && which <= 199) { op_native_area_crypto(which); return; }
    if(which >= 200 && which <= 249) { op_native_area_compress(which); return; }
    if(which >= 250 && which <= 299) { op_native_area_text(which); return; }
    if(which >= 300 && which <= 349) { op_native_area_image(which); return; }
    if(which >= 350 && which <= 399) { op_native_area_serial(which); return; }
    if(which >= 400 && which <= 449) { op_native_area_misc(which); return; }
    registers[EBX].i = -1;
}
