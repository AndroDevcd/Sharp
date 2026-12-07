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
//      40  JSON, read                       pop: the text; ecx: how deep it may be nested; push: the list of what
//                                           is in it (a decimal[]; null when it is not JSON); ebx: 1, or -1 then
//      anything else                        ebx: -1
//
// A function given what it cannot use (a state too short, bytes past the end) throws
// illegal_state_exception. Nothing of the VM is made while the native library works on an
// array: an object never moves, and the collector runs only when memory is asked for - here
// that is after the work, when the result is copied into its array.
//
#include "interrupt_internal.h"
#include "../native_library/sharp_native.h"
#include <cstdlib>
#include <cstring>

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
    if(which == 30) {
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
        const int answer = sn_regex_search(ops->elements<double>(), first->elements<double>(), second->elements<double>(), steps,
                                           members, (int64_t) set_count, about[1] != 0,
                                           characters, n, from, about[4] != 0, captures->elements<double>(), slots,
                                           memory->elements<uint8_t>(), about + 6);
        if(answer < 0)
            throw vm_exception(vm.ill_state_except, "a regular expression's program names a step, a set or a group that is not there");
        registers[EBX].i = answer;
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
    registers[EBX].i = -1;
}
