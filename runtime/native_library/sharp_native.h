//
// THE NATIVE LIBRARY: the heavy loops of the standard library, in C++
//
// Fingerprints (SHA-256, SHA-1, MD5), a checksum (CRC-32), DEFLATE both ways. (Regular
// expressions and JSON are not here: runtime/interrupts/native - PCRE2, yyjson, and the VM's
// own writing of JSON.) The standard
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

// ---- big integers (bigint.cpp): MAGNITUDES, arrays of limbs of 9 decimal digits (base 10^9), least
// significant first, as std.math#big_integer keeps them. Every input is trimmed (no leading zero limb,
// zero is the one limb 0) and so is every output; the number of limbs written is what the function
// returns (or says through the pointers).

/** a + b into `out` (room for max(na, nb) + 1 limbs) */
size_t sn_big_add(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out);

/** a - b into `out` (room for na limbs); a is not less than b */
size_t sn_big_subtract(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out);

/** a * b into `out` (room for na + nb limbs) */
size_t sn_big_multiply(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out);

/** a / b and a % b: `quotient` has room for na limbs, `remainder` for max(na, nb); b is not zero */
void sn_big_divide(const int64_t *a, size_t na, const int64_t *b, size_t nb,
                   int64_t *quotient, size_t *quotient_limbs, int64_t *remainder, size_t *remainder_limbs);

// ---- the operating system's random bytes (random.cpp): false when the system gave none
bool sn_random_bytes(uint8_t *into, size_t count);

}

#endif //SHARP_NATIVE_LIBRARY_H
