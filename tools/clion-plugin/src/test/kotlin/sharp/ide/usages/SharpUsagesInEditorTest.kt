package sharp.ide.usages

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
 * FIND USAGES, THE MARKS ON A NAME AND RENAME THROUGH THE PLATFORM'S HEADLESS FIXTURE
 *
 * A real editor without a window, on a file of the real file system (the places of a rename are found
 * again by path). The compiler's real output for `index-fixtures/completion` is published as
 * AnalysisService would after a run; the new name is answered through the handler's test hook.
 */
class SharpUsagesInEditorTest : BasePlatformTestCase() {
    private lateinit var tempDir: Path
    private lateinit var savedSettings: SharpApplicationSettings.State
    private val fixture = IndexFixture("completion")
    private val saved: String get() = fixture.savedText
    private val said = ArrayList<String>()

    override fun setUp() {
        super.setUp()
        tempDir = Files.createTempDirectory("sharp-usages-editor")
        val state = SharpApplicationSettings.getInstance().state
        savedSettings = SharpApplicationSettings.State().also { XmlSerializerUtil.copyBean(state, it) }
        state.translateMode = TranslateMode.NEVER.name
        SharpRenameHandler.messageInTests = { said.add(it) }
    }

    override fun tearDown() {
        try {
            SharpRenameHandler.askInTests = null
            SharpRenameHandler.messageInTests = null
            AnalysisService.getInstance(project).clearIndex()
            XmlSerializerUtil.copyBean(savedSettings, SharpApplicationSettings.getInstance().state)
            tempDir.toFile().deleteRecursively()
        } finally {
            super.tearDown()
        }
    }

    /** Opens the sample with `text` in the editor (the compiler saw `saved`) and the caret inside the first `needle`. */
    private fun open(needle: String, into: Int = 1, text: String = saved) {
        val real = tempDir.resolve("real-shop.sharp")
        Files.write(real, fixture.sourceBytes)
        val file = com.intellij.openapi.vfs.LocalFileSystem.getInstance().refreshAndFindFileByNioFile(real)!!
        myFixture.openFileInEditor(file)
        val loaded = fixture.load(tempDir, file.path)
        val service = AnalysisService.getInstance(project)
        service.publish(loaded.run, mapOf(file.path to Snapshot(saved, SavedText.hash(fixture.sourceBytes))))
        service.publishIndex(loaded.index)
        if (text != saved) com.intellij.openapi.command.WriteCommandAction.runWriteCommandAction(project) { myFixture.editor.document.setText(text) }
        myFixture.editor.caretModel.moveToOffset(text.indexOf(needle) + into)
    }

    private fun rename(to: String?) {
        SharpRenameHandler.askInTests = { to }
        SharpRenameHandler().invoke(project, myFixture.editor, myFixture.file, null)
    }

    private fun wholeWord(text: String, from: String, to: String) = text.replace(Regex("\\b" + Regex.escape(from) + "\\b"), to)

    // ---------------------------------------------------------------- rename

    fun testAFunctionIsRenamedWithItsCalls() {
        open("def label()", 5)
        rename("tag_line")
        assertEquals(wholeWord(saved, "label", "tag_line"), myFixture.editor.document.text)
        assertTrue(said.toString(), said.isEmpty())
        assertFalse("saved, so the compiler checks the result", com.intellij.openapi.fileEditor.FileDocumentManager.getInstance().isDocumentUnsaved(myFixture.editor.document))
    }

    fun testAClassIsRenamedFromAUseWithItsConstructor() {
        open("new book(\"x\")", 5)
        rename("volume")
        assertEquals(wholeWord(saved, "book", "volume"), myFixture.editor.document.text)
    }

    fun testAFieldIsRenamedAndNotTheParameterOfTheSameName() {
        open("title : string")
        rename("heading")
        val text = myFixture.editor.document.text
        assertTrue(text.contains("heading : string"))
        assertTrue("the parameter keeps its name", text.contains("item(title: string) { self->heading = title; }"))
        assertTrue(text.contains("owner.heading"))
    }

    fun testALocalIsRenamedInATextThatWasEditedSomewhereElse() {
        val edited = "// a new first line\n" + saved
        open("count := names", text = edited)
        rename("total")
        assertEquals(wholeWord(edited, "count", "total"), myFixture.editor.document.text)
    }

    fun testNothingChangesWithoutANewName() {
        open("def label()", 5)
        rename(null)
        assertEquals(saved, myFixture.editor.document.text)
        rename("label")
        assertEquals(saved, myFixture.editor.document.text)
    }

    fun testItRefusesInWords() {
        open("names.size()", 7)
        rename("length")
        assertEquals(saved, myFixture.editor.document.text)
        assertTrue(said.toString(), said.single().contains("standard library"))

        said.clear()
        rename("x")                                                // not reached: still the library name
        open("\"done: \"", 3)
        said.clear()
        rename("x")
        assertTrue(said.toString(), said.single().contains("does not know a name here"))

        said.clear()
        open("def label()", 5)
        rename("not a name")
        assertTrue(said.toString(), said.single().contains("is not a name"))
        assertEquals(saved, myFixture.editor.document.text)
    }

    fun testItRefusesWhenAUseWasEdited() {
        val edited = saved.replace("make_book().label()", "make_book().labels()")
        open("def label()", 5, text = edited)
        rename("tag_line")
        assertEquals(edited, myFixture.editor.document.text)
        assertTrue(said.toString(), said.single().contains("edited since"))
    }

    // ---------------------------------------------------------------- find usages, marks

    fun testTheUsageTargetAndItsPlaces() {
        open("def label()", 5)
        val targets = SharpUsageTargetProvider().getTargets(myFixture.editor, myFixture.file)!!
        val target = targets.single() as SharpUsageTarget
        assertEquals("label", target.name)
        val (usages, lost) = target.usages()
        assertEquals(0, lost)
        assertEquals(Regex("\\blabel\\b").findAll(saved).map { it.range.first }.toList(), usages.map { it.navigationOffset }.sorted())
    }

    fun testNoTargetOnATextOrAKeyword() {
        open("\"done: \"", 3)
        assertNull(SharpUsageTargetProvider().getTargets(myFixture.editor, myFixture.file))
        open("return count;", 2)
        assertNull(SharpUsageTargetProvider().getTargets(myFixture.editor, myFixture.file))
    }

    fun testTheNameUnderTheCaretIsMarkedInTheFile() {
        open("count := names")
        @Suppress("UNCHECKED_CAST")
        val handler = SharpHighlightUsagesFactory().createHighlightUsagesHandler(myFixture.editor, myFixture.file) as com.intellij.codeInsight.highlighting.HighlightUsagesHandlerBase<com.intellij.psi.PsiElement>
        handler.computeUsages(handler.targets)
        assertEquals(listOf(saved.indexOf("count := names")), handler.writeUsages.map { it.startOffset })
        assertEquals(listOf(saved.indexOf("count;")), handler.readUsages.map { it.startOffset })
    }
}
