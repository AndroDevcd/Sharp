# Pending changes: Sharp is installed side by side (area "install")

Lines for doc/CHANGELIST.md, "Current development", under "Tools":

```
        * Every version of Sharp now lives in its own folder, side by side: `%LOCALAPPDATA%\Sharp\versions\<version>` (Linux: `~/.sharp/versions/<version>`), a text file `current` names the one in use, and `bin` holds small starters (`sharp`, `sharpc`, `hone`, `sdb`) that never change and run that version. An install adds a version, makes it the one in use, and never replaces another (the same version again is replaced; on Windows it stops, changing nothing, when a program of that version is running). Development builds (`build.py install`, the Raspberry Pi installer) are `<version>-dev` folders beside the releases
        * `sharp` on Windows is now a tiny native starter (6 KB, no C library): it reads `current` and starts that version's `sharp.exe` with the same arguments, input, output and exit code, for about 2 ms a run on Linux (a script) and 10 ms on Windows (starting the second process); `SHARP_VERSION=<version>` chooses another version for one run (also for `sharpc` and `hone`), `SHARP_INSTALL_ROOT=<folder>` another install folder. The starters say `no Sharp version is selected: run hone sharp use <version>` when `current` is missing and `version <v> is not installed` when it names a folder that is not there
        * The installers move an old flat install (sharp, compiler and lib directly in the install folder) to `versions\<its version>` before they install, and delete nothing. They take `/root <folder>` (Windows, with `/quiet`) and `--root <folder>` (Linux): another install folder, the PATH is then left alone. The uninstallers remove `bin`, `versions` and `current` and keep the `packages` folder and `github.token`
        * `build.py install library` changes the library of the version in use only when it is a development build; the starters tell the programs they start `SHARP_ROOT`, and the `hone` starter also `HONE_HOME` (the folder of the version in use)
```

Not part of the changelist: the test is `python build-scripts\tests\install_layout.py` (Windows) and `python3 build-scripts/tests/install_layout.py`
(WSL / Linux); `--timing` measures the starter. The layout, the starters and where this differs from doc/ideas/hone_sharp_versions.md
are described in build-scripts/README.md ("How Sharp is installed") and at the end of the layout section of the idea document.

For the integrator: the CLion plugin's toolchain finder (tools/clion-plugin/.../SharpToolchain.kt) still expects the flat layout
(`<root>/bin/sharp(.exe)`, `<root>/compiler`, `<root>/lib`); with this layout it must read `<root>/current` and look in
`<root>/versions/<current>/` (not changed here). `hone`'s text in doc/changes_pending/hone.md (b) 3-4 is replaced by this layout:
the starters pass `SHARP_ROOT` and `HONE_HOME=<root>\versions\<current>`.
