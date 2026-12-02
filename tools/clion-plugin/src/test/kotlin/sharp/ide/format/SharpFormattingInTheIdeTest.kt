package sharp.ide.format

import com.intellij.formatting.service.AsyncDocumentFormattingService
import com.intellij.formatting.service.FormattingService
import com.intellij.openapi.extensions.ExtensionPointName
import com.intellij.psi.codeStyle.lineIndent.LineIndentProvider
import com.intellij.testFramework.fixtures.BasePlatformTestCase

/**
 * REFORMAT CODE AND ENTER, IN THE PLATFORM'S HEADLESS TEST FIXTURE
 *
 * The style itself is tested on strings (SharpFormatterTest, SharpLineIndentTest). These tests
 * prove the two sockets: the editor's own "Reformat Code" action reaches SharpFormatter, and the
 * Enter key reaches SharpLineIndent.
 *
 * The two classes are plugged in here when plugin.xml does not list them (the tests then still
 * prove the classes; with the lines in plugin.xml they prove the registration too).
 */
class SharpFormattingInTheIdeTest : BasePlatformTestCase() {
    private val lineIndentProviders = ExtensionPointName.create<LineIndentProvider>("com.intellij.lineIndentProvider")

    override fun setUp() {
        super.setUp()
        if (FormattingService.EP_NAME.extensionList.none { it is SharpFormattingService }) {
            FormattingService.EP_NAME.point.registerExtension(SharpFormattingService(), testRootDisposable)
        }
        if (lineIndentProviders.extensionList.none { it is SharpLineIndentProvider }) {
            lineIndentProviders.point.registerExtension(SharpLineIndentProvider(), testRootDisposable)
        }
    }

    private fun reformat(text: String): String {
        myFixture.configureByText("a.sharp", text)
        // the service answers in the background in the IDE; a test waits for the answer
        myFixture.editor.document.putUserData(AsyncDocumentFormattingService.FORMAT_DOCUMENT_SYNCHRONOUSLY, true)
        myFixture.performEditorAction("ReformatCode")
        return myFixture.editor.document.text
    }

    fun testReformatCodeFormatsTheWholeFile() {
        val result = reformat("class point {\nx : int;\n  def sum() : int { a(); return x; }\n}\n")
        assertEquals("class point {\n    x : int;\n    def sum() : int {\n        a();\n        return x;\n    }\n}\n", result)
    }

    fun testReformatCodeGivesTheComposeLook() {
        val result = reformat("def f() : element {\n    return row(modifier().fill_width().padding(8)) {\n        a();\n    }.gap(8).align(CENTER);\n}\n")
        assertEquals(
            "def f() : element {\n    return row(\n        modifier()\n            .fill_width()\n            .padding(8)\n    ) {\n        a();\n    }\n" +
                "        .gap(8)\n        .align(CENTER);\n}\n",
            result,
        )
    }

    fun testAFileAlreadyInTheStyleIsNotChanged() {
        val text = "mod a;\n\ndef f() {\n    x := 1;\n}\n"
        assertEquals(text, reformat(text))
    }

    fun testAFileOfAnotherLanguageIsNotOurs() {
        val file = myFixture.configureByText("a.txt", "def f() {\nx;\n}\n")
        assertFalse(SharpFormattingService().canFormat(file))
        assertTrue(SharpFormattingService().canFormat(myFixture.configureByText("b.sharp", "mod b;\n")))
    }

    fun testEnterInsideABlockStandsOneLevelIn() {
        myFixture.configureByText("a.sharp", "def f() {<caret>\n}\n")
        myFixture.type('\n')
        myFixture.type("x")
        assertEquals("def f() {\n    x\n}\n", myFixture.editor.document.text)
    }

    fun testEnterAfterAStatementStaysAtItsDepth() {
        myFixture.configureByText("a.sharp", "class a {\n    def f() {\n        x := 1;<caret>\n    }\n}\n")
        myFixture.type('\n')
        myFixture.type("y")
        assertEquals("class a {\n    def f() {\n        x := 1;\n        y\n    }\n}\n", myFixture.editor.document.text)
    }

    fun testEnterInAChainGoesOnWithTheChain() {
        myFixture.configureByText("a.sharp", "def f() {\n    return text(words)\n        .size(12)<caret>\n}\n")
        myFixture.type('\n')
        myFixture.type(".bold();")
        assertEquals("def f() {\n    return text(words)\n        .size(12)\n        .bold();\n}\n", myFixture.editor.document.text)
    }

    fun testEnterAfterAnOpenCallStandsOneLevelIn() {
        myFixture.configureByText("a.sharp", "def f() {\n    return row(<caret>\n}\n")
        myFixture.type('\n')
        myFixture.type("a")
        assertEquals("def f() {\n    return row(\n        a\n}\n", myFixture.editor.document.text)
    }
}
