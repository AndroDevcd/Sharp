# hone test repositories (fixtures)

Small packages that `hone`'s tests install from, kept here as plain folders so they can be tested without a network.
Nothing here is a real library. Only ONE of them is also published on GitHub: `AndroDevcd/hone_test_dep`
(tags v1.0.0 and v1.1.0). Everything else is a local folder only.

## Layout

One folder per version, a complete repository at that tag (not a diff):

    tests/hone_fixtures/<owner>/<repo>/<tag>/settings.json
                                              README.md
                                              src/<repo>.sharp
                                              (native/ ...)

for example `tests/hone_fixtures/androdevcd/hone_test_dep/v1.0.0/src/hone_test_dep.sharp`.
`HONE_HOST_FOLDER=<repo root>/tests/hone_fixtures` makes hone read these folders instead of GitHub
(`folder_host` in hone/src/package_host.sharp). Addresses are lower case: `github.com/androdevcd/<repo>`.

## What each tag tests

| Repository | Tag | Where | Tests |
|---|---|---|---|
| hone_test_dep | v1.0.0 | GitHub + local | plain Sharp, no dependencies, `dep_text()` = "dep 1.0.0" |
| hone_test_dep | v1.1.0 | GitHub + local | a minor version: same plus `dep_extra()`; `hone update` from 1.0.0 lands here |
| hone_test_dep | v2.0.0 | local only | breaking (`dep_text` renamed `dep_message`): `update` never goes there, the major-conflict error |
| hone_test_native | v1.0.0 | local only | needs dep 1.0.0 (a real call); C++ through the SNI (`greeting`, `add`), `native` block with sources and flags |
| hone_test_native | v1.1.0 | local only | needs dep 1.1.0 (the chain); adds a shipped ready-made library (`hone_shipped`, windows x64 .dll and linux x64 .so) called with `extern` |
| hone_test_arm | v1.0.0 | local only | `"native": { "arm": { "required": true } }`: hone must refuse it on x86 and change nothing |

The shipped library's source is `hone_test_native/v1.1.0/native/shipped/hone_shipped.c`; its README says how to rebuild
the binaries (one command per system). On Windows a CLion MinGW needs `-mcrtdll=ucrt` in the PROJECT's `native.flags`
to link a package's C++ (a compiler-side matter).

## Publishing hone_test_dep (by hand)

Create the EMPTY public repository `AndroDevcd/hone_test_dep` on GitHub first. One commit and one tag per version, in
order (oldest first). Run from a folder outside this repository; `$FIX` is the full path of `tests/hone_fixtures/androdevcd`.
Do NOT publish v2.0.0.

```
git clone https://github.com/AndroDevcd/hone_test_dep.git && cd hone_test_dep
for v in 1.0.0 1.1.0; do
  find . -mindepth 1 -maxdepth 1 ! -name .git -exec rm -rf {} +      # the tree of this tag, complete
  cp -r "$FIX/hone_test_dep/v$v/." .
  git add -A && git commit -m "hone_test_dep $v"
  git tag v$v
done
git push origin HEAD && git push origin --tags
```

**Published tags are never changed; a fix is a new version** (a new folder here, a new commit and a new tag there).
