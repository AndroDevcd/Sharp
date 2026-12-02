/*
 * COVERAGE IN THE IDE: the last coverage run of the project, and the marks it puts in the editor
 *
 * A "Sharp Program" configuration with "Measure coverage" on - or "Run with Sharp Coverage" on a green
 * arrow - builds the program with `-coverage-build` and runs it on sdb, which counts the lines that run
 * and writes  <program folder>/build/coverage  (sharp.ide.execution.SharpRunState). When that run ends:
 *
 *     SharpCoverageService     reads the report's lcov.info (SharpCoverageData.kt) and keeps it; tells
 *                              whoever listens (the panel) and marks the open editors
 *     the marks                a bar at the left of every line with code: green when it ran, red when
 *                              it did not. Only the program's own files have them.
 *     SharpCoveragePanel.kt    the "Sharp Coverage" tool window: the files, their percentages
 *
 * The marks are those of the LAST coverage run: they move with the lines as the text is edited, and go
 * when "Hide the marks" is chosen in the panel or the next coverage run replaces them.
 */
package sharp.ide.coverage

import com.intellij.execution.ProgramRunnerUtil
import com.intellij.execution.RunManager
import com.intellij.execution.RunnerAndConfigurationSettings
import com.intellij.execution.actions.ConfigurationContext
import com.intellij.execution.executors.DefaultRunExecutor
import com.intellij.icons.AllIcons
import com.intellij.openapi.Disposable
import com.intellij.openapi.actionSystem.ActionUpdateThread
import com.intellij.openapi.actionSystem.AnAction
import com.intellij.openapi.actionSystem.AnActionEvent
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.components.Service
import com.intellij.openapi.components.service
import com.intellij.openapi.editor.Editor
import com.intellij.openapi.editor.EditorFactory
import com.intellij.openapi.editor.event.EditorFactoryEvent
import com.intellij.openapi.editor.event.EditorFactoryListener
import com.intellij.openapi.editor.markup.HighlighterLayer
import com.intellij.openapi.editor.markup.LineMarkerRendererEx
import com.intellij.openapi.editor.markup.RangeHighlighter
import com.intellij.openapi.fileEditor.FileDocumentManager
import com.intellij.openapi.project.Project
import com.intellij.openapi.util.Key
import com.intellij.openapi.wm.ToolWindowManager
import com.intellij.ui.JBColor
import com.intellij.util.messages.Topic
import sharp.ide.execution.SharpRunConfiguration
import sharp.ide.execution.SharpRunConfigurationType
import java.awt.Color
import java.awt.Graphics
import java.awt.Rectangle
import java.nio.charset.StandardCharsets
import java.nio.file.Files
import java.nio.file.Paths

/** Told when the coverage that is shown changed: a run ended, the marks were hidden. On any thread. */
interface SharpCoverageListener {
    fun coverageChanged()
}

object SharpCoverage {
    const val WINDOW = "Sharp Coverage"
    val TOPIC: Topic<SharpCoverageListener> = Topic.create("Sharp coverage", SharpCoverageListener::class.java)

    /** Where a coverage run of the program in `folder` writes its report. */
    fun reportFolder(programFolder: String): String = "$programFolder/build/coverage"
}

@Service(Service.Level.PROJECT)
class SharpCoverageService(private val project: Project) : Disposable {
    /** What the last coverage run found (null: none yet, or its report could not be read). */
    @Volatile
    var data: CoverageData? = null
        private set

    /** The report folder `data` was read from. */
    @Volatile
    var folder: String? = null
        private set

    @Volatile
    var marksShown = true
        private set

    init {
        // an editor opened later gets the marks of the run that is shown
        EditorFactory.getInstance().addEditorFactoryListener(object : EditorFactoryListener {
            override fun editorCreated(event: EditorFactoryEvent) {
                if (event.editor.project == project) mark(event.editor)
            }
        }, this)
    }

    /** A coverage run of the program in `programFolder` ended: read its report, show it. */
    fun runEnded(programFolder: String) {
        val report = SharpCoverage.reportFolder(programFolder)
        val file = Paths.get(report, "lcov.info")
        data = try {
            if (Files.isRegularFile(file)) CoverageData.parse(String(Files.readAllBytes(file), StandardCharsets.UTF_8), programFolder) else null
        } catch (e: java.io.IOException) {
            null
        }
        folder = report
        marksShown = true
        changed()
        ApplicationManager.getApplication().invokeLater {
            if (project.isDisposed) return@invokeLater
            val window = ToolWindowManager.getInstance(project).getToolWindow(SharpCoverage.WINDOW) ?: return@invokeLater
            window.isAvailable = true
            window.show()
        }
    }

    fun showMarks(shown: Boolean) {
        marksShown = shown
        changed()
    }

    private fun changed() {
        if (project.isDisposed) return
        project.messageBus.syncPublisher(SharpCoverage.TOPIC).coverageChanged()
        ApplicationManager.getApplication().invokeLater {
            if (project.isDisposed) return@invokeLater
            for (editor in EditorFactory.getInstance().allEditors) if (editor.project == project) mark(editor)
        }
    }

    /** Put the marks of the run that is shown on one editor (taking the old ones off first). */
    private fun mark(editor: Editor) {
        editor.getUserData(MARKS)?.forEach { editor.markupModel.removeHighlighter(it) }
        editor.putUserData(MARKS, null)
        val found = data ?: return
        if (!marksShown) return
        val path = FileDocumentManager.getInstance().getFile(editor.document)?.path ?: return
        val file = found.fileAt(path) ?: return

        val lines = editor.document.lineCount
        val made = ArrayList<RangeHighlighter>()
        for ((line, hits) in file.lines) {
            if (line < 1 || line > lines) continue
            val mark = editor.markupModel.addLineHighlighter(line - 1, HighlighterLayer.FIRST, null)
            mark.lineMarkerRenderer = Bar(if (hits > 0) RAN else MISSED)
            made += mark
        }
        editor.putUserData(MARKS, made)
    }

    override fun dispose() { }

    /** The bar at the left edge of the gutter beside one line. */
    private class Bar(private val colour: Color) : LineMarkerRendererEx {
        override fun paint(editor: Editor, g: Graphics, r: Rectangle) {
            g.color = colour
            g.fillRect(r.x, r.y, 4, r.height)
        }
        override fun getPosition(): LineMarkerRendererEx.Position = LineMarkerRendererEx.Position.LEFT
    }

    companion object {
        private val MARKS = Key.create<List<RangeHighlighter>>("sharp.coverage.marks")
        private val RAN: Color = JBColor(Color(0x2E, 0x9E, 0x47), Color(0x3F, 0xB8, 0x5A))
        private val MISSED: Color = JBColor(Color(0xD6, 0x45, 0x45), Color(0xE0, 0x60, 0x60))

        fun getInstance(project: Project): SharpCoverageService = project.service()
    }
}

object SharpCoverageRuns {
    /**
     * Run what `settings` runs, with coverage: a copy of the configuration with "Measure coverage" on,
     * kept as a temporary configuration (`shop tests (coverage)`) so that it can be run again.
     * False when `settings` is not a Sharp configuration.
     */
    fun run(project: Project, settings: RunnerAndConfigurationSettings): Boolean {
        val original = settings.configuration as? SharpRunConfiguration ?: return false
        val manager = RunManager.getInstance(project)
        val name = if (original.fields.coverage) original.name else original.name + " (coverage)"
        val measured = manager.allSettings.firstOrNull { it.name == name && it.configuration is SharpRunConfiguration }
            ?: manager.createConfiguration(name, SharpRunConfigurationType.instance().factory).also {
                it.isTemporary = true
                manager.addConfiguration(it)
            }
        val fields = (measured.configuration as SharpRunConfiguration).fields
        fields.copyFrom(original.fields)
        fields.coverage = true
        fields.buildOnly = false
        manager.selectedConfiguration = measured
        ProgramRunnerUtil.executeConfiguration(measured, DefaultRunExecutor.getRunExecutorInstance())
        return true
    }
}

/** "Run with Sharp Coverage": in the menu of a green arrow (a test, a group, `def main`), beside Run and Debug. */
class SharpRunWithCoverageAction : AnAction("Run with Sharp Coverage", "Run it and show which lines of the program ran", AllIcons.General.RunWithCoverage) {
    override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT

    override fun update(e: AnActionEvent) {
        e.presentation.isEnabledAndVisible = e.project != null
    }

    override fun actionPerformed(e: AnActionEvent) {
        val project = e.project ?: return
        val context = ConfigurationContext.getFromContext(e.dataContext, e.place)
        val settings = context.findExisting() ?: context.configuration ?: return
        SharpCoverageRuns.run(project, settings)
    }
}
