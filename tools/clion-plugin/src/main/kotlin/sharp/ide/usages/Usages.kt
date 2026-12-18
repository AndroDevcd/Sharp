/*
 * Usages - "where is this name used?" for Find Usages, Rename and the highlighting of a name.
 *
 * WHAT THIS IS FOR
 *   The compiler's table of uses (doc/ide.md 4.7) says for every name it resolved which declaration
 *   it means. Turned around, that is the list of every place a declaration is used:
 *
 *       class clock ...                    the caret on `clock`, anywhere it is written
 *       time : clock = get<clock>();   ->  the declaration, and every `clock` of every file
 *
 *   Two steps, both pure functions over a RunIndex, so they are tested on the compiler's real output:
 *
 *     targetAt   what the name under the caret IS: a local variable of this file, or a declaration
 *                with its FAMILY - the declarations that have to carry the same name:
 *                  a class            the class and the constructors written in it
 *                  a constructor      its class (a constructor has no name of its own)
 *                  a function         the function, the ones it overrides and the ones overriding it
 *     find       every place the family is written: the declarations' own names and the uses, in
 *                every file whose code the compiler wrote out
 *
 *   All offsets are in the text the COMPILER read; moving them onto the text of the editor is the
 *   platform side's job (PlacesInEditor).
 *
 *   WHAT IS NOT FOUND: a use the compiler did not resolve (code with an error in it), and code of
 *   a generic class or function that nothing uses (the compiler analyses generic code per use;
 *   doc/ide.md limit 5).
 */
package sharp.ide.usages

import sharp.ide.editor.FileView
import sharp.ide.editor.Symbol
import sharp.ide.editor.SymbolAt
import sharp.ide.index.AliasInfo
import sharp.ide.index.ClassInfo
import sharp.ide.index.Declaration
import sharp.ide.index.EnumValueInfo
import sharp.ide.index.FieldInfo
import sharp.ide.index.FunctionInfo
import sharp.ide.index.RunIndex
import sharp.ide.index.TypeParameterInfo

/** One place a name is written: a file of the run and the range of the name in the text the compiler read. */
class UsagePlace(val file: Int, val from: Int, val to: Int, val isDeclaration: Boolean)

/** What a name is: a local of one file (`local` is its index in that file's locals), or a family of declarations. */
class UsageTarget(
    val name: String,
    /** `class`, `function`, `field`, `variable`, `parameter` ... for "Rename function `x`". */
    val what: String,
    val declarations: List<Declaration>,
    val localFile: Int = -1,
    val local: Int = -1,
) {
    val isLocal: Boolean get() = local >= 0
}

object Usages {
    private const val MAX_CLASSES = 2000

    // ---------------------------------------------------------------- what is under the caret

    /** The target at `offset` of the current text; null for a name the compiler did not resolve or text that was edited. */
    fun targetAt(view: FileView, offset: Int): UsageTarget? {
        val file = view.file ?: return null
        when (val symbol = SymbolAt.find(view, offset)) {
            is Symbol.UseOf -> {
                val local = symbol.local
                if (local != null) return UsageTarget(local.name, wordFor(local.kind), emptyList(), file, symbol.use.node)
                return symbol.declaration?.let { of(view.index, it) }
            }
            is Symbol.DeclarationHere -> {
                val d = symbol.declaration
                val now = view.map?.mapRange(d.at.from, d.at.to) ?: return null
                if (!nameStandsAt(view.text, now.start, now.end, d.name)) return null
                return of(view.index, d)
            }
            null -> {
                // the name of a parameter where it is declared is not a use
                val old = view.toSnapshot(offset) ?: return null
                val locals = view.bodies?.locals ?: return null
                val at = locals.indexOfFirst { old >= it.declFrom && old <= it.declTo }
                if (at < 0) return null
                val now = view.map?.mapRange(locals[at].declFrom, locals[at].declTo) ?: return null
                if (!nameStandsAt(view.text, now.start, now.end, locals[at].name)) return null
                return UsageTarget(locals[at].name, wordFor(locals[at].kind), emptyList(), file, at)
            }
        }
    }

    /** Does exactly `name` stand at [from, to) of `text`: the same letters, and no letter typed against either end? */
    fun nameStandsAt(text: CharSequence, from: Int, to: Int, name: String): Boolean {
        fun isNameChar(c: Char) = c == '_' || c.isLetterOrDigit()
        if (from < 0 || to > text.length || to - from != name.length) return false
        if (text.subSequence(from, to).toString() != name) return false
        if (from > 0 && isNameChar(text[from - 1])) return false
        return !(to < text.length && isNameChar(text[to]))
    }

    private fun wordFor(localKind: String) = if (localKind == "parameter" || localKind == "lambda_parameter") "parameter" else "variable"

    /** The target a declaration belongs to (see the top of this file for the families). */
    fun of(index: RunIndex, d: Declaration): UsageTarget = when {
        d is FunctionInfo && d.isConstructor && d.owner != null -> of(index, d.owner!!)
        d is ClassInfo -> UsageTarget(d.name, d.kind, listOf<Declaration>(d) + d.constructors)
        d is FunctionInfo && d.owner != null && !d.isStatic -> UsageTarget(d.name, "function", overrideFamily(index, d))
        d is FunctionInfo -> UsageTarget(d.name, "function", listOf(d))
        d is FieldInfo -> UsageTarget(d.name, if (d.owner != null) "field" else "variable", listOf(d))
        d is EnumValueInfo -> UsageTarget(d.name, "enum value", listOf(d))
        d is AliasInfo -> UsageTarget(d.name, "alias", listOf(d))
        d is TypeParameterInfo -> UsageTarget(d.name, "type parameter", listOf(d))
        else -> UsageTarget(d.name, "name", listOf(d))
    }

    /**
     * `f`, the functions it overrides and the ones that override them: every function of the same name and
     * the same number of parameters in a class above or below one that is already in the family.
     */
    private fun overrideFamily(index: RunIndex, f: FunctionInfo): List<Declaration> {
        val candidates = index.allClasses.flatMap { c -> c.functions.filter { it.name == f.name && it.parameters.size == f.parameters.size && !it.isStatic } }
        if (candidates.size <= 1) return listOf(f)
        val above = HashMap<String, Set<String>>()
        fun ancestors(c: ClassInfo) = above.getOrPut(c.id) { ancestorsOf(index, c) }
        val family = ArrayList<FunctionInfo>()
        family.add(f)
        var grew = true
        while (grew) {
            grew = false
            for (candidate in candidates) {
                if (family.any { it === candidate }) continue
                val c = candidate.owner ?: continue
                val related = family.any { member ->
                    val m = member.owner!!
                    m.id in ancestors(c) || c.id in ancestors(m)
                }
                if (related) { family.add(candidate); grew = true }
            }
        }
        return family
    }

    /** The ids of every class and interface above `c` (not `c` itself). */
    private fun ancestorsOf(index: RunIndex, c: ClassInfo): Set<String> {
        val seen = LinkedHashSet<String>()
        val todo = ArrayDeque<ClassInfo>()
        todo.add(c)
        while (todo.isNotEmpty() && seen.size < MAX_CLASSES) {
            val current = todo.removeFirst()
            val next = listOfNotNull(index.baseOf(current)) + current.interfaces.mapNotNull { index.classOf(it) }
            for (n in next) if (n.id != c.id && seen.add(n.id)) todo.add(n)
        }
        return seen
    }

    // ---------------------------------------------------------------- where it is written

    /** Every place of the target (with `onlyFile`: the ones in that file), by file and then by position; a place is listed once. */
    fun find(index: RunIndex, target: UsageTarget, onlyFile: Int? = null): List<UsagePlace> {
        val places = ArrayList<UsagePlace>()
        val taken = HashSet<Long>()
        fun add(file: Int, from: Int, to: Int, isDeclaration: Boolean) {
            if (taken.add(file.toLong() shl 32 or from.toLong())) places.add(UsagePlace(file, from, to, isDeclaration))
        }
        if (target.isLocal) {
            val bodies = index.bodiesFor(target.localFile) ?: return emptyList()
            bodies.locals.getOrNull(target.local)?.let { add(target.localFile, it.declFrom, it.declTo, true) }
            for (use in bodies.uses()) if (use.kind == 6 && use.node == target.local) add(target.localFile, use.from, use.to, false)
        } else {
            val identities = target.declarations.map { it.identity }.toHashSet()
            for (d in target.declarations) if (onlyFile == null || d.file == onlyFile) add(d.file, d.at.from, d.at.to, true)
            for (file in if (onlyFile != null) listOf(onlyFile) else index.files.indices) {
                val bodies = index.bodiesFor(file) ?: continue
                for (use in bodies.uses()) {
                    if (use.kind == 6 || use.kind == 7) continue
                    if ((use.file to use.node) in identities) add(file, use.from, use.to, false)
                }
            }
        }
        return places.sortedWith(compareBy({ it.file }, { it.from }))
    }

    // ---------------------------------------------------------------- may it be renamed

    /** Why this target cannot be renamed, in words for the person; null when it can. */
    fun renameProblem(index: RunIndex, target: UsageTarget): String? {
        for (d in target.declarations) {
            if (index.fileEntry(d.file)?.library == true) {
                return "`${target.name}` is declared in the standard library (${index.fileNameOf(d.file)}): it cannot be renamed from here"
            }
            if (d is FunctionInfo && d.isOperator) return "an operator has no name to change"
        }
        // (code a generator or the compiler wrote, "... written for <file>", has no file to rename in: not counted)
        val unread = index.files.indices.count {
            val entry = index.fileEntry(it)
            entry?.library == false && !entry.path.contains(" written for ") && index.bodiesFor(it) == null
        }
        if (unread > 0 && !target.isLocal) {
            return "the compiler wrote out the code of the open files only, so the uses in $unread other file(s) are not known: " +
                "switch on \"every file\" in Settings > Languages & Frameworks > Sharp and try again"
        }
        return null
    }

    /** Is `text` a name the language accepts (not a keyword of it)? */
    fun isName(text: String, keywords: Set<String>): Boolean =
        text.isNotEmpty() && (text[0] == '_' || text[0].isLetter()) && text.all { it == '_' || it.isLetterOrDigit() } && text !in keywords
}
