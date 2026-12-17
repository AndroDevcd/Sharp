package sharp.ide.components

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.annotator.AnnotatorInput
import sharp.ide.annotator.SharpExternalAnnotator
import sharp.ide.hints.InlayModel
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * COMPONENTS, REPAIRS AND PARAMETER NAMES, WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/wiring/source.sharp`: a component with a
 * `single` and a `factory`, the places that ask for them (`get`, `inject`, a test's `provide`), a
 * misspelt name the compiler knows the repair of, and calls with bare numbers.
 */
class ComponentLinksTest {
    private lateinit var temp: Path
    private lateinit var parts: IndexFixture.Loaded
    private val saved: String get() = parts.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-components")
        parts = IndexFixture("wiring").load(temp, "/work/parts.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    /** The word the definition asked for at the first `needle` stands on: `single` or `factory`. */
    private fun answeredBy(needle: String, into: Int = 1, text: String = saved): String? =
        ComponentLinks.definitionAt(parts.view(text), text.indexOf(needle) + into)?.let { saved.substring(it.at.from, it.at.to) }

    // ---------------------------------------------------------------- components

    @Test
    fun theIndexListsTheDefinitions() {
        val definitions = parts.index.definitions.filter { it.file == parts.file }      // (the library has components of its own)
        assertEquals(listOf("single", "factory"), definitions.map { it.kind })
        assertEquals(listOf("clock", "engine"), definitions.map { it.type?.plainText })
        assertEquals(listOf(true, false), definitions.map { it.isReplaceable })
        assertEquals(listOf("single", "factory"), definitions.map { saved.substring(it.at.from, it.at.to) })
    }

    @Test
    fun aRequestLeadsToTheDefinitionThatAnswersIt() {
        assertEquals("single", answeredBy("get<clock>()"))
        assertEquals("factory", answeredBy("get<engine>()"))
        assertEquals("single", answeredBy("inject time : clock", 3))
        assertEquals("the `get()` inside the factory asks for the clock", "single", answeredBy("get())"))
        assertEquals("a test's `provide` leads to what it replaces", "single", answeredBy("provide<clock>()", 4))
    }

    @Test
    fun noDefinitionForOtherWordsOrEditedText() {
        assertNull(answeredBy("draw_line(0", 3))
        assertNull(answeredBy("clock>()", 2))
        val edited = saved.replace("now := get<clock>();", "now := gets<clock>();")
        assertNull(answeredBy("gets<clock>()", 2, edited))
        assertEquals("a request behind the edit still answers", "factory", answeredBy("get<engine>()", 1, edited))
    }

    @Test
    fun theGutterMarksOfTheFile() {
        val marks = ComponentLinks.marks(parts.view())
        assertEquals(4, marks.count { it.kind == MarkKind.ASKS })
        assertEquals(1, marks.count { it.kind == MarkKind.REPLACES })
        assertEquals(2, marks.count { it.kind == MarkKind.DEFINITION })
        for (mark in marks) {
            val word = saved.substring(mark.from, mark.to)
            when (mark.kind) {
                MarkKind.ASKS -> assertTrue(word, word == "get" || word == "inject")
                MarkKind.REPLACES -> assertEquals("provide", word)
                MarkKind.DEFINITION -> assertTrue(word, word == "single" || word == "factory")
            }
        }
        val single = marks.first { it.kind == MarkKind.DEFINITION }
        assertEquals("three that receive it and the test that replaces it", 4, single.targets.size)
        assertEquals("Asked for in 4 places", single.tooltip)
        assertEquals("Asked for in 1 place", marks.last { it.kind == MarkKind.DEFINITION }.tooltip)
        val line = saved.substring(0, saved.indexOf("single {")).count { it == '\n' } + 1
        assertEquals("Answered by `single` in parts.sharp:$line", marks.first { saved.startsWith("get<clock>", it.from) }.tooltip)
        assertEquals("Replaces `single` in parts.sharp:$line for this test", marks.single { it.kind == MarkKind.REPLACES }.tooltip)
    }

    // ---------------------------------------------------------------- repairs

    private fun marks(text: String = saved) =
        SharpExternalAnnotator.buildMarks(AnnotatorInput(parts.samplePath, parts.run, saved, text))

    @Test
    fun aMisspeltNameCarriesItsRepair() {
        val diagnostic = parts.run.diagnostics.single { it.code == "E0400" }
        assertEquals(listOf("Change to `length`"), diagnostic.fixes.map { it.title })
        val mark = marks().single { it.fixes.isNotEmpty() }
        val fix = mark.fixes.single()
        assertEquals("lenght", saved.substring(fix.start, fix.end))
        assertEquals("length", fix.replacement)
        assertEquals("Change to `length`", fix.text)
    }

    @Test
    fun theRepairMovesWithAnEditAndIsDroppedWhenItsPlaceWasEdited() {
        val moved = "// on top\n" + saved
        val fix = marks(moved).single { it.fixes.isNotEmpty() }.fixes.single()
        assertEquals("lenght", moved.substring(fix.start, fix.end))
        assertTrue(marks(saved.replace("lenght", "lengtt")).none { it.fixes.isNotEmpty() })
    }

    @Test
    fun aClassThatOwesFunctionsOffersToWriteThem() {
        val offering = marks().filter { it.offersImplementMembers }.map { saved.substring(it.start, it.end) }
        assertEquals(listOf("broken_clock", "empty_clock", "square", "score"), offering)
    }

    // ---------------------------------------------------------------- hints

    /** The parameter hints inside the first `call`, as `name:value`. */
    private fun hintsIn(call: String): List<String> {
        val from = saved.indexOf(call)
        return InlayModel.parameterHints(parts.view()).filter { it.offset in from until from + call.length }
            .map { it.text + saved.substring(it.offset).takeWhile { c -> c != ',' && c != ')' } }
    }

    @Test
    fun aBareValueGetsItsParameterName() {
        assertEquals(listOf("x1:0", "y1:0", "x2:40", "y2:12"), hintsIn("draw_line(0, 0, 40, 12)"))
        assertEquals("a variable says what it is by its name", listOf("y1:3", "y2:-4"), hintsIn("draw_line(width, 3, width, -4)"))    }

    @Test
    fun theTypeOfWhatAComponentGives() {
        val hints = InlayModel.typeHints(parts.view()).associate { hint ->
            saved.substring(0, hint.offset).takeLastWhile { it == '_' || it.isLetterOrDigit() } to hint.text
        }
        assertEquals(": clock", hints["now"])
        assertEquals(": engine", hints["motor"])
        assertEquals(": long", hints["length"])
        assertTrue("a written type gets no hint", !hints.containsKey("width"))
    }
}
