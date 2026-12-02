/*
 * CallHintOnReturn - the parameter hint comes back when the caret returns to a call that is not finished.
 *
 * WHAT THIS IS FOR
 *   The hint with a call's parameters (SharpParameterInfoHandler) opens while the call is typed and closes
 *   when the caret leaves it. Someone who clicks away - to look something up, to copy a name - and clicks
 *   back into `log.event("radio", |)` wants it again without pressing Ctrl+P:
 *
 *       the caret lands inside the parentheses of a call   AND   the call is not finished
 *                                                                (no `)` yet, or not as many arguments
 *                                                                 as any overload takes)
 *       -> the hint is shown, the parameter under the caret in bold
 *
 *   A call that is complete gets nothing: clicking through finished code must not open hints everywhere.
 *
 * HOW
 *   One caret listener for all editors (the multicaster), for this project's Sharp files. A caret that
 *   moves is followed by a short wait, so that dragging a selection or holding an arrow key asks once.
 *   Which call and whether it is finished is worked out off the UI thread, from the text (CallSite,
 *   ParameterHints); only showing the hint goes back to it.
 *
 *   Never throws: nothing found means no hint.
 */
package sharp.ide.completion

import com.intellij.codeInsight.AutoPopupController
import com.intellij.openapi.Disposable
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.application.ReadAction
import com.intellij.openapi.components.Service
import com.intellij.openapi.components.service
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.editor.EditorFactory
import com.intellij.openapi.editor.event.CaretEvent
import com.intellij.openapi.editor.event.CaretListener
import com.intellij.openapi.fileEditor.FileDocumentManager
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.Project
import com.intellij.util.Alarm
import sharp.ide.editor.FileViews
import sharp.ide.lexer.CodeTokens

@Service(Service.Level.PROJECT)
class CallHintOnReturn(private val project: Project) : Disposable {

    /** The wait after the caret moved. It fires on a background thread: finding the call reads the index. */
    private val timer = Alarm(Alarm.ThreadToUse.POOLED_THREAD, this)

    /** Called once when the project opens (StartupRun). Listening ends by itself when the project closes. */
    fun start() {
        EditorFactory.getInstance().eventMulticaster.addCaretListener(object : CaretListener {
            override fun caretPositionChanged(event: CaretEvent) = moved(event.editor)
        }, this)
    }

    /** The caret of an editor moved: if it shows a Sharp file of this project, look after a short wait. Runs on the UI thread. */
    fun moved(editor: Editor) {
        if (project.isDisposed || editor.project != project) return
        val file = FileDocumentManager.getInstance().getFile(editor.document) ?: return
        if (file.extension != "sharp") return
        timer.cancelAllRequests()
        timer.addRequest({ look(editor) }, WAIT_MILLIS)
    }

    /** Is the caret in a call that is not finished? Then ask for the hint. */
    private fun look(editor: Editor) {
        try {
            if (project.isDisposed || editor.isDisposed) return
            val wanted = ReadAction.compute<Boolean, RuntimeException> {
                val file = FileDocumentManager.getInstance().getFile(editor.document) ?: return@compute false
                val text = editor.document.text
                val caret = editor.caretModel.offset
                val view = FileViews.forFile(project, file, text) ?: return@compute false
                unfinishedCallAt(view, text, caret)
            }
            if (!wanted) return
            val caretThen = editor.caretModel.offset
            ApplicationManager.getApplication().invokeLater({
                if (project.isDisposed || editor.isDisposed || editor.caretModel.offset != caretThen) return@invokeLater
                AutoPopupController.getInstance(project).autoPopupParameterInfo(editor, null)
            }, project.disposed)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            LOG.debug("Sharp parameter hint on return failed quietly", e)
        }
    }

    override fun dispose() {}

    companion object {
        private const val WAIT_MILLIS = 150
        private val LOG = Logger.getInstance(CallHintOnReturn::class.java)

        fun getInstance(project: Project): CallHintOnReturn = project.service()

        /** Is `caret` inside a call whose arguments are not all there yet? (no IDE needed: the tests ask this) */
        fun unfinishedCallAt(view: sharp.ide.editor.FileView, text: String, caret: Int): Boolean {
            val (site, hints) = ParameterHints.overloads(view, text, caret) ?: return false
            val shape = CallSite.shapeOf(CodeTokens.scan(text), site)
            return ParameterHints.isUnfinished(shape, hints)
        }
    }
}
