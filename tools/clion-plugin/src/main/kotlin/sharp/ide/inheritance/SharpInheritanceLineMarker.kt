/*
 * SharpInheritanceLineMarker - the gutter marks of InheritanceLinks.
 *
 * WHAT THIS IS FOR
 *   The small icons left of the line numbers that lead from an interface to the classes that
 *   implement it, from a function without a body to the functions that write it, and back up
 *   (InheritanceLinks.kt says which). Clicking goes there; several places open as a list to choose from.
 *
 *       on an interface, or a function of one          the "implemented" icon, down
 *       on a class with classes based on it,
 *         or a function that is overridden             the "overridden" icon, down
 *       on a function that implements / overrides      the "implementing" / "overriding" icon, up
 *
 *   The marks of a file are worked out once for each change of its text and each compiler run, then
 *   looked up token by token (as SharpComponentLineMarker does for components).
 */
package sharp.ide.inheritance

import com.intellij.codeInsight.daemon.LineMarkerInfo
import com.intellij.codeInsight.daemon.LineMarkerProvider
import com.intellij.codeInsight.navigation.NavigationGutterIconBuilder
import com.intellij.icons.AllIcons
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.util.Key
import com.intellij.openapi.util.NotNullLazyValue
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import sharp.ide.components.SharpComponentLineMarker
import sharp.ide.editor.FileViews
import sharp.ide.index.RunIndex

class SharpInheritanceLineMarker : LineMarkerProvider {

    private class MarkNow(val mark: InheritanceMark, val index: RunIndex)
    private class Kept(val stamp: Long, val run: String, val marks: Map<Int, MarkNow>)

    override fun getLineMarkerInfo(element: PsiElement): LineMarkerInfo<*>? {
        try {
            if (element.firstChild != null) return null                           // marks hang on tokens
            val file = element.containingFile ?: return null
            val found = marksOf(file)[element.textRange.startOffset] ?: return null
            val project = file.project
            val mark = found.mark
            val icon = when (mark.kind) {
                InheritanceKind.DOWN -> if (mark.implements) AllIcons.Gutter.ImplementedMethod else AllIcons.Gutter.OverridenMethod
                InheritanceKind.UP, InheritanceKind.BOTH -> if (mark.implements) AllIcons.Gutter.ImplementingMethod else AllIcons.Gutter.OverridingMethod
            }
            return NavigationGutterIconBuilder.create(icon)
                .setTargets(NotNullLazyValue.lazy { SharpComponentLineMarker.jumpTargets(project, found.index, mark.targets) })
                .setTooltipText(mark.tooltip)
                .setPopupTitle(mark.tooltip)
                .createLineMarkerInfo(element)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            return null
        }
    }

    /** The file's marks by the offset their name starts at now; found once per text and run. */
    private fun marksOf(file: PsiFile): Map<Int, MarkNow> {
        val virtualFile = file.virtualFile ?: return emptyMap()
        val view = FileViews.forFile(file.project, virtualFile, file.text) ?: return emptyMap()
        val stamp = file.modificationStamp
        file.getUserData(KEPT)?.let { if (it.stamp == stamp && it.run == view.index.run) return it.marks }
        val map = view.map
        val marks = HashMap<Int, MarkNow>()
        if (map != null) {
            for (mark in InheritanceLinks.marks(view)) {
                val now = map.mapRange(mark.from, mark.to) ?: continue
                marks[now.start] = MarkNow(mark, view.index)
            }
        }
        file.putUserData(KEPT, Kept(stamp, view.index.run, marks))
        return marks
    }

    companion object {
        private val KEPT = Key.create<Kept>("sharp.inheritance.marks")
    }
}
