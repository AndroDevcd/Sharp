package sharp.ide.editor

import com.intellij.codeInsight.completion.CompletionType
import com.intellij.codeInsight.lookup.Lookup
import com.intellij.codeInsight.lookup.LookupElement
import com.intellij.codeInsight.lookup.LookupElementPresentation
import com.intellij.testFramework.fixtures.BasePlatformTestCase
import com.intellij.util.xmlb.XmlSerializerUtil
import sharp.ide.index.IndexFixture
import sharp.ide.run.AnalysisService
import sharp.ide.run.SavedText
import sharp.ide.run.Snapshot
import sharp.ide.settings.SharpApplicationSettings
import sharp.ide.settings.TranslateMode
import java.nio.file.Files
import java.nio.file.Path

/**
 * CHOOSING A FUNCTION TO OVERRIDE FROM THE LIST, THROUGH THE PLATFORM'S HEADLESS FIXTURE
 *
 * The compiler's real output for `index-fixtures/overrides` is published as AnalysisService would after a
 * run; then letters are typed into a class's body and the platform's completion is driven: the item
 * shows the member it writes, and choosing it writes `override def ... {`, an empty line with the caret
 * on it, and `}`.
 */
class OverrideCompletionInEditorTest : BasePlatformTestCase() {
    private lateinit var tempDir: Path
    private lateinit var savedSettings: SharpApplicationSettings.State
    private val fixture = IndexFixture("overrides")
    private val saved: String get() = fixture.savedText

    override fun setUp() {
        super.setUp()
        tempDir = Files.createTempDirectory("sharp-override-completion")
        val state = SharpApplicationSettings.getInstance().state
        savedSettings = SharpApplicationSettings.State().also { XmlSerializerUtil.copyBean(state, it) }
        state.translateMode = TranslateMode.NEVER.name
    }

    override fun tearDown() {
        try {
            AnalysisService.getInstance(project).clearIndex()
            XmlSerializerUtil.copyBean(savedSettings, SharpApplicationSettings.getInstance().state)
            tempDir.toFile().deleteRecursively()
        } finally {
            super.tearDown()
        }
    }

    /** The sample with `typed` and the caret on a new line after `line`, in the editor, the compiler's output published. */
    private fun typeAfter(line: String, typed: String) {
        val at = saved.indexOf(line + "\n") + line.length + 1
        val text = saved.substring(0, at) + "    " + typed + "<caret>\n" + saved.substring(at)
        val virtualFile = myFixture.configureByText("parts.sharp", text).virtualFile
        val loaded = fixture.load(tempDir, virtualFile.path)
        val service = AnalysisService.getInstance(project)
        service.publish(loaded.run, mapOf(virtualFile.path to Snapshot(saved, SavedText.hash(fixture.sourceBytes))))
        service.publishIndex(loaded.index)
    }

    private fun shown(item: LookupElement): String =
        LookupElementPresentation().also { item.renderElement(it) }.itemText ?: ""

    /** Completes, chooses the override of `name` (when the list opens at all) and gives the text with `|` at the caret. */
    private fun chooseOverride(name: String): String {
        val items = myFixture.complete(CompletionType.BASIC)
        if (items != null) {
            val item = myFixture.lookup.items.firstOrNull { it.lookupString == name && shown(it).startsWith("override def ") }
            assertNotNull("no override of `$name` in " + myFixture.lookup.items.map { shown(it) }, item)
            myFixture.lookup.currentItem = item
            myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        }
        val text = myFixture.editor.document.text
        val caret = myFixture.editor.caretModel.offset
        return text.substring(0, caret) + "|" + text.substring(caret)
    }

    fun testAFunctionWithoutABodyInTheBaseClassIsWrittenWhole() {
        typeAfter("class circle base shape {", "ar")
        val items = myFixture.complete(CompletionType.BASIC)!!
        assertEquals("the owed function heads the list: " + items.map { shown(it) }, "override def area() : decimal {...}", shown(items.first()))
        val area = myFixture.lookup.items.first { shown(it) == "override def area() : decimal {...}" }
        val presentation = LookupElementPresentation().also { area.renderElement(it) }
        assertEquals("shape", presentation.typeText)
        myFixture.lookup.currentItem = area
        myFixture.finishLookup(Lookup.NORMAL_SELECT_CHAR)
        val text = myFixture.editor.document.text
        val caret = myFixture.editor.caretModel.offset
        assertTrue(text, text.contains("class circle base shape {\n    override def area() : decimal {\n        \n    }\n}"))
        assertEquals(text.indexOf("override def area() : decimal {\n") + "override def area() : decimal {\n        ".length, caret)
    }

    fun testAfterDefOnlyOverrideIsPutInFront() {
        typeAfter("class empty_clock : clock {", "def now")
        val result = chooseOverride("now_ms")
        assertTrue(result, result.contains("class empty_clock : clock {\n    override def now_ms() : _int64 {\n        |\n    }\n}"))
    }

    fun testAnInterfaceOfAnInterfaceAfterOverride() {
        typeAfter("class empty_clock : clock {", "override na")
        val result = chooseOverride("name")
        assertTrue(result, result.contains("class empty_clock : clock {\n    override def name() : string {\n        |\n    }\n}"))
    }
}
