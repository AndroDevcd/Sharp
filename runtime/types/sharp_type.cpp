//
// Created by bknun on 9/18/2022.
//

#include "sharp_type.h"
#include "../memory/sharp_object.h"
#include "../memory/garbage_collector.h"
#include "../virtual_machine.h"

CXX11_INLINE void init_struct(sharp_type *st) {
    st->type = type_undefined;
    st->fun = nullptr;
    st->sc = nullptr;
}

/*
 * `x is t`: `type` is a class address, or for a number array its VM type - which one, the object
 * says. A string answers as what it is, an object of std#string (`s is string`); the cast
 * `s as _int8[]` reads its bytes (cast_numeric_array in memory/sharp_object.cpp).
 */
bool is_type(object *o, Int type) {
    if(o && o->o) {
        if(o->o->is_number_array()) {
            return (Int) o->o->element_type() == type;
        } else if(o->o->has_class()) {
            const uint32_t of = o->o->class_id();
            // the answer is one bit of a table made when the program was loaded (types/sharp_class.h)
            if(class_relations != nullptr && type >= 0 && type < (Int) vm.mf.classes && of < (uint32_t) vm.mf.classes)
                return (class_relations[(size_t) type * class_relation_row_bytes + (of >> 3)] >> (of & 7)) & 1;
            auto objClass = vm.classes + of;
            auto *referenceClass = vm.classes + type;
            return are_classes_related(objClass, referenceClass);
        }
    }

    return false;
}
