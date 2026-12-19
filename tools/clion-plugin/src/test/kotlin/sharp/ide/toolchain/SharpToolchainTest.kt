package sharp.ide.toolchain

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.file.Files

/**
 * WHICH SHARP IS INSTALLED, AND WHAT IT CAN DO: versions are compared number by number, and the
 * development install (`0.6.1-dev`, `bash build-scripts/build.sh install`) counts as the version it
 * is the development of - else the editor would treat the newest Sharp as one from before it.
 */
class SharpToolchainTest {
    @Test
    fun versionsAreComparedNumberByNumber() {
        assertTrue(SharpToolchains.compareVersions("0.10.1", "0.4.0") > 0)
        assertTrue(SharpToolchains.compareVersions("0.5.7", "0.5.42") < 0)
        assertEquals(0, SharpToolchains.compareVersions("0.6", "0.6.0"))
        assertEquals(0, SharpToolchains.compareVersions("0.6.1", "0.6.1"))
    }

    @Test
    fun aDevelopmentInstallCountsAsTheVersionItIsTheDevelopmentOf() {
        assertEquals(0, SharpToolchains.compareVersions("0.6.1-dev", "0.6.1"))
        assertTrue(SharpToolchains.compareVersions("0.6.0-dev", "0.6.1") < 0)
        assertTrue(SharpToolchains.compareVersions("0.6.2-dev", "0.6.1") > 0)
        // a part that is no number at all still sorts below every number
        assertTrue(SharpToolchains.compareVersions("0.dev.1", "0.0.1") < 0)
    }

    @Test
    fun theNewestCompilerOfAnInstallationIsTakenAndItsVersionReadFromItsName() {
        val home = Files.createTempDirectory("sharp-home").toFile()
        try {
            home.resolve("bin").mkdirs()
            home.resolve("bin/sharp").writeText("")
            home.resolve("lib").mkdirs()
            home.resolve("compiler").mkdirs()
            home.resolve("compiler/sharpc-v0.6.0").writeText("")
            home.resolve("compiler/sharpc-v0.6.1-dev").writeText("")
            val found = SharpToolchains.at(home.path)!!
            assertEquals("0.6.1-dev", found.version)
        } finally {
            home.deleteRecursively()
        }
    }

    /** An installation that keeps its versions side by side (hone): `<home>/versions/<v>/` and `<home>/current`. */
    private fun withVersions(current: String?, vararg versions: String, check: (java.io.File) -> Unit) {
        val home = Files.createTempDirectory("sharp-home").toFile()
        try {
            home.resolve("bin").mkdirs()
            home.resolve("bin/sharp").writeText("")
            for (v in versions) {
                val folder = home.resolve("versions/$v")
                folder.resolve("lib").mkdirs()
                folder.resolve("compiler").mkdirs()
                folder.resolve("compiler/sharpc-v$v").writeText("")
                folder.resolve("sharp").writeText("")
                folder.resolve("sdb").writeText("")
            }
            if (current != null) home.resolve("current").writeText(current + "\n")
            check(home)
        } finally {
            home.deleteRecursively()
        }
    }

    @Test
    fun ofVersionsSideBySideTheOneInUseIsTaken() {
        withVersions("0.7.8", "0.7.8", "0.8.0") { home ->
            val root = home.path.replace('\\', '/')
            val found = SharpToolchains.at(home.path)!!
            assertEquals("0.7.8", found.version)
            assertEquals("the install folder, where hone is", root, found.home)
            assertEquals("$root/versions/0.7.8/sharp", found.vm)
            assertEquals("$root/versions/0.7.8/compiler/sharpc-v0.7.8", found.compiler)
            assertEquals("$root/versions/0.7.8/lib", found.library)
            assertEquals("$root/versions/0.7.8/sdb", found.debugger)
        }
    }

    @Test
    fun withNoVersionInUseTheNewestInstalledIsTaken() {
        withVersions(null, "0.7.8", "0.10.0", "0.8.0") { home ->
            assertEquals("no `current` file", "0.10.0", SharpToolchains.at(home.path)!!.version)
        }
        withVersions("0.9.9", "0.7.8", "0.8.0") { home ->
            assertEquals("`current` names a version that is not installed", "0.8.0", SharpToolchains.at(home.path)!!.version)
        }
    }
}
