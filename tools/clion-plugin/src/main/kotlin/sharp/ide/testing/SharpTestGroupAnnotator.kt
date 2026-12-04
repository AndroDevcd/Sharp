/*
 * THE GROUP-NAME MARKS IN THE EDITOR, AND WHAT ALT+ENTER OFFERS ON THEM
 *
 * TestGroupChecks says what is wrong with the groups of the file as it is typed, against every other
 * file of the program (SharpTestGroups). This annotator draws it - on the name's text, with the
 * compiler's own words - the moment it is typed:
 *
 *     two groups are called "basket"                     tooltip: a link to the other place;
 *                                                        Alt+Enter: Go to the other "basket"
 *     "iu.login" names the group "iu", which ...         Alt+Enter: Change to "ui.login" (the closest group)
 *                                                                   Create `tests "iu" { }` in tests/iu_tests.sharp
 *
 * The compiler's marks of the same mistakes (E0941 - E0944) are then not drawn a second time
 * (SharpExternalAnnotator leaves out the ones that fall on a mark of this annotator).
 *
 * The platform asks an annotator about every element; the work is done once per text of the file
 * (kept by its stamp) and handed out at the name each mark belongs to (its first piece: a mark must
 * lie inside the element it is made on).
 */
package sharp.ide.testing

import com.intellij.codeInsight.intention.IntentionAction
import com.intellij.lang.annotation.AnnotationHolder
import com.intellij.lang.annotation.Annotator
import com.intellij.lang.annotation.HighlightSeverity
import com.intellij.openapi.application.WriteAction
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.fileEditor.OpenFileDescriptor
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.Key
import com.intellij.openapi.util.TextRange
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.VfsUtil
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import com.intellij.openapi.util.text.StringUtil
import sharp.ide.annotator.SharpRepairFix
import sharp.ide.annotator.TooltipLinks
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.paths.ProgramFiles
import java.net.URLEncoder
import java.nio.charset.StandardCharsets

class SharpTestGroupAnnotator : Annotator, DumbAware {

    override fun annotate(element: PsiElement, holder: AnnotationHolder) {
        // (a mark must lie inside the element it is made on: it is made on the name's first piece, the opening quote's)
        if (element.node?.elementType != SharpTokenKinds.STRING_TEXT || !element.text.startsWith("\"")) return
        try {
            val file = element.containingFile ?: return
            val range = element.textRange
            // (most strings are no group's name: they cost no more than a look at the file's groups, kept by its stamp)
            if (SharpTestPlaces.testsOf(file).groups.none { it.nameStart == range.startOffset }) return
            for (problem in problemsOf(file)) {
                if (problem.group.nameStart != range.startOffset) continue
                var annotation = holder.newAnnotation(HighlightSeverity.ERROR, problem.message)
                    .range(TextRange(problem.group.nameStart, minOf(problem.group.nameEnd, range.endOffset)))
                    .tooltip(tooltipOf(problem))
                for (fix in fixesOf(file, problem)) annotation = annotation.withFix(fix)
                annotation.create()
            }
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (_: Throwable) {
            // a mark that cannot be made is no mark
        }
    }

    companion object {
        private class Kept(val stamp: Long, val others: String, val problems: List<GroupProblem>)
        private val KEPT = Key.create<Kept>("sharp.test.group.problems")

        /**
         * What is wrong with the groups of this file as it is now: worked out once per text of the file and
         * state of the other files (SharpTestGroups.othersKey - a look at two counters, no file is read
         * to know that nothing changed).
         */
        fun problemsOf(file: PsiFile): List<GroupProblem> {
            val tests = SharpTestPlaces.testsOf(file)
            if (tests.groups.isEmpty()) return emptyList()
            val virtual = file.virtualFile ?: return emptyList()
            val stamp = file.modificationStamp
            val groups = SharpTestGroups.getInstance(file.project)
            val key = groups.othersKey(virtual)
            file.getUserData(KEPT)?.let { if (it.stamp == stamp && it.others == key) return it.problems }
            // (a file its tests build leaves out is part of no program's tests: nothing to say about its names)
            val problems = if (!groups.isInBuild(virtual)) emptyList()
                else TestGroupChecks.problems(tests, ProgramFiles.normalise(virtual.path), groups.othersAround(virtual))
            file.putUserData(KEPT, Kept(stamp, key, problems))
            return problems
        }

        /** The ranges this annotator marks in the file (SharpExternalAnnotator draws no compiler mark of the same kind there). */
        fun markedRanges(file: PsiFile): List<IntRange> = problemsOf(file).map { it.group.nameStart until it.group.nameEnd }

        private fun tooltipOf(problem: GroupProblem): String {
            val text = StringBuilder("<html><b>").append(StringUtil.escapeXmlEntities(problem.message)).append("</b> <small>[${problem.code}]</small>")
            problem.other?.let { other ->
                val href = TooltipLinks.PREFIX + "/here/${other.nameStart}/" + URLEncoder.encode(other.path, StandardCharsets.UTF_8)
                val what = if (problem.code == TestGroupChecks.DUPLICATE) "the other one" else "\"${other.fullName}\""
                text.append("<br>").append(what).append(": <a href=\"").append(href).append("\">")
                    .append(StringUtil.escapeXmlEntities(other.fileName + ":" + other.line)).append("</a>")
            }
            text.append("<br>help: ").append(StringUtil.escapeXmlEntities(TestGroupChecks.helpOf(problem))).append("</html>")
            return text.toString()
        }

        private fun fixesOf(file: PsiFile, problem: GroupProblem): List<IntentionAction> {
            val fixes = ArrayList<IntentionAction>()
            problem.other?.let { fixes += GoToGroupFix(if (problem.code == TestGroupChecks.DUPLICATE) "Go to the other \"${it.fullName}\"" else "Go to \"${it.fullName}\"", it.path, it.nameStart) }
            problem.closest?.let { closest ->
                val inner = problem.group.nameStart + 1
                val end = problem.group.nameEnd - 1
                if (end > inner) fixes += SharpRepairFix("Change to \"$closest\" (the closest declared group)", inner, end, closest, problem.group.fullName)
            }
            problem.missingParent?.let { parent ->
                val virtual = file.virtualFile ?: return@let
                val build = SharpTestGroups.getInstance(file.project).buildOf(virtual)
                // the project's tests folder; a plain folder has none: the new file stands beside this one
                val folder = build?.second?.testsPath ?: virtual.parent?.path ?: return@let
                fixes += CreateParentGroupFix(parent, ProgramFiles.normalise(folder))
            }
            return fixes
        }
    }
}

/** Alt+Enter: open the file of another group at its name. */
class GoToGroupFix(private val title: String, private val path: String, private val offset: Int) : IntentionAction, DumbAware {
    override fun getText(): String = title
    override fun getFamilyName(): String = "Sharp: go to a group"
    override fun startInWriteAction(): Boolean = false
    override fun isAvailable(project: Project, editor: Editor?, file: PsiFile?): Boolean = true
    override fun invoke(project: Project, editor: Editor?, file: PsiFile?) {
        val target = LocalFileSystem.getInstance().findFileByPath(path) ?: LocalFileSystem.getInstance().refreshAndFindFileByPath(path) ?: return
        OpenFileDescriptor(project, target, offset).navigate(true)
    }
}

/**
 * Alt+Enter on a missing parent: a new file in the tests folder that declares it, `tests "ui" { }`
 * (TestGroupChecks.newParentFile names it so that no file is overwritten), opened inside the group.
 */
class CreateParentGroupFix(private val parent: String, private val folder: String) : IntentionAction, DumbAware {
    val fileName: String get() = TestGroupChecks.newParentFile(parent) { java.io.File(folder, it).exists() }.first

    override fun getText(): String = "Create `tests \"$parent\" { }` in ${folder.substringAfterLast('/')}/$fileName"
    override fun getFamilyName(): String = "Sharp: declare a missing parent group"
    override fun startInWriteAction(): Boolean = false
    override fun isAvailable(project: Project, editor: Editor?, file: PsiFile?): Boolean = true

    override fun invoke(project: Project, editor: Editor?, file: PsiFile?) {
        val made = create(project) ?: return
        val text = VfsUtil.loadText(made)
        OpenFileDescriptor(project, made, text.indexOf("{\n") + 2).navigate(true)
    }

    /** Makes the file (and the folder) and returns it. */
    fun create(project: Project): com.intellij.openapi.vfs.VirtualFile? {
        val (name, text) = TestGroupChecks.newParentFile(parent) { java.io.File(folder, it).exists() }
        return WriteAction.computeAndWait<com.intellij.openapi.vfs.VirtualFile?, java.io.IOException> {
            val into = VfsUtil.createDirectoryIfMissing(folder) ?: return@computeAndWait null
            val made = into.createChildData(this, name)
            VfsUtil.saveText(made, text)
            made
        }.also { if (!project.isDisposed) com.intellij.psi.PsiDocumentManager.getInstance(project).commitAllDocuments() }
    }
}
