package sharp.ide.imports

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.Declaration
import sharp.ide.index.IndexFixture
import sharp.ide.index.ModuleInfo
import java.nio.file.Files
import java.nio.file.Path

/**
 * THE IMPORT A NAME IS MISSING, WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/completion/source.sharp` (module `shop`,
 * which imports std.io) compiled with the whole standard library. The names asked about are picked from
 * that library by what the test needs - "a class only ONE module the file does not import declares" -
 * so the test does not depend on what the library happens to be called this year.
 */
class MissingImportsTest {
    private lateinit var temp: Path
    private lateinit var shop: IndexFixture.Loaded
    private val saved: String get() = shop.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-imports")
        shop = IndexFixture("completion").load(temp, "/work/shop.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    // ---------------------------------------------------------------- helpers

    private fun visibleModules(): List<String> = shop.view().lookup.scopeFor(shop.file, saved).modules

    private fun open(d: Declaration) = !d.hasFlag("private") && !d.hasFlag("local")

    /** Every name a module gives to a file that imports it (not its extension functions: those stand after a dot). */
    private fun namesOf(m: ModuleInfo): Set<String> =
        (m.classes.filter(::open).map { it.name } + m.aliases.filter(::open).map { it.name } +
            m.functions.filter { open(it) && !it.isExtension }.map { it.name } + m.globals.filter(::open).map { it.name }).toSet()

    /** name -> the modules the file does not import that declare it; names the file can see already are left out. */
    private fun elsewhere(): Map<String, List<String>> {
        val visible = visibleModules()
        val seen = visible.flatMap { shop.index.modules[it]?.let(::namesOf) ?: emptySet() }.toSet()
        val result = HashMap<String, MutableList<String>>()
        for ((name, module) in shop.index.modules) {
            if (name.isEmpty() || name in visible) continue
            for (n in namesOf(module)) if (n !in seen && !saved.contains(n)) result.getOrPut(n) { ArrayList() }.add(name)
        }
        return result
    }

    /** A class name that one module the file does not import declares, or (`several`) any name more than one declares; with those modules. */
    private fun className(several: Boolean): Pair<String, List<String>>? =
        elsewhere().entries
            .filter { (n, modules) -> (modules.size > 1) == several && (several || modules.all { m -> shop.index.modules[m]!!.classes.any { it.name == n && it.kind == "class" } }) }
            .minByOrNull { it.key }?.let { it.key to it.value.sorted() }

    /** Types `code` on a new line before `return count;` and asks with the caret `back` characters before its end. */
    private fun typed(code: String, back: Int = 0): MissingImport? {
        val at = saved.indexOf("    return count;")
        val text = saved.substring(0, at) + "    " + code + "\n" + saved.substring(at)
        return MissingImports.at(shop.view(text), at + 4 + code.length - back)
    }

    // ---------------------------------------------------------------- what is offered

    @Test
    fun aClassOfOneOtherModuleIsOfferedWithThatModule() {
        val (name, modules) = className(several = false)!!
        val found = typed("n := new $name")
        assertNotNull("`$name` of ${modules.single()}", found)
        assertEquals(name, found!!.name)
        assertEquals(modules, found.choices.map { it.module })
        assertEquals("class", found.choices.single().what)
        assertNotNull("the caret may stand inside the name", typed("n := new $name", back = 1))
    }

    @Test
    fun aNameSeveralModulesDeclareOffersThemAllInOrder() {
        val several = className(several = true)
        assumeTrue("the library has no class name in two modules", several != null)
        val (name, modules) = several!!
        assertEquals(modules, typed("$name;", back = 1)!!.choices.map { it.module })
    }

    @Test
    fun aFunctionOfAnotherModuleIsOffered() {
        val entry = elsewhere().entries.filter { (n, modules) ->
            modules.size == 1 && shop.index.modules[modules[0]]!!.functions.any { it.name == n && !it.isExtension } &&
                shop.index.modules[modules[0]]!!.classes.none { it.name == n }
        }.minByOrNull { it.key }!!
        val found = typed("${entry.key}(")
        // the caret is behind the `(`: no name there
        assertNull(found)
        val onName = typed("${entry.key}();", back = 3)!!
        assertEquals(entry.value, onName.choices.map { it.module })
        assertEquals("function", onName.choices.single().what)
    }

    // ---------------------------------------------------------------- what is not

    @Test
    fun nothingForANameTheFileCanSee() {
        assertNull("a class of the file's own module", typed("n := new book"))
        assertNull("a class of an imported module", typed("n : file"))
        assertNull("a local", typed("x := count", back = 0))
        assertNull("a name nothing declares", typed("n := new no_such_thing_anywhere"))
        assertNull("a number type", typed("n : _int64"))
    }

    @Test
    fun nothingForANameTheCompilerResolved() {
        val at = saved.indexOf("make_book().label()")
        assertNull(MissingImports.at(shop.view(), at + 2))
    }

    @Test
    fun nothingWhereANameIsDeclaredOrQualified() {
        val (name, modules) = className(several = false)!!
        assertNull("a local of that name is being made", typed("$name := 5;", back = 6))
        assertNull("a function of that name is being declared", typed("def $name"))
        assertNull("the module is written out", typed("n : ${modules.single()}#$name"))
        assertNull("a member of something, not a name of a module", typed("owner.$name"))
    }

    @Test
    fun nothingInsideTheImportList() {
        val text = saved.replace("import ( std.io )", "import ( std.io, nowhere )")
        val at = text.indexOf("nowhere") + 3
        assertNull(MissingImports.at(shop.view(text), at))
    }

    @Test
    fun theWordUnderTheCaret() {
        assertEquals(4 until 8, MissingImports.wordAt("new file(", 6))
        assertEquals(4 until 8, MissingImports.wordAt("new file(", 8))
        assertNull(MissingImports.wordAt("new file(", 9))
        assertNull("a number is not a name", MissingImports.wordAt("x = 42;", 5))
        assertTrue(MissingImports.wordAt("", 0) == null)
    }
}
