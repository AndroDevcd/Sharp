package sharp.ide.format

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

/**
 * WHERE A NEW LINE STARTS, ON STRINGS
 *
 * `|` marks the caret: it stands on the line that was just made with Enter. The answer is the
 * number of spaces that line should start with.
 */
class SharpLineIndentTest {

    private fun spacesAt(marked: String): Int? {
        val offset = marked.indexOf('|')
        return SharpLineIndent.at(marked.replace("|", ""), offset)?.length
    }

    @Test
    fun oneLevelInAfterAnOpenBracket() {
        assertEquals(4, spacesAt("def f() {\n|"))
        assertEquals(8, spacesAt("class a {\n    def f() {\n|"))
        assertEquals(8, spacesAt("def f() {\n    return row(\n|"))
        assertEquals(4, spacesAt("values := [\n|"))
        assertEquals(4, spacesAt("run(names, { name ->\n|"))
    }

    @Test
    fun whereTheStatementStoodAfterAStatement() {
        assertEquals(4, spacesAt("def f() {\n    x := 1;\n|"))
        assertEquals(4, spacesAt("def f() {\n    if(a) {\n        b();\n    }\n|"))
        assertEquals(0, spacesAt("mod a;\n|"))
        assertEquals(0, spacesAt("|"))
    }

    @Test
    fun aClosingBracketStandsUnderItsOpenersLine() {
        assertEquals(0, spacesAt("def f() {\n|}"))
        assertEquals(4, spacesAt("def f() {\n    row(\n        a\n|)"))
        assertEquals(4, spacesAt("def f() {\n    run({ ->\n        x();\n|});"))
    }

    @Test
    fun aStatementThatGoesOn() {
        assertEquals(8, spacesAt("def f() {\n    total := first +\n|"))
        assertEquals(8, spacesAt("def f() {\n    total :=\n|"))
        assertEquals(8, spacesAt("def f() {\n    if(a)\n|"))
        assertEquals(8, spacesAt("def f() {\n    return text(words)\n|.size(12)"))
    }

    @Test
    fun anUnfinishedChainGoesOnAtTheSameDepth() {
        assertEquals(8, spacesAt("def f() {\n    return text(words)\n        .size(12)\n|"))
        // a finished one does not
        assertEquals(4, spacesAt("def f() {\n    return text(words)\n        .size(12);\n|"))
    }

    @Test
    fun textAlreadyOnTheLineDecides() {
        assertEquals(4, spacesAt("def f() {\n    x := 1;\n|  y := 2;\n}"))
        assertEquals(4, spacesAt("def f() {\n|        y := 2;\n}"))
    }

    @Test
    fun insideACommentOfSeveralLinesThereIsNoAnswer() {
        assertNull(spacesAt("/**\n * what\n|"))
        assertNull(spacesAt("def f() {\n    /* a\n|"))
        // behind a finished comment there is one
        assertEquals(4, spacesAt("def f() {\n    /* a */\n|"))
        assertEquals(4, spacesAt("def f() {\n    // a\n|"))
    }

    @Test
    fun windowsLineEnds() {
        assertEquals(4, spacesAt("def f() {\r\n|"))
        assertEquals(4, spacesAt("def f() {\r\n    x := 1;\r\n|\r\n}"))
    }
}
