//
//
// System interrupts for the bytes of a text: compared, searched, hashed,
// and changed in case (stdlib std/string.sharp,
// std/io/text/io_strings.sharp).
//
//      text_same           do two texts hold the same characters
//      text_find_char      where a character first is
//      text_find_text      where a text first is inside another
//      text_hash           the number string.hash() gives
//      text_case           a copy with A-Z as a-z, or a-z as A-Z
//
// WHY THEY ARE HERE. The library did all of these as loops of its own over
// the characters. The best such loop costs most of a nanosecond for every
// character; the processor compares, searches and copies bytes in blocks
// (memcmp, memchr) many times faster.
//
// (Cutting a text into pieces is NOT here. It was tried: the strings of the
// pieces were made by this file, and that was slower than the library making
// them - compiled code takes a new object from the thread's own memory, a
// handler here takes it the long way.)
//
// A text is an array of 1-byte characters (the `data` of a string). A text
// of no characters is null: null and empty are the same thing here.
//
// See interrupt_internal.h for what a handler is.
//
#include "interrupt_internal.h"
#include <cstring>

/** the characters of a text and how many there are (a null text: none); refuses what is not an array of bytes */
static const char* characters_of(sharp_object *text, size_t &count) {
    count = 0;
    if(text == nullptr) return nullptr;
    if(text->type > type_var || element_size(text->type) != 1)
        throw vm_exception(vm.ill_state_except, "a text is an array of characters");
    count = text->size;
    return (const char*) text->data;
}

//
// text_same(a, b): pops both. ecx: 1 when they hold the same characters.
//
void op_text_same(Int interrupt) {
    auto task = thread_self->task;
    size_t right_count, left_count;
    const char *right = characters_of(pop_stack_object.o, right_count);
    const char *left = characters_of(pop_stack_object.o, left_count);
    registers[ECX].i = left_count == right_count && (left_count == 0 || memcmp(left, right, left_count) == 0) ? 1 : 0;
}

//
// text_find_char(text): pops the text. ebx: the character, ecx: the first
// position looked at, egx: the position the search stops before (below 0 or
// past the end: the end of the text). ebx: where it is, or -1.
//
void op_text_find_char(Int interrupt) {
    auto task = thread_self->task;
    size_t count;
    const char *text = characters_of(pop_stack_object.o, count);
    int64_t wanted = registers[EBX].i, from = registers[ECX].i, end = registers[EGX].i;
    registers[EBX].i = -1;

    if(end < 0 || end > (int64_t) count) end = (int64_t) count;
    if(from < 0) from = 0;
    if(from >= end || wanted < -128 || wanted > 127) return;     // (a character is -128..127: no other number is in a text)

    const void *found = memchr(text + from, (int)(unsigned char) wanted, (size_t)(end - from));
    if(found != nullptr) registers[EBX].i = (const char*) found - text;
}

//
// text_find_text(text, needle): pops both. ecx: the first position looked
// at. ebx: where the needle first is at or after it, or -1. A needle of no
// characters is found where the search starts (when that is not past the end).
//
void op_text_find_text(Int interrupt) {
    auto task = thread_self->task;
    size_t needle_count, count;
    const char *needle = characters_of(pop_stack_object.o, needle_count);
    const char *text = characters_of(pop_stack_object.o, count);
    int64_t from = registers[ECX].i;
    registers[EBX].i = -1;

    if(from < 0) from = 0;
    if((uint64_t) from + needle_count > count) return;
    if(needle_count == 0) { registers[EBX].i = from; return; }

    // the first character of the needle is looked for in blocks; the rest is compared where it is
    const char *at = text + from, *last = text + (count - needle_count);
    while(at <= last) {
        at = (const char*) memchr(at, (unsigned char) needle[0], (size_t)(last - at) + 1);
        if(at == nullptr) return;
        if(memcmp(at, needle, needle_count) == 0) { registers[EBX].i = at - text; return; }
        at++;
    }
}

//
// text_hash(text): pops the text. ebx: the number string.hash() has always
// given for it (std/string.sharp says how it is worked out, and why the sum
// is cut to 32 bits before the remainder: the numbers must stay what they
// were, or every map of texts would list its entries in another order).
//
void op_text_hash(Int interrupt) {
    auto task = thread_self->task;
    size_t count;
    const char *text = characters_of(pop_stack_object.o, count);

    int64_t hash = 0, power = 1;
    for(size_t i = 0; i < count; i++) {
        // (a character is a signed byte in the library; a plain `char` is unsigned on ARM, where a
        //  byte above 127 gave another number than on x64)
        int32_t sum = (int32_t)(uint32_t)((uint64_t) hash + (uint64_t)((int64_t)((signed char) text[i] - 'a' + 1) * power));
        hash = sum % 1000000009;
        power = (power * 31) % 1000000009;
    }
    registers[EBX].i = hash;
}

//
// text_case(text): the text stays on the stack until the copy is made, then
// the copy - a string - takes its place. ecx: 1 for A-Z out of a-z, 0 for
// a-z out of A-Z.
//
void op_text_case(Int interrupt) {
    auto task = thread_self->task;
    size_t count;
    characters_of(task->sp->obj.o, count);
    bool upper = registers[ECX].i != 0;

    // the string goes on the stack before its characters are made: a collection may run in between
    grow_stack
    stack_overflow_check
    stack_item *source = task->sp;
    copy_object(&push_stack_object, create_object(vm.string_class));
    stack_item *result = task->sp;

    if(count > 0) {
        auto characters = create_object((Int) count, type_int8);
        copy_object(resolve_field("data", result->obj.o), characters);
        const char *from = (const char*) source->obj.o->data;
        char *into = (char*) characters->data;
        for(size_t i = 0; i < count; i++) {
            char ch = from[i];
            if(upper) { if(ch >= 'a' && ch <= 'z') ch = (char)(ch - 32); }
            else if(ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
            into[i] = ch;
        }
    }

    copy_object(&source->obj, result->obj.o);
    copy_object(&result->obj, (sharp_object*) nullptr);
    task->sp--;
}
