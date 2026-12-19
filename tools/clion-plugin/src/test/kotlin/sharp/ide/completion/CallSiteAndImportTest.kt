package sharp.ide.completion

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.IndexFixture
import sharp.ide.lexer.CodeTokens
import java.nio.file.Files
import java.nio.file.Path

/**
 * PARAMETER INFO, THE IMPORT THAT COMES WITH A CLASS, AND THE PLACES COMPLETION TELLS APART
 */
class CallSiteAndImportTest {
    private lateinit var temp: Path
    private lateinit var shop: IndexFixture.Loaded
    private val saved: String get() = shop.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-callsite")
        shop = IndexFixture("completion").load(temp, "/work/shop.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    private fun site(text: String, caret: Int = text.length) = CallSite.at(CodeTokens.scan(text), caret)

    /** How far the call around `caret` is written (the caret is where `|` stands in `text`). */
    private fun shape(marked: String): CallShape {
        val caret = marked.indexOf('|')
        val text = marked.replace("|", "")
        val tokens = CodeTokens.scan(text)
        return CallSite.shapeOf(tokens, CallSite.at(tokens, caret)!!)
    }

    @Test
    fun testHowFarACallIsWritten() {
        shape("add(first, |second);").let { assertTrue(it.closed); assertEquals(2, it.arguments) }
        shape("add(first, |);").let { assertTrue(it.closed); assertEquals(1, it.arguments) }
        shape("add(|);").let { assertTrue(it.closed); assertEquals(0, it.arguments) }
        shape("add(first, |").let { assertTrue(!it.closed); assertEquals(1, it.arguments) }
        shape("add(first, |;\n}").let { assertTrue(!it.closed); assertEquals(1, it.arguments) }
        shape("run(|{ x -> f(x, 1); }, 2);").let { assertTrue(it.closed); assertEquals(2, it.arguments) }
        shape("add(at(1, 2), |list[0, 1]);").let { assertTrue(it.closed); assertEquals(2, it.arguments) }
    }

    @Test
    fun testACallIsUnfinishedUntilAnOverloadTakesItsArguments() {
        val two = listOf(ParameterHint(listOf("a: int", "b: int"), false))
        val oneOrTwo = two + ParameterHint(listOf("a: int"), false)
        assertTrue(ParameterHints.isUnfinished(CallShape(false, 2), two))        // no `)` yet
        assertTrue(ParameterHints.isUnfinished(CallShape(true, 1), two))         // an argument is missing
        assertTrue(ParameterHints.isUnfinished(CallShape(true, 3), two))         // one too many
        assertTrue(!ParameterHints.isUnfinished(CallShape(true, 2), two))
        assertTrue(!ParameterHints.isUnfinished(CallShape(true, 1), oneOrTwo))   // another overload takes one
    }

    /** Types `code` before `return count;` of the sample and asks for parameter info at its end. */
    private fun hints(code: String): Pair<CallSiteInfo, List<ParameterHint>>? {
        val at = saved.indexOf("    return count;")
        val text = saved.substring(0, at) + "    " + code + "\n" + saved.substring(at)
        return ParameterHints.overloads(shop.view(text), text, at + 4 + code.length)
    }

    // ---------------------------------------------------------------- CallSite

    @Test
    fun theCaretIsInTheArgumentsOfACall() {
        val s = site("x := owner.add(first, sec")!!
        assertEquals(1, s.argumentIndex)
        assertEquals(0, site("new book(")!!.argumentIndex)
        assertEquals(2, site("f(a, g(b, c), ")!!.argumentIndex)
        assertEquals("nested call: the inner one", 1, site("f(a, g(b, ")!!.argumentIndex)
        assertEquals(1, site("f(a[1, 2], ")!!.argumentIndex)
    }

    @Test
    fun notACallWhenNothingIsOpenOrWhenItIsAStatement() {
        assertNull(site("x := f(1);"))
        assertNull(site("x := 1"))
        assertNull(site("if (x"))
        assertNull(site("while (x < 3"))
        assertNull(site("foreach(a in "))
        assertNull(site("f(a); g"))
    }

    @Test
    fun aGenericConstructorCall() {
        val s = site("new holder<string>(")!!
        assertEquals("holder", CodeTokens.scan("new holder<string>(").code[s.nameIndex].text)
    }

    // ---------------------------------------------------------------- ParameterHints

    @Test
    fun theOverloadsOfAMethodWithTheTypeArgumentsPutIn() {
        val (site, found) = hints("names.add(")!!
        assertEquals(0, site.argumentIndex)
        assertEquals(listOf(listOf("element: string")), found.map { it.parameters })

        val (_, insert) = hints("names.insert(1, ")!!
        assertEquals(listOf("index: int", "element: string"), insert.single().parameters)
        val (current, _) = hints("names.insert(1, ")!!
        assertEquals(1, current.argumentIndex)
        assertEquals(Triple("index: int, element: string", 12, 27), ParameterHints.render(insert.single(), 1))
        assertEquals(Triple("index: int, element: string", 0, 10), ParameterHints.render(insert.single(), 0))
        assertEquals(Triple("index: int, element: string", -1, -1), ParameterHints.render(insert.single(), 2))
    }

    @Test
    fun everyOverloadIsShown() {
        val (_, found) = hints("names.at(")!!
        assertEquals(setOf("index: int", "index: long"), found.flatMap { it.parameters }.toSet())
    }

    @Test
    fun aConstructorAfterNew() {
        val (_, found) = hints("n := new book(")!!
        assertEquals(listOf(listOf("title: string")), found.map { it.parameters })
        assertTrue(found.single().isConstructor)
        val (_, generic) = hints("n := new holder<string>(")!!
        assertEquals("T replaced by the written argument", listOf(listOf("value: string")), generic.map { it.parameters })
    }

    @Test
    fun aGlobalFunctionAStaticFunctionAndAFunctionWithNoParameters() {
        assertEquals(listOf(listOf<String>()), hints("m := make_book(")!!.second.map { it.parameters })
        assertEquals(listOf(listOf("title: string")), hints("m := item.make(")!!.second.map { it.parameters })
        assertEquals("<no parameters>", ParameterHints.render(hints("m := make_book(")!!.second.single(), 0).first)
    }

    @Test
    fun nothingWhenTheCalleeIsUnknown() {
        assertNull(hints("nothing_like_it("))
        assertNull(hints("owner.no_such_function("))
    }

    // ---------------------------------------------------------------- ImportEdit

    @Test
    fun anImportIsAddedToTheListOrCreated() {
        fun apply(text: String, module: String): String? = ImportEdit.plan(text, module)?.applyTo(text)
        val one = "import (\n    other\n)"
        // the list is written again, one module on a line
        assertEquals("mod a;\nimport (\n    std.io,\n    other\n)\n", apply("mod a;\nimport ( std.io )\n", "other"))
        assertEquals("mod a;\nimport (\n    std.io,\n    std,\n    other\n);\n", apply("mod a;\nimport (std.io,std);\n", "other"))
        assertEquals("mod a;\n$one\n", apply("mod a;\nimport (  )\n", "other"))
        assertEquals("mod a;\n\n$one\n\ndef f() {}", apply("mod a;\n\ndef f() {}", "other"))
        assertEquals("a group is not the plain list", "$one\n\nimport ( x ) as g", apply("import ( x ) as g", "other"))
        assertEquals(
            "import (\n    platform,\n    platform.kernel,\n    other\n)\n",
            apply("import (\n    platform,\n    platform.kernel\n)\n", "other"),
        )
        assertNull("already imported", apply("import ( std.io )", "std.io"))
        assertEquals("$one\n\ndef f() {}", apply("def f() {}", "other"))
    }

    @Test
    fun anImportListInACommentIsNotTheFilesList() {
        val text = "mod a;\n\n/**\n *      import ( shown.only )\n */\nimport ( std.io )\n"
        assertEquals(
            "mod a;\n\n/**\n *      import ( shown.only )\n */\nimport (\n    std.io,\n    other\n)\n",
            ImportEdit.plan(text, "other")!!.applyTo(text),
        )
    }

    @Test
    fun aListWithACommentInItIsKeptAsItIsWritten() {
        fun apply(text: String, module: String): String? = ImportEdit.plan(text, module)?.applyTo(text)
        assertEquals(
            "import (\n    std.io,     // files\n    std,\n    other\n)\n",
            apply("import (\n    std.io,     // files\n    std\n)\n", "other"),
        )
        assertEquals(
            "import (\n    std,\n    std.io,     // files\n    other\n)\n",
            apply("import (\n    std,\n    std.io     // files\n)\n", "other"),
        )
        assertNull("already imported", apply("import (\n    std.io, // files\n    std\n)\n", "std.io"))
    }

    @Test
    fun theListAsThePluginWritesIt() {
        assertEquals("import (\n    std.testing,\n    main\n)", ImportList.text(listOf("std.testing", "main")))
    }

    // ---------------------------------------------------------------- CompletionSite

    @Test
    fun theKindsOfPlace() {
        fun kind(text: String) = CompletionSite.of(text, text.length, CodeTokens.scan(text)) { it == "list" }.kind
        assertEquals(SiteKind.MEMBER, kind("a.b."))
        assertEquals(SiteKind.MEMBER, kind("a?."))
        assertEquals(SiteKind.MEMBER, kind("a!!."))
        assertEquals(SiteKind.MEMBER, kind("self->"))
        assertEquals("a lambda arrow is not a member access", SiteKind.PLAIN, kind("x := { a -> "))
        assertEquals(SiteKind.MODULE_MEMBER, kind("std.io#"))
        assertEquals(SiteKind.MODULE_NAME, kind("import ( std.io, pla"))
        assertEquals(SiteKind.MODULE_NAME, kind("import (\n    platform,\n    platform."))
        assertEquals(SiteKind.PLAIN, kind("import ( std.io )\nx := y"))
        assertEquals(SiteKind.TYPE, kind("x : "))
        assertEquals(SiteKind.TYPE, kind("def f() : "))
        assertEquals(SiteKind.TYPE_NEW, kind("new "))
        assertEquals(SiteKind.TYPE, kind("class b base "))
        assertEquals(SiteKind.TYPE, kind("catch ("))
        assertEquals(SiteKind.TYPE, kind("x : list<"))
        assertEquals(SiteKind.PLAIN, kind("x := a < "))
        assertEquals(SiteKind.TYPE_OR_NAME, kind("x := c ? a : "))
        assertEquals(SiteKind.NOWHERE, kind("// comment"))
        assertEquals(SiteKind.NOWHERE, kind("x := \"text"))
        assertEquals(SiteKind.NOWHERE, kind("/* open comment"))
        assertEquals(SiteKind.PLAIN, kind("x := \"closed\" + "))
        assertEquals(SiteKind.PLAIN, kind("/* closed */ x"))
    }

    @Test
    fun thePrefixIsWhatWasTypedOfTheName() {
        val text = "a.b.fo"
        val site = CompletionSite.of(text, text.length, CodeTokens.scan(text)) { false }
        assertEquals("fo", site.prefix)
        assertEquals(4, site.prefixStart)
        val inner = "a.fo()"
        val middle = CompletionSite.of(inner, 4, CodeTokens.scan(inner)) { false }
        assertEquals("fo", middle.prefix)
        assertNotNull(middle)
    }

    // ---------------------------------------------------------------- arguments given by name, defaults, `...`

    @Test
    fun anArgumentWrittenWithItsNameSaysWhichParameterItIs() {
        val named = site("pad(\"a\", with: '*")!!
        assertEquals(1, named.argumentIndex)
        assertEquals("with", named.argumentName)
        assertEquals(1, named.positionalBefore)
        assertTrue(!named.afterNamed)
        val next = site("pad(\"a\", with: '+', ")!!
        assertNull("its name is not typed yet", next.argumentName)
        assertTrue(next.afterNamed)
        assertEquals(listOf("with"), next.otherNames)
        // the caret in front of a name that is there already, and a name behind the caret
        val text = "pad(\"a\", with: '+', width: 4)"
        val inside = site(text, text.indexOf("with"))!!
        assertEquals("with", inside.argumentName)
        assertEquals(listOf("width"), inside.otherNames)
        assertEquals("before a block", "times", site("repeat(times: ")!!.argumentName)
        assertEquals("a constructor", "label", site("new box(3, label: ")!!.argumentName)
        assertNull("the `:` of a choice is no name", site("f(c ? a : ")!!.argumentName)
        assertEquals("the names of a call inside are its own", listOf(null, "y"), site("f(g(x: 1), y: ")!!.argumentNames)
        assertEquals("... and a block's parameters the block's", listOf<String?>(null), site("run({ a: int -> a; }, ")!!.argumentNames)
    }

    /** As `hints`, when the compiler read `snapshot` (IndexFixture.rewritten). */
    private fun hintsWith(snapshot: String, code: String): Pair<CallSiteInfo, List<ParameterHint>>? {
        val at = snapshot.indexOf("    return count;")
        val text = snapshot.substring(0, at) + "    " + code + "\n" + snapshot.substring(at)
        return ParameterHints.overloads(shop.viewOf(snapshot, text), text, at + 4 + code.length)
    }

    /** The shop when `make` and `probe` have a default and `main` takes any number of texts. */
    private fun shopWithShapes(): String = shop.rewritten(
        "make(title: string) : item " to "make(title:string=\"\"):item",
        "owner: book) : long" to "owner:book=me):long",
        "main(args: string[]) : int" to "main(args: string...): int",
    )

    @Test
    fun aParameterIsShownWithItsDefaultAndItsDots() {
        val make = hintsWith(shopWithShapes(), "m := item.make(")!!.second.single()
        assertEquals(listOf("title: string = \"\""), make.parameters)
        assertTrue("its argument may be left out", make.takes(0) && make.takes(1) && !make.takes(2))
        assertTrue("so `item.make()` is a finished call", !ParameterHints.isUnfinished(CallShape(true, 0), listOf(make)))

        val probe = hintsWith(shopWithShapes(), "probe(names, ")!!.second.single()
        assertEquals(Triple("names: list<string>, owner: book = me", 21, 37), ParameterHints.render(probe, probe.current))
        assertTrue(!probe.takes(0) && probe.takes(1) && probe.takes(2) && !probe.takes(3))

        val main = hintsWith(shopWithShapes(), "main(\"a\", \"b\", ")!!.second.single()
        assertEquals(listOf("args: string..."), main.parameters)
        assertEquals("every further argument is one of its values", 0, main.current)
        assertTrue(main.takes(0) && main.takes(7))
    }

    @Test
    fun theParameterOfANamedArgumentIsTheCurrentOne() {
        val (site, found) = hints("names.insert(element: ")!!
        assertEquals(0, site.argumentIndex)
        assertEquals("the second parameter, though the argument is the first", 1, found.single().current)
        assertEquals(Triple("index: int, element: string", 12, 27), ParameterHints.render(found.single(), found.single().current))
        assertEquals("after a named argument the next has no parameter until its name is typed", -1, hints("names.insert(element: \"x\", ")!!.second.single().current)
        assertEquals(0, hints("names.insert(element: \"x\", index: ")!!.second.single().current)
        assertEquals("a name the function does not have", -1, hints("names.insert(nothing: ")!!.second.single().current)
        assertEquals("by position", 1, hints("names.insert(1, ")!!.second.single().current)
        assertEquals("one too many", -1, hints("names.insert(1, \"x\", ")!!.second.single().current)
        assertEquals("each overload has its own answer", listOf(0, 0), hints("names.at(index: ")!!.second.map { it.current })
    }
}
