/*
 * THE INSTALLED SHARP: where the VM, the compiler and the standard library are on this machine
 *
 * A Sharp release installs into one folder (build-scripts/internal/zip-contents in the repository: win-install.cmd,
 * unix-install.sh):
 *
 *     <home>/bin/sharp(.exe)                    the VM
 *     <home>/bin/sdb(.exe)                      the debugger (sharp.ide.debug starts it)
 *     <home>/compiler/sharpc-v0.4.0             the compiler - a Sharp program the VM runs
 *     <home>/compiler/sharpc-unoptimized-v0.4.0 the same compiler built without the optimizer
 *     <home>/lib/                               the standard library
 *
 *     <home> is  %LOCALAPPDATA%\Sharp  on Windows and  ~/.sharp  elsewhere, or what SHARP_HOME names.
 *
 * Since hone keeps the versions of Sharp side by side (`hone sharp install / use`), the folder is laid out so:
 *
 *     <home>/current                            one line: the version in use (0.8.0)
 *     <home>/versions/0.8.0/sharp-vm(.exe)      that version's VM, and sdb(.exe) beside it (sharp(.exe) in a version from
 *                                               before the VM had two programs; sharp-vm-debug is what `sharp --debug` runs)
 *     <home>/versions/0.8.0/compiler/           its compilers
 *     <home>/versions/0.8.0/lib/                its standard library
 *     <home>/bin/                               the starters (sharp, sharpc, hone), which read `current`
 *
 * The plugin uses the version `current` names, as the command line does; when that file is missing or
 * names a version that is not there, the newest version installed. An installation of the first shape
 * (from before the versions) is still found.
 *
 * The plugin starts the VM on the compiler DIRECTLY - no shell, no WSL, no script - both to check the
 * program after a save and to build and run it (sharp.ide.execution). When several compilers are in
 * the folder (an update installed over an older one) the highest version is taken.
 *
 * Everything here is plain file-system code with no IDE classes, so it is tested without an IDE.
 */
package sharp.ide.toolchain

import java.nio.file.Files
import java.nio.file.Path
import java.nio.file.Paths

/** One installed Sharp. Every path uses forward slashes. */
data class SharpToolchain(
    val home: String,
    val vm: String,
    val compiler: String,
    /** The compiler built without the optimizer, when the installation has one. */
    val unoptimizedCompiler: String?,
    val library: String,
    /** The language version, read from the compiler's file name: `0.4.0`. */
    val version: String,
    /** sdb, the debugger (beside the VM), when the installation has one: releases before 0.5.6 have none. */
    val debugger: String? = null,
)

object SharpToolchains {
    private const val COMPILER_PREFIX = "sharpc-v"
    private const val UNOPTIMIZED_PREFIX = "sharpc-unoptimized-v"

    /** Where a release installs when nothing says otherwise. */
    fun defaultHome(
        environment: (String) -> String? = System::getenv,
        userHome: String = System.getProperty("user.home") ?: "",
        windows: Boolean = System.getProperty("os.name", "").lowercase().contains("win"),
    ): String {
        environment("SHARP_HOME")?.trim()?.takeIf { it.isNotEmpty() }?.let { return normalise(it) }
        if (windows) {
            val local = environment("LOCALAPPDATA")?.trim()?.takeIf { it.isNotEmpty() } ?: "$userHome/AppData/Local"
            return normalise("$local/Sharp")
        }
        return normalise("$userHome/.sharp")
    }

    /**
     * The installation in `configuredHome` (the setting; empty = the default place), or null when
     * that folder does not hold a complete one.
     */
    fun find(configuredHome: String): SharpToolchain? {
        val home = configuredHome.trim().ifEmpty { defaultHome() }
        return at(home)
    }

    /** The installation in exactly this folder, or null. */
    fun at(home: String): SharpToolchain? {
        val root = normalise(home)
        if (root.isEmpty()) return null
        versionFolderInUse(root)?.let { folder -> inFolder(root, folder, folder)?.let { return it } }
        return inFolder(root, root, "$root/bin")
    }

    /**
     * `<home>/versions/<the version in use>` of an installation that keeps its versions side by side, or null
     * when `home` is not one. The version is the one `<home>/current` names; without that file, or when it
     * names a version that is not installed, the newest folder of `versions` that holds a whole Sharp.
     */
    private fun versionFolderInUse(root: String): String? {
        val versions = Paths.get("$root/versions")
        if (!Files.isDirectory(versions)) return null
        val current = try {
            Files.readAllLines(Paths.get("$root/current")).firstOrNull()?.trim().orEmpty()
        } catch (_: java.io.IOException) {
            ""
        }
        if (current.isNotEmpty() && inFolder(root, "$root/versions/$current", "$root/versions/$current") != null) {
            return "$root/versions/$current"
        }
        val names = try {
            Files.list(versions).use { stream -> stream.filter { Files.isDirectory(it) }.map { it.fileName.toString() }.toList() }
        } catch (_: java.io.IOException) {
            return null
        }
        return names.sortedWith { a, b -> compareVersions(b, a) }
            .map { "$root/versions/$it" }
            .firstOrNull { inFolder(root, it, it) != null }
    }

    /** The Sharp whose `compiler` and `lib` are in `folder` and whose VM and debugger are in `programs`, or null when it is not whole. */
    private fun inFolder(root: String, folder: String, programs: String): SharpToolchain? {
        // (sharp-vm: the VM of a version; sharp: the VM of a version from before it had two programs, and the old flat layout's)
        val vm = listOf("$programs/sharp-vm.exe", "$programs/sharp-vm", "$programs/sharp.exe", "$programs/sharp")
            .firstOrNull { Files.isRegularFile(Paths.get(it)) } ?: return null
        val library = "$folder/lib"
        if (!Files.isDirectory(Paths.get(library))) return null
        val compilers = Paths.get("$folder/compiler")
        if (!Files.isDirectory(compilers)) return null
        val names = try {
            Files.list(compilers).use { stream -> stream.map { it.fileName.toString() }.toList() }
        } catch (_: java.io.IOException) {
            return null
        }
        val newest = names.filter { it.startsWith(COMPILER_PREFIX) }
            .maxWithOrNull { a, b -> compareVersions(a.removePrefix(COMPILER_PREFIX), b.removePrefix(COMPILER_PREFIX)) }
            ?: return null
        val version = newest.removePrefix(COMPILER_PREFIX)
        val unoptimized = "$UNOPTIMIZED_PREFIX$version".takeIf { it in names }
        return SharpToolchain(
            home = root,
            vm = vm,
            compiler = "$folder/compiler/$newest",
            unoptimizedCompiler = unoptimized?.let { "$folder/compiler/$it" },
            library = library,
            version = version,
            debugger = listOf("$programs/sdb.exe", "$programs/sdb").firstOrNull { Files.isRegularFile(Paths.get(it)) },
        )
    }

    /** The first Sharp whose compiler builds a program's tests (`-tests`) and whose std.testing runs a part of them. */
    const val FIRST_WITH_PROJECT_TESTS = "0.5.7"

    /** The first Sharp whose compiler builds for a coverage run (`-coverage-build`) and whose sdb measures one (`-coverage`). */
    const val FIRST_WITH_COVERAGE = "0.5.42"

    /** The first Sharp whose compiler reads the text of the editor before it is saved (`unsaved.txt` in the `-ide` folder, doc/ide.md 4.2). */
    const val FIRST_WITH_UNSAVED_TEXT = "0.5.15"

    /**
     * `0.4.0` against `0.10.1`: number by number, a missing number counts as 0. A part is read up to its
     * first sign that is not a digit, so the development install `0.6.1-dev` counts as 0.6.1 (it has
     * everything 0.6.1 has); a part that does not start with a digit counts as -1.
     */
    fun compareVersions(a: String, b: String): Int {
        val left = a.split('.')
        val right = b.split('.')
        for (i in 0 until maxOf(left.size, right.size)) {
            val x = left.getOrNull(i)?.let { numberOf(it) } ?: 0
            val y = right.getOrNull(i)?.let { numberOf(it) } ?: 0
            if (x != y) return x.compareTo(y)
        }
        return 0
    }

    /** `1` -> 1, `0-dev` -> 0, `12rc` -> 12, `dev` -> -1 */
    private fun numberOf(part: String): Int = part.takeWhile { it.isDigit() }.toIntOrNull() ?: -1

    /** What to tell someone whose machine has no installation in `configuredHome`. */
    fun notInstalledMessage(configuredHome: String): String {
        val home = configuredHome.trim().ifEmpty { defaultHome() }
        return "Sharp is not installed in $home. Install it from the release archive (windows/win-install.cmd or " +
            "linux/unix-install.sh inside sharp-<version>.zip), or name the folder it is in under " +
            "Settings > Languages & Frameworks > Sharp."
    }

    private fun normalise(path: String): String {
        val slashes = path.trim().replace('\\', '/')
        return if (slashes.length > 1) slashes.trimEnd('/') else slashes
    }

    @Suppress("unused")
    private fun path(text: String): Path = Paths.get(text)
}
