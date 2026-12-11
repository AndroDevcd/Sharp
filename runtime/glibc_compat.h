// GLIBC BASELINE: the Linux programs built from this folder run on glibc 2.35 (Ubuntu 22.04) and newer,
// also when they are built on a newer system (Ubuntu 24.04 has glibc 2.39).
//
// This header is force-included in every Linux compile (build-scripts/steps/vm.py: -include; the GUI
// library's compile too). It changes no code and no behaviour, only which symbol VERSION the linker
// binds a call to. Two things in glibc 2.38 and newer would otherwise need a glibc newer than 2.35:
//
//   strtol, strtoll, strtoul (strtoull), sscanf, scanf, fscanf   glibc 2.38's <stdlib.h> and <stdio.h>
//        redirect them to __isoc23_strtol ... (symbol version GLIBC_2.38) when __GLIBC_USE (C2X_STRTOL)
//        is 1, which g++'s _GNU_SOURCE turns on. The C23 versions only differ for the "0b101" binary
//        prefix (and %i / %b in scanf).
//        Setting the macro to 0 BEFORE <stdlib.h> is read keeps the old names (GLIBC_2.2.5 ...).
//   fmod, fmodf                           libm got a new fmod in 2.38 (GLIBC_2.38). The old one stays in the
//        library as a compatibility symbol: bound with .symver, same result (fmod is exact).
//
// The version of the old fmod is a different one on each CPU (see FMOD_OLD below).
//
// HOW TO CHECK a binary:   bash build-scripts/tests/glibc_baseline.sh <vm> [<sdb> <sharpgui.so> ...]
//   (it is  objdump -T <file> | grep -o 'GLIBC_[0-9.]*'  and the highest one must be 2.35 or less)
// A newer glibc function used by new code shows up there: bind it the same way here, or avoid it.
#pragma once
#if defined(__linux__) && !defined(__ANDROID__)
#include <features.h>
#if defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 38))

#undef __GLIBC_USE_C2X_STRTOL
#define __GLIBC_USE_C2X_STRTOL 0

#if defined(__x86_64__)
#define FMOD_OLD "GLIBC_2.2.5"
#elif defined(__aarch64__)
#define FMOD_OLD "GLIBC_2.17"
#elif defined(__arm__)
#define FMOD_OLD "GLIBC_2.4"
#endif
#ifdef FMOD_OLD
__asm__(".symver fmod,fmod@" FMOD_OLD);
__asm__(".symver fmodf,fmodf@" FMOD_OLD);       // (the same version number for the float one)
#endif

#endif
#endif
