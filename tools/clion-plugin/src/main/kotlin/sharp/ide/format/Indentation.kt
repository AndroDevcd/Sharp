/*
 * Indentation - how far each line stands in, worked out from the brackets.
 *
 * WHAT THIS IS FOR
 *   The formatter throws the indentation of the source away and sets it again from what is open
 *   at the start of each line. The unit is one LEVEL (SharpFormatter.INDENT spaces).
 *
 *     - What stands inside `{ ( [` is one level deeper than the line the bracket was opened on.
 *       Brackets opened on the same line give one level together, not one each:
 *
 *           run(names, { name ->         both `(` and `{` are open here ...
 *               print(name);             ... and the content is ONE level in
 *           });                          a line that starts with a closer stands where its opener's line stands
 *
 *     - A line that goes on with a call chain (`.padding(8)`) is one level deeper than the statement:
 *
 *           return text(words)
 *               .size(12)
 *               .bold();
 *
 *     - So is a line that goes on with an operator (`+ rest`, or after a line that ends in `+`, `=`,
 *       `:=`, `&&` ...), a constructor's `-> base(...)`, and the one statement after `if(...)`,
 *       `while(...)`, `for(...)`, `foreach(...)` or `else` written without braces.
 *
 *     - Inside `(` or `[` written with its first item on the same line (`f(a,` / `b)`), the lines
 *       that follow all stand one level in, and nothing is added for a chain or an operator.
 *
 *     - A comment on a line of its own stands like the code line after it (inside the block when
 *       that line is the closing bracket).
 *
 *   `lines` answers the lines as they stand NOW in a FormatText (its gaps say where a line starts),
 *   each with its level.
 */
package sharp.ide.format

import sharp.ide.lexer.SharpTokenKinds

/** The atoms [first, last] stand on one line, `level` levels in. */
internal class Line(val first: Int, val last: Int, val level: Int)

internal object Indentation {
    /** An operator a line may START with when it goes on from the line before. */
    private val goesOnWith = setOf(
        "+", "-", "*", "/", "%", "&&", "||", "==", "!=", "<=", ">=", "<", ">", "?:", "?", ":", "=", ":=",
        "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "&", "|", "^", "<<", ">>", "->",
    )
    /** An operator at the END of a line that says the next line belongs to it. */
    private val leftOpen = setOf(
        "+", "-", "*", "/", "%", "&&", "||", "==", "!=", "<=", ">=", "<", "?:", "=", ":=",
        "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "&", "|", "^", "<<",
    )
    private val bracelessWords = listOf("if", "while", "for", "foreach")

    /** An open bracket: `owner` is the level of the line its statement stands on; its content is one deeper. */
    private class Open(val owner: Int, val line: Int, val isBlock: Boolean, val wrapped: Boolean)

    fun lines(text: FormatText): List<Line> {
        val atoms = text.atoms
        val result = ArrayList<Line>()
        val open = ArrayList<Open>()
        var first = 0
        while (first < text.size) {
            var last = first
            while (last + 1 < text.size && text.newlines[last + 1] == 0) last++

            val codeHere = (first..last).firstOrNull { !atoms[it].isComment }
            val lead = codeHere ?: text.nextCode(last).takeIf { it < text.size }
            val top = open.lastOrNull()
            val base = if (top == null) 0 else top.owner + 1
            val level = when {
                lead == null -> base
                atoms[lead].isCloser -> if (codeHere == null || top == null) base else top.owner
                else -> base + extraFor(text, lead, top)
            }
            // what a `{` on this line counts from: the line itself, or the line of a bracket this line closes
            var owner = level
            if (codeHere != null && atoms[codeHere].isOp("->")) owner = base
            for (i in first..last) {
                val a = atoms[i]
                if (a.isOpener) {
                    val next = text.nextCode(i)
                    val wrapped = next >= text.size || (i + 1..next).any { text.newlines[it] > 0 }
                    open.add(Open(owner, result.size, a.type == SharpTokenKinds.LBRACE, wrapped))
                } else if (a.isCloser && open.isNotEmpty()) {
                    val closed = open.removeAt(open.size - 1)
                    if (closed.line != result.size && closed.owner < owner) owner = closed.owner
                }
            }
            result.add(Line(first, last, level))
            first = last + 1
        }
        return result
    }

    /** One more level for a line that goes on from the line before it; 0 for a line that starts something. */
    private fun extraFor(text: FormatText, lead: Int, top: Open?): Int {
        val atoms = text.atoms
        val before = text.previousCode(lead)
        if (before < 0) return 0
        if (top != null && !top.isBlock && !top.wrapped) return 0
        val a = atoms[lead]
        val b = atoms[before]
        if (a.isDot) return 1
        if (a.type == SharpTokenKinds.LBRACE) return 0
        val afterValue = !(b.isComma || b.isSemicolon || b.isOpener || b.type == SharpTokenKinds.RBRACE || b.isOperator)
        if (afterValue && ((a.isOperator && a.text in goesOnWith) || a.isWord("as") || a.isWord("is"))) return 1
        if (b.isOperator && b.text in leftOpen) return 1
        if (b.isWord("else")) return 1
        if (b.type == SharpTokenKinds.RPAREN && text.match[before] >= 0) {
            val word = text.previousCode(text.match[before])
            if (word >= 0 && bracelessWords.any { atoms[word].isWord(it) }) return 1
        }
        return 0
    }
}
