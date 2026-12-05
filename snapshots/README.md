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

How they get here:

```
bash build-scripts/build.sh snapshot 0.7.1      # -> snapshots/sharp-snapshot-0.7.1.zip, and the pin moves to it
bash build-scripts/build.sh toolchains          # every release and snapshot unpacked into build/toolchains/
```

The zips are not in the repository (like `releases/`, this folder is ignored but for this file).
A snapshot that the pin names is published as a pre-release on GitHub, under the tag
`snapshot-<version>`, so that a machine without it can download it.
