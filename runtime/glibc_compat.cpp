// GLIBC BASELINE, the part that header runtime/glibc_compat.h cannot do: the release links libstdc++
// STATICALLY (build-scripts/steps/package.py), and the libstdc++.a of a build machine with a newer glibc
// (Ubuntu 24.04: glibc 2.39) holds code that calls functions only newer glibc versions have:
//
//   arc4random                  (std::random_device; glibc 2.36)
//   __isoc23_strtoul            (the C23 name of strtoul; glibc 2.38)
//
// Defined here, the program has its own, and the linker binds libstdc++'s calls to these: no
// GLIBC_2.36 / GLIBC_2.38 symbol is left to ask for. Both are small and give the same answers
// (arc4random: the kernel's random numbers through getrandom, as glibc's own does).
// Not used by the VM's own code. Check:  bash build-scripts/tests/glibc_baseline.sh <file>
#if defined(__linux__) && !defined(__ANDROID__)
#include <features.h>
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 36))
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/random.h>

extern "C" {

uint32_t arc4random(void) {
    uint32_t value = 0;
    char *bytes = (char *) &value;
    size_t have = 0;
    while (have < sizeof(value)) {
        ssize_t got = getrandom(bytes + have, sizeof(value) - have, 0);
        if (got > 0) have += (size_t) got;
        else if (got < 0 && errno != EINTR) break;
    }
    return value;
}

#if __GLIBC_MINOR__ >= 38
unsigned long __isoc23_strtoul(const char *text, char **end, int base) {
    return strtoul(text, end, base);        // (the old strtoul: runtime/glibc_compat.h)
}
#endif

}
#endif
#endif
