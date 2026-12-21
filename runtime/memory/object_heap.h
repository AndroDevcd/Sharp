//
// THE HEAP'S SIDE OF AN OBJECT HEADER
//
// Everyone else reads an object through the accessors of sharp_object (sharp_object.h). The few
// places that MAKE objects and keep the heap's blocks - sharp_object.cpp, heap.cpp and the JIT's
// inline `newclass` (jit/x64/opcode/allocation.cpp) - need what no one else may touch: the whole
// header at once, and the marks of a FREE block. That is here, and only here.
//
// A free block of a page (memory/heap.h) is no object. While it is on a free list its first word
// says so (FREE_BLOCK_WORD: a kind no object has) and its second links it to the next free block: the
// collector tells a block that holds an object from a free one by that (heap_object_containing in
// heap.cpp). Only the first word can say it: the second word of an instance is a field.
//

#ifndef SHARP_OBJECT_HEAP_H
#define SHARP_OBJECT_HEAP_H

#include "sharp_object.h"

struct object_heap {
    /**
     * A FREE BLOCK is marked in its first word by a kind no object has (7: kinds are 0 - 4), and the link to the
     * next free block is the second word - so every block of the heap, 16 bytes at least, can be one. (It was
     * the other way round when an object's second word was its count: now an instance's second word is
     * its first field, which can hold any number at all, so only the first word can say "free".)
     */
    static constexpr uint64_t FREE_BLOCK_WORD = (uint64_t) 7 << sharp_object::KIND_SHIFT;

    /**
     * The whole header of a new object: `length` elements or bytes for an array or a string (an instance's
     * length is its class's: not written), `kind`, the element type (`type`: a number type, type_object for an
     * object[], type_class for anything of a class) and its class (0 for none). It is young, has no lock and
     * no identity hash yet.
     */
    static void describe(sharp_object *o, uint32_t length, object_kind kind, data_type type, uint32_t classId) {
        o->bits = header_bits(kind, type, classId);
        if(kind == object_kind::object_array || kind == object_kind::number_array || kind == object_kind::string) {
            sized_object *sized = static_cast<sized_object*>(o);
            sized->count = length;
            sized->hash_value = 0;
        }
    }

    /** the header word describe() writes: what the JIT's inline `newclass` stores */
    static uint64_t header_bits(object_kind kind, data_type type, uint32_t classId) {
        return ((uint64_t) classId & sharp_object::CLASS_ID_BITS)
               | (((uint64_t) type & sharp_object::ELEMENT_TYPE_BITS) << sharp_object::ELEMENT_TYPE_SHIFT)
               | (((uint64_t) kind & sharp_object::KIND_BITS) << sharp_object::KIND_SHIFT)
               | (sharp_object::YOUNG << sharp_object::COLLECTOR_SHIFT);
    }

    // ---- a free block: marked in its first word, linked through its second
    static void make_free(void *block, void *next) {
        sharp_object *o = (sharp_object*) block;
        o->bits = FREE_BLOCK_WORD;
        *(void**) ((char*) block + object_layout::free_link) = next;
    }
    static bool is_free(const void *block) { return ((const sharp_object*) block)->bits == FREE_BLOCK_WORD; }
    static void* next_free(const void *block) { return *(void* const*) ((const char*) block + object_layout::free_link); }
};

#endif //SHARP_OBJECT_HEAP_H
