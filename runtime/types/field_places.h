//
// WHERE THE FIELDS OF A LIBRARY CLASS ARE, FOR C++ THAT READS THEM
//
// The runtime reads some fields of library classes itself: the kind, number, text ... of a
// std.data#json_value, the count and the array of a std#list, the name and place of an enum value,
// the fields of a JSON plan. The compiler puts a class's fields where they pack best
// (memory/sharp_object.h, THE FIELDS OF A CLASS INSTANCE), so the runtime finds them by NAME, never
// by a position, and keeps what it found:
//
//      static thread_local field_places<2> list_fields;
//      static const char *const LIST_NAMES[2] = { "n_elements", "data" };
//      if(!list_fields.of_class(sc, LIST_NAMES)) return false;      // a class without them
//      Int count = v->whole_field_at(list_fields.at[0].offset, list_fields.at[0].kind);
//
// One cache per place that asks, per thread: the last class asked about, which for a list of
// lists or a tree of json_values is nearly always the same one - one pointer compare.
//

#ifndef SHARP_FIELD_PLACES_H
#define SHARP_FIELD_PLACES_H

#include "sharp_class.h"
#include "sharp_field.h"
#include "sharp_type.h"

struct field_place {
    Int offset = -1;        // the byte after the header it starts at
    int kind = 7;           // field_kind (memory/sharp_object.h)
    bool reference = false; // holds a reference (an object, an array), not a number
};

/** the instance field `name` of `sc` (its own or one of a class above it); false when it has none */
inline bool find_field_place(const sharp_class *sc, const char *name, field_place &place) {
    for(Int n = 0; n < sc->instanceFields; n++) {
        const sharp_field &field = sc->fields[n];
        if(field.name == name) {
            place.offset = field.address;
            place.kind = field.kind;
            place.reference = !(field.type != nullptr && field.type->type <= type_var && !field.isArray);
            return true;
        }
    }
    return false;
}

template<int N> struct field_places {
    const sharp_class *of = nullptr;
    bool found = false;
    field_place at[N];

    /** the places of `names` in `sc` (kept for the next call with the same class); false when one is missing */
    bool of_class(const sharp_class *sc, const char *const (&names)[N]) {
        if(sc == of) return found;
        found = true;
        for(int i = 0; i < N; i++) {
            if(!find_field_place(sc, names[i], at[i])) found = false;
        }
        of = sc;
        return found;
    }
};

#endif //SHARP_FIELD_PLACES_H
