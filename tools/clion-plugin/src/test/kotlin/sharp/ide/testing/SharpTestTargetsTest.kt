package sharp.ide.testing

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * What can be run in a file that declares tests, found in its text: each test, each group by its
 * FULL name, all tests of the file; and the groups the file declares, for the group-name help.
 */
class SharpTestTargetsTest {
    private val text = """
        mod shop.basket_tests;

        import ( std.testing, shop )

        // tests "in a comment" { test "nothing" { } }
        tests "basket" {
            b : basket;
            before_each { b = new basket(); }

            test "a new basket is empty" {
                if(true) { expect(b.count() == 0); }
            }
            test "a \"quoted\" name" { }

            tests "three_things" {
                test "the total is their sum" { }
                for(n : int = 0; n < 3; n++) {
                    test "adds ${'$'}n" { }
                }
            }
            label := "tests \"in a text\" { }";
        }

        tests "ui.login" {
            test "costs ${'$'}${'$'}5" { }
        }

        test "prices are never negative" { }

        def helper() {
            tests "misplaced" { test "inside a function" { } }
        }
        class basket { def test(n: int) { } def run() { self.test(1); other.tests("x"); } }
        test "a second loose one" { }
    """.trimIndent()

    private val targets = SharpTestTargets.of(text, "basket_tests.sharp")

    private fun at(word: String): TestTarget? = targets.firstOrNull { it.offset == text.indexOf(word) }

    @Test
    fun aTestRunsAsItsGroupsFullNameAndItsName() {
        val test = at("test \"a new basket is empty\"")!!
        assertEquals(TestTargetKind.TEST, test.kind)
        assertEquals("a new basket is empty", test.title)
        assertEquals(listOf("basket > a new basket is empty"), test.filters)
        assertEquals("an escaped quote is the quote", listOf("basket > a \"quoted\" name"), at("test \"a \\\"quoted\\\" name\"")!!.filters)
        assertEquals("in a nested group", listOf("basket.three_things > the total is their sum"), at("test \"the total")!!.filters)
        assertEquals("`$$` is one dollar", listOf("ui.login > costs \$5"), at("test \"costs")!!.filters)
    }

    @Test
    fun aGroupRunsByItsFullName() {
        assertEquals(listOf("basket"), at("tests \"basket\"")!!.filters)
        assertEquals(TestTargetKind.GROUP, at("tests \"basket\"")!!.kind)
        assertEquals(listOf("basket.three_things"), at("tests \"three_things\"")!!.filters)
        assertEquals("a dotted name at the top is the full name", listOf("ui.login"), at("tests \"ui.login\"")!!.filters)
    }

    @Test
    fun aLooseTestIsInTheGroupOfTheFilesName() {
        assertEquals(listOf("basket_tests > prices are never negative"), at("test \"prices")!!.filters)
        assertEquals(listOf("basket_tests > a second loose one"), at("test \"a second loose one\"")!!.filters)
        assertEquals("sign_up", SharpTestTargets.defaultGroupName("C:/shop/tests/sign-up.sharp"))
        assertEquals("a_b", SharpTestTargets.defaultGroupName("/x/ a  b .sharp"))
        assertEquals("group", SharpTestTargets.defaultGroupName(""))
    }

    @Test
    fun theModulesNameRunsEveryGroupAtTheTopOfTheFile() {
        val file = targets.single { it.kind == TestTargetKind.FILE }
        assertEquals(text.indexOf("shop.basket_tests"), file.offset)
        assertEquals(listOf("basket", "ui.login", "basket_tests"), file.filters)
    }

    @Test
    fun whatCannotBeNamedOrIsNotATestGetsNothing() {
        assertNull("a name made while the program runs", at("test \"adds"))
        assertNull("in a comment", at("tests \"in a comment\""))
        assertNull("in a text", targets.firstOrNull { it.title.contains("in a text") })
        assertNull("a group in a function", at("tests \"misplaced\""))
        assertNull("a test in a function", at("test \"inside a function\""))
        assertNull("a function someone called test", at("test(n"))
        assertNull("a member called tests", at("tests(\"x\")"))
        // every target of the file, and no other
        assertEquals(
            listOf("FILE basket_tests.sharp", "GROUP basket", "TEST a new basket is empty", "TEST a \"quoted\" name",
                "GROUP basket.three_things", "TEST the total is their sum", "GROUP ui.login", "TEST costs \$5",
                "TEST prices are never negative", "TEST a second loose one"),
            targets.map { "${it.kind} ${it.title}" },
        )
    }

    @Test
    fun theGroupsOfTheFileByFullNameWithThePlaceOfTheirNames() {
        val file = SharpTestTargets.scan(text, "basket_tests.sharp")
        assertEquals(
            listOf("basket TOP", "basket.three_things NESTED", "ui.login TOP", "basket_tests FILE"),
            file.groups.map { "${it.fullName} ${it.kind}" },
        )
        val login = file.groups.single { it.fullName == "ui.login" }
        assertEquals("\"ui.login\"", text.substring(login.nameStart, login.nameEnd))
        // each part of a dotted name, with the full name it ends
        assertEquals(listOf("ui" to "ui", "ui.login" to "login"), SharpTestTargets.partsOf(text, login).map { it.first to text.substring(it.second.first, it.second.last + 1) })
        assertEquals(listOf("basket", "ui.login", "basket_tests"), file.roots)
    }

    @Test
    fun theTreeOfTheFileForTheStructureView() {
        val outline = SharpTestTargets.scan(text, "basket_tests.sharp").outline
        fun show(rows: List<TestOutline>, depth: Int = 0): List<String> = rows.flatMap { listOf("  ".repeat(depth) + it.label) + show(it.children, depth + 1) }
        assertEquals(
            listOf(
                "basket", "  basket > a new basket is empty", "  basket > a \"quoted\" name",
                "  basket.three_things", "    basket.three_things > the total is their sum",
                "ui.login", "  ui.login > costs \$5",
                "basket_tests", "  basket_tests > prices are never negative", "  basket_tests > a second loose one",
            ),
            show(outline),
        )
    }

    @Test
    fun whereTheCaretStands() {
        val file = SharpTestTargets.scan(text, "basket_tests.sharp")
        assertEquals(FileTests.Place.TOP, file.placeAt(text.indexOf("tests \"basket\"")))
        assertEquals(FileTests.Place.GROUP, file.placeAt(text.indexOf("b : basket")))
        assertEquals(FileTests.Place.OTHER, file.placeAt(text.indexOf("expect(b.count")))
        assertEquals("a group's block directly", FileTests.Place.GROUP, file.placeAt(text.indexOf("label :=")))
        assertEquals(FileTests.Place.OTHER, file.placeAt(text.indexOf("tests \"misplaced\"")))
    }

    @Test
    fun aNameBeingTypedIsReadToo() {
        val typing = "mod t;\n\ntests \"ui.\ntests \"basket\" {\n    tests \"thr\n}\n"
        val file = SharpTestTargets.scan(typing, "t.sharp")
        val first = file.nameSites.first()
        assertTrue(first.isGroup)
        assertTrue(first.atTop)
        assertFalse(first.closed)
        assertEquals("ui.", first.name)
        assertEquals(typing.indexOf("\"ui."), first.quote)
        val nested = file.nameSites.single { it.name == "thr" }
        assertFalse(nested.atTop)
        assertEquals("basket", nested.inGroup?.fullName)
        // the group declared on the next line is still a group
        assertEquals(listOf("basket"), file.groups.map { it.fullName })
    }

    /** The name on the line after the word is a declaration to the compiler (a token follows a token): here too. */
    @Test
    fun aNameOnTheNextLineIsADeclaration() {
        val text = "mod x;\ntests\n    \"a\" {\n    test\n        \"b\" { }\n}\n"
        assertEquals(listOf("a", "a > b"), SharpTestTargets.of(text, "x.sharp").filter { it.kind != TestTargetKind.FILE }.map { it.filters.single() })
        assertEquals(listOf("a"), SharpTestTargets.scan(text, "x.sharp").groups.map { it.fullName })
        assertTrue(SharpTestGroups.mayDeclareTests(text))
        assertTrue(SharpTestGroups.mayDeclareTests("tests /* x */ \"a\" { }"))
        assertFalse(SharpTestGroups.mayDeclareTests("tests\n;\ntest(1);"))
    }

    @Test
    fun groupNames() {
        assertTrue(SharpTestTargets.isDottedGroupName("ui.login"))
        assertTrue(SharpTestTargets.isDottedGroupName("2024_rules"))
        assertFalse(SharpTestTargets.isDottedGroupName("ui..login"))
        assertFalse(SharpTestTargets.isDottedGroupName("a view model"))
        assertEquals("ui.login", SharpTestTargets.parentOf("ui.login.errors"))
        assertNull(SharpTestTargets.parentOf("ui"))
        assertEquals("a_view_model", SharpTestTargets.asGroupName("a view model"))
    }
}
