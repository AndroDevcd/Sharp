//
// JSON read by yyjson, its values made in the VM (json_yyjson.cpp; the library itself is the
// folder yyjson/ beside this file - yyjson/README.md).
//
#ifndef SHARP_JSON_YYJSON_H
#define SHARP_JSON_YYJSON_H

#include "../interrupt_internal.h"

/**
 * Read `text` (a string or an _int8[]) as one JSON document and store its value - a
 * std.data#json_value, of the class `sample` is one of - into `first`. False, with nothing stored,
 * when it is not read here: the text is not JSON, it is nested deeper than `max_depth`, or an
 * object names a member twice (the reader in Sharp does those, and says what is wrong).
 */
bool json_read_into_values(sharp_object *text, sharp_object *sample, Int max_depth, object *first);

#endif //SHARP_JSON_YYJSON_H
