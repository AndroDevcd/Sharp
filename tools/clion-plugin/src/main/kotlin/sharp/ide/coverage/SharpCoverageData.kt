/*
 * WHAT A COVERAGE RUN FOUND, read from its lcov.info
 *
 * A run with coverage (`sharpc -coverage`, or a run configuration with "Measure coverage") ends with
 * sdb writing a report folder; `lcov.info` in it is the one the plugin reads - a plain text file, the
 * same one Codecov, Coveralls and genhtml read:
 *
 *     SF:src/till.sharp          a source file, named from the project's folder on
 *     DA:17,3                    line 17 has code and ran 3 times
 *     DA:18,0                    line 18 has code and did not run
 *     end_of_record
 *
 * Only lines WITH code are listed: a comment or a `}` is neither run nor missed. Only the program's
 * own files are in it (no library, no tests).
 *
 * No IDE classes here: the panel and the marks in the editor (SharpCoveragePanel.kt, SharpCoverageMarks.kt)
 * show what this file reads, and its tests need no IDE.
 */
package sharp.ide.coverage

import kotlin.math.floor

/** One source file of the report: every line with code, and how often it ran (0: missed). */
class FileCoverage(
    /** As the report names it: from the project's folder on (`src/till.sharp`), or a whole path. */
    val shown: String,
    /** The whole path, forward slashes. */
    val path: String,
    val lines: Map<Int, Long>,
) {
    val total: Int get() = lines.size
    val ran: Int = lines.values.count { it > 0 }
    val missed: Int get() = total - ran
    val percent: Double get() = if (total == 0) 100.0 else 100.0 * ran / total

    /** The first line that did not run (null: every line ran). */
    val firstMissed: Int? get() = lines.entries.filter { it.value == 0L }.minOfOrNull { it.key }

    /** `12, 40-43, 57`: the lines that did not run; a run of them goes on over lines without code. */
    fun missedText(most: Int = 12): String {
        val runs = ArrayList<String>()
        var first = 0
        var last = 0
        fun close() {
            if (first != 0) runs += if (first == last) "$first" else "$first-$last"
            first = 0
        }
        for ((line, hits) in lines.toSortedMap()) {
            if (hits > 0) { close(); continue }
            if (first == 0) first = line
            last = line
        }
        close()
        return if (runs.size > most) runs.take(most).joinToString(", ") + ", ..." else runs.joinToString(", ")
    }
}

class CoverageData(
    /** The folder the report's file names start from: the project's folder. */
    val root: String,
    /** By name. */
    val files: List<FileCoverage>,
) {
    val total: Int = files.sumOf { it.total }
    val ran: Int = files.sumOf { it.ran }
    val percent: Double get() = if (total == 0) 100.0 else 100.0 * ran / total

    /** `81.3% of lines (412 of 507) in 12 files` */
    val summary: String get() =
        "${percentText(percent)} of lines ($ran of $total) in ${files.size} ${if (files.size == 1) "file" else "files"}"

    /** The file with this whole path (either slash; on Windows the letters' case does not count). */
    fun fileAt(path: String): FileCoverage? {
        val wanted = path.replace('\\', '/')
        return files.firstOrNull { it.path.equals(wanted, ignoreCase = true) }
    }

    companion object {
        /** Read the text of an lcov.info. `root`: the folder relative names start from. */
        fun parse(text: String, root: String): CoverageData {
            val base = root.replace('\\', '/').trimEnd('/')
            val files = ArrayList<FileCoverage>()
            var name: String? = null
            var lines = HashMap<Int, Long>()
            for (raw in text.lineSequence()) {
                val line = raw.trim()
                when {
                    line.startsWith("SF:") -> { name = line.substring(3); lines = HashMap() }
                    line.startsWith("DA:") -> {
                        val parts = line.substring(3).split(',')
                        val number = parts.getOrNull(0)?.toIntOrNull()
                        val hits = parts.getOrNull(1)?.toLongOrNull()
                        if (number != null && hits != null) lines[number] = (lines[number] ?: 0L) + hits
                    }
                    line == "end_of_record" -> {
                        name?.let { files += FileCoverage(it, wholePath(it, base), lines) }
                        name = null
                    }
                }
            }
            return CoverageData(base, files.sortedBy { it.shown })
        }

        private fun wholePath(shown: String, base: String): String {
            val plain = shown.replace('\\', '/')
            val whole = plain.startsWith("/") || (plain.length >= 2 && plain[1] == ':')
            // (a file beside the project is named `../common/radio.sharp`: the `..` is taken out)
            return if (whole || base.isEmpty()) plain else withoutDots("$base/$plain")
        }

        /** `a/b/../c` as `a/c`. */
        private fun withoutDots(path: String): String {
            val kept = ArrayList<String>()
            for (part in path.split('/')) {
                if (part == ".." && kept.size > 1 && kept.last() != "..") kept.removeAt(kept.size - 1) else if (part != ".") kept += part
            }
            return kept.joinToString("/")
        }

        /** `81.3%`, `100%`: cut, not rounded up - 99.96% is not "100%" (as sdb prints it). */
        fun percentText(percent: Double): String {
            val cut = floor(percent * 10.0) / 10.0
            return if (cut == floor(cut)) "${cut.toInt()}%" else "$cut%"
        }
    }
}
