# The package index: `sharp-packages`

**Status: decided and BUILT 2026-12-13** (sharp-packages: tools, workflows, README; hone 0.2.2: `index update|reset`, `search`, `info`;
the site's Packages page). What is not built is under "Left for later". The phone book of Sharp packages: an INDEX, not a store. The code of a package
stays in its own GitHub repository and `hone install` fetches it from there by its tag, as it always did (doc/HONE.md). The
index only says what exists, so that `hone search` and the site's Packages page can find it. Being listed is optional:
`hone install github.com/you/thing` works for any public repository, listed or not.

What the big ones do and what was taken from each: Cargo's index is one small file per crate, fetched one at a time
(the "sparse" protocol replaced cloning the whole index when the clone reached 215 MiB); npm and crates.io search on a
server with a database; apt and Homebrew download the whole package list and search it locally. Sharp takes the apt shape
(download, then search locally, in SQLite), split in shards by the first letter so that a change costs one shard, with a
manifest of hashes (apt's `Release` file) saying which shards changed.

## The repository `AndroDevcd/sharp-packages`, published by GitHub Pages

```
packages/<owner>/<package>.json       THE SOURCE OF TRUTH: one file per package, by GitHub account, edited by pull request
tools/package.py                      add | refresh | remove | check one package (the stopgap for people; later a bot calls it)
tools/build_index.py                  packages/ -> site/: the shards and the manifest (seconds at 100,000 packages)
.github/workflows/check.yml           a pull request: `package.py check` on every file it touched
.github/workflows/publish.yml         a merge to main: build_index.py, publish site/ to GitHub Pages
site/                                 GENERATED, never committed: what hone and the website download
    index.json                        the manifest
    shards/a.json ... z.json, 0-9.json, other.json
```

Served at `https://androdevcd.github.io/sharp-packages/`. Nothing grows but the data itself: one package is one line of one
shard, never a line per version or per dependency (what made Cargo's file big). No file lists everything; no log is appended to
forever. 100,000 packages are about 15 MB in all, 4 MB compressed, and a `hone index update` downloads only the shards whose
hash changed.

### A package file: `packages/androdevcd/yaml.json`

Written by `python tools/package.py add github.com/androdevcd/yaml` FROM THE PACKAGE'S OWN `settings.json` at its newest tag,
never by hand: the repository is the truth for how the package describes itself.

```json
{
  "package": "github.com/androdevcd/yaml",
  "description": "YAML files read and written as Sharp values",
  "tags": ["yaml", "files", "text"],
  "license": "Apache-2.0",
  "version": "0.1.1",
  "sharp": "0.6.29",
  "updated": "2026-12-10"
}
```

`version` is the newest tag when the file was added or refreshed (`package.py refresh` moves it), `updated` the date of that
tag's commit. `stars` is added when a GitHub token is at hand (`GITHUB_TOKEN`); without one it is left out.

### What `settings.json` of a package says, for the index (doc/HONE.md)

Beside `kind`, `package`, `version`, `sharp` (which `hone check` tests already), a package that wants to be listed says:

| setting | |
|---|---|
| `description` | one sentence, at most 200 characters: what `hone search` and the site show. Required to be listed |
| `tags` | up to 10 words, each `a-z`, `0-9`, `-`, at most 30 characters: what `hone search --tag` and the site's filters use |
| `license` | an SPDX identifier (`Apache-2.0`, `MIT`), optional |

THE LOOSE VALIDATION: the index looks at `settings.json` at the root of the repository, at the tag, and nothing else. How
the code inside is laid out is the author's business.

### The check (`package.py check`, run by `check.yml` on every pull request)

1. The file parses and `package` is an address `github.com/<owner>/<repo>` that matches the file's own path.
2. The repository is public and has the tag `v<version>`.
3. Its `settings.json` at that tag parses and says `kind: "package"`, `package` equal to the address (case does not
   matter), `version` equal to the tag, `sharp` a version like `0.7.0`.
4. `description`, `tags` and `license` in the file are exactly those of that `settings.json`, and keep to the limits above.

### A shard: `site/shards/y.json`

Every package whose NAME (the repository's, not the owner's) starts with `y`, lower-cased; a name starting with a digit goes
to `0-9`, anything else (a repository may start with `.`, `-` or `_`) to `other`. Sorted by package address. One object per
package, the package file's fields as they are:

```json
[
  { "package": "github.com/androdevcd/yaml", "description": "YAML files read and written as Sharp values",
    "tags": ["yaml", "files", "text"], "license": "Apache-2.0", "version": "0.1.1", "sharp": "0.6.29", "updated": "2026-12-10" }
]
```

By the package's first letter, so that the site's "Y" page is one fetch of one shard and nothing else, and because nobody
browses by GitHub account. A shard that gets heavy (a million packages puts one near 10 MB) is split on the second letter
and the manifest lists the pieces; hone only follows the manifest.

### The manifest: `site/index.json`

```json
{
  "format": 1,
  "built": "2026-12-13T09:40:00Z",
  "packages": 2,
  "shards": {
    "h": { "file": "shards/h.json", "sha256": "7c1d...", "packages": 1 },
    "y": { "file": "shards/y.json", "sha256": "9f2c...", "packages": 1 }
  }
}
```

Only the shards that exist are listed. A `format` hone does not know is refused with "update hone".

## hone's side (doc/HONE.md)

```
hone index update          GET index.json (one small request; nothing when it did not change), then for every shard whose
                           sha256 differs from the one applied here: GET it, check its sha256, and in ONE TRANSACTION delete
                           the rows of that shard, insert the new ones, record the hash. Shards gone from the manifest lose
                           their rows. A sync that breaks off keeps the shards it applied; the next one goes on from there.
hone index reset           delete the local database and update from nothing (a corrupt file, a format change, certainty)
hone search <word...> [--tag <tag>]   LOCAL ONLY, never the network: every word must be in the name, the description or the tags;
                           the name's matches first, then by stars, then by name. Ends with the index's build time; with no
                           index yet: "run hone index update".
hone info <package>        the row (description, tags, license, newest listed version), then the versions GitHub's tags give
```

The database: `<install root>/package-index.db` (beside `github.token`, above the `packages` cache), Keystone on SQLite:
`index_meta` (format, built), `shards` (name, sha256, packages, synced_at), `packages` (shard, package, description, tags as
one text, version, sharp, license, stars, updated). The manifest's hashes live IN the database so that a shard's rows and its
hash change together or not at all. `HONE_INDEX_FOLDER` points hone at a folder laid out like `site/` (the tests, a mirror).

## The website

A Packages page (`tools/site/pages/packages.html`) reads the same manifest and shards in the browser: a letter bar A-Z, 0-9, #
(one shard each) and a search box that loads every shard once, shows results as they arrive, and searches in the page.
GitHub Pages answers with `Access-Control-Allow-Origin: *`, so the Sharp site can read the index site.

## Growth, so that nothing is replaced later

| | grows with | |
|---|---|---|
| the packages folder, the shards, the local database | the number of packages | the data: a bigger city, a thicker phone book |
| one `hone index update` | that day's changes | after the first one never the whole set |
| a shard too heavy | | split on the second letter, listed in the manifest |
| millions of packages (npm's size) | | a small search server over the same SQLite file, the same query, `hone search --remote`: the only step that costs money, and the last |

## Left for later, on purpose

A bot that merges the pull request itself after `package.py check` (so that `hone publish` can open one); `package.py
refresh` on a schedule (versions and stars move by themselves); the owner's own repository filing an update on every tag
push; a cache of published archives against deleted repositories (the package file has room for a `mirror` field).
