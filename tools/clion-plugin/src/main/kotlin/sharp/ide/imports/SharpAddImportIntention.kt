/*
 * SharpAddImportIntention - Alt+Enter on a name the file cannot see: "Import module `std.io`".
 *
 * WHAT THIS IS FOR
 *   An "intention" is an entry of the Alt+Enter menu (Show Context Actions; the light bulb). The
 *   platform asks every intention `isAvailable` for the caret's place, and calls `invoke` on the
 *   one that is chosen. This one is there when a module the file does not import declares the
 *   name under the caret (MissingImports decides):
 *
 *       one module          "Import module `std.io`"       adds it to the import list at once
 *       several modules     "Import `file` from..."        a list of the modules; the chosen one is added
 *
 *   The import list is written again one module on a line (ImportEdit). The compiler then runs as
 *   after any edit, and the error on the name goes away.
 *
 *   `isAvailable` runs on a background thread under a read lock and must be quick: it only reads
 *   the index that is already loaded. It never throws: a failure means "not offered".
 */
package sharp.ide.imports

import com.intellij.codeInsight.intention.IntentionAction
import com.intellij.openapi.command.WriteCommandAction
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.openapi.ui.popup.JBPopupFactory
import com.intellij.psi.PsiDocumentManager
import com.intellij.psi.PsiFile
import com.intellij.util.IncorrectOperationException
import sharp.ide.completion.ImportEdit
import sharp.ide.editor.FileViews
import sharp.ide.language.SharpFileType
import sharp.ide.lexer.SharpTokenKinds

class SharpAddImportIntention : IntentionAction, DumbAware {
    private var label = FAMILY

    override fun getFamilyName(): String = FAMILY

    override fun getText(): String = label

    override fun startInWriteAction(): Boolean = false          // the list of modules is shown first

    override fun isAvailable(project: Project, editor: Editor?, file: PsiFile?): Boolean {
        val found = find(project, editor, file) ?: return false
        label = if (found.choices.size == 1) "Import module `${found.choices[0].module}`" else "Import `${found.name}` from..."
        return true
    }

    @Throws(IncorrectOperationException::class)
    override fun invoke(project: Project, editor: Editor?, file: PsiFile?) {
        val found = find(project, editor, file) ?: return
        if (editor == null || file == null) return
        if (found.choices.size == 1) {
            addImport(project, editor, file, found.choices[0].module)
            return
        }
        val chooser = chooseInTests
        if (chooser != null) {
            chooser(found.choices.map { it.module })?.let { addImport(project, editor, file, it) }
            return
        }
        JBPopupFactory.getInstance()
            .createPopupChooserBuilder(found.choices)
            .setTitle("Import `${found.name}` From")
            .setRenderer(com.intellij.ui.SimpleListCellRenderer.create("") { it.module + "    " + it.what })
            .setNamerForFiltering { it.module }
            .setItemChosenCallback { addImport(project, editor, file, it.module) }
            .createPopup()
            .showInBestPositionFor(editor)
    }

    private fun find(project: Project, editor: Editor?, file: PsiFile?): MissingImport? {
        try {
            if (editor == null || file == null || file.fileType != SharpFileType) return null
            val virtualFile = file.virtualFile ?: return null
            val offset = editor.caretModel.offset
            val text = editor.document.text
            val word = MissingImports.wordAt(text, offset) ?: return null
            // a word of a comment or a string is not a name
            val token = file.findElementAt(word.first)?.node?.elementType
            if (token != null && token != SharpTokenKinds.IDENTIFIER) return null
            val view = FileViews.forFile(project, virtualFile, text) ?: return null
            return MissingImports.at(view, offset)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            LOG.debug("Sharp import offer failed quietly", e)
            return null
        }
    }

    private fun addImport(project: Project, editor: Editor, file: PsiFile, module: String) {
        WriteCommandAction.runWriteCommandAction(project, "Import Module", null, {
            val document = editor.document
            val change = ImportEdit.plan(document.text, module)
            // above the caret: the caret follows the edit by itself
            if (change != null) document.replaceString(change.from, change.to, change.text)
            PsiDocumentManager.getInstance(project).commitDocument(document)
        }, file)
    }

    companion object {
        const val FAMILY = "Import Sharp module"
        private val LOG = Logger.getInstance(SharpAddImportIntention::class.java)

        /** A test answers the list of modules here instead of clicking in a pop-up (null: closed without a choice). */
        @Volatile
        var chooseInTests: ((List<String>) -> String?)? = null
    }
}
