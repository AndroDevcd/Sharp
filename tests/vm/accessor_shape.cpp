// THE ACCESSORS OF AN OBJECT, ONE FUNCTION EACH - compiled by accessor_shape.sh, which reads the
// machine code back (objdump) and checks that each one is what a field read by hand would be: the
// loads and stores the layout needs, no call, no branch. That is what proves the accessors of
// runtime/memory/sharp_object.h are inlined and that their SHARP_CHECKED checks leave nothing
// behind in a normal build.
//
// Each function is extern "C" so that its name in the object file is the name written here.
#include "../../runtime/memory/sharp_object.h"

extern "C" {

uint32_t shape_length(const sharp_object *o) { return o->array_length(); }
uint32_t shape_class_id(const sharp_object *o) { return o->class_id(); }
object_kind shape_kind(const sharp_object *o) { return o->kind(); }
bool shape_is_old(const sharp_object *o) { return o->is_old(); }

// (a field by its byte offset; the kind is a constant where the runtime knows it, as here)
sharp_object* shape_object_field(const sharp_object *o, Int at) { return o->ref_field(at); }
int64_t shape_whole_field(const sharp_object *o, Int at) { return o->whole_field_at(at, FK_INT32); }
void shape_set_whole_field(sharp_object *o, Int at, int64_t value) { o->set_whole_field_at(at, FK_INT32, value); }
double shape_decimal_field(const sharp_object *o, Int at) { return o->decimal_field_at(at); }
void shape_set_decimal_field(sharp_object *o, Int at, double value) { o->set_decimal_field_at(at, value); }

sharp_object* shape_object_at(const sharp_object *o, Int i) { return o->object_at(i); }
int64_t shape_int64_element(const sharp_object *o, Int i) { return o->element<int64_t>(i); }
void shape_set_int8_element(sharp_object *o, Int i, int8_t value) { o->element<int8_t>(i) = value; }

// the store, and the write barrier's tests: its one call is gc_remember_store, taken only when an
// old object gets a young one
void shape_set_object_field(sharp_object *o, Int at, sharp_object *value) { o->set_ref_field(at, value); }

}
