package sharp.ide.completion

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.documentation.HoverModel
import sharp.ide.hints.InlayModel
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * ANNOTATIONS IN THE EDITOR, WITHOUT THE PLATFORM
 *
 * The compiler's real output for `index-fixtures/annotations/source.sharp` (the compiler's own
 * sample, compiler/tests/ide/samples/annotations.sharp): three annotations declared, used in front
 * of a class, two fields and a function. Asked here: what the index knows of a declaration, the
 * hover, the names shown in front of values, and both completions.
 */
class AnnotationsInEditorTest {
    private lateinit var temp: Path
    private lateinit var notes: IndexFixture.Loaded
    private val saved: String get() = notes.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-annotations")
        notes = IndexFixture("annotations").load(temp, "/work/notes.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    private fun shown(answer: AnnotationCompletion.Answer?): List<String> = answer!!.offers.map { it.shown }

    @Test
    fun theIndexKnowsAnAnnotationWithItsValuesAndPlaces() {
        val route = notes.view(saved).index.classesById["notes#route"]!!
        assertTrue(route.isAnnotation)
        assertEquals(listOf("path", "method", "at"), route.annotationValues.map { it.name })
        assertEquals(listOf(null, "\"GET\"", "level.low"), route.annotationValues.map { it.default })
        assertEquals("annotation route(path: string, method: string = \"GET\", at: level = level.low) on class, function", route.annotationText())
        assertEquals("annotation ignore on field", notes.view(saved).index.classesById["notes#ignore"]!!.annotationText())
        // the class the compiler wrote behind it is not shown: no fields, no constructor
        assertTrue(route.fields.isEmpty() && route.constructors.isEmpty())
    }

    @Test
    fun hoverOnAUseShowsTheDeclaration() {
        val at = saved.indexOf("@json(\"user_name\")") + 2
        val info = HoverModel.at(notes.view(saved), at)
        assertNotNull(info)
        assertEquals("annotation", info!!.kind)
        assertEquals("annotation json(name: string = \"\", optional: bool = false)", info.definition)
        assertEquals("notes", info.module)
    }

    @Test
    fun hoverOnTheDeclarationItself() {
        val at = saved.indexOf("annotation ignore") + "annotation ".length + 1
        assertEquals("annotation ignore on field", HoverModel.at(notes.view(saved), at)!!.definition)
    }

    @Test
    fun valuesWrittenByPositionGetTheirNames() {
        val hints = InlayModel.parameterHints(notes.view(saved)).map { hint ->
            hint.text + saved.substring(hint.offset).takeWhile { it != ',' && it != ')' }
        }
        assertTrue(hints.toString(), hints.contains("path:\"/users\""))
        assertTrue(hints.toString(), hints.contains("name:\"user_name\""))
        assertTrue(hints.toString(), hints.containsAll(listOf("path:\"/find\"", "method:\"POST\"", "at:level.high")))
        // `@json(optional: true)` says its name itself
        assertTrue(hints.toString(), hints.none { it.contains("true") })
    }

    @Test
    fun afterOnThePlacesAreOffered() {
        fun offered(typed: String): List<String>? = AnnotationCompletion.at(null, typed, typed.length)?.offers?.map { it.shown }
        val every = listOf("class", "interface", "enum", "field", "function", "param", "test")
        assertEquals(every, offered("annotation route(path: string) on "))
        assertEquals(every, offered("annotation slow on "))
        assertEquals(every, offered("mod app;\n\nannotation route(path: string) on fu"))
        // what is written already is not offered again
        assertEquals(listOf("interface", "enum", "field", "param", "test"), offered("annotation route(path: string) on class, function, "))
        // a value that is a function type, and annotations in front of the declaration
        assertEquals(every, offered("annotation guard(check: (request)(bool), more: (int)(bool)[]) on "))
        assertEquals(listOf("class", "interface", "enum", "function", "param", "test"), offered("@slow @flaky(2) annotation slow_network on field, "))
        // not after `on` anywhere else, and not while `on` itself is typed
        assertNull(offered("def f() { x := on "))
        assertNull(offered("annotation route(path: string) o"))
        assertNull(offered("annotation route(path: string) on class "))
    }

    @Test
    fun afterAnAtSignEveryAnnotationIsOffered() {
        val text = saved.replace("    @json(\"user_name\")", "    @")
        val caret = text.indexOf("    @\n") + 5
        val names = shown(AnnotationCompletion.at(notes.view(text).index, text, caret))
        assertTrue(names.toString(), names.containsAll(listOf("ignore", "json", "route")))
        // with some of the name typed, the same list and the prefix
        val typed = saved.replace("    @json(\"user_name\")", "    @ro")
        val answer = AnnotationCompletion.at(notes.view(typed).index, typed, typed.indexOf("    @ro") + 7)!!
        assertEquals("ro", answer.prefix)
        assertEquals("(path: string, method: string = \"GET\", at: level = level.low) on class, function", answer.offers.first { it.shown == "route" }.tail)
    }

    @Test
    fun insideTheBracketsTheValuesNotWrittenYetAreOffered() {
        val text = saved.replace("@json(optional: true)", "@json(optional: true, )")
        val caret = text.indexOf("@json(optional: true, )") + "@json(optional: true, ".length
        val answer = AnnotationCompletion.at(notes.view(text).index, text, caret)!!
        assertEquals(listOf("name"), answer.offers.map { it.shown })
        assertEquals("name: ", answer.offers.single().writes)

        val empty = saved.replace("@json(\"user_name\")", "@json()")
        val inEmpty = empty.indexOf("@json()") + "@json(".length
        assertEquals(listOf("name", "optional"), shown(AnnotationCompletion.at(notes.view(empty).index, empty, inEmpty)))
    }

    @Test
    fun afterAValueWrittenByPositionNoNameIsOffered() {
        val text = saved.replace("@route(\"/users\")", "@route(\"/users\", )")
        val caret = text.indexOf("@route(\"/users\", )") + "@route(\"/users\", ".length
        assertTrue(AnnotationCompletion.at(notes.view(text).index, text, caret)!!.offers.isEmpty())
    }

    @Test
    fun anAtSignInAnExpressionAndACallAreNotAnnotations() {
        val text = saved.replace("println(someone.find());", "println(someone.find(), );")
        val caret = text.indexOf("someone.find(), ") + "someone.find(), ".length
        assertNull(AnnotationCompletion.at(notes.view(text).index, text, caret))
    }
}
