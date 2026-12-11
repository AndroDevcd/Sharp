//
// An object of a class with `@json` read by the VM (json_read.cpp).
//
#ifndef SHARP_JSON_READ_H
#define SHARP_JSON_READ_H

#include "../interrupt_internal.h"

/**
 * One step of reading `text` into objects, by std.data#json_filling: reads on until the text
 * is done or something is needed that only the program can do (json_read.cpp says what the
 * three arguments hold). The answer:
 *
 *      0   read: the object is in held[3]
 *      1   make a new object of the class of the plan in held[1], into held[0]
 *      2   make the list of field at[0] of the plan in held[1], into held[0]
 *      3   set field at[0] of the object in held[2] to the number at[1] (the plan in held[1])
 *      4   check the rules of the object in held[2] (the plan in held[1])
 *     -1   not read here: the generated Sharp code reads it (and says what is wrong)
 */
Int json_read_step(sharp_object *text, sharp_object *at, sharp_object *held);

#endif //SHARP_JSON_READ_H
