// The areas of the native library (interrupt `native_library`, runtime/interrupts/native_library.cpp): each has a range of the
// numbers that pick a function ("which"), and a file of its own that handles them - so that work on one area does not touch
// another's code. `which` = the first number of a range asks "is this area there?" and is answered 1.
//
//   100 - 199   area_crypto.cpp ciphers, signatures, key agreement, password hashing, more fingerprints
//   200 - 249   area_compress.cpp zlib / zstd / bzip2 / lz4 and the like
//   250 - 299   area_text.cpp  Unicode tables, normalization, case folding, segmentation
//   300 - 349   area_image.cpp decoding and encoding of pictures
//   350 - 399   area_serial.cpp binary and text formats (msgpack, protobuf, yaml, toml accelerators)
//   400 - 449   area_misc.cpp  anything else that needs the processor: hashes of other kinds, caches, ...
//
#ifndef SHARP_NATIVE_AREAS_H
#define SHARP_NATIVE_AREAS_H

#include "interrupt_internal.h"

void op_native_area_crypto(Int which);     // 100 - 199
void op_native_area_compress(Int which);     // 200 - 249
void op_native_area_text(Int which);     // 250 - 299
void op_native_area_image(Int which);     // 300 - 349
void op_native_area_serial(Int which);     // 350 - 399
void op_native_area_misc(Int which);     // 400 - 449

#endif
