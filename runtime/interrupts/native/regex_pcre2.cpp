//
// REGULAR EXPRESSIONS BY PCRE2 (runtime/interrupts/native/pcre2: the library, as its authors publish it)
//
// The library does all of it - reads the pattern, makes machine code of it where the processor
// has a compiler for that (x86-64, ARM), and searches. What is here keeps the patterns of a thread
// made ready (a program searches with the same few again and again) and hands back plain numbers.
//
//      characters are BYTES, as everywhere in std.text#regex: `.` is one byte, a letter outside
//      ASCII is the bytes of its UTF-8 (and matches them)
//      `$` is the end of the text only, not before a last line feed
//
// A search that takes more steps than the library's limit (ten million: a pattern made to take
// forever) is given up, and the caller is told so.
//
#define PCRE2_CODE_UNIT_WIDTH 8
#define PCRE2_STATIC 1
#include "pcre2/src/pcre2.h"
#include "regex_pcre2.h"
#include <cstring>
#include <string>
#include <vector>

namespace {

struct ready {
    std::string pattern;
    bool ignore_case = false;
    pcre2_code *code = nullptr;
    pcre2_match_data *data = nullptr;
    int64_t groups = 0;
    uint64_t used = 0;
};

/** this thread's patterns, and what a search needs besides */
struct shelf {
    static const size_t MOST = 64;
    std::vector<ready> kept;
    pcre2_match_context *how = nullptr;
    pcre2_jit_stack *stack = nullptr;
    uint64_t clock = 0;
    std::vector<double> found;

    ~shelf() {
        for(ready &one : kept) { pcre2_match_data_free(one.data); pcre2_code_free(one.code); }
        if(how != nullptr) pcre2_match_context_free(how);
        if(stack != nullptr) pcre2_jit_stack_free(stack);
    }
};

shelf& mine() {
    static thread_local shelf held;
    return held;
}

/** the pattern made ready (kept from the last time when it was); null when the library refuses it */
ready* ready_for(const uint8_t *pattern, size_t n, bool ignore_case, int *error, size_t *where) {
    shelf &held = mine();
    for(ready &one : held.kept) {
        if(one.ignore_case == ignore_case && one.pattern.size() == n && memcmp(one.pattern.data(), pattern, n) == 0) {
            one.used = ++held.clock;
            return &one;
        }
    }
    int problem = 0;
    PCRE2_SIZE at = 0;
    const uint32_t options = PCRE2_DOLLAR_ENDONLY | (ignore_case ? PCRE2_CASELESS : 0);
    pcre2_code *code = pcre2_compile((PCRE2_SPTR) pattern, n, options, &problem, &at, nullptr);
    if(code == nullptr) {
        if(error != nullptr) *error = problem;
        if(where != nullptr) *where = (size_t) at;
        return nullptr;
    }
    pcre2_jit_compile(code, PCRE2_JIT_COMPLETE);        // (no machine code on this processor: the library runs it itself)
    uint32_t groups = 0;
    pcre2_pattern_info(code, PCRE2_INFO_CAPTURECOUNT, &groups);

    if(held.kept.size() >= shelf::MOST) {
        // the one not used for the longest time makes room
        size_t oldest = 0;
        for(size_t i = 1; i < held.kept.size(); i++) { if(held.kept[i].used < held.kept[oldest].used) oldest = i; }
        pcre2_match_data_free(held.kept[oldest].data);
        pcre2_code_free(held.kept[oldest].code);
        held.kept.erase(held.kept.begin() + (long) oldest);
    }
    ready made;
    made.pattern.assign((const char*) pattern, n);
    made.ignore_case = ignore_case;
    made.code = code;
    made.data = pcre2_match_data_create_from_pattern(code, nullptr);
    made.groups = (int64_t) groups + 1;
    made.used = ++held.clock;
    held.kept.push_back(std::move(made));
    return &held.kept.back();
}

}

long long sn_pcre2_groups(const uint8_t *pattern, size_t n, int ignore_case, char *why, size_t room, int64_t *where) {
    int error = 0;
    size_t at = 0;
    ready *made = ready_for(pattern, n, ignore_case != 0, &error, &at);
    if(made != nullptr) return made->groups;
    if(why != nullptr && room > 0) {
        why[0] = '\0';
        pcre2_get_error_message(error, (PCRE2_UCHAR*) why, room);
        why[room - 1] = '\0';
    }
    if(where != nullptr) *where = (int64_t) at;
    return -1;
}

long long sn_pcre2_search(const uint8_t *pattern, size_t pattern_n, int ignore_case,
                          const uint8_t *text, int64_t n, int64_t from, int whole, int64_t limit,
                          const double **list, int64_t *slots) {
    ready *made = ready_for(pattern, pattern_n, ignore_case != 0, nullptr, nullptr);
    if(made == nullptr || made->data == nullptr) return -1;
    shelf &held = mine();
    if(held.how == nullptr) {
        held.how = pcre2_match_context_create(nullptr);
        held.stack = pcre2_jit_stack_create(32 * 1024, 4 * 1024 * 1024, nullptr);
        if(held.how != nullptr && held.stack != nullptr) pcre2_jit_stack_assign(held.how, nullptr, held.stack);
    }
    static const uint8_t nothing = 0;
    if(text == nullptr) text = &nothing;                // (an empty text: the library wants an address all the same)
    const int64_t each = made->groups * 2;
    *slots = each;
    held.found.clear();
    const uint32_t options = whole ? (PCRE2_ANCHORED | PCRE2_ENDANCHORED) : 0;
    long long matches = 0;
    while(from <= n && (limit <= 0 || matches < limit)) {
        const int answer = pcre2_match(made->code, (PCRE2_SPTR) text, (PCRE2_SIZE) n, (PCRE2_SIZE) from, options, made->data, held.how);
        if(answer == PCRE2_ERROR_NOMATCH) break;
        if(answer < 0) return -2;                       // (the limit of steps or of memory: given up)
        const PCRE2_SIZE *places = pcre2_get_ovector_pointer(made->data);
        const size_t before = held.found.size();
        held.found.resize(before + (size_t) each);
        // (answer: how many of the groups were reached - the ones after the last are unset, as the library leaves them)
        for(int64_t i = 0; i < each; i++) {
            const PCRE2_SIZE place = places[i];
            held.found[before + (size_t) i] = place == PCRE2_UNSET ? -1.0 : (double) place;
        }
        matches++;
        if(whole) break;
        int64_t begins = (int64_t) places[0], ends = (int64_t) places[1];
        if(ends < begins) {                             // (\K moved the beginning past the end: the match is where it ended)
            held.found[before] = (double) ends;
            begins = ends;
        }
        // after a match of nothing the search moves on by one character, so it ends
        from = ends > begins ? ends : ends + 1;
    }
    *list = held.found.data();
    return matches;
}
