/*
 * HoneRunner - "Run hone install": starts hone in a project's folder, shows its output in the Run tool window
 * and reads the packages again when it ends.
 */
package sharp.ide.packages

import com.intellij.execution.configurations.GeneralCommandLine
import com.intellij.execution.process.KillableProcessHandler
import com.intellij.execution.process.ProcessListener
import com.intellij.execution.process.ProcessEvent
import com.intellij.execution.RunContentExecutor
import com.intellij.notification.NotificationGroupManager
import com.intellij.notification.NotificationType
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.project.Project
import sharp.ide.annotator.DiagnosticHtml
import java.nio.charset.StandardCharsets

object HoneRunner {

    /** `hone install` in `folder` (default: the first Sharp project folder). Must be called on the UI thread or any thread; it only starts the process. */
    fun install(project: Project, folder: String? = null) {
        val service = SharpPackagesService.getInstance(project)
        val hone = service.honeCommand()
        if (hone == null) {
            NotificationGroupManager.getInstance().getNotificationGroup("Sharp")
                .createNotification("hone not found", DiagnosticHtml.escape(HoneCommand.notFoundText()), NotificationType.ERROR)
                .notify(project)
            return
        }
        val where = folder ?: service.projectFolders().firstOrNull() ?: project.basePath
        if (where == null) return
        ApplicationManager.getApplication().invokeLater {
            if (project.isDisposed) return@invokeLater
            try {
                val line = GeneralCommandLine(HoneCommand.commandLine(hone, listOf("install")))
                    .withWorkDirectory(where).withCharset(StandardCharsets.UTF_8)
                val handler = KillableProcessHandler(line)
                handler.addProcessListener(object : ProcessListener {
                    override fun processTerminated(event: ProcessEvent) = service.changed()
                })
                RunContentExecutor(project, handler).withTitle("hone install").withActivateToolWindow(true).run()
            } catch (e: Exception) {
                NotificationGroupManager.getInstance().getNotificationGroup("Sharp")
                    .createNotification("hone install could not start", DiagnosticHtml.escape(e.message ?: e.toString()), NotificationType.ERROR)
                    .notify(project)
            }
        }
    }
}
