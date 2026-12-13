# What is left before the next release

Brought up to date 2026-12-12. The last published release is 0.7.2. Anything after it is under "Current development" in
`doc/CHANGELIST.md`. Tick a line off by deleting it.

## How a release is made now: the tag (since 0.7.5)

1. On `develop`: `python build-scripts/release.py set-version <version>` (the sources), rename "Current development" in
   `doc/CHANGELIST.md` to `##### Version <version> (<date>)` with the version lines at its end and a new, empty "Current
   development" above it; `python build-scripts/release.py check <version>` says when something is missing. Commit, push.
2. Pull request `develop` -> `master`, merge (the short tests ran on the push, `.github/workflows/tests.yml`).
3. `git tag v<version> <the merge commit> && git push origin v<version>`. `.github/workflows/release.yml` then builds the Linux half
   (Ubuntu 24.04: the short tests, the three compilers, GUI library, sdb, the ARM VMs), the Windows half (MSYS2's MinGW, SDL2 2.32.10,
   the plugin with Gradle), packs the archives, then UNPACKS EACH ARCHIVE ON A MACHINE OF ITS PLATFORM and runs its installer into
   a folder, which compiles and runs examples/hello.sharp (Windows, Ubuntu, GitHub's ARM runner; linux-arm32 under qemu-arm,
   linux-x86 natively as a 32-bit program), and only then makes a DRAFT release "Sharp <version>" whose text is the change list's
   section and a table of sizes and SHA-256 (`release.py notes`). About 45 minutes. It refuses a tag that is not on master, a change list
   without the section, sources that say another version, and a tag whose release is PUBLISHED already. A deleted draft and a
   re-pushed tag start it over.
4. Read the draft, then **Publish** it. That click runs `.github/workflows/site.yml`: the archives of every published release are
   downloaded, the site is built from master and pushed to `gh-pages`; `versions.json` (what `hone sharp` reads) lists the new
   version from then on - never before the click. `workflow_dispatch` rebuilds the site by hand.
5. `python build-scripts\build.py snapshot <version + 1>` on Windows when the pin should move (it does not have to).

The steps below are the release made on this PC (`release.py <version>`), which still works and which the workflow follows.

## Done since this list was first written (kept for one release, so it is clear what was decided)

- Licence: Apache License 2.0. `LICENSE` at the top and `doc/THIRD_PARTY_LICENSES.txt` (the licences of
  everything built in: a NEW library goes in there with its licence text); every release zip and every
  snapshot carries the two.
- The old compression code (SCZ, under the LGPL) is out of the VM; `legacy/README.md` says what the
  archive still holds.
- The layout: `runtime/`, `debugger/`, `compiler/`, `stdlib/` at the top; `lib/` is gone.
- 0.5.13 and 0.5.14 went out: the Windows builds, the release run, the zip on GitHub Releases
  (`v0.5.14`), `runtime-3.0.0_r8` merged into `master`. Work happens on `develop` since.
- The site was rebuilt from `master` (its "source" links), with the logo, dark mode and phone width.
- `tests/suite/known_bugs/README.md` was checked on 2026-11-25; fixed bugs left it.
- `GETTING_STARTED.md` has `-watch`, `with ... as`, `apply` and the division rule.
- A fresh checkout gets its first compiler by itself: `build.py` builds it up from the pinned release's zip, downloading it.

## To do with Claude

**The release itself**

0. `doc/CHANGELIST.md`: rename "Current development" to the version being released, with its version lines, and
   put a new, empty "Current development" above it. `release.py` stops without it; nothing is published before it.
1. The full tests (`python test.py full`, on Windows: the Linux half runs inside WSL, then the Windows
   half - the suite on the Windows VM, sdb, the plugin's tests). ARM under qemu.
2. A release run (`python build-scripts\release.py install`), on Windows.
3. Merge `develop` into `master`; rebuild the site from `master` (the library pages, the guides).
4. Commit and push - with `build-scripts/seed.txt`, which the release run moved to the release.
4a. `tests/compatibility/<version>/`: a folder for the release - the newest folder's programs as
   they are now, plus programs for what the release added (tests/compatibility/README.md).

**Clean-up left**

5. `-watch` has no automated test yet (it was tried by hand).
6. The library: `hash_map`, `hash_table` and `dictionary` side by side; `atomic.sharp`; the C++ random
   generator, to be replaced by the Sharp one.
7. The VM: what is left of the old profiler (`SHARP_PROF_`, in four files).
8. The name lookup in `stdlib/std/net/udp.sharp` has no thread guard yet; the picture cache has no size limit.
9. `tests/suite/known_bugs/README.md`: its status is from 2026-11-25 (Sharp 0.5.13); check the two open bugs again.

**Before it goes out**

10. Audit the examples and benchmarks for divisions of two whole numbers that relied on a fraction.
11. A bug sweep on what the site advertises: injection, testing, GUI, C calls.
12. Decide on the warning gap: a parameter that hides a field is not flagged, a local is (W1036).
13. Look into `nano_time()`: it once gave a negative difference in WSL.
14. The benchmark table in the README and `doc/benchmarks.html` is from 2026-11-23 (VM 4.0.9); the VM
    is faster in places since. Measure again (`bash benchmark/game/run.sh`).

## Only Braxton can do

1. Publish on GitHub Releases. A release is FOUR ARCHIVES, one per platform (a .zip for Windows, a .tar.gz for the Linux ones), which `release.py` makes in `releases/<version>/` (every release has a folder of its own):
   `sharp-<version>-windows-x64.zip`, `-linux-x64.tar.gz`, `-linux-arm64.tar.gz`, `-linux-arm32.tar.gz` (and, optional, `-linux-x86.tar.gz`). Build all
   four (release.py builds the ARM ones by cross compilers and the linux-x86 one with `g++ -m32`: see "What WSL needs" below; a
   platform it could not build is SKIPPED, loudly, and its last lines say `INCOMPLETE ... NO ZIP FOR ...`; linux-x86 is never
   required). Tag it `v<version>`, attach all the zips (these file names are the asset names), and do NOT tick "pre-release": the
   site's download button follows the newest full release by itself. An ARM zip carries its GUI library when SDL2 for that CPU was
   installed on the build machine (multiarch, below), else VERSION.txt says `gui library: not included`; linux-x86 never has one
   (it is the interpreter alone, no machine-code compiler).
1b. After packing, run `python3 tools/site/versions_json.py` to preview the manifest `hone sharp` reads (format 2: the new version must be
   first, with a `downloads` entry for each of the four platforms and the right size and sha256 each). The site build publishes it as
   `versions.json` with the rest. Upload the four archives `releases/<version>/sharp-<version>-<platform>.zip|.tar.gz` to the GitHub release `v<version>` BEFORE
   publishing the site, because `versions.json` points at them. When old zips are removed from `releases/`, first copy their entry into
   `tools/site/released_versions.json` (`{version, released, vm, notes, downloads: {<platform>: {size, sha256}}}`).
1a. Snapshots (`snapshots/`) are not published: back up the zip that `build-scripts/seed.txt` names
   somewhere else, since the sources can only be rebuilt from it until the next release.
2. Play-test Sharpcraft and Abyss by hand.
3. Decide whether Escape always lets a kept mouse go, in the library itself.
4. Test on a real Raspberry Pi: the installer, the GUI, sdb.
5. Mac: needs someone with a Mac to run the build.

## Parked on purpose

- Tests on every push (CI). - VS Code support. - `list<decimal>` (generics over plain numbers). - A package manager.
- Ahead-of-time compiling: the JIT is fast enough.
- The shorter `for`.

## What WSL needs for the five platforms (Ubuntu 24.04)

```
sudo apt install g++ rsync python3 libsdl2-dev qemu-user
sudo apt install g++-aarch64-linux-gnu g++-arm-linux-gnueabihf        # linux-arm64, linux-arm32
sudo apt install gcc-13-multilib g++-13-multilib libc6-dev-i386 lib32gcc-13-dev lib32stdc++-13-dev   # linux-x86 (g++ -m32)
```

- **Do not install `g++-multilib` or `gcc-multilib`** (the metapackages): they conflict with the ARM cross compilers and apt REMOVES
  the cross compilers to make room. Install the versioned 32-bit pieces above instead. If the cross compilers were removed anyway:
  reinstall them (`sudo apt install g++-aarch64-linux-gnu g++-arm-linux-gnueabihf`) and mark the 32-bit pieces as chosen by hand,
  so a later `apt autoremove` keeps them: `sudo apt-mark manual gcc-13-multilib g++-13-multilib libc6-dev-i386 lib32gcc-13-dev lib32stdc++-13-dev`.
- **SDL2 for the ARM GUI libraries** comes through multiarch (the ARM libraries and headers beside the x86-64 ones):
  1. `sudo dpkg --add-architecture arm64 armhf`
  2. Put `Architectures: amd64` in every stanza of the Ubuntu sources that exist already (`/etc/apt/sources.list.d/ubuntu.sources`:
     the main archive and the security one), so that apt does not ask them for ARM packages.
  3. Add a source for the ARM packages, which Ubuntu keeps on ports.ubuntu.com (a file `/etc/apt/sources.list.d/arm-ports.sources`):
     ```
     Types: deb
     URIs: http://ports.ubuntu.com/ubuntu-ports
     Suites: noble noble-updates noble-security
     Components: main universe
     Architectures: arm64 armhf
     Signed-By: /usr/share/keyrings/ubuntu-archive-keyring.gpg
     ```
  4. `sudo apt update && sudo apt install libsdl2-dev:arm64 libsdl2-dev:armhf`
  The build then finds `/usr/include/<triple>/SDL2` and `/usr/lib/<triple>/libSDL2.so` by itself (`steps/gui_library.py`,
  `build_for_cross`); nothing of SDL2 is shipped, the Pi's own `libSDL2-2.0.so.0` is used. For i386 there is no SDL2: linux-x86 has no GUI library.
- `g++ -m32` on Ubuntu without `g++-multilib` does not search the kernel headers in `/usr/include/x86_64-linux-gnu` (`asm/errno.h`
  missing): the build scripts add `-isystem /usr/include/x86_64-linux-gnu` themselves (`places.X86_COMPILER`).

