# hone: the whole thing, simply (draft manual, 2026-12-10, nothing built yet)

`hone` brings other people's Sharp libraries into your project. A library (a **package**) is a GitHub repository.
Its name is its address: `github.com/androdevcd/postgres`.

## A day with hone

```
hone install github.com/androdevcd/postgres          # the newest version
hone install github.com/androdevcd/telemetry@0.4.1   # or one you choose
```

```
import ( postgres )                                    # in your code, the package's name

db := postgres.connect("localhost", 5432, "app");
```

```
sharpc -p myapp -run                                   # builds and runs, packages included
```

That is all most people ever do. Two files change: `settings.json` (what you asked for) and `packages.lock`
(exactly what you got). Commit both.

## The commands (7 and a login)

Run them in your project's folder, or add `-p <project>`.

| Command | What it does |
|---|---|
| `hone install <package>[@version]` | add a package to the project and download it |
| `hone install` | download everything the project already lists (a fresh checkout, a new computer) |
| `hone uninstall <package>` | take it out |
| `hone update [package]` | move to the newest version of the same major number (`1.2.0` -> `1.9.0`, never `2.0.0`); with no name, all of them |
| `hone list` | what the project uses, its version, who needs it, and a mark where a newer one exists |
| `hone link <package> <folder>` | use the copy in `<folder>` instead (you are writing the package yourself) |
| `hone unlink <package>` | go back to the published one |
| `hone check` | for package authors, in the package's folder: is it ready to publish? |
| `hone login` / `hone logout` | keep a GitHub token (optional: only needed if GitHub says you are asking too often) |

Everything that changes a project refuses to run outside one (no `settings.json`: "this is not a Sharp project").
Everything is GitHub, public repositories only, for now.

Cut from the earlier plan, on purpose: `fetch`, `verify`, `outdated`, `why`, `cache clean` (`list` and `check` answer
them), and `build` (sharpc builds the package's C++ with your project).

## settings.json

**A project that uses packages: one new line.**

```json
{
  "name": "myapp",
  "packages": { "github.com/androdevcd/postgres": "1.2.0" }
}
```

`hone install` writes it; you can also write it and run `hone install`.

**A project that IS a package: these six.**

```json
{
  "kind": "package",
  "package": "github.com/androdevcd/robot_io",
  "version": "1.4.0",
  "sharp": "0.7.0",
  "packages": { "github.com/androdevcd/json-extras": "1.3.0" },
  "native": { "sources": [ "native" ], "libraries": [ "m" ], "arm": { "required": true, "flags": [ "-mfpu=neon" ] } }
}
```

| Setting | Meaning |
|---|---|
| `kind` | `"package"`: no `main`; a build checks and compiles everything and makes no program; its tests run as usual |
| `package` | its address; must be the repository it lives in |
| `version` | must be the tag it is published at (`v1.4.0`) |
| `sharp` | the lowest language version; older ones are refused |
| `packages` | the packages it needs itself (same line as a project's) |
| `native` | its C++ and libraries (below) |

A program's `settings.json` is the same file without `kind`, `package`, `version` and `sharp` (it keeps `name`, `packages`,
`native` and the other project settings).

### The `native` block (the same in a program and in a package; replaces `toolchain` and `c_libraries`)

Three keys, one kind of block, one flag:

| | |
|---|---|
| `sources` | C++ folders compiled with the project |
| `flags` | compiler flags as on the command line: `"-O2"`, `"-std=c++17"`, `"-Inative/include"` (this replaces `include`) |
| `libraries` | a bare name (`"pq"`) is a system library, like `-lpq`; a path to a `.dll` / `.so` / `.dylib` (or `.a`) is a ready-made file. `extern "vendor"` finds `vendor.dll` / `libvendor.so` in this list by its base name. A listed library that cannot be found is an error |
| `windows`, `linux`, `mac`, `x86`, `arm` | a block with the same three keys, used only on that system or processor. Blocks nest in either order: `"linux": { "arm": { ... } }` |
| `required` | on a block only: the package works only on a machine that matches a required block (two required blocks: either one is enough) |

Every block that fits this machine is added in this order: the top, the system block, the processor block, the nested one.
Flags are added in that order too (the last wins), after the project's own. `x86` means every Intel / AMD (32 and 64 bit),
`arm` every ARM. Finer names (`arm32`, `arm64`, `x86-32`, `x86-64`) are not there until a package needs one.
Paths in a package's `native` are relative to the package's own folder. The compiler is the user's choice, never a package's.

Full example (JSON has no comments; one `linux` object holds its libraries and its nested `arm`):

```json
"native": {
  "sources": [ "native/common" ],
  "flags": [ "-O2", "-std=c++17", "-Inative/include" ],
  "libraries": [ "m" ],
  "windows": { "flags": [ "-DWIN32_LEAN_AND_MEAN" ], "libraries": [ "ws2_32", "native/win/vendor.dll" ] },
  "linux":   { "libraries": [ "pthread", "native/linux/libvendor.so" ],
               "arm": { "flags": [ "-DUSE_GPIO" ], "libraries": [ "rf24" ] } },
  "mac":     { "libraries": [ "native/mac/libvendor.dylib" ] },
  "x86":     { "sources": [ "native/x86" ], "flags": [ "-msse4.2" ] },
  "arm":     { "required": true, "sources": [ "native/arm" ], "flags": [ "-mfpu=neon", "-mfloat-abi=hard" ], "libraries": [ "wiringPi" ] }
}
```

On a PC that package stops at `hone install` and at the build: `github.com/androdevcd/robot_io 1.4.0 needs an arm
processor; this machine is x86-64.` The compiler's settings reader changes for everyone: `toolchain` and `c_libraries` are
gone (no old-form fallback); the few users (`tests/cffi`, `compiler/doc/extern.md`, `sni.md`, `GETTING_STARTED.md`) are migrated.

Rules a package keeps (`hone check` tests them): its modules start with its name (`mod postgres.pool;`), nothing runs when
it is installed (it is only source), and a dependency on a folder (a link) is not allowed in a published package.

## The lock: `packages.lock`

Written by `hone`, read by `sharpc`. Never edited by hand; always committed.

```json
{
  "github.com/androdevcd/postgres":    { "version": "1.2.0", "sha256": "9f2c..." },
  "github.com/androdevcd/json-extras": { "version": "1.3.0", "sha256": "41ab..." }
}
```

- It lists EVERYTHING the build uses, also what came in through other packages.
- **One rule picks versions:** you get the version you asked for; if two packages need different versions of a third,
  the higher one wins; you never get something newer unless you run `hone update`. (Two different MAJOR versions of one
  package, `1.x` and `2.x`, is an error that says who asked for which.)
- **The hash** is of the downloaded files: the same package version is always the same code. If a tag was moved or the
  download changed, the build stops and says so; nothing is built from different code than you locked.
- **At build time** `sharpc` reads the lock and uses each package from the cache folder
  (`%LOCALAPPDATA%\Sharp\packages` or `~/.sharp/packages`). If one is missing: "run `hone install`". The compiler never
  uses the network, so builds work offline.

## Working on a package yourself (link)

```
hone link github.com/androdevcd/postgres ../postgres
```

Your project now uses the folder `../postgres` as it stands (also for other packages that need it). A line goes into
`packages.local` (keep it out of git); `settings.json` and the lock do not change. `hone unlink` removes it. A build says
when links are in use. To test the package alone: `sharpc -p ../postgres -tests`.

## When a package cannot work on your machine

`hone install` checks the `required` blocks (and `sharp`) first and stops with the reason, for example:
`github.com/x/y 1.2.0 needs an ARM processor (this machine is x86-64); nothing was changed.`
The build checks again (a lock can travel to another computer). (A native part that a machine may skip, with a Sharp
fallback, is left for later.)

## What is where

| | |
|---|---|
| the tool | `hone/` in the repository, written in Sharp; installed as `hone` / `hone.cmd` next to `sharpc` |
| the packages, once per machine | `%LOCALAPPDATA%\Sharp\packages`, `~/.sharp/packages` |
| the GitHub token (if you log in) | the same folder's parent, owner-only |
| your project | `settings.json`, `packages.lock`, `packages.local` (links, not committed) |
