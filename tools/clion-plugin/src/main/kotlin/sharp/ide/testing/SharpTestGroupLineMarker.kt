/*
 * THE ARROWS BETWEEN A GROUP AND ITS CHILDREN IN OTHER FILES
 *
 *     tests "ui" { ... }              ui.sharp           an arrow down: the groups of other files inside it
 *     tests "ui.login" { ... }        ui/login.sharp     an arrow up: the group it names as its parent
 *
 * A group at the top of a file may get groups from other files (`tests "ui.login"` puts `login`
 * inside `ui`), which nothing in ui.sharp shows - the arrow does, like the one from an interface to
 * the classes that implement it. Clicking goes there; several open as a list. The groups are the
 * ones of the program as typed (SharpTestGroups).
 */
package sharp.ide.testing

import com.intellij.codeInsight.daemon.LineMarkerInfo
import com.intellij.codeInsight.daemon.LineMarkerProvider
import com.intellij.codeInsight.navigation.NavigationGutterIconBuilder
import com.intellij.icons.AllIcons
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.NotNullLazyValue
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiManager
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.navigation.SharpJumpTarget
import sharp.ide.paths.ProgramFiles

class SharpTestGroupLineMarker : LineMarkerProvider {

    override fun getLineMarkerInfo(element: PsiElement): LineMarkerInfo<*>? {
        try {
            if (element.firstChild != null || element.node?.elementType != SharpTokenKinds.CONTEXT_KEYWORD || element.text != "tests") return null
            val file = element.containingFile ?: return null
            val virtual = file.virtualFile ?: return null
            val group = SharpTestPlaces.testsOf(file).groups.firstOrNull { it.wordOffset == element.textRange.startOffset && it.kind == GroupKind.TOP } ?: return null
            val path = ProgramFiles.normalise(virtual.path)
            val others = SharpTestGroups.getInstance(file.project).othersAround(virtual)
            val project = file.project

            val children = TestGroupChecks.childrenElsewhere(group.fullName, path, others)
            if (children.isNotEmpty()) {
                val tooltip = if (children.size == 1) "\"${children[0].fullName}\" (${children[0].fileName}) is inside this group"
                    else "${children.size} groups of other files are inside this group"
                return NavigationGutterIconBuilder.create(AllIcons.Gutter.ImplementedMethod)
                    .setTargets(NotNullLazyValue.lazy { targets(project, children) })
                    .setTooltipText(tooltip)
                    .setPopupTitle("Groups inside \"${group.fullName}\"")
                    .createLineMarkerInfo(element)
            }
            val parentName = SharpTestTargets.parentOf(group.fullName) ?: return null
            val parent = others.firstOrNull { it.fullName == parentName && it.kind == GroupKind.TOP } ?: return null
            return NavigationGutterIconBuilder.create(AllIcons.Gutter.ImplementingMethod)
                .setTargets(NotNullLazyValue.lazy { targets(project, listOf(parent)) })
                .setTooltipText("Inside the group \"${parent.fullName}\" (${parent.fileName})")
                .setPopupTitle("The group \"${parent.fullName}\"")
                .createLineMarkerInfo(element)
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (_: Throwable) {
            return null
        }
    }

    companion object {
        /** Each group's name in its file, as a place go-to opens (SharpJumpTarget). */
        fun targets(project: Project, groups: List<KnownGroup>): List<PsiElement> {
            val psi = PsiManager.getInstance(project)
            return groups.mapNotNull { group ->
                val virtual = LocalFileSystem.getInstance().findFileByPath(group.path) ?: return@mapNotNull null
                val token = psi.findFile(virtual)?.findElementAt(group.nameStart) ?: return@mapNotNull null
                SharpJumpTarget(token, virtual, group.nameStart)
            }
        }
    }
}
