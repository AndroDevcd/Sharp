//
// Created by bknun on 9/18/2022.
//

#include <vector>
#include "sharp_class.h"
#include "sharp_field.h"
#include "sharp_type.h"
#include "../virtual_machine.h"
#include "../memory/garbage_collector.h"
#include "access_flag.h"


CXX11_INLINE void init_struct(sharp_class *sc) {
    sc->address = 0;
    sc->guid = 0;
    new (&sc->name) string();
    new (&sc->fullName) string();
    sc->owner = nullptr;
    sc->flags = 0;
    sc->fields = nullptr;
    sc->methods = nullptr;
    sc->base = nullptr;
    sc->interfaces = nullptr;
    sc->staticFields = 0;
    sc->instanceFields = 0;
    sc->totalFieldCount = 0;
    sc->methodCount = 0;
    sc->interfaceCount = 0;
    sc->hash = 0;
    sc->instanceWords = 0;
    sc->staticWords = 0;
    sc->instanceNumberSlots = nullptr;
    sc->staticNumberSlots = nullptr;
    sc->object_bytes = 0;
    sc->size_class = -1;        // (NOT_A_SIZE_CLASS: worked out when the program is loaded)
}

/** a field that holds the number itself: a number that is not an array */
static bool is_number_field(const sharp_field &field) {
    return field.type != nullptr && field.type->type <= type_var && !field.isArray;
}

/**
 * The words `count` fields take (from `first` in the class's list) and which of those words hold
 * numbers: every word does that no reference starts at - a reference fills its own aligned word,
 * numbers of 1 to 8 bytes share the rest, and the gaps between fields hold nothing to follow.
 */
static bool* lay_out_words(const sharp_field *fields, Int first, Int count, Int &words) {
    words = 0;
    for(Int n = first; n < first + count; n++) {
        const sharp_field &field = fields[n];
        if(field.threadLocal) continue;                     // `localized`: in a fiber, not in the object
        Int end = (field.address + field_size(field.kind) + 7) >> 3;
        if(end > words) words = end;
    }
    if(words == 0) return nullptr;
    bool *numbers = (bool*) calloc(words, sizeof(bool));
    for(Int w = 0; w < words; w++) numbers[w] = true;
    for(Int n = first; n < first + count; n++) {
        const sharp_field &field = fields[n];
        if(field.threadLocal || is_number_field(field)) continue;
        numbers[field.address >> 3] = false;
    }
    return numbers;
}

void build_number_slot_maps() {
    for(Int i = 0; i < vm.mf.classes; i++) {
        sharp_class *sc = vm.classes + i;

        // The fields of a class are stored instance fields first (its bases' included), then
        // static fields: fields[0 .. instanceFields) are in an instance, the rest in the static object.
        sc->instanceNumberSlots = lay_out_words(sc->fields, 0, sc->instanceFields, sc->instanceWords);
        sc->staticNumberSlots = lay_out_words(sc->fields, sc->instanceFields, sc->staticFields, sc->staticWords);
    }
}

const bool* number_slots_of(const sharp_object *o) {
    if(o == nullptr || !(o->is_instance() || o->is_statics()))
        return nullptr;

    const sharp_class *sc = vm.classes + o->class_id();
    return o->is_statics() ? sc->staticNumberSlots : sc->instanceNumberSlots;
}

/**
 * Can an object of class `base` be used where a `reference` is expected?
 * True when `base` IS `reference`, derives from it (through any number of
 * levels), or it - or one of its base classes - implements `reference` as an
 * interface (or an interface derived from it).
 *
 * In C++ terms: dynamic_cast<reference*>(base_object) != nullptr.
 *
 * This is what `as` (CAST), `is` (IS), catch clauses and the instance check of
 * a method call are decided with. It used to test each interface against
 * `base` itself instead of `reference`, which made every class that implements
 * an interface "related" to every other class: `a_dog as cat` raised nothing
 * and `a_dog is cat` was true.
 */
bool are_classes_related(sharp_class *base, sharp_class *reference) {
    if(base == NULL || reference == NULL)
        return false;

    // an interface of the class that has interfaces of its own (`interface b : a`): looked at
    // after the usual search, and only when there is one
    bool deeper = false;

    for(sharp_class *c = base; c != NULL; c = c->base) {
        if(c->guid == reference->guid)
            return true;

        // Each interface, and what that interface itself derives from.
        for(Int i = 0; i < c->interfaceCount; i++) {
            for(sharp_class *in = c->interfaces[i]; in != NULL; in = in->base) {
                if(in->guid == reference->guid)
                    return true;
                if(in->interfaceCount > 0) deeper = true;
                if(in->base == in) break;
            }
        }
        if(c->base == c) break;
    }

    if(!deeper)
        return false;

    // The interfaces OF the interfaces: `class c : b` with `interface b : a` is an `a` too.
    // Interface lists can refer back to each other (a recursive search ran until the stack
    // overflowed), so this keeps a list of what is still to be looked at and of what was seen.
    std::vector<sharp_class*> waiting, seen;
    for(sharp_class *c = base; c != NULL; c = c->base) {
        for(Int i = 0; i < c->interfaceCount; i++) waiting.push_back(c->interfaces[i]);
        if(c->base == c) break;
    }
    while(!waiting.empty()) {
        sharp_class *next = waiting.back();
        waiting.pop_back();
        for(sharp_class *in = next; in != NULL; in = in->base) {
            bool known = false;
            for(sharp_class *one : seen) { if(one == in) { known = true; break; } }
            if(known) break;
            seen.push_back(in);
            if(in->guid == reference->guid)
                return true;
            for(Int i = 0; i < in->interfaceCount; i++) waiting.push_back(in->interfaces[i]);
            if(in->base == in) break;
        }
    }
    return false;
}

uint8_t *class_relations = nullptr;
uint32_t class_relation_row_bytes = 0;

void build_class_relations() {
    const size_t classes = (size_t) vm.mf.classes;
    if(classes == 0) return;
    // a row is read 32 bits at a time by machine code: whole words, and one to spare
    const size_t row = ((classes + 31) / 32) * 4 + 4;
    if(row * classes > 16u * 1024 * 1024) return;
    // (are_classes_related compares guids; the table is by a class's place in vm.classes, which is
    //  what an object's header holds. They are the same number - if a program ever says otherwise,
    //  no table)
    for(size_t i = 0; i < classes; i++)
        if(vm.classes[i].guid != (int32_t) i) return;

    uint8_t *table = (uint8_t*) calloc(row * classes, 1);
    if(table == nullptr) return;

    // for every class: itself and everything above it - bases, interfaces, and theirs
    std::vector<uint32_t> seen(classes, 0);
    std::vector<sharp_class*> waiting;
    for(size_t of = 0; of < classes; of++) {
        waiting.clear();
        waiting.push_back(vm.classes + of);
        while(!waiting.empty()) {
            sharp_class *above = waiting.back();
            waiting.pop_back();
            if(above == nullptr) continue;
            const size_t wanted = (size_t)(above - vm.classes);
            if(wanted >= classes || seen[wanted] == of + 1) continue;
            seen[wanted] = (uint32_t)(of + 1);
            table[wanted * row + (of >> 3)] |= (uint8_t)(1u << (of & 7));
            if(above->base != above) waiting.push_back(above->base);
            for(Int i = 0; i < above->interfaceCount; i++) waiting.push_back(above->interfaces[i]);
        }
    }
    class_relation_row_bytes = (uint32_t) row;
    class_relations = table;
}

thread_local std::hash<std::string> hasher;
uint32_t get_hash(string &name) {
    return hasher(name);
}