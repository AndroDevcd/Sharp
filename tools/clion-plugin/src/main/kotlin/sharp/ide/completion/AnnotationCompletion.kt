/*
 * AnnotationCompletion - completion for annotations. No platform object in here.
 *
 * WHAT THIS IS FOR
 *   Two places (compiler/doc/annotations.md):
 *
 *     the name         `@ro|` in front of a declaration lists every annotation the program declares
 *                      (the library's too), each with its values and where it goes:
 *                      `route(path: string, method: string = "GET") on function`.
 *
 *     a value's name   `@route(|` and `@route(path: "/a", |` list the values of that annotation
 *                      that are not written yet, each as `name: ` with its type and default - the way
 *                      to write a value by name and be sure of the spelling. Nothing is offered once a
 *                      value was written by position (an annotation takes them all one way).
 *
 *     a place          `annotation route(path: string) on |` and `on class, |` list the places an
 *                      annotation can go - class, interface, enum, field, function, param, test - that are not
 *                      written yet, each with what it means. Read off the text alone: needs no index.
 *
 *   The annotations come from the loaded index (declarations.json, kind `annotation`); the place is
 *   read off the text alone, so it works in a line the compiler has not seen yet.
 */
package sharp.ide.completion

import sharp.ide.index.ClassInfo
import sharp.ide.index.RunIndex

object AnnotationCompletion {
    /** One line of the list. `writes` is what choosing it puts in place of the prefix. */
    class Offer(val shown: String, val tail: String, val type: String, val writes: String)

    class Answer(val prefix: String, val offers: List<Offer>)

    /** The words after `on`, in the order the compiler lists them, each with what it means. */
    val PLACES = listOf(
        "class" to "a class (an interface and an enum are places of their own)",
        "interface" to "an interface",
        "enum" to "an enum",
        "field" to "a field of a class",
        "function" to "a function or a constructor",
        "param" to "a parameter of a function",
        "test" to "a test, or a group of tests",
    )

    /** What to offer at `caret`; null when the caret is in none of the places (then the other completion answers). */
    fun at(index: RunIndex?, text: String, caret: Int): Answer? {
        if (caret > text.length) return null
        var start = caret
        while (start > 0 && isNameChar(text[start - 1])) start--
        val prefix = text.substring(start, caret)

        // ---- a place after `on` in an `annotation` declaration (the text alone says it: no index needed)
        placesAt(text, start)?.let { written ->
            val offers = PLACES.filter { it.first !in written }.map { Offer(it.first, "  " + it.second, "place", it.first) }
            return Answer(prefix, offers)
        }
        if (index == null) return null

        // ---- the name after `@` (with or without `module.path#` in front)
        var at = start - 1
        while (at >= 0 && (isNameChar(text[at]) || text[at] == '.' || text[at] == '#')) at--
        if (at >= 0 && text[at] == '@' && standsInFrontOfADeclaration(text, at)) {
            val module = text.substring(at + 1, start).removeSuffix("#").takeIf { text.substring(at + 1, start).endsWith("#") }
            val offers = index.allClasses.filter { it.isAnnotation && (module == null || it.module == module) }
                .sortedBy { it.name }
                .map { Offer(it.name, tailOf(it), it.module, it.name) }
            return Answer(prefix, offers)
        }

        // ---- a value's name inside `@name( ... )`
        val open = openParenthesisBefore(text, start) ?: return null
        var nameEnd = open
        while (nameEnd > 0 && (text[nameEnd - 1] == ' ' || text[nameEnd - 1] == '\t')) nameEnd--
        var nameStart = nameEnd
        while (nameStart > 0 && isNameChar(text[nameStart - 1])) nameStart--
        var pathStart = nameStart
        while (pathStart > 0 && (isNameChar(text[pathStart - 1]) || text[pathStart - 1] == '.' || text[pathStart - 1] == '#')) pathStart--
        if (nameStart == nameEnd || pathStart == 0 || text[pathStart - 1] != '@' || !standsInFrontOfADeclaration(text, pathStart - 1)) return null
        val annotation = find(index, text.substring(pathStart, nameEnd), text) ?: return null

        // only where a value starts: right after the `(` or a `,`
        var before = start - 1
        while (before > open && text[before].isWhitespace()) before--
        if (before != open && text[before] != ',') return null
        val written = sharp.ide.hints.Arguments.after(text, nameEnd) ?: writtenSoFar(text, open + 1, start)
        val named = written.filter { sharp.ide.hints.Arguments.isNamed(it.text) }.map { it.text.substringBefore(':').trim() }.toSet()
        val byPosition = written.any { it.from < start && !sharp.ide.hints.Arguments.isNamed(it.text) }
        if (byPosition) return Answer(prefix, emptyList())
        val offers = annotation.annotationValues.filter { it.name !in named }.map {
            Offer(it.name, ": " + (it.type?.text ?: "?") + (it.default?.let { d -> " = $d" } ?: ""), annotation.name, it.name + ": ")
        }
        return Answer(prefix, offers)
    }

    /**
     * Is `start` where a place of an `annotation` declaration goes - right after `on`, or after a `,`
     * of the places? Then the places written already (none right after `on`); else null. The
     * declaration is read from the start of its statement, with what stands between brackets left
     * out (a value's type may be a function type, `(request)(bool)`).
     */
    fun placesAt(text: String, start: Int): Set<String>? {
        var from = start
        while (from > 0 && text[from - 1] != ';' && text[from - 1] != '{' && text[from - 1] != '}') from--
        val plain = StringBuilder()
        var depth = 0
        for (i in from until start) {
            val c = text[i]
            if (c == '(' || c == '[') { if (depth == 0) plain.append(c); depth++; continue }
            if (c == ')' || c == ']') { depth--; if (depth == 0) plain.append(c); continue }
            if (depth == 0) plain.append(c)
        }
        if (depth != 0) return null
        val found = DECLARATION_BEFORE_PLACES.find(plain) ?: return null
        return found.groupValues[1].split(',').map { it.trim() }.filter { it.isNotEmpty() }.toSet()
    }

    /** `@a(...) annotation name(...) on class, ` up to the caret (brackets emptied): the places written so far are group 1 */
    private val DECLARATION_BEFORE_PLACES =
        Regex("^\\s*(?:@[\\w.#]+\\s*(?:\\(\\))?\\s*)*annotation\\s+\\w+\\s*(?:\\(\\))?\\s+on\\s+((?:\\w+\\s*,\\s*)*)$")

    /** `(path: string, method: string = "GET") on function`, after the name in the list. */
    private fun tailOf(c: ClassInfo): String = c.annotationText().removePrefix("annotation " + c.name)

    /** The annotation written as `name` or `module.path#name`; null when the program has none, or several of that short name. */
    private fun find(index: RunIndex, written: String, text: String): ClassInfo? {
        if (written.contains('#')) return index.classesById[written]?.takeIf { it.isAnnotation }
        val found = index.classesByName[written]?.filter { it.isAnnotation } ?: return null
        if (found.size <= 1) return found.singleOrNull()
        // several of that name (the library has one too): the file's own module's, else the one of a module it imports
        val own = Regex("""(?m)^\s*mod\s+([\w.]+)\s*;""").find(text)?.groupValues?.get(1)
        found.singleOrNull { it.module == own }?.let { return it }
        val imported = importedModules(text)
        return found.filter { it.module in imported }.singleOrNull()
    }

    /** The modules a file imports: `import ( a, b.c )` and `import a;` */
    private fun importedModules(text: String): Set<String> {
        val names = HashSet<String>()
        Regex("""import\s*\(([^)]*)\)""").findAll(text).forEach { m -> m.groupValues[1].split(',').map { it.trim() }.filter { it.isNotEmpty() }.forEach { names.add(it) } }
        Regex("""import\s+([\w.]+)\s*;""").findAll(text).forEach { names.add(it.groupValues[1]) }
        return names
    }

    /** Is the `@` at `at` the start of an annotation: nothing in front of it on its line but white space or other annotations? */
    private fun standsInFrontOfADeclaration(text: String, at: Int): Boolean {
        var before = at - 1
        while (before >= 0 && (text[before] == ' ' || text[before] == '\t')) before--
        if (before < 0) return true
        val c = text[before]
        if (c == '\n' || c == '\r' || c == ')' || c == '{' || c == '}' || c == ';') return true
        // `@a @b`: an annotation without values right before
        var nameStart = before
        while (nameStart >= 0 && (isNameChar(text[nameStart]) || text[nameStart] == '.' || text[nameStart] == '#')) nameStart--
        return nameStart >= 0 && nameStart < before && text[nameStart] == '@'
    }

    /** The `(` that is open at `at`, looking back no further than the start of the statement; null when there is none. */
    private fun openParenthesisBefore(text: String, at: Int): Int? {
        var depth = 0
        var i = at - 1
        while (i >= 0) {
            val c = text[i]
            if (c == ')' || c == ']') depth++
            else if (c == '(' || c == '[') { if (depth == 0) return if (c == '(') i else null; depth-- }
            else if (c == ';' || c == '{' || c == '}') return null
            i--
        }
        return null
    }

    /** The values written between `from` and `to` when the `)` is not typed yet. */
    private fun writtenSoFar(text: String, from: Int, to: Int): List<sharp.ide.hints.Argument> =
        sharp.ide.hints.Arguments.after(text.substring(0, to) + ")", from - 1) ?: emptyList()

    private fun isNameChar(c: Char) = c == '_' || c.isLetterOrDigit()
}
