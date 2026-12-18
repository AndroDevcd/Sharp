//
// Created by bknun on 9/18/2022.
//

#ifndef SHARP_SHARP_CLASS_H
#define SHARP_SHARP_CLASS_H

#include "../stdimports.h"
#include "data_type.h"

struct sharp_field;
struct sharp_function;
struct sharp_object;

#define class_is_interface 1
#define class_is_enum 2

struct sharp_class {
    int32_t address;
    int32_t guid;
    uint32_t hash;
    string name;
    string fullName;
    sharp_class *owner;
    uint32_t flags;             // class_is_interface, class_is_enum: what was declared (std.reflect reads them; the VM runs all three alike)
    sharp_field *fields;
    sharp_function **methods;
    sharp_class *base;
    sharp_class **interfaces;
    Int staticFields;
    Int instanceFields;
    Int totalFieldCount;
    Int methodCount;
    Int interfaceCount;

    // How many 8-byte words an instance's fields and the static object's fields take (THE FIELDS OF
    // A CLASS INSTANCE in memory/sharp_object.h): the end of the last field, worked out from the
    // fields' offsets and kinds once the classes are loaded (build_number_slot_maps).
    Int instanceWords;
    Int staticWords;

    // Which WORDS of an instance / of the static object hold numbers instead of a reference. One entry
    // per word, built by build_number_slot_maps() once the classes are loaded.
    bool *instanceNumberSlots;
    bool *staticNumberSlots;

    // What an instance takes in the heap (memory/heap.h), worked out once when the program is
    // loaded (work_out_object_sizes): its bytes, header included, and the size class of its block
    // - NOT_A_SIZE_CLASS for one too large for a page. create_object() and the JIT's inline
    // `newclass` take the block straight from the thread's list of that class.
    uint32_t object_bytes;
    int32_t size_class;
};

CXX11_INLINE void init_struct(sharp_class *sc);
bool are_classes_related(sharp_class*, sharp_class*);

/*
 * "IS AN OBJECT OF THIS CLASS A THAT?" AS ONE BIT
 *
 * `x is shape`, a cast, a `catch` ask are_classes_related, which walks the class's chain of bases
 * and every interface on the way. The answer for a pair of classes never changes, so it is worked
 * out once, when the program is loaded: a table of bits, a ROW for every class asked about
 * ("wanted") with a bit for every class an object can be of. A test is then one bit - which the
 * machine-code compiler reads itself, without a call (jit/x64/opcode/casts_and_locks.cpp).
 *
 *      class_relations[wanted * class_relation_row_bytes + (of >> 3)]  bit (of & 7)
 *
 * The table takes classes * classes / 8 bytes (1,500 classes: 280 KB, most of it never touched).
 * class_relations stays null for a program with so many classes that it would pass 16 MB, and
 * everybody then asks are_classes_related as before.
 */
extern uint8_t *class_relations;
extern uint32_t class_relation_row_bytes;

/** Fill class_relations. Called once at startup, when the classes are loaded. */
void build_class_relations();

/** Fill in instanceNumberSlots / staticNumberSlots of every class. Called once at startup. */
void build_number_slot_maps();

/**
 * For an object whose slots are described by a class (a class instance or a
 * class's static object): one bool per slot, true = the slot holds a number.
 * nullptr for every other object - arrays and plain objects hold references
 * in every slot.
 */
const bool* number_slots_of(const sharp_object *o);
uint32_t get_hash(string &name);

#endif //SHARP_SHARP_CLASS_H
