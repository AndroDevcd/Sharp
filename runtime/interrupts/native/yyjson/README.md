# yyjson inside the Sharp VM

JSON is read by yyjson (<https://github.com/ibireme/yyjson>), compiled into the VM; the values of
the document (`std.data#json_value`) are then made by the VM itself, straight from what it read.

- **Version 0.13.0**, from the release file `0.13.0.tar.gz`
  (sha256 `34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae`).
- `yyjson.c` and `yyjson.h` are its two source files, unchanged. `LICENSE`: MIT.

What the VM does with it is `../json_yyjson.h` / `../json_yyjson.cpp`; the door from Sharp is
`runtime/interrupts/native_library.cpp` (function 42). The build compiles `yyjson.c` as C
(`build-scripts/steps/vm.py`).

Writing JSON does not go through yyjson: the values are objects of the program, and the VM walks
them itself (`native_library.cpp`, function 41) - a copy into yyjson's own document first would
only cost time.

**A newer version:** copy its `src/yyjson.c` and `src/yyjson.h` over these and run
`python3 test.py suite O native_library suite.library.data`.
