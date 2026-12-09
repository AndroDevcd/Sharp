/*
 * THE PROFILER IN THE IDE: where the time of the last profiled run went
 *
 * A "Sharp Program" configuration with "Profile" on - or "Run with Sharp Profiler" on a green arrow -
 * builds the program with `-profile all`, so that every function of the program and the library is
 * timed, and runs it as it always runs (compiled by the JIT, at its real speed). The program writes
 * the table when it ends: on the console, as ever, and - because the run sets SHARP_PROFILE_FILE - into
 * <program folder>/build/profile/profile.tsv (sharp.ide.execution.SharpRunState). When the run ends:
 *
 *     SharpProfileService      reads that file (SharpProfileData.kt) and keeps it; tells whoever
 *                              listens (the panel) and shows the "Sharp Profile" tool window
 *     SharpProfilePanel.kt     the table: every function, its own time, its share, the whole time,
 *                              its calls; a double click opens the function
 *
 * It is a view of a run that is OVER, not a live one: the numbers are those of the last profiled run,
 * until the next one replaces them.
 *
 * WHICH FUNCTIONS. Every one, unless the configuration's own compiler options say `-profile marked`
 * (only what `@profile` stands in front of) - or the project's settings.json says "profile": "marked".
 */
package sharp.ide.profile

import com.intellij.execution.ProgramRunnerUtil
import com.intellij.execution.RunManager
import com.intellij.execution.RunnerAndConfigurationSettings
import com.intellij.execution.actions.ConfigurationContext
import com.intellij.execution.executors.DefaultRunExecutor
import com.intellij.icons.AllIcons
import com.intellij.openapi.actionSystem.ActionUpdateThread
import com.intellij.openapi.actionSystem.AnAction
import com.intellij.openapi.actionSystem.AnActionEvent
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.components.Service
import com.intellij.openapi.components.service
import com.intellij.openapi.project.Project
import com.intellij.openapi.wm.ToolWindowManager
import com.intellij.util.messages.Topic
import sharp.ide.execution.SharpRunConfiguration
import sharp.ide.execution.SharpRunConfigurationType
import java.nio.charset.StandardCharsets
import java.nio.file.Files
import java.nio.file.Paths

/** Told when the profile that is shown changed: a profiled run ended. On any thread. */
interface SharpProfileListener {
    fun profileChanged()
}

object SharpProfile {
    const val WINDOW = "Sharp Profile"
    const val FILE_VARIABLE = "SHARP_PROFILE_FILE"
    val TOPIC: Topic<SharpProfileListener> = Topic.create("Sharp profile", SharpProfileListener::class.java)

    /** Where a profiled run of the program in `folder` writes its table. */
    fun profileFile(programFolder: String): String = "$programFolder/build/profile/profile.tsv"

    /**
     * The compiler options of a profiled build: `-profile all` added, unless the options written in
     * the configuration already say `-profile` (they are then the user's own choice of what is timed).
     */
    fun compilerOptions(written: List<String>): List<String> = if ("-profile" in written) written else written + listOf("-profile", "all")

    /**
     * Do the options written in the configuration ask for `-profile marked` - only what `@profile`
     * marks is timed? (A program with no such mark then times nothing, and writes no table.)
     * Plain `-profile` and `-profile all` time every function.
     */
    fun timesMarksOnly(written: List<String>): Boolean {
        val at = written.indexOf("-profile")
        return at >= 0 && written.getOrNull(at + 1) == "marked"
    }

    /**
     * WHAT A RUN TIMES, from the three places that can say so - the first that does decides:
     *
     *     the configuration's compiler options     `-profile`, `-profile all`: ALL; `-profile marked`: MARKED
     *     its "Profile" tick (or "Run with Sharp Profiler")    ALL
     *     the project's settings.json              "profile": "all" / "marked"
     *
     * NONE: the run is not timed, and the panel is left as it is.
     */
    fun modeOf(writtenOptions: List<String>, ticked: Boolean, ofProject: String?): Mode {
        if ("-profile" in writtenOptions) return if (timesMarksOnly(writtenOptions)) Mode.MARKED else Mode.ALL
        if (ticked) return Mode.ALL
        return when (ofProject) {
            "all" -> Mode.ALL
            "marked" -> Mode.MARKED
            else -> Mode.NONE
        }
    }

    enum class Mode { NONE, MARKED, ALL }
}

@Service(Service.Level.PROJECT)
class SharpProfileService(private val project: Project) {
    /** What the last profiled run found (null: none yet, or its file could not be read). */
    @Volatile
    var data: ProfileData? = null
        private set

    /** The file `data` was read from. */
    @Volatile
    var file: String? = null
        private set

    /** The folder of the program that was run: a file the profile names without its folder is looked for below it. */
    @Volatile
    var programFolder: String? = null
        private set

    /** The last run timed only what `@profile` marks (`-profile marked` in the options, or "profile": "marked" in settings.json). */
    @Volatile
    var marksOnly: Boolean = false
        private set

    /** A profiled run is about to start: the table of the run before must not be taken for this one's. */
    fun runStarts(programFolder: String) {
        try {
            val path = Paths.get(SharpProfile.profileFile(programFolder))
            Files.createDirectories(path.parent)
            Files.deleteIfExists(path)
        } catch (e: java.io.IOException) {
            // (then the old file may be read again: the panel's times would be the last run's)
        }
    }

    /** A profiled run of the program in `programFolder` ended: read its table, show it. */
    fun runEnded(programFolder: String, marksOnly: Boolean = false) {
        this.marksOnly = marksOnly
        val written = SharpProfile.profileFile(programFolder)
        val path = Paths.get(written)
        data = try {
            if (Files.isRegularFile(path)) ProfileData.parse(String(Files.readAllBytes(path), StandardCharsets.UTF_8)) else null
        } catch (e: java.io.IOException) {
            null
        }
        file = written
        this.programFolder = programFolder
        if (project.isDisposed) return
        project.messageBus.syncPublisher(SharpProfile.TOPIC).profileChanged()
        ApplicationManager.getApplication().invokeLater {
            if (project.isDisposed) return@invokeLater
            val window = ToolWindowManager.getInstance(project).getToolWindow(SharpProfile.WINDOW) ?: return@invokeLater
            window.isAvailable = true
            window.show()
        }
    }

    companion object {
        fun getInstance(project: Project): SharpProfileService = project.service()
    }
}

object SharpProfileRuns {
    /**
     * Run what `settings` runs, profiled: a copy of the configuration with "Profile" on, kept as a
     * temporary configuration (`shop (profile)`) so that it can be run again. False when `settings`
     * is not a Sharp configuration.
     */
    fun run(project: Project, settings: RunnerAndConfigurationSettings): Boolean {
        val original = settings.configuration as? SharpRunConfiguration ?: return false
        val manager = RunManager.getInstance(project)
        val name = if (original.fields.profile) original.name else original.name + " (profile)"
        val timed = manager.allSettings.firstOrNull { it.name == name && it.configuration is SharpRunConfiguration }
            ?: manager.createConfiguration(name, SharpRunConfigurationType.instance().factory).also {
                it.isTemporary = true
                manager.addConfiguration(it)
            }
        val fields = (timed.configuration as SharpRunConfiguration).fields
        fields.copyFrom(original.fields)
        fields.profile = true
        fields.coverage = false      // (a coverage run is on the debugger: what it would time is not the program's speed)
        fields.buildOnly = false
        manager.selectedConfiguration = timed
        ProgramRunnerUtil.executeConfiguration(timed, DefaultRunExecutor.getRunExecutorInstance())
        return true
    }
}

/** "Run with Sharp Profiler": in the menu of a green arrow (a test, a group), beside Run, Debug and coverage. */
class SharpRunWithProfilerAction : AnAction("Run with Sharp Profiler", "Run it and show where its time went, function by function", AllIcons.Actions.ProfileCPU) {
    override fun getActionUpdateThread(): ActionUpdateThread = ActionUpdateThread.BGT

    override fun update(e: AnActionEvent) {
        e.presentation.isEnabledAndVisible = e.project != null
    }

    override fun actionPerformed(e: AnActionEvent) {
        val project = e.project ?: return
        val context = ConfigurationContext.getFromContext(e.dataContext, e.place)
        val settings = context.findExisting() ?: context.configuration ?: return
        SharpProfileRuns.run(project, settings)
    }
}
