/*
 * THE "SHARP COVERAGE" PANEL: what the last coverage run found, file by file
 *
 * A tool window of its own at the bottom, so coverage is not mixed with the compiler's errors or the
 * test results:
 *
 *     81.3% of lines (412 of 507) in 12 files
 *     File                      Coverage    Run    Missed    Lines    Not run
 *     src/devices.sharp         71%         120    49        169      66-71, 90-104, 140
 *     src/util/logger.sharp     94%         62     4         66       12, 40-42
 *
 * The least covered file is first. A double click (or Enter) opens the file at its first line that did
 * not run; in the editor every line with code has a green or a red bar at the left (SharpCoverage.kt).
 *
 * The buttons at its left:
 *
 *     run again            the selected "Sharp Program" configuration, with coverage
 *     the pages            the report's index.html in the browser: every file's source in green and red
 *     hide / show marks    the bars in the editor
 *
 *     SharpCoverageWindowFactory   makes the window's content (the platform asks on first show)
 *     SharpCoveragePanel           the table, the summary line, the buttons
 */
package sharp.ide.coverage

import com.intellij.icons.AllIcons
import com.intellij.ide.BrowserUtil
import com.intellij.execution.RunManager
import com.intellij.openapi.Disposable
import com.intellij.openapi.actionSystem.ActionManager
import com.intellij.openapi.actionSystem.ActionUpdateThread
import com.intellij.openapi.actionSystem.AnAction
import com.intellij.openapi.actionSystem.AnActionEvent
import com.intellij.openapi.actionSystem.DefaultActionGroup
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.fileEditor.OpenFileDescriptor
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.openapi.ui.SimpleToolWindowPanel
import com.intellij.openapi.util.Disposer
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.wm.ToolWindow
import com.intellij.openapi.wm.ToolWindowFactory
import com.intellij.ui.components.JBLabel
import com.intellij.ui.components.JBScrollPane
import com.intellij.ui.content.ContentFactory
import com.intellij.ui.table.JBTable
import com.intellij.util.ui.JBUI
import sharp.ide.execution.SharpRunConfiguration
import java.awt.BorderLayout
import java.awt.event.KeyAdapter
import java.awt.event.KeyEvent
import java.awt.event.MouseAdapter
import java.awt.event.MouseEvent
import java.nio.file.Files
import java.nio.file.Paths
import javax.swing.JPanel
import javax.swing.ListSelectionModel
import javax.swing.table.AbstractTableModel

class SharpCoverageWindowFactory : ToolWindowFactory, DumbAware {
    override fun createToolWindowContent(project: Project, toolWindow: ToolWindow) {
        val panel = SharpCoveragePanel(project)
        val content = ContentFactory.getInstance().createContent(panel, "", false)
        Disposer.register(content, panel)
        toolWindow.contentManager.addContent(content)
    }
}

class SharpCoveragePanel(private val project: Project) : SimpleToolWindowPanel(false, true), Disposable {
    private val rows = Rows()
    private val table = JBTable(rows)
    private val summary = JBLabel()

    init {
        table.selectionModel.selectionMode = ListSelectionModel.SINGLE_SELECTION
        table.emptyText.text = "No coverage run yet: choose \"Run with Sharp Coverage\" on a green arrow, or press the button at the left"
        table.setShowGrid(false)
        table.addKeyListener(object : KeyAdapter() {
            override fun keyPressed(event: KeyEvent) {
                if (event.keyCode == KeyEvent.VK_ENTER) { openSelected(); event.consume() }
            }
        })
        table.addMouseListener(object : MouseAdapter() {
            override fun mouseClicked(event: MouseEvent) {
                if (event.clickCount == 2 && event.button == MouseEvent.BUTTON1) openSelected()
            }
        })
        summary.border = JBUI.Borders.empty(4, 8)

        val whole = JPanel(BorderLayout())
        whole.add(summary, BorderLayout.NORTH)
        whole.add(JBScrollPane(table), BorderLayout.CENTER)
        setContent(whole)

        val buttons = DefaultActionGroup(RunAgain(), OpenPages(), ToggleMarks())
        val toolbar = ActionManager.getInstance().createActionToolbar("SharpCoverage", buttons, false)
        toolbar.targetComponent = this
        setToolbar(toolbar.component)

        project.messageBus.connect(this).subscribe(SharpCoverage.TOPIC, object : SharpCoverageListener {
            override fun coverageChanged() = ApplicationManager.getApplication().invokeLater { if (!project.isDisposed) refresh() }
        })
        refresh()
    }

    private fun refresh() {
        val service = SharpCoverageService.getInstance(project)
        val data = service.data
        // the least covered first: that is where there is something to do
        rows.files = data?.files?.sortedWith(compareBy<FileCoverage> { it.percent }.thenBy { it.shown }) ?: emptyList()
        rows.fireTableDataChanged()
        summary.text = when {
            data != null -> data.summary
            service.folder != null -> "The run wrote no coverage report (looked for ${service.folder}/lcov.info)"
            else -> "No coverage run yet"
        }
        summary.icon = if (data == null && service.folder != null) AllIcons.General.Warning else null
        if (rows.files.isNotEmpty()) {
            table.columnModel.getColumn(0).preferredWidth = 320
            table.columnModel.getColumn(5).preferredWidth = 360
        }
    }

    /** Open the chosen file at its first line that did not run (its top when every line ran). */
    private fun openSelected() {
        val file = rows.files.getOrNull(table.selectedRow) ?: return
        val found = LocalFileSystem.getInstance().findFileByPath(file.path) ?: return
        OpenFileDescriptor(project, found, ((file.firstMissed ?: 1) - 1).coerceAtLeast(0), 0).navigate(true)
    }

    override fun dispose() { }

    private class Rows : AbstractTableModel() {
        var files: List<FileCoverage> = emptyList()
        private val titles = listOf("File", "Coverage", "Run", "Missed", "Lines", "Not run")

        override fun getRowCount(): Int = files.size
        override fun getColumnCount(): Int = titles.size
        override fun getColumnName(column: Int): String = titles[column]
        override fun getValueAt(row: Int, column: Int): Any {
            val file = files[row]
            return when (column) {
                0 -> file.shown
                1 -> CoverageData.percentText(file.percent)
                2 -> file.ran
                3 -> file.missed
                4 -> file.total
                else -> file.missedText()
            }
        }
    }

    /** Run the selected "Sharp Program" configuration again, with coverage. */
    private inner class RunAgain : AnAction("Run with Sharp Coverage", "Run the selected Sharp configuration and measure its coverage", AllIcons.General.RunWithCoverage) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        override fun update(e: AnActionEvent) {
            e.presentation.isEnabled = RunManager.getInstance(project).selectedConfiguration?.configuration is SharpRunConfiguration
        }
        override fun actionPerformed(e: AnActionEvent) {
            val selected = RunManager.getInstance(project).selectedConfiguration ?: return
            SharpCoverageRuns.run(project, selected)
        }
    }

    /** The report's pages in the browser. */
    private inner class OpenPages : AnAction("Open the Report's Pages", "Every file's source in green and red, in the browser", AllIcons.General.Web) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        private fun page() = SharpCoverageService.getInstance(project).folder?.let { Paths.get(it, "index.html") }?.takeIf { Files.isRegularFile(it) }
        override fun update(e: AnActionEvent) { e.presentation.isEnabled = page() != null }
        override fun actionPerformed(e: AnActionEvent) { page()?.let { BrowserUtil.browse(it) } }
    }

    private inner class ToggleMarks : AnAction("Hide the Marks in the Editor", "The green and red bars beside the lines", AllIcons.Actions.ToggleVisibility) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        override fun update(e: AnActionEvent) {
            val service = SharpCoverageService.getInstance(project)
            e.presentation.isEnabled = service.data != null
            e.presentation.text = if (service.marksShown) "Hide the Marks in the Editor" else "Show the Marks in the Editor"
        }
        override fun actionPerformed(e: AnActionEvent) {
            val service = SharpCoverageService.getInstance(project)
            service.showMarks(!service.marksShown)
        }
    }
}
