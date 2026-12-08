//
// REGULAR EXPRESSIONS BY PCRE2: what the VM asks of it (regex_pcre2.cpp; the library itself is
// the folder pcre2/ beside this file, as its authors publish it - pcre2/README.md).
//
#ifndef SHARP_REGEX_PCRE2_H
#define SHARP_REGEX_PCRE2_H

#include <cstddef>
#include <cstdint>

extern "C" {

// The whole of Perl's
// patterns - groups that look ahead and behind, what a group took once more (\1), names for groups -
// compiled to machine code where the processor has a compiler for it. Characters are bytes. A
// pattern is made ready the first time it is met and kept (the last 64 of a thread).

/**
 * How many groups the pattern has, the whole match counted (so 1 and more); -1 when it is no
 * pattern - `why` (room for `room` bytes) then says what is wrong, `*where` at which character.
 */
long long sn_pcre2_groups(const uint8_t *pattern, size_t n, int ignore_case, char *why, size_t room, int64_t *where);

/**
 * Every place the pattern fits in `text` (`n` bytes) from `from` on, left to right, at most
 * `limit` (0: all) - or, with `whole`, whether it fits the whole text from `from`. Returns how
 * many, `*slots` numbers for each in `*list` (where each group begins and ends, -1 for one that
 * took no part; they stay until this thread's next call); -1: no pattern; -2: given up (a search
 * of more steps than the library allows).
 */
long long sn_pcre2_search(const uint8_t *pattern, size_t pattern_n, int ignore_case,
                          const uint8_t *text, int64_t n, int64_t from, int whole, int64_t limit,
                          const double **list, int64_t *slots);

}

#endif //SHARP_REGEX_PCRE2_H
