package sharp.ide.completion

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import sharp.ide.lexer.CodeTokens
import sharp.ide.lexer.SharpBuiltInWords
import sharp.ide.lexer.SharpKeywords
import sharp.ide.lexer.SharpTokenKinds

/**
 * A WHOLE STATEMENT FROM ITS FIRST WORD: WHAT IS WRITTEN, AND WHERE
 *
 * The texts are checked as texts: every place a snippet names stands in it, its brackets close, and the
 * lexer reads what it writes as the statement it is meant to be.
 */
class StatementSnippetsTest {

    /** the snippet as it stands in the file once every place holds what it starts with */
    private fun written(snippet: StatementSnippets.Snippet, indent: String = ""): String {
        var text = StatementSnippets.indented(snippet, indent).replace("\$END\$", "")
        for (place in snippet.places) text = text.replace("\$" + place.name + "\$", place.starts)
        return text
    }

    @Test
    fun theLoopIsTheOneTheLanguageWrites() {
        assertEquals("for(i : long = 0; i < count; i++) {\n    \n}", written(StatementSnippets.of("for")!!))
        assertEquals("for(i : long = 0; i < count; i++) { }", StatementSnippets.of("for")!!.shape)
    }

    @Test
    fun everyWordIsAKeywordOrAScopeWord() {
        for (snippet in StatementSnippets.all) {
            assertTrue(snippet.word, snippet.word in SharpKeywords.all || snippet.word in SharpBuiltInWords.scopeWords)
        }
        assertEquals(listOf("with", "apply"), StatementSnippets.ofPlainNames(SharpKeywords.all).map { it.word })
        assertNull(StatementSnippets.of("return"))
    }

    @Test
    fun everyPlaceStandsInTheTextAndTheCaretHasAnEnd() {
        for (snippet in StatementSnippets.all) {
            assertTrue(snippet.word, snippet.text.startsWith(snippet.word))
            assertEquals(snippet.word, 1, Regex("\\\$END\\\$").findAll(snippet.text).count())
            for (place in snippet.places) assertTrue(snippet.word + " " + place.name, snippet.text.contains("\$" + place.name + "\$"))
            // nothing with dollars is left over: a place that is not listed would be written as it stands
            assertFalse(snippet.word, written(snippet).contains("\$"))
        }
    }

    @Test
    fun whatIsWrittenClosesEveryBracketItOpens() {
        for (snippet in StatementSnippets.all) {
            val text = written(snippet)
            assertEquals(snippet.word, text.count { it == '(' }, text.count { it == ')' })
            assertEquals(snippet.word, text.count { it == '{' }, text.count { it == '}' })
            assertNotNull(snippet.word, CodeTokens.scan(text).all.firstOrNull())
        }
    }

    @Test
    fun theScopeBlocksAreReadAsScopeBlocksByTheLexer() {
        for (word in listOf("with", "apply")) {
            val first = CodeTokens.scan(written(StatementSnippets.of(word)!!)).all.first()
            assertEquals(word, SharpTokenKinds.CONTEXT_KEYWORD, first.type)
        }
    }

    @Test
    fun aStatementStartsWhereOnlyBlanksStandBeforeTheWord() {
        assertTrue(StatementSnippets.startsStatement("for", 0))
        assertTrue(StatementSnippets.startsStatement("    for", 4))
        assertTrue(StatementSnippets.startsStatement("x = 1;\n\tfor", 8))
        assertTrue(StatementSnippets.startsStatement("x = 1;\r\n  for", 10))
        // `else if`, the `while` of a `do`, a word inside a call: the plain word
        assertFalse(StatementSnippets.startsStatement("} else if", 7))
        assertFalse(StatementSnippets.startsStatement("} while", 2))
        assertFalse(StatementSnippets.startsStatement("run(for", 4))
        assertFalse(StatementSnippets.startsStatement("for", 9))
    }

    @Test
    fun theLinesAfterTheFirstBeginWhereTheLineOfTheWordBegins() {
        assertEquals("", StatementSnippets.indentAt("for", 0))
        assertEquals("        ", StatementSnippets.indentAt("def f() {\n        for", 18))
        assertEquals("\t", StatementSnippets.indentAt("\tfor", 1))
        assertEquals(
            "if(condition) {\n            \n        }",
            written(StatementSnippets.of("if")!!, "        "),
        )
        assertEquals("do {\n        \n    } while(condition);", written(StatementSnippets.of("do")!!, "    "))
    }
}
