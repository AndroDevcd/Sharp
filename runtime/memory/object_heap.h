//
// THE HEAP'S SIDE OF AN OBJECT HEADER
//
// Everyone else reads an object through the accessors of sharp_object (sharp_object.h). The few
// places that MAKE objects and keep the heap's blocks - sharp_object.cpp, heap.cpp and the JIT's
// inline `newclass` (jit/x64/opcode/allocation.cpp) - need what no one else may touch: the whole
// header at once, and the marks of a FREE block. That is here, and only here.
//
// A free block of a page (memory/heap.h) is no object. While it is on a free list its first word
// links it to the next free block and its length is FREE_BLOCK_LENGTH, which no object in a page
// can have (a page's blocks are at most 8 KB): the collector tells a block that holds an object
// from a free one by that (heap_object_containing in heap.cpp).
//

#ifndef SHARP_OBJECT_HEAP_H
#define SHARP_OBJECT_HEAP_H

#include "sharp_object.h"

struct object_heap {
    static constexpr uint32_t FREE_BLOCK_LENGTH = 0xFFFFFFFFu;

    /**
     * The whole header of a new object: `length` slots or elements, `kind`, the element type
     * (`type`: a number type, type_object for an object[], type_class for anything of a class)
     * and its class (0 for none). It is young, has no lock and no identity hash yet.
     */
    static void describe(sharp_object *o, uint32_t length, object_kind kind, data_type type, uint32_t classId) {
        o->bits = header_bits(kind, type, classId);
        o->count = length;
        o->hash_value = 0;
    }

    /** the first word of the header describe() writes: what the JIT's inline `newclass` stores */
    static uint64_t header_bits(object_kind kind, data_type type, uint32_t classId) {
        return ((uint64_t) classId & sharp_object::CLASS_ID_BITS)
               | (((uint64_t) type & sharp_object::ELEMENT_TYPE_BITS) << sharp_object::ELEMENT_TYPE_SHIFT)
               | (((uint64_t) kind & sharp_object::KIND_BITS) << sharp_object::KIND_SHIFT)
               | (sharp_object::YOUNG << sharp_object::COLLECTOR_SHIFT);
    }

    // ---- a free block: linked through its first word, and marked by its length
    static void make_free(void *block, void *next) {
        sharp_object *o = (sharp_object*) block;
        o->bits = (uint64_t)(uintptr_t) next;
        o->count = FREE_BLOCK_LENGTH;
    }
    static bool is_free(const void *block) { return ((const sharp_object*) block)->count == FREE_BLOCK_LENGTH; }
    static void* next_free(const void *block) { return (void*)(uintptr_t)((const sharp_object*) block)->bits; }
};

#endif //SHARP_OBJECT_HEAP_H
