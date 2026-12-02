package sharp.ide.inheritance

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.ClassInfo
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * FROM AN INTERFACE DOWN TO WHAT IMPLEMENTS IT, AND BACK UP - WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/wiring/source.sharp`: an interface
 * `clock` with three classes below it (one writes both functions, one writes one, one none), and a
 * class `shape` with two classes based on it.
 */
class InheritanceLinksTest {
    private lateinit var temp: Path
    private lateinit var parts: IndexFixture.Loaded
    private val saved: String get() = parts.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-inheritance")
        parts = IndexFixture("wiring").load(temp, "/work/parts.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    private fun classNamed(name: String): ClassInfo = parts.index.classesById["parts#$name"]!!

    /** The mark on the name that starts at this text of the sample. */
    private fun markAt(text: String, name: String, marks: List<InheritanceMark> = InheritanceLinks.marks(parts.view())): InheritanceMark? {
        val at = saved.indexOf(text) + text.indexOf(name)
        return marks.firstOrNull { it.from == at }
    }

    /** What a mark leads to, as the text of each line it points into. */
    private fun linesOf(mark: InheritanceMark): List<String> = mark.targets.map { place ->
        val start = saved.lastIndexOf('\n', place.from) + 1
        saved.substring(start, saved.indexOf('\n', place.from)).trim()
    }

    @Test
    fun anInterfaceLeadsToEveryClassThatImplementsIt() {
        val mark = markAt("interface clock {", "clock")!!
        assertEquals(InheritanceKind.DOWN, mark.kind)
        assertTrue(mark.implements)
        assertEquals("Implemented by wall_clock, broken_clock, empty_clock", mark.tooltip)
        assertEquals(listOf("class wall_clock : clock {", "class broken_clock : clock {", "class empty_clock : clock { }"), linesOf(mark))
    }

    @Test
    fun aFunctionOfAnInterfaceLeadsToTheFunctionsThatWriteIt() {
        // two classes write `name`, one writes `now_ms`; a class that writes neither is not listed
        val name = markAt("    def name() : string;", "name")!!
        assertEquals("Implemented in wall_clock, broken_clock", name.tooltip)
        assertEquals(listOf("override def name() : string { return \"wall\"; }", "override def name() : string { return \"broken\"; }"), linesOf(name))
        val now = markAt("    def now_ms() : _int64;", "now_ms")!!
        assertEquals("Implemented in wall_clock", now.tooltip)
        assertEquals(1, now.targets.size)
    }

    @Test
    fun aFunctionThatImplementsLeadsBackUp() {
        val mark = markAt("    override def name() : string { return \"broken\"; }", "name")!!
        assertEquals(InheritanceKind.UP, mark.kind)
        assertTrue(mark.implements)
        assertEquals("Implements clock.name", mark.tooltip)
        assertEquals(listOf("def name() : string;"), linesOf(mark))
    }

    @Test
    fun aClassAndTheClassesBasedOnIt() {
        val shape = markAt("class shape {", "shape")!!
        assertEquals("Based on by square, circle", shape.tooltip)
        assertTrue(!shape.implements)
        // `area` has no body in `shape`: `circle` implements it; `label` has one and nothing overrides it
        val area = markAt("    def area() : decimal;", "area")!!
        assertEquals("Implemented in circle", area.tooltip)
        assertNull(markAt("    def label() : string { return \"shape\"; }", "label"))
        assertEquals("Implements shape.area", markAt("    override def area() : decimal { return 3; }", "area")!!.tooltip)
    }

    @Test
    fun aGenericInterfaceIsFollowedThroughItsTypeArguments() {
        assertEquals("Implemented by score", markAt("interface ranked<T> {", "ranked")!!.tooltip)
    }

    @Test
    fun whatHasNothingAboveOrBelowHasNoMark() {
        val marks = InheritanceLinks.marks(parts.view())
        assertNull(markAt("class engine {", "engine", marks))
        assertNull(markAt("    def age() : _int64 { return time.now_ms(); }", "age", marks))
        assertNull("a constructor takes no part", markAt("    engine(time: clock) { self->time = time; }", "engine", marks))
        assertEquals(emptyList<ClassInfo>(), InheritanceLinks.classesBelow(parts.index, classNamed("wall_clock")))
        assertEquals(listOf("clock"), InheritanceLinks.classesAbove(parts.index, classNamed("wall_clock")).map { it.name }.filter { it == "clock" })
    }

    @Test
    fun aNameThatWasEditedHasNoMarkUntilTheNextCheck() {
        val edited = saved.replace("interface clock {", "interface clocks {")
        val marks = InheritanceLinks.marks(parts.view(edited))
        assertNull(marks.firstOrNull { it.from == saved.indexOf("interface clock {") + "interface ".length })
        // the rest of the file keeps its marks
        assertTrue(marks.any { it.tooltip == "Based on by square, circle" })
    }
}
