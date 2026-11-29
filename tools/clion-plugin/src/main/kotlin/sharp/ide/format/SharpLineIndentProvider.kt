/*
 * SharpLineIndentProvider - where the caret stands after Enter in a Sharp file.
 *
 * WHAT THIS IS FOR
 *   A LineIndentProvider is the platform's socket for "this line is new: what white space does it
 *   start with?". It is asked on every Enter, so it answers from the text alone (SharpLineIndent),
 *   with the formatter's own rule. Null means "no opinion": the platform then does what it does
 *   for a language it knows nothing about (the indentation of the line above).
 *
 *   Never throws: a failure is "no opinion".
 */
package sharp.ide.format

import com.intellij.lang.Language
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.Project
import com.intellij.psi.codeStyle.lineIndent.LineIndentProvider
import sharp.ide.language.SharpLanguage

class SharpLineIndentProvider : LineIndentProvider {

    override fun getLineIndent(project: Project, editor: Editor, language: Language?, offset: Int): String? {
        return try {
            SharpLineIndent.at(editor.document.charsSequence, offset)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Exception) {
            LOG.debug("Sharp line indent failed quietly", e)
            null
        }
    }

    override fun isSuitableFor(language: Language?): Boolean = language == SharpLanguage

    companion object {
        private val LOG = Logger.getInstance(SharpLineIndentProvider::class.java)
    }
}
