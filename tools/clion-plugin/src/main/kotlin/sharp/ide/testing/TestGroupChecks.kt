/*
 * THE GROUPS' NAMES, CHECKED AS YOU TYPE
 *
 * A group's full name is declared once in the whole program, and a dotted name at the top of a file
 * names a parent that is declared somewhere (compiler/doc/tests.md 3). The compiler says so after a
 * save (E0941, E0942 ...); these are the same checks, made on the text in the editor and on the
 * other files of the program (SharpTestGroups.kt reads them), so the mark is there at once:
 *
 *     tests "basket" { }       basket.sharp
 *     tests "basket" { }       till.sharp       E0941  two groups are called "basket"        -> the other place
 *     tests "iu.login" { }     login.sharp      E0942  "iu.login" names the group "iu", which is declared nowhere
 *                                                       -> change it to "ui.login" (the closest group)
 *                                                       -> create `tests "iu" { }` in a new file of the tests folder
 *     tests "a.b.c" { }                         E0944  ... "a.b", which is declared inside "a"
 *     tests "basket_tests.x"                    E0943  ... names a file's group of loose tests as its parent
 *
 * The messages are the compiler's (backend/compiler/testing/test_names.sharp), word for word, so the
 * mark does not change its text when the compiler's own arrives. No IDE classes here: the tests ask
 * it directly.
 */
package sharp.ide.testing

/** A group of the program, as the help knows it: its full name and where its name stands in its file (that file's text now). */
data class KnownGroup(
    val fullName: String,
    val kind: GroupKind,
    /** The file, forward slashes. */
    val path: String,
    val wordOffset: Int,
    val nameStart: Int,
    val nameEnd: Int,
    /** 1-based. */
    val line: Int,
) {
    val fileName: String get() = path.substringAfterLast('/')
}

/** What is wrong with a group's name, and what can be done about it. */
class GroupProblem(
    val code: String,
    val message: String,
    /** The group whose name is marked (its name's text, quotes included). */
    val group: DeclaredGroup,
    /** E0941: the other place with the same full name. */
    val other: KnownGroup? = null,
    /** E0942: the parent that is declared nowhere, and the declared group closest to it (a typo), if any. */
    val missingParent: String? = null,
    val closest: String? = null,
)

object TestGroupChecks {
    const val DUPLICATE = "E0941"
    const val NO_PARENT = "E0942"
    const val FILE_GROUP_PARENT = "E0943"
    const val NESTED_PARENT = "E0944"

    /** The codes these checks make as you type: the compiler's own marks of them are not drawn twice. */
    val CODES = setOf(DUPLICATE, NO_PARENT, FILE_GROUP_PARENT, NESTED_PARENT)

    /** The groups of a file's text as KnownGroups of `path`. */
    fun known(file: FileTests, path: String, text: CharSequence): List<KnownGroup> =
        file.groups.map { KnownGroup(it.fullName, it.kind, path, it.wordOffset, it.nameStart, it.nameEnd, lineOf(text, it.nameStart)) }

    /**
     * What is wrong with the groups of one file. `file` is that file as typed (`path`); `others` are
     * the groups of every OTHER file of the program.
     */
    fun problems(file: FileTests, path: String, others: List<KnownGroup>): List<GroupProblem> {
        val mine = file.groups.map { KnownGroup(it.fullName, it.kind, path, it.wordOffset, it.nameStart, it.nameEnd, 0) }
        val all = others.filter { it.path != path } + mine
        val found = ArrayList<GroupProblem>()
        for (group in file.groups) {
            // E0941: the full name is declared in another place too
            val twin = all.firstOrNull { it.fullName == group.fullName && !(it.path == path && it.wordOffset == group.wordOffset) }
            if (twin != null) {
                found += GroupProblem(DUPLICATE, "two groups are called \"${group.fullName}\"", group, other = twin)
                continue
            }
            if (group.kind != GroupKind.TOP) continue
            val parent = SharpTestTargets.parentOf(group.fullName) ?: continue
            if (!SharpTestTargets.isDottedGroupName(group.fullName)) continue          // (E0107 is the compiler's: no guess at a parent)
            val declared = all.filter { it.fullName == parent }
            when {
                declared.isEmpty() -> {
                    val own = group.fullName.substring(parent.length + 1)
                    val closest = closestName(parent, all.filter { it.kind == GroupKind.TOP }.map { it.fullName }.distinct())
                    found += GroupProblem(NO_PARENT, "\"${group.fullName}\" names the group \"$parent\", which is declared nowhere", group,
                        missingParent = parent, closest = closest?.let { "$it.$own" })
                }
                declared.any { it.kind == GroupKind.TOP } -> Unit
                declared.any { it.kind == GroupKind.NESTED } -> {
                    val holder = SharpTestTargets.parentOf(parent) ?: parent
                    found += GroupProblem(NESTED_PARENT, "\"${group.fullName}\" names the group \"$parent\", which is declared inside \"$holder\"", group,
                        other = declared.first { it.kind == GroupKind.NESTED })
                }
                else -> found += GroupProblem(FILE_GROUP_PARENT, "\"${group.fullName}\" names a file's group of loose tests as its parent", group,
                    other = declared.first())
            }
        }
        return found
    }

    /** The help under a problem's message, as the compiler gives it. */
    fun helpOf(problem: GroupProblem): String = when (problem.code) {
        DUPLICATE -> if (problem.other?.kind == GroupKind.FILE || problem.group.kind == GroupKind.FILE) {
            "the loose tests of a file are a group with the file's name; rename the group, or wrap the loose tests in a group of another name"
        } else {
            "a group is declared in one place; another file can add to it by naming it as a parent (`tests \"${problem.group.fullName}.more\"`)"
        }
        NO_PARENT -> if (problem.closest != null) "did you mean \"${problem.closest}\"?"
            else "declare the group \"${problem.missingParent}\" at the top of a file of the tests: `tests \"${problem.missingParent}\" { }`"
        NESTED_PARENT -> "a group that other files add to must stand at the top of a file: declare it there, `tests \"${SharpTestTargets.parentOf(problem.group.fullName)}\" { }`"
        else -> "declare it: `tests \"${SharpTestTargets.parentOf(problem.group.fullName)}\" { ... }`, and move the loose tests into it"
    }

    /**
     * The declared name closest to `wanted`: the compiler's closest_names (frontend/diagnostics/similar_names.sharp) -
     * letters compared without case, a swap of two neighbours is one mistake, at most a third of the name's
     * length (at least one) may be wrong, and a short name must start alike.
     */
    fun closestName(wanted: String, known: List<String>): String? {
        val limit = maxOf(1, wanted.length / 3)
        var best: String? = null
        var bestDistance = Int.MAX_VALUE
        for (candidate in known) {
            if (candidate == wanted) continue
            val distance = distance(wanted, candidate, limit)
            if (distance > limit) continue
            if (distance > 0 && startsUnrelated(wanted, candidate)) continue
            if (distance < bestDistance) {
                best = candidate
                bestDistance = distance
            }
        }
        return best
    }

    private fun distance(a: String, b: String, limit: Int): Int {
        val n = a.length
        val m = b.length
        if (n == 0) return m
        if (m == 0) return n
        if (n - m > limit || m - n > limit) return limit + 1
        var twoUp = IntArray(m + 1)
        var oneUp = IntArray(m + 1) { it }
        var row = IntArray(m + 1)
        for (i in 1..n) {
            row[0] = i
            val ca = a[i - 1].lowercaseChar()
            for (j in 1..m) {
                val cb = b[j - 1].lowercaseChar()
                val cost = if (ca == cb) 0 else 1
                var best = minOf(oneUp[j] + 1, row[j - 1] + 1, oneUp[j - 1] + cost)
                if (i > 1 && j > 1 && ca == b[j - 2].lowercaseChar() && a[i - 2].lowercaseChar() == cb) best = minOf(best, twoUp[j - 2] + 1)
                row[j] = best
            }
            val spare = twoUp
            twoUp = oneUp
            oneUp = row
            row = spare
        }
        return oneUp[m]
    }

    private fun startsUnrelated(wanted: String, candidate: String): Boolean {
        if (wanted.length > 4 || wanted.isEmpty() || candidate.isEmpty()) return false
        if (wanted[0].lowercaseChar() == candidate[0].lowercaseChar()) return false
        if (wanted.length > 1 && candidate.length > 1 && wanted[0].lowercaseChar() == candidate[1].lowercaseChar() &&
            wanted[1].lowercaseChar() == candidate[0].lowercaseChar()) return false
        return true
    }

    /**
     * The groups to offer while `typed` is written as a name at the top of a file: every group of the
     * program whose full name starts so, but not the one being written (at `wordOffset` of `path`).
     */
    fun offered(typed: String, all: List<KnownGroup>, path: String, wordOffset: Int): List<KnownGroup> =
        all.filter { it.fullName.startsWith(typed) && !(it.path == path && it.wordOffset == wordOffset) }
            .distinctBy { it.fullName + "\u0000" + it.path }
            .sortedBy { it.fullName }

    /** The groups at the top of other files that name `fullName` as their parent (its children there). */
    fun childrenElsewhere(fullName: String, path: String, all: List<KnownGroup>): List<KnownGroup> =
        all.filter { it.kind == GroupKind.TOP && it.path != path && SharpTestTargets.parentOf(it.fullName) == fullName }

    /** Where `fullName` is declared as a group a child may name (at the top of a file); null when nowhere. */
    fun declarationOf(fullName: String, all: List<KnownGroup>): KnownGroup? =
        all.firstOrNull { it.fullName == fullName && it.kind == GroupKind.TOP } ?: all.firstOrNull { it.fullName == fullName }

    /** The name of the file the quick fix makes in the tests folder for a missing parent, and its text. */
    fun newParentFile(parent: String, existing: (String) -> Boolean): Pair<String, String> {
        val stem = parent.replace('.', '_') + "_tests"
        var name = "$stem.sharp"
        var n = 2
        while (existing(name)) name = "${stem}_${n++}.sharp"
        val module = name.removeSuffix(".sharp")
        return name to "mod $module;\n\nimport (\n    std.testing\n)\n\ntests \"$parent\" {\n}\n"
    }

    fun lineOf(text: CharSequence, offset: Int): Int {
        var line = 1
        for (i in 0 until minOf(offset, text.length)) if (text[i] == '\n') line++
        return line
    }
}
