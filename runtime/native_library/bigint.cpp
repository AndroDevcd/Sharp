//
// BIG INTEGERS: the magnitude arithmetic of std.math#big_integer
//
// A magnitude is an array of 64-bit limbs holding 9 decimal digits each (base 1 000 000 000), least
// significant first - exactly what big_integer keeps. Every function here takes magnitudes without
// leading zero limbs (zero is the one limb { 0 }) and gives one back the same way. Signs stay with the
// caller.
//
//   add         school method, one pass
//   subtract    school method, one pass (a >= b)
//   multiply    school method below KARATSUBA_LIMBS, Karatsuba above it; a long number against a short one
//               is cut into pieces as long as the short one. The school method adds the products of 16
//               rows before it carries (a product is below 10^18, a 64-bit number holds 18 of them).
//   divide      Knuth's algorithm D (TAOCP 4.3.1) in base 10^9; a divisor of one limb has its own loop.
//               Nothing is wider than 64 bits (the largest number is about 2 * 10^18), so it builds on
//               every processor the VM does.
//
#include "sharp_native.h"
#include <algorithm>
#include <cstring>
#include <vector>

namespace {

const uint64_t BASE = 1000000000ULL;
#ifndef KARATSUBA_THRESHOLD
#define KARATSUBA_THRESHOLD 64
#endif
const size_t KARATSUBA_LIMBS = KARATSUBA_THRESHOLD;
const size_t ROWS_BEFORE_CARRY = 16;

typedef std::vector<int64_t> limbs;

/** the length of the magnitude without its leading zero limbs (at least 1) */
size_t trimmed(const int64_t *a, size_t count) {
    while(count > 1 && a[count - 1] == 0) count--;
    return count == 0 ? 1 : count;
}

/** carry through every limb: afterwards each is below BASE (what is left above the end is lost - callers leave room) */
void carry_through(uint64_t *acc, size_t count) {
    uint64_t carry = 0;
    for(size_t k = 0; k < count; k++) {
        const uint64_t value = acc[k] + carry;
        carry = value / BASE;
        acc[k] = value - carry * BASE;
    }
}

/** out[0 .. na + nb) = a * b by the school method; the shorter number is the one the rows come from */
void school(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out) {
    if(na < nb) { std::swap(a, b); std::swap(na, nb); }
    std::vector<uint64_t> acc(na + nb, 0);
    size_t rows = 0;
    for(size_t j = 0; j < nb; j++) {
        const uint64_t factor = (uint64_t) b[j];
        if(factor != 0) {
            uint64_t *target = acc.data() + j;
            for(size_t i = 0; i < na; i++) target[i] += factor * (uint64_t) a[i];
        }
        if(++rows == ROWS_BEFORE_CARRY) {
            carry_through(acc.data(), acc.size());
            rows = 0;
        }
    }
    carry_through(acc.data(), acc.size());
    for(size_t k = 0; k < acc.size(); k++) out[k] = (int64_t) acc[k];
}

/** x += v at limb `at` (x is long enough for the carry to stop inside it) */
void add_at(limbs &x, size_t at, const int64_t *v, size_t count) {
    int64_t carry = 0;
    size_t k = 0;
    for(; k < count; k++) {
        int64_t sum = x[at + k] + v[k] + carry;
        if(sum >= (int64_t) BASE) { sum -= (int64_t) BASE; carry = 1; } else carry = 0;
        x[at + k] = sum;
    }
    for(; carry != 0 && at + k < x.size(); k++) {
        int64_t sum = x[at + k] + carry;
        if(sum >= (int64_t) BASE) { sum -= (int64_t) BASE; carry = 1; } else carry = 0;
        x[at + k] = sum;
    }
}

/** x -= v (x >= v; v is not longer than x) */
void subtract_from(limbs &x, const int64_t *v, size_t count) {
    int64_t borrow = 0;
    size_t k = 0;
    for(; k < count; k++) {
        int64_t difference = x[k] - v[k] - borrow;
        if(difference < 0) { difference += (int64_t) BASE; borrow = 1; } else borrow = 0;
        x[k] = difference;
    }
    for(; borrow != 0 && k < x.size(); k++) {
        int64_t difference = x[k] - borrow;
        if(difference < 0) { difference += (int64_t) BASE; borrow = 1; } else borrow = 0;
        x[k] = difference;
    }
}

/** a * b as na + nb limbs (not trimmed) */
limbs multiply(const int64_t *a, size_t na, const int64_t *b, size_t nb) {
    if(na < nb) { std::swap(a, b); std::swap(na, nb); }
    limbs out(na + nb, 0);
    if(nb < KARATSUBA_LIMBS) {
        school(a, na, b, nb, out.data());
        return out;
    }
    if(na >= 2 * nb) {
        // the long one in pieces as long as the short one
        for(size_t at = 0; at < na; at += nb) {
            const size_t piece = std::min(nb, na - at);
            limbs part = multiply(a + at, piece, b, nb);
            add_at(out, at, part.data(), part.size());
        }
        return out;
    }
    // Karatsuba: a = a1 * B^m + a0, b = b1 * B^m + b0;  a * b = z2 * B^2m + (z1 - z0 - z2) * B^m + z0,
    // with z0 = a0 * b0, z2 = a1 * b1, z1 = (a0 + a1) * (b0 + b1)
    const size_t m = nb / 2;
    limbs z0 = multiply(a, m, b, m);
    limbs z2 = multiply(a + m, na - m, b + m, nb - m);
    limbs sa(std::max(m, na - m) + 1, 0), sb(std::max(m, nb - m) + 1, 0);
    memcpy(sa.data(), a, m * sizeof(int64_t));
    add_at(sa, 0, a + m, na - m);
    memcpy(sb.data(), b, m * sizeof(int64_t));
    add_at(sb, 0, b + m, nb - m);
    limbs z1 = multiply(sa.data(), sa.size(), sb.data(), sb.size());
    subtract_from(z1, z0.data(), z0.size());
    subtract_from(z1, z2.data(), z2.size());
    add_at(out, 0, z0.data(), z0.size());
    add_at(out, m, z1.data(), trimmed(z1.data(), z1.size()));
    add_at(out, 2 * m, z2.data(), z2.size());
    return out;
}

int compare(const int64_t *a, size_t na, const int64_t *b, size_t nb) {
    if(na != nb) return na < nb ? -1 : 1;
    for(size_t i = na; i-- > 0;) {
        if(a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return 0;
}

}   // namespace

extern "C" {

size_t sn_big_add(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out) {
    const size_t longest = std::max(na, nb);
    int64_t carry = 0;
    for(size_t i = 0; i < longest; i++) {
        int64_t sum = carry;
        if(i < na) sum += a[i];
        if(i < nb) sum += b[i];
        if(sum >= (int64_t) BASE) { sum -= (int64_t) BASE; carry = 1; } else carry = 0;
        out[i] = sum;
    }
    out[longest] = carry;
    return trimmed(out, longest + 1);
}

size_t sn_big_subtract(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out) {
    int64_t borrow = 0;
    for(size_t i = 0; i < na; i++) {
        int64_t difference = a[i] - borrow;
        if(i < nb) difference -= b[i];
        if(difference < 0) { difference += (int64_t) BASE; borrow = 1; } else borrow = 0;
        out[i] = difference;
    }
    return trimmed(out, na);
}

size_t sn_big_multiply(const int64_t *a, size_t na, const int64_t *b, size_t nb, int64_t *out) {
    limbs product = multiply(a, na, b, nb);
    memcpy(out, product.data(), product.size() * sizeof(int64_t));
    return trimmed(out, product.size());
}

void sn_big_divide(const int64_t *a, size_t na, const int64_t *b, size_t nb,
                   int64_t *quotient, size_t *quotient_limbs, int64_t *remainder, size_t *remainder_limbs) {
    // (the caller has trimmed both and the divisor is not zero)
    if(compare(a, na, b, nb) < 0) {
        quotient[0] = 0;
        *quotient_limbs = 1;
        memcpy(remainder, a, na * sizeof(int64_t));
        *remainder_limbs = na;
        return;
    }
    if(nb == 1) {
        const uint64_t divisor = (uint64_t) b[0];
        uint64_t rest = 0;
        for(size_t i = na; i-- > 0;) {
            const uint64_t current = rest * BASE + (uint64_t) a[i];
            quotient[i] = (int64_t) (current / divisor);
            rest = current % divisor;
        }
        *quotient_limbs = trimmed(quotient, na);
        remainder[0] = (int64_t) rest;
        *remainder_limbs = 1;
        return;
    }

    // Knuth D: scale so that the divisor's top limb is at least BASE / 2
    const uint64_t scale = BASE / ((uint64_t) b[nb - 1] + 1);
    limbs u(na + 1, 0), v(nb, 0);
    uint64_t carry = 0;
    for(size_t i = 0; i < na; i++) {
        const uint64_t current = (uint64_t) a[i] * scale + carry;
        carry = current / BASE;
        u[i] = (int64_t) (current - carry * BASE);
    }
    u[na] = (int64_t) carry;
    carry = 0;
    for(size_t i = 0; i < nb; i++) {
        const uint64_t current = (uint64_t) b[i] * scale + carry;
        carry = current / BASE;
        v[i] = (int64_t) (current - carry * BASE);
    }

    const uint64_t top = (uint64_t) v[nb - 1], second = (uint64_t) v[nb - 2];
    for(size_t j = na - nb + 1; j-- > 0;) {
        const uint64_t number = (uint64_t) u[j + nb] * BASE + (uint64_t) u[j + nb - 1];
        uint64_t guess = number / top;
        uint64_t rest = number % top;
        while(guess >= BASE || guess * second > rest * BASE + (uint64_t) u[j + nb - 2]) {
            guess--;
            rest += top;
            if(rest >= BASE) break;
        }
        // u[j .. j + nb] -= guess * v
        // (each product is worked out on its own and split at BASE; only the borrow is carried from limb to
        //  limb - 0, 1 or 2 of them - which keeps the chain between two steps short)
        int64_t borrow = 0;
        int64_t multiplied = 0;                 // the upper half of the product before
        int64_t *row = u.data() + j;
        for(size_t i = 0; i < nb; i++) {
            const uint64_t product = guess * (uint64_t) v[i];
            const uint64_t upper = product / BASE;
            const int64_t lower = (int64_t) (product - upper * BASE);
            const int64_t d = row[i] - lower - multiplied - borrow;
            borrow = (int64_t) (d < 0) + (int64_t) (d < -(int64_t) BASE);
            row[i] = d + borrow * (int64_t) BASE;
            multiplied = (int64_t) upper;
        }
        int64_t difference = u[j + nb] - multiplied - borrow;
        if(difference < 0) { difference += (int64_t) BASE; borrow = 1; } else borrow = 0;
        u[j + nb] = difference;
        if(borrow != 0) {
            // the guess was one too big: add the divisor back
            guess--;
            int64_t add = 0;
            for(size_t i = 0; i < nb; i++) {
                int64_t sum = u[i + j] + v[i] + add;
                if(sum >= (int64_t) BASE) { sum -= (int64_t) BASE; add = 1; } else add = 0;
                u[i + j] = sum;
            }
            u[j + nb] = (u[j + nb] + add) % (int64_t) BASE;
        }
        quotient[j] = (int64_t) guess;
    }
    for(size_t i = na - nb + 1; i < na; i++) quotient[i] = 0;
    *quotient_limbs = trimmed(quotient, na - nb + 1);

    // the remainder is what is left in u, scaled down
    uint64_t rest = 0;
    for(size_t i = nb; i-- > 0;) {
        const uint64_t current = rest * BASE + (uint64_t) u[i];
        remainder[i] = (int64_t) (current / scale);
        rest = current % scale;
    }
    *remainder_limbs = trimmed(remainder, nb);
}

}
