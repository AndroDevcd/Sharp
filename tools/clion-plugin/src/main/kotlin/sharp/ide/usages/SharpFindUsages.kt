/*
 * SharpFindUsages - Find Usages (Alt+F7) and the highlighting of the name under the caret.
 *
 * WHAT THIS IS FOR
 *   The platform's Find Usages starts from a "usage target": the thing whose uses are wanted.
 *   Normally that is an element of the syntax tree with references hanging on it. Sharp's tree
 *   is flat (the compiler is the parser, doc/ide.md 6.1), so the plugin gives the platform a
 *   target of its own through the `usageTargetProvider` socket:
 *
 *     SharpUsageTargetProvider   asked with the editor: answers with a SharpUsageTarget when the
 *                                compiler knows the name under the caret (Usages.targetAt)
 *     SharpUsageTarget           `findUsages` lists every place (Usages.find, PlacesInEditor) in
 *                                the platform's own Find tool window
 *
 *   SharpHighlightUsagesFactory is the small brother: the places of the same name IN THIS FILE,
 *   which the editor marks by itself while the caret rests on a name (and on Ctrl+Shift+F7).
 *   The declaration is marked as a "write", the uses as "reads" (two colours).
 *
 *   Nothing here throws: no index yet, or text that was edited since the compiler read it, means
 *   "no target" and the platform says there is nothing to find.
 */
package sharp.ide.usages

import com.intellij.codeInsight.highlighting.HighlightUsagesHandlerBase
import com.intellij.codeInsight.highlighting.HighlightUsagesHandlerFactory
import com.intellij.navigation.ItemPresentation
import com.intellij.openapi.application.ReadAction
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.progress.ProgressManager
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.TextRange
import com.intellij.openapi.vfs.VirtualFile
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import com.intellij.psi.PsiManager
import com.intellij.usageView.UsageInfo
import com.intellij.usages.Usage
import com.intellij.usages.UsageInfo2UsageAdapter
import com.intellij.usages.UsageTarget as PlatformUsageTarget
import com.intellij.usages.UsageTargetProvider
import com.intellij.usages.UsageViewManager
import com.intellij.usages.UsageViewPresentation
import com.intellij.util.Consumer
import sharp.ide.editor.FileView
import sharp.ide.editor.FileViews
import sharp.ide.language.SharpFileType
import sharp.ide.language.SharpIcons
import sharp.ide.run.AnalysisService
import javax.swing.Icon

/** The view of the file in this editor and the target under its caret; null when there is none. */
internal fun targetUnderCaret(project: Project, editor: Editor, file: PsiFile): Pair<FileView, UsageTarget>? {
    if (file.fileType != SharpFileType) return null
    val virtualFile = file.virtualFile ?: return null
    val view = FileViews.forFile(project, virtualFile, editor.document.text) ?: return null
    val target = Usages.targetAt(view, editor.caretModel.offset) ?: return null
    return view to target
}

class SharpUsageTargetProvider : UsageTargetProvider {

    override fun getTargets(editor: Editor, file: PsiFile): Array<PlatformUsageTarget>? {
        try {
            val (_, target) = targetUnderCaret(file.project, editor, file) ?: return null
            return arrayOf(SharpUsageTarget(file.project, target))
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            LOG.debug("Sharp usage target failed quietly", e)
            return null
        }
    }

    companion object {
        private val LOG = Logger.getInstance(SharpUsageTargetProvider::class.java)
    }
}

class SharpUsageTarget(private val project: Project, val target: UsageTarget) : PlatformUsageTarget, ItemPresentation {

    /** The places as the Find window lists them; the count of places that could not be found again comes with it. */
    fun usages(): Pair<List<UsageInfo>, Int> {
        val index = AnalysisService.getInstance(project).index ?: return emptyList<UsageInfo>() to 0
        val resolved = PlacesInEditor.resolve(project, index, Usages.find(index, target))
        val psi = PsiManager.getInstance(project)
        val infos = resolved.places.mapNotNull { place -> psi.findFile(place.file)?.let { UsageInfo(it, place.start, place.end) } }
        return infos to resolved.lost
    }

    override fun findUsages() {
        val found = ProgressManager.getInstance().runProcessWithProgressSynchronously<Array<Usage>, RuntimeException>(
            { ReadAction.compute<Array<Usage>, RuntimeException> { usages().first.map { UsageInfo2UsageAdapter(it) }.toTypedArray() } },
            "Finding Usages of `${target.name}`", true, project,
        )
        val presentation = UsageViewPresentation()
        presentation.tabText = "Usages of ${target.name}"
        presentation.searchString = "${target.what} `${target.name}`"
        presentation.targetsNodeText = target.what.replaceFirstChar { it.uppercase() }
        UsageViewManager.getInstance(project).showUsages(arrayOf<PlatformUsageTarget>(this), found, presentation)
    }

    override fun isValid(): Boolean = !project.isDisposed

    override fun isReadOnly(): Boolean = false

    override fun getFiles(): Array<VirtualFile>? = null

    override fun getName(): String = target.name

    override fun getPresentation(): ItemPresentation = this

    override fun getPresentableText(): String = target.name

    override fun getLocationString(): String = target.what

    override fun getIcon(unused: Boolean): Icon = SharpIcons.FILE

    override fun navigate(requestFocus: Boolean) {}

    override fun canNavigate(): Boolean = false

    override fun canNavigateToSource(): Boolean = false
}

class SharpHighlightUsagesFactory : HighlightUsagesHandlerFactory {

    override fun createHighlightUsagesHandler(editor: Editor, file: PsiFile): HighlightUsagesHandlerBase<*>? {
        try {
            val (view, target) = targetUnderCaret(file.project, editor, file) ?: return null
            val number = view.file ?: return null
            val map = view.map ?: return null
            val writes = ArrayList<TextRange>()
            val reads = ArrayList<TextRange>()
            for (place in Usages.find(view.index, target, onlyFile = number)) {
                val range = map.mapRange(place.from, place.to) ?: continue
                (if (place.isDeclaration) writes else reads).add(TextRange(range.start, range.end))
            }
            if (writes.isEmpty() && reads.isEmpty()) return null
            return Handler(editor, file, reads, writes)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            return null
        }
    }

    private class Handler(editor: Editor, file: PsiFile, val reads: List<TextRange>, val writes: List<TextRange>) :
        HighlightUsagesHandlerBase<PsiElement>(editor, file) {

        override fun getTargets(): List<PsiElement> = listOf(myFile)

        override fun selectTargets(targets: List<PsiElement>, selectionConsumer: Consumer<in List<PsiElement>>) = selectionConsumer.consume(targets)

        override fun computeUsages(targets: List<PsiElement>) {
            myReadUsages.addAll(reads)
            myWriteUsages.addAll(writes)
        }
    }
}
