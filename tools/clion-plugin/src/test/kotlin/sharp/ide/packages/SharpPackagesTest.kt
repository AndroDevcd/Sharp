package sharp.ide.packages

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.file.Files

/**
 * PACKAGES WITHOUT AN IDE: what the lock, the links and the cache say, who needs a package, which are missing,
 * where hone is, and the text of the banner.
 */
class SharpPackagesTest {

    private val cache = "/cache"
    private val project = "/work/app"

    private val lock = """
        {
          "github.com/x/yaml":  { "version": "1.2.0", "sha256": "aa" },
          "github.com/x/lexer": { "version": "0.3.1", "sha256": "bb" }
        }
    """.trimIndent()

    private val settings = """{ "name": "app", "packages": { "github.com/x/yaml": "1.2.0" } }"""
    private val yamlSettings = """{ "kind": "package", "package": "github.com/x/yaml", "sharp": "0.7.0", "packages": { "github.com/x/lexer": "0.3.1" } }"""

    private fun compute(
        links: String? = null,
        there: Set<String> = setOf("/cache/github.com/x/yaml/1.2.0", "/cache/github.com/x/lexer/0.3.1"),
        lockText: String? = lock,
        settingsText: String? = settings,
    ): PackageSet = SharpPackages.compute(
        project, cache, settingsText, lockText, links,
        folderExists = { it in there },
        settingsOf = { if (it.endsWith("yaml/1.2.0") || it.endsWith("/yaml")) yamlSettings else null },
    )

    @Test
    fun theLockListsEveryPackageAndTheirFoldersAreInTheCache() {
        val set = compute()
        assertEquals(listOf("github.com/x/yaml", "github.com/x/lexer"), set.packages.map { it.address })
        val yaml = set.find("github.com/x/yaml")!!
        assertEquals("1.2.0", yaml.version)
        assertEquals("/cache/github.com/x/yaml/1.2.0", yaml.folder)
        assertEquals(PackageStatus.INSTALLED, yaml.status)
        assertEquals("0.7.0", yaml.sharpNeeded)
        assertTrue(set.notInstalled().isEmpty())
    }

    @Test
    fun aPackageThatCameInThroughAnotherIsNeededByThatOneAndNotByTheProject() {
        val set = compute()
        assertEquals(listOf(SharpPackages.THIS_PROJECT), set.find("github.com/x/yaml")!!.neededBy)
        assertEquals(listOf("github.com/x/yaml 1.2.0"), set.find("github.com/x/lexer")!!.neededBy)
    }

    @Test
    fun aMissingFolderIsReportedAndCountedAsNotInstalled() {
        val set = compute(there = setOf("/cache/github.com/x/yaml/1.2.0"))
        val lexer = set.find("github.com/x/lexer")!!
        assertEquals(PackageStatus.MISSING, lexer.status)
        assertEquals(listOf("github.com/x/lexer"), set.notInstalled().map { it.address })
        assertEquals("1 package is not installed: github.com/x/lexer 0.3.1", SharpPackages.missingText(set.notInstalled()))
    }

    @Test
    fun theMissingTextCountsAndListsAndSaysNothingWhenAllIsThere() {
        val set = compute(there = emptySet())
        assertEquals(
            "2 packages are not installed: github.com/x/yaml 1.2.0, github.com/x/lexer 0.3.1",
            SharpPackages.missingText(set.notInstalled()),
        )
        assertNull(SharpPackages.missingText(emptyList()))
    }

    @Test
    fun aLinkOverridesTheCacheFolderRelativeToTheProject() {
        val set = compute(links = """{ "github.com/x/yaml": "../yaml" }""", there = setOf("/work/yaml", "/cache/github.com/x/lexer/0.3.1"))
        val yaml = set.find("github.com/x/yaml")!!
        assertEquals("/work/yaml", yaml.folder)
        assertEquals(PackageStatus.LINKED, yaml.status)
        assertEquals("../yaml", yaml.linkedTo)
        assertTrue(yaml.isLinked)
        assertEquals("linked to ../yaml", PackageRows.statusText(yaml))
    }

    @Test
    fun anAbsoluteLinkIsTakenAsItIsAndALinkToNowhereIsNotMissingFromTheCache() {
        val set = compute(links = """{ "github.com/x/yaml": "D:/code/yaml" }""", there = setOf("/cache/github.com/x/lexer/0.3.1"))
        val yaml = set.find("github.com/x/yaml")!!
        assertEquals("D:/code/yaml", yaml.folder)
        assertEquals(PackageStatus.LINK_MISSING, yaml.status)
        assertTrue(set.notInstalled().isEmpty())   // `hone install` cannot bring a folder of yours
    }

    @Test
    fun aLinkForAPackageNobodyUsesIsIgnored() {
        val set = compute(links = """{ "github.com/other/thing": "../thing" }""")
        assertNull(set.find("github.com/other/thing"))
    }

    @Test
    fun aPackageOfSettingsThatTheLockLacksIsUsedAtItsVersionAndMarkedNotLocked() {
        val set = compute(lockText = null, there = setOf("/cache/github.com/x/yaml/1.2.0"))
        val yaml = set.find("github.com/x/yaml")!!
        assertFalse(yaml.locked)
        assertEquals("1.2.0", yaml.version)
        assertEquals("installed (not locked)", PackageRows.statusText(yaml))
    }

    @Test
    fun addressesAreLowerCaseAndBrokenFilesListNothing() {
        assertEquals(mapOf("github.com/x/yaml" to "1.0.0"), SharpPackages.parseLock("""{ "github.com/X/Yaml": { "version": "1.0.0" } }"""))
        assertTrue(SharpPackages.parseLock("{ not json").isEmpty())
        assertTrue(SharpPackages.parseLock("").isEmpty())
        assertTrue(SharpPackages.parseLinks(null).isEmpty())
        assertEquals(mapOf("github.com/x/yaml" to "1.2.0"), SharpPackages.parseWanted(settings))
    }

    @Test
    fun theCacheRootFollowsHoneCacheThenTheSystem() {
        assertEquals("D:/hc", SharpPackages.cacheRoot({ if (it == "HONE_CACHE") "D:\\hc\\" else null }, true, "C:/Users/me"))
        assertEquals(
            "C:/Users/me/AppData/Local/Sharp/packages",
            SharpPackages.cacheRoot({ if (it == "LOCALAPPDATA") "C:\\Users\\me\\AppData\\Local" else null }, true, "C:/Users/me"),
        )
        assertEquals("/home/me/.sharp/packages", SharpPackages.cacheRoot({ null }, false, "/home/me"))
        assertEquals("/h/.sharp/packages", SharpPackages.cacheRoot({ if (it == "HOME") "/h" else null }, false, "/home/me"))
    }

    @Test
    fun readingFromTheDiskFindsTheLockLinksAndCacheTogether() {
        val root = Files.createTempDirectory("sharp-packages").toFile().canonicalFile
        try {
            val cacheFolder = root.resolve("cache")
            cacheFolder.resolve("github.com/x/yaml/1.2.0").mkdirs()
            cacheFolder.resolve("github.com/x/yaml/1.2.0/settings.json").writeText(yamlSettings)
            val app = root.resolve("app").also { it.mkdirs() }
            app.resolve("settings.json").writeText(settings)
            app.resolve("packages.lock").writeText(lock)
            val set = SharpPackages.read(app.path, cacheFolder.path)
            assertEquals(PackageStatus.INSTALLED, set.find("github.com/x/yaml")!!.status)
            assertEquals("0.7.0", set.find("github.com/x/yaml")!!.sharpNeeded)
            assertEquals(PackageStatus.MISSING, set.find("github.com/x/lexer")!!.status)
            // a link makes lexer come from a folder of its own
            root.resolve("lexer").mkdirs()
            app.resolve("packages.local").writeText("""{ "github.com/x/lexer": "../lexer" }""")
            val linked = SharpPackages.read(app.path, cacheFolder.path)
            assertEquals(PackageStatus.LINKED, linked.find("github.com/x/lexer")!!.status)
            assertEquals(SharpPackages.normalise(root.resolve("lexer").path), linked.find("github.com/x/lexer")!!.folder)
        } finally {
            root.deleteRecursively()
        }
    }

    // ------------------------------------------------------------------ hone

    @Test
    fun honeBesideSharpIsPreferredThenThePath() {
        val have = setOf("C:/Sharp/bin/hone.cmd", "C:/tools/hone.cmd")
        assertEquals("C:/Sharp/bin/hone.cmd", HoneCommand.find("C:\\Sharp", true, "C:\\tools;C:\\x", { it in have }))
        assertEquals("C:/tools/hone.cmd", HoneCommand.find("C:/Other", true, "C:\\x;C:\\tools", { it in have }))
        assertEquals("/usr/bin/hone", HoneCommand.find(null, false, "/opt:/usr/bin", { it == "/usr/bin/hone" }))
        assertEquals("/home/me/.sharp/bin/hone", HoneCommand.find("/home/me/.sharp", false, "/opt", { it == "/home/me/.sharp/bin/hone" }))
        assertNull(HoneCommand.find("C:/Sharp", true, "C:/x", { false }))
        assertTrue(HoneCommand.notFoundText().contains("newest build"))
    }

    @Test
    fun aCmdFileRunsThroughCmdExe() {
        assertEquals(listOf("cmd.exe", "/c", "C:\\Sharp\\bin\\hone.cmd", "install"), HoneCommand.commandLine("C:/Sharp/bin/hone.cmd", listOf("install")))
        assertEquals(listOf("/usr/bin/hone", "install"), HoneCommand.commandLine("/usr/bin/hone", listOf("install")))
    }

    // ------------------------------------------------------------------ the banner

    @Test
    fun aFileInTheCacheIsReadOnlyWithTheHoneLinkAdvice() {
        val text = SharpPackages.bannerFor("/cache/github.com/x/yaml/1.2.0/src/yaml.sharp", emptyList(), cache, false)
        assertEquals(
            "github.com/x/yaml 1.2.0 from the packages cache (read-only). To edit a package use: hone link github.com/x/yaml <folder>",
            text,
        )
    }

    @Test
    fun aFileOfALinkedFolderIsAnEditableWorkingCopy() {
        val set = compute(links = """{ "github.com/x/yaml": "../yaml" }""", there = setOf("/work/yaml"))
        assertEquals("linked working copy of github.com/x/yaml", SharpPackages.bannerFor("/work/yaml/src/a.sharp", listOf(set), cache, false))
    }

    @Test
    fun otherFilesGetNoBannerAndWindowsIgnoresTheCaseOfTheDrive() {
        assertNull(SharpPackages.bannerFor("/work/app/src/main.sharp", listOf(compute()), cache, false))
        assertNull(SharpPackages.bannerFor("/cache/github.com/x/yaml", emptyList(), cache, false))
        assertTrue(SharpPackages.bannerFor("c:/Cache/github.com/x/yaml/1.2.0/a.sharp", emptyList(), "C:/cache", true)!!.contains("read-only"))
    }

    @Test
    fun theLockCheckOfSettingsWarnsAboutAMissingOrDifferentVersion() {
        val locked = SharpPackages.parseLock(lock)
        assertNull(PackageChecks.problemFor("github.com/x/yaml", "1.2.0", locked))
        assertEquals("not locked: run hone install", PackageChecks.problemFor("github.com/x/new", "1.0.0", locked))
        assertEquals("the lock has 1.2.0: run hone install", PackageChecks.problemFor("github.com/x/yaml", "1.3.0", locked))
    }
}
