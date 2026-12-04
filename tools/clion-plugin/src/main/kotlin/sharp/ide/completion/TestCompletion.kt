/*
 * TestCompletion - completion for tests written as declarations. No platform object in here.
 *
 * WHAT THIS IS FOR
 *   Two places (compiler/doc/tests.md):
 *
 *     the words        at the start of a statement at the top of a file: `tests`, `test`;
 *                      directly in a group: those and the set-up words `before_all`,
 *                      `before_each`, `after_each`, `after_all`. Nowhere else - a test may not
 *                      stand in a function or another test.
 *
 *     a group's name   `tests "ui.|` at the top of a file lists every group of the program whose
 *                      full name starts so, each with its file: a group at the top of a file as a
 *                      parent (`ui.` is written, and the list opens again), a group inside a group
 *                      or a file's loose tests struck out as taken (choosing it writes nothing) -
 *                      a full name is declared once, so a name is never written in whole.
 *                      Inside a group a name is one word, never dotted: nothing is offered there.
 *                      The groups come from SharpTestGroups.
 */
package sharp.ide.completion

import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.testing.FileTests
import sharp.ide.testing.KnownGroup
import sharp.ide.testing.SharpTestTargets
import sharp.ide.testing.TestGroupChecks

object TestCompletion {
    /** What is offered in a group's name: the text typed since the opening quote, and the groups. */
    class GroupNames(val prefix: String, val prefixStart: Int, val offered: List<KnownGroup>)

    /**
     * The groups to offer at `caret` when it stands in the name after `tests`; null when it does not
     * (then the other completion answers). Inside a group's block the answer is an empty list.
     */
    fun groupNamesAt(file: FileTests, caret: Int, path: String, groups: () -> List<KnownGroup>): GroupNames? {
        val site = file.nameSites.firstOrNull { it.isGroup && caret > it.quote && (caret < it.end || (!it.closed && caret <= it.end)) } ?: return null
        val prefixStart = site.quote + 1
        if (!site.atTop) return GroupNames("", prefixStart, emptyList())
        val typed = site.name ?: return GroupNames("", prefixStart, emptyList())
        val prefix = typed.take(caret - prefixStart).takeIf { it.length == caret - prefixStart } ?: return GroupNames("", prefixStart, emptyList())
        return GroupNames(prefix, prefixStart, TestGroupChecks.offered(prefix, groups(), path, site.wordOffset))
    }

    /**
     * Of the groups offered, the ones a new group may be put inside: the groups at the top of a file
     * (offered as `ui.` - a name written in whole is taken, the same name twice). One per name.
     */
    fun parents(offered: List<KnownGroup>): List<KnownGroup> =
        offered.filter { it.kind == sharp.ide.testing.GroupKind.TOP }.distinctBy { it.fullName }

    /** Of the groups offered, the names that are taken and cannot be a parent: a group inside a group, a file's loose tests. */
    fun taken(offered: List<KnownGroup>): List<KnownGroup> =
        offered.filter { it.kind != sharp.ide.testing.GroupKind.TOP }

    /** The declaration words to offer at `caret`, where `before` are the code tokens before what is typed. */
    fun wordsAt(file: FileTests, caret: Int, before: List<sharp.ide.lexer.Tok>): List<String> {
        val last = before.lastOrNull()
        // the start of a statement or a declaration: after `;`, a brace, or the `)` that closes `import ( ... )` -
        // never inside brackets (`def f(te|`)
        val startsStatement = last == null || last.type == SharpTokenKinds.SEMICOLON || last.type == SharpTokenKinds.LBRACE ||
            last.type == SharpTokenKinds.RBRACE || last.type == SharpTokenKinds.RPAREN
        if (!startsStatement) return emptyList()
        var open = 0
        for (t in before) {
            if (t.type == SharpTokenKinds.LPAREN) open++ else if (t.type == SharpTokenKinds.RPAREN && open > 0) open--
        }
        if (open > 0) return emptyList()
        return when (file.placeAt(caret)) {
            FileTests.Place.TOP -> listOf("tests", "test")
            FileTests.Place.GROUP -> listOf("tests", "test") + SharpTestTargets.hookWords.sorted()
            FileTests.Place.OTHER -> emptyList()
        }
    }
}
