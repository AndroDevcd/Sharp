package sharp.ide.lexer

import com.intellij.psi.tree.IElementType

/**
 * WORDS THAT ARE NOT KEYWORDS BUT READ LIKE PART OF THE LANGUAGE
 *
 * A keyword is a word the compiler's lexer reserves (SharpKeywords). These are
 * ordinary names - a program may have a variable called `test` - that mean
 * something special only WHERE THEY STAND:
 *
 *   built-in calls   `mock<note_store>()`, `subject<car>("red")` - the compiler
 *                    writes classes for them (compiler/backend/stand_ins/
 *                    stand_ins.sharp). Only the word directly
 *                    followed by `<name>(` counts, and not after `new`:
 *                    `class x base mock`, a variable named mock and a class of
 *                    the program named subject (`new subject<int>()`) stay
 *                    plain names - exactly where the compiler reads them so.
 *
 *   testing words    the vocabulary of std.testing: `expect(x)`, `given { }`,
 *                    `verify { }`, `provide<t>() { }`, `mocked<t>(subject)` ...
 *                    They count when they are CALLED - followed by `(`, `<` or
 *                    `{` - and are not a member (`x.verify(...)`) and not being
 *                    declared (`def verify(...)`).
 *
 *   test declarations  `tests "basket" { }`, `test "is empty" { }`: words of the
 *                    language only directly in front of a text (compiler/doc/tests.md),
 *                    like `extern`; the four set-up words `before_all`, `before_each`,
 *                    `after_each`, `after_all` directly in front of a `{`. So
 *                    `test(index)`, `tests := ...`, `options.tests` stay plain names.
 *
 *   C types          the names std.c gives C's types: `c_int`, `c_float`, `c_size` ...
 *                    They count wherever they are not a member (`x.c_int`).
 *                    `pointer` is too good a name for a variable to take away, so
 *                    it counts only where a TYPE stands: after a `:` or `as`, and
 *                    inside the brackets of a function type, `(pointer, pointer)(c_int)`.
 *
 *   extern           `extern "sdl" { ... }` - a word only in front of a library's
 *                    name (a text), exactly as the compiler reads it.
 *
 *   scope blocks     `with(value) as name { }` and `apply(value) { }`: words only
 *                    in those shapes (scopeWords, below).
 *
 * So the colour says "this is the framework speaking" without taking any name
 * away from the programmer. The lexer asks `kindAt` for every word that is not
 * a keyword.
 */
object SharpBuiltInWords {
    private val builtInCalls = setOf("mock", "subject")

    private val testingWords = setOf(
        "fail_test",
        "expect", "expect_true", "expect_false", "expect_same", "expect_null", "expect_not_null", "expect_throws",
        "given", "verify", "verify_nothing_else", "verify_order", "provide", "any_text", "any_number",
        "replaceable", "mocked",
    )

    /** the C types of std.c (stdlib/std/c/types.sharp): a type wherever they stand */
    private val cTypes = setOf(
        "c_char", "c_uchar", "c_short", "c_ushort", "c_int", "c_uint", "c_longlong", "c_ulonglong",
        "c_long", "c_ulong", "c_size", "c_ssize", "c_float", "c_double",
    )

    /** `tests "group" { }` and `test "name" { }`: declarations, in front of a text */
    private val declarationWords = setOf("tests", "test")

    /** the set-up of a group: declarations in front of a `{` */
    val hookWords: Set<String> = setOf("before_all", "before_each", "after_each", "after_all")

    /**
     * The two scope blocks (compiler/frontend/syntax/parser/parse_expressions.sharp, scope_block_follows):
     *
     *      with(find_car("ABCD")) as car { car.wheels = 8; } else { ... }
     *      apply(new car()) { wheels = 4; }
     *
     * Neither word is reserved - `statement.with(7)` and a function named `apply` are ordinary - so each
     * counts only in its shape: `with ( ... ) as`, and `apply ( ... ) {`.
     */
    val scopeWords: Set<String> = setOf("with", "apply")

    /** every word of the groups (for tests, and for the colour settings page) */
    val all: Set<String> get() = builtInCalls + testingWords + cTypes + declarationWords + hookWords + scopeWords + setOf("pointer", "extern", "c_bytes")

    /** how far the `)` of a scope block is looked for: a value longer than this is not written in one piece */
    private const val SCOPE_VALUE_MOST = 4000

    /** `with ( ... ) as` and `apply ( ... ) {`: the word of a scope block where it is one; else null */
    private fun scopeWordAt(word: String, buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): IElementType? {
        var before = start - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        // a member (`statement.with(7)`), or the word being declared (`def apply(...)`): a plain name
        if (before >= 0 && buffer[before] == '.') return null
        if (before >= 2 && buffer.subSequence(before - 2, before + 1).toString() == "def" &&
            (before - 3 < 0 || !isNameChar(buffer[before - 3]))
        ) return null

        var at = skipSpaceAndComments(buffer, end, bufferEnd)
        if (at >= bufferEnd || buffer[at] != '(') return null
        // the `)` that closes the `(`
        val stop = minOf(bufferEnd, at + SCOPE_VALUE_MOST)
        var depth = 0
        while (at < stop) {
            val c = buffer[at]
            if (c == '(') depth++
            if (c == ')' && --depth == 0) break
            at++
        }
        if (at >= stop) return null
        at = skipSpaceAndComments(buffer, at + 1, bufferEnd)
        if (word == "apply") return if (at < bufferEnd && buffer[at] == '{') SharpTokenKinds.CONTEXT_KEYWORD else null
        val asFollows = at + 1 < bufferEnd && buffer[at] == 'a' && buffer[at + 1] == 's' &&
            (at + 2 >= bufferEnd || !isNameChar(buffer[at + 2]))
        return if (asFollows) SharpTokenKinds.CONTEXT_KEYWORD else null
    }

    /** `tests "x"`, `test "x"`, `before_each {`: the word of a test declaration where it is one; else null */
    private fun declarationWordAt(word: String, buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): IElementType? {
        var before = start - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        if (before >= 0 && buffer[before] == '.') return null
        // (the compiler reads tokens: the name, or the `{` of a set-up block, may stand on the next line or after a comment)
        val after = skipSpaceAndComments(buffer, end, bufferEnd)
        if (word in declarationWords) return if (after < bufferEnd && buffer[after] == '"') SharpTokenKinds.CONTEXT_KEYWORD else null
        return if (after < bufferEnd && buffer[after] == '{') SharpTokenKinds.CONTEXT_KEYWORD else null
    }

    /** The first position at or after `from` that is not white space or a comment (`// ...`, `/* ... */`). */
    fun skipSpaceAndComments(buffer: CharSequence, from: Int, bufferEnd: Int): Int {
        var at = from
        while (at < bufferEnd) {
            val c = buffer[at]
            if (c.isWhitespace()) {
                at++
            } else if (c == '/' && at + 1 < bufferEnd && buffer[at + 1] == '/') {
                while (at < bufferEnd && buffer[at] != '\n') at++
            } else if (c == '/' && at + 1 < bufferEnd && buffer[at + 1] == '*') {
                at += 2
                while (at < bufferEnd && !(buffer[at] == '*' && at + 1 < bufferEnd && buffer[at + 1] == '/')) at++
                at = minOf(bufferEnd, at + 2)
            } else {
                break
            }
        }
        return at
    }

    /** `extern`, `pointer` and the C types, where they mean what std.c means by them; else null */
    private fun cWordAt(word: String, buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): IElementType? {
        if (word != "extern" && word != "pointer" && word != "c_bytes" && word !in cTypes) return null
        var after = end
        while (after < bufferEnd && (buffer[after] == ' ' || buffer[after] == '\t')) after++
        val next = if (after < bufferEnd) buffer[after] else '\u0000'
        var before = start - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        val previous = if (before >= 0) buffer[before] else '\u0000'

        if (word == "extern") return if (next == '"') SharpTokenKinds.CONTEXT_KEYWORD else null
        if (previous == '.') return null
        // `static const c_bytes : long = 16;` in a struct class: the size C has for it (std/c/struct.sharp)
        if (word == "c_bytes") return if (next == ':') SharpTokenKinds.CONTEXT_KEYWORD else null
        if (word in cTypes) return SharpTokenKinds.C_TYPE

        // `pointer`: only where a type stands
        if (previous == ':') return SharpTokenKinds.C_TYPE
        if (before >= 1 && buffer[before] == 's' && buffer[before - 1] == 'a' && (before - 2 < 0 || !isNameChar(buffer[before - 2]))) {
            return SharpTokenKinds.C_TYPE                                   // alias long as pointer, x as pointer
        }
        // one of the types of a function type, `(pointer, pointer)(c_int)` - and not an argument of a call, `free(pointer)`
        if ((previous == '(' || previous == ',') && (next == ',' || next == ')')) {
            return if (bracketOpensAType(buffer, before)) SharpTokenKinds.C_TYPE else null
        }
        return null
    }

    /**
     * Is the bracket around position `from` the bracket of a function TYPE? A call's bracket
     * stands right after a name (`free(`); a type's after a `:`, a `,`, another bracket or nothing.
     */
    private fun bracketOpensAType(buffer: CharSequence, from: Int): Boolean {
        var at = from
        var depth = 0
        while (at >= 0 && buffer[at] != ';' && buffer[at] != '{' && buffer[at] != '}') {
            val c = buffer[at]
            if (c == ')') depth++
            if (c == '(') {
                if (depth == 0) break
                depth--
            }
            at--
        }
        if (at < 0 || buffer[at] != '(') return false
        var before = at - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        return before < 0 || !isNameChar(buffer[before])
    }

    /**
     * Annotations (compiler/doc/annotations.md):
     *
     *     annotation route(path: string) on function      `annotation` in front of a name where a
     *                                                     declaration starts, and `on` in that line
     *     @route("/users")   @std.net#route("/a")         the name after `@` - with its module - where
     *                                                     nothing but white space stands before the `@`
     *                                                     or another annotation does (`base@type` in an
     *                                                     expression is not one)
     *     def user(@path("id") id: long, @body b: t)    ... and in front of a parameter: after `(` or `,`
     *     @slow @flaky(2) annotation slow_network on test what an annotation carries may stand on its line
     */
    private fun annotationWordAt(word: String, buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): IElementType? {
        // ---- the name after `@`: walk back over `module.path#` to the `@`
        var at = start - 1
        while (at >= 0 && (isNameChar(buffer[at]) || buffer[at] == '.' || buffer[at] == '#')) at--
        if (at >= 0 && buffer[at] == '@') {
            var before = at - 1
            while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
            if (before < 0 || buffer[before] == '\n' || buffer[before] == '\r' || buffer[before] == ')' ||
                buffer[before] == '{' || buffer[before] == '}' || buffer[before] == ';' ||
                buffer[before] == '(' || buffer[before] == ','
            ) return SharpTokenKinds.ANNOTATION_NAME
            // `@a @b`: the one before is an annotation without values
            var nameStart = before
            while (nameStart >= 0 && (isNameChar(buffer[nameStart]) || buffer[nameStart] == '.' || buffer[nameStart] == '#')) nameStart--
            if (nameStart >= 0 && nameStart < before && buffer[nameStart] == '@') return SharpTokenKinds.ANNOTATION_NAME
            return null
        }

        if (word != "annotation" && word != "on") return null
        var lineStart = start
        while (lineStart > 0 && buffer[lineStart - 1] != '\n') lineStart--
        var first = lineStart
        while (first < start && (buffer[first] == ' ' || buffer[first] == '\t')) first++
        var after = end
        while (after < bufferEnd && (buffer[after] == ' ' || buffer[after] == '\t')) after++
        val nameFollows = after < bufferEnd && after > end && (buffer[after] == '_' || buffer[after].isLetter())
        // (in front of `annotation` on its line: nothing, or the annotations it carries - `@slow @flaky(2) annotation x`)
        var front = buffer.subSequence(first, start).toString()
        // `on` at the start of a line: the declaration is the line above (the formatter puts a list of
        // several places there - `annotation name(n: string)` / `    on field,` / `       class`)
        if (word == "on" && first == start && lineStart > 0) {
            var above = lineStart - 1
            while (above > 0 && buffer[above - 1] != '\n') above--
            front = buffer.subSequence(above, lineStart - 1).toString().trim() + " "
        }
        if (word == "annotation") return if ((first == start || front.startsWith("@")) && nameFollows) SharpTokenKinds.CONTEXT_KEYWORD else null
        // `on`: in a line that starts with `annotation <name>`, after the name or the `)` of the values
        val declared = front.indexOf("annotation ")
        if (declared < 0 || !nameFollows) return null
        if (declared > 0 && !front.startsWith("@")) return null
        val line = front.substring(declared)
        val trimmed = line.trimEnd()
        return if (trimmed.endsWith(")") || trimmed.matches(Regex("annotation\\s+[A-Za-z_][A-Za-z0-9_]*"))) SharpTokenKinds.CONTEXT_KEYWORD else null
    }

    /**
     * The token kind of the word buffer[start, end), or null when it is a plain
     * name here. `bufferEnd` is where the text being lexed stops.
     */
    fun kindAt(buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): IElementType? {
        val word = buffer.subSequence(start, end).toString()
        annotationWordAt(word, buffer, start, end, bufferEnd)?.let { return it }
        cWordAt(word, buffer, start, end, bufferEnd)?.let { return it }
        if (word in declarationWords || word in hookWords) return declarationWordAt(word, buffer, start, end, bufferEnd)
        if (word in scopeWords) return scopeWordAt(word, buffer, start, end, bufferEnd)
        val isCall = word in builtInCalls
        if (!isCall && word !in testingWords) return null

        // what comes after it (spaces skipped)
        var after = end
        while (after < bufferEnd && (buffer[after] == ' ' || buffer[after] == '\t')) after++
        val next = if (after < bufferEnd) buffer[after] else '\u0000'

        // what comes before it (spaces skipped): a member, or a declaration, is a plain name
        var before = start - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        if (before >= 0 && buffer[before] == '.') return null
        if (before >= 2 && buffer.subSequence(before - 2, before + 1).toString() == "def" &&
            (before - 3 < 0 || !isNameChar(buffer[before - 3]))
        ) return null

        if (isCall) {
            // `mock<name>(` and nothing else: the `<` must touch the word, and it is not a class being made
            return if (isBuiltInCallAt(buffer, start, end, bufferEnd)) SharpTokenKinds.BUILT_IN_CALL else null
        }
        return if (next == '(' || next == '<' || next == '{') SharpTokenKinds.TESTING_WORD else null
    }

    /**
     * Does `word<name>(` stand here, and not behind `new`? That is what the compiler takes for the
     * built-in (find_stand_in_asks, backend/stand_ins): `new subject<int>()` makes a class of the program.
     * The name may have its module in front (`shop#gateway`) and type arguments of its own
     * (`store<order>`).
     */
    private fun isBuiltInCallAt(buffer: CharSequence, start: Int, end: Int, bufferEnd: Int): Boolean {
        if (end >= bufferEnd || buffer[end] != '<') return false
        var at = end + 1
        while (at < bufferEnd && (buffer[at] == ' ' || buffer[at] == '\t')) at++
        val nameFrom = at
        while (at < bufferEnd && (isNameChar(buffer[at]) || buffer[at] == '.' || buffer[at] == '#')) at++
        if (at == nameFrom) return false
        if (at < bufferEnd && buffer[at] == '<') {
            // the type arguments of the name itself, up to the `>` that closes them
            var depth = 0
            while (at < bufferEnd) {
                val c = buffer[at]
                if (c == ';' || c == '{' || c == '}' || c == '\n') return false
                if (c == '<') depth++
                at++
                if (c == '>' && --depth == 0) break
            }
        }
        while (at < bufferEnd && (buffer[at] == ' ' || buffer[at] == '\t')) at++
        if (at >= bufferEnd || buffer[at] != '>') return false
        at++
        while (at < bufferEnd && (buffer[at] == ' ' || buffer[at] == '\t')) at++
        if (at >= bufferEnd || buffer[at] != '(') return false

        var before = start - 1
        while (before >= 0 && (buffer[before] == ' ' || buffer[before] == '\t')) before--
        val afterNew = before >= 2 && buffer.subSequence(before - 2, before + 1).toString() == "new" &&
            (before - 3 < 0 || !isNameChar(buffer[before - 3]))
        return !afterNew
    }

    private fun isNameChar(c: Char) = c == '_' || c in 'a'..'z' || c in 'A'..'Z' || c in '0'..'9'
}
