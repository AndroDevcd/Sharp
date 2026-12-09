/*
 * WHAT A PROFILED RUN FOUND: the VM's profile file, read
 *
 * A program built with `-profile` times its functions and, when the environment variable
 * SHARP_PROFILE_FILE names a file, writes the table there as it ends (runtime/interrupts/timings.cpp).
 * Lines of fields with a tab between them:
 *
 *     sharp-profile <tab> 1
 *     clock_ns <tab> N <tab> timed_ns <tab> N <tab> threads <tab> N <tab> call_cost_ns <tab> N <tab> collections <tab> N <tab> collector_ns <tab> N
 *     own_ns <tab> whole_ns <tab> calls <tab> waited_ns <tab> line <tab> file <tab> name          one line a function
 *
 *     ProfileRow     one function (or one name: `@profile("the router")`, a timed block): its times, its
 *                    calls, and where it is written
 *     ProfileData    the rows and the heading's numbers; `parse` reads the file's text
 *
 * Nothing here knows the IDE: it is tested as plain Kotlin (SharpProfileDataTest).
 */
package sharp.ide.profile

import java.util.Locale

class ProfileRow(
    /** As the VM names it: `app#fib`, `std#list<_int64>.add`; a name in quotes for what is no function. */
    val name: String,
    /** Nanoseconds spent in it, without the timed functions it called. */
    val ownNanos: Double,
    /** ... and with them. */
    val wholeNanos: Double,
    val calls: Long,
    /** Nanoseconds it stood still because another fiber had its thread or its lock. */
    val waitedNanos: Double,
    /** The file it is written in, as the executable has it ("" when it has none). */
    val file: String,
    /** Its first line with code, counted from 1 (0: not known). */
    val line: Int,
) {
    val ownNanosACall: Double get() = if (calls > 0) ownNanos / calls else 0.0
    val hasPlace: Boolean get() = file.isNotEmpty() && line > 0

    /** The file's name alone, with the line: `devices.sharp:42` ("" without a place). */
    val placeText: String get() = if (hasPlace) file.substringAfterLast('/').substringAfterLast('\\') + ":" + line else ""

    companion object {
        private const val WRITTEN_FOR = " written for "

        /**
         * The source file that code was WRITTEN FOR, when `file` is not a file but the compiler's word
         * for code it or a generator wrote (`json_generator for user written for C:/shop/src/user.sharp`);
         * null for a real file.
         */
        fun writtenFor(file: String): String? {
            val at = file.indexOf(WRITTEN_FOR)
            return if (at < 0) null else file.substring(at + WRITTEN_FOR.length).trim().ifEmpty { null }
        }
    }
}

class ProfileData(
    val rows: List<ProfileRow>,
    val clockNanos: Double,
    val timedNanos: Double,
    val threads: Int,
    val callCostNanos: Double,
    val collections: Long,
    val collectorNanos: Double,
) {
    /** The share of all timed time that is this row's own, 0..100. */
    fun ownPercent(row: ProfileRow): Double = if (timedNanos > 0) row.ownNanos * 100.0 / timedNanos else 0.0

    /** The line above the table. */
    val summary: String
        get() {
            val text = StringBuilder()
            text.append(seconds(clockNanos)).append(" s on the clock, ").append(seconds(timedNanos)).append(" s timed in ")
                .append(rows.size).append(if (rows.size == 1) " function" else " functions")
                .append(" on ").append(threads).append(if (threads == 1) " thread" else " threads")
            if (callCostNanos > 0) text.append("; timing a call costs ").append(String.format(Locale.ROOT, "%.0f", callCostNanos)).append(" ns, taken out")
            if (collections > 0) {
                text.append("; the collector ran ").append(collections).append(if (collections == 1L) " time" else " times")
                    .append(" (").append(milliseconds(collectorNanos)).append(" ms)")
            }
            return text.toString()
        }

    companion object {
        const val HEADING = "sharp-profile"

        fun seconds(nanos: Double): String = String.format(Locale.ROOT, "%.3f", nanos / 1e9)
        fun milliseconds(nanos: Double): String = String.format(Locale.ROOT, "%.3f", nanos / 1e6)
        fun percentText(percent: Double): String = String.format(Locale.ROOT, "%.1f%%", percent)

        /** A whole number with its thousands apart: 1,234,567. */
        fun grouped(number: Long): String = String.format(Locale.ROOT, "%,d", number)

        /** The file's text as data; null when it is not a profile this plugin can read. */
        fun parse(text: String): ProfileData? {
            val lines = text.split('\n').map { it.trimEnd('\r') }.filter { it.isNotEmpty() }
            if (lines.size < 2) return null
            val first = lines[0].split('\t')
            if (first.size < 2 || first[0] != HEADING || first[1] != "1") return null

            // the heading: a name, then its number, again and again
            val facts = HashMap<String, Double>()
            val fields = lines[1].split('\t')
            var at = 0
            while (at + 1 < fields.size) {
                fields[at + 1].toDoubleOrNull()?.let { facts[fields[at]] = it }
                at += 2
            }

            val rows = ArrayList<ProfileRow>()
            for (line in lines.drop(2)) {
                // (the name is last, and may hold anything but a tab)
                val parts = line.split('\t', limit = 7)
                if (parts.size < 7) continue
                val own = parts[0].toDoubleOrNull() ?: continue
                val whole = parts[1].toDoubleOrNull() ?: continue
                val calls = parts[2].toLongOrNull() ?: continue
                val waited = parts[3].toDoubleOrNull() ?: 0.0
                rows += ProfileRow(parts[6], own, whole, calls, waited, parts[5].replace('\\', '/'), parts[4].toIntOrNull() ?: 0)
            }
            return ProfileData(
                rows = rows,
                clockNanos = facts["clock_ns"] ?: 0.0,
                timedNanos = facts["timed_ns"] ?: rows.sumOf { it.ownNanos },
                threads = (facts["threads"] ?: 1.0).toInt(),
                callCostNanos = facts["call_cost_ns"] ?: 0.0,
                collections = (facts["collections"] ?: 0.0).toLong(),
                collectorNanos = facts["collector_ns"] ?: 0.0,
            )
        }
    }
}
