/*
 * SharpFormatter - Reformat Code for a Sharp file, as a function from text to text.
 *
 * WHAT THIS IS FOR
 *   `format(text)` answers the same program laid out the one way this plugin writes Sharp. It is a
 *   pure function over the plugin's own lexer, so the whole style is tested on strings, and it is
 *   what Ctrl+Alt+L runs (SharpFormattingService).
 *
 *   IT NEVER CHANGES WHAT A TOKEN MEANS. Only the white space between tokens: where a line starts,
 *   and how far it stands in - and the white space in front of the lines of a TEXT BLOCK (a string
 *   between backticks), which the compiler takes off anyway: the block's lines stand one level in
 *   from the line the block opens on, and its closing backtick under the start of that line
 *
 *       code.add(`
 *           mutate $name {
 *               ...
 *           }
 *       `);
 *
 *   whatever the block's text is (blockAt). Strings and comments are written out as they were read (a comment of several
 *   lines moves as one piece when its first line moves). So a formatted file compiles to the same
 *   program, and formatting twice gives the same text as formatting once.
 *
 *   THE STYLE
 *     - 4 spaces for each level (Indentation.kt says what a level is); no tabs in front of a line.
 *     - The spaces INSIDE a line stay as written - columns lined up by hand stay lined up.
 *     - No white space at the end of a line, at most two empty lines in a row, one line end at the
 *       end of the file. The line ends stay what the file has (`\r\n` or `\n`).
 *     - The places of an annotation that names several: `on` on a line of its own, one place on a line,
 *       the later ones under the first (Indentation.annotationPlaces).
 *     - Where lines break: LineBreaks.kt (import lists, statements of a one-line block, modifier
 *       chains, arguments, hanging chains, lines longer than MAX_LINE).
 *
 *   A file whose brackets do not pair up (it is being typed) only gets its indentation set: no line
 *   is broken on a guess.
 */
package sharp.ide.format

import sharp.ide.completion.ImportList
import sharp.ide.lexer.SharpTokenKinds

object SharpFormatter {
    /** The spaces of one level: the same step an import list is written with. */
    val INDENT: Int = ImportList.INDENT.length

    /** A line of code longer than this is broken where it can be. */
    const val MAX_LINE = 110

    private const val MAX_EMPTY_LINES = 2

    fun format(source: String): String {
        val windowsLines = source.contains("\r\n")
        val text = FormatText(if (windowsLines) source.replace("\r\n", "\n") else source)
        if (text.size == 0) return ""
        if (text.balanced) breakLines(text)
        val written = write(text, Indentation.lines(text))
        return if (windowsLines) written.replace("\n", "\r\n") else written
    }

    private fun breakLines(text: FormatText) {
        val breaks = LineBreaks(text)
        breaks.applyStructureRules()
        // the length of a line depends on its indentation, which depends on the breaks made so far
        var rounds = 0
        while (rounds++ <= text.size) {                       // (every round adds a line end, so it ends by itself)
            var changed = false
            for (line in Indentation.lines(text)) {
                if (codeWidth(text, line) > MAX_LINE && breaks.breakLongLine(line.first, line.last)) changed = true
            }
            if (!changed) break
            breaks.applyStructureRules()
        }
    }

    /** The width of the line up to its last piece of code (a comment behind it does not make a line long). */
    private fun codeWidth(text: FormatText, line: Line): Int {
        val lastCode = (line.last downTo line.first).firstOrNull { !text.atoms[it].isComment } ?: return 0
        var width = line.level * INDENT + line.pad
        for (i in line.first..lastCode) {
            if (text.atoms[i].isMultiline) return 0
            width += text.atoms[i].text.length + if (i > line.first) text.space[i].length else 0
        }
        return width
    }

    private fun write(text: FormatText, lines: List<Line>): String {
        val out = StringBuilder()
        // a remark behind code that goes on in the lines below it (`x := 1;   // why` / `          // and more`):
        // where the remark stood in the source, and where it stands now
        var remarkWritten = -1
        var remarkNow = -1
        for (line in lines) {
            if (line.first > 0) repeat(minOf(text.newlines[line.first], MAX_EMPTY_LINES + 1)) { out.append('\n') }
            val lineStart = out.length
            val goesOnRemark = line.first == line.last && text.atoms[line.first].type == SharpTokenKinds.LINE_COMMENT &&
                remarkWritten >= 0 && text.newlines[line.first] == 1 && text.writtenColumn[line.first] == remarkWritten
            val indent = if (goesOnRemark) remarkNow else line.level * INDENT + line.pad
            repeat(indent) { out.append(' ') }
            val lastAtom = text.atoms[line.last]
            if (lastAtom.type == SharpTokenKinds.LINE_COMMENT && (line.last > line.first || goesOnRemark)) {
                remarkWritten = text.writtenColumn[line.last]
            } else {
                remarkWritten = -1
            }
            for (i in line.first..line.last) {
                if (i > line.first) out.append(text.space[i])
                if (i == line.last && remarkWritten >= 0) remarkNow = out.length - lineStart
                val atom = text.atoms[i]
                out.append(
                    when {
                        atom.type == SharpTokenKinds.LINE_COMMENT -> atom.text.trimEnd()
                        atom.isComment && atom.isMultiline && i == line.first && text.writtenIndent[i] >= 0 ->
                            moved(atom.text, indent - text.writtenIndent[i])
                        atom.isMultiline && atom.text.startsWith("`") -> blockAt(atom.text, indent)
                        else -> atom.text
                    },
                )
            }
        }
        // (a text block that is not closed yet runs to the end of the file and has its line end already)
        if (out.isEmpty() || out[out.length - 1] != '\n') out.append('\n')
        return out.toString()
    }

    /**
     * A text block that opens on a line standing `indent` spaces in: its lines one level further in,
     * its closing backtick at `indent`. Only for a block written the usual way - nothing after the
     * opening backtick on its line, the closing one alone at the start of its line - and only spaces
     * in front of its lines; any other block is written out as it is. The lines keep their places
     * AMONG EACH OTHER, so the text the block stands for is the same (the compiler takes off what
     * the lines share, and drops the two lines of the backticks).
     */
    private fun blockAt(block: String, indent: Int): String {
        val lines = block.split("\n")
        if (lines.size < 3 || lines.first().trim() != "`" || lines.last().trim() != "`") return block
        val content = lines.subList(1, lines.size - 1)
        val written = content.filter { it.isNotBlank() }
        if (written.isEmpty() || written.any { it.trimStart(' ').startsWith("\t") }) return block
        val shared = written.minOf { it.length - it.trimStart(' ').length }
        val by = indent + INDENT - shared
        val out = StringBuilder(lines.first().trimEnd())
        for (line in content) {
            out.append('\n')
            when {
                line.isBlank() -> out.append(line)
                by >= 0 -> out.append(" ".repeat(by)).append(line)
                else -> out.append(line.substring(-by))
            }
        }
        out.append('\n').append(" ".repeat(indent)).append('`')
        return out.toString()
    }

    /** A comment of several lines whose first line moved `by` columns: the lines after it move the same way. */
    private fun moved(comment: String, by: Int): String {
        val lines = comment.split('\n')
        val out = StringBuilder(lines[0])
        for (line in lines.drop(1)) {
            out.append('\n')
            val content = line.trimStart(' ', '\t')
            if (content.isEmpty()) continue
            val width = FormatText.widthOf(line.substring(0, line.length - content.length))
            repeat(maxOf(0, width + by)) { out.append(' ') }
            out.append(content)
        }
        return out.toString()
    }
}
