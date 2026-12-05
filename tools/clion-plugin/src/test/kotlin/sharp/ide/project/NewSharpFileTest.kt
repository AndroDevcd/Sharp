package sharp.ide.project

import com.intellij.openapi.command.WriteCommandAction
import com.intellij.psi.PsiFile
import com.intellij.testFramework.fixtures.BasePlatformTestCase
import com.intellij.util.IncorrectOperationException
import sharp.ide.language.SharpFile

/**
 * NEW > SHARP FILE: the module comes from the folders below `src`, a file is its module line, a
 * class is that and an empty class with an empty constructor (NewSharpFile.kt).
 */
class NewSharpFileTest : BasePlatformTestCase() {

    private fun create(folder: String, typed: String, kind: String): PsiFile {
        val directory = myFixture.psiManager.findDirectory(myFixture.tempDirFixture.findOrCreateDir(folder))!!
        return WriteCommandAction.writeCommandAction(project).compute<PsiFile, RuntimeException> {
            SharpNewFiles.create(directory, typed, kind)
        }
    }

    fun testTheModuleIsTheFoldersBelowSrc() {
        assertEquals("gui.screens", SharpNewFiles.moduleOf("C:\\work\\shop\\src\\gui\\screens"))
        assertEquals("gui.screens", SharpNewFiles.moduleOf("/home/pi/shop/src/gui/screens/"))
        assertEquals("gui", SharpNewFiles.moduleOf("/home/src/shop/src/gui"))          // the nearest src
        assertEquals("my_app.v2", SharpNewFiles.moduleOf("/shop/src/my-app/v2"))       // a name the language takes
    }

    fun testNoSrcAboveOrRightInSrcIsNoModule() {
        assertEquals("", SharpNewFiles.moduleOf("/home/pi/shop/gui/screens"))
        assertEquals("", SharpNewFiles.moduleOf("/home/pi/shop/src"))
        assertEquals("", SharpNewFiles.moduleOf("/home/pi/shop/source/gui"))           // only a folder NAMED src
    }

    fun testAFileIsItsModuleLine() {
        val made = SharpNewFiles.fileText("gui.screens")
        assertEquals("mod gui.screens;\n", made.text)
        assertEquals(made.text.length, made.cursor)
    }

    fun testWithNoModuleTheCursorWaitsWhereItsNameGoes() {
        val file = SharpNewFiles.fileText("")
        assertEquals("mod ;\n", file.text)
        assertEquals(4, file.cursor)
        val type = SharpNewFiles.classText("", "home")
        assertTrue(type.text.startsWith("mod ;\n"))
        assertEquals(4, type.cursor)
    }

    fun testAClassIsEmptyWithAnEmptyConstructor() {
        val made = SharpNewFiles.classText("gui.screens", "home")
        assertEquals("mod gui.screens;\n\nclass home {\n    home() {\n    }\n}\n", made.text)
        assertEquals("mod gui.screens;\n\nclass home {".length, made.cursor)
        assertTrue(SharpNewFiles.classText("app", "home-screen").text.contains("class home_screen {\n    home_screen() {"))
    }

    fun testAUnitTestIsAGroupNamedAfterWhatItTestsWithOneSmallTest() {
        val made = SharpNewFiles.unitTestText("shop", "basket-tests")
        assertEquals(
            "mod shop;\n\nimport (\n    std.testing\n)\n\n" +
                "tests \"basket\" {\n    test \"one and one is two\" {\n" +
                "        expect(1 + 1).should_be(2);\n    }\n}\n",
            made.text)
        assertTrue(made.text.substring(made.cursor).startsWith("expect(1 + 1)"))
        assertEquals(4, SharpNewFiles.unitTestText("", "basket_tests").cursor)
        // a name that is no group's name is made one: what the compiler's E0107 help would write
        assertTrue(SharpNewFiles.unitTestText("shop", "2024 rules").text.contains("tests \"2024_rules_tests\" {"))
    }

    /** The file's name is the group of its loose tests: a loose test added below the template's group is no second "basket_tests". */
    fun testALooseTestAddedToTheTemplateMakesNoNameTwice() {
        for (name in listOf("basket_tests", "basket_test", "basket", "login_screen_tests")) {
            for (made in listOf(SharpNewFiles.unitTestText("shop", name), SharpNewFiles.uiTestText("shop", name))) {
                val text = made.text + "\ntest \"a loose one\" { }\n"
                val scanned = sharp.ide.testing.SharpTestTargets.scan(text, "$name.sharp")
                val problems = sharp.ide.testing.TestGroupChecks.problems(scanned, "/p/$name.sharp", emptyList())
                assertEquals("$name: ${problems.map { it.message }}", emptyList<String>(), problems.map { it.message })
            }
        }
        assertEquals("basket", SharpNewFiles.groupNameFor("basket_tests"))
        assertEquals("basket", SharpNewFiles.groupNameFor("basket-test"))
        assertEquals("basket_tests", SharpNewFiles.groupNameFor("basket"))
        assertEquals("tests_tests", SharpNewFiles.groupNameFor("tests"))
    }

    fun testAUiTestImportsTheUiTestingAndChecksWhatAScreenSays() {
        val made = SharpNewFiles.uiTestText("shop", "login_screen_tests")
        assertTrue(made.text.startsWith("mod shop;\n\nimport (\n    std.testing,\n    std.guikit.*,\n    std.guikit.testing\n)\n\ntests \"login_screen\" {\n"))
        // a UI test is an ordinary test declaration that calls set_content
        assertTrue(made.text.contains("tests \"login_screen\" {\n    test \"the screen says hello\" {\n        set_content {\n"))
        assertTrue(made.text.contains("        on_tag(\"greeting\").should_say(\"Hello\");\n    }\n}\n"))
        assertTrue(made.text.substring(made.cursor).startsWith("set_content {"))
        // and the editor's test arrows find it as a test of the group
        val scanned = sharp.ide.testing.SharpTestTargets.scan(made.text, "login_screen_tests.sharp")
        assertEquals(listOf("login_screen" to "the screen says hello"), scanned.tests.map { it.group to it.name })
    }

    fun testATestFileIsMade() {
        val made = create("shop/src/checks", "basket_tests", SharpNewFiles.UNIT_TEST)
        assertTrue(made.text.startsWith("mod checks;\n\nimport (\n    std.testing\n)\n\ntests \"basket\" {"))
        assertTrue(create("shop/src/checks", "home_tests", SharpNewFiles.UI_TEST).text.contains("    test \"the screen says hello\" {\n        set_content {"))
    }

    fun testANewProjectsFirstTestIsADeclaration() {
        val text = SharpProjectFiles.newTestsText()
        assertTrue(text, text.contains("tests \"hello_world\" {\n    test \"the program greets\" {\n"))
        assertFalse("no main runs it", text.contains("def main"))
        // and the arrows find it
        assertEquals(listOf("hello_world", "hello_world > the program greets"),
            sharp.ide.testing.SharpTestTargets.of(text, "main_tests.sharp").filter { it.kind != sharp.ide.testing.TestTargetKind.FILE }.map { it.filters.single() })
    }

    fun testTheTypedName() {
        assertEquals("home", SharpNewFiles.plainName("home"))
        assertEquals("home", SharpNewFiles.plainName(" screens/home.sharp "))
        assertEquals(listOf("screens", "wide"), SharpNewFiles.foldersOf("screens\\wide/home"))
        assertNull(SharpNewFiles.problemWith("screens/home"))
        assertNotNull(SharpNewFiles.problemWith("  "))
        assertNotNull(SharpNewFiles.problemWith("screens/"))
        assertNotNull(SharpNewFiles.problemWith("what?"))
    }

    fun testAFileIsMadeInTheFolder() {
        val made = create("shop/src/gui/screens", "home", SharpNewFiles.FILE)
        assertEquals("home.sharp", made.name)
        assertTrue(made is SharpFile)
        assertEquals("mod gui.screens;\n", made.text)
        assertTrue(made.virtualFile.path.endsWith("shop/src/gui/screens/home.sharp"))
    }

    fun testAClassIsMadeAndFoldersInTheNameToo() {
        val made = create("shop/src/gui", "screens/detail.sharp", SharpNewFiles.CLASS)
        assertTrue(made.virtualFile.path.endsWith("shop/src/gui/screens/detail.sharp"))
        assertEquals("mod gui.screens;\n\nclass detail {\n    detail() {\n    }\n}\n", made.text)
    }

    // (the test's own folder is named `src`, so "no src above the file" cannot be made here: a file
    //  right in the nearest src stands for the blank module line)
    fun testRightInSrcTheModuleIsLeftBlank() {
        assertEquals("mod ;\n", create("shop/src", "scratch", SharpNewFiles.FILE).text)
    }

    fun testAFileThatIsThereIsNotOverwritten() {
        val first = create("shop/src", "main", SharpNewFiles.CLASS)
        try {
            create("shop/src", "main", SharpNewFiles.FILE)
            fail("a second main.sharp was made")
        } catch (_: IncorrectOperationException) {
            assertTrue(first.text.contains("class main"))
        }
    }
}
