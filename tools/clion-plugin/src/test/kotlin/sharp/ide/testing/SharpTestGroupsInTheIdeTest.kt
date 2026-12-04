/*
 * THE HELP WITH GROUP NAMES, inside the IDE's test environment, on a Sharp project on disk:
 *
 *     shop/settings.json
 *     shop/tests/ui.sharp          tests "ui" { tests "settings" { } }
 *     shop/tests/login.sharp       the file being typed
 *
 * A duplicate and a missing parent are marked as typed, with their fixes; `tests "ui.` offers the
 * groups of the project; Ctrl+click on `ui` goes to ui.sharp; ui.sharp gets an arrow to its child in
 * login.sharp; the Structure view lists the groups and tests by full name.
 */
package sharp.ide.testing

import com.intellij.codeInsight.daemon.impl.HighlightInfo
import com.intellij.lang.annotation.HighlightSeverity
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.VfsUtil
import com.intellij.psi.PsiManager
import com.intellij.testFramework.fixtures.BasePlatformTestCase
import sharp.ide.paths.ProgramFiles
import java.io.File
import java.nio.file.Files

class SharpTestGroupsInTheIdeTest : BasePlatformTestCase() {
    private lateinit var base: File
    private lateinit var login: File

    override fun setUp() {
        super.setUp()
        base = Files.createTempDirectory("sharp-groups").toFile().canonicalFile
        File(base, "shop/tests").mkdirs()
        File(base, "shop/settings.json").writeText("{ \"name\": \"shop\", \"output\": \"shop\" }\n")
        File(base, "shop/tests/ui.sharp").writeText("mod ui_tests;\n\nimport ( std.testing )\n\ntests \"ui\" {\n    tests \"settings\" { }\n}\n")
        login = File(base, "shop/tests/login.sharp")
        login.writeText("mod login_tests;\n")
        // the folder is part of the project, as a project's code is (the platform highlights only that in full)
        root = LocalFileSystem.getInstance().refreshAndFindFileByIoFile(base)!!
        com.intellij.testFramework.PsiTestUtil.addContentRoot(module, root)
    }

    private lateinit var root: com.intellij.openapi.vfs.VirtualFile

    override fun tearDown() {
        try {
            com.intellij.testFramework.PsiTestUtil.removeContentEntry(module, root)
            base.deleteRecursively()
        } finally {
            super.tearDown()
        }
    }

    /** Opens login.sharp with `text` in the editor (`<caret>` marks the caret). */
    private fun type(text: String) {
        val file = LocalFileSystem.getInstance().refreshAndFindFileByIoFile(login)!!
        myFixture.openFileInEditor(file)
        val caret = text.indexOf("<caret>")
        val clean = text.replace("<caret>", "")
        com.intellij.openapi.command.WriteCommandAction.runWriteCommandAction(project) { myFixture.editor.document.setText(clean) }
        if (caret >= 0) myFixture.editor.caretModel.moveToOffset(caret)
        com.intellij.psi.PsiDocumentManager.getInstance(project).commitAllDocuments()
    }

    private fun errors(): List<HighlightInfo> = myFixture.doHighlighting().filter { it.severity == HighlightSeverity.ERROR }

    fun testADuplicateIsMarkedAsItIsTypedAndLeadsToTheOtherPlace() {
        type("mod login_tests;\n\ntests \"ui\" { }\n")
        val all = errors()
        val mark = all.singleOrNull { it.description == "two groups are called \"ui\"" }
            ?: error("marks: ${all.map { it.description }}; found: ${SharpTestGroupAnnotator.problemsOf(myFixture.file).map { it.message }}")
        assertEquals("\"ui\"", myFixture.editor.document.text.substring(mark.startOffset, mark.endOffset))
        assertTrue(mark.toolTip!!, mark.toolTip!!.contains("ui.sharp:5"))
        myFixture.editor.caretModel.moveToOffset(mark.startOffset + 1)
        assertNotNull(myFixture.availableIntentions.firstOrNull { it.text == "Go to the other \"ui\"" })
    }

    fun testAMissingParentIsMarkedWithItsFixes() {
        type("mod login_tests;\n\ntests \"iu.login\" { }\n")
        val mark = errors().single { it.description == "\"iu.login\" names the group \"iu\", which is declared nowhere" }
        myFixture.editor.caretModel.moveToOffset(mark.startOffset + 2)
        val fixes = myFixture.availableIntentions.map { it.text }
        assertTrue(fixes.toString(), "Change to \"ui.login\" (the closest declared group)" in fixes)
        assertTrue(fixes.toString(), "Create `tests \"iu\" { }` in tests/iu_tests.sharp" in fixes)

        // the typo fixed: no mark any more
        myFixture.launchAction(myFixture.findSingleIntention("Change to \"ui.login\" (the closest declared group)"))
        assertTrue(myFixture.editor.document.text.contains("tests \"ui.login\" { }"))
        assertTrue(errors().none { it.description?.contains("declared nowhere") == true })
    }

    fun testTheMissingParentIsMadeInANewFileOfTheTestsFolder() {
        type("mod login_tests;\n\ntests \"admin.login\" { }\n")
        val fix = CreateParentGroupFix("admin", ProgramFiles.normalise(File(base, "shop/tests").path))
        val made = fix.create(project)!!
        assertEquals("admin_tests.sharp", made.name)
        assertEquals("mod admin_tests;\n\nimport (\n    std.testing\n)\n\ntests \"admin\" {\n}\n", VfsUtil.loadText(made))
        // the parent is declared now
        assertTrue(errors().none { it.description?.contains("declared nowhere") == true })
    }

    /**
     * `tests "u` offers `ui.` - the group at the top of ui.sharp, as a parent - and shows `ui.settings`
     * (a group inside it) as taken. Nothing is ever written in by itself, and nothing chosen writes a
     * name that is declared already.
     */
    fun testTheGroupsOfTheProjectAreOfferedInADottedName() {
        type("mod login_tests;\n\ntests \"u<caret>\n")
        myFixture.completeBasic()
        val offered = myFixture.lookupElementStrings
        assertNotNull(offered)
        assertEquals(listOf("ui.", "ui.settings"), offered!!.sorted())

        // `ui.`: the one name that starts so is taken - it is shown, never written in
        type("mod login_tests;\n\ntests \"ui.<caret>\n")
        val items = myFixture.completeBasic()
        assertNotNull("a list, not a name written in", items)
        assertEquals(listOf("ui.settings"), myFixture.lookupElementStrings)
        assertEquals("mod login_tests;\n\ntests \"ui.\n", myFixture.editor.document.text)
        // choosing it leaves what was typed
        myFixture.finishLookup(com.intellij.codeInsight.lookup.Lookup.NORMAL_SELECT_CHAR)
        assertEquals("mod login_tests;\n\ntests \"ui.\n", myFixture.editor.document.text)

        // choosing the parent writes `ui.`, the caret after the dot
        type("mod login_tests;\n\ntests \"u<caret>\n")
        myFixture.completeBasic()
        myFixture.lookup.currentItem = myFixture.lookupElements!!.first { it.lookupString == "ui." }
        myFixture.finishLookup(com.intellij.codeInsight.lookup.Lookup.NORMAL_SELECT_CHAR)
        assertEquals("mod login_tests;\n\ntests \"ui.\n", myFixture.editor.document.text)
        assertEquals(myFixture.editor.document.text.indexOf("ui.") + 3, myFixture.editor.caretModel.offset)
    }

    /**
     * Highlighting a file with many texts reads the other files of the program once, not once per text;
     * a second pass with nothing changed reads them not at all, and a change in another file is seen.
     */
    fun testTheOtherFilesAreReadOncePerChangeNotPerText() {
        val many = (1..60).joinToString("") { "    test \"number $it\" { expect(\"$it\").should_be(\"$it\"); }\n" }
        type("mod login_tests;\n\ntests \"ui.login\" {\n$many}\n")
        val groups = SharpTestGroups.getInstance(project)
        val before = groups.gatherings.get()
        errors()
        assertTrue("gathered ${groups.gatherings.get() - before} times", groups.gatherings.get() - before <= 1)
        val after = groups.gatherings.get()
        myFixture.file.virtualFile.let { groups.othersAround(it); groups.othersAround(it) }
        assertEquals("nothing changed: nothing gathered", after, groups.gatherings.get())
        // typing in this file does not make the others be read again
        com.intellij.openapi.command.WriteCommandAction.runWriteCommandAction(project) { myFixture.editor.document.insertString(0, " ") }
        com.intellij.psi.PsiDocumentManager.getInstance(project).commitAllDocuments()
        groups.othersAround(myFixture.file.virtualFile)
        assertEquals(after, groups.gatherings.get())
        // another file changes on disk: read again, and its new group is there
        File(base, "shop/tests/ui.sharp").writeText("mod ui_tests;\n\ntests \"ui\" { }\ntests \"admin\" { }\n")
        // (the platform's file watcher refreshes the file system; here it is done by hand)
        VfsUtil.markDirtyAndRefresh(false, false, false, File(base, "shop/tests/ui.sharp"))
        assertTrue(groups.othersAround(myFixture.file.virtualFile).any { it.fullName == "admin" })
        assertEquals(after + 1, groups.gatherings.get())
    }

    /**
     * A plain folder (no settings.json) chosen as the program folder, its tests in a `tests` folder:
     * that folder is part of its tests build - the group help sees the parent there, the arrow's run
     * has the file, and the file made for a missing parent lands where the build reads it.
     */
    fun testAPlainProgramFolderWithATestsFolder() {
        val app = File(base, "app")
        File(app, "tests").mkdirs()
        File(app, "main.sharp").writeText("mod app;\n\ndef main() { }\n")
        File(app, "tests/ui.sharp").writeText("mod ui_tests;\n\ntests \"ui\" { test \"x\" { } }\n")
        val loginFile = File(app, "tests/login.sharp")
        loginFile.writeText("mod login_tests;\n\ntests \"ui.login\" {\n    test \"y\" { }\n}\n")
        val settings = project.getService(sharp.ide.settings.SharpProjectSettings::class.java)
        val roots = settings.state.sourceRoots.toMutableList()
        settings.state.sourceRoots = mutableListOf(ProgramFiles.normalise(app.path))
        sharp.ide.execution.SharpProgramFolders.forget(project)
        try {
            val virtual = LocalFileSystem.getInstance().refreshAndFindFileByIoFile(loginFile)!!
            myFixture.openFileInEditor(virtual)
            assertTrue(errors().none { it.description?.contains("declared nowhere") == true })
            val groups = SharpTestGroups.getInstance(project)
            assertTrue(groups.filesOfBuild(virtual).any { it.endsWith("/tests/ui.sharp") })
            assertTrue(groups.isInBuild(virtual))
            val choice = SharpTestPlaces.choiceAt(myFixture.file.findElementAt(myFixture.file.text.indexOf("test \"y\""))!!)!!
            assertEquals(ProgramFiles.normalise(app.path), choice.folder)
            assertNull(choice.project)
            assertEquals(listOf("ui.login > y"), choice.filters)
        } finally {
            settings.state.sourceRoots = roots
            sharp.ide.execution.SharpProgramFolders.forget(project)
        }
    }

    fun testCtrlClickOnAParentGoesToItsDeclaration() {
        type("mod login_tests;\n\ntests \"ui.login\" { }\n")
        val text = myFixture.editor.document.text
        val file = myFixture.file.virtualFile
        val (target, offset) = SharpTestGroupNavigation.parentAt(project, file, text, text.indexOf("ui.login") + 1)!!
        assertEquals("ui.sharp", target.name)
        assertEquals(VfsUtil.loadText(target).indexOf("\"ui\""), offset)
        assertNull("the group's own name", SharpTestGroupNavigation.parentAt(project, file, text, text.indexOf("login\"")))
        // and through the platform's handler
        val targets = sharp.ide.navigation.SharpGotoDeclarationHandler().getGotoDeclarationTargets(
            myFixture.file.findElementAt(text.indexOf("ui.login") + 1), text.indexOf("ui.login") + 1, myFixture.editor)
        assertEquals("ui.sharp", targets!!.single().containingFile.name)
    }

    fun testAParentGetsAnArrowToItsChildrenInOtherFiles() {
        login.writeText("mod login_tests;\n\ntests \"ui.login\" { }\n")
        val ui = LocalFileSystem.getInstance().refreshAndFindFileByIoFile(File(base, "shop/tests/ui.sharp"))!!
        LocalFileSystem.getInstance().refreshAndFindFileByIoFile(login)
        val psi = PsiManager.getInstance(project).findFile(ui)!!
        val word = psi.findElementAt(psi.text.indexOf("tests \"ui\""))!!
        val info = SharpTestGroupLineMarker().getLineMarkerInfo(word)
        assertNotNull("an arrow beside tests \"ui\"", info)
        assertTrue(info!!.lineMarkerTooltip!!, info.lineMarkerTooltip!!.contains("ui.login"))
        // and the child an arrow up to it
        val child = PsiManager.getInstance(project).findFile(LocalFileSystem.getInstance().findFileByIoFile(login)!!)!!
        val up = SharpTestGroupLineMarker().getLineMarkerInfo(child.findElementAt(child.text.indexOf("tests \"ui.login\""))!!)
        assertNotNull(up)
        assertTrue(up!!.lineMarkerTooltip!!, up.lineMarkerTooltip!!.contains("Inside the group \"ui\""))
        // a group with no children elsewhere has none
        assertNull(SharpTestGroupLineMarker().getLineMarkerInfo(psi.findElementAt(psi.text.indexOf("tests \"settings\""))!!))
    }

    fun testTheStructureViewListsGroupsAndTestsByFullName() {
        type("mod login_tests;\n\ntests \"ui.login\" {\n    test \"logs in\" { }\n}\ntest \"loose\" { }\n")
        val root = sharp.ide.structure.SharpFileElement(myFixture.file)
        val labels = root.childrenBase.map { it.presentation.presentableText }
        assertEquals(listOf("ui.login", "login"), labels)
        val group = root.childrenBase.first()
        assertEquals(listOf("ui.login > logs in"), group.children.map { (it as com.intellij.ide.util.treeView.smartTree.TreeElement).presentation.presentableText })
    }
}
