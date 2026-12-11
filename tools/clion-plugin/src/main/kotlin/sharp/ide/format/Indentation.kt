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

/** The atoms [first, last] stand on one line, `level` levels in - and `pad` spaces more (a list lined up under its first item). */
internal class Line(val first: Int, val last: Int, val level: Int, val pad: Int = 0)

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

    /** What an atom is in the `on` list of an annotation declaration (annotationPlaces). */
    const val ON_OF_SEVERAL = 1         // the `on` in front of two places or more: it starts a line of its own
    const val LATER_PLACE = 2           // a place after the first: on a line of its own, under the first
    const val ON_OF_ONE = 3             // the `on` in front of one place: it stays on the declaration's line

    /**
     * `annotation name(n: string) on field, class, param`: what each atom of the `on` list is (0 for
     * every other atom). The list is laid out
     *
     *      annotation name(n: string)
     *          on field,
     *             class,
     *             param
     *
     * when it names several places - one on a line, so that a place more is a line more - and stays
     * on the declaration's line when it names one. Found by the declaration's shape (the word
     * `annotation`, a name, its values in brackets, `on`), not by how `on` was coloured: on a line of
     * its own it reads as a plain name to the lexer's one-line rule.
     */
    fun annotationPlaces(text: FormatText): IntArray {
        val atoms = text.atoms
        val roles = IntArray(text.size)
        for (i in 0 until text.size) {
            if (atoms[i].type != SharpTokenKinds.CONTEXT_KEYWORD || atoms[i].text != "annotation") continue
            var j = text.nextCode(i)
            if (j >= text.size || !atoms[j].isName) continue
            j = text.nextCode(j)
            if (j < text.size && atoms[j].type == SharpTokenKinds.LPAREN && text.match[j] > j) j = text.nextCode(text.match[j])
            if (j >= text.size || atoms[j].text != "on") continue
            val on = j
            val places = ArrayList<Int>()
            var k = text.nextCode(on)
            while (k < text.size && (atoms[k].isName || atoms[k].isKeyword)) {
                places.add(k)
                val comma = text.nextCode(k)
                if (comma >= text.size || !atoms[comma].isComma) break
                k = text.nextCode(comma)
            }
            if (places.size >= 2) {
                roles[on] = ON_OF_SEVERAL
                for (place in places.drop(1)) roles[place] = LATER_PLACE
            } else if (places.size == 1) {
                roles[on] = ON_OF_ONE
            }
        }
        return roles
    }

    fun lines(text: FormatText): List<Line> {
        val atoms = text.atoms
        val places = annotationPlaces(text)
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
            // (the places of an annotation: `on` one level in, the places after the first under the first)
            val place = if (lead == null) 0 else places[lead]
            val level = when {
                lead == null -> base
                place == ON_OF_SEVERAL || place == LATER_PLACE -> base + 1
                atoms[lead].isCloser -> if (codeHere == null || top == null) base else top.owner
                else -> base + extraFor(text, lead, top)
            }
            val pad = if (place == LATER_PLACE) "on ".length else 0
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
            result.add(Line(first, last, level, pad))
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
