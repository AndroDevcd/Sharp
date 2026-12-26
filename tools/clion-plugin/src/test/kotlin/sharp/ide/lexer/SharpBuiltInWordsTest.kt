package sharp.ide.lexer

import org.junit.Assert.assertEquals
import org.junit.Test

/**
 * mock<...> AND THE TESTING WORDS ARE MARKED WHERE THEY ARE USED - AND ONLY THERE
 *
 * They are ordinary names (a program may call a variable `test`), so each check
 * comes in pairs: the place where the word is the framework speaking, and a
 * place where it is just a name.
 */
class SharpBuiltInWordsTest {
    @Test
    fun mockFollowedByAnAngleBracketIsABuiltInCall() {
        assertEquals(
            listOf("BUILT_IN_CALL[mock]", "OPERATOR[<]", "IDENTIFIER[note_store]", "OPERATOR[>]", "LPAREN[(]", "RPAREN[)]"),
            kinds("mock<note_store>()"),
        )
    }

    @Test
    fun subjectFollowedByATypeAndABracketIsABuiltInCall() {
        assertEquals(
            listOf("BUILT_IN_CALL[subject]", "OPERATOR[<]", "IDENTIFIER[car]", "OPERATOR[>]", "LPAREN[(]", "STRING_TEXT[\"red\"]", "RPAREN[)]"),
            kinds("subject<car>(\"red\")"),
        )
        assertEquals("BUILT_IN_CALL[subject]", kinds("ride := subject<car>()")[2])
    }

    @Test
    fun aNameWithItsModuleOrWithTypeArgumentsIsStillTheBuiltIn() {
        assertEquals("BUILT_IN_CALL[mock]", kinds("mock<store<order>>()").first())
        assertEquals("BUILT_IN_CALL[mock]", kinds("mock<shop.parts#store<list<order>>>()").first())
        assertEquals("BUILT_IN_CALL[mock]", kinds("mock<shop#gateway>()").first())
        // a comparison that only starts like one is not
        assertEquals("IDENTIFIER[mock]", kinds("mock<store<order;").first())
    }

    @Test
    fun aClassOfTheProgramNamedSubjectOrMockIsAPlainName() {
        // the compiler reads these as a class being made and a class being declared, not as the built-in
        assertEquals("IDENTIFIER[subject]", kinds("new subject<string>(37)")[1])
        assertEquals("IDENTIFIER[mock]", kinds("new mock<string>()")[1])
        assertEquals("IDENTIFIER[subject]", kinds("class subject<t> { }")[1])
        assertEquals(listOf("IDENTIFIER[subject]", "OPERATOR[=]", "INTEGER[1]"), kinds("subject = 1"))
    }

    @Test
    fun mockedIsATestingWordWhenCalled() {
        assertEquals("TESTING_WORD[mocked]", kinds("mocked<wheel_set>(ride)").first())
        assertEquals("TESTING_WORD[verify_order]", kinds("verify_order { a.first(); }").first())
        assertEquals(listOf("IDENTIFIER[mocked]", "OPERATOR[=]", "INTEGER[1]"), kinds("mocked = 1"))
    }

    @Test
    fun mockAsAClassNameIsAPlainName() {
        assertEquals(
            listOf("KEYWORD_DECLARATION[class]", "IDENTIFIER[fake]", "KEYWORD_VALUE[base]", "IDENTIFIER[mock]"),
            kinds("class fake base mock"),
        )
        assertEquals(listOf("IDENTIFIER[mock]", "OPERATOR[=]", "INTEGER[1]"), kinds("mock = 1"))
    }

    @Test
    fun theTestingWordsAreMarkedWhenCalled() {
        assertEquals("TESTING_WORD[expect]", kinds("expect(x)").first())
        assertEquals("TESTING_WORD[given]", kinds("given { store.load(); }").first())
        assertEquals("TESTING_WORD[verify]", kinds("verify { store.save(1); }").first())
        assertEquals("TESTING_WORD[provide]", kinds("provide<clock>() { }").first())
        assertEquals("TESTING_WORD[expect_throws]", kinds("expect_throws<e>() { }").first())
    }

    @Test
    fun aTestingWordThatIsNotCalledIsAPlainName() {
        assertEquals(listOf("IDENTIFIER[test]", "OPERATOR[=]", "INTEGER[1]"), kinds("test = 1"))
        assertEquals("IDENTIFIER[given]", kinds("given : long").first())
    }

    @Test
    fun aMemberOrADeclarationOfThatNameIsAPlainName() {
        assertEquals(listOf("IDENTIFIER[x]", "DOT[.]", "IDENTIFIER[verify]", "LPAREN[(]", "RPAREN[)]"), kinds("x.verify()"))
        assertEquals(
            listOf("KEYWORD_DECLARATION[def]", "IDENTIFIER[test]", "LPAREN[(]", "RPAREN[)]"),
            kinds("def test()"),
        )
    }

    @Test
    fun theCTypesAreMarkedWhereverTheyAreNotAMember() {
        assertEquals(listOf("IDENTIFIER[count]", "OPERATOR[:]", "C_TYPE[c_int]"), kinds("count : c_int"))
        assertEquals("C_TYPE[c_float]", kinds("alias decimal as c_float").last())
        assertEquals(listOf("IDENTIFIER[x]", "DOT[.]", "IDENTIFIER[c_int]"), kinds("x.c_int"))
    }

    @Test
    fun pointerIsATypeOnlyWhereATypeStands() {
        assertEquals(listOf("IDENTIFIER[block]", "OPERATOR[:]", "C_TYPE[pointer]"), kinds("block : pointer"))
        assertEquals(
            listOf("LPAREN[(]", "C_TYPE[pointer]", "COMMA[,]", "C_TYPE[pointer]", "RPAREN[)]", "LPAREN[(]", "C_TYPE[c_int]", "RPAREN[)]"),
            kinds("(pointer, pointer)(c_int)"),
        )
        assertEquals("C_TYPE[pointer]", kinds("alias long as pointer").last())
        // a variable of that name stays a plain name
        assertEquals(listOf("IDENTIFIER[pointer]", "OPERATOR[=]", "INTEGER[1]"), kinds("pointer = 1"))
        assertEquals("IDENTIFIER[pointer]", kinds("free(pointer)")[2])
        assertEquals("IDENTIFIER[pointer]", kinds("pointer : long").first())
    }

    @Test
    fun externIsAKeywordOnlyInFrontOfALibrarysName() {
        assertEquals("CONTEXT_KEYWORD[extern]", kinds("extern \"sdl\" { }").first())
        assertEquals(listOf("IDENTIFIER[extern]", "OPERATOR[=]", "INTEGER[1]"), kinds("extern = 1"))
    }

    @Test
    fun testsAndTestAreKeywordsOnlyInFrontOfAName() {
        assertEquals(listOf("CONTEXT_KEYWORD[tests]", "STRING_TEXT[\"basket\"]", "LBRACE[{]", "RBRACE[}]"), kinds("tests \"basket\" { }"))
        assertEquals("CONTEXT_KEYWORD[test]", kinds("test \"a new basket is empty\" { }").first())
        assertEquals("CONTEXT_KEYWORD[test]", kinds("test \"adds \$n\" { }").first())
        // a call of that name is a function of one's own, and so are these
        assertEquals("IDENTIFIER[test]", kinds("test(\"a\") { }").first())
        assertEquals("IDENTIFIER[tests]", kinds("tests := new list<string>()").first())
        assertEquals(listOf("IDENTIFIER[options]", "DOT[.]", "IDENTIFIER[tests]"), kinds("options.tests"))
        assertEquals("IDENTIFIER[test]", kinds("def test(index: int)")[1])
        // the compiler reads tokens: the name may stand on the next line, or after a comment
        assertEquals("CONTEXT_KEYWORD[tests]", kinds("tests\n    \"a\" { }").first())
        assertEquals("CONTEXT_KEYWORD[test]", kinds("test /* the first */ \"a\" { }").first())
        assertEquals("CONTEXT_KEYWORD[tests]", kinds("tests // the group\n\"a\" { }").first())
        assertEquals("IDENTIFIER[tests]", kinds("tests\n;").first())
    }

    @Test
    fun theSetUpWordsAreKeywordsInFrontOfABlock() {
        assertEquals(listOf("CONTEXT_KEYWORD[before_each]", "LBRACE[{]", "IDENTIFIER[b]", "OPERATOR[=]", "INTEGER[1]", "SEMICOLON[;]", "RBRACE[}]"),
            kinds("before_each { b = 1; }"))
        assertEquals("CONTEXT_KEYWORD[before_all]", kinds("before_all\n{ }").first())
        assertEquals("CONTEXT_KEYWORD[after_each]", kinds("after_each { }").first())
        assertEquals("CONTEXT_KEYWORD[after_all]", kinds("after_all { }").first())
        assertEquals("IDENTIFIER[before_each]", kinds("before_each(1)").first())
        assertEquals("IDENTIFIER[after_all]", kinds("x.after_all { }")[2])
    }

    @Test
    fun withIsAKeywordOnlyInTheShapeOfAScopeBlock() {
        assertEquals("CONTEXT_KEYWORD[with]", kinds("with(find_car(\"ABCD\")) as car { car.wheels = 8; }").first())
        assertEquals("CONTEXT_KEYWORD[with]", kinds("with (a.b(c, (d))) as it { }").first())
        // the compiler reads tokens: the `as` may stand on the next line, or after a comment
        assertEquals("CONTEXT_KEYWORD[with]", kinds("with(car)\n    as c { }").first())
        assertEquals("CONTEXT_KEYWORD[with]", kinds("with(car) /* the one found */ as c { }").first())
        assertEquals("CONTEXT_KEYWORD[with]", kinds("found := with(car) as c { }")[2])
        // an ordinary call, a member, a function of one's own, a variable: plain names
        assertEquals("IDENTIFIER[with]", kinds("with(7)").first())
        assertEquals("IDENTIFIER[with]", kinds("with(7) assert_done()").first())
        assertEquals("IDENTIFIER[with]", kinds("statement.with(7) as long")[2])
        assertEquals("IDENTIFIER[with]", kinds("def with(n: long) as")[1])
        assertEquals(listOf("IDENTIFIER[with]", "OPERATOR[=]", "INTEGER[1]"), kinds("with = 1"))
        assertEquals("IDENTIFIER[with]", kinds("with(never_closed as c {").first())
    }

    @Test
    fun applyIsAKeywordOnlyInTheShapeOfAScopeBlock() {
        assertEquals("CONTEXT_KEYWORD[apply]", kinds("apply(new car()) { wheels = 4; }").first())
        assertEquals("CONTEXT_KEYWORD[apply]", kinds("apply(car)\n{ }").first())
        assertEquals("CONTEXT_KEYWORD[apply]", kinds("made := apply(car) { } else { }")[2])
        // a call without a block, a member, a function of one's own: plain names
        assertEquals("IDENTIFIER[apply]", kinds("apply(car);").first())
        assertEquals("IDENTIFIER[apply]", kinds("rules.apply(car) { }")[2])
        assertEquals("IDENTIFIER[apply]", kinds("def apply(c: car) { }")[1])
        assertEquals(listOf("IDENTIFIER[apply]", "OPERATOR[=]", "INTEGER[1]"), kinds("apply = 1"))
    }

    @Test
    fun theCheckAfterExpectIsAnOrdinaryMember() {
        assertEquals(
            listOf("TESTING_WORD[expect]", "LPAREN[(]", "IDENTIFIER[x]", "RPAREN[)]", "DOT[.]", "IDENTIFIER[should_be]", "LPAREN[(]", "INTEGER[1]", "RPAREN[)]"),
            kinds("expect(x).should_be(1)"),
        )
    }
}
