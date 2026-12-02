/*
 * SharpImplementMembersIntention - Alt+Enter on a class's first line: "Implement members".
 *
 * WHAT THIS IS FOR
 *   The entry of the Alt+Enter menu for ImplementMembers: it is there when the caret stands on
 *   the first line of a class (its name, the interfaces after the `:`) and an interface of the
 *   class has functions the class does not write. Choosing it writes them all at the end of the
 *   class. The compiler's error for the same thing ("does not implement ...") sits on the class
 *   name, so the light bulb of that error offers exactly this.
 *
 *   `isAvailable` only reads the loaded index; a failure means "not offered".
 */
package sharp.ide.members

import com.intellij.codeInsight.intention.IntentionAction
import com.intellij.openapi.command.WriteCommandAction
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.psi.PsiDocumentManager
import com.intellij.psi.PsiFile
import sharp.ide.completion.TextChange
import sharp.ide.editor.FileViews
import sharp.ide.language.SharpFileType

class SharpImplementMembersIntention : IntentionAction, DumbAware {
    private var label = FAMILY

    override fun getFamilyName(): String = FAMILY

    override fun getText(): String = label

    override fun startInWriteAction(): Boolean = false

    override fun isAvailable(project: Project, editor: Editor?, file: PsiFile?): Boolean {
        val found = find(project, editor, file) ?: return false
        label = if (found.first == 1) "Implement `${found.second}`" else "Implement ${found.first} members"
        return true
    }

    override fun invoke(project: Project, editor: Editor?, file: PsiFile?) {
        if (editor == null || file == null) return
        val change = find(project, editor, file)?.third ?: return
        WriteCommandAction.runWriteCommandAction(project, FAMILY, null, {
            editor.document.replaceString(change.from, change.to, change.text)
            PsiDocumentManager.getInstance(project).commitDocument(editor.document)
        }, file)
    }

    /** How many members are missing, the name of the first, and the change that writes them; null when nothing is. */
    private fun find(project: Project, editor: Editor?, file: PsiFile?): Triple<Int, String, TextChange>? {
        try {
            if (editor == null || file == null || file.fileType != SharpFileType) return null
            val virtualFile = file.virtualFile ?: return null
            val view = FileViews.forFile(project, virtualFile, editor.document.text) ?: return null
            val c = ImplementMembers.classAt(view, editor.caretModel.offset) ?: return null
            val members = ImplementMembers.missing(view, c)
            val change = ImplementMembers.plan(view, c, members) ?: return null
            return Triple(members.size, members[0].name, change)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            LOG.debug("Sharp implement members failed quietly", e)
            return null
        }
    }

    companion object {
        const val FAMILY = "Implement members"
        private val LOG = Logger.getInstance(SharpImplementMembersIntention::class.java)
    }
}
