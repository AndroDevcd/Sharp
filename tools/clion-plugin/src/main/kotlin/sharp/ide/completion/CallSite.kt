/*
 * CallSite - is the caret inside the arguments of a call, and in which argument?
 *
 * WHAT THIS IS FOR
 *   Parameter info (the hint `(element: string)` with the argument being typed in bold) needs two facts:
 *   which call the caret is in, and the number of the argument. Both come from the tokens before the
 *   caret: walk back to the `(` that is still open, check that a NAME stands before it (not `if (`,
 *   `while (`, `for (`, `foreach (`, `catch (`, `switch (`, a lambda's `(`), and count the commas at
 *   depth zero between that `(` and the caret.
 *
 *       owner.add(first, sec|ond)      the call `add`, argument 1
 *       new book(|                     the call `book` (a constructor), argument 0
 *
 *   An argument may be given by the NAME of its parameter (`name: value`, after the ones given by
 *   position): then the name says which parameter the caret is in, not the number.
 *
 *       pad("a", with: '*|')           the call `pad`, the argument for `with`
 *       pad("a", width: 3, |           after a named one every argument is named: none yet
 *
 *   And how far the call has got (`shapeOf`): is its `)` written, and how many arguments are there?
 *   That says whether a call is finished - the hint comes back to one that is not (CallHintOnReturn).
 */
package sharp.ide.completion

import sharp.ide.lexer.CodeTokens
import sharp.ide.lexer.SharpTokenKinds

/** The call the caret is in: `code[parenIndex]` is its `(`, `code[nameIndex]` the name before it. */
class CallSiteInfo(
    val parenIndex: Int, val nameIndex: Int, val argumentIndex: Int, val parenOffset: Int,
    /** The name each argument of the call is written with, in order (`with` of `with: '*'`); null for one given by position. */
    val argumentNames: List<String?> = emptyList(),
) {
    /** The parameter the argument at the caret is written for by name; null when it is given by position. */
    val argumentName: String? get() = argumentNames.getOrNull(argumentIndex)

    /** How many arguments before the caret's are given by position. */
    val positionalBefore: Int get() = argumentNames.take(argumentIndex).count { it == null }

    /** An argument before the caret's has a name: from there on every argument is written with one. */
    val afterNamed: Boolean get() = argumentNames.take(argumentIndex).any { it != null }

    /** The names the call's OTHER arguments are written with. */
    val otherNames: List<String> get() = argumentNames.filterIndexed { i, name -> i != argumentIndex && name != null }.filterNotNull()
}

/** How far a call is written: is its `)` there, and how many arguments stand between the parentheses (an empty place is none). */
class CallShape(val closed: Boolean, val arguments: Int)

object CallSite {
    private val notCalls = setOf("if", "while", "for", "foreach", "catch", "switch", "when", "lock", "return", "sizeof", "asm")

    fun at(tokens: CodeTokens, caret: Int): CallSiteInfo? {
        val code = tokens.code
        var end = code.size
        while (end > 0 && code[end - 1].start >= caret) end--         // only what is before the caret
        var depth = 0
        var commas = 0
        var i = end - 1
        while (i >= 0) {
            val t = code[i]
            when (t.type) {
                SharpTokenKinds.RPAREN, SharpTokenKinds.RBRACKET, SharpTokenKinds.RBRACE -> depth++
                SharpTokenKinds.LBRACKET -> if (depth > 0) depth--
                SharpTokenKinds.LBRACE -> if (depth == 0) return null else depth--
                SharpTokenKinds.SEMICOLON -> if (depth == 0) return null
                SharpTokenKinds.COMMA -> if (depth == 0) commas++
                SharpTokenKinds.LPAREN -> {
                    if (depth > 0) depth-- else return callBefore(code, i, commas)
                }
            }
            i--
        }
        return null
    }

    /**
     * Reads on from the call's `(`: to its `)`, or to where the statement ends without one (a `;`, the `}` of
     * the block around it, the end of the file).
     *
     *      add(first, second)      closed, 2 arguments
     *      add(first, )            closed, 1
     *      add(first,              not closed, 1
     *      run({ x -> f(x); })     closed, 1 (what is inside the lambda's braces is not looked at)
     */
    fun shapeOf(tokens: CodeTokens, site: CallSiteInfo): CallShape {
        val code = tokens.code
        var depth = 0
        var arguments = 0
        var inArgument = false           // something was written since the last comma
        var i = site.parenIndex + 1
        while (i < code.size) {
            val t = code[i]
            when (t.type) {
                SharpTokenKinds.LPAREN, SharpTokenKinds.LBRACKET, SharpTokenKinds.LBRACE -> { depth++; inArgument = true }
                SharpTokenKinds.RBRACKET -> { if (depth > 0) depth-- }
                SharpTokenKinds.RBRACE -> { if (depth == 0) return CallShape(false, arguments + if (inArgument) 1 else 0); depth-- }
                SharpTokenKinds.RPAREN -> {
                    if (depth == 0) return CallShape(true, arguments + if (inArgument) 1 else 0)
                    depth--
                }
                SharpTokenKinds.SEMICOLON -> if (depth == 0) return CallShape(false, arguments + if (inArgument) 1 else 0)
                SharpTokenKinds.COMMA -> if (depth == 0) { if (inArgument) arguments++; inArgument = false } else inArgument = true
                else -> inArgument = true
            }
            i++
        }
        return CallShape(false, arguments + if (inArgument) 1 else 0)
    }

    private fun callBefore(code: List<sharp.ide.lexer.Tok>, paren: Int, commas: Int): CallSiteInfo? {
        var nameIndex = paren - 1
        // `new holder<string>(`: step back over the type arguments to the class name
        if (nameIndex >= 0 && (code[nameIndex].isMark(">") || code[nameIndex].isMark(">>"))) {
            var depth = 0
            while (nameIndex >= 0) {
                val t = code[nameIndex]
                if (t.isMark(">")) depth++ else if (t.isMark(">>")) depth += 2
                else if (t.isMark("<")) { depth--; if (depth == 0) break }
                else if (t.type == SharpTokenKinds.SEMICOLON || t.type == SharpTokenKinds.LBRACE) return null
                nameIndex--
            }
            nameIndex--
        }
        val name = code.getOrNull(nameIndex) ?: return null
        if (!name.isIdentifier || name.text in notCalls) return null
        return CallSiteInfo(paren, nameIndex, commas, code[paren].start, argumentNames(code, paren))
    }

    /**
     * The name of each argument written after `code[paren]`, up to the call's `)` (or where the statement
     * ends without one): `("a", with: '*', width: 4)` gives null, `with`, `width`. An argument has a name
     * when it starts with a name and a `:` - `c ? a : b` starts with neither.
     */
    fun argumentNames(code: List<sharp.ide.lexer.Tok>, paren: Int): List<String?> {
        val names = ArrayList<String?>()
        var depth = 0
        var first = true                 // the next token starts an argument
        var i = paren + 1
        while (i < code.size) {
            val t = code[i]
            // (a `,` right here is an empty place, `f(a, , b)`: it still counts)
            if (first && t.type != SharpTokenKinds.RPAREN && t.type != SharpTokenKinds.RBRACE && t.type != SharpTokenKinds.SEMICOLON) {
                names.add(if (t.isIdentifier && code.getOrNull(i + 1)?.isMark(":") == true) t.text else null)
                first = false
            }
            when (t.type) {
                SharpTokenKinds.LPAREN, SharpTokenKinds.LBRACKET, SharpTokenKinds.LBRACE -> depth++
                SharpTokenKinds.RPAREN, SharpTokenKinds.RBRACKET, SharpTokenKinds.RBRACE -> { if (depth == 0) return names; depth-- }
                SharpTokenKinds.SEMICOLON -> if (depth == 0) return names
                SharpTokenKinds.COMMA -> if (depth == 0) first = true
            }
            i++
        }
        return names
    }
}
