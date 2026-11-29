/*
 * FormatText - a file as the formatter sees it: the pieces that never change, and the gaps between them.
 *
 * WHAT THIS IS FOR
 *   The formatter (SharpFormatter) may change ONE thing: the white space between tokens. So the text
 *   is cut into ATOMS - a code token, a whole string (with everything inside its `${ }`), a comment -
 *   and into the GAP in front of each atom:
 *
 *       return row(modifier().fill()) {        atoms:  return  row  (  modifier  (  )  .  fill ...
 *                                              gaps:   how many line ends stand before the atom
 *                                                      (0: the same line, then the spaces as written)
 *
 *   The rules of the formatter only ever turn "the same line" into "a new line" (`breakBefore`); the
 *   atoms are written out again exactly as they were read. Indentation is not kept here at all: it is
 *   worked out from the brackets when the text is written (Indentation.kt).
 *
 *   The Sharp PSI is flat (the compiler is the parser, doc/ide.md 6.1), so the structure the rules
 *   need is found from the tokens, once, and never changes because the tokens never change:
 *
 *       match      the partner of every `{ ( [` and `} ) ]`
 *       inside     the bracket an atom stands in
 *       generics   `list<string, int>`: its commas are not commas between arguments
 */
package sharp.ide.format

import com.intellij.psi.tree.IElementType
import sharp.ide.lexer.SharpLexer
import sharp.ide.lexer.SharpTokenKinds

/** One piece of text the formatter never looks into. */
internal class Atom(val type: IElementType, val text: String) {
    val isComment: Boolean = SharpTokenKinds.COMMENTS.contains(type)
    val isOpener: Boolean = type == SharpTokenKinds.LBRACE || type == SharpTokenKinds.LPAREN || type == SharpTokenKinds.LBRACKET
    val isCloser: Boolean = type == SharpTokenKinds.RBRACE || type == SharpTokenKinds.RPAREN || type == SharpTokenKinds.RBRACKET
    val isName: Boolean = SharpTokenKinds.NAMES.contains(type)
    val isDot: Boolean = type == SharpTokenKinds.DOT
    val isComma: Boolean = type == SharpTokenKinds.COMMA
    val isSemicolon: Boolean = type == SharpTokenKinds.SEMICOLON
    val isOperator: Boolean = type == SharpTokenKinds.OPERATOR
    val isKeyword: Boolean = SharpTokenKinds.KEYWORDS.contains(type)
    val isMultiline: Boolean = text.indexOf('\n') >= 0

    /** An operator with exactly this text: `->`, `<`. */
    fun isOp(text: String): Boolean = isOperator && this.text == text

    /** A keyword with exactly this text: `else`, `import`. */
    fun isWord(word: String): Boolean = isKeyword && text == word
}

internal class FormatText(source: String) {
    val atoms: List<Atom>
    val size: Int get() = atoms.size

    /** How many line ends stand before atom `i`; 0 means it is on the line of the atom before it. */
    val newlines: IntArray
    /** The white space before atom `i` as written, used when it stays on the line. */
    val space: Array<String>
    /** How far atom `i` was indented where it started a line in the source; -1 when it did not start one. */
    val writtenIndent: IntArray
    /** The column atom `i` started at in the source (a tab counts as one step of indentation). */
    val writtenColumn: IntArray

    /** The partner of a bracket; -1 for anything else and for a bracket without a partner. */
    val match: IntArray
    /** The opening bracket atom `i` stands in; -1 at the top. A bracket itself counts as outside its own pair. */
    val inside: IntArray
    /** How many brackets are open around atom `i`. */
    val depth: IntArray
    /** False when some bracket has no partner: then no line is broken, only the indentation is set. */
    val balanced: Boolean

    /** For the `<` that opens type arguments: the atom that closes them (`>` or `>>`); -1 otherwise. */
    val genericEnd: IntArray
    private val commaOfGeneric: BooleanArray
    private val closesGeneric: BooleanArray

    init {
        val read = ArrayList<Atom>()
        val lines = ArrayList<Int>()
        val spaces = ArrayList<String>()
        val indents = ArrayList<Int>()
        val columns = ArrayList<Int>()
        val lexer = SharpLexer()
        lexer.start(source, 0, source.length, 0)
        val gap = StringBuilder()
        var piece: StringBuilder? = null                       // the string being put together
        var pieceType: IElementType? = null
        fun closePiece() {
            val text = piece ?: return
            read.add(Atom(pieceType!!, text.toString()))
            piece = null
        }
        while (true) {
            val type = lexer.tokenType ?: break
            val text = source.substring(lexer.tokenStart, lexer.tokenEnd)
            // state 1: the token continues a string (SharpLexer, "RESTARTING") - it belongs to the atom before it
            val continues = lexer.state == 1 && piece != null && !(type == SharpTokenKinds.WHITE_SPACE && text.indexOf('\n') >= 0)
            if (continues) {
                piece!!.append(text)
            } else if (type == SharpTokenKinds.WHITE_SPACE) {
                closePiece()
                gap.append(text)
            } else {
                closePiece()
                val lineEnds = gap.count { it == '\n' }
                val startsLine = lineEnds > 0 || read.isEmpty()
                lines.add(if (read.isEmpty()) 0 else lineEnds)
                spaces.add(if (startsLine) "" else gap.toString())
                indents.add(if (startsLine) widthOf(gap.substring(gap.lastIndexOf("\n") + 1)) else -1)
                columns.add(widthOf(source.substring(source.lastIndexOf('\n', lexer.tokenStart - 1) + 1, lexer.tokenStart)))
                gap.setLength(0)
                piece = StringBuilder(text)
                pieceType = type
            }
            lexer.advance()
        }
        closePiece()
        atoms = read
        newlines = lines.toIntArray()
        space = spaces.toTypedArray()
        writtenIndent = indents.toIntArray()
        writtenColumn = columns.toIntArray()

        match = IntArray(size) { -1 }
        inside = IntArray(size) { -1 }
        depth = IntArray(size)
        var allPaired = true
        val open = ArrayList<Int>()
        for (i in 0 until size) {
            val atom = atoms[i]
            if (atom.isCloser) {
                if (open.isEmpty()) {
                    allPaired = false
                } else {
                    val opener = open.removeAt(open.size - 1)
                    if (!pairs(atoms[opener], atom)) allPaired = false
                    match[opener] = i
                    match[i] = opener
                    inside[i] = inside[opener]
                    depth[i] = depth[opener]
                    continue
                }
            }
            inside[i] = open.lastOrNull() ?: -1
            depth[i] = open.size
            if (atom.isOpener) open.add(i)
        }
        balanced = allPaired && open.isEmpty()

        genericEnd = IntArray(size) { -1 }
        commaOfGeneric = BooleanArray(size)
        closesGeneric = BooleanArray(size)
        for (i in 1 until size) findGeneric(i)
    }

    private fun pairs(opener: Atom, closer: Atom): Boolean = when (opener.type) {
        SharpTokenKinds.LBRACE -> closer.type == SharpTokenKinds.RBRACE
        SharpTokenKinds.LPAREN -> closer.type == SharpTokenKinds.RPAREN
        else -> closer.type == SharpTokenKinds.RBRACKET
    }

    /**
     * `<` written right against a name, with nothing but the words of a type up to its `>`, opens type
     * arguments (`list<string>`, `map<string, list<int>>`); anything else is a comparison.
     */
    private fun findGeneric(i: Int) {
        if (!atoms[i].isOp("<") || newlines[i] > 0 || space[i].isNotEmpty()) return
        if (!atoms[i - 1].isName && atoms[i - 1].type != SharpTokenKinds.KEYWORD_TYPE) return
        var open = 1
        var j = i + 1
        while (j < size && j - i < 64) {
            val a = atoms[j]
            when {
                a.isOp("<") -> open++
                a.isOp(">") -> open--
                a.isOp(">>") -> open -= 2
                a.isName || a.type == SharpTokenKinds.KEYWORD_TYPE || a.isComma || a.isDot -> {}
                a.isOp("?") || a.isOp("#") -> {}
                a.type == SharpTokenKinds.LBRACKET || a.type == SharpTokenKinds.RBRACKET -> {}
                a.type == SharpTokenKinds.LPAREN || a.type == SharpTokenKinds.RPAREN -> {}
                else -> return
            }
            if (open <= 0) {
                genericEnd[i] = j
                closesGeneric[j] = true
                for (k in i + 1 until j) if (atoms[k].isComma) commaOfGeneric[k] = true
                return
            }
            j++
        }
    }

    /** The `>` or `>>` that ends type arguments. */
    fun isGenericClose(i: Int): Boolean = closesGeneric[i]

    /** A comma between type arguments, not between the arguments of a call. */
    fun isGenericComma(i: Int): Boolean = commaOfGeneric[i]

    /** The code atom before `i` (comments are skipped); -1 when there is none. */
    fun previousCode(i: Int): Int {
        var j = i - 1
        while (j >= 0 && atoms[j].isComment) j--
        return j
    }

    /** The code atom after `i`; `size` when there is none. */
    fun nextCode(i: Int): Int {
        var j = i + 1
        while (j < size && atoms[j].isComment) j++
        return j
    }

    /** The bracket the gap in front of atom `i` lies in: the gap before a `}` is inside its block. */
    fun gapInside(i: Int): Int = if (atoms[i].isCloser && match[i] >= 0) match[i] else inside[i]

    /** Is there a line end somewhere between bracket `opener` and its partner? */
    fun spansLines(opener: Int): Boolean {
        for (j in opener + 1..match[opener]) if (newlines[j] > 0) return true
        return false
    }

    /**
     * Atom `i` starts a new line from now on. A comment that stands at the end of the line stays there: the
     * break goes behind it. Answers whether anything changed.
     */
    fun breakBefore(i: Int): Boolean {
        var j = i
        while (j < size && atoms[j].isComment && newlines[j] == 0 && j > 0) j++
        if (j >= size || j == 0 || newlines[j] > 0) return false
        newlines[j] = 1
        space[j] = ""
        writtenIndent[j] = -1
        return true
    }

    companion object {
        /** The width of leading white space; a tab counts as one step of indentation. */
        fun widthOf(whitespace: CharSequence): Int {
            var width = 0
            for (c in whitespace) width += if (c == '\t') SharpFormatter.INDENT else 1
            return width
        }
    }
}
