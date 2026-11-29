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
 *                                                 override def now_ms() : _int64 {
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
import sharp.ide.index.MemberFilter

/** One function to write: its name, its signature as text (`now_ms() : _int64`) and the interface that asks for it. */
class MissingMember(val name: String, val signature: String, val askedBy: String)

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
        // (a compiler older than 0.5.15 does not say which functions have no body: then every function of an interface counts)
        val marksAbstract = view.index.marksAbstract
        return view.lookup.membersOfClass(c, emptyList(), MemberFilter.INSTANCE, c)
            .filter { entry ->
                val f = entry.declaration as? FunctionInfo ?: return@filter false
                val owed = if (marksAbstract) f.isAbstract else entry.declaredIn.isInterface
                // (a function the class declares without a body itself is its own business)
                owed && entry.declaredIn.id != c.id && keyOf(f) !in written
            }
            .map { MissingMember(it.declaration.name, it.signature ?: (it.declaration as FunctionInfo).signature, it.declaredIn.name) }
    }

    private fun keyOf(f: FunctionInfo) = f.name + "/" + f.parameters.size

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
