/*
 * MissingImports - "which modules would make the name under the caret visible?"
 *
 * WHAT THIS IS FOR
 *   A name is written that the file cannot see, and a module the file does not import declares
 *   it. "Import module ..." (SharpAddImportIntention) offers that module, or a list when several
 *   modules declare the name:
 *
 *       mod shop;                              the caret on `file`:
 *       import (                                   Import module `std.io`
 *           std
 *       )
 *       def save() { f := new file("a"); }
 *
 *   This is the question behind it, a pure function over a FileView, so it is tested on strings.
 *   It answers from the newest index and the text NOW - it does not wait for the compiler to
 *   report the name, so the import can be added right after the name is typed.
 *
 *   NOTHING IS OFFERED when
 *     - the compiler resolved the name where it stands (its table of uses has it);
 *     - the file can see something of that name: a declaration of its own module or of a module
 *       it imports, a local or a parameter, a member of the class around the caret;
 *     - the name is being declared (`def name`, `class name`, `name :=`, `name :`), stands after
 *       a `#` (`std.io#file` names its module itself) or inside the `mod` / `import` lines.
 *
 *   WHAT A MODULE CAN GIVE: its classes, interfaces, enums, aliases, functions and global
 *   variables - not the ones it keeps to itself (`private`, `local`). After a dot (`title.shout()`)
 *   only an extension function fits.
 */
package sharp.ide.imports

import sharp.ide.editor.FileView
import sharp.ide.editor.SymbolAt
import sharp.ide.index.Declaration
import sharp.ide.index.MemberFilter
import sharp.ide.index.ModuleInfo

/** One module that declares the name, and what the name is there ("class", "function" ...). */
class ImportChoice(val module: String, val what: String)

/** The name under the caret and the modules that could be imported for it (never empty). */
class MissingImport(val name: String, val choices: List<ImportChoice>)

object MissingImports {
    private val declaringWords = setOf("def", "class", "interface", "enum", "mod", "import", "as", "alias", "component", "mutate")
    private val topLines = Regex("(?sm)^[ \\t]*(mod\\s[^;]*;|import\\s*\\([^)]*\\))")

    private fun isNameChar(c: Char) = c == '_' || c.isLetterOrDigit()

    /** The name at `offset` (a caret right behind its last letter counts), as [from, to). */
    fun wordAt(text: CharSequence, offset: Int): IntRange? {
        if (offset < 0 || offset > text.length) return null
        var from = offset
        while (from > 0 && isNameChar(text[from - 1])) from--
        var to = offset
        while (to < text.length && isNameChar(text[to])) to++
        if (from == to || text[from].isDigit()) return null
        return from until to
    }

    fun at(view: FileView, offset: Int): MissingImport? {
        val text = view.text
        val word = wordAt(text, offset) ?: return null
        val name = text.substring(word.first, word.last + 1)
        if (name in view.lookup.builtInTypeWords) return null
        if (topLines.findAll(text).any { word.first >= it.range.first && word.first <= it.range.last }) return null

        val before = text.substring(0, word.first).trimEnd()
        if (before.endsWith("#")) return null
        val afterDot = before.endsWith(".")
        val wordBefore = wordAt(before, before.length)?.let { before.substring(it.first, it.last + 1) }
        if (wordBefore in declaringWords) return null

        // the compiler knows what it is (or it is a declaration's own name)
        if (view.hasOffsets && SymbolAt.find(view, word.first) != null) return null

        val scope = view.lookup.scopeFor(view.file, text)
        if (!afterDot) {
            if (Regex("\\b" + Regex.escape(name) + "\\s*:").containsMatchIn(text)) return null     // `name :=`, `name : type`
            if (scope.modules.any { view.index.modules[it]?.let { m -> declared(m, name, false) } != null }) return null
            val place = view.placeAt(offset)
            if (name in place.typeParameters || place.locals.any { it.name == name }) return null
            val around = place.enclosingClass
            if (around != null && view.lookup.membersOfClass(around, emptyList(), MemberFilter.EVERYTHING, around).any { it.declaration.name == name }) return null
        }

        val choices = ArrayList<ImportChoice>()
        for ((moduleName, module) in view.index.modules) {
            if (moduleName.isEmpty() || moduleName in scope.modules) continue
            val found = declared(module, name, afterDot) ?: continue
            choices.add(ImportChoice(moduleName, found))
        }
        if (choices.isEmpty()) return null
        return MissingImport(name, choices.sortedBy { it.module })
    }

    /** What `name` is in this module, for a file that imports it; null when the module has nothing of that name to give. */
    private fun declared(module: ModuleInfo, name: String, afterDot: Boolean): String? {
        fun open(d: Declaration) = d.name == name && !d.hasFlag("private") && !d.hasFlag("local")
        if (afterDot) return if (module.functions.any { open(it) && it.isExtension }) "function" else null
        module.classes.firstOrNull { open(it) }?.let { return it.kind }
        if (module.aliases.any { open(it) }) return "alias"
        if (module.functions.any { open(it) && !it.isExtension }) return "function"
        if (module.globals.any { open(it) }) return "variable"
        return null
    }
}
