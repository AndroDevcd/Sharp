/*
 * SharpFormattingService - Reformat Code (Ctrl+Alt+L) for a Sharp file.
 *
 * WHAT THIS IS FOR
 *   The platform's usual formatter wants a tree of blocks with spacing rules between them. Sharp's
 *   PSI is nearly flat (the compiler is the parser, doc/ide.md 6.1), and the style is a function
 *   from text to text already (SharpFormatter). A FormattingService is the platform's socket for
 *   exactly that: "here is the document's text, hand back the formatted text". The platform then
 *   puts the new text into the document as one undoable change and keeps the caret near its place.
 *
 *   The WHOLE FILE is formatted, always. Formatting only a selection is not offered (the feature
 *   FORMAT_FRAGMENTS is not claimed): with a selection the platform does not come here, and the
 *   text stays as it is.
 *
 *   The work is quick (one pass of the lexer and a few passes over the tokens), but the socket is
 *   the asynchronous one because that is the one that swaps a whole document's text.
 */
package sharp.ide.format

import com.intellij.formatting.service.AsyncDocumentFormattingService
import com.intellij.formatting.service.AsyncFormattingRequest
import com.intellij.formatting.service.FormattingService
import com.intellij.openapi.diagnostic.Logger
import com.intellij.psi.PsiFile
import sharp.ide.language.SharpFileType
import java.util.EnumSet

class SharpFormattingService : AsyncDocumentFormattingService() {

    override fun getFeatures(): MutableSet<FormattingService.Feature> = EnumSet.noneOf(FormattingService.Feature::class.java)

    override fun canFormat(file: PsiFile): Boolean = file.fileType == SharpFileType

    override fun getNotificationGroupId(): String = "Sharp"

    override fun getName(): String = "Sharp"

    override fun createFormattingTask(request: AsyncFormattingRequest): FormattingTask {
        val text = request.documentText
        return object : FormattingTask {
            override fun run() {
                // a failure leaves the text as it is: handing the same text back changes nothing
                val formatted = try {
                    SharpFormatter.format(text)
                } catch (e: Exception) {
                    LOG.warn("the Sharp formatter failed; the file is left as it is", e)
                    text
                }
                request.onTextReady(formatted)
            }

            override fun cancel(): Boolean = true

            override fun isRunUnderProgress(): Boolean = false
        }
    }

    companion object {
        private val LOG = Logger.getInstance(SharpFormattingService::class.java)
    }
}
