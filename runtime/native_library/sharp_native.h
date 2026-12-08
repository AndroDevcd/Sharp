//
// THE NATIVE LIBRARY: the heavy loops of the standard library, in C++
//
// Fingerprints (SHA-256, SHA-1, MD5), a checksum (CRC-32), DEFLATE both ways, the search of a
// regular expression, and the reading and writing of JSON. The standard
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

// ---- a regular expression, run (regex.cpp). The pattern is compiled by std.text.regex into a
// program of `steps` steps - `ops`, `arg_a`, `arg_b`, numbers in 64-bit decimals as that class
// keeps them - with its `set_count` character sets in `sets` (256 bytes a set; byte
// [128 + character] is not 0 for a member).

/**
 * Look for the pattern in `text` (`n` characters): from place `from` on, the leftmost place it
 * fits - or, with `whole`, only at `from` and only when it reaches the end of the text. Returns
 * 1 when found, with the place of every group in `captures` (`slots` numbers: where each begins
 * and ends, -1 for a group that took no part); 0 when not; -1 when the program names a step, a
 * set or a group that is not there (nothing was searched).
 *
 * `tried` is the search's memory, a bit for each (place, step) pair: ((n + 1) * steps) / 8 + 1
 * bytes, all 0 before the first search of a text. `touched[0..1]` is the part of it the search
 * before this one wrote (-1 in [1]: none); it is cleared here, and set to what this one wrote.
 */
int sn_regex_search(const double *ops, const double *arg_a, const double *arg_b, int64_t steps,
                    const uint8_t *sets, int64_t set_count, int ignore_case,
                    const uint8_t *text, int64_t n, int64_t from, int whole,
                    double *captures, int64_t slots,
                    uint8_t *tried, int64_t *touched);

/**
 * Every place the pattern fits, left to right, none inside another: sn_regex_search from `from`
 * on, again after each match (one character further after a match of nothing), at most `limit`
 * times (0: as often as it fits). Returns how many were found and points `*list` at the places
 * of their groups - `slots` numbers for each match, one match after the other (they stay until
 * this thread's next call); -1 as sn_regex_search does.
 */
long long sn_regex_search_all(const double *ops, const double *arg_a, const double *arg_b, int64_t steps,
                              const uint8_t *sets, int64_t set_count, int ignore_case,
                              const uint8_t *text, int64_t n, int64_t from, int64_t limit, int64_t slots,
                              uint8_t *tried, int64_t *touched, const double **list);

// ---- JSON, read (json.cpp). The text is walked once and what is in it is written down as a
// list of numbers, one entry after another, in the order of the text. An entry is its kind and
// then what the kind needs:
enum {
    SN_JSON_OBJECT = 1,         // members; 1 when every name is a shared one and none comes twice, else 0.  Its members follow: a name, a value, each
    SN_JSON_ARRAY = 2,          // elements.  Its elements follow
    SN_JSON_STRING = 3,         // where its characters begin; where they end (no escape in it)
    SN_JSON_STRING_ESCAPED = 4, // where its opening quote is (it holds escapes: not resolved, not checked)
    SN_JSON_NUMBER = 5,         // its value
    SN_JSON_NUMBER_HARD = 6,    // where it begins (too many digits or too large an exponent to work out exactly here)
    SN_JSON_TRUE = 7, SN_JSON_FALSE = 8, SN_JSON_NULL = 9,
    SN_JSON_NAME = 10,          // the number of a name met before (names are numbered from 0 as they are first met)
    SN_JSON_NAME_NEW = 11,      // begin; end: a name met for the first time, which takes the next number
    SN_JSON_NAME_ALONE = 12,    // begin; end: a name without a number (empty, very long, or one too many)
    SN_JSON_NAME_ESCAPED = 13   // where its opening quote is
};

/**
 * Read the `n` bytes of `text` as one JSON value nested at most `max_depth` deep. Returns how many
 * numbers the list has and points `*list` at them (they stay until this thread's next call);
 * -1 when the text is not JSON or is nested deeper - nothing is said about why.
 */
long long sn_json_scan(const uint8_t *text, size_t n, int64_t max_depth, const double **list);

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
