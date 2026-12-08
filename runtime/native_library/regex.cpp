//
// Running a regular expression (sharp_native.h says what it is given and gives back).
//
// The pattern is compiled by std.text.regex, in Sharp, into a small program - "this character
// must be next", "try from here first, and from there when that fails", "note the position" -
// and this file RUNS that program over a text: the loop that std.text.regex#regex.run is, step
// for step, so that the two give the same answer for every pattern and text.
//
// It is a backtracking search that remembers which (place in the text, step of the program)
// pairs it has tried - a pair that failed once fails again, so no pair is run twice and the
// search cannot take longer than text x program steps, whatever the pattern ("(a*)*b" included).
// The memory of pairs is the caller's (`tried`, a bit for each pair), kept between the searches of
// one text: only the part a search touched is cleared for the next.
//
// Two things this loop does that the one in Sharp does not, neither of which changes an answer:
//   - a pair is remembered only at a step that branches (OP_SPLIT). Between two branches the
//     program runs in a straight line, so what happens from any pair follows from the branches
//     it reaches, and every loop of a pattern passes through one.
//   - "one character, as often as it comes" (`.*`, `\d+`, `[a-z]*`: a branch, a character and a
//     jump back) is run as ONE step: forward through the text in a tight loop, noting each
//     place as the branch would, and one entry on the stack for all the places to come back
//     to, where the loop in Sharp puts one for each.
//   - before anything is run, the characters a match can BEGIN with are worked out from the
//     program; a place in the text holding none of them is passed over without running a step.
//
#include "sharp_native.h"
#include <cstring>
#include <vector>

namespace {

enum { OP_CHAR = 0, OP_ANY = 1, OP_SET = 2, OP_SPLIT = 3, OP_JUMP = 4, OP_SAVE = 5, OP_BOL = 6, OP_EOL = 7, OP_WORDB = 8,
       OP_NWORDB = 9, OP_MATCH = 10,
       OP_MANY = 11 };      // (made here, never by the compiler) step a + 1, as often as it comes, then on at b

struct step { int32_t op, a, b; };
// kind 0: go on at step a, place b; 1: capture slot a was b; 2: go on at step a, place b - and
// after that at b - 1, b - 2 ... down to `least`
struct way_back { int32_t kind, a; int64_t b, least; };

inline bool is_word(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
inline bool at_boundary(const int8_t *t, int64_t n, int64_t at) {
    const bool before = at > 0 && is_word(t[at - 1]);
    const bool after = at < n && is_word(t[at]);
    return before != after;
}

/**
 * Which characters can a match begin with? `can[c + 128]` is set for each; false when a match
 * can be empty - then every place has to be tried. (A test of the place - ^, $, a word's edge - takes
 * no character: what begins a match is what comes after it.)
 */
bool first_characters(const std::vector<step> &program, const uint8_t *sets, bool ignore_case, bool *can) {
    static thread_local std::vector<int32_t> todo;
    static thread_local std::vector<uint8_t> seen;
    seen.assign(program.size(), 0);
    todo.clear();
    todo.push_back(0);
    for(int i = 0; i < 256; i++) can[i] = false;
    while(!todo.empty()) {
        const int32_t pc = todo.back();
        todo.pop_back();
        if(seen[(size_t) pc]) continue;
        seen[(size_t) pc] = 1;
        const step &now = program[(size_t) pc];
        switch(now.op) {
            case OP_CHAR:
                if(now.a < -128 || now.a > 127) break;      // (no character is that: nothing begins here)
                can[now.a + 128] = true;
                if(ignore_case && now.a >= 'a' && now.a <= 'z') can[now.a - 32 + 128] = true;
                break;
            case OP_ANY:
                for(int c = -128; c < 128; c++) if(c != '\n') can[c + 128] = true;
                break;
            case OP_SET:
                for(int c = 0; c < 256; c++) if(sets[(int64_t) now.a * 256 + c] != 0) can[c] = true;
                break;
            case OP_SPLIT: todo.push_back(now.a); todo.push_back(now.b); break;
            case OP_JUMP:  todo.push_back(now.a); break;
            case OP_MANY:  todo.push_back(now.a); todo.push_back(now.b); break;
            case OP_MATCH: return false;
            default:       todo.push_back(pc + 1); break;  // a group's mark, a test of the place
        }
    }
    return true;
}

/**
 * The pattern searched with last on this thread, made ready: a search is most often one of many
 * with the same pattern (every line of a file, every match in a text), and what it was given
 * is compared - a few hundred bytes - instead of read, checked and prepared again.
 */
struct ready_pattern {
    std::vector<double> ops, arg_a, arg_b;          // what it was made from
    std::vector<uint8_t> sets;
    int64_t slots = -1;
    bool ignore_case = false;
    std::vector<step> program;
    bool fits = false;                              // every step names only what is there
    bool filtered = false;                          // `can` says what a match begins with
    bool can[256];
};

template<class number> bool same(const std::vector<number> &kept, const number *given, size_t count) {
    return kept.size() == count && (count == 0 || memcmp(kept.data(), given, count * sizeof(number)) == 0);
}

const ready_pattern& made_ready(const double *ops, const double *arg_a, const double *arg_b, int64_t steps,
                                const uint8_t *sets, int64_t set_count, bool ignore_case, int64_t slots) {
    static thread_local ready_pattern last;
    const size_t count = (size_t) steps, members = (size_t) set_count * 256;
    if(last.slots == slots && last.ignore_case == ignore_case && same(last.ops, ops, count) && same(last.arg_a, arg_a, count)
       && same(last.arg_b, arg_b, count) && same(last.sets, sets, members))
        return last;

    last.ops.assign(ops, ops + count);
    last.arg_a.assign(arg_a, arg_a + count);
    last.arg_b.assign(arg_b, arg_b + count);
    last.sets.assign(sets, sets + members);
    last.slots = slots;
    last.ignore_case = ignore_case;
    last.fits = false;
    std::vector<step> &program = last.program;
    program.resize(count);
    for(int64_t i = 0; i < steps; i++) {
        // a step names only what is there: a step of the program, a set, a capture slot - and
        // only the end of the pattern has nothing after it
        const double kind = ops[i], one = arg_a[i], two = arg_b[i];
        const bool fine = kind == OP_SPLIT ? one >= 0 && one < steps && two >= 0 && two < steps
                        : kind == OP_JUMP ? one >= 0 && one < steps
                        : kind == OP_SET ? one >= 0 && one < set_count && i + 1 < steps
                        : kind == OP_SAVE ? one >= 0 && one < slots && i + 1 < steps
                        : kind == OP_CHAR ? one >= -1e9 && one <= 1e9 && i + 1 < steps
                        : kind == OP_MATCH ? true
                        : (kind == OP_ANY || kind == OP_BOL || kind == OP_EOL || kind == OP_WORDB || kind == OP_NWORDB) && i + 1 < steps;
        if(!fine) return last;
        program[(size_t) i] = { (int32_t) kind, (int32_t) one, (int32_t) two };
    }
    // L: branch to L + 1 first, then L + 3;  L + 1: one character;  L + 2: jump to L
    for(int64_t i = 0; i + 3 < steps; i++) {
        step &at = program[(size_t) i];
        const step &body = program[(size_t) i + 1], &back = program[(size_t) i + 2];
        if(at.op == OP_SPLIT && at.a == i + 1 && at.b == i + 3 && back.op == OP_JUMP && back.a == i
           && (body.op == OP_CHAR || body.op == OP_ANY || body.op == OP_SET))
            at.op = OP_MANY;
    }
    last.filtered = first_characters(program, sets, ignore_case, last.can);
    last.fits = true;
    return last;
}

}

int sn_regex_search(const double *ops, const double *arg_a, const double *arg_b, int64_t steps,
                    const uint8_t *sets, int64_t set_count, int ignore_case,
                    const uint8_t *text, int64_t n, int64_t from, int whole,
                    double *captures, int64_t slots,
                    uint8_t *tried, int64_t *touched) {
    static thread_local std::vector<way_back> stack;
    static thread_local std::vector<int64_t> caps;
    const ready_pattern &ready = made_ready(ops, arg_a, arg_b, steps, sets, set_count, ignore_case != 0, slots);
    if(!ready.fits) return -1;
    const std::vector<step> &program = ready.program;
    sets = ready.sets.data();
    caps.resize((size_t) slots);
    const int8_t *t = (const int8_t*) text;

    // what the search before this one touched is cleared; from here on this search notes its own
    for(int64_t i = touched[0]; i <= touched[1]; i++) tried[i] = 0;
    int64_t low = INT64_MAX, high = -1;

    const bool *can = ready.can;
    const bool filtered = !whole && ready.filtered;

    const int64_t last_start = whole ? from : n;
    bool found = false;
    for(int64_t start = from; start <= last_start && !found; start++) {
        if(filtered) {
            while(start < n && !can[t[start] + 128]) start++;
            if(start >= n) break;                           // (a match holds a character at least: none at the end)
        }
        for(int64_t i = 0; i < slots; i++) caps[(size_t) i] = -1;
        stack.clear();
        int64_t pc = 0, sp = start;
        while(true) {
            bool failed = false;
            const step &now = program[(size_t) pc];
            bool again = false;
            if(now.op == OP_MANY) {
                // every place the branch would be reached at is noted as it would note it; the first
                // one noted before ends the run, as it would fail there
                const step &body = program[(size_t) pc + 1];
                const uint8_t *members = body.op == OP_SET ? sets + (int64_t) body.a * 256 + 128 : nullptr;
                const int64_t first = sp;
                int64_t at = sp, last = -1;         // last: the last place noted now
                while(true) {
                    const int64_t pair = at * steps + pc, byte = pair >> 3;
                    const uint8_t bit = (uint8_t)(1u << (pair & 7));
                    if(tried[byte] & bit) break;
                    tried[byte] |= bit;
                    last = at;
                    if(at >= n) break;
                    int c = t[at];
                    bool fits;
                    if(members != nullptr) fits = members[c] != 0;
                    else if(body.op == OP_ANY) fits = c != '\n';
                    else { if(ignore_case && c >= 'A' && c <= 'Z') c += 32; fits = c == body.a; }
                    if(!fits) break;
                    at++;
                }
                if(last < 0) {
                    failed = true;
                } else {
                    const int64_t low_byte = (first * steps + pc) >> 3, high_byte = (last * steps + pc) >> 3;
                    if(low_byte < low) low = low_byte;
                    if(high_byte > high) high = high_byte;
                    if(last > first) stack.push_back({ 2, now.b, last - 1, first });
                    pc = now.b;
                    sp = last;
                    continue;
                }
            } else if(now.op == OP_SPLIT) {
                const int64_t pair = sp * steps + pc, byte = pair >> 3;
                const uint8_t bit = (uint8_t)(1u << (pair & 7));
                again = (tried[byte] & bit) != 0;
                if(!again) {
                    tried[byte] |= bit;
                    if(byte < low) low = byte;
                    if(byte > high) high = byte;
                }
            }
            if(again || failed) {
                failed = true;
            } else {
                switch(now.op) {
                    case OP_CHAR: {
                        int c = sp < n ? t[sp] : 0;
                        if(ignore_case && c >= 'A' && c <= 'Z') c += 32;
                        if(sp < n && c == now.a) { pc++; sp++; } else failed = true;
                        break;
                    }
                    case OP_ANY:
                        if(sp < n && t[sp] != '\n') { pc++; sp++; } else failed = true;
                        break;
                    case OP_SET:
                        if(sp < n && sets[(int64_t) now.a * 256 + 128 + t[sp]] != 0) { pc++; sp++; } else failed = true;
                        break;
                    case OP_SPLIT:
                        stack.push_back({ 0, now.b, sp, 0 });
                        pc = now.a;
                        break;
                    case OP_JUMP:
                        pc = now.a;
                        break;
                    case OP_SAVE:
                        stack.push_back({ 1, now.a, caps[(size_t) now.a], 0 });
                        caps[(size_t) now.a] = sp;
                        pc++;
                        break;
                    case OP_BOL:
                        if(sp == 0) pc++; else failed = true;
                        break;
                    case OP_EOL:
                        if(sp == n) pc++; else failed = true;
                        break;
                    case OP_WORDB:
                        if(at_boundary(t, n, sp)) pc++; else failed = true;
                        break;
                    case OP_NWORDB:
                        if(!at_boundary(t, n, sp)) pc++; else failed = true;
                        break;
                    default:        // OP_MATCH
                        if(!whole || sp == n) found = true;
                        else failed = true;
                        break;
                }
                if(found) break;
            }
            if(failed) {
                // back to the most recent way not tried yet, the captures made since put back
                bool resumed = false;
                while(!stack.empty() && !resumed) {
                    way_back &back = stack.back();
                    if(back.kind == 2) {
                        // the places a run can be given back to, the furthest first; where what follows
                        // is one plain character, the places not holding it are passed over
                        const step &next = program[(size_t) back.a];
                        int64_t at = back.b;
                        if(next.op == OP_CHAR && !ignore_case) {
                            while(at >= back.least && t[at] != next.a) at--;
                        }
                        if(at < back.least) { stack.pop_back(); continue; }
                        pc = back.a; sp = at; resumed = true;
                        if(at == back.least) stack.pop_back(); else back.b = at - 1;
                        continue;
                    }
                    const way_back taken = back;
                    stack.pop_back();
                    if(taken.kind == 1) caps[(size_t) taken.a] = taken.b;
                    else { pc = taken.a; sp = taken.b; resumed = true; }
                }
                if(!resumed) break;
            }
        }
    }
    touched[0] = low == INT64_MAX ? 0 : low;
    touched[1] = high;
    if(found) {
        for(int64_t i = 0; i < slots; i++) captures[i] = (double) caps[(size_t) i];
    }
    return found ? 1 : 0;
}

long long sn_regex_search_all(const double *ops, const double *arg_a, const double *arg_b, int64_t steps,
                              const uint8_t *sets, int64_t set_count, int ignore_case,
                              const uint8_t *text, int64_t n, int64_t from, int64_t limit, int64_t slots,
                              uint8_t *tried, int64_t *touched, const double **list) {
    static thread_local std::vector<double> found;
    static thread_local std::vector<double> one;
    if(slots < 2) return -1;
    found.clear();
    one.assign((size_t) slots, -1);
    long long matches = 0;
    while(from <= n && (limit <= 0 || matches < limit)) {
        const int answer = sn_regex_search(ops, arg_a, arg_b, steps, sets, set_count, ignore_case,
                                           text, n, from, 0, one.data(), slots, tried, touched);
        if(answer < 0) return -1;
        if(answer == 0) break;
        found.insert(found.end(), one.begin(), one.end());
        matches++;
        // (after a match of nothing the search moves on by one character, so it ends)
        const int64_t begins = (int64_t) one[0], ends = (int64_t) one[1];
        from = ends > begins ? ends : ends + 1;
    }
    *list = found.data();
    return matches;
}
