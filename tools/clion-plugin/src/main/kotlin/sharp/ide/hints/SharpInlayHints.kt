/*
 * SharpInlayHints - hands the hints of InlayModel to the editor.
 *
 * WHAT THIS IS FOR
 *   The platform's socket for inlay hints (`codeInsight.declarativeInlayProvider`) asks for a
 *   "collector" per file and walks the file's syntax tree with it. Sharp's tree is flat, so the
 *   collector answers for the whole file once, at the first element it is shown.
 *
 *   Two providers, so each kind has its own switch in Settings > Editor > Inlay Hints:
 *
 *     SharpTypeHints         `time: clock := ...`         (group Types)
 *     SharpParameterHints    `draw_line(x1: 0, ...)`      (group Parameter names)
 *
 *   The platform asks again after every highlighting pass, so the hints follow each compiler run.
 */
package sharp.ide.hints

import com.intellij.codeInsight.hints.declarative.HintFormat
import com.intellij.codeInsight.hints.declarative.InlayHintsCollector
import com.intellij.codeInsight.hints.declarative.InlayHintsProvider
import com.intellij.codeInsight.hints.declarative.InlayTreeSink
import com.intellij.codeInsight.hints.declarative.InlineInlayPosition
import com.intellij.codeInsight.hints.declarative.SharedBypassCollector
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import sharp.ide.editor.FileView
import sharp.ide.editor.FileViews

/** Shows `hints(view)`; `afterTheWord`: the hint belongs to the text in front of it (a type after a name). */
abstract class SharpHintsProvider(private val afterTheWord: Boolean, private val hints: (FileView) -> List<Hint>) : InlayHintsProvider {

    override fun createCollector(file: PsiFile, editor: Editor): InlayHintsCollector? {
        val virtualFile = file.virtualFile ?: return null
        val text = editor.document.text
        return object : SharedBypassCollector {
            private var answered = false

            override fun collectFromElement(element: PsiElement, sink: InlayTreeSink) {
                if (answered) return
                answered = true
                val found = try {
                    FileViews.forFile(file.project, virtualFile, text)?.let(hints) ?: emptyList()
                } catch (e: ProcessCanceledException) {
                    throw e
                } catch (e: Throwable) {
                    emptyList()
                }
                for (hint in found) {
                    if (hint.offset < 0 || hint.offset > text.length) continue
                    sink.addPresentation(InlineInlayPosition(hint.offset, afterTheWord), hintFormat = HintFormat.default) { text(hint.text) }
                }
            }
        }
    }
}

class SharpTypeHints : SharpHintsProvider(true, InlayModel::typeHints)

class SharpParameterHints : SharpHintsProvider(false, InlayModel::parameterHints)
