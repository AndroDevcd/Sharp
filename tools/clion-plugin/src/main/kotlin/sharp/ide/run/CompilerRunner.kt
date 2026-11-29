/*
 * CompilerRunner - prepares a run folder and starts the compiler on it.
 *
 * WHAT THIS IS FOR
 *   One run, from "here are the files" to "the process ended". It does NOT read the
 *   compiler's answer (that is DiagnosticsReader's job) and never touches the editor:
 *   it only deals with files and a process.
 *
 *   Steps (doc/ide.md section 3.3):
 *     1. into the run folder write
 *          files.txt       one source path per line, in the compiler's form
 *          bodies_for.txt  the Sharp files open in editors (the compiler writes
 *                          per-function information for these only)
 *          run.sh          the script with its placeholders filled in
 *     2. build the command from the launcher setting, `{script}` being run.sh
 *     3. start it (ProcessLauncher), with a time limit and cancellation
 *     4. say how it ended. A process that did not start, ran too long, or was cancelled
 *        is reported here; whether the compiler's files are there and valid is decided
 *        later by looking at the folder.
 *
 *   The compiler runs in WSL on this machine, so paths are translated Windows -> WSL
 *   when the launcher starts wsl.exe (see PathTranslator).
 */
package sharp.ide.run

import com.intellij.openapi.progress.ProgressIndicator
import sharp.ide.paths.PathTranslator
import java.nio.charset.StandardCharsets
import java.nio.file.Files
import java.nio.file.Path

/** Everything one run needs. All paths in `files` and `openFiles` are in the EDITOR's form (`C:/x/y`). */
class RunRequest(
    val folder: Path,
    val files: List<String>,
    val openFiles: List<String>,
    val launcher: String,
    val script: String,
    val vm: String,
    val compiler: String,
    val extraArguments: List<String>,
    val timeoutSeconds: Int,
    /** Null: paths are passed as they are (the compiler runs where the IDE runs). */
    val translator: PathTranslator?,
    /**
     * Not null: the INSTALLED Sharp is started directly - `vm compiler -files <list> -ide <folder> extra...` -
     * and `launcher`, `script` and `translator` are not used. The file list goes through `-files` because a
     * command line has a length limit (32,767 characters on Windows) that a few hundred paths pass.
     */
    val direct: Boolean = false,
    /**
     * The text of files that are edited and not saved, by EDITOR path: the compiler checks this text
     * instead of the file on disk (`unsaved.txt`, doc/ide.md 4.2). Empty: every file is read from disk.
     */
    val unsaved: Map<String, String> = emptyMap(),
)

/** What went wrong with a run, in words for the owner: shown once as a quiet notification. */
class RunFailure(val reason: String, val command: String, val outputTail: String)

sealed class RunOutcome {
    /** The process ended; `exitCode` is only logged (the compiler exits 0 even for a program with errors). */
    class Finished(val exitCode: Int, val outputTail: String, val command: String) : RunOutcome()
    class Failed(val failure: RunFailure) : RunOutcome()
    object Cancelled : RunOutcome()
}

class CompilerRunner(private val launcher: ProcessLauncher) {

    /** Seconds the process may run beyond the script's own `timeout`, so the script's kill of the compiler happens first. */
    private val graceSeconds = 10L

    fun run(request: RunRequest, indicator: ProgressIndicator): RunOutcome {
        if (request.direct) return runDirectly(request, indicator)
        val toCompiler = { path: String -> request.translator?.toWsl(path) ?: path }
        val folder = request.folder
        val scriptFile = folder.resolve("run.sh")
        val filesList = folder.resolve("files.txt")
        val command: List<String>
        try {
            Files.createDirectories(folder)
            writeLines(filesList, request.files.map(toCompiler))
            writeLines(folder.resolve("bodies_for.txt"), request.openFiles.map(toCompiler))
            writeUnsaved(request, toCompiler)
            val script = CommandTemplate.fillScript(
                request.script,
                ScriptValues(
                    vm = request.vm,
                    compiler = request.compiler,
                    filesList = toCompiler(filesList.toString().replace('\\', '/')),
                    ideDirectory = toCompiler(folder.toString().replace('\\', '/')),
                    extraArguments = request.extraArguments,
                    timeoutSeconds = request.timeoutSeconds,
                ),
            )
            Files.write(scriptFile, script.toByteArray(StandardCharsets.UTF_8))     // `\n` line ends, no BOM
            command = CommandTemplate.launcherArguments(request.launcher, toCompiler(scriptFile.toString().replace('\\', '/')))
        } catch (e: java.io.IOException) {
            return RunOutcome.Failed(RunFailure("could not prepare the run folder $folder: ${e.message}", "", ""))
        }
        val shown = command.joinToString(" ") { if (it.contains(' ')) "\"$it\"" else it }
        val timeoutMillis = (request.timeoutSeconds + graceSeconds) * 1000
        return when (val result = launcher.launch(command, timeoutMillis, indicator)) {
            is LaunchResult.CouldNotStart ->
                RunOutcome.Failed(RunFailure("the compiler could not be started: ${result.message}", shown, ""))
            is LaunchResult.TimedOut ->
                RunOutcome.Failed(RunFailure("the compiler did not finish within ${request.timeoutSeconds} seconds", shown, tail(result.output)))
            is LaunchResult.Cancelled -> RunOutcome.Cancelled
            is LaunchResult.Finished ->
                // 124 is what `timeout` exits with when it ended the compiler: the script's own limit was reached.
                if (result.exitCode == 124) {
                    RunOutcome.Failed(RunFailure("the compiler did not finish within ${request.timeoutSeconds} seconds", shown, tail(result.output)))
                } else {
                    RunOutcome.Finished(result.exitCode, tail(result.output), shown)
                }
        }
    }

    /** The installed compiler, started as a process of its own: no shell and no script in between. */
    private fun runDirectly(request: RunRequest, indicator: ProgressIndicator): RunOutcome {
        val folder = request.folder
        val filesList = folder.resolve("files.txt")
        // (on Windows the compiler names every file with backslashes: it is given them that way, so that
        //  the path it reports is letter for letter the path it was given)
        val toCompiler = { path: String -> request.translator?.toWsl(path) ?: path }
        try {
            Files.createDirectories(folder)
            writeLines(filesList, request.files.map(toCompiler))
            writeLines(folder.resolve("bodies_for.txt"), request.openFiles.map(toCompiler))
            writeUnsaved(request, toCompiler)
        } catch (e: java.io.IOException) {
            return RunOutcome.Failed(RunFailure("could not prepare the run folder $folder: ${e.message}", "", ""))
        }
        val command = listOf(request.vm, request.compiler, "-files", filesList.toString(), "-ide", folder.toString()) + request.extraArguments
        val shown = command.joinToString(" ") { if (it.contains(' ')) "\"$it\"" else it }
        return when (val result = launcher.launch(command, request.timeoutSeconds * 1000L, indicator)) {
            is LaunchResult.CouldNotStart ->
                RunOutcome.Failed(RunFailure("the compiler could not be started: ${result.message}", shown, ""))
            is LaunchResult.TimedOut ->
                RunOutcome.Failed(RunFailure("the compiler did not finish within ${request.timeoutSeconds} seconds", shown, tail(result.output)))
            is LaunchResult.Cancelled -> RunOutcome.Cancelled
            is LaunchResult.Finished -> RunOutcome.Finished(result.exitCode, tail(result.output), shown)
        }
    }

    /**
     * The unsaved texts, each as a file `unsaved/<n>.sharp` of the run folder, and `unsaved.txt`: one line
     * per file, the program file's path, a tab, the path of the file that holds its text. Nothing is written
     * when no file is unsaved.
     */
    private fun writeUnsaved(request: RunRequest, toCompiler: (String) -> String) {
        if (request.unsaved.isEmpty()) return
        val folder = request.folder.resolve("unsaved")
        Files.createDirectories(folder)
        val lines = ArrayList<String>()
        for ((i, entry) in request.unsaved.entries.withIndex()) {
            val copy = folder.resolve("$i.sharp")
            Files.write(copy, entry.value.toByteArray(StandardCharsets.UTF_8))
            // (the installed compiler is given the path as it is; a script inside WSL the translated one)
            val copyPath = if (request.direct) copy.toString() else toCompiler(copy.toString().replace('\\', '/'))
            lines.add(toCompiler(entry.key) + "\t" + copyPath)
        }
        writeLines(request.folder.resolve("unsaved.txt"), lines)
    }

    private fun writeLines(file: Path, lines: List<String>) {
        val text = if (lines.isEmpty()) "" else lines.joinToString("\n") + "\n"
        Files.write(file, text.toByteArray(StandardCharsets.UTF_8))
    }

    /** The last 20 lines of the output: what a failure message shows. */
    private fun tail(output: String): String = output.lines().takeLast(20).joinToString("\n")
}
