//
//
// System interrupts for numbers in text: a number put behind a text, and a
// whole number read out of one (stdlib std/string.sharp, io_strings.sharp).
//
//      text_plus_whole     a text followed by the digits of a whole number
//      text_plus_decimal   a text followed by a decimal, written the shortest way
//      parse_whole         the whole number a text is
//
// WHY THEY ARE HERE. `"count: " + n` is in every program, and often in its
// innermost loop (a key of a map, a line of a file, a field of json). It used
// to take three objects and two copies: the digits as an array of their own
// (whole_text), a second array for the text and the digits together, and the
// string around that. Here the digits are written straight behind a copy of
// the text: one array, made once. Reading a number back was a loop of the
// library over the characters, counting in decimals; here it is a loop of the
// processor over bytes, counting in whole numbers (exact up to 18 digits).
//
// A text is an array of 1-byte characters (the `data` of a string).
//
// See interrupt_internal.h for what a handler is.
//
#include "interrupt_internal.h"
#include <cstring>

std::string natural_number(double value);      // console_helper.cpp: the fewest digits that read back the same

/** a new array of characters: those of `left` (null: none), then `count` more */
static sharp_object* text_followed_by(sharp_object *left, const char *more, size_t count) {
    size_t before = 0;
    if(left != nullptr) {
        if(left->type > type_var || element_size(left->type) != 1)
            throw vm_exception(vm.ill_state_except, "a number is put behind a text: an array of characters");
        before = left->size;
    }

    auto made = create_object((Int)(before + count), type_int8);
    char *into = (char*) made->data;
    if(before > 0) memcpy(into, left->data, before);
    if(count > 0) memcpy(into + before, more, count);
    return made;
}

//
// text_plus_whole(text): `ebx` is the number, `ecx` 1 when its 64 bits are an
// unsigned number. Pops the text, pushes the text with the digits behind it.
//
void op_text_plus_whole(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *left = pop_stack_object.o;

    // the digits, from the last one back
    char digits[24];
    char *at = digits + sizeof(digits);
    bool negative = registers[ECX].i == 0 && registers[EBX].i < 0;
    uint64_t left_over = negative ? (uint64_t) 0 - (uint64_t) registers[EBX].i : (uint64_t) registers[EBX].i;
    do {
        *--at = (char)('0' + left_over % 10);
        left_over /= 10;
    } while(left_over != 0);
    if(negative) *--at = '-';

    copy_object(&push_stack_object, text_followed_by(left, at, (size_t)(digits + sizeof(digits) - at)));
}

//
// text_plus_decimal(text): `ebx` is the decimal. Pops the text, pushes the
// text with the number behind it, written as `"" + number` always was (the
// fewest digits that read back as the same number: 0.1, 5, 1e+21).
//
void op_text_plus_decimal(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *left = pop_stack_object.o;
    std::string written = natural_number(registers[EBX].d);
    copy_object(&push_stack_object, text_followed_by(left, written.data(), written.size()));
}

//
// parse_whole(text): the whole number a text is - an optional `+` or `-`, then
// digits and nothing else. Pops the text.
//
//      ecx 1   it is one: `ebx` is the number
//      ecx 2   it is one, of more than 18 digits: too long to count here
//              (the library does it the long way, in decimals)
//      ecx 0   it is not a whole number
//
void op_parse_whole(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *text = pop_stack_object.o;
    registers[ECX].i = 0;
    if(text == nullptr || text->type > type_var || element_size(text->type) != 1) return;

    const char *at = (const char*) text->data, *end = at + text->size;
    bool negative = false;
    if(at < end && (*at == '-' || *at == '+')) { negative = *at == '-'; at++; }
    if(at == end) return;

    size_t count = (size_t)(end - at);
    int64_t value = 0;
    for(; at < end; at++) {
        if(*at < '0' || *at > '9') return;
        if(count <= 18) value = value * 10 + (*at - '0');
    }
    if(count > 18) { registers[ECX].i = 2; return; }
    registers[EBX].i = negative ? -value : value;
    registers[ECX].i = 1;
}
