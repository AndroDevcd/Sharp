# What is left before the next release

Brought up to date 2026-12-01. The last release is 0.5.14 (VM 4.0.14r19, 2026-11-25); the sources
on `develop` say 0.5.44 (VM 4.0.19r19). Everything since is under "Current development" in
`doc/CHANGELIST.md`. Tick a line off by deleting it.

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

1. Publish on GitHub Releases, with the zip that `release.py` makes in `releases/`. Tag it
   `v<version>`, attach the zip, and do NOT tick "pre-release": the site's download button follows
   the newest full release by itself.
1b. After packing, run `python3 tools/site/versions_json.py` to preview the manifest `hone sharp` reads (the new version must be
   first, with the right size and sha256). The site build publishes it as `versions.json` with the rest. Upload
   `releases/sharp-<version>.zip` to the GitHub release `v<version>` BEFORE publishing the site, because `versions.json` points at
   it. When an old zip is removed from `releases/`, first copy its entry into `tools/site/released_versions.json`.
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
