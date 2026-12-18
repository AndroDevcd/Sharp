//
// Created by bknun on 9/21/2022.
//

#include "reflect_helpers.h"
#include "../virtual_machine.h"
#include "../types/sharp_field.h"
#include "../types/sharp_class.h"
#include "../memory/garbage_collector.h"
#include "../error/vm_exception.h"
#include "../types/access_flag.h"

bool ignoreStaticResolution = false;

void ignore_static_resolve(bool ignore) {
    ignoreStaticResolution = ignore;
}

bool is_static_class(sharp_object *object) {
    return object != NULL && object->is_statics();
}

object* resolve_field(string name, sharp_object* o) {
    if(o && o->has_class()) {
        sharp_class *representedClass = &vm.classes[o->class_id()];
        bool isStatic = is_static_class(o);

        for(Int i = 0; i < representedClass->totalFieldCount; i++) {
            sharp_field &field = representedClass->fields[i];
            if(field.name == name) {
                if(ignoreStaticResolution || isStatic == check_flag(field.flags, flag_static)) {
                    // A number field has no object to hand out: the object holds
                    // the number. Callers that want it use number_field().
                    if(field.type->type <= type_var && !field.isArray)
                        throw vm_exception("field `" + name + "` is a number: use number_field()");
                    return o->field_ref(field.address);
                }
                else {
                    return nullptr;
                }
            }
        }
    }

    return nullptr;
}


object* instantiate_class_field_array(string& name, sharp_object *o, sharp_class *sc, Int size) {
    auto field = resolve_field(name, o);
    if(field != nullptr) {
        copy_object(field, create_object(sc, size));
        return field;
    }

    string className = vm.classes[o->class_id()].fullName;
    throw vm_exception("could not find field `" + name + "` in class `" + className + "`");
}

object* instantiate_class_field(string& name, sharp_object *o, sharp_class *sc) {
    auto field = resolve_field(name, o);
    if(field != nullptr) {
        copy_object(field, create_object(sc));
        return field;
    }

    string className = vm.classes[o->class_id()].fullName;
    throw vm_exception("could not find field `" + name + "` in class `" + className + "`");
}

sharp_class* locate_class(const char *name) {
    for(uInt i = 0; i < vm.mf.classes; i++) {
        if(vm.classes[i].fullName == name) {
            return &vm.classes[i];
        }
    }

    return nullptr;
}

sharp_function* locate_function(const char *name) {
    for(uInt i = 0; i < vm.mf.methods; i++) {
        if(vm.methods[i].fullName == name) {
            return &vm.methods[i];
        }
    }

    return nullptr;
}

sharp_class* locate_class_simple(const char *name) {
    for(uInt i = 0; i < vm.mf.classes; i++) {
        if(vm.classes[i].name == name) {
            return &vm.classes[i];
        }
    }

    return nullptr;
}

sharp_class* locate_class_hashed(uint32_t hash) {
    for(uInt i = 0; i < vm.mf.classes; i++) {
        if(vm.classes[i].hash == hash) {
            return &vm.classes[i];
        }
    }

    return nullptr;
}

void assign_numeric_field(sharp_object* o, uInt index, double value) {
    o->set_decimal_at(index, value);     // as an integer or a decimal, by what the array holds
}

void assign_object_field(sharp_object* o, uInt index, sharp_object* value) {
    copy_object(o->slots() + index, value);
}


object* assign_instance_to_class_field(string &name, sharp_object* o, sharp_object *instance) {
    auto field = resolve_field(name, o);
    if(field) {
        if(field->o != nullptr) {
            if(!field->o->has_class()) {
                throw vm_exception("reflect: assigning class instance to non-class field: " + name);
            } else if(field->o->class_id() == instance->class_id()) {
                copy_object(field, instance);
                return field;
            } else {
                auto sc = vm.classes + instance->class_id();
                throw vm_exception("reflect: assigning incorrect class `" + sc->fullName + "` to field: " + name);
            }
        } else {
            copy_object(field, instance);
            return field;
        }
    }

    return nullptr;
}

/** the field `name` of the class of `o`, static or instance to match the object */
static sharp_field* find_field(const string &name, sharp_object *o) {
    if(o && o->has_class()) {
        sharp_class *representedClass = &vm.classes[o->class_id()];
        bool isStatic = is_static_class(o);

        for(Int i = 0; i < representedClass->totalFieldCount; i++) {
            sharp_field &field = representedClass->fields[i];
            if(field.name == name
               && (ignoreStaticResolution || isStatic == check_flag(field.flags, flag_static)))
                return &field;
        }
    }

    return nullptr;
}

static sharp_field* find_number_field(const string &name, sharp_object *o) {
    sharp_field *field = find_field(name, o);
    if(field == nullptr || field->type->type > type_var || field->isArray)
        throw vm_exception("no number field `" + name + "` in the object");
    return field;
}

double number_field(sharp_object *instance, const string &name) {
    sharp_field *field = find_number_field(name, instance);
    return field->type->type == type_var ? instance->decimal_field_at(field->address)
                                         : (double)instance->whole_field_at(field->address, field->kind);
}

void set_number_field(sharp_object *instance, const string &name, double value) {
    sharp_field *field = find_number_field(name, instance);
    if(field->type->type == type_var)
        instance->set_decimal_field_at(field->address, value);
    else
        instance->set_whole_field_at(field->address, field->kind, decimal_to_integer(value));
}

const sharp_field& field_of_class(sharp_class *sc, const char *name, bool isStatic) {
    if(sc != nullptr) {
        for(Int i = 0; i < sc->totalFieldCount; i++) {
            sharp_field &field = sc->fields[i];
            if(field.name == name && isStatic == (i >= sc->instanceFields)) return field;
        }
    }
    throw vm_exception(string("the class `") + (sc ? sc->fullName : string("?")) + "` has no field `" + name
                       + "`, which the runtime reads");
}

/** set the `value` field of a number object (int, long, double ... - std/primitives/numbers.sharp) */
void assign_numeric_class_field(sharp_object* o, double value) {
    set_number_field(o, "value", value);
}

void assign_object_class_field(sharp_object* o, string &name, sharp_object* value) {
    auto field = resolve_field(name, o);
    if(field) copy_object(field, value);
}

double read_numeric_value(sharp_object *o, Int index) {
    if(o) {
        if(o->holds_numbers()) {
            if(index < o->length())
                return o->decimal_at(index);
            else {
                stringstream ss;
                ss << "access to field at index: " << index << " with size of: " << o->length();
                throw vm_exception(vm.bounds_except, ss.str());
            }
        } else {
            stringstream ss;
            ss << "access to non-numeric field";
            throw vm_exception(vm.invalid_operation_except, ss.str());
        }
    }

    return 0;
}

/** the text of a string or an _int8[] (of another number array: each element as one byte); "" for null */
string read_string_value(sharp_object *o) {
    string s;
    if(o != NULL && o->holds_numbers()) {
        if(o->holds_bytes()) return string(o->text());
        for(Int i = 0; i < o->length(); i++) {
            s += (char)o->whole_at(i);
        }
    }
    return s;
}
