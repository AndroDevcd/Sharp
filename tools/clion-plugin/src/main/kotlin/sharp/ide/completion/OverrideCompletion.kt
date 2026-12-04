/*
 * OverrideCompletion - the functions a class can override, offered while a member is typed. No platform object in here.
 *
 * WHAT THIS IS FOR
 *   As in Android Studio: in a class body, where a member can start, the first letters of a function
 *   the class can override list it - `override def now_ms() : _int64 {...}`, with the interface or class
 *   that declares it on the right - and choosing it writes the whole member, the caret on the empty line
 *   of its body:
 *
 *       class fixed_clock : clock {           class fixed_clock : clock {
 *           now|                       ->         override def now_ms() : _int64 {
 *       }                                             |
 *                                                 }
 *                                             }
 *
 *   What is offered is ImplementMembers.overridable (the compiler's rule: what has no body above, or is
 *   an `override` itself, and is not static, native or generic), less what the class writes already - in
 *   the index, and in the text typed since the last run (name and number of parameters, as there).
 *
 *     siteAt   is the caret where a member of a class starts? `now|`, `public now|`, `override now|`,
 *              `def now|`, `override def now|` directly in the body of a `class` (not of an interface,
 *              not in a function, not after `static` or another word that cannot go with `override`)
 *     offered  the items
 *     plan     the text that replaces what was typed: the words already typed are kept - after `def `
 *              only `override ` is put in front of it, after `override ` only `def ` follows it
 */
package sharp.ide.completion

import sharp.ide.editor.FileView
import sharp.ide.index.ClassInfo
import sharp.ide.index.RunIndex
import sharp.ide.lexer.CodeTokens
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.lexer.Tok
import sharp.ide.members.ImplementMembers

/**
 * A place where an override can be written: the class's name (as the text has it), whether `def` or
 * `override` are typed already, and the `name/count` keys of the functions the class's body writes now.
 */
class OverrideSite(val className: String, val typedDef: Boolean, val typedOverride: Boolean, val writtenNow: Set<String>)

/** What choosing an override writes: `change` replaces from the typed words to the end of the name; the caret goes to `caret`. */
class OverridePlan(val change: TextChange, val caret: Int)

object OverrideCompletion {
    private const val INDENT = "    "

    /**
     * Above every other name in a class body: this is what the person came for. What the class OWES - declared
     * without a body in an interface or in a class above it (Sharp's abstract class: no keyword, a function
     * without a body is enough) - first; then what it may write again (an `override` further up).
     */
    const val OWED_PRIORITY = 96
    const val PRIORITY = 94

    /** What `_object_` gives every class (`to_string`, `hash_code`, `guid`): offered, but below everything else, as on a dot. */
    const val OBJECT_PRIORITY = 30

    /** The words that may stand before `def` of an override (compiler/doc/grammar.md: access, then `override`). */
    private val accessWords = setOf("public", "private", "protected")

    /** The site at `prefixStart` (where the name being typed starts); null when no override can be written there. */
    fun siteAt(tokens: CodeTokens, prefixStart: Int): OverrideSite? {
        val code = tokens.code
        val end = code.indexOfLast { it.end <= prefixStart } + 1
        // the words typed in front of the name: [access] [override] [def]
        var i = end - 1
        var typedDef = false
        var typedOverride = false
        if (i >= 0 && code[i].isKeyword("def")) { typedDef = true; i-- }
        if (i >= 0 && code[i].isKeyword("override")) { typedOverride = true; i-- }
        if (i >= 0 && accessWords.any { code[i].isKeyword(it) }) i--
        // what stands before them must end a member, or open the body
        val last = code.getOrNull(i)
        if (last != null && last.type != SharpTokenKinds.LBRACE && last.type != SharpTokenKinds.RBRACE && last.type != SharpTokenKinds.SEMICOLON) return null
        val open = openBraceAround(code, end) ?: return null
        val name = classNameOf(code, open) ?: return null
        return OverrideSite(name, typedDef, typedOverride, writtenIn(code, open))
    }

    /** The items at `site`; empty when the class is not in the index (it is new since the last run). */
    fun offered(view: FileView, site: OverrideSite, place: ClassInfo?): List<Candidate> {
        val c = place?.takeIf { it.name == site.className && it.kind == "class" }
            ?: view.index.allClasses.firstOrNull { it.file == view.file && it.name == site.className && it.kind == "class" }
            ?: return emptyList()
        return ImplementMembers.overridable(view, c, site.writtenNow).map { m ->
            Candidate(
                m.name, CandidateKind.METHOD, m.askedBy, null,
                when {
                    m.askedById == RunIndex.OBJECT_CLASS -> OBJECT_PRIORITY
                    m.owed -> OWED_PRIORITY
                    else -> PRIORITY
                },
                insertion = Insertion.OVERRIDE,
                writes = m.signature,
                shownAs = "override def " + m.signature + " {...}",
            )
        }
    }

    /**
     * The member written for `signature` when the name typed (or put in by the list) is `[from, to)` of `text`.
     * `def` and `override` typed in front of it are kept; the body is opened one step in from the line's indent.
     */
    fun plan(text: CharSequence, from: Int, to: Int, signature: String): OverridePlan {
        val lineStart = lastLineStart(text, from)
        var at = lineStart
        while (at < from && (text[at] == ' ' || text[at] == '\t')) at++
        val indent = text.subSequence(lineStart, at).toString()

        // the words between the indent and the name
        val words = Regex("[A-Za-z_]+").findAll(text.subSequence(at, from)).toList()
        val defWord = words.lastOrNull()?.takeIf { it.value == "def" }
        val beforeDef = if (defWord != null) words.dropLast(1) else words
        val hasOverride = beforeDef.lastOrNull()?.value == "override"

        val start: Int
        val head: String
        when {
            defWord != null && hasOverride -> { start = from; head = "" }
            defWord != null -> { start = at + defWord.range.first; head = "override def " }
            hasOverride -> { start = from; head = "def " }
            else -> { start = from; head = "override def " }
        }
        val opening = head + signature + " {\n" + indent + INDENT
        val written = opening + "\n" + indent + "}"
        return OverridePlan(TextChange(start, to, written), start + opening.length)
    }

    // ------------------------------------------------------------------ the text around the caret

    private fun lastLineStart(text: CharSequence, offset: Int): Int {
        var i = offset
        while (i > 0 && text[i - 1] != '\n') i--
        return i
    }

    /** The index in `code` of the innermost `{` not closed before token `end`; null when there is none. */
    private fun openBraceAround(code: List<Tok>, end: Int): Int? {
        var depth = 0
        for (i in end - 1 downTo 0) {
            when (code[i].type) {
                SharpTokenKinds.RBRACE -> depth++
                SharpTokenKinds.LBRACE -> if (depth == 0) return i else depth--
            }
        }
        return null
    }

    /**
     * The name of the class whose body the `{` at `open` opens: the declaration in front of it (back to the
     * previous `;` or brace) starts with `class`, after its modifiers. Null for an interface, a function, a
     * block - anything else.
     */
    private fun classNameOf(code: List<Tok>, open: Int): String? {
        var i = open - 1
        while (i >= 0 && code[i].type != SharpTokenKinds.SEMICOLON && code[i].type != SharpTokenKinds.LBRACE && code[i].type != SharpTokenKinds.RBRACE) i--
        val header = code.subList(i + 1, open)
        val classWord = header.indexOfFirst { it.isKeyword("class") }
        if (classWord < 0) return null
        // only modifiers in front of `class` (no `def f() { class ...`: that `{` was the function's)
        if (header.take(classWord).any { !it.text.all { ch -> ch.isLetter() } }) return null
        return header.getOrNull(classWord + 1)?.takeIf { it.isIdentifier }?.text
    }

    /** The `name/count` keys of the functions written directly in the body opened at `open` (to its `}` or the end). */
    private fun writtenIn(code: List<Tok>, open: Int): Set<String> {
        val keys = HashSet<String>()
        var depth = 0
        var i = open + 1
        while (i < code.size) {
            val t = code[i]
            when {
                t.type == SharpTokenKinds.LBRACE -> depth++
                t.type == SharpTokenKinds.RBRACE -> { if (depth == 0) break; depth-- }
                depth == 0 && t.isKeyword("def") -> {
                    val name = code.getOrNull(i + 1)
                    if (name != null && name.isIdentifier && code.getOrNull(i + 2)?.type == SharpTokenKinds.LPAREN) {
                        parameterCount(code, i + 2)?.let { keys.add(ImplementMembers.keyOf(name.text, it)) }
                    }
                }
            }
            i++
        }
        return keys
    }

    /** The number of parameters in the list that opens at `open`: commas outside inner brackets, plus one; null when it never closes. */
    private fun parameterCount(code: List<Tok>, open: Int): Int? {
        var depth = 0
        var commas = 0
        var any = false
        for (i in open + 1 until code.size) {
            val t = code[i]
            when {
                t.type == SharpTokenKinds.LPAREN || t.isMark("<") || t.type == SharpTokenKinds.LBRACKET -> depth++
                t.type == SharpTokenKinds.RPAREN && depth == 0 -> return if (any) commas + 1 else 0
                t.type == SharpTokenKinds.RPAREN || t.isMark(">") || t.type == SharpTokenKinds.RBRACKET -> depth--
                t.isMark(">>") -> depth -= 2
                t.type == SharpTokenKinds.COMMA && depth == 0 -> commas++
                t.type == SharpTokenKinds.LBRACE || t.type == SharpTokenKinds.SEMICOLON -> return null
            }
            any = true
        }
        return null
    }
}
