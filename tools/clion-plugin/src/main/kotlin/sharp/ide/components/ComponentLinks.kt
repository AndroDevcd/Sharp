/*
 * ComponentLinks - which `single { }` answers this `get<t>()`, and who asks for that single.
 *
 * WHAT THIS IS FOR
 *   A component wires a program together by TYPE: `get<clock>()` and `inject` receive whatever
 *   the definition for `clock` gives, and nothing in the text says where that definition is.
 *   The compiler knows (doc/ide.md 4.6 `definitions`, 4.7 `requests`), and this turns its
 *   answer into the links the editor draws in the gutter and follows on Ctrl+click:
 *
 *       component {
 *     o     single { replaceable<clock>() { return system_clock(); } }   asked for in 3 places
 *       }
 *       ...
 *     ^ time := get<clock>();                    answered by `single` in time.sharp:8
 *     ^ provide<clock>() { return fixed; }       replaces `single` in time.sharp:8 (in a test)
 *
 *   Pure functions over a FileView / RunIndex:
 *
 *     definitionAt   the definition the word under the caret asks for (go to declaration)
 *     marks          every gutter mark of a file, each with the places it leads to; a word that
 *                    was edited since the compiler read the file has no mark
 *
 *   All offsets are in the text the compiler read; the platform side moves them.
 */
package sharp.ide.components

import sharp.ide.editor.FileView
import sharp.ide.index.DefinitionInfo
import sharp.ide.index.RunIndex
import sharp.ide.usages.UsagePlace
import sharp.ide.usages.Usages

/** What a gutter mark stands for. */
enum class MarkKind { ASKS, REPLACES, DEFINITION }

/** One gutter mark: on the word at [from, to) of the file, with its words and the places it leads to. */
class ComponentMark(val kind: MarkKind, val from: Int, val to: Int, val tooltip: String, val targets: List<UsagePlace>)

object ComponentLinks {

    /** The definition asked for by the word at `offset` (an offset of the current text), with its number; null when none. */
    fun definitionAt(view: FileView, offset: Int): DefinitionInfo? {
        val old = view.toSnapshot(offset) ?: return null
        val request = view.bodies?.requestAt(old) ?: return null
        if (!stands(view, request.from, request.to)) return null
        return view.index.definitions.getOrNull(request.definition)
    }

    /** Is the word the compiler saw at [from, to) still that word in the text now (not edited, no letter typed against it)? */
    private fun stands(view: FileView, from: Int, to: Int): Boolean {
        val old = view.snapshot ?: return false
        val now = view.map?.mapRange(from, to) ?: return false
        if (from < 0 || to > old.length) return false
        return Usages.nameStandsAt(view.text, now.start, now.end, old.substring(from, to))
    }

    /** Every place a definition is asked for (kind 1) or replaced by a test (kind 2), in every file whose code the compiler wrote out. */
    fun requestsOf(index: RunIndex, definition: Int): List<UsagePlace> {
        val places = ArrayList<UsagePlace>()
        for (file in index.files.indices) {
            val bodies = index.bodiesFor(file) ?: continue
            for (request in bodies.requests) if (request.definition == definition) places.add(UsagePlace(file, request.from, request.to, false))
        }
        return places
    }

    fun marks(view: FileView): List<ComponentMark> {
        val file = view.file ?: return emptyList()
        val index = view.index
        val marks = ArrayList<ComponentMark>()
        for (request in view.bodies?.requests ?: emptyList()) {
            val definition = index.definitions.getOrNull(request.definition) ?: continue
            val where = "`${definition.kind}` in ${index.fileNameOf(definition.file)}:${definition.at.line}"
            val target = listOf(UsagePlace(definition.file, definition.at.from, definition.at.to, true))
            marks.add(
                if (request.kind == 2) ComponentMark(MarkKind.REPLACES, request.from, request.to, "Replaces $where for this test", target)
                else ComponentMark(MarkKind.ASKS, request.from, request.to, "Answered by $where", target),
            )
        }
        for ((number, definition) in index.definitions.withIndex()) {
            if (definition.file != file) continue
            val asked = requestsOf(index, number)
            val type = definition.type?.plainText?.let { " `$it`" } ?: ""
            val words = when (asked.size) {
                0 -> "Nothing asks for this ${definition.kind}$type"
                1 -> "Asked for in 1 place"
                else -> "Asked for in ${asked.size} places"
            }
            marks.add(ComponentMark(MarkKind.DEFINITION, definition.at.from, definition.at.to, words, asked))
        }
        return marks.filter { stands(view, it.from, it.to) }.sortedBy { it.from }
    }
}
