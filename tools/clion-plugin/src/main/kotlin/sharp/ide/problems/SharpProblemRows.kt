/*
 * THE ROWS OF THE "SHARP PROBLEMS" PANEL
 *
 * The panel (SharpProblemsPanel.kt) lists what the compiler said in its last run - every error and
 * warning of the whole program, not only of the files that are open. This file is the part without
 * IDE classes: which rows, in which order, with which words. The tests ask it directly.
 *
 *     errors first, then warnings; within each by file, then by line and column
 *
 * so the top of the list is where to start: a program that does not parse yet has its syntax
 * errors there, each with the file and the line.
 */
package sharp.ide.problems

import sharp.ide.index.DiagnosticSeverity
import sharp.ide.index.DiagnosticsRun
import sharp.ide.index.SharpDiagnostic

/** One error or warning as a row: the diagnostic, its file as the editor knows it, and that file as shown. */
class ProblemRow(val diagnostic: SharpDiagnostic, val editorPath: String, val shownFile: String) {
    val isError: Boolean get() = diagnostic.severity == DiagnosticSeverity.ERROR

    /** `src/till.sharp:17:5` */
    val place: String get() = "$shownFile:${diagnostic.place.line}:${diagnostic.place.column}"
}

object SharpProblemRows {
    /**
     * The rows of a run. `toEditorPath` turns a path as the compiler wrote it into the editor's;
     * `base` is the project folder, left off the front of a file below it.
     */
    fun of(run: DiagnosticsRun, toEditorPath: (String) -> String, base: String?): List<ProblemRow> {
        val folder = base?.replace('\\', '/')?.trimEnd('/')
        return run.diagnostics
            .map { diagnostic ->
                val path = toEditorPath(diagnostic.place.file).replace('\\', '/')
                val shown = if (!folder.isNullOrEmpty() && path.startsWith("$folder/")) path.substring(folder.length + 1) else path
                ProblemRow(diagnostic, path, shown)
            }
            .sortedWith(compareBy<ProblemRow>({ !it.isError }, { it.shownFile }, { it.diagnostic.place.line }, { it.diagnostic.place.column }))
    }

    /** The line above the list: `2 errors, 1 warning`, and what else there is to know about the run. */
    fun summary(run: DiagnosticsRun): String {
        val errors = run.diagnostics.count { it.severity == DiagnosticSeverity.ERROR }
        val warnings = run.diagnostics.size - errors
        val words = StringBuilder()
        words.append(if (run.diagnostics.isEmpty()) "No problems" else "${counted(errors, "error")}, ${counted(warnings, "warning")}")
        if (run.manifest.level == "syntax-errors") words.append(" · the program does not parse yet: only syntax errors are listed")
        if (run.truncated) words.append(" · the compiler stopped listing at its limit")
        if (run.unreadable.isNotEmpty()) words.append(" · ${counted(run.unreadable.size, "file")} could not be read")
        return words.toString()
    }

    private fun counted(count: Int, word: String): String = if (count == 1) "1 $word" else "$count ${word}s"

    /** Everything the compiler said about one problem, as it prints it: the message, the label, notes, helps, related places. */
    fun details(row: ProblemRow): String {
        val d = row.diagnostic
        val text = StringBuilder()
        text.append(if (row.isError) "error" else "warning").append('[').append(d.code).append("]: ").append(d.message).append('\n')
        text.append("  --> ").append(row.place).append('\n')
        if (d.label.isNotEmpty()) text.append("      ").append(d.label).append('\n')
        for (related in d.related) {
            text.append("  ::: ").append(related.file).append(':').append(related.line).append(':').append(related.column)
            if (related.label.isNotEmpty()) text.append("   ").append(related.label)
            text.append('\n')
        }
        for (note in d.notes) text.append("  = note: ").append(note).append('\n')
        for (help in d.helps) text.append("  = help: ").append(help).append('\n')
        return text.toString()
    }
}
