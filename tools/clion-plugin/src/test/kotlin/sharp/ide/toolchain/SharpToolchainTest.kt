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
}
