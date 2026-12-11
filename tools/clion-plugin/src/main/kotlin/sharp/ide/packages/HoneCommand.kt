/*
 * HONECOMMAND: where `hone` is on this machine and how to start it
 *
 * `hone` (hone.cmd on Windows) is installed in the same bin folder as the VM: <home>/bin. A machine
 * whose Sharp is older, or a person who put hone somewhere else, has it on the PATH. No IDE classes here.
 */
package sharp.ide.packages

import java.nio.file.Files
import java.nio.file.Paths

object HoneCommand {

    /**
     * The hone to run: the one beside the configured Sharp (`sharpHome`/bin), else the first one on the PATH.
     * Null when there is none. `exists` stands for the disk.
     */
    fun find(
        sharpHome: String?,
        windows: Boolean = System.getProperty("os.name", "").lowercase().contains("win"),
        pathVariable: String? = System.getenv("PATH"),
        exists: (String) -> Boolean = { Files.isRegularFile(Paths.get(it)) },
    ): String? {
        val names = if (windows) listOf("hone.cmd", "hone.exe", "hone.bat") else listOf("hone")
        if (!sharpHome.isNullOrBlank()) {
            val bin = SharpPackages.normalise(sharpHome) + "/bin"
            names.map { "$bin/$it" }.firstOrNull(exists)?.let { return it }
        }
        val separator = if (windows) ';' else ':'
        for (folder in (pathVariable ?: "").split(separator)) {
            val clean = folder.trim().trim('"')
            if (clean.isEmpty()) continue
            names.map { SharpPackages.normalise(clean) + "/" + it }.firstOrNull(exists)?.let { return it }
        }
        return null
    }

    /** The command line that runs `hone <arguments>`: a `.cmd` or `.bat` file goes through cmd.exe. */
    fun commandLine(hone: String, arguments: List<String>): List<String> {
        val lower = hone.lowercase()
        return if (lower.endsWith(".cmd") || lower.endsWith(".bat")) listOf("cmd.exe", "/c", hone.replace('/', '\\')) + arguments
        else listOf(hone) + arguments
    }

    /** What to say when [find] found nothing. */
    fun notFoundText(): String =
        "hone was not found beside Sharp's compiler (<sharp home>/bin) or on the PATH. Install Sharp's newest build: " +
            "windows/win-install.cmd or linux/unix-install.sh from the newest release zip (they put hone in the bin folder), " +
            "or `python build.py install` in the Sharp repository."
}
