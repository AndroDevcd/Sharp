# Pending changes: `versions.json` (area "site tooling")

Built: `tools/site/versions_json.py`, its hook in `tools/site/build_site.py`, tests in `tools/site/tests/test_versions_json.py`
(`python -m unittest discover -s tools/site/tests`), a paragraph in `.claude/skills/sharp-site/SKILL.md`, a line 1b in `doc/RELEASE_CHECKLIST.md`.

## For the release steps (release.py / the checklist; release.py was not edited)

- After packing, release.py may print the preview: run `python3 tools/site/versions_json.py` (stdout = manifest, notices on stderr) and
  check that the new version is the first entry. It needs nothing else: the generator reads `releases/sharp-<v>.zip` itself.
- `tools/site/managed_since.txt` (one line, e.g. `0.7.0`) must be written by the user with the first release that contains hone;
  until then the manifest is empty and the site build says "no versions are managed yet".
- Upload `releases/sharp-<v>.zip` to the GitHub release `v<v>` BEFORE publishing the site (the manifest points at that address).
- Before an old zip is deleted from `releases/`, add its entry to `tools/site/released_versions.json`
  (`[{"version", "released", "vm", "size", "sha256", "notes"}]`).
- release.py's own VERSION.txt format is read by the generator: keep the `virtual machine:` and `built:` lines as they are.

## Lines for doc/CHANGELIST.md, "Current development", under "Tools"

```
        * The website now has `versions.json` at its root: the list of Sharp releases (version, date, VM version, link to the notes, and the
          address, size and checksum of the download) that `hone sharp` installs from. It is made with the rest of the site from the release
          zips and the changelist; only releases from the first one that contains hone are listed, never development builds or snapshots.
          `python3 tools/site/versions_json.py` shows it without building the site.
```
