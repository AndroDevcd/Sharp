/*
 * TextLocals - the variables written since the compiler last ran.
 *
 * WHAT THIS IS FOR
 *   "One save behind" must not mean "the variable I declared a second ago does not complete".
 *   The index knows the locals the compiler saw (FileBodies.locals). For the function the caret
 *   is in, this class ALSO reads the current text, from the start of the function to the caret,
 *   with the lexer's tokens, and collects what was declared (doc/ide.md 6.8):
 *
 *      name : type              parameter or typed variable      `n : shape;`   `(a: int, b: string)`
 *      name : type = value      a parameter with a default: its type is the one written, `width: long = 8`
 *      name : type...           a parameter that takes any number of values: inside the function it is
 *                               ONE array of them, `values: long...` is a `long[]`
 *      name := new type(...)    a variable made from a class     `s := new circle(2);`
 *      name := type(...)        the same, where `type` is a class
 *      name := "text"           `string`;  a number: `int` (or `decimal`);  true/false: `bool`
 *      name := other.chain()    the type the receiver reader (ReceiverResolver) gives the expression
 *      foreach(name in expr)    the item type of `expr`
 *      catch(name : type)       typed like any `name : type`
 *
 *   NOT a declaration: `name: value` among the arguments of a call - `pad("a", with: '*')`,
 *   `new box(3, label: "big")`, `-> base(side, label: "crate")`, `repeat(times: 3) { }` - is a value
 *   given by the name of its parameter. Inside parentheses a `name :` declares something only in a
 *   parameter list: after `def name`, after `catch` and `for`, or of a constructor (a name directly
 *   in a class's body).
 *
 *   A name without a known type is still offered as a plain name, a dot after it offers nothing.
 *   The scan knows nothing about blocks (a variable of a block that has ended is still offered):
 *   accepted, the next good compiler run corrects it.
 */
package sharp.ide.completion

import sharp.ide.editor.FileView
import sharp.ide.editor.PlaceInfo
import sharp.ide.index.SharpType
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.lexer.Tok

class TextLocal(val name: String, val type: SharpType?)

object TextLocals {

    /**
     * The locals declared in the current text between `from` and `caret`. `chainType` works out the type of
     * an expression written as tokens (the receiver reader); `code` are the code tokens of the whole text.
     */
    fun read(
        view: FileView, place: PlaceInfo, code: List<Tok>, from: Int, caret: Int,
        chainType: (List<Tok>) -> SharpType?,
    ): Map<String, TextLocal> {
        val scope = view.lookup.scopeFor(view.file, view.text)
        val found = LinkedHashMap<String, TextLocal>()
        val tokens = code.filter { it.start >= from && it.end <= caret }
        var i = 0
        while (i < tokens.size) {
            val t = tokens[i]
            if (t.isIdentifier && startsStatement(tokens, i) && !isArgumentOfACall(tokens, i)) {
                val next = tokens.getOrNull(i + 1)
                if (next != null && next.isMark(":=")) {
                    val expression = expressionAfter(tokens, i + 2)
                    found[t.text] = TextLocal(t.text, typeOfExpression(view, scope, expression, chainType))
                    i += 2
                    continue
                }
                if (next != null && next.isMark(":")) {
                    val typeTokens = typeTokensAfter(tokens, i + 2)
                    // `values: long...`: an array of what is written
                    val isRest = typeTokens.lastOrNull()?.isRestMark == true
                    val text = (if (isRest) typeTokens.dropLast(1) else typeTokens).joinToString("") { it.text } + (if (isRest) "[]" else "")
                    found[t.text] = TextLocal(t.text, view.lookup.resolveTypeName(text, scope, place.typeParameters))
                    i += 2 + typeTokens.size
                    continue
                }
            }
            if (t.isKeyword("foreach") && tokens.getOrNull(i + 1)?.type == SharpTokenKinds.LPAREN) {
                val name = tokens.getOrNull(i + 2)
                if (name != null && name.isIdentifier && tokens.getOrNull(i + 3)?.isKeyword("in") == true) {
                    val expression = expressionAfter(tokens, i + 4, stopAtParen = true)
                    val collection = typeOfExpression(view, scope, expression, chainType)
                    found[name.text] = TextLocal(name.text, itemTypeOf(collection))
                    i += 4
                    continue
                }
            }
            i++
        }
        return found
    }

    /** `name` is at the start of a statement or parameter: after `;` `{` `}` `(` `,` or at the start of the scanned text. */
    private fun startsStatement(tokens: List<Tok>, i: Int): Boolean {
        if (i == 0) return true
        val p = tokens[i - 1]
        return p.type == SharpTokenKinds.SEMICOLON || p.type == SharpTokenKinds.LBRACE || p.type == SharpTokenKinds.RBRACE ||
            p.type == SharpTokenKinds.LPAREN || p.type == SharpTokenKinds.COMMA
    }

    /**
     * `name` stands after the `(` or a `,` of a CALL's arguments: then `name: value` gives a value by the
     * name of its parameter and declares nothing. A parameter list is told from a call by what stands
     * before its `(`: `def name`, or a name that starts a member of a class (a constructor). The `(` of
     * `catch` and `for` is no call's.
     */
    private fun isArgumentOfACall(tokens: List<Tok>, i: Int): Boolean {
        val before = tokens.getOrNull(i - 1) ?: return false
        if (before.type != SharpTokenKinds.LPAREN && before.type != SharpTokenKinds.COMMA) return false
        val open = openerBefore(tokens, i) ?: return false
        if (tokens[open].type != SharpTokenKinds.LPAREN) return tokens[open].type == SharpTokenKinds.LBRACKET     // `{ a: int, b: int -> }` declares
        var name = open - 1
        // `def first_of<T>(`: step back over the type parameters
        if (name >= 0 && tokens[name].isMark(">")) {
            while (name >= 0 && !tokens[name].isMark("<")) name--
            name--
        }
        val callee = tokens.getOrNull(name) ?: return false
        if (callee.isKeyword("base") || callee.isKeyword("self")) return true     // `-> base(side, label: "crate")`
        if (!callee.isIdentifier) return false                                  // `catch(e : error)`, `for(i : long = 0; ...)`
        var j = name - 1
        // `def string.shout(`: the type an extension function is written for
        while (j >= 1 && tokens[j].isDot && (tokens[j - 1].isIdentifier || SharpTokenKinds.KEYWORDS.contains(tokens[j - 1].type))) j -= 2
        if (j >= 0 && (tokens[j].isKeyword("def") || tokens[j].isKeyword("operator"))) return false
        return !startsAMemberOfAClass(tokens, name)
    }

    /** The bracket that is open around token `i`; null when none is (in the scanned text). */
    private fun openerBefore(tokens: List<Tok>, i: Int): Int? {
        var depth = 0
        var j = i - 1
        while (j >= 0) {
            val t = tokens[j]
            if (t.type == SharpTokenKinds.RPAREN || t.type == SharpTokenKinds.RBRACKET || t.type == SharpTokenKinds.RBRACE) depth++
            else if (t.type == SharpTokenKinds.LPAREN || t.type == SharpTokenKinds.LBRACKET || t.type == SharpTokenKinds.LBRACE) {
                if (depth == 0) return j
                depth--
            }
            j--
        }
        return null
    }

    /** `box(width: long) {` directly in `class box { ... }`: the name starts a member, and the `{` around it is a class's. */
    private fun startsAMemberOfAClass(tokens: List<Tok>, name: Int): Boolean {
        var first = name
        while (first > 0 && tokens[first - 1].type == SharpTokenKinds.KEYWORD_MODIFIER) first--
        val before = tokens.getOrNull(first - 1) ?: return false
        if (before.type != SharpTokenKinds.LBRACE && before.type != SharpTokenKinds.RBRACE && before.type != SharpTokenKinds.SEMICOLON) return false
        val brace = openerBefore(tokens, first) ?: return false
        if (tokens[brace].type != SharpTokenKinds.LBRACE) return false
        // the header of that `{`: back to where the declaration starts
        var j = brace - 1
        while (j >= 0) {
            val t = tokens[j]
            if (t.type == SharpTokenKinds.SEMICOLON || t.type == SharpTokenKinds.LBRACE || t.type == SharpTokenKinds.RBRACE) return false
            if (t.isKeyword("class")) return true
            j--
        }
        return false
    }

    /** The tokens of an expression: up to the `;` (or a `)` that closes the foreach), at depth zero. */
    private fun expressionAfter(tokens: List<Tok>, from: Int, stopAtParen: Boolean = false): List<Tok> {
        var depth = 0
        var i = from
        while (i < tokens.size) {
            val t = tokens[i]
            if (t.type == SharpTokenKinds.LPAREN || t.type == SharpTokenKinds.LBRACKET || t.type == SharpTokenKinds.LBRACE) depth++
            else if (t.type == SharpTokenKinds.RPAREN || t.type == SharpTokenKinds.RBRACKET || t.type == SharpTokenKinds.RBRACE) {
                if (depth == 0) break
                depth--
            } else if (t.type == SharpTokenKinds.SEMICOLON && depth == 0) break
            i++
        }
        return tokens.subList(from, i)
    }

    /** The tokens of a written type after a `:` - a name, dots, `#`, `<...>`, `[]`, `?` - up to `=` `;` `,` `)` `{`. */
    private fun typeTokensAfter(tokens: List<Tok>, from: Int): List<Tok> {
        var depth = 0
        var i = from
        while (i < tokens.size) {
            val t = tokens[i]
            if (t.isMark("<")) depth++
            else if (t.isMark(">")) depth--
            else if (t.isMark(">>")) depth -= 2
            else if (depth <= 0 && (t.isMark("=") || t.type == SharpTokenKinds.SEMICOLON || t.type == SharpTokenKinds.COMMA ||
                    t.type == SharpTokenKinds.RPAREN || t.type == SharpTokenKinds.LBRACE || t.isMark(":=") || t.isMark("->"))) break
            else if (t.type == SharpTokenKinds.LPAREN) break
            i++
        }
        return tokens.subList(from, i)
    }

    private fun typeOfExpression(view: FileView, scope: sharp.ide.index.Scope, expression: List<Tok>, chainType: (List<Tok>) -> SharpType?): SharpType? {
        val first = expression.firstOrNull() ?: return null
        val string = view.lookup.index.classesById["std#string"]
        when {
            first.type == SharpTokenKinds.STRING_TEXT -> return string?.let { view.lookup.typeOfClass(it) }
            // `x := 5` is a plain `int`; a `long` when the number needs more than 32 bits
            first.type == SharpTokenKinds.INTEGER && expression.size == 1 -> return SharpType(if (fitsInt(first.text)) "int" else "long")
            first.type == SharpTokenKinds.DECIMAL && expression.size == 1 -> return SharpType("double")
            first.isKeyword("true") || first.isKeyword("false") -> return SharpType("bool")
        }
        return chainType(expression)
    }

    /** The item type of a collection: `T` of `list<T>`, the element of `T[]`. */
    fun itemTypeOf(collection: SharpType?): SharpType? {
        if (collection == null) return null
        if (collection.isArray) return collection.element
        return collection.args.firstOrNull()
    }

    /** does a whole number written in digits (or 0x...) fit in 32 bits? */
    private fun fitsInt(text: String): Boolean {
        val digits = text.replace("_", "").lowercase()
        val value = when {
            digits.startsWith("0x") -> digits.substring(2).toLongOrNull(16)
            digits.startsWith("0b") -> digits.substring(2).toLongOrNull(2)
            else -> digits.toLongOrNull()
        } ?: return false
        return value <= Int.MAX_VALUE
    }
}
