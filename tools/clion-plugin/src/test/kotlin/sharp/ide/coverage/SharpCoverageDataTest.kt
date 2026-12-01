package sharp.ide.coverage

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test

/** What the plugin reads from a coverage run's lcov.info: the files, their lines, the words shown. */
class SharpCoverageDataTest {
    private val report = """
        TN:
        SF:src/main.sharp
        FN:5,main#greeting
        FNDA:1,main#greeting
        DA:5,1
        DA:9,0
        LF:2
        LH:1
        end_of_record
        TN:
        SF:src/till.sharp
        DA:4,2
        DA:9,3
        DA:10,0
        DA:12,3
        DA:28,0
        DA:29,0
        DA:30,0
        DA:36,0
        end_of_record
    """.trimIndent()

    @Test
    fun theFilesAndTheirLinesAreRead() {
        val data = CoverageData.parse(report, "C:\\work\\shop\\")
        assertEquals(listOf("src/main.sharp", "src/till.sharp"), data.files.map { it.shown })
        assertEquals("C:/work/shop/src/till.sharp", data.files[1].path)
        assertEquals(8, data.files[1].total)
        assertEquals(3, data.files[1].ran)
        assertEquals(5, data.files[1].missed)
        assertEquals(10, data.total)
        assertEquals(4, data.ran)
        assertEquals("40% of lines (4 of 10) in 2 files", data.summary)
    }

    @Test
    fun aRunOfMissedLinesGoesOnOverLinesWithoutCode() {
        val till = CoverageData.parse(report, "/work/shop").files[1]
        // 28, 29, 30 and 36 did not run, and nothing between them has code that ran
        assertEquals("10, 28-36", till.missedText())
        assertEquals(10, till.firstMissed)
        assertEquals("10, ...", till.missedText(most = 1))
    }

    @Test
    fun aFileIsFoundByItsWholePathWhateverTheSlashesAndCase() {
        val data = CoverageData.parse(report, "C:/work/shop")
        assertNotNull(data.fileAt("c:\\work\\shop\\src\\till.sharp"))
        assertNull(data.fileAt("C:/work/shop/tests/till_tests.sharp"))
    }

    @Test
    fun aFileBesideTheProjectIsFoundToo() {
        // a folder the project adds with "extern_lib": the report names it from the project's folder, with `../`
        val data = CoverageData.parse("SF:../common/util/logger.sharp\nDA:3,1\nend_of_record\n", "C:/work/v2/controller")
        assertEquals("C:/work/v2/common/util/logger.sharp", data.files[0].path)
        assertNotNull(data.fileAt("C:\\work\\v2\\common\\util\\logger.sharp"))
    }

    @Test
    fun aPercentageIsCutNotRoundedUp() {
        assertEquals("100%", CoverageData.percentText(100.0))
        assertEquals("99.9%", CoverageData.percentText(99.96))
        assertEquals("55.5%", CoverageData.percentText(55.5555))
        assertEquals("50%", CoverageData.percentText(50.0))
    }

    @Test
    fun aFileWhereEveryLineRanHasNothingMissed() {
        val data = CoverageData.parse("SF:/abs/one.sharp\nDA:1,4\nDA:2,1\nend_of_record\n", "/work/shop")
        assertEquals("/abs/one.sharp", data.files[0].path)
        assertEquals("", data.files[0].missedText())
        assertNull(data.files[0].firstMissed)
        assertEquals("100% of lines (2 of 2) in 1 file", data.summary)
    }
}
