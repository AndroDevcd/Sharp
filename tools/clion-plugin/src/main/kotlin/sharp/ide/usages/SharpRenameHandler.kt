/*
 * SharpRenameHandler - Rename (Shift+F6) on a name in a Sharp file.
 *
 * WHAT THIS IS FOR
 *   A RenameHandler is the platform's socket for "Rename was pressed here": the first handler
 *   that says it is available gets the key. This one takes every Rename in a Sharp file and
 *   changes the name where the COMPILER says it is used (Usages), not where the same letters
 *   happen to stand:
 *
 *       def now_ms() ...          Rename `now_ms` to `now`
 *       time.now_ms()         ->  the declaration, the functions that override it, every call
 *       text := "now_ms";         (a text or a comment with the same letters is left alone)
 *
 *   The steps: find the target and its places; refuse, in words, when the answer could be wrong
 *   (below); ask for the new name; change every file in ONE command (one Ctrl+Z takes it all
 *   back) and save, so the compiler checks the result at once.
 *
 *   IT REFUSES RATHER THAN GUESSES when
 *     - the compiler has not resolved the name (no check yet, or the code there has an error);
 *     - the name is declared in the standard library;
 *     - a file was edited since the compiler read it in a way that touches one of the places
 *       (wait for the check, a second or two, and press Rename again).
 *
 *   A place whose text is not the name (an operator the compiler bound to the function, `[`)
 *   is not a place the name is written: it is left as it is.
 */
package sharp.ide.usages

import com.intellij.openapi.actionSystem.CommonDataKeys
import com.intellij.openapi.actionSystem.DataContext
import com.intellij.openapi.command.WriteCommandAction
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.fileEditor.FileDocumentManager
import com.intellij.openapi.project.Project
import com.intellij.openapi.ui.InputValidatorEx
import com.intellij.openapi.ui.Messages
import com.intellij.openapi.vfs.ReadonlyStatusHandler
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import com.intellij.refactoring.rename.RenameHandler
import com.intellij.refactoring.util.CommonRefactoringUtil
import sharp.ide.language.SharpFileType
import sharp.ide.lexer.SharpKeywords
import sharp.ide.run.AnalysisService

class SharpRenameHandler : RenameHandler {

    override fun isAvailableOnDataContext(dataContext: DataContext): Boolean {
        val editor = CommonDataKeys.EDITOR.getData(dataContext) ?: return false
        val file = CommonDataKeys.PSI_FILE.getData(dataContext) ?: return false
        return file.fileType == SharpFileType && editor.project != null
    }

    override fun invoke(project: Project, editor: Editor?, file: PsiFile?, dataContext: DataContext?) {
        if (editor == null || file == null) return
        val plan = try {
            plan(project, editor, file)
        } catch (e: RuntimeException) {
            Refused("the usages could not be worked out (${e.javaClass.simpleName})")
        }
        when (plan) {
            is Refused -> say(project, editor, plan.why)
            is Planned -> {
                val newName = askInTests?.invoke(plan) ?: if (askInTests != null) null else ask(project, plan)
                if (newName == null || newName == plan.target.name) return
                if (!Usages.isName(newName, SharpKeywords.all)) {
                    say(project, editor, "`$newName` is not a name")
                    return
                }
                apply(project, plan, newName)
            }
        }
    }

    /** Rename from a place without an editor (the Project view): Sharp names are renamed in the editor only. */
    override fun invoke(project: Project, elements: Array<out PsiElement>, dataContext: DataContext?) {}

    sealed class Plan
    class Refused(val why: String) : Plan()
    class Planned(val target: UsageTarget, val places: List<EditorPlace>) : Plan()

    /** What Rename would do at the caret, without doing it. */
    fun plan(project: Project, editor: Editor, file: PsiFile): Plan {
        val index = AnalysisService.getInstance(project).index
            ?: return Refused("the compiler has not checked the program yet")
        val (_, target) = targetUnderCaret(project, editor, file)
            ?: return Refused("the compiler does not know a name here: it has not checked this text yet, or the code has an error")
        Usages.renameProblem(index, target)?.let { return Refused(it) }
        val resolved = PlacesInEditor.resolve(project, index, Usages.find(index, target))
        if (resolved.lost > 0 || resolved.places.any { it.text == target.name && it.grown }) {
            return Refused("the program was edited since the compiler last checked it: wait for the check and press Rename again")
        }
        val written = resolved.places.filter { it.text == target.name }
        if (written.none { it.isDeclaration }) {
            return Refused("the declaration of `${target.name}` was not found where the compiler saw it: wait for the check and try again")
        }
        return Planned(target, written)
    }

    private fun ask(project: Project, plan: Planned): String? {
        val uses = plan.places.count { !it.isDeclaration }
        val files = plan.places.map { it.file }.distinct().size
        val where = if (files > 1) " in $files files" else ""
        return Messages.showInputDialog(
            project,
            "Rename ${plan.target.what} `${plan.target.name}` and its $uses usage(s)$where to:",
            "Rename", null, plan.target.name,
            object : InputValidatorEx {
                override fun getErrorText(input: String?): String? =
                    if (input != null && Usages.isName(input, SharpKeywords.all)) null else "Not a name"
            },
        )
    }

    private fun apply(project: Project, plan: Planned, newName: String) {
        val files = plan.places.map { it.file }.distinct()
        if (ReadonlyStatusHandler.getInstance(project).ensureFilesWritable(files).hasReadonlyFiles()) return
        val documents = FileDocumentManager.getInstance()
        WriteCommandAction.runWriteCommandAction(project, "Rename `${plan.target.name}` to `$newName`", null, {
            for ((file, places) in plan.places.groupBy { it.file }) {
                val document = documents.getDocument(file) ?: continue
                // from the end, so the places in front keep their offsets
                for (place in places.sortedByDescending { it.start }) document.replaceString(place.start, place.end, newName)
            }
            // saved at once: the compiler reads the disk, and its check is what proves the rename
            for (file in files) documents.getDocument(file)?.let { documents.saveDocument(it) }
        })
    }

    private fun say(project: Project, editor: Editor, why: String) {
        val sink = messageInTests
        if (sink != null) sink(why) else CommonRefactoringUtil.showErrorHint(project, editor, "Cannot rename: $why", "Rename", null)
    }

    companion object {
        /** A test answers the question for the new name here (null: the dialog was closed). */
        @Volatile
        var askInTests: ((Planned) -> String?)? = null

        /** A test reads the refusals here instead of a hint in the editor. */
        @Volatile
        var messageInTests: ((String) -> Unit)? = null
    }
}
