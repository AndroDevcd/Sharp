/*
 * SharpRepairFix - a repair the compiler is certain of, as an Alt+Enter entry on its mark.
 *
 * WHAT THIS IS FOR
 *   For some mistakes the compiler knows the one change that puts them right, and writes it
 *   beside the diagnostic for the editor (`fixes`, doc/ide.md 4.4; the console never prints it):
 *
 *       single { replacable<clock>() ... }     Alt+Enter:  Change to `replaceable`
 *       provide<clock> { ... }                 Alt+Enter:  Add `()`
 *       x := 5                                 Alt+Enter:  Add `;`
 *
 *   The annotator makes one of these per repair, with the place already moved onto the text
 *   of the editor. Between the mark being drawn and the key press the text may change again,
 *   so the fix remembers the text it is to replace and does nothing when that is no longer
 *   what stands there.
 */
package sharp.ide.annotator

import com.intellij.codeInsight.intention.IntentionAction
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.psi.PsiFile

class SharpRepairFix(
    private val title: String,
    val start: Int,
    val end: Int,
    val replacement: String,
    /** The text at [start, end) when the mark was made. */
    private val expected: String,
) : IntentionAction, DumbAware {

    override fun getText(): String = title

    override fun getFamilyName(): String = "Sharp compiler repair"

    override fun startInWriteAction(): Boolean = true

    override fun isAvailable(project: Project, editor: Editor?, file: PsiFile?): Boolean =
        editor != null && stillThere(editor.document.charsSequence)

    override fun invoke(project: Project, editor: Editor?, file: PsiFile?) {
        if (editor == null || !stillThere(editor.document.charsSequence)) return
        editor.document.replaceString(start, end, replacement)
    }

    private fun stillThere(text: CharSequence): Boolean =
        start >= 0 && end <= text.length && end >= start && text.subSequence(start, end).toString() == expected
}
