# Pending changes: packages and the flat `native` block, the compiler side (area "packages_compiler")

Edited: `compiler/` (`packages.sharp` is new; `native_build.sharp`, `executable.sharp`, `main.sharp`, `configuration/options.sharp`,
`configuration/settings_processor.sharp`, `backend/finalizer/finalizer.sharp`, `backend/finalizer/output/sections.sharp` comments),
`compiler/tests/packages.sh` and `compiler/tests/packages/` (new, run at the end of `compiler/tests/sni.sh`), `compiler/tests/sni.sh`,
`tests/cffi/project/`, `compiler/doc/sni.md`, `compiler/doc/extern.md`, `GETTING_STARTED.md`. Not touched (for the integrator, see the
report): the CLion plugin's settings schema, `runtime/cffi/c_bind.cpp` (one message), `stdlib/std/c/types.sharp` (one comment),
`tools/site/pages/projects.html`.

## Lines for doc/CHANGELIST.md, "Current development", under "# Compiler"

```
        * The `native` setting of settings.json is one flat block, the same in a program and in a package, and it replaces `toolchain` and
          `c_libraries` (which are gone: they are the ordinary "unknown setting" warning now). `sources`: C++ files or folders, compiled and
          searched for headers; `flags`: as on the command line (`-O2`, `-Inative/include`: this replaces `include`; a relative `-I` / `-L`
          folder starts at the project, in a package at the package's folder); `libraries`: a bare name is a system library to link (`"pq"`
          is `-lpq`), a `.a` is linked as a file, and a path to a `.dll` / `.so` / `.dylib` is a ready-made library that `extern "vendor"`
          finds by its base name (`vendor.dll`, `libvendor.so`, `libvendor.dylib`) and that is copied beside the program. A listed file
          that is not there is an error at build time. The blocks `windows`, `linux`, `mac` and `x86`, `arm` (every Intel / AMD, every
          ARM) take the same keys, count only on that system or processor, and nest in either order (`"linux": { "arm": { } }`); every
          block that fits is added in the order top, system, processor, both, and the flags too
        * The C++ compiler is no longer part of `native`: `"cxx": "g++"` in settings.json (the same as `-cxx`), then `SHARP_CXX`, then
          the search, as before
        * A block of `native` may say `required: true`: the package works only on a machine that fits at least one required block, else
          the build stops with `github.com/x/y 1.2.0 needs an arm processor; this machine is x86-64.` (a system: `needs a windows
          system; this machine is linux.`, both: `needs an arm processor on linux; this machine is x86-64 on windows.`)
        * Packages (`hone`, doc/HONE.md): `sharpc -p` reads `packages.lock` (and `packages.local`, the links) beside settings.json and
          builds the project with every locked package, each from its folder in the packages cache (`HONE_CACHE`, else
          `%LOCALAPPDATA%\Sharp\packages` or `~/.sharp/packages`) or from the folder a link names. The compiler never uses the network;
          a package that is not there is `package <address> <version> is not installed (run: hone install)`. A package's Sharp files
          join the build as library source (a `main` in one is never the program's; its tests and build folders are left out), and its
          generators run for the project's classes
        * New settings of a package: `kind` (`"package"`: no `main`; a plain `sharpc -p` checks and compiles everything - generators run,
          native parts build - and writes no executable; its tests run with `-tests` as usual), `package` (its address), `sharp` (the
          lowest language version: a newer requirement than the compiler is an error, for the project and for every package it builds
          with), `packages` (`{ "<address>": "<version>" }`, what `hone` writes; the compiler builds from the lock)
        * The native build adds -mcrtdll=ucrt for MinGW compilers that accept it (and need it: a threaded probe is linked once per build, as build-scripts/steps/mingw.py does), before the project's flags
* Every build verifies the lock: each package that comes from the cache is hashed (hone's recipe: sha256 over the files sorted by path, each as path, a 0 byte, the file's sha256, a newline; dot files count) and compared with the sha256 in packages.lock. A difference stops the build before anything is compiled: `github.com/x/y 1.2.0 is not the code this project was locked to` with help lines `the files in <folder> differ from what hone locked: someone changed them, or the download was not complete` and `run: hone install`. A lock entry without a version or without a sha256 of 64 hex digits is `packages.lock is damaged`. A linked package (packages.local) is never hashed. Cost: about 0.03 s for 20 MB (native sha256), so there is no marker file
        * A package's C++ is built as a unit of its own, with the user's C++ compiler: its sources, the glue of the native groups its own
          files declare, the project's flags and then its own; the library is named from the repository name
          (the repository name only: `yaml.dll`; two packages with the same one are an error), built in `build/native/<name>/`, put beside the program, built again only when a source,
          a header, a flag or the compiler changed, and a C++ error is reported as `in <address> <version>, native part`
```

## More lines for doc/CHANGELIST.md, "Current development", under "# Compiler"

```
        * The editor's check (`-ide`) knows packages: the files of a package are library files for it (`files[].library` is true, their
          warnings are left out like the standard library's, their errors are shown), `ide.json` lists the packages, and each file says
          which package it belongs to
        * `-watch` builds again for a change in a package that is LINKED (packages.local: the working copy) and in packages.lock /
          packages.local, and not for one in the packages cache; it no longer watches what the build itself writes in `build/`
          (`build/generated` made it build for ever), and it starts its builds on Windows when the compiler's folder has a space in its name
```

## What -ide says about packages (for the plugin)

`ide.json` (format stays 1; two additions, both always present):

```json
"packages": [
  { "address": "github.com/acme/greeter", "version": "1.0.0",
    "folder": "C:\...\linked\greeter", "linked": true }
],
"files": [
  { "path": "C:\...\linked\greeter\src\greeter.sharp", "module": "greeter", "library": true,
    "package": "github.com/acme/greeter", "size": 169, "hash": "a4a45394", ... },
  { "path": "C:\...\proj\src\main.sharp", "module": "main", "library": false, "package": null, ... }
]
```

- `packages[]`: every package of the build (those the lock lists, plus transitive ones), in the order they were found. `folder` is
  absolute, as the compiler read it (the cache folder `<cache>/<address>/<version>`, or the folder a link names); `linked` is true for a
  link (the author's working copy: edit it, and its files are what -watch watches). A project with no packages has `"packages": []`.
  At level `syntax-errors` the array is empty (nothing is known then): keep the last one.
- `files[].package`: the address of the package a file lies in, else `null`. `files[].library` is also true for such a file, so every
  place that skips library files (bodies, warnings) skips packages without a change.
- `diagnostics.json` is unchanged: a diagnostic in a package file carries that file's path (match it with `files[].package`).
  Warnings in package files are not written (counted in the "not shown" line, shown with `-wlib`); errors are.
- Default `bodies` (no bodies_for.txt) are written for the project's own files only, not for package files; a package file that is open in
  the editor is asked for in bodies_for.txt like a library file.
- A file of a package that the editor holds unsaved works like any file (`-ide` reads the editor's texts by path); not tried by hand
  beyond that.
