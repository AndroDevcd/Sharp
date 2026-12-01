/*
 * InheritanceLinks - from an interface down to the classes that implement it, and back up.
 *
 * WHAT THIS IS FOR
 *   `clock.now_ms()` says what a clock can do; the code that does it is in some class below, and
 *   nothing in the interface's text says which. The compiler's index knows every class with its
 *   base and its interfaces, and this turns that into the links the editor draws in the gutter:
 *
 *     v interface clock {                     implemented by wall_clock, fixed_clock
 *     v     def now_ms() : _int64;            implemented in wall_clock, fixed_clock
 *       }
 *       class wall_clock : clock {
 *     ^     override def now_ms() : _int64 {  implements clock.now_ms
 *
 *   The same goes for a class and the classes based on it ("has subclasses", "overridden in",
 *   "overrides"): one rule for both.
 *
 *     DOWN   on an interface or a class: every class below it, however far below
 *            on a function of it: the function of that name in each class below that writes one
 *     UP     on a function of a class: the nearest function of that name in a class it is based
 *            on or an interface it names
 *     BOTH   a function that does both (an override that is overridden again): one mark, up first
 *
 *   "The function of that name" is decided by name and number of parameters, as "Implement
 *   members" decides it (sharp.ide.members). Constructors and static functions take no part.
 *
 *   Pure functions over a FileView / RunIndex. All offsets are in the text the compiler read; the
 *   platform side moves them (SharpInheritanceLineMarker.kt). A word that was edited since the
 *   compiler read the file has no mark.
 */
package sharp.ide.inheritance

import sharp.ide.editor.FileView
import sharp.ide.index.ClassInfo
import sharp.ide.index.FunctionInfo
import sharp.ide.index.RunIndex
import sharp.ide.usages.UsagePlace
import sharp.ide.usages.Usages
import java.util.Collections
import java.util.WeakHashMap

enum class InheritanceKind { DOWN, UP, BOTH }

/** One gutter mark: on the name at [from, to) of the file, with its words and the places it leads to. */
class InheritanceMark(
    val kind: InheritanceKind,
    val from: Int,
    val to: Int,
    val tooltip: String,
    val targets: List<UsagePlace>,
    /** The thing above is an interface or a function without a body (it is "implemented"); else it is "overridden". */
    val implements: Boolean,
)

object InheritanceLinks {
    private const val MAX_NAMED = 4

    /** For each class id: every class below it, nearest first as far as that is known; worked out once for a run's index. */
    private val below: MutableMap<RunIndex, Map<String, List<ClassInfo>>> = Collections.synchronizedMap(WeakHashMap())

    /** Every class that is based on `c` or names it as an interface, directly or through others. */
    fun classesBelow(index: RunIndex, c: ClassInfo): List<ClassInfo> = belowOf(index)[c.id] ?: emptyList()

    private fun belowOf(index: RunIndex): Map<String, List<ClassInfo>> = below.getOrPut(index) {
        // who is directly below whom ...
        val direct = HashMap<String, MutableList<ClassInfo>>()
        for (c in index.allClasses) {
            val above = ArrayList<ClassInfo>()
            c.base?.let { index.classOf(it) }?.let { above.add(it) }
            c.interfaces.mapNotNull { index.classOf(it) }.forEach { above.add(it) }
            for (parent in above) if (parent.id != c.id) direct.getOrPut(parent.id) { ArrayList() }.add(c)
        }
        // ... and from there everything below, level by level (a class is listed once; a cycle ends)
        val all = HashMap<String, List<ClassInfo>>()
        for (id in direct.keys) {
            val found = LinkedHashMap<String, ClassInfo>()
            var level: List<ClassInfo> = direct[id] ?: emptyList()
            while (level.isNotEmpty()) {
                val next = ArrayList<ClassInfo>()
                for (c in level) {
                    if (c.id == id || found.containsKey(c.id)) continue
                    found[c.id] = c
                    direct[c.id]?.let { next.addAll(it) }
                }
                level = next
            }
            all[id] = found.values.sortedWith(compareBy({ index.fileNameOf(it.file) }, { it.at.from }))
        }
        all
    }

    /** The classes `c` is based on and the interfaces it names, nearest first, each once. */
    fun classesAbove(index: RunIndex, c: ClassInfo): List<ClassInfo> {
        val found = LinkedHashMap<String, ClassInfo>()
        var level: List<ClassInfo> = listOf(c)
        while (level.isNotEmpty()) {
            val next = ArrayList<ClassInfo>()
            for (current in level) {
                val above = ArrayList<ClassInfo>()
                current.base?.let { index.classOf(it) }?.let { above.add(it) }
                current.interfaces.mapNotNull { index.classOf(it) }.forEach { above.add(it) }
                for (parent in above) {
                    if (parent.id == c.id || found.containsKey(parent.id)) continue
                    found[parent.id] = parent
                    next.add(parent)
                }
            }
            level = next
        }
        return found.values.toList()
    }

    private fun takesPart(f: FunctionInfo): Boolean = !f.isConstructor && !f.isStatic && !f.isExtension
    private fun keyOf(f: FunctionInfo) = f.name + "/" + f.parameters.size
    private fun same(f: FunctionInfo, c: ClassInfo): FunctionInfo? = c.functions.firstOrNull { takesPart(it) && keyOf(it) == keyOf(f) }

    /** The functions that implement or override `f` in the classes below its class. */
    fun functionsBelow(index: RunIndex, f: FunctionInfo): List<FunctionInfo> {
        val owner = f.owner ?: return emptyList()
        if (!takesPart(f)) return emptyList()
        return classesBelow(index, owner).mapNotNull { same(f, it) }
    }

    /** The function `f` implements or overrides: the nearest one of its name above its class; null when there is none. */
    fun functionAbove(index: RunIndex, f: FunctionInfo): FunctionInfo? {
        val owner = f.owner ?: return null
        if (!takesPart(f)) return null
        return classesAbove(index, owner).firstNotNullOfOrNull { same(f, it) }
    }

    private fun place(d: sharp.ide.index.Declaration) = UsagePlace(d.file, d.at.from, d.at.to, true)

    /** `wall_clock, fixed_clock` - at most a few names, then how many more. */
    private fun named(names: List<String>): String =
        if (names.size <= MAX_NAMED) names.joinToString(", ") else names.take(MAX_NAMED).joinToString(", ") + " and ${names.size - MAX_NAMED} more"

    /** Is the word the compiler saw at [from, to) still that word in the text now? */
    private fun stands(view: FileView, from: Int, to: Int): Boolean {
        val old = view.snapshot ?: return false
        val now = view.map?.mapRange(from, to) ?: return false
        if (from < 0 || to > old.length) return false
        return Usages.nameStandsAt(view.text, now.start, now.end, old.substring(from, to))
    }

    /** Every inheritance mark of the view's file. */
    fun marks(view: FileView): List<InheritanceMark> {
        val file = view.file ?: return emptyList()
        val index = view.index
        val marks = ArrayList<InheritanceMark>()

        for (c in index.allClasses) {
            if (c.file != file || c.isEnum) continue

            // ---- the class or interface itself: who is below it
            val lower = classesBelow(index, c)
            if (lower.isNotEmpty()) {
                val words = (if (c.isInterface) "Implemented by " else "Based on by ") + named(lower.map { it.name })
                marks.add(InheritanceMark(InheritanceKind.DOWN, c.at.from, c.at.to, words, lower.map(::place), c.isInterface))
            }

            // ---- its functions: what is below each, and what is above it
            for (f in c.functions) {
                if (f.file != file || !takesPart(f)) continue
                val down = functionsBelow(index, f)
                val up = functionAbove(index, f)
                if (down.isEmpty() && up == null) continue

                val implemented = c.isInterface || f.isAbstract
                val downWords = if (down.isEmpty()) "" else
                    (if (implemented) "Implemented in " else "Overridden in ") + named(down.map { it.owner?.name ?: "?" })
                val upImplements = up != null && (up.owner?.isInterface == true || up.isAbstract)
                val upWords = if (up == null) "" else
                    (if (upImplements) "Implements " else "Overrides ") + (up.owner?.name ?: "?") + "." + up.name

                marks.add(when {
                    up == null -> InheritanceMark(InheritanceKind.DOWN, f.at.from, f.at.to, downWords, down.map(::place), implemented)
                    down.isEmpty() -> InheritanceMark(InheritanceKind.UP, f.at.from, f.at.to, upWords, listOf(place(up)), upImplements)
                    else -> InheritanceMark(InheritanceKind.BOTH, f.at.from, f.at.to, "$upWords; " + downWords.replaceFirstChar { it.lowercase() },
                        listOf(place(up)) + down.map(::place), upImplements)
                })
            }
        }
        return marks.filter { stands(view, it.from, it.to) }.sortedBy { it.from }
    }
}
