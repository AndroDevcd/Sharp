package sharp.ide.execution

import org.junit.Assert.assertEquals
import org.junit.Test

/** Where a program starts, found in a file's text: the `main` written outside every class and function. */
class SharpMainPlacesTest {
    private fun wordsAt(text: String): List<String> =
        SharpMainPlaces.of(text).map { text.substring(it, it + 4) + "@" + text.substring(0, it).count { c -> c == '\n' } }

    @Test
    fun theMainOutsideEveryBlockIsFound() {
        val text = "mod app;\n\nimport ( std.io )\n\ndef main(args: string[]) {\n    println(\"hello\");\n}\n"
        assertEquals(listOf("main@4"), wordsAt(text))
    }

    @Test
    fun aMainWithoutParametersAndOneWrittenAsAValueAreFoundToo() {
        assertEquals(listOf("main@0"), wordsAt("def main() { }\n"))
        assertEquals(listOf("main@0"), wordsAt("def main() := start();\n"))
    }

    @Test
    fun aMainInsideAClassOrAFunctionIsNotWhereAProgramStarts() {
        val text = "class tool {\n    def main() { }\n}\ndef outer() {\n    def main() { }\n}\n"
        assertEquals(emptyList<String>(), wordsAt(text))
    }

    @Test
    fun aMainThatIsOnlyTalkedAboutOrCalledIsNot() {
        val text = "// def main() { }\ndef start() { main(); x := \"def main() { }\"; }\ndef maintain() { }\nmain := 1;\n"
        assertEquals(emptyList<String>(), wordsAt(text))
    }

    @Test
    fun theOneBehindOtherDeclarationsIsFoundAtItsOwnLine() {
        val text = "class a { def f() { if(true) { } } }\n\ndef helper() { }\n\ndef main(args: string[]) { helper(); }\n"
        assertEquals(listOf("main@4"), wordsAt(text))
    }
}
