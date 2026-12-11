# hone_test_native v1.0.0

A test package for hone (never for real use).

Needs hone_test_dep 1.0.0 (a real call: dep_text()) and has C++ of its own through the SNI:
greeting() and add() in native/cpp/hone_test_native.cpp, built by `sharpc` from the `native` block
(sources, -O2, -std=c++17). native_report() prints all three.
