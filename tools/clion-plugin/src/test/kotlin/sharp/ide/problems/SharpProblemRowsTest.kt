package sharp.ide.problems

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import sharp.ide.index.DiagnosticSeverity
import sharp.ide.index.DiagnosticsRun
import sharp.ide.index.Place
import sharp.ide.index.RunManifest
import sharp.ide.index.SharpDiagnostic

/** The rows of the "Sharp Problems" panel: which, in which order, with which words. */
class SharpProblemRowsTest {
    private fun problem(severity: DiagnosticSeverity, code: String, file: String, line: Int, column: Int, message: String = "something") =
        SharpDiagnostic(severity, code, message, Place(file, 0, 1, line, column, line, column + 1, ""), "", emptyList(), emptyList(), emptyList())

    private fun run(level: String, vararg problems: SharpDiagnostic, truncated: Boolean = false, unreadable: Map<String, String> = emptyMap()) =
        DiagnosticsRun(RunManifest("r1", level, 0, 0, emptyList()), problems.toList(), truncated, unreadable)

    @Test
    fun errorsComeFirstThenByFileAndLine() {
        val found = SharpProblemRows.of(
            run("full",
                problem(DiagnosticSeverity.WARNING, "W1036", "/work/shop/src/cart.sharp", 3, 1),
                problem(DiagnosticSeverity.ERROR, "E0401", "/work/shop/src/till.sharp", 17, 5),
                problem(DiagnosticSeverity.ERROR, "E0100", "/work/shop/src/main.sharp", 9, 2),
                problem(DiagnosticSeverity.ERROR, "E0301", "/work/shop/src/main.sharp", 4, 1)),
            { it }, "/work/shop")
        assertEquals(listOf("src/main.sharp:4:1", "src/main.sharp:9:2", "src/till.sharp:17:5", "src/cart.sharp:3:1"), found.map { it.place })
        assertEquals(listOf(true, true, true, false), found.map { it.isError })
    }

    @Test
    fun aFileOutsideTheProjectKeepsItsWholePathAndTheCompilersPathIsTurnedIntoTheEditors() {
        val found = SharpProblemRows.of(
            run("full", problem(DiagnosticSeverity.ERROR, "E0401", "/mnt/c/lib/tools.sharp", 2, 1)),
            { it.replace("/mnt/c/", "C:/") }, "C:/work/shop")
        assertEquals("C:/lib/tools.sharp", found.single().editorPath)
        assertEquals("C:/lib/tools.sharp:2:1", found.single().place)
    }

    @Test
    fun theSummaryCountsAndSaysWhatElseThereIsToKnow() {
        assertEquals("No problems", SharpProblemRows.summary(run("full")))
        assertEquals("1 error, 0 warnings",
            SharpProblemRows.summary(run("full", problem(DiagnosticSeverity.ERROR, "E0401", "a.sharp", 1, 1))))
        val parse = SharpProblemRows.summary(run("syntax-errors",
            problem(DiagnosticSeverity.ERROR, "E0100", "a.sharp", 1, 1), problem(DiagnosticSeverity.ERROR, "E0100", "b.sharp", 1, 1),
            truncated = true, unreadable = mapOf("c.sharp" to "gone")))
        assertTrue(parse, parse.startsWith("2 errors, 0 warnings"))
        assertTrue(parse, parse.contains("does not parse yet"))
        assertTrue(parse, parse.contains("limit"))
        assertTrue(parse, parse.contains("1 file could not be read"))
    }

    @Test
    fun theDetailsAreWhatTheCompilerPrints() {
        val whole = SharpDiagnostic(
            DiagnosticSeverity.ERROR, "E0401", "`printn` is not known here", Place("/work/shop/src/till.sharp", 0, 6, 17, 5, 17, 11, ""),
            "no function of that name", listOf("names are looked up in the file's module and its imports"), listOf("did you mean `println`?"),
            listOf(Place("/work/shop/src/io.sharp", 0, 1, 3, 9, 3, 10, "`println` is declared here")))
        val row = SharpProblemRows.of(run("full", whole), { it }, "/work/shop").single()
        assertEquals(
            "error[E0401]: `printn` is not known here\n" +
            "  --> src/till.sharp:17:5\n" +
            "      no function of that name\n" +
            "  ::: /work/shop/src/io.sharp:3:9   `println` is declared here\n" +
            "  = note: names are looked up in the file's module and its imports\n" +
            "  = help: did you mean `println`?\n",
            SharpProblemRows.details(row))
    }
}
