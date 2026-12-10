# Package manager: `hone` (Go's way, a tool of its own)

**Status: decided to build (2026-12-10), after the standard library batch and its full test run.**
Nothing is built yet. Names marked "mine" are proposals; everything under "Decided" was said by the user.

> **2026-12-10: the user-facing design is now `hone_manual_draft.md` and WINS wherever it differs from this file**
> (7 commands + login, six package settings, one flat `native` block replacing `toolchain` and `c_libraries`, `required` on
> blocks instead of `requires`, `sharp` instead of `requires.sharp`, link via `packages.local`, no `hone build` / `fetch` /
> `verify` / `outdated` / `why` / `cache clean`). This file keeps the reasons and the background; sections 9 and 9b are
> superseded by the manual's `native` section. `.slib` is parked (`compiled_packages.md`).

## Decided

- **Go's way: a package is a git repository, its address is its name.** No registry, no accounts,
  nothing to host. A registry (or a Go-style proxy) can come later as a name-to-address lookup.
- **A tool of its own, called `hone`, written entirely in Sharp**, in its own top-level folder
  (`hone/`). It is not part of `sharpc`. The installer puts two launchers next to the compiler -
  `hone.cmd` (Windows) and `hone` (Linux) - which only run `sharp <install>/hone.exe <args>`.
- **Address form: `github.com/owner/repo@1.2.3`** (`@`, as in Go and npm; `:` clashes with drive
  letters and ports). Without `@version` the newest tag is taken.
- **GitHub only, public repositories only**, for now. Anything else is an error that says so
  ("private repositories and other hosts are not supported yet").
- **Project mode only.** `hone` looks for `settings.json` in `-p <project>` or the current folder; if it
  cannot find one, the commands that need a project refuse to run. File mode gets nothing from it.
  Only `fetch`, `verify`, `cache` and `check` work without a project.
- **`sharpc` reads `packages.lock`** and adds each locked package's folder in the cache to the build.
  `extern_lib` stays what it is: the user's own shared source (for example `../common`). It is never
  filled with packages.
- **Cache next to the standard library:** `%LOCALAPPDATA%\Sharp\packages\<address>\<version>\` and
  `~/.sharp/packages/<address>/<version>/`. Read-only, once per machine.
- **Official packages live at `github.com/androdevcd/<name>`** (the user's own account).
- **`hone` has its own version number**, separate from the compiler's; it says the lowest Sharp it needs.
- **Its own test suite.** From now on there are two: the compiler's (`tests/suite`, which also tests the VM
  through the compiler) and `hone`'s (`hone/tests`, run by `test.py hone`). `hone` tests use a folder on disk
  as the host, so no test needs the internet. What `sharpc` does with a lock file (joining the cache folders,
  the "not in the cache" error, generators seeing them) is tested in the compiler's suite with a fixture.
- **No pre-seeding** of the cache with packages for now: an official package is fetched like any other.
- **The first package is not decided.** Keystone was proposed and doubted; see "Pilot".

## Why it is cheap

Everything `hone` needs is in the standard library: https (`std.net.http`), zip and tar
(`std.compress`), sha256 (`std.crypto`), JSON (`std.data.json`). A project can already compile a folder
of Sharp source that is not its own; a package is that folder, fetched and versioned.

## 1. A package

An ordinary git repository: `settings.json` at the top, Sharp source beside it.

```json
{
  "package": "github.com/sharp-lang/keystone",
  "version": "1.0.0",
  "sharp": "0.7.0",
  "packages": { "github.com/sharp-lang/json-extras": "1.3.0" },
  "native": { "toolchain": { "linux": { "libraries": [ "pq" ] } } }
}
```

| Setting | Meaning |
|---|---|
| `package` | its address; must be the address it was fetched from |
| `version` | must be the tag it was fetched at |
| `sharp` | the lowest language version it needs |
| `packages` | its own dependencies, same form as a project's |
| `native` | native code: libraries it ships, C++ it builds, libraries it needs from the system (section 9) |

Rules (checked at fetch and by `hone check`):

- its modules start with its name (`mod keystone;`, `mod keystone.query;`), so two packages can never
  declare the same module;
- nothing runs at fetch: a package is source the compiler reads. No install scripts, ever;
- a package may use the standard library and other packages, **never the other way round** (see
  "The standard library and packages").

**Publishing is pushing a git tag** named `v1.2.0`. Within one major version a package never breaks its users.

## 2. A project

`settings.json` gets one section, `packages`: address to wanted version.

```json
"packages": { "github.com/sharp-lang/keystone": "1.0.0" }
```

`packages.lock`, beside it and committed, lists everything the build uses, also what came in through
another package, with the sha256 of the unpacked files (names and contents in a fixed order, not of the
zip: the host does not promise the same zip byte for byte):

```json
{
  "github.com/sharp-lang/keystone": { "version": "1.0.0", "sha256": "9f2c..." }
}
```

## 3. Choosing versions

Every package says the lowest version it needs. The build takes **the highest of the versions that were
asked for**, never a newer one nobody asked for. A release by someone else never changes a build; only
`hone update` does. Two major versions of one package in a build is an error that names who asks for which.

## 4. Commands

`hone <command> [args]`; `-p <project>` names the project when not in its folder.

| Command | Needs a project | Does |
|---|---|---|
| `hone install <addr>[@ver]` | yes | add to `packages`, fetch, follow dependencies, choose versions, lock |
| `hone install` | yes | restore everything the lock lists (fresh checkout, new machine) |
| `hone uninstall <addr>` | yes | remove the line, re-lock |
| `hone update [addr]` | yes | newest version within the same major, re-lock |
| `hone list` | yes | what the build uses, and who asked for each |
| `hone outdated` | yes | newer versions that exist |
| `hone why <addr>` | yes | who depends on it |
| `hone fetch <addr>[@ver]` | no | download into the cache only |
| `hone verify` | no | re-hash the cache against the lock (with a project) or itself |
| `hone check` | in a package folder | author rules before tagging a release |
| `hone cache clean` | no | empty the cache |
| `hone login` / `hone logout` | no | the GitHub token (below) |

## 5. A build

`sharpc -p controller -run`:

1. read `settings.json` and `packages.lock`;
2. each locked package folder is looked up in the cache; **missing -> stop** with
   `error: package github.com/... 1.0.0 is not in the cache = help: run `hone install``.
   The compiler never touches the network: builds work offline;
3. the folder joins the build as if it stood in `extern_lib`; a package's `native` libraries join the project's;
4. the generator child program (`std.generate`) sees the same folders;
5. compile as today. Code not used is dropped; `-obf` and library bodies on demand treat a package like the standard library.

`settings.json` and the lock disagreeing (a line edited by hand): the compiler says to run `hone install`.

## 6. Tag lookups and GitHub's limits

GitHub's REST API allows 60 unauthenticated requests an hour per address. `hone` stays away from it:

- **explicit version:** download the tag archive directly (`github.com/<o>/<r>/archive/refs/tags/v<ver>.zip`).
  A file download, not an API call;
- **newest / update / outdated:** read the tag list from git's own HTTP endpoint
  (`github.com/<o>/<r>.git/info/refs?service=git-upload-pack`), a plain list of refs; the API is the fallback;
- the tag list is cached for a few minutes;
- with a lock file a build or `hone install` asks nothing.

(Endpoints written from memory: verify them first thing when building.)

## 7. The GitHub token

Not required. Go needs none either: by default it goes through a module proxy (`proxy.golang.org`) and a
checksum database, so it never meets GitHub's limits; a token or `.netrc` entry only matters for private
repositories (`GOPRIVATE`). `hone` has no proxy, so it avoids the API (section 6) and a token is **optional**:
it lifts the limit from 60 to 5000 an hour, and is the only thing a later private-repository step needs.

- `hone login`: asks for the token without echoing it (never as a command-line argument: it would land in the
  shell history), keeps it in the user's config file beside the cache with owner-only permissions.
- `GITHUB_TOKEN` in the environment wins over the stored one (CI).
- `hone logout` deletes it.
- the token is sent only to GitHub's own hosts, never to a redirect target elsewhere, and never printed.
- when the limit is hit the error says: "GitHub's anonymous limit is used up; try later or run `hone login`".

## 8. The standard library and packages

The standard library **never depends on a package**. It ships with the compiler, builds offline and is
versioned with the language; a package is fetched and versioned on its own. A rule that follows:

- if something in `std` needs code, that code is in `std` (or the part that is needed moves in);
- code that wants to stay out of `std` is a package, and everything that uses it uses it as a package;
- an official package is an ordinary package, fetched like any other (no pre-seeding for now; the installer
  could one day put tested versions in the cache, they would still be named in `packages` and locked).

## 9. Native code in packages, and the settings of a package in a build

**No `.slib` for now** (see `compiled_packages.md`, to come back to): a package is source, the build compiles it all as one
set, so generators, `-O` and `-obf` behave exactly as for the project's own code.

The project build already compiles C++ (`native` in `settings.json`: `sources`, `toolchain` with `compiler`, `flags`,
`include`, `libraries`, per `windows` / `linux` / `processor`; the build is `native_build.sharp`). Packages use that same
machinery, so **`hone` never compiles anything: `sharpc -p` does, when it joins the package.** `extern "lib"` (calls into
an existing library) finds it by an absolute path, then relative to the program, project, start folder, then the system.

### A package's `native` block

Same shape as a project's, paths relative to the package:

```json
"native": {
  "sources": [ "native/src" ],
  "toolchain": { "flags": [ "-O2", "-std=c++17" ], "include": [ "native/include" ],
                 "linux": { "libraries": [ "m" ] }, "windows": { "libraries": [ "ws2_32" ] } },
  "shipped": { "windows-x64": [ "native/windows-x64/foo.dll" ], "linux-x64": [ "native/linux-x64/libfoo.so" ] },
  "system":  { "linux": [ "pq" ], "windows": [ "libpq" ] }
}
```

### How it is merged: one build UNIT per package, never one flat list

The package's C++ is built the way its author wrote it, separately, then loaded by the program:

| Setting | In a package's unit |
|---|---|
| `sources`, `include` | the package's own, made absolute; never added to the project's lists |
| `flags` | the project's toolchain flags first (`-O2`, `-march`, the user's machine choices), then the package's, then the project's per-package override; the last one wins as with g++ |
| `libraries` | linked into that package's library only |
| `compiler` | the **project's / machine's** choice only (a path like `C:/msys64/.../g++.exe` is the user's machine, not the author's). A package may state what it needs: `"requires": { "cxx": 17 }`; a compiler that cannot is a clear error |
| `windows` / `linux` / `processor` blocks | resolved for this machine exactly as in a project |
| output | one shared library per package, named from its address and version, put in the project's output next to the program; `native "name"` / `load_library` find it there |

The project can adjust one package without touching it:

```json
"native": { "packages": { "github.com/androdevcd/hone_dummy": { "flags": [ "-DFAST" ], "libraries": [ "z" ] } } }
```

(the name `packages` inside `native` is mine; to decide).

- **Where built files go:** the project's `build/native/<package>-<version>/`, rebuilt when the sources, the flags or the
  compiler change. A shared build cache across projects can come later.
- **Shipped binaries:** `native/<system>/` is put on the library search path while the package is part of the build, and
  copied to the output. A system with no file and no sources: an error naming the system.
- **System libraries** the package lists are checked up front: "github.com/x/y needs libpq (linux), not found".
- **Errors** of a package's C++ say whose they are ("in github.com/x/y 1.2.0, native part") and leave nothing half built.
- **Conflicts:** two packages that cannot agree on the compiler or on a required C++ standard are an error naming both.
- **Trust:** nothing is compiled or run at `hone install`. `hone install` lists what a package carries (C++ to be built, shipped
  binaries, system libraries) so the user sees it first; the compile happens in the user's own build.
- The package's other settings are merged the same careful way: `packages` (dependencies, chosen by the version rule),
  `sharp` (lowest language version, checked), `c_libraries` (added to the search path of that package's calls only).
  A package's `extern_lib`, `output`, `main` and other project-only settings are ignored with a note.

## 9b. A project that IS a package, testing it locally, and what a package demands

**The settings file says what the project is.** A package's `settings.json` has `"kind": "package"` (next to its
`package` address and `version`). The compiler then treats the project as a library: no `main` is required, a plain
`sharpc -p` build checks and compiles everything (generators run, native parts build) and writes no executable, and its
tests (`-tests`) run like any project's. Without `"kind"` a project is a program, as today.

**Testing a package locally, without publishing a tag.** Two cases:

- *The package's own tests:* in its folder, `sharpc -p . -tests` (or `test.py try <folder> -tests`). It needs nothing from
  GitHub; its own dependencies come from the cache as for any project.
- *A project that uses the package while it is being written:* `hone link <address> <path>` (and `hone unlink <address>`).
  It writes a line in `packages.local`, a file beside `settings.json` that is meant to stay out of git. The build
  then reads the package from that folder, in place, for the project AND for every other package that asks for it
  (so the same modules are never compiled twice). A build with a link says so in a note; `hone check` and a locked build
  on CI ignore `packages.local` and use the published version. Nothing in the committed `settings.json` changes.

(The Sharp tools themselves are tested the way the compiler is: `build-scripts/build.py install` puts the repository on the
machine as a `<version>-dev` build, with no release; `test.py hone` runs `hone`'s own suite.)

**A package demands, and the user either has it or the build fails cleanly.** Each package, and each native part of it,
can say what it needs:

```json
"requires": { "sharp": "0.7.0", "system": [ "windows", "linux" ], "processor": [ "x86-64", "arm64" ], "cxx": 17 },
"native": { "optional": false, ... }
```

- `hone install` checks `requires` against the machine first and refuses with the reason: `github.com/x/y 1.2.0 needs
  an ARM processor for its native code; this machine is x86-64`. Nothing is downloaded into a project then.
- The project build checks again (a lock file can travel to another machine) with the same message, naming the package
  and the setting it came from. Not a compiler crash and not a missing-library error at run time.
- **Graceful case:** a native part may say `"optional": true`. On a machine that cannot build or load it the build goes on
  with a note, and the package's Sharp code asks `native_available("name")` and uses its Sharp fallback. A package without a
  fallback leaves it `false`, and then the machine that cannot run it gets the error above.
- Cross-building (an ARM program on an x86 machine) is not part of the first version: "this machine" means the machine
  that builds and runs.

## 10. Pilots: which packages go first (LOCKED 2026-12-10)

Two repositories, made by the user on GitHub:

- **Test repositories for `hone` (decided 2026-12-10): one small repository per scenario**, plain names, each with a couple of
  tags; no scenario hidden in a version number, no generator script:

  | Repository | Holds | Tags |
  |---|---|---|
  | `AndroDevcd/hone_test_dep` | plain Sharp only, no dependencies (the ONLY one published; the rest are local folders) | `v1.0.0`, `v1.1.0` (install, update, lock); `v2.0.0` (a new major) is a local folder only |
  | `AndroDevcd/hone_test_native` (local folder only) | a C++ hello that returns a string to Sharp; flags to merge; **depends on `hone_test_dep`** (this is the dependency-chain test) | `v1.0.0` C++, needs dep 1.0.0; `v1.1.0` adds a shipped `.dll` / `.so`, needs dep 1.1.0 (the higher wins) |
  | `AndroDevcd/hone_test_arm` (local folder only) | `"native": { "arm": { "required": true } }` | `v1.0.0` (always refused on a PC: that refusal is the test) |

  (Later the same day, 2026-12-10, the user decided: ONE live repository, `hone_test_dep` (it replaced `hone_test_plain`); the other scenarios stay local folders under `tests/hone_fixtures`.)

  `hone`'s own tests do not use GitHub: the same four packages live as plain folders in the Sharp repository
  (`tests/hone_fixtures/github.com/androdevcd/<repo>/<tag>/...`, the layout the folder host reads), so nearly every test is
  offline. A few live tests pin exact tags of the real repositories (skipped when the network is down). The contents of each
  repository are written under `tests/hone_fixtures` first; the user pushes them (nothing is pushed or tagged without his word).
  A published tag is never changed: a fix is a new version.

- **`https://github.com/AndroDevcd/yaml.git`**: the first real package: **YAML only** (`std.data` yaml, `yaml_reader`,
  `yaml_writer`, `yaml_scalar`, `yaml_exception`), as a test of moving a library out of std. Its modules become
  `mod yaml;` (users `import ( yaml )`), it imports `std.io`, `std.math` and `std.data` (the `json_value` tree and the shared
  `format_text` helper stay in std). Checked 2026-12-10: nothing in std or the compiler uses the yaml code. Its tests
  (`tests/suite/library/formats`, the YAML ones) and its part of `doc/FORMATS.md` move with it. TOML, CBOR, MessagePack and
  protobuf stay in std for now.

**Address spelling:** GitHub ignores case, but a package address is a name, so `hone` writes it in lowercase
(`github.com/androdevcd/yaml`) in `settings.json` and the lock, whatever the user typed; downloads work either way.

Later: Keystone last (tied to `std.testing`'s `test_keystone()`, a compiler generator, a compiler test and a `std.keystone#`
mirror), as the proof that generators work from a package. `.slib` parked. Nothing that rests on the VM's native areas
moves (crypto, compress, text, image, tls stay in std).

## 11. Build order

1. **`hone` core:** address parsing, the GitHub host (tag list, archive), cache, unpack, tree hash, lock,
   version choice, `install` / `uninstall` / `update` / `list` / `fetch` / `verify`. A host that is a folder
   on disk, so no test needs the internet.
2. **`sharpc`:** read `packages.lock` (`settings_processor.sharp`), join folders, generators, the "not in the cache" error.
3. **Installer and launchers:** `build.py` builds `hone`, installs it, writes `hone.cmd` / `hone`; dev install too; seed.
   `hone/` has its own `settings.json` with its own version, and its own tests (`test.py hone`).
4. **First package:** one leaf library out of std (section 9), as `github.com/androdevcd/<name>`, used by a project.
   Then Keystone, with generators.
5. **Later:** `outdated`, `why`, `check`, plugin (list of packages, navigation into the cache), site page of known packages.

## Left open

- Private repositories and other hosts (named, refused for now).
- A proxy/registry like Go's, if GitHub's limits or availability ever hurt.
- Pre-seeding the cache with official packages (not now).
