/*
 * NEW > SHARP FILE: a .sharp file made from a name
 *
 * Project view > right-click a folder > New > "Sharp File" asks for a name and a kind:
 *
 *     File     the module line and nothing else            mod gui.screens;
 *
 *     Class    the module line and an empty class named    mod gui.screens;
 *              after the file, with an empty constructor
 *                                                          class home {
 *                                                              home() {
 *                                                              }
 *                                                          }
 *
 *     Unit Test    the module line, the import of std.testing and one group named after the file
 *                  with one small test:                    tests "basket_tests" {
 *                                                              test "one and one is two" { ... }
 *                                                          }
 *
 *     UI Test      the same for std.guikit.testing: one test that puts up a text (set_content) and
 *                  checks what it says (it imports std.testing and std.guikit.* too: the group, the
 *                  widgets and the UI words are in three modules)
 *
 * The group is named after the file, as a group's name (`basket-tests.sharp` gives `basket_tests`);
 * tests are declarations, and no `main` runs them (compiler/doc/tests.md).
 *
 * THE MODULE comes from the folders: the ones below the nearest `src` folder above the file,
 * joined with dots - `shop/src/gui/screens` gives `gui.screens`. With no `src` above the file, or
 * the file right in `src`, there is nothing to name it after: the line is written as `mod ;` and
 * the cursor is put where the name goes.
 *
 * The name may hold folders (`screens/home`): they are made when they are not there. A `.sharp`
 * typed at the end of the name is not doubled.
 *
 * The texts are plain functions (SharpNewFiles), so the tests check them without an IDE.
 */
package sharp.ide.project

import com.intellij.ide.actions.CreateFileFromTemplateAction
import com.intellij.ide.actions.CreateFileFromTemplateDialog
import com.intellij.openapi.fileEditor.FileEditorManager
import com.intellij.openapi.fileEditor.OpenFileDescriptor
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.openapi.ui.InputValidatorEx
import com.intellij.openapi.vfs.VfsUtil
import com.intellij.psi.PsiDirectory
import com.intellij.psi.PsiFile
import sharp.ide.completion.ImportList
import sharp.ide.language.SharpIcons

/** The text of a new file, and where the cursor goes in it. */
data class NewSharpFileText(val text: String, val cursor: Int)

object SharpNewFiles {
    const val FILE = "file"
    const val CLASS = "class"
    const val UNIT_TEST = "unit test"
    const val UI_TEST = "ui test"

    /**
     * The module of a file in `folder` (a path, either kind of slash): the folders below the nearest
     * `src` above it, joined with dots. Empty: no `src` in the path, or the folder is `src` itself.
     */
    fun moduleOf(folder: String): String {
        val folders = SharpProjectFiles.normalise(folder).split('/').filter { it.isNotEmpty() }
        val source = folders.lastIndexOf("src")
        if (source < 0) return ""
        return folders.drop(source + 1).joinToString(".") { asName(it) }
    }

    /** The name without the folders before it and without a `.sharp` at its end: `screens/home.sharp` is `home`. */
    fun plainName(typed: String): String {
        val last = typed.trim().replace('\\', '/').substringAfterLast('/')
        return if (last.endsWith(".sharp", ignoreCase = true)) last.dropLast(".sharp".length) else last
    }

    /** The folders written before the name: `screens/home` is in `screens`. */
    fun foldersOf(typed: String): List<String> =
        typed.trim().replace('\\', '/').split('/').dropLast(1).filter { it.isNotEmpty() }

    /** A file with its module line and nothing else. */
    fun fileText(module: String): NewSharpFileText {
        val line = "mod $module;\n"
        return if (module.isEmpty()) NewSharpFileText(line, "mod ".length) else NewSharpFileText(line, line.length)
    }

    /** The module line and an empty class named after the file, with an empty constructor. */
    fun classText(module: String, name: String): NewSharpFileText {
        val type = asName(name)
        val text = "mod $module;\n\nclass $type {\n    $type() {\n    }\n}\n"
        // no module to write: the cursor waits where its name goes; else inside the class, above the constructor
        return NewSharpFileText(text, if (module.isEmpty()) "mod ".length else text.indexOf("{\n") + 1)
    }

    /** One group named after what the file tests (groupNameFor) with one small test in it (std.testing). */
    fun unitTestText(module: String, name: String): NewSharpFileText {
        val group = groupNameFor(name)
        return testText(module,
            ImportList.text(listOf("std.testing")) + "\n\n" +
                "tests \"$group\" {\n" +
                "    test \"one and one is two\" {\n" +
                "        expect(1 + 1).should_be(2);\n" +
                "    }\n" +
                "}\n",
            "expect(")
    }

    /**
     * The same for a screen: one test that puts up a text and checks what it says (std.guikit.testing).
     * A UI test is an ordinary test that calls set_content; the screen ends with the test.
     */
    fun uiTestText(module: String, name: String): NewSharpFileText {
        val group = groupNameFor(name)
        return testText(module,
            ImportList.text(listOf("std.testing", "std.guikit.*", "std.guikit.testing")) + "\n\n" +
                "tests \"$group\" {\n" +
                "    test \"the screen says hello\" {\n" +
                "        set_content {\n" +
                "            text(\"Hello\", modifier().tag(\"greeting\"));\n" +
                "        };\n\n" +
                "        on_tag(\"greeting\").should_say(\"Hello\");\n" +
                "    }\n" +
                "}\n",
            "set_content")
    }

    /**
     * The group a new test file declares: named after what is tested, never after the whole file - the
     * file's name is the group of its loose tests (SharpTestTargets.defaultGroupName), and a loose test
     * added later would make the same name twice (E0941). `basket_tests` -> basket, `basket_test` ->
     * basket; a name without such an end gets one: `basket` -> basket_tests.
     */
    fun groupNameFor(fileName: String): String {
        val whole = sharp.ide.testing.SharpTestTargets.asGroupName(fileName)
        for (end in listOf("_tests", "_test")) {
            if (whole.length > end.length && whole.endsWith(end)) return whole.dropLast(end.length)
        }
        return whole + "_tests"
    }

    /** The module line and `body`; the cursor at `start` in the body, or where the module's name goes when there is none. */
    private fun testText(module: String, body: String, start: String): NewSharpFileText {
        val text = "mod $module;\n\n$body"
        return NewSharpFileText(text, if (module.isEmpty()) "mod ".length else text.indexOf(start))
    }

    fun textOf(kind: String, module: String, name: String): NewSharpFileText = when (kind) {
        CLASS -> classText(module, name)
        UNIT_TEST -> unitTestText(module, name)
        UI_TEST -> uiTestText(module, name)
        else -> fileText(module)
    }

    /** What is wrong with a typed name, or null. */
    fun problemWith(typed: String): String? {
        val name = plainName(typed)
        return when {
            name.isEmpty() -> "Give the file a name"
            name.any { it in "<>:\"|?*" } -> "A file name cannot hold < > : \" | ? *"
            else -> null
        }
    }

    /**
     * Makes the file in `folder` (and the folders written before the name) and returns it. It is
     * called inside a write action; a file of that name already there is the platform's error.
     */
    fun create(folder: PsiDirectory, typed: String, kind: String): PsiFile {
        var into = folder
        for (part in foldersOf(typed)) into = into.findSubdirectory(part) ?: into.createSubdirectory(part)
        val name = plainName(typed)
        val made = into.createFile("$name.sharp")
        VfsUtil.saveText(made.virtualFile, textOf(kind, moduleOf(into.virtualFile.path), name).text)
        return made
    }

    /** A folder or file name as a name of the language: letters, digits and _ stay, anything else is _. */
    private fun asName(written: String): String {
        val name = written.map { if (it.isLetterOrDigit() || it == '_') it else '_' }.joinToString("")
        return if (name.isNotEmpty() && name[0].isDigit()) "_$name" else name
    }
}

/** New > "Sharp File" (the action; its name and icon are in plugin.xml). */
class NewSharpFileAction : CreateFileFromTemplateAction(), DumbAware {

    override fun buildDialog(project: Project, directory: PsiDirectory, builder: CreateFileFromTemplateDialog.Builder) {
        builder.setTitle("New Sharp File")
            .addKind("File", SharpIcons.FILE, SharpNewFiles.FILE)
            .addKind("Class", SharpIcons.FILE, SharpNewFiles.CLASS)
            .addKind("Unit Test", SharpIcons.FILE, SharpNewFiles.UNIT_TEST)
            .addKind("UI Test", SharpIcons.FILE, SharpNewFiles.UI_TEST)
            .setValidator(object : InputValidatorEx {
                override fun getErrorText(typed: String): String? = SharpNewFiles.problemWith(typed)
                override fun checkInput(typed: String): Boolean = SharpNewFiles.problemWith(typed) == null
                override fun canClose(typed: String): Boolean = checkInput(typed)
            })
    }

    override fun getActionName(directory: PsiDirectory?, newName: String, templateName: String?): String =
        "Create Sharp ${kindName(templateName)} ${SharpNewFiles.plainName(newName)}"

    private fun kindName(kind: String?): String = when (kind) {
        SharpNewFiles.CLASS -> "Class"
        SharpNewFiles.UNIT_TEST -> "Unit Test"
        SharpNewFiles.UI_TEST -> "UI Test"
        else -> "File"
    }

    // the file is written here, not from a file template: the write action is asked for
    override fun startInWriteAction(): Boolean = true

    override fun createFile(name: String, templateName: String, dir: PsiDirectory): PsiFile =
        SharpNewFiles.create(dir, name, templateName)

    /** The new file is opened with the cursor where the typing goes on. */
    override fun postProcess(createdElement: PsiFile, templateName: String?, customProperties: Map<String, String>?) {
        val file = createdElement.virtualFile ?: return
        val module = SharpNewFiles.moduleOf(file.parent.path)
        val cursor = SharpNewFiles.textOf(templateName ?: SharpNewFiles.FILE, module, file.nameWithoutExtension).cursor
        FileEditorManager.getInstance(createdElement.project)
            .openTextEditor(OpenFileDescriptor(createdElement.project, file, cursor), true)
    }
}
