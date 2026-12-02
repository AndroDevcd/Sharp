/*
 * THE "SHARP PROBLEMS" PANEL: every error and warning of the last compiler run, in one list
 *
 * The editor marks what is wrong in the file that is open. A mistake in a file that is NOT open - a
 * syntax error somewhere that stops the whole program from parsing - shows nowhere there. This tool
 * window (at the bottom, like Build or Problems) lists them all:
 *
 *     2 errors, 1 warning
 *     ⛔ src/till.sharp:17:5      E0401  `printn` is not known here
 *     ⛔ src/main.sharp:4:1       E0100  expected a declaration, found `}`
 *     ⚠ src/cart.sharp:30:9      W1036  `total` is never read
 *
 * A double click (or Enter) opens the file at the place. The side shows everything the compiler
 * said about the chosen row: the label, the notes, what to do, the related places.
 *
 * It follows the runs by itself: each run of the compiler - after a save, a pause in typing, or
 * "Recompile Sharp Program" - replaces the list. After a run asked for by hand that found errors, or
 * a run that failed altogether, the window is brought up, so the answer is never somewhere unseen.
 *
 *     SharpProblems                  the topic a run is announced on, and "bring the window up"
 *     SharpProblemsWindowFactory     makes the window's content (the platform asks on first show)
 *     SharpProblemsPanel             the list, the details, the summary line
 *     SharpProblemRows               which rows, in which order (SharpProblemRows.kt; no IDE classes)
 */
package sharp.ide.problems

import com.intellij.icons.AllIcons
import com.intellij.openapi.Disposable
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.fileEditor.OpenFileDescriptor
import com.intellij.openapi.project.DumbAware
import com.intellij.openapi.project.Project
import com.intellij.openapi.ui.SimpleToolWindowPanel
import com.intellij.openapi.util.Disposer
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.wm.ToolWindow
import com.intellij.openapi.wm.ToolWindowFactory
import com.intellij.openapi.wm.ToolWindowManager
import com.intellij.ui.ColoredListCellRenderer
import com.intellij.ui.JBSplitter
import com.intellij.ui.SimpleTextAttributes
import com.intellij.ui.components.JBLabel
import com.intellij.ui.components.JBList
import com.intellij.ui.components.JBScrollPane
import com.intellij.ui.components.JBTextArea
import com.intellij.ui.content.ContentFactory
import com.intellij.util.messages.Topic
import com.intellij.util.ui.JBUI
import sharp.ide.run.AnalysisService
import sharp.ide.settings.SharpApplicationSettings
import java.awt.BorderLayout
import java.awt.event.KeyAdapter
import java.awt.event.KeyEvent
import java.awt.event.MouseAdapter
import java.awt.event.MouseEvent
import javax.swing.DefaultListModel
import javax.swing.JList
import javax.swing.JPanel
import javax.swing.ListSelectionModel

/** Told after every run of the compiler, whether it gave diagnostics or failed. May be called on any thread. */
interface SharpProblemsListener {
    fun runEnded()
}

object SharpProblems {
    const val WINDOW = "Sharp Problems"

    val TOPIC: Topic<SharpProblemsListener> = Topic.create("Sharp problems", SharpProblemsListener::class.java)

    /** A run ended: whoever shows its result reads it again. */
    fun announce(project: Project) {
        if (project.isDisposed) return
        project.messageBus.syncPublisher(TOPIC).runEnded()
    }

    /** Bring the window up (it is made available first: a project gets it with its first Sharp run). */
    fun reveal(project: Project) {
        ApplicationManager.getApplication().invokeLater {
            if (project.isDisposed) return@invokeLater
            val window = ToolWindowManager.getInstance(project).getToolWindow(WINDOW) ?: return@invokeLater
            window.isAvailable = true
            window.show()
        }
    }
}

class SharpProblemsWindowFactory : ToolWindowFactory, DumbAware {
    override fun createToolWindowContent(project: Project, toolWindow: ToolWindow) {
        val panel = SharpProblemsPanel(project)
        val content = ContentFactory.getInstance().createContent(panel, "", false)
        Disposer.register(content, panel)
        toolWindow.contentManager.addContent(content)
    }
}

class SharpProblemsPanel(private val project: Project) : SimpleToolWindowPanel(false, true), Disposable {
    private val rows = DefaultListModel<ProblemRow>()
    private val list = JBList(rows)
    private val summary = JBLabel()
    private val details = JBTextArea()

    init {
        list.selectionMode = ListSelectionModel.SINGLE_SELECTION
        list.cellRenderer = RowRenderer()
        list.emptyText.text = "The compiler has not answered yet"
        list.addListSelectionListener { showDetails() }
        list.addKeyListener(object : KeyAdapter() {
            override fun keyPressed(event: KeyEvent) {
                if (event.keyCode == KeyEvent.VK_ENTER) { openSelected(); event.consume() }
            }
        })
        list.addMouseListener(object : MouseAdapter() {
            override fun mouseClicked(event: MouseEvent) {
                if (event.clickCount == 2 && event.button == MouseEvent.BUTTON1) openSelected()
            }
        })

        details.isEditable = false
        details.lineWrap = true
        details.wrapStyleWord = true
        details.border = JBUI.Borders.empty(6)
        summary.border = JBUI.Borders.empty(4, 8)

        val split = JBSplitter(false, 0.6f)
        split.firstComponent = JBScrollPane(list)
        split.secondComponent = JBScrollPane(details)
        val whole = JPanel(BorderLayout())
        whole.add(summary, BorderLayout.NORTH)
        whole.add(split, BorderLayout.CENTER)
        setContent(whole)

        project.messageBus.connect(this).subscribe(SharpProblems.TOPIC, object : SharpProblemsListener {
            override fun runEnded() = ApplicationManager.getApplication().invokeLater { if (!project.isDisposed) refresh() }
        })
        refresh()
    }

    /** Show the newest run: its rows, or why there is none. */
    private fun refresh() {
        val service = AnalysisService.getInstance(project)
        val failure = service.lastFailure
        val run = service.latest
        val chosen = list.selectedValue?.let { it.place + it.diagnostic.code }

        rows.clear()
        if (failure != null) {
            // the compiler did not give an answer at all: say why, and what it printed last
            summary.text = "The compiler run failed: ${failure.reason}"
            summary.icon = AllIcons.General.Error
            list.emptyText.text = "No list of problems: the run failed (see the right side)"
            details.text = failure.reason + "\n\n" + failure.command + "\n\n" + failure.outputTail
            details.caretPosition = 0
            return
        }
        if (run == null) {
            summary.text = "The compiler has not answered yet"
            summary.icon = null
            details.text = ""
            return
        }

        val translator = AnalysisService.translatorFor(SharpApplicationSettings.getInstance().state, project.basePath)
        val found = SharpProblemRows.of(run, { translator?.toEditorPath(it) ?: it }, project.basePath)
        for (row in found) rows.addElement(row)
        summary.text = SharpProblemRows.summary(run)
        summary.icon = when {
            found.any { it.isError } -> AllIcons.General.Error
            found.isNotEmpty() -> AllIcons.General.Warning
            else -> AllIcons.General.InspectionsOK
        }
        list.emptyText.text = "No problems"

        // keep the row that was chosen when it is still there; else the first one
        val again = found.indexOfFirst { it.place + it.diagnostic.code == chosen }
        if (found.isNotEmpty()) list.selectedIndex = if (again >= 0) again else 0
        showDetails()
    }

    private fun showDetails() {
        val row = list.selectedValue
        details.text = if (row == null) "" else SharpProblemRows.details(row)
        details.caretPosition = 0
    }

    /** Open the chosen row's file at its line and column. */
    private fun openSelected() {
        val row = list.selectedValue ?: return
        val file = LocalFileSystem.getInstance().findFileByPath(row.editorPath) ?: return
        val place = row.diagnostic.place
        OpenFileDescriptor(project, file, (place.line - 1).coerceAtLeast(0), (place.column - 1).coerceAtLeast(0)).navigate(true)
    }

    override fun dispose() { }

    private class RowRenderer : ColoredListCellRenderer<ProblemRow>() {
        override fun customizeCellRenderer(list: JList<out ProblemRow>, row: ProblemRow?, index: Int, selected: Boolean, focused: Boolean) {
            if (row == null) return
            icon = if (row.isError) AllIcons.General.Error else AllIcons.General.Warning
            append(row.place, SimpleTextAttributes.REGULAR_ATTRIBUTES)
            append("   " + row.diagnostic.code + "  ", SimpleTextAttributes.GRAYED_ATTRIBUTES)
            append(row.diagnostic.message, SimpleTextAttributes.REGULAR_ATTRIBUTES)
        }
    }
}
