/*
 * SharpTestNameConfidence - lets the completion list open by itself inside `tests "...`.
 *
 * WHAT THIS IS FOR
 *   The platform never opens the list by itself inside a string (SkipAutopopupInStrings): text is
 *   text. A group's name is the exception - `tests "ui.` lists the groups of the program
 *   (TestCompletion) - so where the caret stands in the name after `tests`, this answers "do not
 *   skip"; anywhere else it has no opinion and the platform decides as always.
 */
package sharp.ide.completion

import com.intellij.codeInsight.completion.CompletionConfidence
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import com.intellij.util.ThreeState
import sharp.ide.testing.SharpTestGroups
import sharp.ide.testing.SharpTestTargets

class SharpTestNameConfidence : CompletionConfidence() {
    @Deprecated("the platform's own signature")
    override fun shouldSkipAutopopup(contextElement: PsiElement, psiFile: PsiFile, offset: Int): ThreeState {
        val text = psiFile.viewProvider.document?.charsSequence ?: psiFile.text
        if (!SharpTestGroups.mayDeclareTests(text)) return ThreeState.UNSURE
        val inName = SharpTestTargets.scan(text).nameSites.any { it.isGroup && it.atTop && offset > it.quote && (offset < it.end || (!it.closed && offset <= it.end)) }
        return if (inName) ThreeState.NO else ThreeState.UNSURE
    }
}
