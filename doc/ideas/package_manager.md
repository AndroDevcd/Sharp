# Idea: an official package manager (Go's way)

**Status: tabled on 2026-12-06. Nothing here is built.** The plan below was talked through and
liked; it is written down so it can be picked up when the time comes. Names of settings, files
and commands are proposals unless the "Decided" list says otherwise.

## Decided in the talk

- **Go's way: a package is a git repository, its address is its name.** No central registry, no
  accounts, nothing to host. A registry can come later as a name-to-address lookup on the site.
- **Project mode only.** The package manager works for projects (`settings.json`). File mode
  stays what it is: every file, folder and library is named by hand. There is no `-package`
  option. Someone in file mode may download a package (`sharpc fetch`) and then point at the
  folder like any other library folder - they see exactly what is compiled in.
- **Commands that change a project need the project** (`-p`); only the plain download does not.
- **Not now.** The language still changes too often for packages to hold, and there is nobody
  to publish them. See "When to build it".

## Why it is cheap when the time comes

Everything the tool needs is already in the standard library, so it can be written in Sharp:
https (`std.net.http`), zip (`std.compress`), sha256 (`std.crypto`), JSON (`std.data.json`).
And a project can already compile a folder of Sharp source that is not its own
(`"extern_lib": [ "../common" ]`). A package is that folder, fetched and versioned.

## 1. The project's settings file

One new section, `packages`: the address of each package and the version wanted.

```json
{
  "name": "controller",
  "version": "1.0",
  "output": "controller",
  "packages": {
    "github.com/sharp-lang/postgres": "1.2.0",
    "github.com/someone/telemetry":   "0.4.1"
  }
}
```

## 2. A package

An ordinary git repository: a `settings.json` at the top, Sharp source beside it.

```json
{
  "package": "github.com/sharp-lang/postgres",
  "version": "1.2.0",
  "sharp": "0.7.0",
  "packages": {
    "github.com/sharp-lang/json-extras": "1.3.0"
  },
  "native": {
    "toolchain": {
      "linux":   { "libraries": [ "pq" ] },
      "windows": { "libraries": [ "libpq" ] }
    }
  }
}
```

| Setting | Meaning |
|---|---|
| `package` | its address; must be the address it was fetched from |
| `version` | must be the tag it was fetched at |
| `sharp` | the lowest language version it needs |
| `packages` | its own dependencies, in the same form as a project's |
| `native` | the section projects already have: the C libraries it needs on the machine |

Rules a package must keep (checked when it is fetched, and by `sharpc package check`):

- its modules start with its name: `mod postgres;`, `mod postgres.pool;` - so two packages can
  never declare the same module;
- no local folder in its `packages` (section 8);
- nothing runs at fetch: a package is source the compiler reads. No install scripts, ever.

**Publishing is pushing a git tag** named `v1.2.0`. No upload, no account.

Within one major version (`1.x`) a package never breaks its users - the version rule below
stands on that promise.

## 3. Adding a package

```
sharpc -p controller add github.com/sharp-lang/postgres
sharpc -p controller add github.com/sharp-lang/postgres 1.1.0
```

1. **The versions:** ask the host for the repository's tags; without a version given, the
   newest `vX.Y.Z` is taken.
2. **Download** that tag as a zip over https. Git need not be installed.
3. **Unpack into the cache of the machine** - once for all projects, read-only:

   ```
   %LOCALAPPDATA%\Sharp\packages\github.com\sharp-lang\postgres\1.2.0\
   ~/.sharp/packages/github.com/sharp-lang/postgres/1.2.0/
   ```
4. **Check it:** the rules of section 2, and that this Sharp is new enough for its `sharp` line.
5. **Follow its dependencies:** read its `packages`, steps 2-4 for each, and theirs.
6. **Choose the versions** (section 4).
7. **Write** the line into the project's `settings.json`, and the lock file (section 5).

## 4. Choosing versions

Every package says the lowest version it needs. The build takes **the highest of the versions
that were asked for** - never a newer one nobody asked for.

| Who asks | wants `json-extras` |
|---|---|
| `postgres` 1.2.0 | at least 1.3.0 |
| `telemetry` 0.4.1 | at least 1.1.0 |
| the newest published | 1.9.0 |
| **chosen** | **1.3.0** |

So a release by someone else never changes a build; only `sharpc update` does. There is nothing
to solve and nothing to back out of: the answer is read off the list.

Two major versions of one package in a build (`1.x` and `2.x`) are an error that names who asks
for which. (Go allows both side by side under two addresses; that can be added if it is ever
needed.)

## 5. The lock file

`packages.lock`, beside `settings.json`, committed with the project. Everything the build uses,
also what came in through another package:

```json
{
  "github.com/sharp-lang/postgres":    { "version": "1.2.0", "sha256": "9f2c..." },
  "github.com/sharp-lang/json-extras": { "version": "1.3.0", "sha256": "41ab..." },
  "github.com/someone/telemetry":      { "version": "0.4.1", "sha256": "c07e..." }
}
```

The sha256 is of the unpacked files (names and contents, in a fixed order), not of the zip: the
host does not promise the same zip byte for byte every time.

## 6. A build

```
sharpc -p controller -run
```

1. Read `settings.json` and `packages.lock`.
2. For each locked package: is its folder in the cache?
   - **yes:** use it. No network - a build works offline.
   - **no** (a fresh checkout, a new machine): download, hash, compare with the lock. On a
     difference the build stops:

     ```
     error: github.com/someone/telemetry 0.4.1 is not the code this project was locked to
       = help: the tag was moved or the download was changed; nothing was built
     ```
3. `settings.json` and the lock disagree (a line added by hand): choose again and re-lock, as
   `add` does.
4. Every package folder joins the build as if it stood in `extern_lib`; a package's `native`
   libraries join the project's.
5. Compile as today. Code that is not used is dropped; `-obf` and library bodies on demand treat
   a package like the standard library.

In the code:

```
import ( postgres )

db := postgres.connect("localhost", 5432, "drone");
```

## 7. The commands

| Command | Needs a project | Does |
|---|---|---|
| `sharpc -p <project> add <address> [version]` | yes | section 3 |
| `sharpc -p <project> remove <address>` | yes | takes the line out, re-locks |
| `sharpc -p <project> update [address]` | yes | the newest version within the same major, re-locks |
| `sharpc -p <project> packages` | yes | what the build uses, and who asked for each |
| `sharpc package check` | in a package's folder | for authors, before a tag: the rules of section 2 |
| `sharpc fetch <address> [version]` | no | downloads into the cache; changes no project |

`add`, `remove`, `update` without a project are an error that says a project is needed.

## 8. A package that is still being written

Downloaded packages are always in the cache, and the cache is read-only. One case is not a
download: the package is the user's own, and they want to try a change that is not published
yet inside a project that uses it.

```
Github/postgres/       the author's working copy
Github/controller/     a project that uses postgres
```

A folder where the version stands means "not the published copy - my working copy":

```json
"packages": { "github.com/sharp-lang/postgres": "../postgres" }
```

Nothing is downloaded into that folder; the build reads it in place, for the project AND for
every other package that asks for `postgres` (which is what `extern_lib` cannot do: it would
compile the folder beside the fetched 1.2.0, the same modules twice).

- A build with a local folder says so in a note.
- `sharpc package check` refuses a package that has one.
- Only authors need this. It can be left out of a first version at the price of a new tag for
  every try.

## 9. What would be built

- **Compiler:** the `packages` section in the settings reader
  (`compiler/configuration/settings_processor.sharp`); a packages part of its own - host, fetch,
  cache, checks, version choice, lock; the commands.
- **Tests:** a host that is a folder on the disk, so no test needs the internet.
- **Plugin:** fetch when a project opens, a list of the packages, navigation into the cache.
- **Docs and the site:** a section in GETTING_STARTED; later a page of known packages.

## Left open

- Private repositories (a token, from where?).
- Hosts other than GitHub (any git server: needs git, or each host's download address).
- GitHub answers 60 anonymous tag questions an hour per address. Only `add` and `update` ask;
  a build never does.
- C libraries: a package only SAYS what it needs. Shipping built libraries per system inside a
  package is what made other package managers complicated - not in a first version.
- The names: `packages`, `packages.lock`, `package`, `sharp`, `fetch`, `package check`.
- Whether the commands live in `sharpc` or in a tool of their own.
- Where the cache is when Sharp is installed for the whole machine.

## When to build it

Shortly before people are invited in, not after. Two signs:

- a core of the language can be promised not to break - packages cannot live without it;
- a library is wanted that does not belong in the standard library. A Postgres driver is the
  likely first package, and the test of this whole plan.

Until then, what a newcomer meets first matters more: reaching their database (Postgres), a
Docker image that was tried, the JSON gaps (enums, maps), a word on what is stable, and one
example of a small web service with a database from start to finish.
