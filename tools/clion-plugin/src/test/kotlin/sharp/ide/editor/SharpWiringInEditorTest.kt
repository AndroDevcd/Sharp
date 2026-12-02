package sharp.ide.editor

import com.intellij.codeInsight.daemon.GutterMark
import com.intellij.testFramework.fixtures.BasePlatformTestCase
import com.intellij.util.xmlb.XmlSerializerUtil
import sharp.ide.index.IndexFixture
import sharp.ide.members.SharpImplementMembersIntention
import sharp.ide.navigation.SharpGotoDeclarationHandler
import sharp.ide.run.AnalysisService
import sharp.ide.run.SavedText
import sharp.ide.run.Snapshot
import sharp.ide.settings.SharpApplicationSettings
import sharp.ide.settings.TranslateMode
import java.nio.file.Files
import java.nio.file.Path

/**
 * REPAIRS, MISSING MEMBERS, COMPONENT MARKS AND HINTS THROUGH THE PLATFORM'S HEADLESS FIXTURE
 *
 * A real editor without a window on a file of the real file system. The compiler's real output for
 * `index-fixtures/wiring` (a component, classes that owe functions, a misspelt name) is published as
 * AnalysisService would after a run; then Alt+Enter, the gutter and Ctrl+click are driven as the owner would.
 */
class SharpWiringInEditorTest : BasePlatformTestCase() {
    private lateinit var tempDir: Path
    private lateinit var savedSettings: SharpApplicationSettings.State
    private val fixture = IndexFixture("wiring")
    private val saved: String get() = fixture.savedText

    override fun setUp() {
        super.setUp()
        tempDir = Files.createTempDirectory("sharp-wiring")
        val state = SharpApplicationSettings.getInstance().state
        savedSettings = SharpApplicationSettings.State().also { XmlSerializerUtil.copyBean(state, it) }
        state.translateMode = TranslateMode.NEVER.name
    }

    override fun tearDown() {
        try {
            AnalysisService.getInstance(project).forgetAllRuns()
            XmlSerializerUtil.copyBean(savedSettings, SharpApplicationSettings.getInstance().state)
            tempDir.toFile().deleteRecursively()
        } finally {
            super.tearDown()
        }
    }

    /** Opens the sample with the caret inside the first `needle` and publishes the compiler's output for it. */
    private fun open(needle: String, into: Int = 1) {
        val real = tempDir.resolve("parts.sharp")
        Files.write(real, fixture.sourceBytes)
        val file = com.intellij.openapi.vfs.LocalFileSystem.getInstance().refreshAndFindFileByNioFile(real)!!
        myFixture.openFileInEditor(file)
        val loaded = fixture.load(tempDir, file.path)
        val service = AnalysisService.getInstance(project)
        service.publish(loaded.run, mapOf(file.path to Snapshot(saved, SavedText.hash(fixture.sourceBytes))))
        service.publishIndex(loaded.index)
        myFixture.editor.caretModel.moveToOffset(saved.indexOf(needle) + into)
    }

    private fun text(): String = myFixture.editor.document.text

    // ---------------------------------------------------------------- repairs

    fun testAltEnterOnAMisspeltNameChangesIt() {
        open("lenght + width", 2)
        myFixture.doHighlighting()
        val fix = myFixture.availableIntentions.single { it.text == "Change to `length`" }
        myFixture.launchAction(fix)
        assertEquals(saved.replace("lenght", "length"), text())
    }

    fun testNoRepairWhereNoneIsKnown() {
        open("draw_line(0", 3)
        myFixture.doHighlighting()
        assertTrue(myFixture.availableIntentions.none { it.familyName == "Sharp compiler repair" })
    }

    // ---------------------------------------------------------------- implement members

    private fun implementOffers() = myFixture.availableIntentions.filter { it.familyName == SharpImplementMembersIntention.FAMILY }

    fun testAltEnterOnAClassWritesTheFunctionsItOwes() {
        open("class empty_clock", 8)
        myFixture.doHighlighting()
        val offer = implementOffers().first()
        assertEquals("Implement 2 members", offer.text)
        myFixture.launchAction(offer)
        assertTrue(
            text(),
            text().contains(
                "class empty_clock : clock {\n" +
                    "    override def now_ms() : _int64 {\n" +
                    "        throw new not_implemented_error(\"now_ms\");\n" +
                    "    }\n\n" +
                    "    override def name() : string {\n" +
                    "        throw new not_implemented_error(\"name\");\n" +
                    "    }\n}",
            ),
        )
    }

    fun testOneMissingFunctionIsNamed() {
        open("class square", 8)
        assertEquals("Implement `area`", implementOffers().first().text)
    }

    fun testNothingIsOfferedOnAClassThatOwesNothingOrInsideABody() {
        open("class wall_clock", 8)
        assertTrue(implementOffers().isEmpty())
        open("return \"broken\"", 3)
        assertTrue(implementOffers().isEmpty())
    }

    // ---------------------------------------------------------------- components

    private fun gutterTexts(): List<String> = myFixture.findAllGutters().mapNotNull(GutterMark::getTooltipText)

    fun testTheGutterTiesRequestsAndDefinitionsTogether() {
        open("component {")
        val tips = gutterTexts()
        val line = saved.substring(0, saved.indexOf("single {")).count { it == '\n' } + 1
        assertEquals(3, tips.count { it == "Answered by `single` in parts.sharp:$line" })
        assertEquals(1, tips.count { it.startsWith("Answered by `factory`") })
        assertEquals(1, tips.count { it == "Replaces `single` in parts.sharp:$line for this test" })
        assertTrue(tips.toString(), tips.contains("Asked for in 4 places"))
        assertTrue(tips.toString(), tips.contains("Asked for in 1 place"))
    }

    fun testCtrlClickOnAGetGoesToTheDefinitionThatAnswersIt() {
        open("get<clock>()")
        val file = myFixture.file.virtualFile
        val target = SharpGotoDeclarationHandler.targetFor(project, file, text(), saved.indexOf("get<clock>()") + 1)!!
        assertEquals(file, target.first)
        assertEquals(saved.indexOf("single {"), target.second)
        val ofInject = SharpGotoDeclarationHandler.targetFor(project, file, text(), saved.indexOf("inject time") + 2)!!
        assertEquals(saved.indexOf("single {"), ofInject.second)
        val ofEngine = SharpGotoDeclarationHandler.targetFor(project, file, text(), saved.indexOf("get<engine>()") + 1)!!
        assertEquals(saved.indexOf("factory {"), ofEngine.second)
    }

    fun testCtrlClickOnAnOrdinaryNameStillGoesToItsDeclaration() {
        open("draw_line(0", 3)
        val target = SharpGotoDeclarationHandler.targetFor(project, myFixture.file.virtualFile, text(), saved.indexOf("draw_line(0") + 3)!!
        assertEquals(saved.indexOf("draw_line(x1"), target.second)
    }

    // ---------------------------------------------------------------- hints

    /** What a provider hands the editor: the offsets of its hints. */
    private fun hintOffsets(provider: com.intellij.codeInsight.hints.declarative.InlayHintsProvider): List<Int> {
        val offsets = ArrayList<Int>()
        val sink = object : com.intellij.codeInsight.hints.declarative.InlayTreeSink {
            override fun addPresentation(
                position: com.intellij.codeInsight.hints.declarative.InlayPosition,
                payloads: List<com.intellij.codeInsight.hints.declarative.InlayPayload>?,
                tooltip: String?,
                hintFormat: com.intellij.codeInsight.hints.declarative.HintFormat,
                builder: com.intellij.codeInsight.hints.declarative.PresentationTreeBuilder.() -> Unit,
            ) {
                offsets.add((position as com.intellij.codeInsight.hints.declarative.InlineInlayPosition).offset)
            }

            override fun whenOptionEnabled(optionId: String, block: () -> Unit) {}
        }
        val collector = provider.createCollector(myFixture.file, myFixture.editor) as com.intellij.codeInsight.hints.declarative.SharedBypassCollector
        // the platform shows the collector every element of the tree; it answers once
        collector.collectFromElement(myFixture.file, sink)
        myFixture.file.firstChild?.let { collector.collectFromElement(it, sink) }
        return offsets
    }

    fun testTheHintProvidersHandTheirHintsToTheEditor() {
        open("component {")
        val types = hintOffsets(sharp.ide.hints.SharpTypeHints())
        assertTrue(types.toString(), types.contains(saved.indexOf("now := get<clock>()") + 3))
        assertTrue(types.contains(saved.indexOf("motor := ") + 5))
        val names = hintOffsets(sharp.ide.hints.SharpParameterHints())
        val call = saved.indexOf("draw_line(0, 0, 40, 12)") + "draw_line(".length
        assertEquals(listOf(call, call + 3, call + 6, call + 10), names.take(4))
    }
}
