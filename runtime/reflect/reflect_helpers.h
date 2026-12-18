//
// Created by bknun on 9/21/2022.
//

#ifndef SHARP_REFLECT_HELPERS_H
#define SHARP_REFLECT_HELPERS_H

#include "../memory/sharp_object.h"
#include "../types/sharp_class.h"

void ignore_static_resolve(bool ignore);

// Member resolution
object* resolve_field(string name, sharp_object* o);

// Member Location
sharp_class* locate_class(const char *);
sharp_function* locate_function(const char *);
sharp_class* locate_class_simple(const char *name);
sharp_class* locate_class_hashed(uint32_t hash);

// Class instantiation
object* instantiate_class_field(string &name, sharp_object *o, sharp_class *sc);
object* instantiate_class_field_array(string &name, sharp_object *o, sharp_class *sc, Int size);

// Member assignment
void assign_numeric_field(sharp_object* o, uInt index, double value);
void assign_object_field(sharp_object* o, uInt index, sharp_object* value);
bool is_static_class(object*);

// Number fields of a class instance (the number is in the object's slot, see
// memory/sharp_object.h). `value` is stored as what the field is declared as:
// an integer field drops the fraction.
double number_field(sharp_object *instance, const string &name);
void set_number_field(sharp_object *instance, const string &name, double value);

/**
 * The field `name` of a class - its byte offset (address) and kind - for runtime code that reads a
 * field of a library class it knows (a list's array, a json_value's kind ...): looked up by NAME,
 * because the compiler puts fields where they pack best (memory/sharp_object.h). Throws when the
 * class has no such field. `isStatic`: one of the static fields, else an instance field.
 */
const sharp_field& field_of_class(sharp_class *sc, const char *name, bool isStatic = false);

// Member reading
double read_numeric_value(sharp_object *o, Int index);
string read_string_value(sharp_object *o);

// Complex member Assignment
void assign_numeric_class_field(sharp_object* o, double value);
void assign_object_class_field(sharp_object* o, string &name, sharp_object* value);
object* assign_instance_to_class_field(string &name, sharp_object* o, sharp_object *instance);

#endif //SHARP_REFLECT_HELPERS_H
