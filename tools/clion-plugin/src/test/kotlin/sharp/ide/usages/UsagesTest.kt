package sharp.ide.usages

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.IndexFixture
import sharp.ide.lexer.SharpKeywords
import java.nio.file.Files
import java.nio.file.Path

/**
 * WHERE A NAME IS USED, WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/completion/source.sharp`. The strongest
 * check there is: for a name that means ONE thing in the sample, the places found must be exactly the
 * places the word stands in the text.
 */
class UsagesTest {
    private lateinit var temp: Path
    private lateinit var shop: IndexFixture.Loaded
    private val saved: String get() = shop.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-usages")
        shop = IndexFixture("completion").load(temp, "/work/shop.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    // ---------------------------------------------------------------- helpers

    /** The target with the caret inside the first `needle`, `into` characters in. */
    private fun targetAt(needle: String, into: Int = 1): UsageTarget? = Usages.targetAt(shop.view(), saved.indexOf(needle) + into)

    /** The start of every place of the target in the sample, in order; each place must hold the name. */
    private fun starts(target: UsageTarget): List<Int> {
        val places = Usages.find(shop.index, target)
        for (p in places) {
            assertEquals("every place is in the sample", shop.file, p.file)
            assertEquals("the place holds the name", target.name, saved.substring(p.from, p.to))
        }
        return places.map { it.from }
    }

    /** Where `word` stands as a whole word in the sample. */
    private fun wordStarts(word: String): List<Int> = Regex("\\b" + Regex.escape(word) + "\\b").findAll(saved).map { it.range.first }.toList()

    // ---------------------------------------------------------------- what is found

    @Test
    fun aClassIsFoundEverywhereItIsWrittenWithItsConstructor() {
        val target = targetAt("class book", 7)!!
        assertEquals("class", target.what)
        assertEquals("the class and the constructor written in it", 2, target.declarations.size)
        assertEquals(wordStarts("book"), starts(target))
    }

    @Test
    fun theSameTargetFromAUseFromTheDeclarationAndFromTheConstructor() {
        val fromUse = starts(targetAt("new book(\"x\")", 5)!!)
        assertEquals(fromUse, starts(targetAt("class book", 7)!!))
        assertEquals(fromUse, starts(targetAt("book(title: string) -> base")!!))
    }

    @Test
    fun aFunctionWithItsCalls() {
        val target = targetAt("def label()", 5)!!
        assertEquals("function", target.what)
        assertEquals(wordStarts("label"), starts(target))
        assertEquals(3, starts(target).size)
    }

    @Test
    fun aFunctionOfAnInterfaceTakesTheOnesThatOverrideIt() {
        val fromInterface = targetAt("def price() : decimal;", 5)!!
        assertEquals(2, fromInterface.declarations.size)
        assertEquals(wordStarts("price"), starts(fromInterface))
        assertEquals("from the override the family is the same", starts(fromInterface), starts(targetAt("override def price()", 14)!!))
    }

    @Test
    fun aFieldIsNotTheParameterOfTheSameName() {
        val field = targetAt("title : string")!!
        assertEquals("field", field.what)
        val places = starts(field)
        assertEquals("the declaration, `self->title`, `return title`, `owner.title`", 4, places.size)
        assertTrue(places.size < wordStarts("title").size)

        val parameter = targetAt("item(title: string) {", 6)!!
        assertEquals("parameter", parameter.what)
        assertTrue(parameter.isLocal)
        val ofParameter = starts(parameter)
        assertEquals("its declaration and the value in `= title`", 2, ofParameter.size)
        assertTrue(ofParameter.none { it in places })
    }

    @Test
    fun aLocalAParameterATypeParameterAndAnEnumValue() {
        assertEquals(wordStarts("count"), starts(targetAt("count := names.size()")!!))
        assertEquals(wordStarts("names"), starts(targetAt("names: list<string>")!!))
        assertEquals(wordStarts("green"), starts(targetAt("green, blue")!!))
        val t = targetAt("holder<T>", 7)!!
        assertEquals("type parameter", t.what)
        assertEquals(wordStarts("T"), starts(t))
    }

    @Test
    fun theDeclarationIsMarkedAndOnlyThisFileCanBeAsked() {
        val target = targetAt("def label()", 5)!!
        val places = Usages.find(shop.index, target)
        assertEquals(1, places.count { it.isDeclaration })
        assertEquals(places.size, Usages.find(shop.index, target, onlyFile = shop.file).size)
        assertTrue(Usages.find(shop.index, target, onlyFile = shop.file + 1).isEmpty())
    }

    // ---------------------------------------------------------------- what is not

    @Test
    fun nothingForSelfATextOrEditedText() {
        assertNull(targetAt("self.label()"))
        assertNull(targetAt("\"done: \"", 3))
        val edited = saved.replace("def label()", "def labelled()")
        assertNull(Usages.targetAt(shop.view(edited), edited.indexOf("def labelled()") + 6))
    }

    @Test
    fun aLibraryNameCanBeFoundButNotRenamed() {
        val size = targetAt("names.size()", 7)!!
        assertEquals(listOf(saved.indexOf("size()")), Usages.find(shop.index, size).filter { it.file == shop.file }.map { it.from })
        assertNotNull(Usages.renameProblem(shop.index, size))
        assertNull(Usages.renameProblem(shop.index, targetAt("def label()", 5)!!))
    }

    @Test
    fun whatIsAName() {
        assertTrue(Usages.isName("now_ms", SharpKeywords.all))
        assertTrue(Usages.isName("_x1", SharpKeywords.all))
        assertFalse(Usages.isName("1x", SharpKeywords.all))
        assertFalse(Usages.isName("a b", SharpKeywords.all))
        assertFalse(Usages.isName("class", SharpKeywords.all))
        assertFalse(Usages.isName("", SharpKeywords.all))
    }
}
