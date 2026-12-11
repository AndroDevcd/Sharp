/*
 * THE "SHARP PACKAGES" PANEL: every package of the project's lock, one row each
 *
 *     Package                        Version   Status                    Needed by                Sharp
 *     github.com/x/yaml              1.2.0     installed                 this project             0.7.0
 *     github.com/x/lexer             0.3.1     MISSING from the cache    github.com/x/yaml 1.2.0
 *     github.com/me/robot_io         1.4.0     linked to ../robot_io     this project
 *
 * The buttons: Run hone install (output in the Run window), Open in Explorer (the selected package's folder),
 * Open settings.json. The panel reads again whenever packages.lock, packages.local or settings.json change
 * (SharpPackagesService). The rows come from SharpPackages / PackageRows, which need no IDE.
 */
package sharp.ide.packages

import com.intellij.icons.AllIcons
import com.intellij.ide.actions.RevealFileAction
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
import java.awt.BorderLayout
import java.io.File
import javax.swing.JPanel
import javax.swing.ListSelectionModel
import javax.swing.table.AbstractTableModel

/** The text of the panel's columns; no IDE classes. */
object PackageRows {
    val TITLES = listOf("Package", "Version", "Status", "Needed by", "Sharp")

    fun statusText(info: PackageInfo): String = when (info.status) {
        PackageStatus.INSTALLED -> if (info.locked) "installed" else "installed (not locked)"
        PackageStatus.MISSING -> if (info.locked) "MISSING from the cache" else "MISSING from the cache (not locked)"
        PackageStatus.LINKED -> "linked to ${info.linkedTo}"
        PackageStatus.LINK_MISSING -> "linked to ${info.linkedTo} (folder is not there)"
    }

    /** `several`: more than one project is shown, so "this project" says which. */
    fun neededByText(info: PackageInfo, projectName: String, several: Boolean): String =
        info.neededBy.joinToString(", ") { if (several && it == SharpPackages.THIS_PROJECT) "project $projectName" else it }

    fun cell(info: PackageInfo, column: Int, projectName: String, several: Boolean): String = when (column) {
        0 -> info.address
        1 -> info.version.ifEmpty { "(linked)" }
        2 -> statusText(info)
        3 -> neededByText(info, projectName, several)
        else -> info.sharpNeeded ?: ""
    }
}

class SharpPackagesWindowFactory : ToolWindowFactory, DumbAware {
    override fun createToolWindowContent(project: Project, toolWindow: ToolWindow) {
        val panel = SharpPackagesPanel(project)
        val content = ContentFactory.getInstance().createContent(panel, "", false)
        Disposer.register(content, panel)
        toolWindow.contentManager.addContent(content)
    }
}

class SharpPackagesPanel(private val project: Project) : SimpleToolWindowPanel(false, true), Disposable {
    private class Row(val set: PackageSet, val info: PackageInfo)

    private val rows = ArrayList<Row>()
    private var several = false
    private val model = object : AbstractTableModel() {
        override fun getRowCount(): Int = rows.size
        override fun getColumnCount(): Int = PackageRows.TITLES.size
        override fun getColumnName(column: Int): String = PackageRows.TITLES[column]
        override fun getValueAt(row: Int, column: Int): Any {
            val r = rows[row]
            return PackageRows.cell(r.info, column, r.set.projectFolder.substringAfterLast('/'), several)
        }
    }
    private val table = JBTable(model)
    private val summary = JBLabel()

    init {
        table.selectionModel.selectionMode = ListSelectionModel.SINGLE_SELECTION
        table.emptyText.text = "This project uses no packages: hone install github.com/<owner>/<repo>"
        table.setShowGrid(false)
        summary.border = JBUI.Borders.empty(4, 8)
        val whole = JPanel(BorderLayout())
        whole.add(summary, BorderLayout.NORTH)
        whole.add(JBScrollPane(table), BorderLayout.CENTER)
        setContent(whole)

        val toolbar = ActionManager.getInstance().createActionToolbar(
            "SharpPackages", DefaultActionGroup(RunInstall(), OpenInExplorer(), OpenSettings()), false,
        )
        toolbar.targetComponent = this
        setToolbar(toolbar.component)

        project.messageBus.connect(this).subscribe(SharpPackagesService.TOPIC, object : SharpPackagesListener {
            override fun packagesChanged() = ApplicationManager.getApplication().invokeLater { if (!project.isDisposed) refresh() }
        })
        refresh()
        // the first read may not have happened yet (the project has just opened): ask for one
        SharpPackagesService.getInstance(project).changed()
    }

    private fun refresh() {
        val sets = SharpPackagesService.getInstance(project).sets()
        rows.clear()
        several = sets.size > 1
        for (set in sets) for (info in set.packages) rows.add(Row(set, info))
        model.fireTableDataChanged()
        val missing = rows.count { it.info.status == PackageStatus.MISSING }
        summary.text = when {
            rows.isEmpty() -> "No packages"
            missing > 0 -> "${rows.size} packages, $missing not installed: press Run hone install"
            else -> "${rows.size} packages"
        }
        summary.icon = if (missing > 0) AllIcons.General.Warning else null
        if (rows.isNotEmpty()) table.columnModel.getColumn(0).preferredWidth = 300
    }

    private fun selected(): Row? = rows.getOrNull(table.selectedRow)

    private fun firstFolder(): String? = selected()?.set?.projectFolder
        ?: SharpPackagesService.getInstance(project).projectFolders().firstOrNull()

    override fun dispose() { }

    private inner class RunInstall : AnAction("Run hone install", "Download every package the project lists", AllIcons.Actions.Download) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        override fun actionPerformed(e: AnActionEvent) {
            HoneRunner.install(project, firstFolder())
        }
    }

    private inner class OpenInExplorer : AnAction("Open in Explorer", "Show the folder of the selected package", AllIcons.Actions.MenuOpen) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.EDT
        override fun update(e: AnActionEvent) {
            e.presentation.isEnabled = selected()?.info?.isThere == true
        }
        override fun actionPerformed(e: AnActionEvent) {
            val info = selected()?.info ?: return
            RevealFileAction.openDirectory(File(info.folder))
        }
    }

    private inner class OpenSettings : AnAction("Open settings.json", "The project's settings.json", AllIcons.FileTypes.Json) {
        override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
        override fun update(e: AnActionEvent) {
            e.presentation.isEnabled = firstFolder() != null
        }
        override fun actionPerformed(e: AnActionEvent) {
            val folder = firstFolder() ?: return
            val file = LocalFileSystem.getInstance().refreshAndFindFileByPath("$folder/${SharpPackages.SETTINGS}") ?: return
            OpenFileDescriptor(project, file).navigate(true)
        }
    }
}
