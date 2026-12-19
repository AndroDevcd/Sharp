/*
 * InlayModel - the faint words the editor shows for what the code does not say.
 *
 * WHAT THIS IS FOR
 *   An "inlay hint" is text the editor draws between the characters of a line without it being
 *   in the file. Two kinds, both answered from what the compiler worked out (doc/ide.md 4.7):
 *
 *       time := get<clock>();          shown as   time: clock := get<clock>();
 *       draw_line(0, 0, 40, 12);       shown as   draw_line(x1: 0, y1: 0, x2: 40, y2: 12);
 *
 *     typeHints        the type of a variable made with `:=`, after its name - left out where
 *                      the line says it already (`:= new book(...)`, `:= book(...)`, a text, a number)
 *     parameterHints   the name of the parameter in front of an argument that is a bare value (a
 *                      number, a text, `true`, `null`): the arguments nobody can read without
 *                      opening the function. Calls with one parameter are left alone (`println("x")`).
 *                      An argument written with its name says it already (`pad("a", with: '*')`: a
 *                      hint for "a" only), and every argument behind it has one too. The values a
 *                      `...` parameter takes get ONE hint, in front of the first: `joined("-", "a", "b")`
 *                      is shown as `joined(between: "-", ...parts: "a", "b")`.
 *                      The values of an annotation written by position get theirs the same way:
 *                      `@route("/users", "POST")` is shown as `@route(path: "/users", method: "POST")`.
 *
 *   Pure functions over a FileView. The compiler's offsets are moved onto the text now; a hint
 *   whose place was edited is dropped until the next check - never drawn somewhere else.
 */
package sharp.ide.hints

import sharp.ide.editor.FileView
import sharp.ide.index.FunctionInfo
import sharp.ide.usages.Usages

/** Text to draw at `offset` of the current text. */
class Hint(val offset: Int, val text: String)

object InlayModel {

    fun typeHints(view: FileView): List<Hint> {
        val bodies = view.bodies ?: return emptyList()
        val old = view.snapshot ?: return emptyList()
        val hints = ArrayList<Hint>()
        for (local in bodies.locals) {
            if (local.kind != "local") continue
            val type = local.type ?: continue
            var at = local.declTo
            while (at < old.length && (old[at] == ' ' || old[at] == '\t')) at++
            if (!old.startsWith(":=", at)) continue
            at += 2
            while (at < old.length && old[at].isWhitespace()) at++
            if (saysItsType(old, at, type.plainText)) continue
            // the whole name must stand as the compiler saw it: a name being edited has no hint
            val now = view.map?.mapRange(local.declFrom, local.declTo) ?: continue
            if (!Usages.nameStandsAt(view.text, now.start, now.end, local.name)) continue
            hints.add(Hint(now.end, ": " + type.text))
        }
        return hints.sortedBy { it.offset }
    }

    /** Does the value that starts at `at` name its type by itself: `new t(`, `t(`, a text, a number, `true`? */
    private fun saysItsType(text: String, at: Int, typeText: String): Boolean {
        if (at >= text.length) return true
        val c = text[at]
        if (c == '"' || c == '\'' || c.isDigit() || c == '-') return true
        val word = text.substring(at, minOf(text.length, at + 80)).takeWhile { it == '_' || it.isLetterOrDigit() }
        if (word == "new" || word == "true" || word == "false") return true
        // a constructor called without `new`: the class name, then `(` or its type arguments
        val className = typeText.substringBefore('<')
        return word == className && text.getOrNull(at + word.length).let { it == '(' || it == '<' }
    }

    fun parameterHints(view: FileView): List<Hint> {
        val bodies = view.bodies ?: return emptyList()
        val old = view.snapshot ?: return emptyList()
        val hints = ArrayList<Hint>()
        for (use in bodies.uses()) {
            if (use.kind == 1) {
                annotationHints(view, old, use.file to use.node, use.to, hints)
                continue
            }
            if (use.kind != 3 && use.kind != 4) continue
            val function = view.index.declarations[use.file to use.node] as? FunctionInfo ?: continue
            if (function.isOperator || function.parameters.size < 2) continue
            val arguments = Arguments.after(old, use.to) ?: continue
            // (the index knows a `...` parameter only when the compiler says so: else the declaration is read, once it matters)
            val rest = if (arguments.size >= function.parameters.size) view.shapes.of(function).indexOfFirst { it.isRest } else -1
            for ((i, argument) in arguments.withIndex()) {
                if (Arguments.isNamed(argument.text)) break                 // from here on the call names its parameters itself
                if (rest in 0 until i) break                                // the further values of `...`
                val parameter = function.parameters.getOrNull(i) ?: break
                if (!Arguments.isBareValue(argument.text)) continue
                val now = view.toCurrent(argument.from) ?: continue
                hints.add(Hint(now, (if (i == rest) "..." else "") + parameter.name + ":"))
            }
        }
        return hints.sortedBy { it.offset }
    }
}

/**
 * `@route("/users", "POST")`: the name of each value written by position, in front of it. Values
 * written by name (`path: "/users"`) say it themselves; an annotation takes them all one way or the other.
 */
private fun annotationHints(view: FileView, old: String, target: Pair<Int, Int>, nameEnd: Int, into: MutableList<Hint>) {
    val annotation = view.index.declarations[target] as? sharp.ide.index.ClassInfo ?: return
    if (!annotation.isAnnotation || annotation.annotationValues.isEmpty()) return
    val arguments = Arguments.after(old, nameEnd) ?: return
    if (arguments.any { Arguments.isNamed(it.text) }) return
    for ((index, argument) in arguments.withIndex()) {
        val value = annotation.annotationValues.getOrNull(index) ?: break
        val now = view.toCurrent(argument.from) ?: continue
        into.add(Hint(now, value.name + ":"))
    }
}

/** One argument of a call: where it starts and its text, without the white space around it. */
class Argument(val from: Int, val text: String)

/** Splitting the `( ... )` after a function's name into its arguments, on the text alone. */
object Arguments {
    private val bareValue = Regex("-?[0-9][0-9A-Za-z_.]*|\"(?:[^\"\\\\]|\\\\.)*\"|'(?:[^'\\\\]|\\\\.)*'|true|false|null|nil")

    fun isBareValue(text: String): Boolean = bareValue.matches(text)

    private val named = Regex("[A-Za-z_][A-Za-z0-9_]*\\s*:(?!=).*", RegexOption.DOT_MATCHES_ALL)

    /** `path: "/users"`: a value of an annotation, or an argument of a call, written with its name. */
    fun isNamed(text: String): Boolean = named.matches(text)

    /** The arguments of the call whose name ends at `nameEnd`; null when no `(` follows (type arguments in between are stepped over). */
    fun after(text: String, nameEnd: Int): List<Argument>? {
        var at = skipSpace(text, nameEnd)
        if (text.getOrNull(at) == '<') {
            var depth = 0
            while (at < text.length) {
                val c = text[at]
                if (c == '<') depth++ else if (c == '>') { depth--; if (depth == 0) { at++; break } } else if (c == ';' || c == '{' || c == '\n') return null
                at++
            }
            at = skipSpace(text, at)
        }
        if (text.getOrNull(at) != '(') return null
        at++
        val arguments = ArrayList<Argument>()
        var start = at
        var depth = 0
        while (at < text.length) {
            val c = text[at]
            when {
                c == '"' || c == '\'' -> at = endOfQuoted(text, at)
                c == '/' && text.getOrNull(at + 1) == '/' -> at = text.indexOf('\n', at).let { if (it < 0) text.length else it } - 1
                c == '/' && text.getOrNull(at + 1) == '*' -> at = text.indexOf("*/", at + 2).let { if (it < 0) text.length else it + 1 }
                c == '(' || c == '[' || c == '{' -> depth++
                c == ')' || c == ']' || c == '}' -> {
                    if (depth == 0) {
                        add(text, start, at, arguments)
                        return arguments
                    }
                    depth--
                }
                c == ',' && depth == 0 -> { add(text, start, at, arguments); start = at + 1 }
            }
            at++
        }
        return null                                                    // the call is not closed
    }

    private fun add(text: String, from: Int, to: Int, into: MutableList<Argument>) {
        var start = from
        while (start < to && text[start].isWhitespace()) start++
        var end = to
        while (end > start && text[end - 1].isWhitespace()) end--
        if (end > start) into.add(Argument(start, text.substring(start, end)))
    }

    private fun skipSpace(text: String, from: Int): Int {
        var at = from
        while (at < text.length && (text[at] == ' ' || text[at] == '\t')) at++
        return at
    }

    /** The index of the quote that closes the text or character starting at `at` (the last index when it is not closed). */
    private fun endOfQuoted(text: String, at: Int): Int {
        val quote = text[at]
        var i = at + 1
        while (i < text.length) {
            if (text[i] == '\\') i++ else if (text[i] == quote || text[i] == '\n') return i
            i++
        }
        return text.length - 1
    }
}
