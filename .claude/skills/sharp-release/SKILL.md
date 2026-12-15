---
name: sharp-release
description: Build, version-bump, package and install the latest Sharp (VM, compiler, standard library) so the user's machine runs what is in the repository, or prepare a published release (the tag on GitHub). Use when the user asks to "release", "build and install", "package it", "ship the latest", "update my install", "get me the latest changes", or after a batch of edits to runtime, compiler or stdlib that they want to use. The release builds the CLion plugin zip and ships it; installing the plugin in the IDE is done by hand.
---

# Sharp release: build, bump, package, install

Three things go by the name "release"; find out which one the user means:

| the user wants | what to do |
|---|---|
| what is in the repository on their machine ("update my install", "get me the latest") | the development install (step 1, "Not a release") |
| a release built and installed on this PC | `release.py` (steps 1-5) |
| a published release on GitHub | the tag (doc/RELEASE_CHECKLIST.md, "How a release is made now: the tag"); `release.py` is its local twin |

**Use ONLY the scripts in `build-scripts/`** (`build-scripts/README.md` is the map; the top comment of
`build-scripts/release.py` lists its steps and pieces). The user runs the same scripts: if one breaks or is missing a
step, fix the script - never work around it with a private helper. Where this skill and a script disagree, the script
is right: read it, and fix this skill.

**The CLion plugin** (`tools/clion-plugin`) is built by the release and shipped in the Windows archive. It has its own
version, `pluginVersion` in `tools/clion-plugin/gradle.properties`: bump it by hand when the plugin changed. It is NOT
installed by the release: the user installs it in the IDE (Install Plugin from Disk).

## Ground rules

- **The change list first.** `doc/CHANGELIST.md` is a running list with a "Current development" section at its top.
  The moment the user speaks of releasing, say the change list has to be written for that version, and do it before
  anything else: rename "Current development" to `##### Version <version> (<date>)`, add the version lines at its end
  (the newest released section shows which), check it against `git log <last tag>..HEAD`, and put a new, empty
  "Current development" above it. Show the user the section. `release.py` refuses without it - never work around that.
- Do the work yourself, in the main session. Never push, never tag, never publish a GitHub release. Do not commit
  unless the user asks.
- A release run takes a while (tens of minutes): run it in the background; do not poll it.
- Do NOT run the nightly tests (`python test.py nightly`, HOURS) unless asked. Say that they were not run.
- If a step fails, stop, show the output, and fix the cause. Never package or install a build whose checks failed.
- A release never moves the pin (`build-scripts/seed.txt`); only `build.py snapshot` does, and a snapshot is committed
  only on the user's word, each time.
- Report faithfully: which numbers moved and why, what passed, what was not run.

## Where the scripts run (this machine)

The scripts are Python: on Windows `& "$env:LOCALAPPDATA\Programs\Python\Python313\python.exe"` (PowerShell; Git Bash
has no working `python`), `python3` inside WSL.

| where | used for |
|---|---|
| Windows | `release.py`, `build.py install`, `build.py snapshot`, `test.py` (it runs the Linux half in WSL and the Windows half here) |
| WSL | `build.py` and `test.py` when only the Linux half is wanted: `MSYS_NO_PATHCONV=1 wsl bash -lc 'cd "/mnt/c/Users/Braxton Nunnally/Documents/Github/Sharp" && python3 build-scripts/build.py'` |

Pitfalls that have bitten before:
- Without `MSYS_NO_PATHCONV=1`, Git Bash rewrites `/mnt/c/...` paths handed to `wsl`.
- Piping a script into `tail` hides its exit code: read the last line it prints (`TESTS: PASS`, `RELEASE DONE`).
- Never set `debug_compiler` to false in the repository: the release does that in its own copy.
- Every build starts from the pinned snapshot. A change that uses a NEW language feature inside `compiler/` or
  `stdlib/` needs a snapshot first (the feature, `build.py snapshot <next>`, then its use); the build says so.

## Steps

### 1. See what changed

`git status --short` and `git log <last tag>..HEAD --stat`. Decide:

| changed | number that moves |
|---|---|
| `runtime/**` | the VM's patch number (`progvers` in `runtime/main.h`); the revision `rN` only for a major VM change |
| `compiler/**` or `stdlib/**` | the language version: patch + 1 |
| only docs, tests, build scripts, the plugin | nothing: tell the user there is nothing to release |

**The last number never rolls over**: after `0.5.9` comes `0.5.10`. The middle number means a BREAKING CHANGE and,
like the first, moves only when the user asks. If the version in the sources was never released or handed to the user
(a snapshot or `build.py install <version>` already moved it), keep it - do not bump twice.

**Not a release: the development install.** When the user wants the repository on their machine and did not ask for a
release: `build.py install` (on Windows; in WSL as well for the Linux side) installs the branch as `<version>-dev`, with
no archive. `build.py install library` puts only the repository's library in place when nothing else changed (it
refuses otherwise). Say that the installed version number did not move.

### 2. Bump the versions

- VM: the patch number of `#define progvers` in `runtime/main.h`, by hand.
- Language: not by hand - give the number to `release.py` (`release.py <version> install`) or
  `release.py set-version <version>`; they write every place that holds it.
- If `runtime/sni/sni.h` changed: `python build-scripts/embed_sni_header.py` (the compiler carries a copy).

### 3. Build, test, pack and install: one command (background)

On Windows, at the repository root:

```
python build-scripts/release.py <version> install
```

Leave the number out when the sources already say the version. `notests` leaves the short tests out: only for a release
that changed nothing but the standard library, and only when the user says so.

It builds both halves (Linux in WSL, Windows here, the ARM VMs by cross compilers) and packs one archive per platform
into `releases/<version>/`: `.zip` for Windows, `.tar.gz` for Linux. A platform whose programs could not be built is
skipped, loudly. It stops at the first failing step with `RELEASE STOPPED at step N`; fix the cause and run it again
(each step only redoes what changed). A good run passes the short tests (`TESTS: PASS ...`), says it built and packed
each platform, installs, and ends with `RELEASE DONE` - read the whole tail for any `WARNING` or skipped platform.

**The overwrite question.** When the archives of that version already exist the script asks `Replace it? [Y/n]` and a
background run stops there with nothing changed. That question is THE USER'S: ask them in the chat, and only after
their yes in that turn run it as `echo Y | python build-scripts/release.py ...`. Never pipe the Y on your own judgment.

Extra tests by what changed, ALWAYS through `test.py` at the root: `python test.py check` (what the changed files can
affect), `python test.py suite <group>`, `python test.py only <numbers>`. Say that `nightly` was not run.

### 4. Install

**Windows.** `release.py install` already did it; alone: `python build-scripts/build.py install release`. The release's
own installer proves itself by compiling and running the hello example.

**Linux / WSL (when asked, or `~/.sharp` already exists in WSL).** In WSL: `tar xzf` the `linux-x64` archive, then run
`linux/unix-install.sh` from the folder it unpacked (`sharp-<version>-linux-x64/`). Check with `~/.sharp/bin/sharp -V`
and `~/.sharp/bin/sharpc -V`.

### 5. Record and report

- Give the user the change list's section (the GitHub release text; `release.py notes <version>` prints it as Markdown).
- Update the memory file `sharp-versioning.md` (and its line in `MEMORY.md`) with the new numbers.
- Tell the user, in a few lines: the versions before and after and what moved each; the archives in
  `releases/<version>/`; what is installed now, and "open a new terminal"; what was tested and that nightly was not
  run; that nothing was committed, unless they asked.
- For a published release, point to doc/RELEASE_CHECKLIST.md: merge to master, push the tag `v<version>`, read the
  draft the workflow makes, Publish (the site follows). Those steps are the user's.
- Older archives stay in `releases/` unless the user says to remove them.
