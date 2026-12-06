/*
 * SharpTypedHandler - opens the completion list by itself after a `.`
 *
 * WHAT THIS IS FOR
 *   By itself the platform opens the completion list only while letters, digits or `_` are
 *   typed. In Sharp the list matters most right after a `.` (also `?.` and `!!.`), after the `#`
 *   of `std.io#`, after the `->` of `self->` / `base->`, and after the `"` of `tests "` (the groups of
 *   the program: TestCompletion). A TypedHandlerDelegate sees every
 *   typed character before the editor handles it; `checkAutoPopup` is the documented place to
 *   ask for the pop-up (doc/ide.md 6.8):
 *
 *       AutoPopupController.scheduleAutoPopup(editor)   "open the list soon, as if Ctrl+Space"
 *
 *   Ctrl+Space always works as well. Only Sharp files are touched.
 */
package sharp.ide.completion

import com.intellij.codeInsight.AutoPopupController
import com.intellij.codeInsight.editorActions.TypedHandlerDelegate
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.project.Project
import com.intellij.psi.PsiFile
import sharp.ide.language.SharpLanguage

class SharpTypedHandler : TypedHandlerDelegate() {

    override fun checkAutoPopup(charTyped: Char, project: Project, editor: Editor, file: PsiFile): Result {
        if (file.language != SharpLanguage) return Result.CONTINUE
        val opensList = when (charTyped) {
            '.', '#' -> true
            // `@` in front of a declaration: the annotations of the program (AnnotationCompletion)
            '@' -> true
            // `@route(`: the names of its values
            '(' -> {
                val offset = editor.caretModel.offset
                val before = editor.document.charsSequence.subSequence(maxOf(0, offset - 80), offset).toString()
                Regex("@[A-Za-z0-9_.#]+$").containsMatchIn(before)
            }
            // `tests "`: the groups of the program (TestCompletion; the `.` inside the name opens it again)
            '"' -> {
                val offset = editor.caretModel.offset
                val before = editor.document.charsSequence.subSequence(maxOf(0, offset - 40), offset).toString()
                Regex("(^|[\\s;{}])tests\\s+$").containsMatchIn(before)
            }
            '>' -> {
                // `->` after self or base; the `>` is not in the document yet, the `-` is
                val offset = editor.caretModel.offset
                val text = editor.document.charsSequence
                offset >= 1 && text[offset - 1] == '-'
            }
            else -> false
        }
        if (!opensList) return Result.CONTINUE
        AutoPopupController.getInstance(project).scheduleAutoPopup(editor)
        return Result.STOP
    }

    /** `(` opens the hint with the call's parameters, `,` keeps it (or brings it back) - SharpParameterInfoHandler. */
    override fun charTyped(c: Char, project: Project, editor: Editor, file: PsiFile): Result {
        if (file.language == SharpLanguage && (c == '(' || c == ',')) {
            AutoPopupController.getInstance(project).autoPopupParameterInfo(editor, null)
        }
        return Result.CONTINUE
    }
}
