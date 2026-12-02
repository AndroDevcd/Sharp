/*
 * SharpComponentLineMarker - the gutter marks of ComponentLinks.
 *
 * WHAT THIS IS FOR
 *   A LineMarkerProvider is the platform's socket for the small icons left of the line numbers.
 *   It is asked for every token of a file; this one answers for the words ComponentLinks marks:
 *
 *       get / inject          an arrow to the `single` / `factory` that answers it
 *       provide (in a test)   an arrow to the definition the test replaces
 *       single / factory      an arrow to every place that asks for it (a list when there are several)
 *
 *   Clicking the icon goes there. The marks of a file are worked out once for each change of its
 *   text and each compiler run, then looked up token by token. A mark whose word was edited since
 *   the compiler read the file is not drawn until the next check.
 */
package sharp.ide.components

import com.intellij.codeInsight.daemon.LineMarkerInfo
import com.intellij.codeInsight.daemon.LineMarkerProvider
import com.intellij.codeInsight.navigation.NavigationGutterIconBuilder
import com.intellij.icons.AllIcons
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.Key
import com.intellij.openapi.util.NotNullLazyValue
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import com.intellij.psi.PsiManager
import sharp.ide.editor.FileViews
import sharp.ide.index.RunIndex
import sharp.ide.navigation.SharpJumpTarget
import sharp.ide.usages.PlacesInEditor
import sharp.ide.usages.UsagePlace

class SharpComponentLineMarker : LineMarkerProvider {

    /** A mark with its word's place in the text NOW. */
    private class MarkNow(val start: Int, val mark: ComponentMark, val index: RunIndex)
    private class Kept(val stamp: Long, val run: String, val marks: Map<Int, MarkNow>)

    override fun getLineMarkerInfo(element: PsiElement): LineMarkerInfo<*>? {
        try {
            if (element.firstChild != null) return null                           // marks hang on tokens
            val file = element.containingFile ?: return null
            val found = marksOf(file)[element.textRange.startOffset] ?: return null
            val project = file.project
            val icon = when (found.mark.kind) {
                MarkKind.ASKS -> AllIcons.Gutter.ImplementingMethod
                MarkKind.REPLACES -> AllIcons.Gutter.OverridingMethod
                MarkKind.DEFINITION -> AllIcons.Gutter.ImplementedMethod
            }
            return NavigationGutterIconBuilder.create(icon)
                .setTargets(NotNullLazyValue.lazy { jumpTargets(project, found.index, found.mark.targets) })
                .setTooltipText(found.mark.tooltip)
                .setPopupTitle(found.mark.tooltip)
                .setEmptyPopupText("Nothing asks for it")
                .createLineMarkerInfo(element)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            return null
        }
    }

    /** The file's marks by the offset their word starts at now; found once per text and run. */
    private fun marksOf(file: PsiFile): Map<Int, MarkNow> {
        val virtualFile = file.virtualFile ?: return emptyMap()
        val view = FileViews.forFile(file.project, virtualFile, file.text) ?: return emptyMap()
        val stamp = file.modificationStamp
        file.getUserData(KEPT)?.let { if (it.stamp == stamp && it.run == view.index.run) return it.marks }
        val map = view.map
        val marks = HashMap<Int, MarkNow>()
        if (map != null) {
            for (mark in ComponentLinks.marks(view)) {
                val now = map.mapRange(mark.from, mark.to) ?: continue
                marks[now.start] = MarkNow(now.start, mark, view.index)
            }
        }
        file.putUserData(KEPT, Kept(stamp, view.index.run, marks))
        return marks
    }

    companion object {
        private val KEPT = Key.create<Kept>("sharp.component.marks")

        /** The places as elements the platform can go to: each opens its file at its own offset. */
        fun jumpTargets(project: Project, index: RunIndex, places: List<UsagePlace>): List<PsiElement> {
            val psi = PsiManager.getInstance(project)
            return PlacesInEditor.resolve(project, index, places).places.mapNotNull { place ->
                val token = psi.findFile(place.file)?.findElementAt(place.start) ?: return@mapNotNull null
                SharpJumpTarget(token, place.file, place.start)
            }
        }
    }
}
