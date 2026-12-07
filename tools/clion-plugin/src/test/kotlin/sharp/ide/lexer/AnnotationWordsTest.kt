package sharp.ide.lexer

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import sharp.ide.hints.Arguments

/**
 * `annotation`, `on` AND THE NAME AFTER `@` ARE MARKED WHERE THEY ARE AN ANNOTATION - AND ONLY THERE
 *
 * All three are ordinary names everywhere else (a variable may be called `on`), and `@` inside an
 * expression is `base@type`. Each check comes with the place where the word is just a name.
 */
class AnnotationWordsTest {
    @Test
    fun onAtTheStartOfTheLineBelowTheDeclarationIsStillAKeyword() {
        val laidOut = kinds("annotation name(n: string)\n    on field,\n       class")
        assertTrue(laidOut.toString(), laidOut.contains("CONTEXT_KEYWORD[on]"))
        val plain = kinds("x := 1;\n    on = 2;")
        assertFalse(plain.toString(), plain.contains("CONTEXT_KEYWORD[on]"))
    }

    @Test
    fun inFrontOfAParameterAndInFrontOfAnAnnotationDeclaration() {
        val parameters = kinds("def user(@path(\"id\") id: _int64, @body text: string) { }")
        assertTrue(parameters.toString(), parameters.contains("ANNOTATION_NAME[path]") && parameters.contains("ANNOTATION_NAME[body]"))
        val carried = kinds("@slow @flaky(2) annotation slow_network on test")
        assertTrue(carried.toString(), carried.contains("ANNOTATION_NAME[slow]") && carried.contains("ANNOTATION_NAME[flaky]")
            && carried.contains("CONTEXT_KEYWORD[annotation]") && carried.contains("CONTEXT_KEYWORD[on]"))
    }

    @Test
    fun theWordAnnotationInFrontOfANameIsAKeyword() {
        assertEquals(listOf("CONTEXT_KEYWORD[annotation]", "IDENTIFIER[ignore]"), kinds("annotation ignore"))
        assertEquals("CONTEXT_KEYWORD[annotation]", kinds("    annotation json(name: string)").first())
    }

    @Test
    fun theWordAnnotationAsANameIsAPlainName() {
        assertEquals("IDENTIFIER[annotation]", kinds("annotation := 1;").first())
        assertEquals("IDENTIFIER[annotation]", kinds("x := annotation + 1;")[2])
        assertEquals("IDENTIFIER[annotation]", kinds("note : annotation = made;")[2])
    }

    @Test
    fun onAfterTheDeclarationIsAKeyword() {
        assertEquals("CONTEXT_KEYWORD[on]", kinds("annotation ignore on field")[2])
        assertTrue(kinds("annotation route(path: string, method: string = \"GET\") on function").contains("CONTEXT_KEYWORD[on]"))
    }

    @Test
    fun onAsANameIsAPlainName() {
        assertEquals("IDENTIFIER[on]", kinds("on := true;").first())
        assertEquals("IDENTIFIER[on]", kinds("annotation switch(on: bool = false)")[3])
        assertEquals("IDENTIFIER[on]", kinds("if(on) { }")[2])
    }

    @Test
    fun theNameAfterAnAtSignInFrontOfADeclarationIsAnAnnotation() {
        assertEquals(listOf("OPERATOR[@]", "ANNOTATION_NAME[ignore]"), kinds("@ignore").take(2))
        assertEquals("ANNOTATION_NAME[json]", kinds("    @json(\"name\")")[1])
        // two in a row, with and without values
        val two = kinds("@json(optional: true) @ignore")
        assertTrue(two.contains("ANNOTATION_NAME[json]") && two.contains("ANNOTATION_NAME[ignore]"))
        val plain = kinds("@keep @ignore")
        assertTrue(plain.contains("ANNOTATION_NAME[keep]") && plain.contains("ANNOTATION_NAME[ignore]"))
    }

    @Test
    fun aModuleInFrontOfTheNameBelongsToIt() {
        val found = kinds("@std.net#route(\"/users\")")
        assertTrue(found.contains("ANNOTATION_NAME[std]") && found.contains("ANNOTATION_NAME[net]") && found.contains("ANNOTATION_NAME[route]"))
    }

    @Test
    fun anAtSignInsideAnExpressionIsNotAnAnnotation() {
        assertEquals("IDENTIFIER[shape]", kinds("x := base@shape;").last { it.startsWith("IDENTIFIER") || it.startsWith("ANNOTATION") })
        // the name of a value is a plain name
        assertEquals("IDENTIFIER[optional]", kinds("@json(optional: true)")[3])
    }

    @Test
    fun aValueWrittenWithItsNameIsToldFromOneWrittenByPosition() {
        assertTrue(Arguments.isNamed("path: \"/users\""))
        assertTrue(Arguments.isNamed("optional : true"))
        assertFalse(Arguments.isNamed("\"/users\""))
        assertFalse(Arguments.isNamed("level.high"))
        assertFalse(Arguments.isNamed("x := 1"))
    }
}
