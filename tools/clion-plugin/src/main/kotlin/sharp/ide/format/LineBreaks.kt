/*
 * LineBreaks - where the formatter starts a new line.
 *
 * WHAT THIS IS FOR
 *   The look asked for is the one Kotlin's Compose code has: a long call written down the page,
 *   one argument and one call of a chain on a line.
 *
 *       return row(modifier().fill_width().height(H).padding(8)) {      return row(
 *           vbutton("UP", { -> buttons.up(); });                            modifier()
 *       }.gap(8).align(ALIGN_CENTER);                                           .fill_width()
 *                                                                               .height(H)
 *                                                                               .padding(8)
 *                                                                       ) {
 *                                                                           vbutton("UP", { -> buttons.up(); });
 *                                                                       }
 *                                                                           .gap(8)
 *                                                                           .align(ALIGN_CENTER);
 *
 *   THE RULES (each only ever ADDS line ends; lines a person broke are never joined)
 *     imports     `import ( a, b )` is written one module on a line (a list holding a comment is kept).
 *     statements  a `{ ... }` written on one line that holds two or more statements is opened up:
 *                 every statement on its own line, the `}` on its own line.
 *     modifier    a `modifier()` chain of two or more calls goes one call on a line.
 *     arguments   a call with an argument that runs over several lines gets every argument on its own
 *                 line, and its `)` on its own line.
 *     chains      two or more calls hanging on a call whose arguments run over lines, or on the `}` of
 *                 a block that does, go one call on a line.
 *     braces      a block with a line end anywhere inside starts its content on a new line and has
 *                 its `}` on its own line.
 *     long lines  a line longer than the limit is broken at its outermost place: a chain, else a
 *                 one-line block, else the arguments of its longest call. A line with no such place
 *                 is left as it is. (SharpFormatter asks for this, because it needs the indentation.)
 *
 *   A chain is found from the tokens: a name, then `.name`, `.name(...)`, `.name { ... }` links. A link
 *   with brackets is a CALL; only calls go on lines of their own. The first call after a plain name
 *   stays with it (`gui.current_theme()`, `words.trim()`), fields stay with what is before them.
 */
package sharp.ide.format

import sharp.ide.lexer.SharpTokenKinds

/** One `.name ...` of a chain: where its dot is, and its brackets (-1 when it has none). */
internal class Link(val dot: Int, val paren: Int, val block: Int) {
    val isCall: Boolean get() = paren >= 0 || block >= 0
}

internal class Chain(val head: Int, val headParen: Int, val headBlock: Int, val links: List<Link>) {
    val headIsCall: Boolean get() = headParen >= 0 || headBlock >= 0
    /** The links that may start a line: every call, but not the first one after a plain name. */
    val breakable: List<Link> = links.filter { it.isCall }.let { calls -> if (headIsCall) calls else calls.drop(1) }
}

internal class LineBreaks(private val text: FormatText) {
    private val atoms = text.atoms
    private val chains: List<Chain> = findChains()
    private val chainOfDot = HashMap<Int, Chain>().also { map -> chains.forEach { c -> c.links.forEach { map[it.dot] = c } } }

    /** The blocks that stood on one line in the source and hold several statements. */
    private val crowdedBlocks: List<Int> = (0 until text.size).filter { i ->
        atoms[i].type == SharpTokenKinds.LBRACE && text.match[i] > i && !text.spansLines(i) && statementStarts(i).size >= 2
    }

    // ---------------------------------------------------------------- the rules that do not need the line length

    /** Applies every rule but "long lines", until nothing changes any more. */
    fun applyStructureRules() {
        importLists()
        annotationPlaces()
        for (block in crowdedBlocks) openBlock(block)
        var changed: Boolean
        var rounds = 0
        do {
            changed = false
            for (chain in chains) {
                if (modifierChain(chain)) changed = true
                if (hangingChain(chain)) changed = true
            }
            for (i in 0 until text.size) {
                if (atoms[i].type == SharpTokenKinds.LPAREN && isCallParen(i)) {
                    if (tallArgument(i) && breakArguments(i)) changed = true
                    if (wrapArguments(i)) changed = true
                }
                if (atoms[i].type == SharpTokenKinds.LBRACE && text.match[i] > i && text.spansLines(i) && bracesOnOwnLines(i)) changed = true
            }
        } while (changed && ++rounds < 100)
    }

    /** `import ( a, b )`: one module on a line, nothing else between the brackets. */
    private fun importLists(): Boolean {
        var changed = false
        for (i in 0 until text.size - 1) {
            if (!atoms[i].isWord("import") || atoms[i + 1].type != SharpTokenKinds.LPAREN) continue
            val open = i + 1
            val close = text.match[open]
            if (close <= open + 1) continue
            if ((open + 1 until close).any { j -> atoms[j].isComment || !(atoms[j].isName || atoms[j].isKeyword || atoms[j].isDot || atoms[j].isComma) }) continue
            setGap(open, 0, " ")
            for (j in open + 1..close) {
                val startsLine = j == open + 1 || j == close || atoms[j - 1].isComma
                if (startsLine) { if (text.newlines[j] != 1) { text.newlines[j] = 1; text.space[j] = ""; changed = true } }
                else if (setGap(j, 0, "")) changed = true
            }
        }
        return changed
    }

    /**
     * `annotation name(n: string) on field, class, param`: with several places, `on` starts a line and
     * every place after the first has a line of its own; with one, `on` stays on the declaration's line
     * (Indentation.annotationPlaces says which atom is what, and where the lines stand).
     */
    private fun annotationPlaces(): Boolean {
        var changed = false
        val roles = Indentation.annotationPlaces(text)
        for (i in 0 until text.size) {
            when (roles[i]) {
                Indentation.ON_OF_SEVERAL -> {
                    if (text.newlines[i] != 1) { text.newlines[i] = 1; text.space[i] = ""; changed = true }
                    if (setGap(text.nextCode(i), 0, " ")) changed = true
                }
                Indentation.LATER_PLACE -> if (text.newlines[i] != 1) { text.newlines[i] = 1; text.space[i] = ""; changed = true }
                Indentation.ON_OF_ONE -> {
                    if (setGap(i, 0, " ")) changed = true
                    if (setGap(text.nextCode(i), 0, " ")) changed = true
                }
            }
        }
        return changed
    }

    private fun setGap(i: Int, newlines: Int, space: String): Boolean {
        if (text.newlines[i] == newlines && text.space[i] == space) return false
        text.newlines[i] = newlines
        text.space[i] = space
        return true
    }

    /** `modifier().a().b()`: two calls or more, one on a line. */
    private fun modifierChain(chain: Chain): Boolean {
        if (atoms[chain.head].text != "modifier" || chain.headParen < 0 || chain.breakable.size < 2) return false
        return breakLinks(chain.breakable)
    }

    /** Calls hanging on something that runs over several lines: `) .size(12).bold()`, `} .gap(8).align(X)`. */
    private fun hangingChain(chain: Chain): Boolean {
        var tall = if (isTall(chain.headParen, chain.headBlock)) -1 else Int.MAX_VALUE
        if (tall != -1) tall = chain.links.indexOfFirst { isTall(it.paren, it.block) }.let { if (it < 0) Int.MAX_VALUE else it }
        if (tall == Int.MAX_VALUE) return false
        val hanging = chain.breakable.filter { chain.links.indexOf(it) > tall }
        return hanging.size >= 2 && breakLinks(hanging)
    }

    private fun breakLinks(links: List<Link>): Boolean {
        var changed = false
        for (link in links) if (text.breakBefore(link.dot)) changed = true
        return changed
    }

    /** The arguments of this call run over lines (a block among them may: `run({ ->` ... `})` hugs its lines). */
    private fun isTall(paren: Int, block: Int): Boolean {
        if (paren >= 0 && (paren + 1..text.match[paren]).any { text.newlines[it] > 0 && text.gapInside(it) == paren }) return true
        return block >= 0 && text.spansLines(block)
    }

    /** `name(` or `name<t>(`: a call or a declaration, not `if(`, not a function type. */
    private fun isCallParen(open: Int): Boolean {
        if (text.match[open] < 0) return false
        val before = text.previousCode(open)
        if (before < 0) return false
        return atoms[before].isName || text.isGenericClose(before)
    }

    /** Some argument of the call itself runs over lines: there is a line end that is not between two arguments. */
    private fun tallArgument(open: Int): Boolean {
        val close = text.match[open]
        for (j in open + 2 until close) {
            if (text.newlines[j] == 0 || text.gapInside(j) != open) continue
            val before = text.previousCode(j)
            if (before == open || isArgumentComma(before, open)) continue
            return true
        }
        return false
    }

    private fun isArgumentComma(i: Int, open: Int): Boolean =
        i >= 0 && atoms[i].isComma && text.inside[i] == open && !text.isGenericComma(i)

    /**
     * Arguments written over several lines stand between the brackets, not beside them: the first one starts
     * a line and the `)` has its own. The rows stay as the person wrote them (`x1, y1,` / `x2, y2`).
     */
    private fun wrapArguments(open: Int): Boolean {
        val close = text.match[open]
        if ((open + 1..close).none { text.newlines[it] > 0 && text.gapInside(it) == open }) return false
        var changed = text.breakBefore(open + 1)
        if (text.breakBefore(close)) changed = true
        return changed
    }

    /** Every argument on a line of its own, and the closing bracket too. */
    private fun breakArguments(open: Int): Boolean {
        val close = text.match[open]
        if (text.nextCode(open) >= close) return false
        var changed = text.breakBefore(open + 1)
        for (j in open + 1 until close) if (isArgumentComma(j, open) && j + 1 < close && text.breakBefore(j + 1)) changed = true
        if (text.breakBefore(close)) changed = true
        return changed
    }

    // ---------------------------------------------------------------- blocks

    /** The `->` that ends the parameters of a lambda (`{ a, b -> ...`), or the `{` itself when there are none. */
    private fun headerEnd(open: Int): Int {
        var j = text.nextCode(open)
        var steps = 0
        while (j < text.match[open] && steps++ < 24) {
            val a = atoms[j]
            if (a.isOp("->")) return resultTypeEnd(j, text.match[open])
            val partOfParameters = a.isName || a.type == SharpTokenKinds.KEYWORD_TYPE || a.isComma || a.isDot ||
                a.isOp(":") || a.isOp("?") || a.isOp("<") || a.isOp(">") || a.isOp(">>") || a.isOp("#") ||
                a.type == SharpTokenKinds.LBRACKET || a.type == SharpTokenKinds.RBRACKET
            if (!partOfParameters) return open
            j = text.nextCode(j)
        }
        return open
    }

    /**
     * `{ a: int -> (decimal)` names the lambda's result behind the arrow: the `)` of that type ends the header.
     * A bracketed VALUE there (`{ -> (a + b) * 2 }`) is told apart by what is in it and what follows it.
     */
    private fun resultTypeEnd(arrow: Int, close: Int): Int {
        val open = text.nextCode(arrow)
        if (open >= close || atoms[open].type != SharpTokenKinds.LPAREN || text.match[open] < 0) return arrow
        val end = text.match[open]
        for (j in open + 1 until end) {
            val a = atoms[j]
            val partOfType = a.isName || a.type == SharpTokenKinds.KEYWORD_TYPE || a.isComma || a.isDot || a.isOpener || a.isCloser ||
                a.isOp("?") || a.isOp("<") || a.isOp(">") || a.isOp(">>") || a.isOp("#")
            if (!partOfType) return arrow
        }
        val after = text.nextCode(end)
        if (after >= close) return arrow
        val b = atoms[after]
        return if (b.isOperator || b.isDot || b.isSemicolon || b.isComma || b.isCloser || b.type == SharpTokenKinds.LPAREN) arrow else end
    }

    /** Where each statement written directly in the block starts. */
    private fun statementStarts(open: Int): List<Int> {
        val close = text.match[open]
        val starts = ArrayList<Int>()
        var j = text.nextCode(headerEnd(open))
        if (j >= close) return starts
        starts.add(j)
        while (j < close) {
            val a = atoms[j]
            var endsStatement = a.isSemicolon
            if (a.isOpener && text.match[j] > j) {
                j = text.match[j]
                // a block ends its statement, unless the statement goes on behind it: `} else {`, `}.gap(8)`, `});`
                endsStatement = atoms[j].type == SharpTokenKinds.RBRACE
            }
            val next = text.nextCode(j)
            if (endsStatement && next < close && startsStatement(atoms[next], afterBlock = !a.isSemicolon)) starts.add(next)
            j = next
        }
        return starts
    }

    private fun startsStatement(a: Atom, afterBlock: Boolean): Boolean {
        if (a.isSemicolon) return false
        if (!afterBlock) return true
        if (a.isComma || a.isDot || a.isOperator || a.isCloser) return false
        return !(a.isWord("else") || a.isWord("catch") || a.isWord("finally") || a.isWord("while"))
    }

    /** The content of the block starts a line, every statement starts a line, the `}` starts a line. */
    private fun openBlock(open: Int): Boolean {
        val close = text.match[open]
        val header = headerEnd(open)
        if (text.nextCode(header) >= close) return false
        var changed = text.breakBefore(header + 1)
        for (start in statementStarts(open)) if (text.breakBefore(start)) changed = true
        if (text.breakBefore(close)) changed = true
        return changed
    }

    /** A block that runs over lines: its content starts on a new line and its `}` stands on its own. */
    private fun bracesOnOwnLines(open: Int): Boolean {
        val close = text.match[open]
        val header = headerEnd(open)
        if (text.nextCode(header) >= close) return false
        var changed = text.breakBefore(header + 1)
        if (text.breakBefore(close)) changed = true
        return changed
    }

    // ---------------------------------------------------------------- a line that is too long

    /**
     * Breaks the line of atoms [first, last] at its outermost place. Answers whether a place was found.
     */
    fun breakLongLine(first: Int, last: Int): Boolean {
        val code = (first..last).filter { !atoms[it].isComment }
        if (code.isEmpty()) return false
        val outer = code.minOf { text.depth[it] }
        val here = code.filter { text.depth[it] == outer }

        // several statements on the line: one on a line comes first
        var split = false
        for (i in here) {
            if (atoms[i].isSemicolon && text.nextCode(i) <= last && !atoms[text.nextCode(i)].isSemicolon && text.breakBefore(i + 1)) split = true
        }
        if (split) return true
        // every one-line block of the line, so `if(a) { x; } else { y; }` opens both alike
        var opened = false
        for (i in here) {
            if (atoms[i].type == SharpTokenKinds.LBRACE && text.match[i] in (i + 1)..last && openBlock(i)) opened = true
        }
        if (opened) return true
        // `"a" + f(x) + "b"`: a call that is one piece of a sum is not pulled apart; such a line is left
        if (here.any { atoms[it].isOperator && atoms[it].text in joiningOperators && text.genericEnd[it] < 0 && !text.isGenericClose(it) }) return false
        for (i in here) {
            if (i == first || !atoms[i].isDot || text.newlines[i] > 0) continue
            val chain = chainOfDot[i] ?: continue
            if (chain.breakable.size >= 2 && chain.breakable.any { it.dot == i } && breakLinks(chain.breakable)) return true
        }
        val calls = here.filter { i ->
            // (one word or one string between the brackets has nowhere to go: `test_run.one("a long name") {` stays; a test
            //  declaration, `test "a long name" {`, has no brackets at all - and no `;` after its `}`)
            text.match[i] in (i + 1)..last && text.nextCode(text.nextCode(i)) < text.match[i] &&
                ((atoms[i].type == SharpTokenKinds.LPAREN && isCallParen(i)) || isListBracket(i))
        }
        for (i in calls.sortedByDescending { widthOf(it, text.match[it]) }) if (breakArguments(i)) return true
        return false
    }

    private val joiningOperators = setOf("+", "-", "*", "/", "%", "&&", "||", "==", "!=", "<", ">", "<=", ">=", "?:", "?")

    /** `[a, b, c]` written as a value, not the `[i]` behind something. */
    private fun isListBracket(i: Int): Boolean {
        if (atoms[i].type != SharpTokenKinds.LBRACKET) return false
        val before = text.previousCode(i)
        return before < 0 || !(atoms[before].isName || atoms[before].isCloser || atoms[before].isKeyword)
    }

    private fun widthOf(from: Int, to: Int): Int = (from..to).sumOf { atoms[it].text.length + text.space[it].length }

    // ---------------------------------------------------------------- finding the chains

    private fun findChains(): List<Chain> {
        val found = ArrayList<Chain>()
        if (!text.balanced) return found
        for (i in 0 until text.size) {
            if (!startsChain(i)) continue
            var at = text.nextCode(i)
            val headBrackets = brackets(at)
            at = headBrackets.third
            val links = ArrayList<Link>()
            while (at < text.size && atoms[at].isDot) {
                val name = text.nextCode(at)
                if (name >= text.size || !(atoms[name].isName || atoms[name].isKeyword)) break
                val b = brackets(text.nextCode(name))
                links.add(Link(at, b.first, b.second))
                at = b.third
            }
            if (links.isNotEmpty()) found.add(Chain(i, headBrackets.first, headBrackets.second, links))
        }
        return found
    }

    /** A name, a value word (`self`), a number or a string that nothing stands in front of with a dot. */
    private fun startsChain(i: Int): Boolean {
        val a = atoms[i]
        if (a.isComment || a.isOpener || a.isCloser || a.isDot || a.isComma || a.isSemicolon || a.isOperator) return false
        if (a.isKeyword && a.type != SharpTokenKinds.KEYWORD_VALUE && a.type != SharpTokenKinds.KEYWORD_TYPE) return false
        val before = text.previousCode(i)
        return before < 0 || !atoms[before].isDot
    }

    /**
     * What stands behind a name, from atom `from` on: type arguments, `[i]`, the `( )` of a call, a trailing
     * `{ }`. Answers the `(`, the `{` (-1 when not there) and the atom behind all of it.
     */
    private fun brackets(from: Int): Triple<Int, Int, Int> {
        var at = from
        var paren = -1
        var block = -1
        if (at < text.size && text.genericEnd[at] >= 0) at = text.nextCode(text.genericEnd[at])
        while (at < text.size && atoms[at].type == SharpTokenKinds.LBRACKET && text.match[at] > at) at = text.nextCode(text.match[at])
        if (at < text.size && atoms[at].type == SharpTokenKinds.LPAREN && text.match[at] > at) {
            paren = at
            at = text.nextCode(text.match[at])
        }
        while (at < text.size && atoms[at].type == SharpTokenKinds.LBRACKET && text.match[at] > at) at = text.nextCode(text.match[at])
        if (at < text.size && atoms[at].type == SharpTokenKinds.LBRACE && text.match[at] > at) {
            block = at
            at = text.nextCode(text.match[at])
        }
        return Triple(paren, block, at)
    }
}
