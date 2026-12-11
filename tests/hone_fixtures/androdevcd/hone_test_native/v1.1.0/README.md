# hone_test_native v1.1.0

A test package for hone (never for real use).

Needs hone_test_dep 1.1.0 and has C++ of its own (SNI, as in 1.0.0). New: a SHIPPED ready-made library,
hone_shipped (hone_shipped_add(a, b) = a + b + 100), as binaries in native/windows and native/linux (x64),
listed in `native.libraries` and called with `extern "hone_shipped"`.

Rebuild the binaries from native/shipped/hone_shipped.c, one command per system, run in this folder:
  windows (MinGW-w64):  gcc -O2 -shared -static -o native/windows/hone_shipped.dll native/shipped/hone_shipped.c
  linux:                gcc -O2 -shared -fPIC -o native/linux/libhone_shipped.so native/shipped/hone_shipped.c
