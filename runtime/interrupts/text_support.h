//
// What the instructions STRHASH and STREQ ask of the runtime when the header of a string does not decide
// (interrupts/text_bytes.cpp has the code; the interpreter, jit_runtime.cpp and the interrupts of
// string.sharp all use it, so a text is hashed and compared in ONE place).
//
#ifndef SHARP_TEXT_SUPPORT_H
#define SHARP_TEXT_SUPPORT_H

#include <cstdint>
#include "../memory/sharp_object.h"

/** the number string.hash_code() gives for a text; a string keeps it in its header once it is worked out. A null text hashes as a text of no characters. */
int64_t text_hash_of(sharp_object *text);

/** do two texts hold the same characters? Null counts as a text of no characters. */
bool text_same_of(sharp_object *left, sharp_object *right);

#endif //SHARP_TEXT_SUPPORT_H
