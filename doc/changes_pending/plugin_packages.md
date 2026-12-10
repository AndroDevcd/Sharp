# Pending changes: package support in the CLion plugin (area "plugin_packages")

Edited: `tools/clion-plugin` only: new package `sharp.ide.packages` (`PackageModel.kt`, `HoneCommand.kt`, `HoneRunner.kt`,
`SharpPackagesService.kt`, `SharpPackageLibraries.kt`, `SharpPackagesPanel.kt`, `PackagesInspection.kt`), `plugin.xml`, `sharp-json.xml`,
`inspectionDescriptions/SharpUnlockedPackage.html`, tests in `src/test/kotlin/sharp/ide/packages/`. The plugin version is not bumped (the integrator decides).

## Lines for doc/CHANGELIST.md, "Current development", under "CLion plugin"

```
        * Packages (hone): for a project with a settings.json the plugin reads `packages.lock` and `packages.local` beside it (and again whenever they or
          settings.json change, also when `hone` changed them from a terminal) and lists the folder of every locked package under External Libraries
          like the standard library: the folder a link names in packages.local, else `<cache>/<address>/<version>/` (the cache is `HONE_CACHE`, else
          `%LOCALAPPDATA%\Sharp\packages` or `~/.sharp/packages`). A package's tests and build folders are left out, as the compiler leaves them out;
          a package that is not in the cache is skipped. Completion, go to declaration, find usages and documentation for the package's names come from the
          compiler's index as before
        * A file of a package shows a banner: from the cache, `github.com/x/y 1.2.0 from the packages cache (read-only). To edit a package use: hone link
          github.com/x/y <folder>`; from a linked folder, `linked working copy of github.com/x/y`
        * New tool window "Sharp Packages": every package of the lock with its version, its status (installed, MISSING from the cache, linked to
          <folder>), who needs it (this project, or the packages whose settings.json list it) and the lowest Sharp it says it needs. Buttons: Run hone
          install (the output goes to the Run window, the panel reads again when it ends), Open in Explorer, Open settings.json
        * A balloon when a project opens, and when the lock changes, if locked packages are not in the cache: `2 packages are not installed:
          github.com/x/y 1.2.0, ...` with the action Run hone install (once per change; the same list is not said again; it goes away when everything is there).
          The `hone` that runs is the one beside the configured Sharp (`bin/hone.cmd`, `bin/hone`), else the first on the PATH; if there is none the
          plugin says so and how to install Sharp's newest build
        * settings.json: a weak warning on a line of `packages` that packages.lock does not list (`not locked: run hone install`) or lists at another version
          (`the lock has 1.2.0: run hone install`)
```

Not done: package files in the cache are not made read-only on the disk (the banner says so; the file can still be edited). The panel's
"Needed by" reads the `packages` of each package's own settings.json, so a package that came in transitively and whose folder is missing shows no needer.
