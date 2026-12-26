package sharp.ide.completion

/**
 * A WHOLE STATEMENT FROM ITS FIRST WORD
 *
 * Someone who types `for` and takes it from the list wants a loop, not three letters:
 *
 *      for|            ->      for(i : long = 0; i < count; i++) {
 *                                  |
 *                              }
 *
 * with `i` and `count` as places to type over, one after the other (Tab or Enter goes to the next; the caret
 * ends in the body). The same for the other statements that have a shape of their own - `foreach`, `while`,
 * `do`, `if`, `when`, `try`, `lock` - and for the two scope blocks, `with` and `apply`, which are not
 * keywords and so are in the list only through here.
 *
 * ONLY WHERE A STATEMENT STARTS: the word is the first thing on its line. `else if`, the `while` that closes a
 * `do { }`, a `for` typed in the middle of something: the plain word, as before.
 *
 * This object says WHAT is written (pure, tested on strings); SharpCompletionContributor turns a snippet
 * into a template of the platform and starts it.
 */
object StatementSnippets {

    /** a place of a snippet that is typed over: its name in the text (`$NAME$`) and what stands there to begin with */
    class Place(val name: String, val starts: String)

    class Snippet(
        /** the word that is typed */
        val word: String,
        /** what is written: `$NAME$` for a place (the same name twice is the same text twice), `$END$` where the caret ends */
        val text: String,
        val places: List<Place>,
    ) {
        /** the snippet on one line, as the list shows it beside the word */
        val shape: String
            get() {
                var shown = text.replace("\$END\$", "").replace(Regex("\\s*\\n\\s*"), " ")
                for (place in places) shown = shown.replace("\$" + place.name + "\$", place.starts)
                return shown.replace("{  }", "{ }")
            }
    }

    private val list = listOf(
        Snippet("for", "for(\$I\$ : long = 0; \$I\$ < \$COUNT\$; \$I\$++) {\n    \$END\$\n}", listOf(Place("I", "i"), Place("COUNT", "count"))),
        Snippet("foreach", "foreach(\$ITEM\$ in \$ITEMS\$) {\n    \$END\$\n}", listOf(Place("ITEM", "item"), Place("ITEMS", "items"))),
        Snippet("while", "while(\$CONDITION\$) {\n    \$END\$\n}", listOf(Place("CONDITION", "condition"))),
        Snippet("do", "do {\n    \$END\$\n} while(\$CONDITION\$);", listOf(Place("CONDITION", "condition"))),
        Snippet("if", "if(\$CONDITION\$) {\n    \$END\$\n}", listOf(Place("CONDITION", "condition"))),
        Snippet("when", "when(\$VALUE\$) {\n    \$CASE\$ -> { \$END\$ }\n}", listOf(Place("VALUE", "value"), Place("CASE", "0"))),
        Snippet("try", "try {\n    \$END\$\n} catch(\$E\$: \$TYPE\$) {\n}", listOf(Place("E", "e"), Place("TYPE", "exception"))),
        Snippet("lock", "lock(\$OBJECT\$) {\n    \$END\$\n}", listOf(Place("OBJECT", "self"))),
        Snippet("with", "with(\$VALUE\$) as \$NAME\$ {\n    \$END\$\n}", listOf(Place("VALUE", "value"), Place("NAME", "it"))),
        Snippet("apply", "apply(\$VALUE\$) {\n    \$END\$\n}", listOf(Place("VALUE", "value"))),
    )
    private val byWord = list.associateBy { it.word }

    /** every snippet, in the order they are listed above */
    val all: List<Snippet> get() = list

    /** the snippet of this word, or null when it has none */
    fun of(word: String): Snippet? = byWord[word]

    /** the snippets of words that are NOT keywords: the list has them only when it is told (`with`, `apply`) */
    fun ofPlainNames(keywords: Set<String>): List<Snippet> = list.filter { it.word !in keywords }

    /** Does a statement start at `wordStart`: is there nothing but blanks between the start of its line and it? */
    fun startsStatement(text: CharSequence, wordStart: Int): Boolean {
        if (wordStart < 0 || wordStart > text.length) return false
        var at = wordStart - 1
        while (at >= 0 && (text[at] == ' ' || text[at] == '\t')) at--
        return at < 0 || text[at] == '\n' || text[at] == '\r'
    }

    /** the blanks the line of `wordStart` begins with: every further line of a snippet begins with them too */
    fun indentAt(text: CharSequence, wordStart: Int): String {
        var lineStart = wordStart.coerceIn(0, text.length)
        while (lineStart > 0 && text[lineStart - 1] != '\n' && text[lineStart - 1] != '\r') lineStart--
        var end = lineStart
        while (end < text.length && (text[end] == ' ' || text[end] == '\t')) end++
        return text.subSequence(lineStart, minOf(end, maxOf(lineStart, wordStart))).toString()
    }

    /** the snippet's text with every line after the first moved in by `indent` */
    fun indented(snippet: Snippet, indent: String): String = snippet.text.replace("\n", "\n" + indent)
}
