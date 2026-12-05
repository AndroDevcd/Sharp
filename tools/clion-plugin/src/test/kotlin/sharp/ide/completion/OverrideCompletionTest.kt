package sharp.ide.completion

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import sharp.ide.index.IndexFixture
import java.nio.file.Files
import java.nio.file.Path

/**
 * THE FUNCTIONS A CLASS CAN OVERRIDE, OFFERED WHILE A MEMBER IS TYPED - WITHOUT THE PLATFORM
 *
 * The index is the compiler's real output for `index-fixtures/overrides/source.sharp`: an interface of an
 * interface (`clock : named`), a class with a function without a body (`shape`, Sharp's abstract class), a
 * class below one that already overrides (`tile base square`), a generic interface (`ranked<T>`). Every
 * question is asked of a STALE index: the line is typed into the class since the compiler ran.
 */
class OverrideCompletionTest {
    private lateinit var temp: Path
    private lateinit var parts: IndexFixture.Loaded
    private val saved: String get() = parts.fixture.savedText

    @Before
    fun setUp() {
        temp = Files.createTempDirectory("sharp-overrides")
        parts = IndexFixture("overrides").load(temp, "/work/parts.sharp")
    }

    @After
    fun tearDown() {
        temp.toFile().deleteRecursively()
    }

    /** Everything offered with `typed` on a new line right after `line` (a class's first line, its `{` included). */
    private fun after(line: String, typed: String, extra: String = ""): List<Candidate> {
        val at = saved.indexOf(line + "\n")
        require(at >= 0) { "no `$line`" }
        val start = at + line.length + 1
        val text = saved.substring(0, start) + extra + "    " + typed + "\n" + saved.substring(start)
        return CompletionEngine.complete(parts.view(text), text, start + extra.length + 4 + typed.length).candidates
    }

    private fun overrides(line: String, typed: String, extra: String = "") =
        after(line, typed, extra).filter { it.insertion == Insertion.OVERRIDE }

    private fun names(items: List<Candidate>) = items.map { it.name }.toSet()

    // ---------------------------------------------------------------- what is offered

    @Test
    fun theFunctionsOfAnInterfaceAndOfTheInterfaceItIsBasedOn() {
        val offered = overrides("class empty_clock : clock {", "")
        assertTrue(names(offered).toString(), names(offered).containsAll(setOf("now_ms", "name")))
        val now = offered.first { it.name == "now_ms" }
        assertEquals("now_ms() : _int64", now.writes)
        assertEquals("override def now_ms() : _int64 {...}", now.shownAs)
        assertEquals("the declaring type on the right", "clock", now.typeText)
        assertEquals("named", offered.first { it.name == "name" }.typeText)
    }

    @Test
    fun whatObjectGivesEveryClassIsOfferedLast() {
        val offered = overrides("class empty_clock : clock {", "")
        assertTrue(names(offered).toString(), names(offered).containsAll(setOf("to_string", "hash_code")))
        assertEquals(OverrideCompletion.OBJECT_PRIORITY, offered.first { it.name == "to_string" }.priority)
        assertEquals(OverrideCompletion.OWED_PRIORITY, offered.first { it.name == "now_ms" }.priority)
        // `equals` and `lock_object` have a body and are not `override`: they cannot be replaced
        assertFalse(names(offered).contains("equals"))
        assertFalse(names(offered).contains("lock_object"))
    }

    @Test
    fun aFunctionWithoutABodyInTheBaseClassIsOfferedFirst() {
        // `class circle base shape` - shape's `area` has no body: circle owes it (shape cannot be made with `new`)
        val offered = overrides("class circle base shape {", "ar")
        val area = offered.first { it.name == "area" }
        assertEquals("area() : decimal", area.writes)
        assertEquals("shape", area.typeText)
        assertEquals(OverrideCompletion.OWED_PRIORITY, area.priority)
        assertFalse("`label` has a body and is not `override`", names(offered).contains("label"))
        assertFalse("`made` is static", names(offered).contains("made"))
    }

    @Test
    fun aClassIsNotOfferedTheFunctionItDeclaresWithoutABodyItself() {
        assertFalse(names(overrides("class shape {", "")).contains("area"))
    }

    @Test
    fun anOverrideFurtherUpMayBeWrittenAgainButIsNotOwed() {
        val area = overrides("class tile base square {", "").first { it.name == "area" }
        assertEquals("square", area.typeText)
        assertEquals(OverrideCompletion.PRIORITY, area.priority)
        assertTrue(area.priority < OverrideCompletion.OWED_PRIORITY)
    }

    @Test
    fun theTypeArgumentsOfAGenericInterfaceArePutIn() {
        assertEquals("before(other: money) : bool", overrides("class money : ranked<money> {", "be").first { it.name == "before" }.writes)
    }

    @Test
    fun whatTheClassWritesIsLeftOut() {
        // in the index
        val half = names(overrides("class half_clock : clock {", ""))
        assertTrue(half.toString(), "now_ms" in half)
        assertFalse(half.toString(), "name" in half)
        assertFalse(names(overrides("class wall_clock : clock {", "")).contains("now_ms"))
        // and typed since the last run (name and number of parameters)
        val typed = names(overrides("class empty_clock : clock {", "", extra = "    override def now_ms() : _int64 { return 0; }\n\n"))
        assertFalse(typed.toString(), "now_ms" in typed)
        assertTrue(typed.toString(), "name" in typed)
    }

    // ---------------------------------------------------------------- where

    @Test
    fun afterDefOrOverrideOnlyTheOverridesAreOffered() {
        for (typed in listOf("def ", "override ", "override def ", "public def ", "def no")) {
            val all = after("class empty_clock : clock {", typed)
            assertTrue(typed + ": " + names(all), all.isNotEmpty() && all.all { it.insertion == Insertion.OVERRIDE })
        }
        assertTrue("`static` cannot go with `override`", overrides("class empty_clock : clock {", "static def ").isEmpty())
    }

    @Test
    fun whereAMemberStartsAnOverridableFunctionIsListedOnceAsTheOverride() {
        // `area` is square's override, inherited by tile: before, it came twice - the override, and the
        // plain function to call. A call cannot start a member, so only the override is there
        val area = after("class tile base square {", "ar").filter { it.name == "area" }
        assertEquals(area.map { it.shownAs ?: it.name }.toString(), 1, area.size)
        assertEquals(Insertion.OVERRIDE, area.single().insertion)
        // the same for an interface's function; and one that cannot be overridden (shape's `label` has a
        // body and is not `override`) is not offered there at all
        assertEquals(1, after("class empty_clock : clock {", "now").count { it.name == "now_ms" })
        val lab = after("class circle base shape {", "lab").filter { it.name == "label" && it.kind == CandidateKind.METHOD }
        assertTrue(lab.map { "${it.kind} ${it.insertion} ${it.shownAs}" }.toString(), lab.isEmpty())
        // a field's name is still offered there: `side` is the base class's
        assertTrue(after("class tile base square {", "si").any { it.name == "side" })
    }

    @Test
    fun inAFunctionOfTheClassTheInheritedFunctionIsAPlainNameAgain() {
        val inside = after("class tile base square {", "    ar", extra = "    def f() {\n")
        assertTrue(inside.none { it.insertion == Insertion.OVERRIDE })
        assertTrue(inside.map { it.name }.toString(), inside.any { it.name == "area" && it.insertion != Insertion.OVERRIDE })
    }

    @Test
    fun nothingInsideAFunctionOutsideAClassOrInAnInterface() {
        assertTrue(overrides("    override def now_ms() : _int64 {", "n").isEmpty())
        assertTrue(overrides("interface clock : named {", "").isEmpty())
        val at = saved.indexOf("def main")
        val text = saved.substring(0, at) + "no\n" + saved.substring(at)
        assertTrue(CompletionEngine.complete(parts.view(text), text, at + 2).candidates.none { it.insertion == Insertion.OVERRIDE })
    }

    // ---------------------------------------------------------------- the text written

    private fun written(before: String, name: String, signature: String): String {
        val text = before + name + "\n}"
        val plan = OverrideCompletion.plan(text, before.length, before.length + name.length, signature)
        val result = plan.change.applyTo(text)
        return result.substring(0, plan.caret) + "|" + result.substring(plan.caret)
    }

    @Test
    fun theWholeMemberWithAnEmptyBodyAndTheCaretInside() {
        assertEquals("class a : clock {\n    override def now_ms() : _int64 {\n        |\n    }\n}",
            written("class a : clock {\n    ", "now_ms", "now_ms() : _int64"))
    }

    @Test
    fun theWordsAlreadyTypedAreKept() {
        val member = "now_ms() : _int64 {\n        |\n    }\n}"
        assertEquals("c {\n    override def $member", written("c {\n    override def ", "now_ms", "now_ms() : _int64"))
        assertEquals("c {\n    override def $member", written("c {\n    override ", "now_ms", "now_ms() : _int64"))
        assertEquals("c {\n    override def $member", written("c {\n    def ", "now_ms", "now_ms() : _int64"))
        assertEquals("c {\n    public override def $member", written("c {\n    public def ", "now_ms", "now_ms() : _int64"))
        assertEquals("c {\n    public override def $member", written("c {\n    public ", "now_ms", "now_ms() : _int64"))
    }

    @Test
    fun theIndentOfANestedClassIsFollowed() {
        assertEquals("\tclass b {\n\t\toverride def f() {\n\t\t    |\n\t\t}\n}", written("\tclass b {\n\t\t", "f", "f()"))
    }
}
