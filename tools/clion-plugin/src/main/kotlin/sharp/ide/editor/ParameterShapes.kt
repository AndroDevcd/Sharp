/*
 * ParameterShapes - what a parameter is besides a name and a type: a default value, `...`.
 *
 * WHAT THIS IS FOR
 *       def pad(text: string, width: long = 8, with: char = '.') : string
 *       def total(first: long, values: long...) : long
 *
 *   A call may leave `width` and `with` out, may give them by name (`pad("a", with: '*')`), and may
 *   give `values` any number of values. Parameter info, the parameter-name hints, the completion of
 *   `name:` and every place that prints a signature need to know that.
 *
 *   WHERE IT COMES FROM
 *     1. the index, when the compiler wrote it: `default` and `rest` of a parameter (IndexLoader);
 *     2. else the SOURCE: the declaration's parameter list is read with the lexer from the text the
 *        compiler saw (`FileView.sourceOf`), from the end of the function's name on
 *        (WrittenParameters). What is read is used only when it has the names the index has, in
 *        the same order - a text that is not the one the compiler read answers nothing;
 *     3. an `override` writes no defaults of its own: it has the defaults of the function it
 *        implements, parameter by parameter (compiler/doc/backend.md 7.7.6), so they are looked for
 *        in the classes and interfaces above.
 *
 *   A default is kept as it is written, its white space pressed to single spaces.
 */
package sharp.ide.editor

import com.intellij.psi.TokenType
import sharp.ide.index.ClassInfo
import sharp.ide.index.FunctionInfo
import sharp.ide.lexer.SharpLexer
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.lexer.Tok

/** One parameter of a function: `default` as written (null: it has none); `isRest`: declared `type...`. */
class ParameterShape(val name: String, val default: String?, val isRest: Boolean) {
    /** A call may leave it out. */
    val isOptional: Boolean get() = default != null || isRest
}

/** Reading a parameter list out of source text, with the lexer. */
object WrittenParameters {
    /** (a parameter list longer than this is not read: the text is not a declaration) */
    private const val MOST_TOKENS = 4000

    /**
     * The parameters written in the `( ... )` that follows the name ending at `nameEnd` (type parameters
     * `<T>` in between are stepped over); null when no parameter list stands there or it cannot be read.
     *
     *      pad(text: string, width: long = 8, with: char = '.')     text | width = 8 | with = '.'
     *      total(first: long, values: long...)                      first | values ...
     */
    fun after(text: CharSequence, nameEnd: Int): List<ParameterShape>? {
        if (nameEnd < 0 || nameEnd > text.length) return null
        val inner = tokensOfList(text, nameEnd) ?: return null
        val parameters = ArrayList<ParameterShape>()
        var from = 0
        while (from <= inner.size) {
            val to = endOfPiece(inner, from, comma = true)
            val piece = inner.subList(from, to)
            from = to + 1
            if (piece.isEmpty()) continue
            if (piece.size == 1 && piece[0].isRestMark) continue                    // C's "and whatever else"
            parameters.add(parameterOf(text, piece) ?: return null)
        }
        return parameters
    }

    /** `[@annotation(...)] name : type [...] [= default]` */
    private fun parameterOf(text: CharSequence, piece: List<Tok>): ParameterShape? {
        var depth = 0
        var colon = -1
        for ((i, t) in piece.withIndex()) {
            if (isOpener(t)) depth++ else if (isCloser(t)) depth--
            else if (depth == 0 && t.isMark(":")) { colon = i; break }
        }
        if (colon < 1 || !piece[colon - 1].isIdentifier) return null
        val equals = endOfPiece(piece, colon + 1, comma = false)
        val type = piece.subList(colon + 1, equals)
        val default = if (equals + 1 < piece.size) text.subSequence(piece[equals + 1].start, piece.last().end).toString().replace(Regex("\\s+"), " ") else null
        return ParameterShape(piece[colon - 1].text, default, type.lastOrNull()?.isRestMark == true)
    }

    /**
     * Where the piece that starts at `from` ends: at the next `,` (or, with `comma` false, the next `=`)
     * that is not inside brackets or type arguments; `tokens.size` when there is none.
     */
    private fun endOfPiece(tokens: List<Tok>, from: Int, comma: Boolean): Int {
        var depth = 0
        var i = from
        while (i < tokens.size) {
            val t = tokens[i]
            if (isOpener(t)) depth++
            else if (isCloser(t)) depth--
            else if (depth == 0 && t.isMark("<")) typeArgumentsEnd(tokens, i).let { if (it > i) i = it }
            else if (depth == 0 && (if (comma) t.type == SharpTokenKinds.COMMA else t.isMark("="))) return i
            i++
        }
        return tokens.size
    }

    /**
     * For a `<` written right against a name with nothing but the words of a type up to its `>`
     * (`list<string>`, `map<string, list<int>>`): the index of the token that closes it; else -1 (a comparison).
     */
    private fun typeArgumentsEnd(tokens: List<Tok>, open: Int): Int {
        val before = tokens.getOrNull(open - 1) ?: return -1
        if (before.end != tokens[open].start || !(before.isIdentifier || before.type == SharpTokenKinds.KEYWORD_TYPE)) return -1
        var depth = 0
        for (i in open until tokens.size) {
            val t = tokens[i]
            when {
                t.isMark("<") -> depth++
                t.isMark(">") -> depth--
                t.isMark(">>") -> depth -= 2
                t.isIdentifier || t.type == SharpTokenKinds.KEYWORD_TYPE || t.type == SharpTokenKinds.COMMA || t.isDot -> {}
                t.isMark("?") || t.isMark("#") || isOpener(t) && t.type != SharpTokenKinds.LBRACE || isCloser(t) && t.type != SharpTokenKinds.RBRACE -> {}
                else -> return -1
            }
            if (depth <= 0) return i
        }
        return -1
    }

    /** The code tokens between the `(` after `nameEnd` and its `)`; null when no such list stands there. */
    private fun tokensOfList(text: CharSequence, nameEnd: Int): List<Tok>? {
        val lexer = SharpLexer()
        lexer.start(text, nameEnd, text.length, 0)
        val inner = ArrayList<Tok>()
        var angles = 0                  // inside the type parameters in front of the list
        var depth = 0                   // 0: the `(` has not come yet
        var read = 0
        while (true) {
            val type = lexer.tokenType ?: return null
            if (read++ > MOST_TOKENS) return null
            val t = Tok(type, lexer.tokenStart, lexer.tokenEnd, text.subSequence(lexer.tokenStart, lexer.tokenEnd).toString())
            lexer.advance()
            if (type == TokenType.WHITE_SPACE || SharpTokenKinds.COMMENTS.contains(type)) continue
            if (depth == 0) {
                when {
                    t.isMark("<") -> angles++
                    t.isMark(">") -> angles--
                    t.isMark(">>") -> angles -= 2
                    angles > 0 && (t.isIdentifier || t.type == SharpTokenKinds.COMMA || t.isDot || t.isMark("#") || t.isKeyword("base")) -> {}
                    angles == 0 && type == SharpTokenKinds.LPAREN -> depth = 1
                    else -> return null
                }
                continue
            }
            if (isOpener(t)) depth++
            else if (isCloser(t) && --depth == 0) return inner
            inner.add(t)
        }
    }

    private fun isOpener(t: Tok) = t.type == SharpTokenKinds.LPAREN || t.type == SharpTokenKinds.LBRACKET || t.type == SharpTokenKinds.LBRACE || t.type == SharpTokenKinds.INTERP_OPEN
    private fun isCloser(t: Tok) = t.type == SharpTokenKinds.RPAREN || t.type == SharpTokenKinds.RBRACKET || t.type == SharpTokenKinds.RBRACE || t.type == SharpTokenKinds.INTERP_CLOSE
}

/** A signature cut at its parameter list: `at(` | `index: int`, ... | `) : T`. */
class SignatureParts(val head: String, val parameters: List<String>, val tail: String)

class ParameterShapes(private val view: FileView) {
    private val known = HashMap<Pair<Int, Int>, List<ParameterShape>>()

    /**
     * The shapes of `f`'s parameters, one for each of `f.parameters`. `readSource` false: only what the
     * index says - for a place that asks about very many functions at once (a completion list).
     */
    fun of(f: FunctionInfo, readSource: Boolean = true): List<ParameterShape> {
        synchronized(known) { known[f.identity]?.let { return it } }
        if (!readSource) return fromIndex(f)
        var shapes = declared(f)
        if (f.hasFlag("override") && shapes.none { it.default != null }) {
            implemented(f)?.let { above -> shapes = shapes.mapIndexed { i, own -> ParameterShape(own.name, above[i].default, own.isRest || above[i].isRest) } }
        }
        synchronized(known) { known[f.identity] = shapes }
        return shapes
    }

    /** `pad(text: string, width: long, with: char) : string` with what the shapes add: `width: long = 8`, `values: long...`. */
    fun signature(f: FunctionInfo, signature: String = f.signature, defaults: Boolean = true, readSource: Boolean = true): String {
        return decorated(signature, of(f, readSource), defaults)
    }

    /** The parameters of `signature` one by one, with what the shapes add. */
    fun parameters(f: FunctionInfo, signature: String = f.signature, readSource: Boolean = true): List<String> {
        val parts = split(signature)?.parameters ?: return emptyList()
        val shapes = of(f, readSource)
        if (parts.size != shapes.size) return parts
        return parts.mapIndexed { i, part -> decorate(part, shapes[i], defaults = true) }
    }

    private fun fromIndex(f: FunctionInfo) = f.parameters.map { ParameterShape(it.name, it.default, it.isRest) }

    /** What the index says of `f`'s parameters, and what its own declaration says in the source. */
    private fun declared(f: FunctionInfo): List<ParameterShape> {
        val index = fromIndex(f)
        val written = written(f) ?: return index
        return index.mapIndexed { i, known -> ParameterShape(known.name, known.default ?: written[i].default, known.isRest || written[i].isRest) }
    }

    private fun written(f: FunctionInfo): List<ParameterShape>? {
        if (f.parameters.isEmpty()) return null
        val source = view.sourceOf(f.file) ?: return null
        if (f.at.from < 0 || f.at.to > source.length || f.at.to <= f.at.from) return null
        val written = WrittenParameters.after(source, f.at.to) ?: return null
        return written.takeIf { it.map { p -> p.name } == f.parameters.map { p -> p.name } }
    }

    /** The parameters of the function `f` implements that say a default: looked for above `f`'s class, nearest first. */
    private fun implemented(f: FunctionInfo): List<ParameterShape>? {
        val start = f.owner ?: return null
        val seen = HashSet<String>().apply { add(start.id) }
        val waiting = ArrayDeque(above(start))
        while (waiting.isNotEmpty()) {
            val c = waiting.removeFirst()
            if (!seen.add(c.id)) continue
            val same = c.functions.firstOrNull { it.name == f.name && it.parameters.size == f.parameters.size && !it.isStatic }
            same?.let { declared(it) }?.takeIf { shapes -> shapes.any { it.default != null } }?.let { return it }
            waiting.addAll(above(c))
        }
        return null
    }

    private fun above(c: ClassInfo): List<ClassInfo> =
        listOfNotNull(view.index.baseOf(c)) + c.interfaces.mapNotNull { view.index.classOf(it) }

    companion object {
        /** `signature` with what `shapes` add to its parameters; as it is when they add nothing or do not fit it. */
        fun decorated(signature: String, shapes: List<ParameterShape>, defaults: Boolean = true): String {
            if (shapes.none { it.isOptional }) return signature
            val parts = split(signature) ?: return signature
            if (parts.parameters.size != shapes.size) return signature
            return parts.head + parts.parameters.mapIndexed { i, part -> decorate(part, shapes[i], defaults) }.joinToString(", ") + parts.tail
        }
        /** `values: long[]` of a `...` parameter reads `values: long...`; a default goes behind the type. */
        fun decorate(parameter: String, shape: ParameterShape, defaults: Boolean): String {
            var text = parameter
            if (shape.isRest && !text.endsWith("...")) text = text.removeSuffix("[]") + "..."
            if (defaults && shape.default != null && !text.contains(" = ")) text += " = " + shape.default
            if (!defaults && shape.default != null) text = text.substringBefore(" = ")
            return text
        }

        /** `add(index: int, element: string) : x` -> `add(` | `index: int`, `element: string` | `) : x`; null without a `( )`. */
        fun split(signature: String): SignatureParts? {
            val open = signature.indexOf('(')
            if (open < 0) return null
            val parts = ArrayList<String>()
            var depth = 0
            var from = open + 1
            for (i in open + 1 until signature.length) {
                val ch = signature[i]
                when {
                    ch == '(' || ch == '<' || ch == '[' -> depth++
                    ch == ')' && depth == 0 -> {
                        if (signature.substring(from, i).isNotBlank()) parts.add(signature.substring(from, i).trim())
                        return SignatureParts(signature.substring(0, open + 1), parts, signature.substring(i))
                    }
                    ch == ')' || ch == '>' || ch == ']' -> depth--
                    ch == ',' && depth == 0 -> { parts.add(signature.substring(from, i).trim()); from = i + 1 }
                }
            }
            return null
        }
    }
}
