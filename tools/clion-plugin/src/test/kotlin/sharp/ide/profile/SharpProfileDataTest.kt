package sharp.ide.profile

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The VM's profile file, read (SharpProfileData.kt). */
class SharpProfileDataTest {
    private val text = listOf(
        "sharp-profile\t1",
        "clock_ns\t10657123\ttimed_ns\t4216082\tthreads\t2\tcall_cost_ns\t14\tcollections\t3\tcollector_ns\t1500000",
        "4020241\t4020241\t1\t0\t6\t/home/me/shop/main.sharp\tmain#work",
        "73634\t4216082\t1200000\t250\t31\tC:\\lib\\platform.sharp\tplatform.kernel#platform.srt_init",
        "500\t500\t2\t0\t0\t\t\"the router\"",
    ).joinToString("\n") + "\n"

    @Test
    fun theRowsAndTheHeadingAreRead() {
        val data = ProfileData.parse(text)
        assertNotNull(data)
        data!!
        assertEquals(3, data.rows.size)
        assertEquals(2, data.threads)
        assertEquals(3L, data.collections)
        assertEquals(4216082.0, data.timedNanos, 0.0)

        val first = data.rows[0]
        assertEquals("main#work", first.name)
        assertEquals(4020241.0, first.ownNanos, 0.0)
        assertEquals(1L, first.calls)
        assertEquals(6, first.line)
        assertEquals("/home/me/shop/main.sharp", first.file)
        assertEquals("main.sharp:6", first.placeText)
        assertEquals(95.4, data.ownPercent(first), 0.05)
    }

    @Test
    fun aWindowsPathIsReadWithForwardSlashes() {
        val row = ProfileData.parse(text)!!.rows[1]
        assertEquals("C:/lib/platform.sharp", row.file)
        assertEquals("platform.sharp:31", row.placeText)
        assertEquals(1200000L, row.calls)
        assertEquals(250.0, row.waitedNanos, 0.0)
        assertEquals(73634.0 / 1200000, row.ownNanosACall, 1e-9)
    }

    @Test
    fun aNameThatIsNoFunctionHasNoPlace() {
        val row = ProfileData.parse(text)!!.rows[2]
        assertEquals("\"the router\"", row.name)
        assertFalse(row.hasPlace)
        assertEquals("", row.placeText)
    }

    @Test
    fun theSummarySaysTheClockTheThreadsAndTheCollector() {
        val summary = ProfileData.parse(text)!!.summary
        assertTrue(summary, summary.startsWith("0.011 s on the clock, 0.004 s timed in 3 functions on 2 threads"))
        assertTrue(summary, summary.contains("timing a call costs 14 ns"))
        assertTrue(summary, summary.contains("the collector ran 3 times (1.500 ms)"))
    }

    @Test
    fun whatIsNoProfileIsNotRead() {
        assertNull(ProfileData.parse(""))
        assertNull(ProfileData.parse("own ms   own %\n4.0 95%\n"))
        assertNull(ProfileData.parse("sharp-profile\t2\nclock_ns\t1\n"))
    }

    @Test
    fun aBrokenRowIsLeftOutAndTheRestIsKept() {
        val data = ProfileData.parse("sharp-profile\t1\nclock_ns\t5\n1\t2\t3\n10\t20\t1\t0\t4\ta.sharp\tapp#f\n")!!
        assertEquals(1, data.rows.size)
        assertEquals("app#f", data.rows[0].name)
        assertEquals(10.0, data.timedNanos, 0.0)      // (no timed_ns in the heading: the sum of the rows)
    }

    @Test
    fun theNumbersAreWrittenAsTheConsoleWritesThem() {
        assertEquals("1,234,567", ProfileData.grouped(1234567))
        assertEquals("53.1%", ProfileData.percentText(53.14))
        assertEquals("611.204", ProfileData.milliseconds(611204000.0))
    }

    @Test
    fun onlyProfileMarkedInTheOptionsTimesMarksOnly() {
        assertTrue(SharpProfile.timesMarksOnly(listOf("-p", "-profile", "marked")))
        assertFalse(SharpProfile.timesMarksOnly(listOf("-p", "-profile")))
        assertFalse(SharpProfile.timesMarksOnly(listOf("-profile", "-O")))
        assertFalse(SharpProfile.timesMarksOnly(listOf("-profile", "all")))
        assertFalse(SharpProfile.timesMarksOnly(listOf("-O")))
    }

    @Test
    fun whatARunTimesIsDecidedByTheOptionsThenTheTickThenTheProject() {
        assertEquals(SharpProfile.Mode.NONE, SharpProfile.modeOf(listOf("-O"), false, null))
        assertEquals(SharpProfile.Mode.ALL, SharpProfile.modeOf(listOf("-O"), true, null))
        assertEquals(SharpProfile.Mode.ALL, SharpProfile.modeOf(emptyList(), false, "all"))
        assertEquals(SharpProfile.Mode.MARKED, SharpProfile.modeOf(emptyList(), false, "marked"))
        assertEquals(SharpProfile.Mode.NONE, SharpProfile.modeOf(emptyList(), false, "off"))
        // the tick over the project's "marked"; the options over both
        assertEquals(SharpProfile.Mode.ALL, SharpProfile.modeOf(emptyList(), true, "marked"))
        assertEquals(SharpProfile.Mode.MARKED, SharpProfile.modeOf(listOf("-profile", "marked"), true, "all"))
        assertEquals(SharpProfile.Mode.ALL, SharpProfile.modeOf(listOf("-profile"), false, "marked"))
        assertEquals(SharpProfile.Mode.ALL, SharpProfile.modeOf(listOf("-profile", "all"), false, "marked"))
    }

    @Test
    fun profileAllUnlessTheOptionsSayProfileThemselves() {
        assertEquals(listOf("-O", "-profile", "all"), SharpProfile.compilerOptions(listOf("-O")))
        assertEquals(listOf("-profile", "-O"), SharpProfile.compilerOptions(listOf("-profile", "-O")))
        assertEquals(listOf("-profile", "all"), SharpProfile.compilerOptions(listOf("-profile", "all")))
    }
}
