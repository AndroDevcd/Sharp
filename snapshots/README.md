# Snapshots

A snapshot is a version of Sharp **between two releases**: everything after the last release is a
snapshot until the next release is made. Each one is a short release - the VM (Linux and Windows),
the compiler, the standard library and the installers - without the debugger, the GUI library,
the plugin or the examples.

**Nothing here is promised to work.** Snapshots are unsupported and untested beyond building
themselves. For a version that is supported, take a release: the project's GitHub Releases page,
or `releases/`.

What they are for:

- **The chain.** Sharp's compiler is written in Sharp, so every version is built by an earlier
  one. `build-scripts/seed.txt` pins the one that builds the sources of the moment; between
  releases that is a snapshot from this folder. `build-scripts/README.md` ("The chain") explains.
- **Looking back.** When something broke between two releases, the snapshots say in which step.

**A snapshot is never partial.** It holds the Windows VM and the Linux VM, so that the pin is
known to build and run the sources on both. `build.py snapshot` therefore runs from the Windows PC
(it builds the Linux half inside WSL) and refuses on Linux alone, before it changes anything.

How they get here (from a Windows terminal):

```
python build-scripts\build.py snapshot 0.7.1       # -> snapshots/sharp-snapshot-0.7.1.zip, and the pin moves to it
python3 build-scripts/build.py toolchains          # every release and snapshot unpacked into build/toolchains/
```

**The latest one is in the repository**, as `snapshots/latest/sharp-snapshot.zip`, kept with
**git LFS**. Every snapshot replaces that one file and is committed with the pin that names it, so
every commit carries the snapshot it is built from: check out any commit, and the chain finds its
compiler there (`build-scripts/steps/chain.py`, `fetch_pin`: the zip is taken when its sha256 is
the pin's). LFS keeps every version on GitHub's LFS storage, and a clone or checkout downloads only
the version of the commit it is at - the repository itself holds a small pointer per version.

Getting it on a new machine: install git LFS once (`git lfs install`; git-lfs.com), then clone as
usual. A clone made without LFS has only the pointer (a few lines of text): `git lfs pull` fetches
the zip. GitHub's free LFS allowance is 1 GB of storage and 1 GB of downloads a month; each
snapshot is about 7 MB.

The numbered zips (`sharp-snapshot-<version>.zip`) are not in the repository: they are this
machine's own, unpacked by `build.py toolchains`. Those made before 2026-12-09 exist only here.

**Commit the snapshot from Windows.** git LFS has to be installed where `git add` runs; the WSL
side of this machine has none, and would commit the zip as an ordinary file.
