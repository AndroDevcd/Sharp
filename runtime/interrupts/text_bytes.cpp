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
//      text_of             a new string of some of the characters of a text
//      text_joined         a new string of two texts, one after the other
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
// A text is a string, or an array of 1-byte characters (an _int8[]): a string
// is read as the _int8[] of its bytes. Null is a text of no characters here.
//
// See interrupt_internal.h for what a handler is.
//
#include "interrupt_internal.h"
#include "text_support.h"
#include <cstring>

/** the characters of a text and how many there are (a null text: none); refuses what is not an array of bytes */
static const char* characters_of(sharp_object *text, size_t &count) {
    count = 0;
    if(text == nullptr) return nullptr;
    if(!text->holds_bytes())
        throw vm_exception(vm.ill_state_except, "a text is an array of characters");
    count = text->length();
    return text->elements<char>();
}

//
// text_same(a, b): pops both. ecx: 1 when they hold the same characters.
//
void op_text_same(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *right = pop_stack_object.o;
    sharp_object *left = pop_stack_object.o;
    registers[ECX].i = text_same_of(left, right) ? 1 : 0;
}

/** do two texts hold the same characters? (STREQ, when the header does not say; null is a text of no characters) */
bool text_same_of(sharp_object *left_text, sharp_object *right_text) {
    size_t right_count, left_count;
    const char *right = characters_of(right_text, right_count);
    const char *left = characters_of(left_text, left_count);
    return left_count == right_count && (left_count == 0 || memcmp(left, right, left_count) == 0);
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
    sharp_object *of = pop_stack_object.o;
    registers[EBX].i = text_hash_of(of);
}

/** the number string.hash() gives for a text (STRHASH, when the header does not hold it yet) */
int64_t text_hash_of(sharp_object *of) {
    size_t count;
    // a string never changes: its hash is worked out once and kept in its header. (The hash is
    // -1000000008 .. 1000000008 - the sum below is cut to 32 bits, and may be negative - so its
    // 32 bits are kept, and read back as the signed number they were.)
    if(of != nullptr && of->is_string() && of->kept_hash() != 0)
        return (int32_t) of->kept_hash();
    const char *text = characters_of(of, count);

    int64_t hash = 0, power = 1;
    for(size_t i = 0; i < count; i++) {
        // (a character is a signed byte in the library; a plain `char` is unsigned on ARM, where a
        //  byte above 127 gave another number than on x64)
        int32_t sum = (int32_t)(uint32_t)((uint64_t) hash + (uint64_t)((int64_t)((signed char) text[i] - 'a' + 1) * power));
        hash = sum % 1000000009;
        power = (power * 31) % 1000000009;
    }
    if(of != nullptr && of->is_string()) of->keep_hash((uint32_t)(int32_t) hash);
    return hash;
}

//
// text_case(text): the text stays on the stack until the copy is made, then
// the copy - a new string - takes its place. ecx: 1 for A-Z out of a-z, 0 for
// a-z out of A-Z.
//
void op_text_case(Int interrupt) {
    auto task = thread_self->task;
    size_t count;
    const char *from = characters_of(task->sp->obj.o, count);
    bool upper = registers[ECX].i != 0;

    // (the text stays on the stack while the copy is made, and objects never move: `from` holds)
    sharp_object *made = create_string(std::string_view(from, count));
    char *into = made->elements<char>();
    for(size_t i = 0; i < count; i++) {
        char ch = into[i];
        if(upper) { if(ch >= 'a' && ch <= 'z') into[i] = (char)(ch - 32); }
        else if(ch >= 'A' && ch <= 'Z') into[i] = (char)(ch + 32);
    }
    copy_object(&task->sp->obj, made);
}

//
// text_of(text): pops the text. ebx: the first position, ecx: the position the copy stops before.
// Pushes a NEW string of those characters: the way the library makes a string out of an _int8[]
// (a string is one object the VM makes - it cannot be grown from the library). A text of any
// other numbers (an _int32[] ...) gives each element as one character.
//
void op_text_of(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *text = pop_stack_object.o;
    int64_t from = registers[EBX].i, end = registers[ECX].i;
    int64_t count = text == nullptr ? 0 : (int64_t) text->length();
    if(text != nullptr && !text->holds_numbers())
        throw vm_exception(vm.ill_state_except, "a string is made of characters: an array of numbers");
    if(from < 0 || end < from || end > count)
        throw vm_exception(vm.bounds_except, "the characters " + to_string((long long) from) + " up to " + to_string((long long) end)
                           + " are not in a text of " + to_string((long long) count));

    sharp_object *made;
    if(text == nullptr || text->holds_bytes()) {
        made = create_string(std::string_view(text == nullptr ? nullptr : text->elements<char>() + from, (size_t)(end - from)));
    } else {
        std::string characters;
        for(int64_t i = from; i < end; i++) characters += (char) text->whole_at(i);
        made = create_string(characters);
    }
    copy_object(&push_stack_object, made);
}

//
// text_joined(first, second): pops both. Pushes a NEW string of the two, one after the other -
// made once, each text copied once (`a + b` on strings). Null is a text of no characters.
//
void op_text_joined(Int interrupt) {
    auto task = thread_self->task;
    size_t second_count, first_count;
    const char *second = characters_of(pop_stack_object.o, second_count);
    const char *first = characters_of(pop_stack_object.o, first_count);
    // (both were popped, but they live until the copy is made: a collection never runs inside an
    //  allocation - memory/tracing_collector.h - and objects never move)
    copy_object(&push_stack_object, create_string(std::string_view(first, first_count), std::string_view(second, second_count)));
}
