#include "hone_test_native_sni.h"

// Sharp: def greeting(name: string) : string
sni_ref hone_test_native_greeting(sni_env* env, sni_ref name) {
    return env->new_text("hello from C++, " + env->text(name));
}

// Sharp: def add(a: _int32, b: _int32) : _int32
int32_t hone_test_native_add(sni_env* env, int32_t a, int32_t b) {
    return a + b;
}
