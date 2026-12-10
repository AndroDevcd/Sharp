//
// RANDOM BYTES NOBODY CAN GUESS: the operating system's own generator
//
//   Windows   BCryptGenRandom (bcrypt.dll, looked up when first needed: nothing to link)
//   Linux     getrandom, and /dev/urandom where the system has no getrandom
//
// std.crypto#secure_random and std.util#uuid take their bytes from here.
//
#include "sharp_native.h"

#ifdef _WIN32
#include <windows.h>

namespace {
typedef LONG (WINAPI *generator_function)(void *algorithm, unsigned char *into, ULONG count, ULONG flags);

generator_function find_generator() {
    static generator_function found = [] () -> generator_function {
        HMODULE library = LoadLibraryA("bcrypt.dll");
        if(library == nullptr) return nullptr;
        return (generator_function) (void*) GetProcAddress(library, "BCryptGenRandom");
    }();
    return found;
}
}

extern "C" bool sn_random_bytes(uint8_t *into, size_t count) {
    generator_function generate = find_generator();
    if(generate == nullptr) return false;
    // (the call takes 32 bits of count: a longer request is made in pieces)
    while(count > 0) {
        const ULONG piece = count > 0x40000000 ? 0x40000000 : (ULONG) count;
        // 2: BCRYPT_USE_SYSTEM_PREFERRED_RNG
        if(generate(nullptr, into, piece, 2) != 0) return false;
        into += piece;
        count -= piece;
    }
    return true;
}

#else
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

extern "C" bool sn_random_bytes(uint8_t *into, size_t count) {
    size_t have = 0;
#if defined(__linux__) && defined(SYS_getrandom)
    while(have < count) {
        // (at most 256 bytes at a time are handed out without ever waiting)
        const size_t want = count - have > 256 ? 256 : count - have;
        const long got = syscall(SYS_getrandom, into + have, want, 0);
        if(got < 0) {
            if(errno == EINTR) continue;
            break;                      // no getrandom here: the device below
        }
        have += (size_t) got;
    }
    if(have == count) return true;
#endif
    const int device = open("/dev/urandom", O_RDONLY);
    if(device < 0) return false;
    while(have < count) {
        const ssize_t got = read(device, into + have, count - have);
        if(got < 0 && errno == EINTR) continue;
        if(got <= 0) { close(device); return false; }
        have += (size_t) got;
    }
    close(device);
    return true;
}
#endif
