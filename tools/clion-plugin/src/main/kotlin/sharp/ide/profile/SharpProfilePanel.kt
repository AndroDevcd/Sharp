/*
 * THE "SHARP PROFILE" PANEL: where the time of the last profiled run went, function by function
 *
 * A tool window of its own at the bottom:
 *
 *     1.204 s on the clock, 1.150 s timed in 312 functions on 2 threads; timing a call costs 14 ns, taken out
 *     Function                        Own ms     Own %    Whole ms    Calls        Own ns/call   Waited ms   Where
 *     shop#total_of                   611.204    53.1%    802.118     1,200,000    509           0.000       orders.sharp:42
 *     std#list<shop#order>.at         190.914    16.6%    190.914     9,600,000    20            0.000       list.sharp:118
 *
 * The slowest by its own time is first; a click on a column's title sorts by that column. A double click
 * (or Enter) on a row opens the function where it is written. The field above the table narrows the rows
 * to the names that hold what is typed; "Only the program's own" leaves the library's functions out.
 *
 *     own      the time spent in the function itself, without the timed functions it called
 *     whole    ... with them
 *     waited   the time it stood still because another fiber had its thread or its lock (in neither)
 *
 * The button at its left runs the selected "Sharp Program" configuration again, profiled.
 *
 *     SharpProfileWindowFactory    makes the window's content (the platform asks on first show)
 *     SharpProfilePanel            the table, the summary line, the filter, the button
 */
package sharp.ide.profile

import com.intellij.execution.RunManager
import com.intellij.icons.AllIcons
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
import com.intellij.openapi.vfs.VirtualFile
import com.intellij.openapi.wm.ToolWindow
import com.intellij.openapi.wm.ToolWindowFactory
import com.intellij.ui.DocumentAdapter
import com.intellij.ui.SearchTextField
import com.intellij.ui.components.JBCheckBox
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
import javax.swing.JPanel
import javax.swing.ListSelectionModel
import javax.swing.SwingConstants
import javax.swing.event.DocumentEvent
import javax.swing.table.AbstractTableModel
import javax.swing.table.DefaultTableCellRenderer
import javax.swing.table.TableRowSorter

class SharpProfileWindowFactory : ToolWindowFactory, DumbAware {
    override fun createToolWindowContent(project: Project, toolWindow: ToolWindow) {
        val panel = SharpProfilePanel(project)
        val content = ContentFactory.getInstance().createContent(panel, "", false)
        Disposer.register(content, panel)
        toolWindow.contentManager.addContent(content)
    }
}

class SharpProfilePanel(private val project: Project) : SimpleToolWindowPanel(false, true), Disposable {
    private val rows = Rows()
    private val table = JBTable(rows)
    private val summary = JBLabel()
    private val filter = SearchTextField(false)
    private val ownOnly = JBCheckBox("Only the program's own")
    private var all: List<ProfileRow> = emptyList()

    init {
        table.selectionModel.selectionMode = ListSelectionModel.SINGLE_SELECTION
        table.emptyText.text = "No profiled run yet: choose \"Run with Sharp Profiler\" on a green arrow, or press the button at the left"
        table.setShowGrid(false)
        // a click on a title sorts by that column: the numbers as numbers, the largest first
        val sorter = TableRowSorter(rows)
        for (column in NUMBER_COLUMNS) sorter.setComparator(column, Comparator<Any> { a, b -> (a as Number).toDouble().compareTo((b as Number).toDouble()) })
        table.rowSorter = sorter
        val numbers = NumberCell()
        for (column in NUMBER_COLUMNS) table.columnModel.getColumn(column).cellRenderer = numbers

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
        filter.textEditor.emptyText.text = "Narrow to names that hold..."
        filter.addDocumentListener(object : DocumentAdapter() {
            override fun textChanged(event: DocumentEvent) = showRows()
        })
        ownOnly.toolTipText = "Leave out the functions of the standard library"
        ownOnly.addActionListener { showRows() }

        val top = JPanel(BorderLayout())
        top.add(summary, BorderLayout.NORTH)
        val narrowing = JPanel(BorderLayout(JBUI.scale(8), 0))
        narrowing.border = JBUI.Borders.empty(0, 8, 4, 8)
        narrowing.add(filter, BorderLayout.CENTER)
        narrowing.add(ownOnly, BorderLayout.EAST)
        top.add(narrowing, BorderLayout.SOUTH)

        val whole = JPanel(BorderLayout())
        whole.add(top, BorderLayout.NORTH)
        whole.add(JBScrollPane(table), BorderLayout.CENTER)
        setContent(whole)

        val buttons = DefaultActionGroup(RunAgain())
        val toolbar = ActionManager.getInstance().createActionToolbar("SharpProfile", buttons, false)
        toolbar.targetComponent = this
        setToolbar(toolbar.component)

        project.messageBus.connect(this).subscribe(SharpProfile.TOPIC, object : SharpProfileListener {
            override fun profileChanged() = ApplicationManager.getApplication().invokeLater { if (!project.isDisposed) refresh() }
        })
        refresh()
    }

    /** A new run's table (or none). */
    private fun refresh() {
        val service = SharpProfileService.getInstance(project)
        val data = service.data
        all = data?.rows ?: emptyList()
        rows.data = data
        summary.text = when {
            data != null -> data.summary
            service.file != null && service.marksOnly -> "<html><b>Nothing was timed.</b> Only the functions marked <code>@profile</code> are timed " +
                "(<code>-profile marked</code> in the configuration's compiler options, or <code>\"profile\": \"marked\"</code> in settings.json) - and the program ran none.<br>" +
                "For every function: write <code>-profile</code> in the options, or <code>\"profile\": \"all\"</code> in settings.json. " +
                "Or put <code>@profile</code> in front of the functions to time.</html>"
            service.file != null -> "<html>The run wrote no profile (looked for ${service.file}).<br>" +
                "The table is written when the program ENDS: one that was stopped with the Stop button, or is still running, has written none - " +
                "close the program itself (its window, its own way out) and the table appears.<br>" +
                "If it did end by itself: the Sharp that ran it is older than this panel needs (VM 4.0.37; <code>sharp -V</code> says which is installed) - " +
                "install the newer one and run again.</html>"
            else -> "No profiled run yet"
        }
        summary.icon = if (data == null && service.file != null) AllIcons.General.Warning else null
        showRows()
        if (all.isNotEmpty()) {
            table.columnModel.getColumn(NAME).preferredWidth = 420
            table.columnModel.getColumn(WHERE).preferredWidth = 220
        }
    }

    /** The rows that pass the field and the check box. */
    private fun showRows() {
        val wanted = filter.text.trim().lowercase()
        val own = ownOnly.isSelected
        rows.shown = all.filter { row ->
            (wanted.isEmpty() || row.name.lowercase().contains(wanted)) && (!own || !isLibrary(row))
        }
        rows.fireTableDataChanged()
    }

    /** A function of the standard library, by its name: `std#...`, `std.io#...`, `platform.kernel#...`. */
    private fun isLibrary(row: ProfileRow): Boolean {
        val module = row.name.substringBefore('#', "")
        return module == "std" || module.startsWith("std.") || module == "platform" || module.startsWith("platform.")
    }

    /** Open the chosen function where it is written. */
    private fun openSelected() {
        val at = table.selectedRow
        if (at < 0) return
        val row = rows.shown.getOrNull(table.convertRowIndexToModel(at)) ?: return
        if (!row.hasPlace) return
        val found = fileOf(row)
        if (found != null) {
            OpenFileDescriptor(project, found, (row.line - 1).coerceAtLeast(0), 0).navigate(true)
            return
        }
        // code the compiler or a generator WROTE, by a program that has no file of it (a build of single
        // files keeps none; a project's is in build/generated and is found above): the file it was written
        // FOR is opened instead - its line there is not known
        val about = ProfileRow.writtenFor(row.file) ?: return
        val source = LocalFileSystem.getInstance().findFileByPath(about) ?: return
        OpenFileDescriptor(project, source, 0, 0).navigate(true)
    }

    /** The file a row names: as written, else below the program folder, else below the project. */
    private fun fileOf(row: ProfileRow): VirtualFile? {
        val files = LocalFileSystem.getInstance()
        files.findFileByPath(row.file)?.let { return it }
        // (a program built in WSL names its files /mnt/c/...: the same file is C:/... here)
        val mounted = Regex("^/mnt/([a-zA-Z])/(.*)$").matchEntire(row.file)
        if (mounted != null) files.findFileByPath(mounted.groupValues[1].uppercase() + ":/" + mounted.groupValues[2])?.let { return it }
        val folder = SharpProfileService.getInstance(project).programFolder
        if (folder != null) files.findFileByPath("$folder/${row.file}")?.let { return it }
        return project.basePath?.let { files.findFileByPath("$it/${row.file}") }
    }

    override fun dispose() { }

    private class Rows : AbstractTableModel() {
        var data: ProfileData? = null
        var shown: List<ProfileRow> = emptyList()
        private val titles = listOf("Function", "Own ms", "Own %", "Whole ms", "Calls", "Own ns/call", "Waited ms", "Where")

        override fun getRowCount(): Int = shown.size
        override fun getColumnCount(): Int = titles.size
        override fun getColumnName(column: Int): String = titles[column]
        override fun getColumnClass(column: Int): Class<*> = when (column) {
            NAME, WHERE -> String::class.java
            CALLS -> java.lang.Long::class.java
            else -> java.lang.Double::class.java
        }

        /** The numbers are handed over AS numbers, so that sorting orders them; NumberCell writes them. */
        override fun getValueAt(row: Int, column: Int): Any {
            val function = shown[row]
            return when (column) {
                NAME -> function.name
                OWN -> function.ownNanos / 1e6
                PERCENT -> data?.ownPercent(function) ?: 0.0
                WHOLE -> function.wholeNanos / 1e6
                CALLS -> function.calls
                A_CALL -> function.ownNanosACall
                WAITED -> function.waitedNanos / 1e6
                else -> function.placeText
            }
        }
    }

    /** A number in its column: right-aligned, written the way the console's table writes it. */
    private class NumberCell : DefaultTableCellRenderer() {
        init { horizontalAlignment = SwingConstants.RIGHT }

        override fun getTableCellRendererComponent(table: javax.swing.JTable, value: Any?, selected: Boolean, focused: Boolean, row: Int, column: Int): java.awt.Component {
            val text = when (table.convertColumnIndexToModel(column)) {
                PERCENT -> ProfileData.percentText((value as Number).toDouble())
                CALLS -> ProfileData.grouped((value as Number).toLong())
                A_CALL -> ProfileData.grouped((value as Number).toDouble().toLong())
                else -> String.format(java.util.Locale.ROOT, "%.3f", (value as Number).toDouble())
            }
            return super.getTableCellRendererComponent(table, text, selected, focused, row, column)
        }
    }

    /** Run the selected "Sharp Program" configuration again, profiled. */
    private inner class RunAgain : AnAction("Run with Sharp Profiler", "Run the selected Sharp configuration and show where its time went", AllIcons.Actions.ProfileCPU) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        override fun update(e: AnActionEvent) {
            e.presentation.isEnabled = RunManager.getInstance(project).selectedConfiguration?.configuration is SharpRunConfiguration
        }
        override fun actionPerformed(e: AnActionEvent) {
            val selected = RunManager.getInstance(project).selectedConfiguration ?: return
            SharpProfileRuns.run(project, selected)
        }
    }

    companion object {
        private const val NAME = 0
        private const val OWN = 1
        private const val PERCENT = 2
        private const val WHOLE = 3
        private const val CALLS = 4
        private const val A_CALL = 5
        private const val WAITED = 6
        private const val WHERE = 7
        private val NUMBER_COLUMNS = listOf(OWN, PERCENT, WHOLE, CALLS, A_CALL, WAITED)
    }
}
