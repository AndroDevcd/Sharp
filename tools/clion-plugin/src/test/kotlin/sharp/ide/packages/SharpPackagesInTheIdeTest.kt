package sharp.ide.packages

import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.newvfs.impl.VfsRootAccess
import com.intellij.testFramework.fixtures.BasePlatformTestCase
import java.io.File
import java.nio.file.Files

/**
 * PACKAGES INSIDE THE IDE: the library roots that result, and the inspection on settings.json.
 * (The panel, the notification balloon and the Run window are not driven here.)
 */
class SharpPackagesInTheIdeTest : BasePlatformTestCase() {
    private lateinit var root: File

    override fun setUp() {
        super.setUp()
        root = Files.createTempDirectory("sharp-packages-ide").toFile().canonicalFile
        VfsRootAccess.allowRootAccess(testRootDisposable, root.path)
    }

    override fun tearDown() {
        try {
            root.deleteRecursively()
        } finally {
            super.tearDown()
        }
    }

    private fun folder(path: String): File = root.resolve(path).also { it.mkdirs() }

    fun testEveryPackageThatIsThereBecomesALibraryWithItsFolderAsSourceRoot() {
        val yaml = folder("cache/github.com/x/yaml/1.2.0")
        yaml.resolve("yaml.sharp").writeText("mod yaml;\n")
        folder("cache/github.com/x/yaml/1.2.0/tests")
        folder("cache/github.com/x/yaml/1.2.0/build")
        val linked = folder("lexer")
        linked.resolve("lexer.sharp").writeText("mod lexer;\n")
        LocalFileSystem.getInstance().refreshAndFindFileByIoFile(root)
        val app = folder("app")
        val cache = root.resolve("cache").path
        app.resolve("settings.json").writeText("""{ "packages": { "github.com/x/yaml": "1.2.0" } }""")
        app.resolve("packages.lock").writeText(
            """{ "github.com/x/yaml": {"version":"1.2.0"}, "github.com/x/lexer": {"version":"0.3.1"}, "github.com/x/gone": {"version":"2.0.0"} }""",
        )
        app.resolve("packages.local").writeText("""{ "github.com/x/lexer": "../lexer" }""")

        val set = SharpPackages.read(app.path, cache)
        val libraries = SharpPackageLibraryRootsProvider.librariesOf(listOf(set), project.basePath)

        // yaml (cache) and lexer (link); gone is not in the cache and is skipped
        assertEquals(listOf("github.com/x/yaml", "github.com/x/lexer"), libraries.map { it.address })
        val yamlLibrary = libraries[0]
        assertEquals("github.com/x/yaml 1.2.0", yamlLibrary.presentableText)
        assertNotNull(yamlLibrary.sourceRoots.single().findChild("yaml.sharp"))
        // the compiler leaves a package's tests and build folders out; so does the library
        assertEquals(setOf("tests", "build"), yamlLibrary.excludedRoots.map { it.name }.toSet())
        assertNotNull(libraries[1].sourceRoots.single().findChild("lexer.sharp"))
    }

    fun testTheSameFolderGivesEqualLibraries() {
        folder("cache/github.com/x/yaml/1.2.0")
        LocalFileSystem.getInstance().refreshAndFindFileByIoFile(root)
        val app = folder("app")
        app.resolve("packages.lock").writeText("""{ "github.com/x/yaml": {"version":"1.2.0"} }""")
        val set = SharpPackages.read(app.path, root.resolve("cache").path)
        val first = SharpPackageLibraryRootsProvider.librariesOf(listOf(set), null).single()
        val second = SharpPackageLibraryRootsProvider.librariesOf(listOf(set), null).single()
        assertEquals(first, second)
        assertEquals(first.hashCode(), second.hashCode())
    }

    fun testSettingsJsonWarnsAboutAPackageTheLockDoesNotHaveOrHasAtAnotherVersion() {
        myFixture.enableInspections(SharpUnlockedPackageInspection())
        myFixture.addFileToProject(
            "packages.lock",
            """{ "github.com/x/yaml": { "version": "1.2.0", "sha256": "aa" } }""",
        )
        myFixture.configureByText(
            "settings.json",
            """
            {
              "name": "app",
              "packages": {
                "github.com/x/yaml": "1.3.0",
                "github.com/x/new": "1.0.0",
                "github.com/x/ok": "1.0.0"
              }
            }
            """.trimIndent(),
        )
        val messages = myFixture.doHighlighting().mapNotNull { it.description }
        assertTrue(messages.toString(), messages.contains("the lock has 1.2.0: run hone install"))
        // yaml (another version), new and ok (neither is in the lock)
        assertEquals(3, messages.count { it.endsWith("run hone install") })
    }
}
