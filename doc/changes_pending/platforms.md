# Pending changes: platforms (area "install" / "tools")

Lines for doc/CHANGELIST.md, "Current development" (not added there by this work):

```
        * Releases are now built for platforms, one zip each, all with the same version: `sharp-<version>-windows-x64.zip`, `-linux-x64.zip`, `-linux-arm64.zip`, `-linux-arm32.zip` (ARMv7 and newer, hard float: a Raspberry Pi 2 and up); `linux-x86` can follow. A zip holds only its platform's VM, debugger and GUI library plus the shared compiler, library and examples, and a `platform:` line in VERSION.txt. The ARM zips have no GUI library yet (`gui library: not included`). Linux programs need glibc 2.35 or newer. Windows 32-bit and ARMv6 (Pi Zero and 1) are not built: build from the repository
        * `platform_info.platform_id()`, `processor()`, `bits()`, `machine()` and `vm_matches_machine()` (std.system): the VM says what it was compiled for ("windows-x64", "linux-x64", "linux-arm64", "linux-arm32", "linux-x86") and what the machine really is (no process started: uname(2), IsWow64Process2); new VM interrupts 0x7f and 0x80
        * `hone sharp` picks the zip of the platform of the running VM (not `uname -m`), downloads only that one, lists only releases that have a build for it, says `Sharp <v> has no build for <platform> (it has: ...)`, shows `this machine: arm64 (kernel), Sharp VM: linux-arm32` (and a note when the VM is smaller than the machine) in `hone sharp list`, and takes `--platform <id>` to install another platform's zip. versions.json is format 2 (`downloads` per platform)
        * `unix-install.sh` warns when its zip is for another platform than the machine
```

For the integrator

- VM: runtime/interrupts/process.cpp (`op_platform_id`, `op_machine_id`), vm_interrupt_flag.h, interrupt_table.cpp, interrupt_internal.h; library: stdlib/platform/kernel/start/build.sharp, stdlib/std/system/platform_info.sharp. The VM has to be rebuilt and a snapshot taken before hone in a snapshot sees them (until then hone falls back to uname).
- Build scripts: steps/places.py (platform lists, cross triples, output places), steps/platforms.py (new: cross builds `build.py arm-vms`, program header checks), steps/package.py (`pack_release` one zip per platform; skips and says what is missing; glibc baseline check on every Linux program), release.py (11 steps; the pin is no longer moved by a release), chain.py (`zip_of(kind, version, platform)`, `linux_release_zip`), install_from_source.py and development.install_release take the linux-x64 / windows-x64 zip.
- Tests: tools/site/tests (manifest), hone/tests/sharp_tests.sharp, tests/suite/library/system/process.sharp (platform group), build-scripts/tests/install_layout.py (per-platform zip, platform warning).
- Docs: doc/HONE.md, doc/ideas/hone_sharp_versions.md, doc/RELEASE_CHECKLIST.md (and START-HERE.txt in the zips).
- Not verified: a real ARM machine, a real release run, a real download. Windows 32-bit machine().
