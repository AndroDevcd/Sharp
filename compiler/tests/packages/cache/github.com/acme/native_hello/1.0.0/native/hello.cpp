#include "nhello_sni.h"
#include "header_check.h"
#include <cstring>

#define STRINGIFIED_(x) #x
#define STRINGIFIED(x) STRINGIFIED_(x)

#ifndef WINNER
#define WINNER 0
#endif

// What the build gave this C++: every flag of every block that fits, in the order they were added.
// (Plain C strings: a std::string would pull in the C++ runtime's number printing, which a MinGW
// that links against the older C library cannot link with -static.)
sni_ref nhello_describe(sni_env* env) {
    char s[256];
    strcpy(s, "sys=");
#ifdef SYS_WINDOWS
    strcat(s, "windows");
#endif
#ifdef SYS_LINUX
    strcat(s, "linux");
#endif
#ifdef SYS_MAC
    strcat(s, "mac");
#endif
    strcat(s, " cpu=");
#ifdef CPU_X86
    strcat(s, "x86");
#endif
#ifdef CPU_ARM
    strcat(s, "arm");
#endif
    strcat(s, " linux_arm=");
#ifdef LINUX_ARM
    strcat(s, "1");
#else
    strcat(s, "0");
#endif
    strcat(s, " project=");
#ifdef FROM_PROJECT
    strcat(s, "1");
#else
    strcat(s, "0");
#endif
    strcat(s, " package=");
#ifdef FROM_PACKAGE
    strcat(s, "1");
#else
    strcat(s, "0");
#endif
    strcat(s, " winner=" STRINGIFIED(WINNER) " header=" STRINGIFIED(HEADER_CHECK));
    return env->api->new_text(env, s, (int64_t) strlen(s));
}
