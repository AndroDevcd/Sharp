/*
 * SharpLineIndent - how far a line should stand in, asked while typing (the Enter key).
 *
 * WHAT THIS IS FOR
 *   After Enter the caret stands on a new line, and the editor asks where that line starts
 *   (SharpLineIndentProvider). The answer is the formatter's own rule (Indentation.kt) for the
 *   text up to that line, so what Enter gives is what Reformat Code would leave:
 *
 *       def area() : decimal {|         Enter ->   one level in
 *       return row(|                    Enter ->   one level in
 *           .padding(8)|                Enter ->   the same as this chain line (the chain goes on)
 *       total := first +|               Enter ->   one level in (the statement goes on)
 *       x := 1;|                        Enter ->   where the statement stood
 *
 *   When the rest of the line already holds text (Enter in front of a `}`), that text decides,
 *   as it would in the formatter.
 *
 *   Inside a comment of several lines there is no answer (null): the editor's own handling of
 *   comments is left alone.
 */
package sharp.ide.format

object SharpLineIndent {
    /** Something that starts a statement, standing in for a line that is still empty. */
    private const val EMPTY_LINE = "x"

    /** The white space the line of `offset` should start with; null when this has no opinion. */
    fun at(text: CharSequence, offset: Int): String? {
        if (offset < 0 || offset > text.length) return null
        var lineStart = offset
        while (lineStart > 0 && text[lineStart - 1] != '\n') lineStart--
        var lineEnd = offset
        while (lineEnd < text.length && text[lineEnd] != '\n') lineEnd++
        val before = text.subSequence(0, lineStart).toString().replace("\r\n", "\n")
        val rest = text.subSequence(lineStart, lineEnd).toString().trim()

        val above = FormatText(before)
        val lastAbove = above.atoms.lastOrNull()
        if (lastAbove != null && lastAbove.isComment && lastAbove.isMultiline && !lastAbove.text.endsWith("*/")) return null
        if (lastAbove != null && lastAbove.isComment && lastAbove.text.startsWith("/*") && !lastAbove.text.endsWith("*/")) return null

        val probe = FormatText(before + rest.ifEmpty { EMPTY_LINE })
        if (probe.size <= above.size) return null
        val lines = Indentation.lines(probe)
        val line = lines.firstOrNull { above.size in it.first..it.last } ?: return null
        var level = line.level

        // an empty line under a chain line that is not finished: the chain goes on
        if (rest.isEmpty() && above.size > 0) {
            val previous = lines.first { above.size - 1 in it.first..it.last }
            val lead = (previous.first..previous.last).firstOrNull { !probe.atoms[it].isComment }
            val end = probe.atoms[above.size - 1]
            val finished = end.isSemicolon || end.isComma || end.isOpener || end.isCloser && end.text == "}" || end.isComment
            if (lead != null && probe.atoms[lead].isDot && !finished) level = previous.level
        }
        return " ".repeat(level * SharpFormatter.INDENT)
    }
}
