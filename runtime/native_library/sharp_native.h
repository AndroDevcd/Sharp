//
// THE NATIVE LIBRARY: the heavy loops of the standard library, in C++
//
// Fingerprints (SHA-256, SHA-1, MD5), a checksum (CRC-32), DEFLATE both ways, and the quoting of
// a text for JSON. (Regular expressions and the reading of JSON are libraries of others, beside
// the VM's door to all of this: runtime/interrupts/native/pcre2 and yyjson.) The standard
// library has every one of them written in Sharp as well (std.crypto, std.compress); these are
// the same work done by the processor directly - SHA-256 with the processor's own instructions
// for it where it has them.
//
// THIS FOLDER STANDS ON ITS OWN. Nothing in it knows the VM: no object, no garbage collector, no
// thread of the VM, no header from outside the folder but the C library's. Every function takes
// bytes and lengths and gives bytes and numbers. The VM reaches it through ONE file,
// runtime/interrupts/native_library.cpp, which turns Sharp arrays into these calls.
//
// So it can be taken out: build the .cpp files of this folder as a shared library (the functions
// are `extern "C"` and named `sn_...`), and let that one file of the VM look them up there instead
// of calling them - a change of the build and of that file, not of anything here. A VM without
// the library answers "not there", and the standard library does the work in Sharp, as before.
//
#ifndef SHARP_NATIVE_LIBRARY_H
#define SHARP_NATIVE_LIBRARY_H

#include <cstddef>
#include <cstdint>

extern "C" {

// ---- fingerprints (hashes.cpp). `state` is the running state of the hash, one number of 32 bits
// in each 64-bit element (as std.crypto's hash_work keeps it): 8 for SHA-256, 5 for SHA-1, 4 for
// MD5. `blocks` blocks of 64 bytes are stirred into it.
void sn_sha256_blocks(int64_t *state, const uint8_t *data, size_t blocks);
void sn_sha1_blocks(int64_t *state, const uint8_t *data, size_t blocks);
void sn_md5_blocks(int64_t *state, const uint8_t *data, size_t blocks);

// ---- CRC-32 (crc32.cpp), as gzip, zip and png use it: `so_far` is 0 for the first bytes, then
// what the call before gave back
uint32_t sn_crc32(uint32_t so_far, const uint8_t *data, size_t count);

// ---- DEFLATE (deflate.cpp, inflate.cpp): the bare stream (RFC 1951), no gzip or zlib wrapping

/** the most bytes sn_deflate can need for `count` bytes of input */
size_t sn_deflate_bound(size_t count);

/**
 * Compress `count` bytes into `out` (room for `room` bytes; sn_deflate_bound is always enough).
 * `level` 1 (quick) to 9 (small); 6 is the usual. Returns the bytes written, 0 when `out` was too small.
 */
size_t sn_deflate(const uint8_t *in, size_t count, uint8_t *out, size_t room, int level);

/**
 * Decompress the stream that begins at `in` (`count` bytes are there; the stream may end before)
 * into `out` (room for `room` bytes). Returns the bytes written; -1 when the stream is damaged
 * or cut off; -2 when `out` is too small (call again with more room). `*used`, when not null, gets
 * the bytes of `in` the stream took.
 */
long long sn_inflate(const uint8_t *in, size_t count, uint8_t *out, size_t room, size_t *used);

// ---- JSON, written (json.cpp). The values of a document are objects of the program, so the walk
// over them is the VM's (runtime/interrupts/native_library.cpp); what is here is the text of it.

/**
 * `text` (`n` bytes) in double quotes with everything escaped that has to be, as
 * std.data#json_writer writes it: `"` and `\`, the control characters (\n \r \t \b \f, the
 * others and 127 as \u00XX) - and with `ascii_only` every character outside ASCII as \uXXXX
 * (a pair of them above 0xFFFF; a byte that is not UTF-8 as the character with its number).
 * `out` needs room for 6 * n + 2 bytes; returns how many were written.
 */
size_t sn_json_quote(const uint8_t *text, size_t n, int ascii_only, uint8_t *out);

}

#endif //SHARP_NATIVE_LIBRARY_H
