//
// Created by bknun on 9/18/2022.
//

#ifndef SHARP_SHARP_FIELD_H
#define SHARP_SHARP_FIELD_H

#include "../stdimports.h"
#include "data_type.h"

struct sharp_class;
struct sharp_function;
struct sharp_type;
struct sharp_object;

struct sharp_field {
    // where it is: the byte after its object's header it starts at (an instance's field, or a static
    // field in its class's static object); for a `localized` field (threadLocal) its fiber slot
    int32_t address;
    // its kind (field_kind, memory/sharp_object.h): how many bytes it takes and how a number in it is read
    int kind;
    int32_t guid;
    string name;
    string fullName;
    sharp_class *owner;
    uint32_t flags;
    sharp_type *type;
    bool isArray;
    bool threadLocal;
    // What an executable built with -dbg says about the field beyond its type, for the debugger
    // (debugger): LOCAL_BOOL or LOCAL_BOOL_ARRAY (types/sharp_function.h) for a `bool` field,
    // which the VM itself keeps as a one-byte number; 0 for every other field.
    int debugKind;
};

CXX11_INLINE void init_struct(sharp_field *sf);

#endif //SHARP_SHARP_FIELD_H
