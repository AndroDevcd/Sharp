package sharp.ide.format

import org.junit.Assert.assertEquals
import org.junit.Test
import sharp.ide.completion.ImportList

/**
 * THE STYLE, ON STRINGS
 *
 * Every test formats a piece of Sharp and compares the whole result. `same` says a text is already
 * in the style: formatting leaves it alone. Every result is also formatted a second time, which
 * must change nothing.
 */
class SharpFormatterTest {

    private fun formatted(source: String): String {
        val result = SharpFormatter.format(source)
        assertEquals("formatting twice", result, SharpFormatter.format(result))
        return result
    }

    private fun check(source: String, expected: String) = assertEquals(expected.trimIndent() + "\n", formatted(source.trimIndent() + "\n"))

    private fun same(source: String) = check(source, source)

    // ---------------------------------------------------------------- the look that was asked for

    @Test
    fun thePlacesOfAnAnnotationThatNamesSeveralStandOneOnALine() = check(
        """
        annotation name(n: string) on field, class, param
        annotation plain on class,
            function
        """,
        """
        annotation name(n: string)
            on field,
               class,
               param
        annotation plain
            on class,
               function
        """,
    )

    @Test
    fun aTextBlockStandsOneLevelInFromTheLineItOpensOnAndClosesUnderIt() = check(
        """
        def write(code: generated_code) {
            if(ok) {
                code.add(`
                                mutate ${'$'}{name} {
                                    def a() { }

                                    def b() { }
                                }
                            `);
                text := `
          one
            two
        `;
            }
        }
        """,
        """
        def write(code: generated_code) {
            if(ok) {
                code.add(`
                    mutate ${'$'}{name} {
                        def a() { }

                        def b() { }
                    }
                `);
                text := `
                    one
                      two
                `;
            }
        }
        """,
    )

    @Test
    fun aTextBlockWithTextBesideItsBackticksIsLeftAsItIs() = same(
        """
        def f() {
            a := `first
                    second`;
            b := `one line`;
        }
        """,
    )

    @Test
    fun onePlaceStaysOnTheLineOfTheDeclaration() = check(
        """
        annotation name(n: string)
            on field
        annotation everywhere(n: string = "x")
        @slow @flaky(2) annotation slow_network on test
        """,
        """
        annotation name(n: string) on field
        annotation everywhere(n: string = "x")
        @slow @flaky(2) annotation slow_network on test
        """,
    )

    @Test
    fun aRowWithALongModifierAndAHangingChain() = check(
        """
        def button_bar() : element {
            return row(modifier().fill_width().height(BUTTON_BAR_H).background(t.surface).padding(8)) {
                vbutton("UP", { -> buttons.up(); });
            }.gap(8).align(ALIGN_CENTER);
        }
        """,
        """
        def button_bar() : element {
            return row(
                modifier()
                    .fill_width()
                    .height(BUTTON_BAR_H)
                    .background(t.surface)
                    .padding(8)
            ) {
                vbutton("UP", { -> buttons.up(); });
            }
                .gap(8)
                .align(ALIGN_CENTER);
        }
        """,
    )

    @Test
    fun aTextWithTwoArgumentsAndAHangingChain() = check(
        """
        def vbutton(words: string, action: ()()) : element {
            return text(words, modifier().grow(1.0).height(44).background(t.surface_high).corner(10).click(action))
                .size(12).bold().color(t.text).align(ALIGN_CENTER);
        }
        """,
        """
        def vbutton(words: string, action: ()()) : element {
            return text(
                words,
                modifier()
                    .grow(1.0)
                    .height(44)
                    .background(t.surface_high)
                    .corner(10)
                    .click(action)
            )
                .size(12)
                .bold()
                .color(t.text)
                .align(ALIGN_CENTER);
        }
        """,
    )

    @Test
    fun aModifierOfTwoCallsBreaksAndOfOneCallStays() = check(
        """
        def f() {
            column(modifier().fill()) { a(); }
            spacer(modifier().height(4));
            card(modifier().fill_width().padding(16)) { b(); }
        }
        """,
        """
        def f() {
            column(modifier().fill()) { a(); }
            spacer(modifier().height(4));
            card(
                modifier()
                    .fill_width()
                    .padding(16)
            ) { b(); }
        }
        """,
    )

    @Test
    fun oneCallHangingOnABrokenCallStaysOnItsLine() = check(
        """
        text(words, modifier().padding(10, 5).corner(12)).size(13);
        """,
        """
        text(
            words,
            modifier()
                .padding(10, 5)
                .corner(12)
        ).size(13);
        """,
    )

    @Test
    fun aCallThatFitsStaysOnOneLine() = same(
        """
        def f() {
            text(name, style_of(title), 4);
            t := gui.current_theme();
            buttons.up();
            x := words.trim().size();
        }
        """,
    )

    // ---------------------------------------------------------------- blocks

    @Test
    fun aOneLineBlockWithOneStatementStays() = same(
        """
        component {
            single { replaceable<clock>() { return system_clock(); } }
        }
        def box(v: long) : modifier {
            if(v == 1) { return wide; }
            screen<to_flight>()   { flight_screen(nav); };
            vbutton("UP", { -> buttons.up(); });
            return narrow;
        }
        """,
    )

    @Test
    fun aOneLineBlockWithSeveralStatementsIsOpened() = check(
        """
        def has_ctrl() : bool { hold : long = modifiers / 2; return (hold % 2) == 1; }
        def f() {
            if(found < least) { least = found; best = i; }
            run({ p: path -> p.to(0, 1); p.to(1, 1); });
            group("a") { item("one") { x(); } item("two") { y(); } }
            if(a) { x(); } else { y(); }
        }
        """,
        """
        def has_ctrl() : bool {
            hold : long = modifiers / 2;
            return (hold % 2) == 1;
        }
        def f() {
            if(found < least) {
                least = found;
                best = i;
            }
            run({ p: path ->
                p.to(0, 1);
                p.to(1, 1);
            });
            group("a") {
                item("one") { x(); }
                item("two") { y(); }
            }
            if(a) { x(); } else { y(); }
        }
        """,
    )

    @Test
    fun aBlockOverSeveralLinesGetsItsBracesOnTheirOwnLines() = check(
        """
        def f() { a();
            b(); }
        """,
        """
        def f() {
            a();
            b();
        }
        """,
    )

    @Test
    fun theResultTypeOfALambdaStaysWithItsArrow() = same(
        """
        order.sort({ a: int, b: int -> (double)
            return a.value - b.value;
        });
        """,
    )

    // ---------------------------------------------------------------- indentation

    @Test
    fun indentationComesFromTheBrackets() = check(
        """
        class point {
        x : int;
        	y : int;
              def sum() : int {
          return x +
        y;
        }
        }
        """,
        """
        class point {
            x : int;
            y : int;
            def sum() : int {
                return x +
                    y;
            }
        }
        """,
    )

    @Test
    fun bracketsOpenedOnOneLineGiveOneLevel() = same(
        """
        run(names, { name ->
            print(name);
        });
        values := [
            1,
            2
        ];
        """,
    )

    @Test
    fun linesThatGoOn() = same(
        """
        class fixed : clock {
            fixed(now: long)
                -> base(now) {
                ready = 1;
            }

            def f() : string {
                if(a)
                    return "a";
                else
                    b();
                total := first
                    + second
                    + third;
                return text(words)
                    .size(12)
                    .bold();
            }
        }
        """,
    )

    @Test
    fun argumentsOverSeveralLinesStandBetweenTheBrackets() = check(
        """
        def long_function(first: long,
                          second: long) : long {
            draw_line(x1, y1,
                      x2, y2);
            if(a
               && b) { return 1; }
            return 0;
        }
        """,
        """
        def long_function(
            first: long,
            second: long
        ) : long {
            draw_line(
                x1, y1,
                x2, y2
            );
            if(a
                && b) { return 1; }
            return 0;
        }
        """,
    )

    @Test
    fun anArgumentOverSeveralLinesPutsEveryArgumentOnItsOwnLine() = check(
        """
        store.save(name, "a" + first
                   + second, 4);
        """,
        """
        store.save(
            name,
            "a" + first
                + second,
            4
        );
        """,
    )

    // ---------------------------------------------------------------- comments, blank lines, line ends

    @Test
    fun commentsMoveWithTheCode() = check(
        """
        class a {
        /**
         * What it is for.
         *   - a list
         */
        def f() {
              // why
              x := 1;      // the first line of a remark
                           // and its second line
            /* a
               b */
        }
        }
        """,
        """
        class a {
            /**
             * What it is for.
             *   - a list
             */
            def f() {
                // why
                x := 1;      // the first line of a remark
                             // and its second line
                /* a
                   b */
            }
        }
        """,
    )

    @Test
    fun emptyLinesAndTheEndOfTheFile() {
        assertEquals("mod a;\n\n\nx := 1;\n", formatted("\n\nmod a;   \n\n\n\n\n\nx := 1;\t\n\n\n"))
        assertEquals("mod a;\n", formatted("mod a;"))
        assertEquals("", formatted("  \n \n"))
        assertEquals("", formatted(""))
    }

    @Test
    fun theLineEndsOfTheFileAreKept() {
        assertEquals("class a {\r\n    x : int;\r\n}\r\n", formatted("class a {\r\nx : int;\r\n}"))
        assertEquals("class a {\n    x : int;\n}\n", formatted("class a {\nx : int;\n}"))
    }

    @Test
    fun spacesInsideALineAreNotTouched() = same(
        """
        screen<to_flight>()   { flight_screen(nav); };
        screen<to_jam>()      { jam_screen(nav); };
        x:=a+b ;
        y  :=  f( 1,2 );
        """,
    )

    // ---------------------------------------------------------------- imports

    @Test
    fun anImportListIsWrittenOneModuleOnALine() {
        val list = ImportList.text(listOf("std.testing", "main"))
        assertEquals("mod a;\n\n$list\n", formatted("mod a;\n\nimport ( std.testing, main )\n"))
        assertEquals("mod a;\n\n$list\n", formatted("mod a;\n\nimport(std . testing,\n   main)\n"))
        assertEquals("$list as g\n", formatted("import ( std.testing, main ) as g\n"))
        assertEquals("$list;\n", formatted("import ( std.testing, main );\n"))
    }

    @Test
    fun anImportListWithACommentIsKept() = same(
        """
        import ( std.io, // files
            main )
        """,
    )

    // ---------------------------------------------------------------- long lines

    @Test
    fun aLongCallGetsOneArgumentOnALine() = check(
        """
        def f() {
            p.outline(left_on(x, w, h), top_on(y, w, h), wide_on(w, h), tall_on(w, h), radius_on(w, h), thickness, colour);
        }
        """,
        """
        def f() {
            p.outline(
                left_on(x, w, h),
                top_on(y, w, h),
                wide_on(w, h),
                tall_on(w, h),
                radius_on(w, h),
                thickness,
                colour
            );
        }
        """,
    )

    @Test
    fun aLongChainGetsOneCallOnALine() = check(
        """
        def f() {
            found := gui.current_theme().palette_for(window_kind).shade_of(selected_colour_name).blended_with(other_colour, amount);
        }
        """,
        """
        def f() {
            found := gui.current_theme()
                .palette_for(window_kind)
                .shade_of(selected_colour_name)
                .blended_with(other_colour, amount);
        }
        """,
    )

    @Test
    fun aLongLineWithAOneLineBlockOpensTheBlock() = check(
        """
        def f() {
            if(size < 1) { throw new illegal_argument_exception("c_memory: a block has at least 1 byte, not " + size); }
        }
        """,
        """
        def f() {
            if(size < 1) {
                throw new illegal_argument_exception("c_memory: a block has at least 1 byte, not " + size);
            }
        }
        """,
    )

    @Test
    fun aLongLineWithNoPlaceToBreakIsLeft() = same(
        """
        def f() {
            check("a name that is long: the base constructor that was chosen runs between the inits and its work is seen") {
                x();
            }
            words := "written `" + name_at(context, declared) + " := " + untyped + ";` the variable would get its type from it";
        }
        """,
    )

    // ---------------------------------------------------------------- tests written as declarations

    @Test
    fun testDeclarationsAreBlocksWithoutASemicolon() = check(
        """
        tests "basket" { b : basket; before_each { b = new basket(); } test "is empty" { expect(b.count() == 0); } tests "three" { test "sum" { x(); y(); } } }
        test "loose" { z(); }
        """,
        """
        tests "basket" {
            b : basket;
            before_each { b = new basket(); }
            test "is empty" { expect(b.count() == 0); }
            tests "three" {
                test "sum" {
                    x();
                    y();
                }
            }
        }
        test "loose" { z(); }
        """,
    )

    @Test
    fun aTestDeclarationWithALongNameIsLeftAndItsBlockIndented() = same(
        """
        tests "ui.login" {
            test "a name that is long: the base constructor that was chosen runs between the inits and its work is seen" {
                x();
            }

            test_run.one("a test a library makes as the program runs, with a long name of its own") {
                x();
            };
        }
        """,
    )

    // ---------------------------------------------------------------- what must not be broken

    @Test
    fun stringsGenericsAndNamesWithAModule() = same(
        """
        def f(items: map<string, list<int>>) : std.io#file {
            a := "total: ${'$'}{ a + b } ${'$'}unit { not a block ( ";
            b := new pair<T, R>(mine[i], theirs[i]);
            if(a < b && c > d) { return null; }
            return std.io#file.open("x");
        }
        """,
    )

    @Test
    fun aFileBeingTypedOnlyGetsItsIndentation() = check(
        """
        def f() {
        if(a) { x(); y();
        row(modifier().a().b().c()
        """,
        """
        def f() {
            if(a) { x(); y();
                row(modifier().a().b().c()
        """,
    )

    // ---------------------------------------------------------------- defaults, names, `...`, `in`

    /** The forms as the compiler's tests write them (tests/suite/functions, tests/suite/language) are in the style. */
    @Test
    fun defaultsNamedArgumentsDotsAndInStayAsTheyAreWritten() = same(
        """
        def pad(text: string, width: long = 8, with: char = '.') : string {
            return text;
        }

        def total(first: long, values: long...) : long {
            return first;
        }

        def apply(n: long, change: (long)(long) = { x -> x * 2 }) : long {
            return change(n);
        }

        def fresh(into: list<string> = new list<string>()) : list<string> {
            return into;
        }

        class crate base box {
            crate(side: long) -> base(side, label: "crate") { }
        }

        def main() {
            expect(pad("a", with: '+', width: 4)).named("names in another order").should_be("a+++");
            repeat(times: 3) {
                runs = runs + 100;
            };
            made := new box(3, label: "big", height: 4).area(scale: 10);
            if("ana" in names && "@" !in email) {
                counts[word] += 1;
                counts[word]++;
            }
            foreach(name in names) {
                if(name !in seen) {
                    seen.add(name);
                }
            }
            titles := people.map { it.name };
        }
        """,
    )

    @Test
    fun aLongCallWithNamedArgumentsKeepsEachNameWithItsValue() = check(
        """
        def f() {
            shown := framed(text: title_of(selected_item, in_language), around: border_character_for(theme), more: first_note);
        }

        def framed_long(text: string, around: char = border_character_for(default_theme), fill: char = ' ', more: string...) : string {
            return text;
        }
        """,
        """
        def f() {
            shown := framed(
                text: title_of(selected_item, in_language),
                around: border_character_for(theme),
                more: first_note
            );
        }

        def framed_long(
            text: string,
            around: char = border_character_for(default_theme),
            fill: char = ' ',
            more: string...
        ) : string {
            return text;
        }
        """,
    )
}
