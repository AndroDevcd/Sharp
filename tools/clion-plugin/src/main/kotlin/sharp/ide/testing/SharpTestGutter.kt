/*
 * THE GREEN ARROWS BESIDE TESTS, AND "RUN" ON A PROJECT'S TESTS
 *
 * In any file of a program that declares tests (`tests "..." { }`, `test "..." { }` - the tests
 * folder is the standard place, but a file of the program's sources may hold them too), the gutter
 * shows an arrow beside everything that can be run on its own: one test, a group, and on the
 * module's name all the tests of the file (SharpTestTargets.kt finds them). A click offers Run and
 * Debug, as the arrow beside a C++ test does.
 *
 * Two pieces of the platform make that:
 *
 *     SharpTestRunLineMarker    "does this word get an arrow?" - asked for every word the editor shows
 *     SharpTestRunProducer      "what is run for this place?" - fills in a "Sharp Program" configuration:
 *                               the folder the file belongs to, "run its tests", and which of them.
 *                               It also answers Run on the tests folder, or anywhere in a file of it, in
 *                               the Project view: all the tests.
 *
 * WHICH TESTS BUILD: the folder a Run on the file means (SharpProgramFolders.folderToRun) - a Sharp
 * project (a settings.json: `sharpc -P <folder> -tests`, the tests folder with the program), or a
 * plain folder of Sharp files (`sharpc -tests <its files>`, its tests folder among them). A file that
 * build leaves out gets no arrow. The configuration is the ordinary one (sharp.ide.execution); the
 * result is shown in the test view (SharpTestView.kt).
 */
package sharp.ide.testing

import com.intellij.execution.actions.ConfigurationContext
import com.intellij.execution.actions.ConfigurationFromContext
import com.intellij.execution.actions.LazyRunConfigurationProducer
import com.intellij.execution.configurations.ConfigurationFactory
import com.intellij.execution.lineMarker.ExecutorAction
import com.intellij.execution.lineMarker.RunLineMarkerContributor
import com.intellij.icons.AllIcons
import com.intellij.openapi.util.Key
import com.intellij.openapi.util.Ref
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import sharp.ide.coverage.SharpRunWithCoverageAction
import sharp.ide.profile.SharpRunWithProfilerAction
import sharp.ide.execution.SharpRunConfiguration
import sharp.ide.execution.SharpRunConfigurationType
import sharp.ide.execution.joinFilters
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.project.SharpProjectFile
import sharp.ide.project.SharpProjectFiles

/**
 * What a place runs: the tests of `folder` (a Sharp project when `project` is set, else a plain
 * folder built from its files), and which of them (`target`; null: all).
 */
class SharpTestChoice(val folder: String, val project: SharpProjectFile?, val target: TestTarget?) {
    val filters: List<String> get() = target?.filters ?: emptyList()

    /** The run configuration's name: `shop tests`, or what is run of them. */
    val title: String get() {
        val all = (project?.name ?: folder.substringAfterLast('/').ifEmpty { "program" }) + " tests"
        return when (target?.kind) {
            null -> all
            TestTargetKind.FILE -> "tests in ${target.title}"
            TestTargetKind.GROUP -> target.title
            TestTargetKind.TEST -> target.filters.first()
        }
    }
}

object SharpTestPlaces {
    private class Kept(val stamp: Long, val tests: FileTests, val targets: List<TestTarget>)
    private val KEPT = Key.create<Kept>("sharp.test.targets")

    /** What a file's text declares as it is now; read once for each change of the text. */
    fun testsOf(file: PsiFile): FileTests = kept(file).tests

    /** The targets of a file's text as it is now. */
    fun targetsOf(file: PsiFile): List<TestTarget> = kept(file).targets

    private fun kept(file: PsiFile): Kept {
        val stamp = file.modificationStamp
        file.getUserData(KEPT)?.let { if (it.stamp == stamp) return it }
        val tests = SharpTestTargets.scan(file.text, file.name)
        val made = Kept(stamp, tests, SharpTestTargets.targetsOf(tests, file.name))
        file.putUserData(KEPT, made)
        return made
    }

    /**
     * What the word `element` runs, when it is the word of a target in a file that declares tests and
     * is part of the tests build it would run (SharpTestGroups.isInBuild).
     */
    fun choiceAt(element: PsiElement): SharpTestChoice? {
        if (!SharpTokenKinds.NAMES.contains(element.node?.elementType)) return null
        val file = element.containingFile ?: return null
        val onDisk = file.virtualFile ?: return null
        val target = targetsOf(file).firstOrNull { it.offset == element.textRange.startOffset } ?: return null
        val groups = SharpTestGroups.getInstance(element.project)
        val (folder, project) = groups.buildOf(onDisk) ?: return null
        // (a file the build leaves out gets no arrow: its Run would not have it)
        if (!groups.isInBuild(onDisk)) return null
        return SharpTestChoice(folder, project, target)
    }
}

class SharpTestRunLineMarker : RunLineMarkerContributor() {
    override fun getInfo(element: PsiElement): Info? {
        val choice = SharpTestPlaces.choiceAt(element) ?: return null
        val one = choice.target?.kind == TestTargetKind.TEST
        val icon = if (one) AllIcons.RunConfigurations.TestState.Run else AllIcons.RunConfigurations.TestState.Run_run
        // (Run, Debug, "Run with Sharp Coverage": sharp.ide.coverage, and "Run with Sharp Profiler": sharp.ide.profile)
        return Info(icon, ExecutorAction.getActions(0) + SharpRunWithCoverageAction() + SharpRunWithProfilerAction()) { "Run ${choice.title}" }
    }
}

class SharpTestRunProducer : LazyRunConfigurationProducer<SharpRunConfiguration>() {
    override fun getConfigurationFactory(): ConfigurationFactory = SharpRunConfigurationType.instance().factory

    /**
     * A word with an arrow: that target. Anywhere else in a file of a project's tests folder, or on the
     * folder itself: all the tests. (Anywhere else in a file of the program's sources the program is run:
     * its `main` has the arrow of SharpMainGutter.kt.)
     */
    private fun choiceFor(context: ConfigurationContext): SharpTestChoice? {
        val element = context.psiLocation
        if (element != null) SharpTestPlaces.choiceAt(element)?.let { return it }
        val file = context.location?.virtualFile ?: return null
        val project = SharpProjectFiles.projectOfTest(file.path) ?: return null
        return SharpTestChoice(project.folder, project, null)
    }

    override fun setupConfigurationFromContext(configuration: SharpRunConfiguration, context: ConfigurationContext, sourceElement: Ref<PsiElement>): Boolean {
        val choice = choiceFor(context) ?: return false
        configuration.fields.programFolder = choice.folder
        configuration.fields.projectTests = true
        configuration.fields.testFilter = joinFilters(choice.filters)
        configuration.name = choice.title
        return true
    }

    override fun isConfigurationFromContext(configuration: SharpRunConfiguration, context: ConfigurationContext): Boolean {
        val choice = choiceFor(context) ?: return false
        return configuration.fields.projectTests &&
            configuration.programFolderPath() == choice.folder &&
            configuration.testFilters() == choice.filters
    }

    /** Where a test can be run, this is the answer, whatever else offers to run the file. */
    override fun isPreferredConfiguration(self: ConfigurationFromContext, other: ConfigurationFromContext): Boolean = true
}
