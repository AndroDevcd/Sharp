# hone: packages for Sharp

`hone` brings other people's Sharp libraries into your project. A library (a **package**) is a GitHub
repository. Its name is its address: `github.com/androdevcd/postgres`.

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

## The commands

Run them in your project's folder, or add `-p <project>`.

| Command | What it does |
|---|---|
| `hone install <package>[@version]` | add a package to the project and download it |
| `hone install` | download everything the project already lists (a fresh checkout, a new computer) |
| `hone uninstall <package>` | take it out |
| `hone update [package]` | move to the newest version of the same major number (`1.2.0` -> `1.9.0`, never `2.0.0`); with no name, all of them |
| `hone list [--offline]` | what the project uses, its version, who needs it, and a mark `(newer: 1.9.0)` where a newer one exists (`--offline` asks nobody) |
| `hone link <package> <folder>` | use the copy in `<folder>` instead (you are writing the package yourself) |
| `hone unlink <package>` | go back to the published one |
| `hone check` | for package authors, in the package's folder: is it ready to publish? |
| `hone login` / `hone logout` | `login` asks for a GitHub token (nothing is shown), checks it with GitHub and keeps it only if GitHub accepts it (optional: only needed if GitHub says you are asking too often); `logout` forgets it |
| `hone --version`, `hone help` | |

A command that changes a project refuses to run outside one (no `settings.json`: "this is not a Sharp project").
A command that fails changes nothing: `settings.json` and `packages.lock` are written only when everything worked.

A package's address is `github.com/<owner>/<repo>`, written in lower case everywhere (`hone` lowercases what you type).
A version is a git tag `v1.2.3`; `@1.2.3` picks one, no `@` takes the newest. Everything is GitHub, public
repositories only, for now.

## settings.json

**A project that uses packages: one new line.**

```json
{
  "name": "myapp",
  "packages": { "github.com/androdevcd/postgres": "1.2.0" }
}
```

`hone install` writes it. It changes only the `packages` part of the file: every other byte stays as you wrote it (your spacing, your arrays, your line ends), and the new text uses the file's own indentation. You can also write it yourself and run
`hone install`.

**A project that IS a package: these settings.**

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
| `native` | its C++ and libraries (sharpc builds them; `hone` only reads `required`, below) |

Rules a package keeps (`hone check` tests them): its modules start with its name (`mod postgres.pool;`; a name with a
dash writes an underscore), nothing runs when it is installed (it is only source), and it needs packages, never a folder.

### A package that works on some machines only

A block named `windows`, `linux`, `mac`, `x86` or `arm` inside `native` (also one inside another, like `native.linux.arm`)
may say `"required": true`: the package works only on a machine that matches a required block (two required blocks: either
one is enough). `hone install` checks this first and stops with the reason, changing nothing:

```
hone: github.com/androdevcd/robot_io 1.4.0 needs an arm processor; this machine is x86-64.
```

`x86` means every Intel / AMD processor, `arm` every ARM. The build checks again, because a lock can travel to another computer.

## The lock: packages.lock

Written by `hone`, read by `sharpc`. Never edited by hand; always committed.

```json
{
  "github.com/androdevcd/json-extras": { "version": "1.3.0", "sha256": "41ab..." },
  "github.com/androdevcd/postgres": { "version": "1.2.0", "sha256": "9f2c..." }
}
```

- It lists everything the build uses, also what came in through other packages.
- **One rule picks versions:** you get the version you asked for; if two packages need different versions of a
  third, the higher one wins; you never get something newer unless you run `hone update`. (Two different major
  versions of one package, `1.x` and `2.x`, is an error that says who asked for which.)
- **The hash** is of the downloaded files: the same package version is always the same code. If a tag was moved or
  the download changed, `hone install` stops and says "is not the code this project was locked to"; nothing is built
  from different code than you locked.
- At build time `sharpc` reads the lock and uses each package from the cache folder. If one is missing: run
  `hone install`. The compiler never uses the network, so builds work offline.

## Working on a package yourself: link

```
hone link github.com/androdevcd/postgres ../postgres
```

Your project now uses the folder `../postgres` as it stands (also for other packages that need it). A line goes into
`packages.local` (keep it out of git); `settings.json` and the lock do not change. `hone unlink` removes it. A build says
when links are in use. To test the package alone: `sharpc -p ../postgres -tests`.

## GitHub's limits and the token

`hone` does not use GitHub's REST API for the usual work (a version is a plain download; the tag list is git's own), so
the limit for anonymous use is rarely met. If GitHub says it is, `hone` says so; then run `hone login`: it asks for a
GitHub token (nothing is shown as you type), asks GitHub once whether it is good (`GET api.github.com/user`), and keeps it only when GitHub accepts it: "logged in to GitHub as <you>". A token GitHub refuses, or no network, stores nothing and ends with an error. `GITHUB_TOKEN` in the environment is used before the stored one.
The token is sent to api.github.com and github.com only and is never printed. `hone logout` forgets it.

## Behind a proxy

Every request `hone` makes (the tag list, the download, the token check) goes through the proxy your environment names, as `git` and
`curl` do: `HTTPS_PROXY` (`https_proxy`), `HTTP_PROXY` and `NO_PROXY` (`github.com` in it, or `*`, makes `hone` go direct). Put a login in the
address if the proxy wants one: `HTTPS_PROXY=http://user:password@proxy.example:3128`. The login is never printed. Only `http://` proxies are
spoken to (no `socks5://`); GitHub is reached through a tunnel, so the proxy sees the host name and nothing else, and your GitHub token
never goes to it. If the proxy cannot be reached or refuses, `hone` says
`hone: could not reach GitHub through the proxy proxy.example:3128` and what to check.

## Managing Sharp versions

`hone sharp` keeps Sharp versions side by side: each one lives in its own folder (`versions\<version>` in the install folder), nothing is ever
replaced in place, and one of them is "in use" (what `sharp`, `sharpc` and `hone` run).

| Command | What it does |
|---|---|
| `hone sharp list [--offline]` | the versions installed here (the one in use marked `*`, development builds marked `dev` / `snapshot`), then the releases that are not installed, newest first, and `newest: <v>` or `up to date` |
| `hone sharp install [version] [--use] [--platform <id>]` | download and install one (the newest that has a build for this machine when none is named); it does not switch unless you add `--use`; `--platform` takes the zip of another platform than the running VM's (see below) |
| `hone sharp use <version>` | make an installed version the one in use |
| `hone sharp update [--yes]` | install the newest release and switch to it (`already up to date` when you have it) |
| `hone sharp uninstall <version> [--yes]` | remove one (the version in use is refused: switch first) |
| `hone sharp prune [--yes]` | remove every release except the one in use: lists them and the space freed, asks first |

**One archive per platform** (a `.zip` for Windows, a `.tar.gz` for the Linux ones). A release has one for each platform: `windows-x64`, `linux-x64`, `linux-arm64`, `linux-arm32` (ARMv7 and newer, hard
float: a Raspberry Pi 2 and up), later `linux-x86`. (Not built: Windows 32-bit and ARMv6, a Pi Zero or 1: build those from the repository.)
hone takes the platform from the RUNNING VM, which knows what it was compiled for (`platform_info.platform_id()`), not from `uname -m` (a 32-bit
Raspberry Pi OS often has a 64-bit kernel: `uname` says aarch64, only the 32-bit build runs). It downloads ONLY that platform's zip; no binary of
another platform is ever unpacked or kept. A release that has no build for your platform is not offered, and naming it says
`hone: Sharp <v> has no build for <platform> (it has: <list>)`. `hone sharp list` says which one it found in its first line, and when the VM is
a smaller build than the machine (a 32-bit VM on a 64-bit kernel) it adds a `note:` line. To move such a machine to a 64-bit system,
`hone sharp install <v> --platform linux-arm64` takes the other platform's zip (a word that is not a platform id is an error listing them).
The ARM zips ship without the GUI library until SDL2 for ARM is available (their VERSION.txt says `gui library: not included`).

```
$ hone sharp list
Sharp versions in C:\Users\me\AppData\Local\Sharp (this machine: x86-64 (kernel), Sharp VM: windows-x64):
  0.7.1-dev  vm 4.0.44r19  2026-12-28  dev
* 0.7.0  vm 4.0.43r19  2026-12-20
available:
  0.7.2  2026-12-30  61.9 MB
newest: 0.7.2
```

An install shows what it does (`this installs Sharp 0.7.2 for windows-x64 (61.9 MB) into <folder>`), downloads over https, checks the download's SHA-256 against
the list on the Sharp site (a mismatch installs nothing), unpacks only the part for your machine into a temporary folder and renames it when it is
whole. Nothing in the archive is run. Development builds (`<version>-dev`, `<version>-snapshot`) are never downloaded over, never removed by
`prune`, never offered as newer; `hone sharp uninstall` removes one only when you name it exactly and say yes. Your packages and your GitHub
login are shared by every version and are never touched. If a program of a version is still running on Windows it cannot be removed, and `hone`
says so and changes nothing. After `use` or `update`, open a new terminal if a program still runs the old version.

hone finds the install folder from `SHARP_INSTALL_ROOT`, else `SHARP_ROOT`, else (when `hone` was started by its starter) the folder above
`versions`, else the default folder (`%LOCALAPPDATA%\Sharp`, `~/.sharp`); if none is found it says so.

## What is where

| | |
|---|---|
| the tool | `hone` / `hone.cmd` next to `sharpc` (a Sharp program, with its own version number) |
| the packages, once per machine | `%LOCALAPPDATA%\Sharp\packages`, `~/.sharp/packages` (or the folder `HONE_CACHE` names): `<address>/<version>/` |
| the GitHub token (if you log in) | `github.token` in the folder above the packages folder |
| your project | `settings.json`, `packages.lock`, `packages.local` (links, not committed) |
