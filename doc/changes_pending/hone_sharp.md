# Pending changes: `hone sharp`, the installed Sharp versions side by side

New in `hone/`: `src/sharp_versions.sharp` (install root, version folders, versions.json, the hosts), `src/sharp_commands.sharp`,
`tests/sharp_tests.sharp`; `context.sharp` and `cli.sharp` changed (`--yes`, `--use`, the `sharp` command). doc/HONE.md has the section
"Managing Sharp versions". doc/CHANGELIST.md was NOT edited.

## (a) Lines for doc/CHANGELIST.md, "Current development", under "Tools"

```
        * `hone sharp` manages the installed Sharp versions side by side: `hone sharp list` (installed, the one in use marked, development
          builds marked `dev` / `snapshot`, then the releases there are that are not installed and `newest: <v>` / `up to date`; `--offline`
          asks nobody), `install [version] [--use]` (the newest when none is named; checks the download's sha256 against versions.json;
          unpacks into versions/<v>.part and renames when whole; takes shared/ and the part for this machine; a failure leaves nothing),
          `use <version>`, `update` (installs the newest and switches), `uninstall <version>` (refuses the version in use), `prune` (removes
          every release but the one in use after asking; `--yes` does not ask). Development builds are never downloaded over, never pruned,
          never offered as newer; removing one needs `--yes`. packages/ and github.token are never touched
        * The versions come from versions.json on the Sharp site (https only, through the proxy the environment names); an unknown `format`
          is refused ("run hone sharp update with a newer hone"). For tests and CI: HONE_SHARP_HOST_FOLDER (a folder with versions.json and
          the zips) and SHARP_INSTALL_ROOT (the install root; else SHARP_ROOT, else the folder above versions/ when HONE_HOME is
          <root>/versions/<v>, else the default)
```

## (b) The contract hone relies on (with the installers and starters)

- `<root>/versions/<v>/` a whole version (VERSION.txt, compiler/, lib/, hone/, sharp(.exe) ...); `<v>-dev`, `<v>-snapshot` are development builds;
  `<root>/current` one line; `<root>/packages`, `<root>/github.token` never touched. hone writes `current` through a temporary file in
  `<root>` (`.current-*`) and removes the old file before the rename (a rename does not replace on Windows); a version being removed is
  renamed to `<v>.removing` first (fails while a program of it runs on Windows: nothing is changed), then deleted.
- The release zip: `sharp-<v>/` (or none) with `windows/`, `linux/`, `shared/` and `VERSION.txt`. Installed: everything in `shared/`, the part for
  this machine flattened, and VERSION.txt; left out are the files directly in the part folder named win-install.cmd, win-uninstall.cmd,
  unix-install.sh, unix-uninstall.sh, sharpc.cmd, sharpc, hone.cmd, hone (the installers and starters), the other system's part, START-HERE.txt,
  LICENSE, the plugin. sharp and sdb get the executable bit on Linux. If the new starters ship under other names they must be added to that list
  (`left_out` in `sharp_commands.unpack`).
- versions.json: `{ "format": 1, "latest", "releases": [ { "version", "released", "vm", "notes", "download": { "url", "size", "sha256" } } ] }`;
  `latest` is not read (the newest release by number is). The real host's address is the constant `sharp_web_host.site`
  (`https://androdevcd.github.io/Sharp`, the GitHub Pages address of the repository): versions.json is NOT published there yet.
