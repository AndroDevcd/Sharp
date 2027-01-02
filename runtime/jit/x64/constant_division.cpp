//
// A DIVISOR THAT IS KNOWN needs no division (the processor's takes 20 to 40 times as long as an addition).
// The remainder has the sign of the number divided and does not depend on the divisor's sign (-7 % 2 and -7 % -2
// are both -1), so the divisor is taken without its sign: d.
//
//      d a power of two        the remainder is the low bits; for a negative number d - 1 is added
//                              first, so that the cut is toward zero:
//                                  r = n - ((n + ((n >> 63) & (d - 1))) & -d)
//
//      any other d             the quotient by multiplying with a "magic" number M - about 2^(64+s) / d -
//                              and keeping the high half of the product (Granlund & Montgomery;
//                              Hacker's Delight 10-1, what every C compiler writes for n / 7):
//                                  q = high64(M * n) (+ n when M does not fit a signed number)
//                                  q = (q >> s) + (1 when q is negative)
//                                  r = n - q * d
//

#include "constant_division.h"

using namespace asmjit;
using namespace asmjit::x86;

namespace x64jit {

/** rdx = rax / d and rcx = rax (the number divided), for 2 < d < 2^31 that is no power of two */
static void quotient_by_magic(x86::Assembler &a, uint64_t d) {
    // the magic number and its shift (Hacker's Delight, figure 10-1, for 64 bits)
    const uint64_t two63 = (uint64_t)1 << 63;
    uint64_t anc = two63 - 1 - two63 % d;
    uint64_t q1 = two63 / anc, r1 = two63 - q1 * anc;
    uint64_t q2 = two63 / d, r2 = two63 - q2 * d;
    uint64_t delta;
    int p = 63;
    do {
        p++;
        q1 = 2 * q1; r1 = 2 * r1;
        if(r1 >= anc) { q1++; r1 -= anc; }
        q2 = 2 * q2; r2 = 2 * r2;
        if(r2 >= d) { q2++; r2 -= d; }
        delta = d - r2;
    } while(q1 < delta || (q1 == delta && r1 == 0));
    int64_t magic = (int64_t)(q2 + 1);
    int shift = p - 64;

    a.mov(rcx, rax);                        // n
    a.mov(rdx, magic);
    a.imul(rdx);                            // rdx = high64(n * M)
    if(magic < 0) a.add(rdx, rcx);
    if(shift > 0) a.sar(rdx, shift);
    a.mov(rax, rdx);
    a.shr(rax, 63);
    a.add(rdx, rax);                        // q
}

/** rdx = rax % divisor, by the processor's division: always right, for the divisors the ways above do not take */
static void remainder_by_division(x86::Assembler &a, int64_t divisor) {
    a.mov(rcx, divisor);
    a.cqo();
    a.idiv(rcx);
}

bool constant_remainder(x86::Assembler &a, int64_t divisor) {
    if(divisor == 0) return false;
    if(divisor == -1 || divisor == 1) { a.xor_(edx, edx); return true; }
    if(divisor == INT64_MIN) {              // (no instruction can hold it - the number is 32 bits)
        remainder_by_division(a, divisor);
        return true;
    }
    uint64_t d = divisor < 0 ? (uint64_t)0 - (uint64_t)divisor : (uint64_t)divisor;

    if((d & (d - 1)) == 0 && d <= 0x40000000) {
        a.mov(rdx, rax);
        a.sar(rdx, 63);
        a.and_(rdx, Imm((int64_t)(d - 1)));
        a.add(rdx, rax);
        a.and_(rdx, Imm(-(int64_t)d));
        a.neg(rdx);
        a.add(rdx, rax);
        return true;
    }
    if(d > 0x7fffffff) {                    // (d is multiplied back as a 32-bit number below)
        remainder_by_division(a, divisor);
        return true;
    }

    quotient_by_magic(a, d);
    a.imul(rdx, rdx, Imm((int64_t)d));
    a.mov(rax, rcx);
    a.sub(rax, rdx);
    a.mov(rdx, rax);                        // n - q * d
    return true;
}

/**
 * A division by -d is the division by d with the other sign.
 *
 *      d a power of two        a shift rounds down, so a negative number first gets d - 1 added:
 *                                  q = (n + ((n >> 63) & (d - 1))) >> log2(d)
 *      any other d             the multiplication above
 */
bool constant_quotient(x86::Assembler &a, int64_t divisor) {
    if(divisor == 0 || divisor == -1 || divisor == INT64_MIN) return false;
    if(divisor == 1) return true;
    uint64_t d = divisor < 0 ? (uint64_t)0 - (uint64_t)divisor : (uint64_t)divisor;
    if(d > 0x7fffffff) return false;

    if((d & (d - 1)) == 0) {
        int places = 0;
        while(((uint64_t)1 << places) < d) places++;
        a.mov(rdx, rax);
        a.sar(rdx, 63);
        a.and_(rdx, Imm((int64_t)(d - 1)));
        a.add(rax, rdx);
        a.sar(rax, places);
    } else {
        quotient_by_magic(a, d);
        a.mov(rax, rdx);
    }
    if(divisor < 0) a.neg(rax);
    return true;
}

} // namespace x64jit
