## glibc baseline (Linux VMs)

Changelist line:
- The Linux VMs (x86-64, ARM 64 and ARM 32 bit: `sharp`, `sdb`, `sharpgui.so`) run on systems with glibc 2.35 or newer: Ubuntu 22.04, Raspberry Pi OS Bookworm and everything newer. They were built on Ubuntu 24.04 (glibc 2.39) and needed 2.38 before. The build includes `runtime/glibc_compat.h` in every Linux compile; no code and no speed changed.

Release checklist:
- After the Linux VMs are built (and before packing): `bash build-scripts/tests/glibc_baseline.sh <sharp> <sdb> <sharpgui.so>` for every CPU. It fails when a file needs a glibc symbol version newer than 2.35 (`BASELINE=2.34 ...` changes the limit). By hand: `objdump -T <file> | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1`.
- A new failure after a library or VM change: a glibc function that exists only in a newer glibc, or a newer version of a symbol. Bind it to the old version in `runtime/glibc_compat.h` or avoid it.
