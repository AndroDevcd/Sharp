/*
 * PACKAGES: what a Sharp project's lock, links and cache say - no IDE classes, tested without an IDE
 *
 * `hone` (doc/HONE.md) keeps three things beside a project's settings.json:
 *
 *     packages.lock    { "github.com/x/yaml": { "version": "1.2.0", "sha256": "..." } }   everything the build uses
 *     packages.local   { "github.com/x/yaml": "../yaml" }                                  links: use this folder instead
 *     settings.json    "packages": { "github.com/x/yaml": "1.2.0" }                        what the project asked for
 *
 * and downloads each package once per machine into  <cache>/<address>/<version>/  where the cache is
 * HONE_CACHE, else %LOCALAPPDATA%\Sharp\packages (Windows) or ~/.sharp/packages. The compiler reads the same
 * files (compiler/packages.sharp); this file reads them for the editor, with the compiler's rules:
 *
 *   - the folder of a package is the link's folder (relative to the project, or absolute) when it is listed,
 *     else the cache folder of the locked version;
 *   - a package settings.json lists but the lock does not is used all the same, at the version settings.json says
 *     (the compiler does that too; here it is marked "not locked");
 *   - addresses are lower case.
 */
package sharp.ide.packages

import com.google.gson.JsonObject
import com.google.gson.JsonParser
import java.nio.file.Files
import java.nio.file.Paths

enum class PackageStatus {
    /** its folder is there (in the cache) */
    INSTALLED,
    /** its folder is not in the cache: `hone install` brings it */
    MISSING,
    /** a link names a folder that is there */
    LINKED,
    /** a link names a folder that is not there */
    LINK_MISSING,
}

data class PackageInfo(
    val address: String,
    /** The locked version; the version of the linked folder's settings.json for a link the lock does not list; "" when nothing says. */
    val version: String,
    /** Where its files are (forward slashes), whether or not that folder exists. */
    val folder: String,
    val status: PackageStatus,
    /** The folder a link names, as written; null for a package from the cache. */
    val linkedTo: String?,
    /** Who asks for it: "this project" and `address version` of every package whose settings.json lists it. Empty: nobody says. */
    val neededBy: List<String>,
    /** The lowest Sharp version the package says it needs (its `sharp` setting), if it says. */
    val sharpNeeded: String?,
    /** false: settings.json lists it, the lock does not. */
    val locked: Boolean,
    /** Folders of the package the compiler leaves out (its tests, its build folder), relative to `folder`. */
    val leftOut: List<String> = emptyList(),
) {
    val isLinked: Boolean get() = linkedTo != null
    val isThere: Boolean get() = status == PackageStatus.INSTALLED || status == PackageStatus.LINKED
}

/** The packages of one Sharp project (the folder of its settings.json). */
data class PackageSet(val projectFolder: String, val packages: List<PackageInfo>) {
    /** Packages whose folder is missing from the cache (a missing link folder is not one: `hone install` cannot bring it). */
    fun notInstalled(): List<PackageInfo> = packages.filter { it.status == PackageStatus.MISSING }

    fun find(address: String): PackageInfo? = packages.firstOrNull { it.address == address.lowercase() }
}

object SharpPackages {
    const val LOCK = "packages.lock"
    const val LOCAL = "packages.local"
    const val SETTINGS = "settings.json"
    const val THIS_PROJECT = "this project"

    // ------------------------------------------------------------------ where the cache is

    fun cacheRoot(
        environment: (String) -> String? = System::getenv,
        windows: Boolean = System.getProperty("os.name", "").lowercase().contains("win"),
        userHome: String = System.getProperty("user.home") ?: "",
    ): String {
        environment("HONE_CACHE")?.trim()?.takeIf { it.isNotEmpty() }?.let { return normalise(it) }
        if (windows) {
            environment("LOCALAPPDATA")?.trim()?.takeIf { it.isNotEmpty() }?.let { return normalise("$it/Sharp/packages") }
        }
        val home = environment("HOME")?.trim()?.takeIf { it.isNotEmpty() }
            ?: environment("USERPROFILE")?.trim()?.takeIf { it.isNotEmpty() }
            ?: userHome
        return normalise("$home/.sharp/packages")
    }

    // ------------------------------------------------------------------ the three files, as text

    private fun objectOf(text: String?): JsonObject? {
        if (text == null || text.isBlank()) return null
        return try {
            JsonParser.parseString(text).takeIf { it.isJsonObject }?.asJsonObject
        } catch (_: Exception) {
            null
        }
    }

    /** `packages.lock`: address (lower case) to version, in file order. A broken file lists nothing. */
    fun parseLock(text: String?): LinkedHashMap<String, String> {
        val found = LinkedHashMap<String, String>()
        val json = objectOf(text) ?: return found
        for ((address, entry) in json.entrySet()) {
            val version = when {
                entry.isJsonObject -> entry.asJsonObject.get("version")?.takeIf { it.isJsonPrimitive }?.asString ?: ""
                entry.isJsonPrimitive -> entry.asString
                else -> ""
            }
            found[address.lowercase()] = version
        }
        return found
    }

    /** `packages.local`: address (lower case) to the folder as written. */
    fun parseLinks(text: String?): Map<String, String> {
        val found = LinkedHashMap<String, String>()
        val json = objectOf(text) ?: return found
        for ((address, place) in json.entrySet()) {
            if (place.isJsonPrimitive && place.asJsonPrimitive.isString) found[address.lowercase()] = place.asString
        }
        return found
    }

    /** The `packages` of a settings.json: address (lower case) to the version written. */
    fun parseWanted(settingsText: String?): Map<String, String> {
        val packages = objectOf(settingsText)?.get("packages")?.takeIf { it.isJsonObject }?.asJsonObject ?: return emptyMap()
        val found = LinkedHashMap<String, String>()
        for ((address, version) in packages.entrySet()) {
            found[address.lowercase()] = if (version.isJsonPrimitive) version.asString else ""
        }
        return found
    }

    private fun stringSetting(settingsText: String?, name: String): String? =
        objectOf(settingsText)?.get(name)?.takeIf { it.isJsonPrimitive && it.asJsonPrimitive.isString }?.asString?.trim()?.takeIf { it.isNotEmpty() }

    // ------------------------------------------------------------------ reading a project

    /**
     * The packages of the project in `projectFolder`, from the files on the disk. `cache` is the packages
     * cache folder ([cacheRoot]). Nothing here needs the network or the compiler.
     */
    fun read(projectFolder: String, cache: String = cacheRoot()): PackageSet {
        val root = normalise(projectFolder)
        fun text(path: String): String? = try {
            val p = Paths.get(path)
            if (Files.isRegularFile(p) && Files.size(p) < 5_000_000) String(Files.readAllBytes(p), Charsets.UTF_8) else null
        } catch (_: java.io.IOException) {
            null
        }
        return compute(
            root, cache, text("$root/$SETTINGS"), text("$root/$LOCK"), text("$root/$LOCAL"),
            folderExists = { Files.isDirectory(Paths.get(it)) },
            settingsOf = { folder -> text("$folder/$SETTINGS") },
        )
    }

    /** The same from the texts; `folderExists` and `settingsOf` stand for the disk. Pure. */
    fun compute(
        projectFolder: String,
        cache: String,
        projectSettings: String?,
        lockText: String?,
        linksText: String?,
        folderExists: (String) -> Boolean,
        settingsOf: (String) -> String?,
    ): PackageSet {
        val root = normalise(projectFolder)
        val locked = parseLock(lockText)
        val wanted = parseWanted(projectSettings)
        val links = parseLinks(linksText)

        // the order of the compiler: the lock first, then what settings.json lists that the lock does not
        val order = LinkedHashMap<String, String>()
        order.putAll(locked)
        for ((address, version) in wanted) if (address !in order) order[address] = version

        val drafts = ArrayList<Draft>()
        for ((address, askedVersion) in order) {
            val link = links[address]
            val folder = if (link != null) linkFolder(root, link) else normalise("$cache/$address/$askedVersion")
            val there = folderExists(folder)
            val packageSettings = if (there) settingsOf(folder) else null
            var version = askedVersion
            if (version.isEmpty() && link != null) version = stringSetting(packageSettings, "version") ?: ""
            val status = when {
                link != null -> if (there) PackageStatus.LINKED else PackageStatus.LINK_MISSING
                there -> PackageStatus.INSTALLED
                else -> PackageStatus.MISSING
            }
            val testsFolder = stringSetting(packageSettings, "tests_folder") ?: "tests"
            drafts.add(
                Draft(
                    PackageInfo(
                        address = address, version = version, folder = folder, status = status, linkedTo = link,
                        neededBy = emptyList(), sharpNeeded = stringSetting(packageSettings, "sharp"),
                        locked = address in locked, leftOut = listOf(normalise(testsFolder), "build").distinct(),
                    ),
                    wantedByIt = parseWanted(packageSettings).keys,
                ),
            )
        }

        val infos = drafts.map { draft ->
            val needers = ArrayList<String>()
            if (draft.info.address in wanted) needers.add(THIS_PROJECT)
            for (other in drafts) {
                if (other !== draft && draft.info.address in other.wantedByIt) {
                    needers.add((other.info.address + " " + other.info.version).trim())
                }
            }
            draft.info.copy(neededBy = needers)
        }
        return PackageSet(root, infos)
    }

    private class Draft(val info: PackageInfo, val wantedByIt: Set<String>)

    /** The folder a link names: absolute as it is, relative from the project (the compiler's rule). */
    fun linkFolder(projectFolder: String, written: String): String {
        val clean = normalise(written)
        val absolute = clean.startsWith("/") || (clean.length >= 2 && clean[1] == ':')
        return if (absolute) clean else normalise(Paths.get("$projectFolder/$clean").normalize().toString())
    }

    // ------------------------------------------------------------------ the editor banner

    /**
     * The text of the banner over a file that belongs to a package, or null. `path` is the file's path.
     * A file under a linked folder says it is a linked working copy; a file under the cache is read-only.
     * Cache files are recognised by their place alone (`<cache>/github.com/<owner>/<repo>/<version>/...`),
     * so a package of another project, or one nobody locks any more, is recognised as well.
     */
    fun bannerFor(path: String, sets: List<PackageSet>, cache: String = cacheRoot(), windows: Boolean = isWindows()): String? {
        val file = key(path, windows)
        for (set in sets) {
            for (info in set.packages) {
                if (info.isLinked && under(file, key(info.folder, windows))) return linkedText(info.address)
            }
        }
        val prefix = key(cache, windows) + "/"
        if (!file.startsWith(prefix)) return null
        val parts = normalise(path).substring(prefix.length).split('/')
        // address (github.com/owner/repo) + version + at least one name
        if (parts.size < 5) return null
        val address = parts.subList(0, 3).joinToString("/")
        val version = parts[3]
        return cacheText(address, version)
    }

    fun cacheText(address: String, version: String): String =
        "$address $version from the packages cache (read-only). To edit a package use: hone link $address <folder>"

    fun linkedText(address: String): String = "linked working copy of $address"

    // ------------------------------------------------------------------ the notification

    /** `N packages are not installed: a 1.2.0, b 2.0.0`; null when none is missing. */
    fun missingText(missing: List<PackageInfo>): String? {
        if (missing.isEmpty()) return null
        val list = missing.joinToString(", ") { (it.address + " " + it.version).trim() }
        return if (missing.size == 1) "1 package is not installed: $list" else "${missing.size} packages are not installed: $list"
    }

    // ------------------------------------------------------------------ small helpers

    fun normalise(path: String): String {
        val slashes = path.trim().replace('\\', '/')
        return if (slashes.length > 1) slashes.trimEnd('/') else slashes
    }

    private fun isWindows() = System.getProperty("os.name", "").lowercase().contains("win")

    /** Paths are compared in lower case on Windows, which does not tell `C:` from `c:`. */
    private fun key(path: String, windows: Boolean): String = normalise(path).let { if (windows) it.lowercase() else it }

    private fun under(file: String, folder: String): Boolean = file == folder || file.startsWith("$folder/")
}
