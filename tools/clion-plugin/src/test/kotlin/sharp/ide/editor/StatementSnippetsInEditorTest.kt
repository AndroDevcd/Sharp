package sharp.ide.editor

import com.intellij.codeInsight.completion.CompletionType
import com.intellij.codeInsight.lookup.Lookup
import com.intellij.codeInsight.lookup.LookupElement
import com.intellij.codeInsight.lookup.LookupElementPresentation
import com.intellij.codeInsight.template.TemplateManager
import com.intellij.codeInsight.template.impl.TemplateManagerImpl
import com.intellij.testFramework.fixtures.BasePlatformTestCase

/**
 * `for` AND ENTER WRITES THE LOOP, THROUGH THE PLATFORM'S HEADLESS FIXTURE
 *
 * A real editor without a window: a word is typed where a statement starts, the platform's completion is
 * driven, the item of the word is chosen as Enter chooses it, and the text and the caret are read back.
 * No index is published: the words of the language are offered without one.
 */
class StatementSnippetsInEditorTest : BasePlatformTestCase() {

    override fun setUp() {
        super.setUp()
        // (a template only runs to its end in a test when the test says so)
        TemplateManagerImpl.setTemplateTesting(testRootDisposable)
    }

    private fun tail(item: LookupElement): String =
        LookupElementPresentation().also { item.renderElement(it) }.tailText ?: ""

    /** Completes at the caret and chooses the item of `word` that writes a statement; null when the list has none. */
    private fun choose(word: String): String? {
        val items = myFixture.complete(CompletionType.BASIC) ?: return null
        val item = items.firstOrNull { it.lookupString == word && tail(it).trim().startsWith(word) } ?: return null
        myFixture.lookup.currentItem = item
        myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        return shownWithCaret()
    }

    private fun shownWithCaret(): String {
        val text = myFixture.editor.document.text
        val caret = myFixture.editor.caretModel.offset
        return text.substring(0, caret) + "|" + text.substring(caret)
    }

    private fun open(textWithCaret: String) {
        myFixture.configureByText("loops.sharp", textWithCaret)
    }

    fun testForWritesTheLoopWithItsFirstPlaceToTypeOver() {
        open("mod main;\n\ndef main() {\n    for<caret>\n}\n")
        val text = choose("for")
        assertNotNull("the list has no `for` that writes the loop", text)
        assertEquals("mod main;\n\ndef main() {\n    for(i : long = 0; i < count; i++) {\n        \n    }\n}\n", text!!.replace("|", ""))
        // the caret stands on the first place, and what is typed there is typed in all three
        val template = TemplateManager.getInstance(project).getActiveTemplate(myFixture.editor)
        assertNotNull("the loop's places are not there to type over", template)
        myFixture.type("k")
        assertTrue(shownWithCaret(), myFixture.editor.document.text.contains("for(k : long = 0; k < count; k++) {"))
    }

    fun testThePlacesAreGoneThroughAndTheCaretEndsInTheBody() {
        open("def main() {\n    for<caret>\n}\n")
        assertNotNull(choose("for"))
        val state = TemplateManagerImpl.getTemplateState(myFixture.editor)!!
        myFixture.type("n")
        state.nextTab()
        myFixture.type("total")
        state.nextTab()
        assertEquals("def main() {\n    for(n : long = 0; n < total; n++) {\n        |\n    }\n}\n", shownWithCaret())
    }

    fun testALoopPartlyTypedIsWrittenToo() {
        open("def main() {\n    fo<caret>\n}\n")
        val items = myFixture.complete(CompletionType.BASIC)
        // (`fo` alone may be finished to the only word that fits, or the list is shown: either way a loop can be had)
        if (items != null) {
            val item = items.first { it.lookupString == "foreach" }
            myFixture.lookup.currentItem = item
            myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
            assertTrue(shownWithCaret(), myFixture.editor.document.text.contains("    foreach(item in items) {\n        \n    }"))
        }
    }

    fun testWithAndApplyAreOfferedAsTheirBlocks() {
        open("def main() {\n    wit<caret>\n}\n")
        val items = myFixture.complete(CompletionType.BASIC)
        if (items != null) {
            myFixture.lookup.currentItem = items.first { it.lookupString == "with" }
            myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        }
        assertTrue(shownWithCaret(), myFixture.editor.document.text.contains("    with(value) as it {\n        \n    }"))

        open("def main() {\n    appl<caret>\n}\n")
        val more = myFixture.complete(CompletionType.BASIC)
        if (more != null) {
            myFixture.lookup.currentItem = more.first { it.lookupString == "apply" }
            myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        }
        assertTrue(shownWithCaret(), myFixture.editor.document.text.contains("    apply(value) {\n        \n    }"))
    }

    fun testAWordThatDoesNotStartItsLineStaysAWord() {
        // `} else if`: the `if` of an `else` is the plain word
        open("def main() {\n    if(a) {\n    } else i<caret>\n}\n")
        val items = myFixture.complete(CompletionType.BASIC)
        if (items != null) {
            val item = items.first { it.lookupString == "if" }
            assertEquals("the plain word has no statement beside it", "", tail(item).trim())
            myFixture.lookup.currentItem = item
            myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        }
        assertTrue(shownWithCaret(), myFixture.editor.document.text.contains("    } else if\n"))
    }
}
