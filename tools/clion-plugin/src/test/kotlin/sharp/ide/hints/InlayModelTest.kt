package sharp.ide.hints

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * THE HINTS, WITHOUT THE PLATFORM
 *
 * Types: the compiler's real output for `index-fixtures/completion/source.sharp`, whose function `probe`
 * makes a dozen variables with `:=`. Arguments: the splitting of a call's `( ... )`, on strings.
 */
class InlayModelTest {
    private lateinit var temp: Path
    private lateinit var shop: IndexFixture.Loaded
    private val saved: String get() = shop.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-hints")
        shop = IndexFixture("completion").load(temp, "/work/shop.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    /** The hints by the name they stand behind. */
    private fun byName(text: String = saved): Map<String, String> =
        InlayModel.typeHints(shop.view(text)).associate { hint ->
            text.substring(0, hint.offset).takeLastWhile { it == '_' || it.isLetterOrDigit() } to hint.text
        }

    @Test
    fun aVariableWhoseValueDoesNotSayItsTypeGetsOne() {
        val hints = byName()
        assertEquals(": string", hints["first_name"])
        assertEquals(": string", hints["owner_title"])
        assertEquals(": string", hints["unboxed"])
        assertEquals(": item", hints["first"])
        assertEquals(": color", hints["shade"])
        assertEquals(": string", hints["text"])
        assertTrue("the result of a call", hints.containsKey("count"))
    }

    @Test
    fun aValueThatNamesItsTypeGetsNone() {
        val hints = byName()
        assertFalse("`:= new book(...)`", hints.containsKey("local_book"))
        assertFalse("`:= new holder<string>(...)`", hints.containsKey("box"))
        assertFalse("a parameter has its type written", hints.containsKey("names"))
    }

    @Test
    fun theHintsMoveWithAnEditAndTheEditedOneIsDropped() {
        val before = byName()
        val moved = byName("// a line on top\n" + saved)
        assertEquals(before, moved)
        val edited = saved.replace("first_name :=", "first_nam :=")
        assertFalse(byName(edited).containsKey("first_nam"))
        assertEquals(": color", byName(edited)["shade"])
    }

    // ---------------------------------------------------------------- arguments

    private fun arguments(call: String): List<String>? = Arguments.after(call, call.indexOfFirst { it == '<' || it == '(' })?.map { it.text }

    @Test
    fun theArgumentsOfACall() {
        assertEquals(listOf("0", "0", "40", "12"), arguments("draw_line(0, 0, 40, 12);"))
        assertEquals(listOf("a(1, 2)", "\"x, y\"", "{ -> f(1, 2); }", "b[1, 2]"), arguments("f(a(1, 2), \"x, y\", { -> f(1, 2); }, b[1, 2])"))
        assertEquals(emptyList<String>(), arguments("f()"))
        assertEquals(listOf("1", "2"), arguments("make<string, list<int>>(1, 2)"))
        assertEquals(listOf("1", "2"), arguments("f(1, /* , */ 2)")?.map { it.replace("/* , */ ", "") })
        assertNull("not closed", arguments("f(1, 2"))
        assertNull("no call", Arguments.after("name;", 4))
    }

    @Test
    fun whereAnArgumentStarts() {
        val call = "f(  10,\n    \"b\")"
        val found = Arguments.after(call, 1)!!
        assertEquals(listOf(call.indexOf("10"), call.indexOf("\"b\"")), found.map { it.from })
    }

    @Test
    fun whatIsABareValue() {
        for (value in listOf("0", "-1", "40.5", "0xFF", "\"text\"", "\"a \\\" b\"", "'c'", "true", "false", "null")) assertTrue(value, Arguments.isBareValue(value))
        for (value in listOf("count", "a + 1", "f(1)", "x.y", "\"a\" + b", "{ }")) assertFalse(value, Arguments.isBareValue(value))
    }

    // ---------------------------------------------------------------- arguments given by name, `...`

    /**
     * The parameter hints of `length := draw_line(...)` in the wiring sample, as `name:value`, when the
     * compiler read the sample with `changes` (IndexFixture.rewritten).
     */
    private fun drawLineHints(vararg changes: Pair<String, String>): List<String> {
        val parts = IndexFixture("wiring").load(temp, "/work/parts.sharp")
        val snapshot = parts.rewritten(*changes)
        val from = snapshot.indexOf("length := draw_line")
        val to = snapshot.indexOf('\n', from)
        return InlayModel.parameterHints(parts.viewOf(snapshot)).filter { it.offset in from until to }
            .map { it.text + snapshot.substring(it.offset).takeWhile { c -> c != ',' && c != ')' } }
    }

    @Test
    fun anArgumentWrittenWithItsNameGetsNoHint() {
        assertEquals(listOf("x1:0", "y1:0", "x2:40", "y2:12"), drawLineHints())
        assertEquals("the call says `y2` itself", listOf("x1:0", "y1:0"), drawLineHints("draw_line(0, 0, 40, 12)" to "draw_line(0, 0, y2: 12)"))
        assertEquals(emptyList<String>(), drawLineHints("draw_line(0, 0, 40, 12)" to "draw_line(y2: 1, x1: 2)"))
        assertTrue(Arguments.isNamed("y2: 12") && Arguments.isNamed("with : '*'"))
        assertFalse(Arguments.isNamed("c ? a : b") || Arguments.isNamed("x := 1") || Arguments.isNamed("\"a: b\""))
    }

    @Test
    fun theValuesOfDotsGetOneHintInFrontOfTheFirst() {
        // (the index of the fixture does not know `...`: the declaration is read)
        val anyNumber = "x2: long, y2: long) : long" to "x2:long, y2: long...):long"
        assertEquals(listOf("x1:0", "y1:0", "x2:40", "...y2:12"), drawLineHints(anyNumber))
        assertEquals(listOf("x1:0", "y1:0", "x2:4", "...y2:1"), drawLineHints(anyNumber, "draw_line(0, 0, 40, 12)" to "draw_line(0,0,4,1,2,3)"))
        assertEquals("no value for it: nothing to say", listOf("x1:0", "y1:0", "x2:4"), drawLineHints(anyNumber, "draw_line(0, 0, 40, 12)" to "draw_line(0, 0, 4)"))
    }
}
