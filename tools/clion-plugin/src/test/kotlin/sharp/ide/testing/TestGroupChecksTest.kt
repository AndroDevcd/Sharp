package sharp.ide.testing

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import sharp.ide.completion.TestCompletion

/**
 * THE HELP WITH GROUP NAMES, ON STRINGS: a full name declared twice, a parent declared nowhere (with the
 * closest name), the groups offered while a dotted name is typed, a parent's children in other files.
 */
class TestGroupChecksTest {
    private fun groupsOf(path: String, text: String) = TestGroupChecks.known(SharpTestTargets.scan(text, path.substringAfterLast('/')), path, text)

    private val ui = "mod ui_tests;\nimport ( std.testing )\ntests \"ui\" {\n    tests \"settings\" { }\n}\n"
    private val basket = "mod basket;\ntest \"loose\" { }\n"
    private val others = groupsOf("/p/tests/ui.sharp", ui) + groupsOf("/p/tests/basket.sharp", basket)

    private fun problems(text: String) = TestGroupChecks.problems(SharpTestTargets.scan(text, "login.sharp"), "/p/tests/login.sharp", others)

    @Test
    fun aParentDeclaredInAnotherFileIsFine() {
        assertEquals(emptyList<String>(), problems("tests \"ui.login\" { }\n").map { it.message })
    }

    @Test
    fun aFullNameDeclaredTwiceIsMarkedWithTheOtherPlace() {
        val found = problems("tests \"ui\" { }\n").single()
        assertEquals("E0941", found.code)
        assertEquals("two groups are called \"ui\"", found.message)
        assertEquals("/p/tests/ui.sharp", found.other!!.path)
        assertEquals(3, found.other!!.line)
        // a nested group of another file has a full name too, and so has a file's group of loose tests
        assertEquals("E0941", problems("tests \"ui.settings\" { }\n").single().code)
        assertEquals("two groups are called \"basket\"", problems("tests \"basket\" { }\n").single().message)
        // two in one file: both are marked
        assertEquals(2, problems("tests \"twice\" { }\ntests \"twice\" { }\n").size)
    }

    @Test
    fun aParentDeclaredNowhereIsMarkedWithTheClosestName() {
        val found = problems("tests \"iu.login\" { }\n").single()
        assertEquals("E0942", found.code)
        assertEquals("\"iu.login\" names the group \"iu\", which is declared nowhere", found.message)
        assertEquals("iu", found.missingParent)
        assertEquals("ui.login", found.closest)
        assertEquals("did you mean \"ui.login\"?", TestGroupChecks.helpOf(found))
        val far = problems("tests \"shop.login\" { }\n").single()
        assertNull("nothing close", far.closest)
        assertTrue(TestGroupChecks.helpOf(far).contains("`tests \"shop\" { }`"))
    }

    @Test
    fun aParentThatIsNestedOrAFilesLooseTestsIsMarkedToo() {
        assertEquals("\"ui.settings.dark\" names the group \"ui.settings\", which is declared inside \"ui\"", problems("tests \"ui.settings.dark\" { }\n").single().message)
        assertEquals("E0943", problems("tests \"basket.more\" { }\n").single().code)
    }

    @Test
    fun theGroupsOfferedWhileANameIsTyped() {
        val text = "mod login;\ntests \"ui.\n"
        val file = SharpTestTargets.scan(text, "login.sharp")
        val names = TestCompletion.groupNamesAt(file, text.length - 1, "/p/tests/login.sharp") { others + TestGroupChecks.known(file, "/p/tests/login.sharp", text) }!!
        assertEquals("ui.", names.prefix)
        assertEquals(listOf("ui.settings"), names.offered.map { it.fullName })
        // from the opening quote: every group of the program, each with its file
        val all = TestCompletion.groupNamesAt(file, text.indexOf('"') + 1, "/p/tests/login.sharp") { others }!!
        assertEquals("", all.prefix)
        assertEquals(listOf("basket basket.sharp", "ui ui.sharp", "ui.settings ui.sharp"), all.offered.map { it.fullName + " " + it.fileName })
        // inside a group a name is one word: nothing is offered (and nothing else either)
        val inner = "tests \"ui\" {\n    tests \"se\n}\n"
        val nested = TestCompletion.groupNamesAt(SharpTestTargets.scan(inner, "x.sharp"), inner.indexOf("se") + 2, "/p/x.sharp") { others }!!
        assertEquals(emptyList<KnownGroup>(), nested.offered)
        // not in a name: no answer here
        assertNull(TestCompletion.groupNamesAt(file, 3, "/p/tests/login.sharp") { others })
    }

    @Test
    fun theDeclarationWordsWhereADeclarationMayStart() {
        fun words(text: String): List<String> {
            val caret = text.indexOf('|')
            val clean = text.replace("|", "")
            val tokens = sharp.ide.lexer.CodeTokens.scan(clean).code.filter { it.end <= caret }
            return TestCompletion.wordsAt(SharpTestTargets.scan(clean), caret, tokens)
        }
        assertEquals(listOf("tests", "test"), words("mod a;\nimport ( std.testing )\n|"))
        assertEquals(listOf("tests", "test", "after_all", "after_each", "before_all", "before_each"), words("tests \"a\" {\n    x := 1;\n    |\n}\n"))
        assertEquals("in a test", emptyList<String>(), words("tests \"a\" {\n    test \"b\" {\n        |\n    }\n}\n"))
        assertEquals("in a function", emptyList<String>(), words("def f() {\n    |\n}\n"))
        assertEquals("inside brackets", emptyList<String>(), words("def f(|"))
        assertEquals("in an expression", emptyList<String>(), words("tests \"a\" {\n    x := |\n}\n"))
    }

    @Test
    fun aParentsChildrenInOtherFiles() {
        val login = groupsOf("/p/tests/login.sharp", "tests \"ui.login\" { }\ntests \"ui.login.errors\" { }\n")
        val all = others + login
        assertEquals(listOf("ui.login"), TestGroupChecks.childrenElsewhere("ui", "/p/tests/ui.sharp", all).map { it.fullName })
        assertEquals("not in the same file", emptyList<String>(), TestGroupChecks.childrenElsewhere("ui.login", "/p/tests/login.sharp", all).map { it.fullName })
        assertEquals("/p/tests/ui.sharp", TestGroupChecks.declarationOf("ui", all)!!.path)
    }

    @Test
    fun ctrlClickOnAPartOfADottedName() {
        val text = "tests \"a.b.c\" { }\n"
        assertEquals("a", SharpTestGroupNavigation.parentNameAt(text, text.indexOf("a.b"), "x.sharp"))
        assertEquals("a", SharpTestGroupNavigation.parentNameAt(text, text.indexOf("a.b") + 1, "x.sharp"))
        assertEquals("a.b", SharpTestGroupNavigation.parentNameAt(text, text.indexOf("b.c"), "x.sharp"))
        assertNull("the group's own name", SharpTestGroupNavigation.parentNameAt(text, text.indexOf("c\""), "x.sharp"))
        assertNull("the word", SharpTestGroupNavigation.parentNameAt(text, 1, "x.sharp"))
    }

    @Test
    fun theFileMadeForAMissingParent() {
        val (name, text) = TestGroupChecks.newParentFile("ui.admin") { false }
        assertEquals("ui_admin_tests.sharp", name)
        assertEquals("mod ui_admin_tests;\n\nimport (\n    std.testing\n)\n\ntests \"ui.admin\" {\n}\n", text)
        assertEquals("ui_tests_2.sharp", TestGroupChecks.newParentFile("ui") { it == "ui_tests.sharp" }.first)
        assertEquals(listOf("ui.admin"), SharpTestTargets.scan(text, name).groups.map { it.fullName })
    }

    @Test
    fun aFileThatCannotDeclareTestsIsNotRead() {
        assertTrue(SharpTestGroups.mayDeclareTests("tests \"a\" { }"))
        assertTrue(SharpTestGroups.mayDeclareTests("x;\ntest  \"a\" { }"))
        assertTrue(!SharpTestGroups.mayDeclareTests("def test(n: int) { tests := 1; }"))
    }
}
