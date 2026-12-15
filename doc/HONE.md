# hone: packages for Sharp

`hone` brings other people's Sharp libraries into your project. A library (a **package**) is a GitHub
repository. Its name is its address: `github.com/androdevcd/postgres`.

## A day with hone

Two steps, and the first works anywhere: **install** puts a package on your machine, **add** puts an installed package into a project.

```
hone install androdevcd/postgres                     # on this machine: the newest version (github.com/ is understood)
hone install androdevcd/telemetry@0.4.1              # or one you choose
cd myapp
hone add androdevcd/postgres                          # in the project: the newest installed version
hone add androdevcd/telemetry 0.4.x                   # or a range: any 0.4 patch (see "Versions and ranges")
```

```
import ( postgres )                                    # in your code, the package's name

db := postgres.connect("localhost", 5432, "app");
```

```
sharpc -p myapp -run                                   # builds and runs, packages included
```

Two files of the project change when you add: `settings.json` (what you asked for) and `packages.lock`
(exactly what you got). Commit both. Nothing is ever downloaded by `add`, by `list` or by a build: a package that is
not installed is an error that says which `hone install` to run (a fresh checkout is `hone install` with no name, which
installs what the lock lists, like `npm install`).

## The commands

Machine commands work in any folder. Project commands run in your project's folder, or add `-p <project>`.

**On this machine (no project needed)**

| Command | What it does |
|---|---|
| `hone install <package>[@version]` | download it, and everything it needs, onto this machine (the newest version when none is named; with a range, the newest version inside it: `@1.2.x`). Changes no project; inside one it says how to add the package |
| `hone uninstall <package>[@version]` | take that version off the machine; with no version, every version of it. It says what it removes (and which installed packages still need it), and asks first (`--yes` skips the question). A project that used it runs `hone install` again to get it back |
| `hone update [package]` | outside a project: install the NEWEST version of what is installed (old versions stay: a project locked to one keeps building). A new major version is shown with a warning and asked about; `hone update` with no name shows everything it would do and asks once. **Inside a project** it is a project command: each package (or the one named) moves to the newest version inside the range `settings.json` asks for, never outside it; what is needed is downloaded and `packages.lock` is written. A newer version outside the range is only told about (`hone add <package> <version>` moves there) |
| `hone packages` | every package installed on this machine (the cache), one line per version, in a table; asks first above 50 |

**In a project**

| Command | What it does |
|---|---|
| `hone add <package> [version]` | use an INSTALLED package in this project (`settings.json` and `packages.lock`). The version or range is written into `settings.json` as you give it (`hone add a/b 1.2.x`, or `a/b@1.2.x`; a window in quotes: `"[1.0, 2.1]"`) and the lock gets the newest installed version inside it; with no version, the newest installed version is written, exactly (`"1.4.0"`). A package already in the project moves to what you name; a different major version is warned about and asked |
| `hone remove <package>` | stop using it here (what only it needed goes too); it stays installed on the machine |
| `hone install` | in a project, with no name: download everything the lock lists, at its versions and hashes (a fresh checkout, a new computer). If `settings.json` and the lock disagree it fixes the lock |
| `hone install --locked` | the same, for a build server or after a pull: the lock is the truth and is never written. It stops with an error that says where when `settings.json` wants another version than the lock, the lock is missing a package (also one that came in through another), or lists one nothing needs |
| `hone list` | the packages of this project as a table (PACKAGE, VERSION, SIZE) with what each one needed under it, as deep as it goes; works offline. A package that is not installed says `not installed`; one with a newer installed version says so. More than 50: it asks `Show all? [y/N]` first (a pipe gets everything) |

**Other**

| Command | What it does |
|---|---|
| `hone link <package> <folder>` | use the copy in `<folder>` instead (you are writing the package yourself) |
| `hone unlink <package>` | go back to the published one |
| `hone check` | for package authors, in the package's folder: is it ready to publish? It notes a package without a `description`: it installs the same, but the index does not list it |
| `hone index update` | the list of the packages there are, onto this machine: the index's manifest and only the shards whose SHA-256 changed (see "Finding packages") |
| `hone index reset` | the copy on this machine thrown away and fetched from nothing (a damaged file, certainty) |
| `hone search <word...> [--tag <tag>]` | in the copy on this machine, never the network: every word must be in the address, the description or the tags; `--tag` a whole tag |
| `hone info <package>` | what the index says about one package (description, tags, license, newest listed version), then the versions GitHub's tags give |
| `hone login` / `hone logout` | `login` asks for a GitHub token (nothing is shown), checks it with GitHub and keeps it only if GitHub accepts it (optional: only needed if GitHub says you are asking too often); `logout` forgets it |
| `hone config [get / set / unset] [key] [value]` | the settings of the tools (their memory), kept in the install folder's `options` file: see "Settings of the tools" below |
| `hone -V` (`--version`) | the version, only the number after `hone` |
| `hone help [section \| command]` | the help in sections, as sdb's: `hone help` names the five sections (sharp, packages, project, index, config) and the facts every command needs; `hone help index` lists that section's commands with their options; `hone help search` or `hone help index update` says one command with examples |

A command that changes a project refuses to run outside one (no `settings.json`: "this is not a Sharp project").
A command that fails changes nothing: `settings.json` and `packages.lock` are written only when everything worked.

A package's address is `github.com/<owner>/<repo>`, written in lower case everywhere (`hone` lowercases what you type).
A version is a git tag `v1.2.3`; `@1.2.3` picks one, a range picks the newest inside it (`@1.2.x`, `@^1.2`), no `@`
takes the newest. Everything is GitHub, public repositories only, for now.

## settings.json

**A project that uses packages: one new line.**

```json
{
  "name": "myapp",
  "packages": { "github.com/androdevcd/postgres": "1.2.0" }
}
```

The version may be a range (`"^1.2"`, `"1.2.x"`, `"[1.0, 2.1]"`: see "Versions and ranges" below). `hone add` writes it. It changes only the `packages` part of the file: every other byte stays as you wrote it (your spacing, your arrays, your line ends), and the new text uses the file's own indentation. You can also write it yourself and run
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
| `packages` | the packages it needs itself (same line as a project's; a range lets the projects that use it share one version with their other packages) |
| `native` | its C++ and libraries (sharpc builds them; `hone` only reads `required`, below) |
| `description` | one sentence, at most 200 characters: what `hone search` and the site show. Needed to be LISTED in the index, not to be installed |
| `tags` | up to 10 words of `a-z`, `0-9` and `-`: `["yaml", "files"]`; what `hone search --tag` finds |
| `license` | a short name like `Apache-2.0` or `MIT` |

Rules a package keeps (`hone check` tests them): its modules start with its name (`mod postgres.pool;`; a name with a
dash writes an underscore), nothing runs when it is installed (it is only source), and it needs packages, never a folder.

### A package that works on some machines only

A block named `windows`, `linux`, `mac`, `x86` or `arm` inside `native` (also one inside another, like `native.linux.arm`)
may say `"required": true`: the package works only on a machine that matches a required block (two required blocks: either
one is enough). `hone install` (and `hone add`) checks this first and stops with the reason, changing nothing:

```
hone: github.com/androdevcd/robot_io 1.4.0 needs an arm processor; this machine is x86-64.
```

`x86` means every Intel / AMD processor, `arm` every ARM. The build checks again, because a lock can travel to another computer.

## The lock: packages.lock

Written by `hone`, read by `sharpc`. Never edited by hand; always committed.

```json
{
  "github.com/androdevcd/json-extras": { "version": "1.3.0", "sha256": "41ab...", "url": "https://github.com/androdevcd/json-extras/tree/v1.3.0" },
  "github.com/androdevcd/postgres": { "version": "1.2.0", "sha256": "9f2c...", "url": "https://github.com/androdevcd/postgres/tree/v1.2.0" }
}
```

- It lists everything the build uses, also what came in through other packages, each at one exact version.
- **A build uses the lock; nothing moves by itself.** The version the lock holds is kept while it is inside every
  range asked for (see "Versions and ranges" below); only `hone update`, `hone add`, or a change of `settings.json`
  that leaves the locked version outside its range moves it.
- **The hash** is of the downloaded files: the same package version is always the same code. If a tag was moved or
  the download changed, `hone install` stops and says "is not the code this project was locked to"; nothing is built
  from different code than you locked.
- At build time `sharpc` reads the lock and uses each package from the cache folder. If one is missing: run
  `hone install`. The compiler never uses the network, so builds work offline.

## Versions and ranges

A line of `packages` (a project's or a package's) asks for a version or a range, in one of five forms:

| Form | Means | Matches | Does not match |
|---|---|---|---|
| `1.2.3` | exactly this version | 1.2.3 | 1.2.4 |
| `1.2.x` | any patch of 1.2 | 1.2.0, 1.2.99 | 1.3.0 |
| `1.x` | anything in 1 | 1.0.0, 1.99.4 | 2.0.0 |
| `^1.2` | npm's caret: at least 1.2.0, below the next major 2.0.0 (`^1.2.3`: at least 1.2.3). Below 1.0.0 it is narrower, as in npm: `^0.2.3` stays below 0.3.0, `^0.0.3` is exactly 0.0.3 | 1.2.0, 1.9.3 | 1.1.9, 2.0.0 |
| `[1.0, 2.1]` | a window, both ends hard and included; a number left out is zero, an `x` opens its end: `[1.0, 2.1.x]` takes every 2.1 patch, `[1.0, 2.x]` everything in 2 | 1.0.0, 1.2.3, 2.1.0 | 2.1.7 |

Nothing else is accepted (`>=1.2`, `~1.2`, `1.2`, `*`): the error says which forms exist. An `x` stands for every
number after it (`1.x.3` is an error). The forms are the standard library's `std.util#version_range`.

How each command treats a range:

- **`hone install`** (in a project, the first time) and **`hone add`** pick the NEWEST version inside the range:
  `install` of the tags the repository has, `add` of the versions installed on this machine (`add` never downloads).
  `packages.lock` records that exact version; `settings.json` keeps the range.
- **A build** uses the lock. **`hone install`** on a project that has a lock keeps the locked version while it is
  inside the range, so a new release changes nothing by itself.
- **`hone update`** in a project moves each package to the newest version inside its range, never outside it, and
  writes the lock. A newer version outside the range is only told about.
- **Two requests for one package** (the project and a package, or two packages): one version is used, the newest
  inside every range. Exact versions are read by who wrote them:
  - an exact version in the PROJECT's own `settings.json` is exact: that version, or an error;
  - an exact version in a PACKAGE's `settings.json` is "this one or a higher one of the same major" when it meets
    other requests. Two packages that pin `1.2.3` and `1.2.4` of a third share `1.2.4`, the higher pin (never newer than
    anybody pinned, as Go does), and hone says so with a warning that names every asker. The warning stops nothing:
    the command goes on and ends as it would have.

```
warning: github.com/a/json 1.2.4 is used: github.com/a/web 1.0.0 asked for 1.2.3, github.com/a/db 2.0.0 asked for 1.2.4 (the higher one wins within a major)
```

  `install`, `add`, `remove` and `update` print it; a build does not (the lock settled it, and the compiler only reads the lock).
- **No version inside every range** - pins of two majors (`1.0.0` and `2.0.0`), `1.x` and `2.x`, the project's exact
  `1.2.0` and a package's pin of `1.3.0` - is an error that names who asked for which, and nothing is changed:

```
hone: github.com/androdevcd/json-extras has no version inside every range asked for: github.com/a/one 1.0.0 wants 1.x; github.com/a/two 1.0.0 wants 2.0.0
help: one version of a package is used in a build: change what one of them asks for (a range such as ^1.2 or [1.0, 2.x] lets more versions fit), or leave it out
```

A package author who writes a range (`"^1.3"`) instead of an exact version lets the projects that use the package
share one version of what it needs with their other packages.

## Finding packages: the index

The index is a phone book, not a store. A package's code stays in its repository and `hone install` fetches it from there by
its tag, listed or not. The index only says what exists, so that it can be found:

```
hone index update                   # the list onto this machine (the first time everything, later only what changed)
hone search json                    # offline, in that copy
hone search json patches            # every word must match
hone search --tag yaml              # a whole tag
hone info androdevcd/yaml           # one package: description, tags, license, newest, the versions there are
```

```
$ hone search yaml
  androdevcd/yaml       0.1.1   YAML files read and written as Sharp values   [yaml, files, text]

1 package; the index is from 2026-12-13 09:40 UTC (hone index update refreshes it)
```

apt's shape: `apt update` fetches the lists, `apt search` reads them on the machine. `hone search` never touches the network, so
it is instant and works offline; `hone index update` is the one that does, and says per shard what it fetched. The index is the
repository [AndroDevcd/sharp-packages](https://github.com/AndroDevcd/sharp-packages), published by GitHub Pages: a manifest
(`index.json`, every shard with its SHA-256) and one shard per first letter of the package's name. An update downloads the
manifest (a few hundred bytes), compares the hashes with those applied here, and fetches only the shards that differ, each
checked against its hash and applied in one transaction; the copy is a SQLite file, `package-index.db`, beside `github.token`.
`hone index reset` deletes it and fetches everything again.

**Listing your package.** Give its `settings.json` a `description` (and `tags`, `license`), tag the version, then in a fork of
sharp-packages run `python tools/package.py add github.com/you/yaml` and open a pull request with the file it wrote
(`packages/you/yaml.json`). The file is made from your `settings.json` at the tag, never written by hand, and the pull request's
check reads your repository again. Nothing else about your repository is looked at. `hone check` tells you before you tag whether
the three settings have the right shape.

## Working on a package yourself: link

```
hone link github.com/androdevcd/postgres ../postgres
```

Your project now uses the folder `../postgres` as it stands (also for other packages that need it). A line goes into
`packages.local` (keep it out of git); `settings.json` and the lock do not change. `hone unlink` removes it. A build says
when links are in use. To test the package alone: `sharpc -p ../postgres -tests`.

## GitHub's limits and the token

`hone` does not use GitHub's REST API for the usual work (a version is a plain download; the tag list is git's own), so
the limit for anonymous use is rarely met. If GitHub says it is, `hone` says so - and for how long to wait, when GitHub tells (`it allows requests again in 45 seconds`); then run `hone login`: it asks for a
GitHub token (nothing is shown as you type), asks GitHub once whether it is good (`GET api.github.com/user`), and keeps it only when GitHub accepts it: "logged in to GitHub as <you>". A token GitHub refuses, or no network, stores nothing and ends with an error. `GITHUB_TOKEN` in the environment is used before the stored one.
The token is sent to api.github.com and github.com only and is never printed. `hone logout` forgets it.

## Behind a proxy

Every request `hone` makes (the tag list, the download, the token check) goes through the proxy your environment names, as `git` and
`curl` do: `HTTPS_PROXY` (`https_proxy`), `HTTP_PROXY` and `NO_PROXY` (`github.com` in it, or `*`, makes `hone` go direct). Put a login in the
address if the proxy wants one: `HTTPS_PROXY=http://user:password@proxy.example:3128`. The login is never printed. Only `http://` proxies are
spoken to (no `socks5://`); GitHub is reached through a tunnel, so the proxy sees the host name and nothing else, and your GitHub token
never goes to it. If the proxy cannot be reached or refuses, `hone` says
`hone: could not reach GitHub through the proxy proxy.example:3128` and what to check.

## Settings of the tools: the options file

`sharpc` (the compiler), `sdb` (the debugger) and `hone` itself each get a ceiling on the memory their VM may use: 512 MB for `sharpc` and
`hone`, 1 GB for `sdb`. `sharp`, which runs your own programs, is left as it is. The settings live in one file for the whole install,
outside every version: `~/.sharp/options` (Windows: `%LOCALAPPDATA%\Sharp\options`). Installing, updating or removing a version never
touches it; only removing Sharp completely does.

```
# my settings
memory        = 512mb      # every tool
sharpc.memory = 1gb        # one tool: this one wins over `memory`
sdb.memory    = 2gb
hone.memory   = 256mb
```

`hone config` is the way to change it (no editing by hand):

| Command | What it does |
|---|---|
| `hone config` | every setting, the value the tools get, and where it comes from (`set`, `from memory`, `default`) |
| `hone config get sharpc.memory` | the value in use, alone on a line |
| `hone config set sharpc.memory 1gb` | write it; only that line of the file changes, comments and the other lines stay |
| `hone config unset sharpc.memory` | take the line out (the setting falls back to `memory`, then to its default) |

Sizes are a whole number and `kb`, `mb`, `gb` or `tb`. A key hone does not know is refused with the list of those it does. The starters
read the file each time a tool starts, so a change counts from the next run.

A compile that needs more memory than `sharpc` may use does not end with a table of the VM's objects: it says so, and gives the command
(`hone config set sharpc.memory 1gb`). When hone itself runs out it cannot be asked to change its own settings, so it names the file and the
line to put in it (`hone.memory = 1gb`). The starters (`sharp`, `sdb`, `sharpc`, `hone` in `bin`) belong to each version: `hone sharp use`
puts the ones of that version in `bin`, so going back to an older version brings its starters back, and a setting that version does not know
is ignored by it.

## Managing Sharp versions

`hone sharp` keeps Sharp versions side by side: each one lives in its own folder (`versions\<version>` in the install folder), nothing is ever
replaced in place, and one of them is "in use" (what `sharp`, `sharpc` and `hone` run).

| Command | What it does |
|---|---|
| `hone sharp list [--offline] [-v]` | a table of the versions installed here (the one in use marked `*` and `active`, development builds `dev` / `snapshot`), then the releases that are not installed, newest first, and `newest: <v>` or `up to date`. `-v` adds which machine and VM hone found |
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
`hone: Sharp <v> has no build for <platform> (it has: <list>)`. `hone sharp list -v` says which one it found, and when the VM is
a smaller build than the machine (a 32-bit VM on a 64-bit kernel) it adds a `note:` line. To move such a machine to a 64-bit system,
`hone sharp install <v> --platform linux-arm64` takes the other platform's zip (a word that is not a platform id is an error listing them).
The ARM zips ship without the GUI library until SDL2 for ARM is available (their VERSION.txt says `gui library: not included`).

```
$ hone sharp list
Installed
    0.7.1-dev    2026-12-28   dev
  * 0.7.0        2026-12-20   active

Available
    0.7.2    2026-12-30   61.9 MB

newest: 0.7.2   (hone sharp install 0.7.2)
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
| the copy of the package index | `package-index.db` in the same folder (`HONE_INDEX_DB` names another; `HONE_INDEX_FOLDER` a folder instead of the site) |
| your project | `settings.json`, `packages.lock`, `packages.local` (links, not committed) |
