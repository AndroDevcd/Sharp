/*
 * ImplementMembers - the functions a class still has to write, and the text that writes them.
 *
 * WHAT THIS IS FOR
 *   A class that names an interface must write every function of it. "Implement members"
 *   (SharpImplementMembersIntention, Alt+Enter on the class's first line) writes the ones that
 *   are missing as functions that compile and say, when they run, that they are not written yet:
 *
 *       class fixed_clock: clock {            class fixed_clock: clock {
 *       }                                 ->
 *                                                 override def now_ms() : long {
 *                                                     throw new not_implemented_error("now_ms");
 *                                                 }
 *                                             }
 *
 *   Pure functions over a FileView, so they are tested on strings:
 *
 *     classAt   the class whose first line (its name up to the `{`) holds the caret
 *     missing   the functions declared without a body - in its interfaces (theirs too, all the
 *               way up) and in the classes it is based on - that neither the class nor a class
 *               it is based on writes; type arguments are put in
 *               (`comparable<T>` on `class money : comparable<money>` gives `compare(other: money)`)
 *     plan      the change of the text: the functions go in front of the class's closing `}`
 *     overridable  every function the class MAY write with `override` - what completion offers
 *               in a class body (OverrideCompletion): owed or not, written further up or not
 *
 *   "Written" is decided by name and number of parameters: a function of the right name with
 *   other parameter types counts as written, so nothing is offered twice (the compiler says so
 *   when it is in fact another function).
 */
package sharp.ide.members

import sharp.ide.completion.TextChange
import sharp.ide.editor.FileView
import sharp.ide.index.ClassInfo
import sharp.ide.index.FunctionInfo
import sharp.ide.index.MemberEntry
import sharp.ide.index.MemberFilter

/**
 * One function to write: its name, its signature as text (`now_ms() : long`), the class or interface that
 * asks for it, that one's id (`std#_object_` for `to_string`, `hash_code` ...), and whether it is OWED: declared
 * without a body there (an interface's function, or one of a class above that acts as an abstract class), so the
 * class has to write it - not merely may.
 */
class MissingMember(val name: String, val signature: String, val askedBy: String, val askedById: String = "", val owed: Boolean = true)

object ImplementMembers {
    private const val INDENT = "    "
    private const val MAX_BASES = 64

    /** The class whose first line holds `offset` (an offset of the current text); null when there is none. */
    fun classAt(view: FileView, offset: Int): ClassInfo? {
        val file = view.file ?: return null
        val old = view.toSnapshot(offset) ?: return null
        val snapshot = view.snapshot ?: return null
        return view.index.allClasses.firstOrNull { c ->
            if (c.file != file || c.kind != "class") return@firstOrNull false
            val lineStart = snapshot.lastIndexOf('\n', (c.at.from - 1).coerceAtLeast(0)) + 1
            old >= lineStart && old <= (c.body?.first ?: c.at.to)
        }
    }

    fun missing(view: FileView, c: ClassInfo): List<MissingMember> {
        // what the class and the classes it is based on write themselves, with a body
        val written = HashSet<String>()
        var current: ClassInfo? = c
        var steps = 0
        while (current != null && steps++ < MAX_BASES) {
            if (!current.isInterface) current.functions.filter { !it.isAbstract }.forEach { written.add(keyOf(it)) }
            current = view.index.baseOf(current)
        }
        return fromAbove(view, c) { f, entry -> isBodyLess(view, f, entry) && keyOf(f) !in written }
    }

    /**
     * The functions `c` may write with `override` (the compiler's rule: postprocessor/inheritance/overrides.sharp):
     * every function of an override family above it - declared without a body, or itself an `override` (a class
     * below a class that wrote it may write it again; `to_string` and `hash_code` of `_object_` are such) - that
     * the class does not write yet. A function with a body that is not an `override` is never replaced at run time
     * (`override` on it is E0342); a `static`, `native` or generic function, an operator and a constructor take no
     * part. "Written" is the rule of `missing` - name and number of parameters - over the class's functions in the
     * index and `writtenNow` (`name/count` keys read from the text typed since the last run).
     */
    fun overridable(view: FileView, c: ClassInfo, writtenNow: Set<String> = emptySet()): List<MissingMember> {
        val written = c.functions.map { keyOf(it) }.toHashSet()
        return fromAbove(view, c) { f, entry ->
            (isBodyLess(view, f, entry) || f.hasFlag("override")) &&
                !f.isStatic && !f.hasFlag("native") && f.typeParameters.isEmpty() && !f.isOperator && !f.isConstructor &&
                keyOf(f) !in written && keyOf(f) !in writtenNow
        }
    }

    /** The functions `c` sees from above (its own left out) that `keep` accepts, with the type arguments put in. */
    private fun fromAbove(view: FileView, c: ClassInfo, keep: (FunctionInfo, MemberEntry) -> Boolean): List<MissingMember> =
        view.lookup.membersOfClass(c, emptyList(), MemberFilter.INSTANCE, c)
            .filter { entry ->
                val f = entry.declaration as? FunctionInfo ?: return@filter false
                // (a function the class declares without a body itself is its own business)
                entry.declaredIn.id != c.id && keep(f, entry)
            }
            .map {
                val f = it.declaration as FunctionInfo
                // (written as declared above: `values: long...` stays `...`; the defaults are not written again -
                // an override has those of the function it implements, E0522)
                MissingMember(f.name, view.shapes.signature(f, it.signature ?: f.signature, defaults = false), it.declaredIn.name, it.declaredIn.id, isBodyLess(view, f, it))
            }

    // (a compiler older than 0.5.15 does not say which functions have no body: then every function of an interface counts)
    private fun isBodyLess(view: FileView, f: FunctionInfo, entry: MemberEntry): Boolean =
        if (view.index.marksAbstract) f.isAbstract else entry.declaredIn.isInterface

    private fun keyOf(f: FunctionInfo) = keyOf(f.name, f.parameters.size)

    /** How "written" is told: `now_ms/0`. */
    fun keyOf(name: String, parameters: Int) = "$name/$parameters"

    /** The functions as text, put in front of the closing `}` of `c`; null when that brace cannot be found in the text now. */
    fun plan(view: FileView, c: ClassInfo, members: List<MissingMember>): TextChange? {
        if (members.isEmpty()) return null
        val snapshot = view.snapshot ?: return null
        val body = c.body ?: return null
        val closeOld = (body.last downTo maxOf(body.first, body.last - 1)).firstOrNull { snapshot.getOrNull(it) == '}' } ?: return null
        val close = view.toCurrent(closeOld) ?: return null
        val nameNow = view.toCurrent(c.at.from) ?: return null
        val text = view.text
        if (text.getOrNull(close) != '}') return null

        val lineStart = text.lastIndexOf('\n', (nameNow - 1).coerceAtLeast(0)) + 1
        val classIndent = text.substring(lineStart, nameNow).takeWhile { it == ' ' || it == '\t' }
        val memberIndent = classIndent + INDENT
        // the white space in front of the brace is written again, so an empty `{ }` opens up
        var from = close
        while (from > 0 && text[from - 1].isWhitespace()) from--
        val afterOpenBrace = from > 0 && text[from - 1] == '{'
        val stubs = members.joinToString("\n\n") { m ->
            memberIndent + "override def " + m.signature + " {\n" +
                memberIndent + INDENT + "throw new not_implemented_error(\"" + m.name + "\");\n" +
                memberIndent + "}"
        }
        return TextChange(from, close, (if (afterOpenBrace) "\n" else "\n\n") + stubs + "\n" + classIndent)
    }
}
