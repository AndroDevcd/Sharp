/*
 * THE TESTS A FILE DECLARES, AND WHAT OF THEM CAN BE RUN
 *
 * Tests are declarations (compiler/doc/tests.md), in any file of a program - the tests folder is
 * the standard place:
 *
 *     mod shop.basket_tests;                    <- all tests of this file: one -test-only per group at its top
 *
 *     tests "basket" {                          <- the group `basket`
 *         before_each { b = new basket(); }
 *         test "a new basket is empty" { }      <- one test: `basket > a new basket is empty`
 *         tests "three_things" { }              <- a group inside a group: `basket.three_things`
 *     }
 *     tests "ui.login" { }                      <- a dotted name: the group `login` inside `ui` (declared elsewhere)
 *     test "prices are never negative" { }      <- a loose test: the file's own group, `basket_tests`
 *
 * Each of them gets a green arrow in the gutter (SharpTestGutter.kt). "Run one of them" is the
 * filter the tests are started with (std.testing's `-test-only`): a group's FULL name - its
 * parents' names and its own joined by dots - or `group > test`.
 *
 * The same reading gives the group-name help (SharpTestGroups.kt): which groups a file declares,
 * by full name, with the place of each name, and what is being typed where.
 *
 * It is found in the TEXT - the compiler is not asked: the arrows and the help must be there while
 * the code is typed. The tokens (the lexer the highlighter uses: `tests` and `test` in front of a
 * text are words of the language there, SharpBuiltInWords) and the braces are followed. A name made
 * while the program runs (`test "adds $n"`, in a loop) cannot be named beforehand: it gets no arrow.
 * A declaration where none may stand (in a function, in a test) is the compiler's to report; here it
 * is nothing.
 *
 * No IDE classes here: SharpTestTargetsTest asks it directly.
 */
package sharp.ide.testing

import sharp.ide.lexer.CodeTokens
import sharp.ide.lexer.SharpBuiltInWords
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.lexer.Tok

/** FILE: every group at the top of a file; GROUP: a group; TEST: a test. */
enum class TestTargetKind { FILE, GROUP, TEST }

/** Something that can be run: where its word starts in the text, what it is called, and the filters that run it. */
data class TestTarget(val offset: Int, val kind: TestTargetKind, val title: String, val filters: List<String>)

/** What a group is: at the top of a file (another file may name it as a parent), inside a group, or a file's loose tests. */
enum class GroupKind { TOP, NESTED, FILE }

/**
 * A group a file declares. `nameStart`/`nameEnd` is its name's text, quotes included; for a file's
 * group of loose tests, the name of its first loose test. `wordOffset` is where `tests` stands (`test`).
 */
data class DeclaredGroup(val fullName: String, val kind: GroupKind, val wordOffset: Int, val nameStart: Int, val nameEnd: Int)

/** A test whose name is written out: `group > name`. */
data class DeclaredTest(val group: String, val name: String, val wordOffset: Int, val nameStart: Int, val nameEnd: Int) {
    val fullName: String get() = group + SharpTestTargets.INSIDE + name
}

/** A row of a file's tree of tests (the Structure view): a group with what is in it, or a test. */
class TestOutline(val label: String, val isGroup: Boolean, val offset: Int, val children: List<TestOutline>)

/** Where a block is, and what it is: a group's body, or anything else (a test, a function, a class, a loop ...). */
class BlockSpan(val from: Int, val to: Int, val group: DeclaredGroup?)

/**
 * The name after a `tests` / `test` word, as it is being typed or as it stands: from the opening quote
 * to the end of the string. `name` is the text it stands for, null for a name made while the program
 * runs. `atTop`: the word stands at the top of the file; `inGroup`: directly in a group's block.
 */
class NameSite(
    val isGroup: Boolean,
    val wordOffset: Int,
    val quote: Int,
    val end: Int,
    val closed: Boolean,
    val name: String?,
    val atTop: Boolean,
    val inGroup: DeclaredGroup?,
)

/** Everything one file says about its tests. */
class FileTests(
    val fileGroup: String,
    val groups: List<DeclaredGroup>,
    val tests: List<DeclaredTest>,
    val outline: List<TestOutline>,
    val blocks: List<BlockSpan>,
    val nameSites: List<NameSite>,
    /** Where the module's name starts after `mod` (the arrow for "all tests of this file"); -1 when there is no `mod` line. */
    val moduleNameOffset: Int,
) {
    /** The groups at the top of the file and its group of loose tests: what "all tests of this file" runs. */
    val roots: List<String> get() = groups.filter { it.kind != GroupKind.NESTED }.map { it.fullName }

    val hasDeclarations: Boolean get() = groups.isNotEmpty() || tests.isNotEmpty()

    /** Where the caret stands: at the top of the file, directly in a group (that group), or in some other block. */
    fun placeAt(offset: Int): Place {
        val inner = blocks.filter { offset > it.from && offset <= it.to }.maxByOrNull { it.from } ?: return Place.TOP
        return if (inner.group != null) Place.GROUP else Place.OTHER
    }

    enum class Place { TOP, GROUP, OTHER }
}

object SharpTestTargets {
    /** Between a group and a test in a filter and in what is shown: `basket > a new basket is empty`. */
    const val INSIDE = " > "

    /** Everything in the file that can be run, in the order it is written. `fileName` names the group of its loose tests. */
    fun of(text: CharSequence, fileName: String = ""): List<TestTarget> = targetsOf(scan(text, fileName), fileName)

    /** The targets of a file already read. */
    fun targetsOf(file: FileTests, fileName: String): List<TestTarget> {
        val found = ArrayList<TestTarget>()
        for (group in file.groups) {
            if (group.kind == GroupKind.FILE) continue
            found += TestTarget(group.wordOffset, TestTargetKind.GROUP, group.fullName, listOf(group.fullName))
        }
        for (test in file.tests) found += TestTarget(test.wordOffset, TestTargetKind.TEST, test.name, listOf(test.fullName))
        val roots = file.roots
        if (roots.isNotEmpty() && file.moduleNameOffset >= 0) {
            found += TestTarget(file.moduleNameOffset, TestTargetKind.FILE, fileName.ifEmpty { "this file" }, roots)
        }
        return found.sortedBy { it.offset }
    }

    /** What can be run at this offset: the target whose word starts there. */
    fun at(text: CharSequence, offset: Int, fileName: String = ""): TestTarget? = of(text, fileName).firstOrNull { it.offset == offset }

    /** Reads the declarations of a file. */
    fun scan(text: CharSequence, fileName: String = ""): FileTests {
        val code = CodeTokens.scan(text).code
        val fileGroupName = defaultGroupName(fileName)
        val groups = ArrayList<DeclaredGroup>()
        val tests = ArrayList<DeclaredTest>()
        val sites = ArrayList<NameSite>()
        val spans = ArrayList<BlockSpan>()

        class Row(val label: String, val isGroup: Boolean, val offset: Int) { val children = ArrayList<Row>() }
        val outline = ArrayList<Row>()
        var fileGroup: DeclaredGroup? = null
        var fileRow: Row? = null

        class Open(val from: Int, val group: DeclaredGroup?, val row: Row?)
        val open = ArrayList<Open>()
        var pendingGroup: DeclaredGroup? = null           // a declaration whose `{` comes next
        var pendingRow: Row? = null
        var moduleName = -1

        var i = 0
        while (i < code.size) {
            val token = code[i]
            when {
                token.isKeyword("mod") && moduleName < 0 && open.isEmpty() && i + 1 < code.size && code[i + 1].isIdentifier ->
                    moduleName = code[i + 1].start

                token.type == SharpTokenKinds.LBRACE -> {
                    open += Open(token.start, pendingGroup, pendingRow)
                    pendingGroup = null
                    pendingRow = null
                }
                token.type == SharpTokenKinds.RBRACE -> {
                    val closed = open.removeLastOrNull()
                    if (closed != null) spans += BlockSpan(closed.from, token.start, closed.group)
                }

                token.type == SharpTokenKinds.CONTEXT_KEYWORD && (token.text == "tests" || token.text == "test") -> {
                    val name = nameAfter(code, i + 1)
                    if (name != null) {
                        val holder = open.lastOrNull()
                        val atTop = open.isEmpty()
                        val inGroup = holder?.group
                        sites += NameSite(token.text == "tests", token.start, name.start, name.end, name.closed, name.text, atTop, inGroup)
                        val braced = name.next < code.size && code[name.next].type == SharpTokenKinds.LBRACE
                        if (braced) {
                            if (token.text == "tests") {
                                val full = when {
                                    name.text == null || name.text.isEmpty() -> null
                                    atTop -> name.text
                                    inGroup != null -> inGroup.fullName + "." + name.text
                                    else -> null
                                }
                                if (full != null) {
                                    val made = DeclaredGroup(full, if (atTop) GroupKind.TOP else GroupKind.NESTED, token.start, name.start, name.end)
                                    groups += made
                                    val row = Row(full, true, token.start)
                                    if (atTop) outline += row else holder!!.row?.children?.add(row)
                                    pendingGroup = made
                                    pendingRow = row
                                }
                            } else if (name.text != null && (atTop || inGroup != null)) {
                                val group = if (atTop) {
                                    if (fileGroup == null) {
                                        fileGroup = DeclaredGroup(fileGroupName, GroupKind.FILE, token.start, name.start, name.end)
                                        groups += fileGroup!!
                                        fileRow = Row(fileGroupName, true, token.start).also { outline += it }
                                    }
                                    fileGroupName
                                } else {
                                    inGroup!!.fullName
                                }
                                val made = DeclaredTest(group, name.text, token.start, name.start, name.end)
                                tests += made
                                val row = Row(made.fullName, false, token.start)
                                if (atTop) fileRow!!.children.add(row) else holder!!.row?.children?.add(row)
                            }
                            i = name.next - 1                  // the `{` is read next
                        }
                    }
                }
            }
            i++
        }
        // blocks still open where the text ends (it is being typed): they run to its end
        for (o in open) spans += BlockSpan(o.from, text.length, o.group)

        fun freeze(row: Row): TestOutline = TestOutline(row.label, row.isGroup, row.offset, row.children.map { freeze(it) })
        return FileTests(fileGroupName, groups, tests, outline.map { freeze(it) }, spans, sites, moduleName)
    }

    /**
     * The group of a file's loose tests: the file's name without `.sharp`, every run of signs that
     * cannot be in a group's name made one `_` (`sign-up.sharp` -> sign_up) - the compiler's
     * default_group_name (frontend/syntax/parser/parse_tests.sharp).
     */
    fun defaultGroupName(fileName: String): String {
        var name = fileName.replace('\\', '/').substringAfterLast('/')
        if (name.length > 6 && name.endsWith(".sharp")) name = name.dropLast(6)
        if (name.isEmpty()) return "group"
        return asGroupName(name)
    }

    /** The nearest name of one word: `a view model` -> a_view_model (std.testing's test_run.as_group_name). */
    fun asGroupName(written: String): String {
        val out = StringBuilder()
        var gap = false
        for (c in written) {
            if (isGroupNameSign(c)) {
                if (gap && out.isNotEmpty()) out.append('_')
                gap = false
                out.append(c)
            } else {
                gap = true
            }
        }
        return if (out.isEmpty()) "group" else out.toString()
    }

    fun isGroupNameSign(c: Char): Boolean = c == '_' || c in 'a'..'z' || c in 'A'..'Z' || c in '0'..'9'

    /** Is this a group's name as the compiler takes it at the top of a file: words of [A-Za-z0-9_] joined by single dots? */
    fun isDottedGroupName(name: String): Boolean =
        name.isNotEmpty() && name.split('.').all { part -> part.isNotEmpty() && part.all { isGroupNameSign(it) } }

    /** `ui.login.errors` -> `ui.login`; null for a name without a dot. */
    fun parentOf(fullName: String): String? = fullName.lastIndexOf('.').takeIf { it > 0 }?.let { fullName.substring(0, it) }

    /**
     * The parts of a dotted name at the top of a file, each with the full name it ends and where it
     * stands in the text: `"ui.login"` -> (ui, [1, 3)), (ui.login, [4, 9)). Empty when the name holds an
     * escape (then the text does not show the name sign by sign).
     */
    fun partsOf(text: CharSequence, group: DeclaredGroup): List<Pair<String, IntRange>> {
        if (group.kind != GroupKind.TOP || group.nameEnd - group.nameStart < 2) return emptyList()
        val written = text.subSequence(group.nameStart + 1, group.nameEnd - 1).toString()
        if (written != group.fullName) return emptyList()
        val parts = ArrayList<Pair<String, IntRange>>()
        var from = 0
        for (k in 0..written.length) {
            if (k == written.length || written[k] == '.') {
                parts += written.substring(0, k) to (group.nameStart + 1 + from until group.nameStart + 1 + k)
                from = k + 1
            }
        }
        return parts
    }

    // ---------------------------------------------------------------- the name after the word

    private class NameRead(val text: String?, val start: Int, val end: Int, val closed: Boolean, val next: Int)

    /**
     * The string that starts at `code[from]`: the text it stands for (null when a value is put into it,
     * `${...}` or `$name`), where it starts and ends, whether its closing quote is there, and the index
     * of the token after it. The lexer cuts a string into pieces: the opening quote with text, escapes,
     * text, the closing quote.
     */
    private fun nameAfter(code: List<Tok>, from: Int): NameRead? {
        val first = code.getOrNull(from) ?: return null
        if (first.type != SharpTokenKinds.STRING_TEXT || !first.text.startsWith("\"")) return null
        val decoded = StringBuilder()
        var computed = false
        var depth = 0
        var end = first.end
        var closed = false
        var j = from
        while (j < code.size) {
            val t = code[j]
            if (depth > 0) {
                if (t.type == SharpTokenKinds.INTERP_OPEN) depth++ else if (t.type == SharpTokenKinds.INTERP_CLOSE) depth--
                end = t.end
                j++
                continue
            }
            if (closed) break
            // the pieces of a string touch: a gap means the string ended (on its line, unclosed) before this token
            if (j != from && t.start != end) break
            when (t.type) {
                SharpTokenKinds.INTERP_OPEN -> { computed = true; depth++ }
                SharpTokenKinds.INTERP_NAME -> computed = true
                SharpTokenKinds.STRING_ESCAPE -> decoded.append(when (val escaped = t.text.drop(1)) { "n" -> "\n"; "t" -> "\t"; else -> escaped })
                SharpTokenKinds.STRING_TEXT -> {
                    decoded.append(t.text)
                    // the piece with the closing quote: a quote at its end that is not the opening one alone
                    if (t.text.endsWith("\"") && (j != from || t.text.length >= 2)) closed = true
                }
                else -> break
            }
            end = t.end
            j++
        }
        val raw = decoded.toString()
        val text = if (computed) null else raw.substring(1, if (closed) raw.length - 1 else raw.length)
        return NameRead(text, first.start, end, closed, j)
    }

    /** The four set-up words (`before_each { }` ...): words of a group only. */
    val hookWords: Set<String> get() = SharpBuiltInWords.hookWords
}
