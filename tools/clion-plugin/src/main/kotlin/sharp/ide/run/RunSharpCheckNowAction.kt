/*
 * RunSharpCheckNowAction - "Recompile Sharp Program": the button in the main toolbar, and Tools menu.
 *
 * WHAT THIS IS FOR
 *   Runs the compiler on the program straight away, STARTING OVER: a run that is going is ended,
 *   nothing of the last run is taken as still true, no debounce, and even when checking on save
 *   is switched off. It is the way out when the checks seem stuck - the errors in the editor no
 *   longer follow the code - like "Sync Project with Gradle Files" in Android Studio.
 *   A failure is always shown (not "once"), and a short note says how many errors and warnings
 *   the run found. Registered in plugin.xml.
 *
 *   The button is shown in a project that has Sharp code: a program folder chosen by hand, a
 *   Sharp project (settings.json), or a compiler that has answered once.
 */
package sharp.ide.run

import com.intellij.openapi.actionSystem.ActionUpdateThread
import com.intellij.openapi.actionSystem.AnAction
import com.intellij.openapi.actionSystem.AnActionEvent
import com.intellij.openapi.project.Project
import sharp.ide.execution.SharpProgramFolders
import sharp.ide.project.SharpProjectFiles

class RunSharpCheckNowAction : AnAction() {

    override fun actionPerformed(event: AnActionEvent) {
        val project = event.project ?: return
        AnalysisService.getInstance(project).recompile()
    }

    override fun update(event: AnActionEvent) {
        val project = event.project
        event.presentation.isEnabledAndVisible = project != null && hasSharpCode(project)
    }

    private fun hasSharpCode(project: Project): Boolean {
        if (AnalysisService.getInstance(project).hasSharpProgram()) return true
        if (SharpProgramFolders.chosen(project).isNotEmpty()) return true
        return SharpProgramFolders.current(project).any { SharpProjectFiles.isProject(it) }
    }

    /** `update` reads the settings and at most a settings.json, so it runs on a background thread. */
    override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT
}
