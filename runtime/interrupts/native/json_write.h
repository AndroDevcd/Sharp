//
// JSON written by the VM: the walk over a document's values, and the text of it (json_write.cpp).
//
#ifndef SHARP_JSON_WRITE_H
#define SHARP_JSON_WRITE_H

#include "../interrupt_internal.h"
#include <string>

/**
 * The text of the document `root` (a std.data#json_value) into `out`: on one line, or every
 * level indented by `indent` spaces; with `ascii_only`, nothing but ASCII in it. False when it
 * could not be written here - json_writer in Sharp then writes it (and says what is wrong).
 */
bool json_write_text(sharp_object *root, Int indent, bool ascii_only, std::string &out);

/**
 * The text of an object of a class with `@json` into `out`, by the plan std.json's generator
 * wrote for the class (json_write.cpp, "AN OBJECT OF A CLASS"). False when it could not be
 * written here - the generated Sharp code then writes it (and says what is wrong).
 */
bool json_write_object(sharp_object *root, sharp_object *plan, std::string &out);

/**
 * The text of a std#list of objects of a class with `@json` into `out`: `[` the objects, written as above by the plan
 * of their class, `]`. False when it could not be written here (a list of something else, an element of a class the
 * plan is not of): the generated Sharp code then writes it.
 */
bool json_write_list(sharp_object *root, sharp_object *plan, std::string &out);

#endif //SHARP_JSON_WRITE_H
