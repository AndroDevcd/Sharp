/*
 * How PCRE2 is built inside the Sharp VM (written for Sharp; the rest of this folder is PCRE2's own,
 * unchanged - runtime/interrupts/native/pcre2/README.md).
 *
 * One library of 8-bit characters, with the Unicode tables, and with its machine-code compiler on
 * the processors the VM has one for itself. Everything else is as config.h.generic has it.
 */
#ifndef SHARP_PCRE2_CONFIG_H
#define SHARP_PCRE2_CONFIG_H

#define SUPPORT_PCRE2_8 1
#define SUPPORT_UNICODE 1

#if defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || (defined(__arm__) && defined(__ARM_PCS_VFP))
#define SUPPORT_JIT 1
#endif

#define HAVE_ASSERT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H 1
#define HAVE_MEMMOVE 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRERROR 1

/* a line ends with a line feed, on every system (the generic default would be this too; said here so it stays) */
#define NEWLINE_DEFAULT 2

#include "config.h.generic"

#endif
