package sharp.ide.members

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.ClassInfo
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * THE FUNCTIONS A CLASS STILL OWES, WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/wiring/source.sharp`, which has classes
 * that do not write what their interface or their base class asks for (the compiler reports each: E0341).
 */
class ImplementMembersTest {
    private lateinit var temp: Path
    private lateinit var parts: IndexFixture.Loaded
    private val saved: String get() = parts.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-members")
        parts = IndexFixture("wiring").load(temp, "/work/parts.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    private fun classNamed(name: String): ClassInfo = parts.index.classesById["parts#$name"]!!

    private fun missing(name: String): List<String> = ImplementMembers.missing(parts.view(), classNamed(name)).map { it.signature }

    /** The sample after "Implement members" on the class. */
    private fun implemented(name: String, text: String = saved): String {
        val view = parts.view(text)
        val c = classNamed(name)
        return ImplementMembers.plan(view, c, ImplementMembers.missing(view, c))!!.applyTo(text)
    }

    // ---------------------------------------------------------------- what is owed

    @Test
    fun theFunctionsOfAnInterfaceTheClassDoesNotWrite() {
        assertEquals(listOf("now_ms() : _int64"), missing("broken_clock"))
        assertEquals(listOf("now_ms() : _int64", "name() : string"), missing("empty_clock"))
        assertEquals(emptyList<String>(), missing("wall_clock"))
    }

    @Test
    fun aFunctionWithoutABodyInTheBaseClassIsOwedToo() {
        assertEquals(listOf("area() : decimal"), missing("square"))
        assertEquals("`label` has a body: it is inherited, not owed", 1, missing("square").size)
        assertEquals(emptyList<String>(), missing("circle"))
    }

    @Test
    fun theTypeArgumentsOfTheInterfaceArePutIn() {
        assertEquals(listOf("before(other: score) : bool"), missing("score"))
    }

    @Test
    fun whatIsOfferedIsWhatTheCompilerReports() {
        // every class the compiler marks with "does not define" owes something here, and no other class does
        val reported = parts.run.diagnostics.filter { it.code == "E0341" }.map { saved.substring(it.place.from, it.place.to) }.toSet()
        val owing = parts.index.allClasses.filter { it.file == parts.file && it.kind == "class" }
            .filter { ImplementMembers.missing(parts.view(), it).isNotEmpty() }.map { it.name }.toSet()
        assertEquals(reported, owing)
        assertEquals(setOf("broken_clock", "empty_clock", "square", "score"), owing)
    }

    // ---------------------------------------------------------------- where the caret must stand

    @Test
    fun theCaretOnTheFirstLineOfTheClass() {
        val view = parts.view()
        val line = saved.indexOf("class broken_clock : clock {")
        assertEquals("broken_clock", ImplementMembers.classAt(view, line)?.name)
        assertEquals("broken_clock", ImplementMembers.classAt(view, line + 10)?.name)
        assertEquals("on the interface's name", "broken_clock", ImplementMembers.classAt(view, line + 22)?.name)
        assertNull("inside the body", ImplementMembers.classAt(view, saved.indexOf("return \"broken\"")))
        assertNull("an interface owes nothing", ImplementMembers.classAt(view, saved.indexOf("interface clock") + 12))
    }

    // ---------------------------------------------------------------- the text

    @Test
    fun anEmptyClassIsOpenedUp() {
        val expected = saved.replace(
            "class empty_clock : clock { }",
            "class empty_clock : clock {\n" +
                "    override def now_ms() : _int64 {\n" +
                "        throw new not_implemented_error(\"now_ms\");\n" +
                "    }\n" +
                "\n" +
                "    override def name() : string {\n" +
                "        throw new not_implemented_error(\"name\");\n" +
                "    }\n" +
                "}",
        )
        assertEquals(expected, implemented("empty_clock"))
    }

    @Test
    fun theFunctionsGoBehindWhatTheClassHasWithAnEmptyLineBetween() {
        val expected = saved.replace(
            "    override def name() : string { return \"broken\"; }\n}",
            "    override def name() : string { return \"broken\"; }\n" +
                "\n" +
                "    override def now_ms() : _int64 {\n" +
                "        throw new not_implemented_error(\"now_ms\");\n" +
                "    }\n" +
                "}",
        )
        assertTrue(expected != saved)
        assertEquals(expected, implemented("broken_clock"))
    }

    @Test
    fun theTextMovesWithAnEditAndNothingIsPlannedWhenTheBraceIsGone() {
        val moved = "// a line on top\n" + saved
        assertEquals("// a line on top\n" + implemented("square"), implemented("square", moved))
        val broken = saved.replace("    side : decimal = 0;\n}", "    side : decimal = 0;\n")
        val view = parts.view(broken)
        assertNull(ImplementMembers.plan(view, classNamed("square"), ImplementMembers.missing(view, classNamed("square"))))
        assertNotNull(ImplementMembers.plan(parts.view(), classNamed("square"), ImplementMembers.missing(parts.view(), classNamed("square"))))
    }
}
