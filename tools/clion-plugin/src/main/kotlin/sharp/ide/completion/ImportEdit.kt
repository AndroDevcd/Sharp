/*
 * ImportEdit - the change to a file's text that makes a module visible in it.
 *
 * WHAT THIS IS FOR
 *   Completion offers classes of modules the file does not import yet (doc/ide.md 6.8), and
 *   "Import module ..." (sharp.ide.imports) adds the import a name is missing. Both put the
 *   module into the file's import list, and the list is then written ONE MODULE ON A LINE,
 *   whatever it looked like before:
 *
 *       import ( std.io )                 ->   import (
 *                                                  std.io,
 *                                                  shop
 *                                              )
 *       (no import list)                  ->   the same list with one line, below the `mod` line
 *
 *   A list with a comment in it is not written again (the comment would be lost): the module
 *   goes after its last name.
 *
 *   `plan` is a pure function from the text to "put THIS in place of [from, to)" (or nothing,
 *   when the module is already imported), so the rule is tested on strings.
 */
package sharp.ide.completion

/** Put `text` in place of the characters [from, to) (from == to: an insertion). */
class TextChange(val from: Int, val to: Int, val text: String) {
    fun applyTo(original: String): String = original.substring(0, from) + text + original.substring(to)
}

/** An import list as this plugin writes one: every module on a line of its own. */
object ImportList {
    const val INDENT = "    "

    fun text(modules: List<String>): String =
        "import (\n" + modules.joinToString(",\n") { INDENT + it } + "\n)"
}

object ImportEdit {
    // at the start of a line: an `import ( ... )` shown in a comment is not the file's list
    private val importBlock = Regex("(?sm)^[ \\t]*(import\\s*\\(([^)]*)\\))(\\s*as\\s+[A-Za-z_][A-Za-z_0-9]*)?")
    private val modLine = Regex("(?m)^[ \\t]*mod\\s+[A-Za-z_][A-Za-z_0-9.]*\\s*;")

    fun plan(text: String, module: String): TextChange? {
        for (m in importBlock.findAll(text)) {
            if (m.groups[3] != null) continue                                   // an `as g` group is not the plain list
            val list = m.groups[1]!!
            val body = m.groups[2]!!
            if (body.value.contains("//") || body.value.contains("/*")) return afterLastName(text, body, module)
            val names = body.value.split(',', '\n').map { it.trim() }.filter { it.isNotEmpty() }
            if (module in names) return null
            return TextChange(list.range.first, list.range.last + 1, ImportList.text(names + module))
        }
        val mod = modLine.find(text)
        if (mod != null) return TextChange(mod.range.last + 1, mod.range.last + 1, "\n\n" + ImportList.text(listOf(module)))
        return TextChange(0, 0, ImportList.text(listOf(module)) + "\n\n")
    }

    /** A list that is kept as it is written: the module goes right after its last name, on a line of its own when the list has lines. */
    private fun afterLastName(text: String, body: MatchGroup, module: String): TextChange? {
        val lines = body.value.split('\n').map { it.substringBefore("//") }
        if (lines.flatMap { it.split(',') }.any { it.trim() == module }) return null
        // the last character that is a name's, not a comment's
        var lastName = -1
        var offset = 0
        for (line in body.value.split('\n')) {
            val code = line.substringBefore("//")
            val last = code.indexOfLast { !it.isWhitespace() && it != ',' }
            if (last >= 0) lastName = offset + last
            offset += line.length + 1
        }
        if (lastName < 0) return TextChange(body.range.first, body.range.first, " $module ")
        val at = body.range.first + lastName + 1
        if (!body.value.contains('\n')) return TextChange(at, at, ", $module")
        val lineStart = text.lastIndexOf('\n', at - 1) + 1
        val indent = text.substring(lineStart, at).takeWhile { it == ' ' || it == '\t' }
        // a comma may already follow the name (`a, // why`): then the new name ends with one instead
        val commaFollows = text.substring(at).trimStart(' ', '\t').startsWith(",")
        val end = text.indexOf('\n', at).let { if (it < 0) text.length else it }
        // the rest of the line (a comment) stays on the line of the name it is about
        return if (commaFollows) TextChange(end, end, "\n$indent$module") else TextChange(at, end, "," + text.substring(at, end) + "\n$indent$module")
    }
}
