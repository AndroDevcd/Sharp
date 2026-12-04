/*
 * CTRL+CLICK ON A PARENT IN A DOTTED GROUP NAME
 *
 *     tests "ui.login" { }       Ctrl+click on `ui`: the declaration of the group `ui`, in whatever file
 *     tests "a.b.c" { }          on `a`: the group `a`; on `b`: the group `a.b`
 *
 * The last part is the group's own name (nothing to go to). Asked by SharpGotoDeclarationHandler
 * before the compiler's table of uses: a group's name is a text to the compiler, not a use.
 */
package sharp.ide.testing

import com.intellij.openapi.project.Project
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.VirtualFile

object SharpTestGroupNavigation {
    /** The full name of the parent whose part of a dotted name stands at `offset`, or null. Plain text in, plain text out. */
    fun parentNameAt(text: CharSequence, offset: Int, fileName: String): String? {
        val tests = SharpTestTargets.scan(text, fileName)
        val group = tests.groups.firstOrNull { it.kind == GroupKind.TOP && offset > it.nameStart && offset < it.nameEnd } ?: return null
        val parts = SharpTestTargets.partsOf(text, group)
        return parts.dropLast(1).firstOrNull { offset >= it.second.first && offset <= it.second.last + 1 }?.first
    }

    /** Where the parent at `offset` of `file` (its text now: `text`) is declared: its file and the offset of its name. */
    fun parentAt(project: Project, file: VirtualFile, text: CharSequence, offset: Int): Pair<VirtualFile, Int>? {
        if (!SharpTestGroups.mayDeclareTests(text)) return null
        val parent = parentNameAt(text, offset, file.name) ?: return null
        val declared = TestGroupChecks.declarationOf(parent, SharpTestGroups.getInstance(project).groupsAround(file, text)) ?: return null
        val target = LocalFileSystem.getInstance().findFileByPath(declared.path) ?: return null
        return target to declared.nameStart
    }
}
