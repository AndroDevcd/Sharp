package sharp.ide.format

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.lexer.lex
import sharp.ide.lexer.repoRoot
import sharp.ide.lexer.sharpFilesBelow
import java.io.File

/**
 * THE FORMATTER ON EVERY SHARP FILE OF THE REPOSITORY
 *
 * Two promises are checked on real code (the standard library, the examples, the test suite, the
 * compiler - about a thousand files):
 *
 *   1. NO TOKEN CHANGES. The tokens of the formatted text are the tokens of the source, one for one;
 *      only white space differs (and, inside a comment, the white space in front of its lines).
 *   2. FORMATTING TWICE IS FORMATTING ONCE.
 *
 * With the environment variable SHARP_FORMAT_PREVIEW set to a folder, the formatted files are also
 * written there (same relative paths), to be compared with the sources by eye.
 */
class SharpFormatterOnRealFilesTest {
    private val folders = listOf("stdlib", "examples", "tests/suite", "compiler")

    /**
     * The tokens that must stay: no white space; a comment without the white space around its lines; the text
     * of a text block without the white space in front of its lines (the formatter moves a block as a whole).
     */
    private fun tokensOf(text: String): List<String> =
        lex(text.replace("\r\n", "\n")).filter { it.type != SharpTokenKinds.WHITE_SPACE }.map { token ->
            if (SharpTokenKinds.COMMENTS.contains(token.type)) token.text.lines().joinToString("\n") { it.trim() }
            else if (token.type == SharpTokenKinds.STRING_TEXT && token.text.contains('\n')) token.text.lines().joinToString("\n") { it.trimStart() }
            else token.text
        }

    @Test
    fun noTokenChangesAndTwiceIsOnce() {
        val preview = System.getenv("SHARP_FORMAT_PREVIEW")?.takeIf { it.isNotBlank() }?.let { File(it) }
        val root = repoRoot()
        var files = 0
        var changed = 0
        // SHARP_FORMAT_ALSO: one more folder of Sharp code to try (it is only read), e.g. a project outside the repository
        val also = System.getenv("SHARP_FORMAT_ALSO")?.takeIf { it.isNotBlank() }?.let { File(it).canonicalFile }
        for (folder in folders.map { File(root, it) } + listOfNotNull(also)) {
            for (file in sharpFilesBelow(folder)) {
                val source = file.readText()
                val formatted = SharpFormatter.format(source)
                files++
                if (formatted != source) changed++
                assertEquals("tokens of ${file.path}", tokensOf(source), tokensOf(formatted))
                assertEquals("formatting ${file.path} twice", formatted, SharpFormatter.format(formatted))
                assertEquals("line ends of ${file.path}", source.contains("\r\n"), formatted.contains("\r\n"))
                preview?.let {
                    val place = if (file.startsWith(root)) file.relativeTo(root).path else "also/" + file.relativeTo(also!!).path
                    File(it, place).apply { parentFile.mkdirs() }.writeText(formatted)
                }
            }
        }
        assertTrue("the repository's Sharp files were found ($files)", files > 500)
        println("formatted $files files; $changed of them changed")
    }
}
