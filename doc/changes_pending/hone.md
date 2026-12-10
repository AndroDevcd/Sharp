# Pending changes: `hone`, the package manager (area "hone")

New files: `hone/` (settings.json, src/*.sharp, tests/*.sharp), `doc/HONE.md`, `build-scripts/zip-contents/windows/hone.cmd`,
`build-scripts/zip-contents/linux/hone`. Edited (only for the test part): `test.py`, `build-scripts/steps/testing.py`
(`test.py hone`, `testing.run_hone`). Nothing else of the repository was touched; the installer and the compiler side are for the integrator.

## (a) Lines for doc/CHANGELIST.md, "Current development", under "Tools"

```
        * hone, the package manager of Sharp, written in Sharp (hone/, its own version number, its own suite: `python test.py hone`):
          `hone install <package>[@version]`, `hone install` (everything settings.json lists, from the lock), `hone uninstall`, `hone update
          [package]` (newest version of the same major number), `hone list` (who needs what, and a mark where a newer version exists),
          `hone link <package> <folder>` / `hone unlink`, `hone check` (is a package ready to publish), `hone login` / `hone logout`
          (a GitHub token, optional: `login` asks GitHub whether the token is good before it keeps it, and stores nothing when GitHub refuses it or cannot be reached), `hone --version`, `hone help`; `-p <project>` names the project. A package is a GitHub repository
          (`github.com/<owner>/<repo>`, written in lower case everywhere), a version is a git tag `v1.2.3`; public repositories only, for now
        * hone changes only the `packages` member of settings.json, as text (every other byte of the file stays: its indentation, arrays, line ends, final newline), and writes `packages.lock` (every package the build uses, also those that
          came in through others, with the sha256 of its unpacked files); a command that fails changes nothing. Two packages that want
          different versions of a third: the higher wins; never a newer one unless `hone update` moves it; two different major numbers is an
          error naming who asked for which. A downloaded tree whose hash differs from the lock is refused ("is not the code this project was
          locked to"). A package's settings are checked at install: `kind`, `package` (its address), `version` (its tag), `sharp` (not newer
          than the installed Sharp), modules named after the package, and `required` blocks of `native` (an arm-only package is refused on x86
          with the reason, and nothing is changed)
        * hone reads tags from git's own list (`.git/info/refs?service=git-upload-pack`) and downloads the tag's zip: no GitHub REST API for
          the usual work; the API is the fallback for the tag list only; "the anonymous limit is used up" says to run `hone login`
        * hone goes through the proxy the environment names (`HTTPS_PROXY`, `HTTP_PROXY`, `NO_PROXY`, the lower case names too) for every request: the tag list, the archive, the REST fallback and the token check. A login in the proxy address is used and never printed; a proxy that cannot be reached or refuses says `hone: could not reach GitHub through the proxy <host:port>`; the GitHub token goes only into the tunnelled request
        * `python test.py hone [group]` runs hone's suite on Windows and Linux (no WSL needed); no test needs the internet except the group
          `hone.live`, which skips itself when GitHub cannot be reached
```

## (b) What the integrator must add (the installer; I did not touch package.py / development.py)

1. **Build hone with the release compiler** (`-O`), in the same place the compiler is built: `sharpc -P hone -O` writes
   `hone/build/outputs/hone`. hone has its own version: read `"version"` of `hone/settings.json` (0.1.0). It is also what
   `hone --version` says (the program reads `build.version`, which is that setting).
2. **Shipping** (`steps/package.py`):
   - `WINDOWS_FILES` gets `"hone.cmd"`, `LINUX_FILES` gets `"hone"` (the same loop `_starters_installers_and_example` fills and chmods them;
     neither file has `@VERSION@`: the starters find the program by name).
   - The zip / the dev layout gets `shared/hone/hone-v<hone version>` (a copy of `hone/build/outputs/hone`): one folder, one file. Say it in the
     layout text at the top of package.py (`shared/hone/hone-v<version>`).
3. **Installers** (`zip-contents`):
   - `win-install.cmd`: `copy /y "%HERE%hone.cmd" "%DEST%\bin\"`, `if exist "%DEST%\hone" rmdir /s /q "%DEST%\hone"` next to the other rmdirs,
     `xcopy /e /i /q /y "%SHARED%\hone" "%DEST%\hone" >nul`. `unix-install.sh`: `cp "$HERE/hone" "$DEST/bin/"`, `chmod +x "$DEST/bin/hone"`,
     `rm -rf "$DEST/hone"`, `cp -r "$SHARED/hone" "$DEST/"`.
   - `win-uninstall.cmd` / `unix-uninstall.sh`: also remove `"%DEST%\hone"` / `"$DEST/hone"`. They must NOT remove the packages folder
     (`%LOCALAPPDATA%\Sharp\packages`, `~/.sharp/packages`) or `github.token` beside it: those are the user's downloads and login.
   - The proof at the end of the installers can add `hone --version`. START-HERE.txt: one line on `hone`.
4. **The program finds the install by its own place**: the starters run `<root>/hone/hone-v*` with `HONE_HOME=<root>`; hone reads
   `<root>/VERSION.txt` (the `language ...:` line) to know which Sharp this is, and skips the "`sharp` is newer than this Sharp" check
   when it cannot tell (a dev run without HONE_HOME).
5. **A dev install** (`build.py install`, `development.py`): the same as the release: build hone and stage `shared/hone/` too, so
   `hone` works on the dev machine. A snapshot does not need it.
6. **The chain / seed**: hone is compiled by the pinned compiler like everything else; it uses no language feature newer than 0.6.29
   (it was built and tested with the installed 0.6.29 snapshot).

## (c) The contract with sharpc (what hone writes and the compiler must read)

- **Cache**: `<cache>/<address>/<version>/` holds the repository's files directly (the zip's single top folder is stripped), e.g.
  `<cache>/github.com/androdevcd/postgres/1.2.0/settings.json`. Address lower case. The cache root is `HONE_CACHE` when set, else
  `%LOCALAPPDATA%\Sharp\packages` (Windows) or `~/.sharp/packages` (Linux; `$HOME` first). Nothing but complete versions is in it: a
  download is unpacked into `<cache>/.incoming-*` and renamed when whole (the compiler should ignore names that start with a dot).
- **packages.lock** (beside settings.json): a JSON object `{ "<address>": { "version": "1.2.0", "sha256": "<64 hex>" }, ... }`, addresses lower
  case and sorted, 2-space indentation, one entry for EVERY package the build uses (also transitive ones). A package that is only linked
  has no entry unless it had one before. The hash: sha256 over, for each FILE of the unpacked tree sorted by its relative path (`/`,
  compared byte by byte; folders and empty folders are not part of it): `<path>` + a 0 byte + the file's own sha256 as 64 lower-case hex
  digits + `"\n"`. (`hone/src/tree_hash.sharp`; sharpc may re-verify with the same recipe.)
- **packages.local** (beside settings.json): `{ "<address>": "<folder>" }`, the folder as the person gave it (relative to the PROJECT folder, or
  absolute). When present and listing a package, the compiler uses that folder as the package (instead of the cache) for the project and for
  every other package that asks for it. It is absent when there are no links (hone deletes it). A lock built with links is not
  authoritative for the linked package.
- **settings.json**: `packages` is `{ "<address>": "<version>" }` (version `X.Y.Z`, no `v`); hone edits the file as TEXT: only the `packages` member changes (its value is replaced, or the member is added as the last one,
  or removed with its comma when empty); every other byte stays, in the file's own indentation and line ends. A package's settings: `kind`, `package`,
  `version`, `sharp`, `packages`, `native` as in the manual; the compiler reads `native.required` too (hone checks it at install).
- **Environment**: `HONE_CACHE` (cache folder), `HONE_HOST_FOLDER` (tests: a folder `<root>/<owner>/<repo>/<tag>/...` as the host instead of
  GitHub), `GITHUB_TOKEN`, `HONE_HOME` (the Sharp install folder). The token lives in `<folder above the cache>/github.token`.
- **Processor / system detection** hone uses for `required`: Windows `PROCESSOR_ARCHITEW6432` / `PROCESSOR_ARCHITECTURE`; elsewhere
  `uname -s` / `uname -m`. `x86` = x86-64 and x86-32, `arm` = arm64 and arm32. The compiler's own `processor_of` (the C++ compiler's
  `-dumpmachine`) answers differently for a cross compiler; the build-time check should use that one.
