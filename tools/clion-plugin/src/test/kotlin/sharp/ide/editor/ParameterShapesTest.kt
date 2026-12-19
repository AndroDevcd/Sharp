package sharp.ide.editor

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.documentation.HoverModel
import sharp.ide.index.FunctionInfo
import sharp.ide.index.IndexFixture
import sharp.ide.lexer.repoRoot
import sharp.ide.lexer.sharpFilesBelow
import sharp.ide.members.ImplementMembers
import sharp.ide.structure.StructureOutline
import java.io.File
import java.nio.file.Files
import java.nio.file.Path

/**
 * DEFAULTS AND `...`: WHAT A PARAMETER IS BESIDES A NAME AND A TYPE
 *
 * Reading a parameter list out of source text is checked on the compiler's own tests of the syntax
 * (tests/suite/functions/default_arguments.sharp, variable_arguments.sharp). What the features make
 * of it is checked on the index fixtures: the compiler that wrote them knew neither form, so the
 * text "the compiler read" is the sample with a declaration rewritten (IndexFixture.rewritten).
 */
class ParameterShapesTest {
    private lateinit var temp: Path
    private lateinit var shop: IndexFixture.Loaded
    private lateinit var parts: IndexFixture.Loaded

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-shapes")
        shop = IndexFixture("completion").load(temp, "/work/shop.sharp")
        parts = IndexFixture("wiring").load(temp, "/work/parts.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    private val defaults: String by lazy { File(repoRoot(), "tests/suite/functions/default_arguments.sharp").readText() }
    private val anyNumber: String by lazy { File(repoRoot(), "tests/suite/functions/variable_arguments.sharp").readText() }

    /** The parameters after the name that `declaration` ends with, as `name`, `name = default`, `name...`. */
    private fun written(source: String, declaration: String): List<String>? {
        val at = source.indexOf(declaration)
        require(at >= 0) { "no `$declaration`" }
        return WrittenParameters.after(source, at + declaration.length)?.map { it.name + (if (it.isRest) "..." else "") + (it.default?.let { d -> " = $d" } ?: "") }
    }

    // ---------------------------------------------------------------- reading the source

    @Test
    fun aDefaultIsReadAsItIsWritten() {
        assertEquals(listOf("text", "width = 8", "with = '.'"), written(defaults, "def pad"))
        assertEquals(listOf("id = next_number()"), written(defaults, "def stamped"))
        assertEquals("type arguments in the default", listOf("into = new list<string>()"), written(defaults, "def fresh"))
        assertEquals("a function type has brackets of its own", listOf("times = 1", "work"), written(defaults, "def repeat"))
        assertEquals("a lambda", listOf("n", "change = { x -> x * 2 }"), written(defaults, "def apply"))
        assertEquals("a comma inside the default's call", listOf("a", "b = note(\"B\", 2)", "c = 3"), written(defaults, "def three"))
        assertEquals("type parameters in front of the list", listOf("items", "fallback", "from = 0"), written(defaults, "def first_of"))
        assertEquals("a constructor", listOf("width", "height = usual", "label = \"box\""), written(defaults, "\n    box"))
        assertEquals("a function without a body", listOf("prefix = \"a \"", "times = 1"), written(defaults, "    def describe"))
    }

    @Test
    fun aParameterThatTakesAnyNumberOfValues() {
        assertEquals(listOf("values..."), written(anyNumber, "def total"))
        assertEquals(listOf("between", "parts..."), written(anyNumber, "def joined"))
        assertEquals(listOf("items..."), written(anyNumber, "def gathered"))
        assertEquals(listOf("text", "around = '*'", "more..."), written(anyNumber, "def framed"))
        assertEquals("C's `...` is no parameter", listOf("format"), written("def printf(format: string, ...) : c_int;", "def printf"))
    }

    @Test
    fun whatIsNotAParameterListIsNotRead() {
        assertNull(WrittenParameters.after("made : long = 0;", 4))
        assertNull("not closed", WrittenParameters.after("def pad(text: string, width", 7))
        assertNull("a call's values are no parameters", WrittenParameters.after("pad(\"a\", 3)", 3))
        assertEquals(emptyList<ParameterShape>(), WrittenParameters.after("def now() : long", 7))
        assertEquals("an annotation in front of a parameter", listOf("id", "b"),
            WrittenParameters.after("def user(@path(\"id\") id: long, @body b: note = none)", 8)?.map { it.name })
    }

    /** Every `def name` of the standard library and the suite: read or refused, never an exception; and nearly all are read. */
    @Test
    fun theDeclarationsOfTheRepositoryAreRead() {
        val declaration = Regex("\\bdef\\s+(?:[A-Za-z_][A-Za-z0-9_]*\\.)?([A-Za-z_][A-Za-z0-9_]*)")
        var seen = 0
        var read = 0
        for (file in sharpFilesBelow(File(repoRoot(), "stdlib")) + sharpFilesBelow(File(repoRoot(), "tests/suite/functions"))) {
            val text = file.readText()
            for (match in declaration.findAll(text)) {
                seen++
                val parameters = WrittenParameters.after(text, match.range.last + 1) ?: continue
                read++
                assertTrue("${file.path}: ${match.value}", parameters.count { it.isRest } <= 1 && parameters.all { it.name.isNotEmpty() })
            }
        }
        assertTrue("declarations found ($seen), read ($read)", seen > 2000 && read > seen * 9 / 10)
    }

    // ---------------------------------------------------------------- with the index

    private fun function(loaded: IndexFixture.Loaded, name: String): FunctionInfo =
        loaded.index.declarations.values.first { it is FunctionInfo && it.file == loaded.file && it.name == name } as FunctionInfo

    /** The shop when `make` has a default, `probe` one too and `main` takes any number of texts. */
    private fun shopWithShapes(): String = shop.rewritten(
        "make(title: string) : item " to "make(title:string=\"\"):item",
        "owner: book) : long" to "owner:book=me):long",
        "main(args: string[]) : int" to "main(args: string...): int",
    )

    @Test
    fun theIndexSaysNothingSoTheDeclarationIsRead() {
        val view = shop.viewOf(shopWithShapes())
        assertEquals(listOf("\"\""), view.shapes.of(function(shop, "make")).map { it.default })
        assertEquals(listOf(null, "me"), view.shapes.of(function(shop, "probe")).map { it.default })
        assertEquals(listOf(true), view.shapes.of(function(shop, "main")).map { it.isRest })
        assertEquals("make(title: string = \"\") : item", view.shapes.signature(function(shop, "make")))
        assertEquals("probe(names: list<string>, owner: book = me) : long", view.shapes.signature(function(shop, "probe")))
        assertEquals("the array the function sees is shown as it is declared", "main(args: string...) : int", view.shapes.signature(function(shop, "main")))
        assertEquals("a place that lists very many functions does not read", "main(args: string[]) : int",
            shop.viewOf(shopWithShapes()).shapes.signature(function(shop, "main"), readSource = false))
    }

    @Test
    fun aPlainDeclarationStaysAsItIs() {
        val view = shop.view()
        assertEquals("make(title: string) : item", view.shapes.signature(function(shop, "make")))
        assertTrue(view.shapes.of(function(shop, "probe")).none { it.isOptional })
    }

    @Test
    fun aTextThatIsNotTheOneTheCompilerReadAnswersNothing() {
        // the names do not fit the index: nothing of it is used
        val view = shop.viewOf(shop.rewritten("make(title: string) : item " to "make(name:string=\"\"):item"))
        assertEquals("make(title: string) : item", view.shapes.signature(function(shop, "make")))
        assertEquals("no text at all", "make(title: string) : item", FileView(shop.index, shop.file, null, "").shapes.signature(function(shop, "make")))
    }

    @Test
    fun aFunctionOfAnotherFileIsReadFromThatFile() {
        val insert = shop.index.classesById["std#list"]!!.functions.first { it.name == "insert" && it.parameters.size == 2 }
        assertTrue(insert.file != shop.file)
        var asked = 0
        val view = FileView(shop.index, shop.file, shop.fixture.savedText, shop.fixture.savedText) { number ->
            asked++
            if (number == insert.file) " ".repeat(insert.at.from) + "insert(index: int = 0, element: T...)" else null
        }
        assertEquals(listOf("index: int = 0", "element: T..."), view.shapes.parameters(insert))
        assertTrue(view.shapes.signature(insert), view.shapes.signature(insert).startsWith("insert(index: int = 0, element: T...)"))
        view.sourceOf(insert.file)
        assertEquals("the file is asked for once", 1, asked)
    }

    @Test
    fun whatTheIndexSaysIsTakenBeforeTheSource() {
        val shapes = listOf(ParameterShape("text", null, false), ParameterShape("width", "8", false), ParameterShape("more", null, true))
        assertEquals("pad(text: string, width: long = 8, more: string...) : string",
            ParameterShapes.decorated("pad(text: string, width: long, more: string[]) : string", shapes))
        assertEquals("an override is written without the defaults", "pad(text: string, width: long, more: string...) : string",
            ParameterShapes.decorated("pad(text: string, width: long, more: string[]) : string", shapes, defaults = false))
        assertEquals("a signature that says it already is not said twice", "pad(text: string, width: long = 8, more: string...)",
            ParameterShapes.decorated("pad(text: string, width: long = 8, more: string...)", shapes))
        assertEquals("another number of parameters: left alone", "pad(text: string)", ParameterShapes.decorated("pad(text: string)", shapes))
        val parts = ParameterShapes.split("at(index: map<string, int>, work: (long, long)(bool)) : T")!!
        assertEquals(listOf("index: map<string, int>", "work: (long, long)(bool)"), parts.parameters)
        assertEquals("at(" to ") : T", parts.head to parts.tail)
    }

    // ---------------------------------------------------------------- where a signature is printed

    @Test
    fun theHoverAndTheStructureViewShowTheDeclarationAsItIsWritten() {
        val text = shopWithShapes()
        val view = shop.viewOf(text)
        val hover = HoverModel.at(view, text.indexOf("item.make(\"m\")") + 6)!!
        assertEquals("static def make(title: string = \"\") : item", hover.definition.replace("public ", ""))
        val labels = ArrayList<String>()
        fun walk(nodes: List<sharp.ide.structure.OutlineNode>) { for (n in nodes) { labels.add(n.label); walk(n.children) } }
        walk(StructureOutline.of(view))
        assertTrue(labels.toString(), "make(title: string = \"\") : item" in labels)
        assertTrue(labels.toString(), "main(args: string...) : int" in labels)
        assertTrue(labels.toString(), "probe(names: list<string>, owner: book = me) : long" in labels)
    }

    @Test
    fun anOverrideIsWrittenWithoutTheDefaults() {
        // `ranked<T>.before(other: T)`, owed by `score : ranked<score>`
        val score = parts.index.classesById["parts#score"]!!
        val withDefault = parts.viewOf(parts.rewritten("before(other: T) : bool" to "before(other:T=x):bool"))
        assertEquals(listOf("before(other: score) : bool"), ImplementMembers.missing(withDefault, score).map { it.signature })
        val anyNumber = parts.viewOf(parts.rewritten("before(other: T) : bool" to "before(other:T...):bool"))
        assertEquals(listOf("before(other: score...) : bool"), ImplementMembers.missing(anyNumber, score).map { it.signature })
        assertFalse(withDefault.shapes.of(function(parts, "draw_line")).any { it.isOptional })
    }
}
