/*
 * EVERY GROUP OF THE PROGRAM, FOR THE HELP WITH GROUP NAMES
 *
 * The help with group names (completion of `tests "ui.`, the duplicate and missing-parent marks,
 * Ctrl+click on a parent, the arrows between a parent and its children in other files) needs the
 * groups of the WHOLE program a file belongs to, as they are typed - not as the last compiler run saw
 * them. The compiler lists them too (declarations.json `tests`, read for Go to Symbol), but a run is
 * seconds behind the keyboard; reading the files with the plugin's own reader (SharpTestTargets) is
 * exact - the same rules: dotted names at the top of a file, nesting, the file's group of loose tests -
 * and costs one lexer pass per file that changed.
 *
 * WHICH FILES: the build the file belongs to - the folder a Run on it means
 * (SharpProgramFolders.folderToRun): a Sharp project's .sharp files (its tests folder included, its
 * ignored folders and build/ left out, the libraries it names left out: a library's tests are never
 * collected), or a plain folder's files as its tests run reads them (SharpProgramFolders.excludedInATestsBuild);
 * and the file itself in any case.
 *
 * WHICH TEXT: the editor's, for a file that is open (or loaded); the disk's for the others.
 *
 * WHEN IT IS READ AGAIN: the platform asks on every key press, for every name in the file, so nothing
 * is worked out twice for the same state. Two counters say what changed: one for the files on disk
 * (created, deleted, moved, renamed, written - a VFS listener) and one per file typed into (a document
 * listener). The groups of "every other file" of a file are kept until a file other than it changes;
 * the build's folder and its list of files until something changes on disk or in the settings.
 */
package sharp.ide.testing

import com.intellij.openapi.Disposable
import com.intellij.openapi.components.Service
import com.intellij.openapi.components.service
import com.intellij.openapi.editor.EditorFactory
import com.intellij.openapi.editor.event.DocumentEvent
import com.intellij.openapi.editor.event.DocumentListener
import com.intellij.openapi.fileEditor.FileDocumentManager
import com.intellij.openapi.project.Project
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.VirtualFile
import com.intellij.openapi.vfs.VirtualFileManager
import com.intellij.openapi.vfs.newvfs.BulkFileListener
import com.intellij.openapi.vfs.newvfs.events.VFileContentChangeEvent
import com.intellij.openapi.vfs.newvfs.events.VFileEvent
import sharp.ide.execution.SharpProgramFolders
import sharp.ide.paths.ProgramFiles
import sharp.ide.paths.ProgramSettings
import sharp.ide.project.SharpProjectFile
import sharp.ide.project.SharpProjectFiles
import sharp.ide.settings.SharpProjectSettings
import java.io.File
import java.nio.charset.StandardCharsets
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicLong

@Service(Service.Level.PROJECT)
class SharpTestGroups(private val project: Project) : Disposable {

    private class Read(val stamp: String, val groups: List<KnownGroup>)
    private val byPath = ConcurrentHashMap<String, Read>()

    /** What is kept is valid while its key is the key of now. */
    private class Kept<T>(val key: String, val value: T)
    private val listByFolder = ConcurrentHashMap<String, Kept<List<String>>>()
    private val buildByFile = ConcurrentHashMap<String, Kept<Pair<String, SharpProjectFile?>?>>()
    private val othersByFile = ConcurrentHashMap<String, Kept<List<KnownGroup>>>()

    /** Changes on disk (and of what decides the build: settings.json, folders). */
    private val diskChanges = AtomicLong()
    /** Changes typed into documents of .sharp files: all of them, and per file. */
    private val typed = AtomicLong()
    private val typedInto = ConcurrentHashMap<String, Long>()

    /** For tests: how often the groups of the other files were gathered (not taken from what is kept). */
    val gatherings = AtomicLong()

    init {
        project.messageBus.connect(this).subscribe(VirtualFileManager.VFS_CHANGES, object : BulkFileListener {
            override fun after(events: List<VFileEvent>) {
                if (events.any { matters(it) }) diskChanges.incrementAndGet()
            }
        })
        EditorFactory.getInstance().eventMulticaster.addDocumentListener(object : DocumentListener {
            override fun documentChanged(event: DocumentEvent) {
                val file = FileDocumentManager.getInstance().getFile(event.document) ?: return
                if (!file.name.endsWith(".sharp")) return
                typedInto.merge(ProgramFiles.normalise(file.path), 1L, Long::plus)
                typed.incrementAndGet()
            }
        }, this)
    }

    override fun dispose() {}

    /** A change to the content of anything but a .sharp file or a settings.json does not change the groups; any other event may. */
    private fun matters(event: VFileEvent): Boolean {
        if (event !is VFileContentChangeEvent) return true
        val path = event.path
        return path.endsWith(".sharp") || path.endsWith("/" + SharpProjectFiles.FILE_NAME)
    }

    /** What decides the build besides the files: the program folders and the folders left out. */
    private fun settingsKey(): Int {
        val state = project.service<SharpProjectSettings>().state
        return state.sourceRoots.hashCode() * 31 + state.excludedFolders.hashCode()
    }

    private fun diskKey(): String = "${diskChanges.get()}:${settingsKey()}"

    /** Every group of the build `file` belongs to; `file`'s own from `currentText` (the editor's text now). */
    fun groupsAround(file: VirtualFile, currentText: CharSequence): List<KnownGroup> {
        val path = ProgramFiles.normalise(file.path)
        val own = TestGroupChecks.known(SharpTestTargets.scan(currentText, file.name), path, currentText)
        return own + othersAround(file)
    }

    /**
     * What `othersAround(file)` depends on, as one text: when it is the same as before, so are the
     * groups of the other files (kept beside a result worked out from them, it says when that is stale).
     */
    fun othersKey(file: VirtualFile): String {
        val path = ProgramFiles.normalise(file.path)
        return diskKey() + ":" + (typed.get() - (typedInto[path] ?: 0L))
    }

    /** The groups of every file of `file`'s build except `file` itself (kept until another file changes). */
    fun othersAround(file: VirtualFile): List<KnownGroup> {
        val path = ProgramFiles.normalise(file.path)
        val key = othersKey(file)
        othersByFile[path]?.let { if (it.key == key) return it.value }
        gatherings.incrementAndGet()
        val result = ArrayList<KnownGroup>()
        for (other in filesOfBuild(file)) {
            if (other == path) continue
            result.addAll(groupsOf(other))
        }
        othersByFile[path] = Kept(key, result)
        return result
    }

    /** The folder whose tests build `file` is part of, and that build's project (null: a plain folder). */
    fun buildOf(file: VirtualFile): Pair<String, SharpProjectFile?>? {
        val path = ProgramFiles.normalise(file.path)
        val key = diskKey()
        buildByFile[path]?.let { if (it.key == key) return it.value }
        val build = SharpProgramFolders.folderToRun(project, file)?.let { folder -> folder to SharpProjectFiles.read(folder) }
        buildByFile[path] = Kept(key, build)
        return build
    }

    /** The .sharp files of the build `file` belongs to (forward slashes), the file itself among them. */
    fun filesOfBuild(file: VirtualFile): List<String> {
        val path = ProgramFiles.normalise(file.path)
        val listed = listedFiles(file) ?: return listOf(path)
        return if (path in listed) listed else listed + path
    }

    /**
     * Is `file` one of the files its tests build reads? (A file in a folder the build leaves out - build/,
     * an ignored folder, a library - is not: a Run on its tests would not have it.) A file in no folder
     * to run is a build of its own: yes.
     */
    fun isInBuild(file: VirtualFile): Boolean = listedFiles(file)?.contains(ProgramFiles.normalise(file.path)) ?: true

    private fun listedFiles(file: VirtualFile): List<String>? {
        val (folder, sharpProject) = buildOf(file) ?: return null
        val key = diskKey()
        listByFolder[folder]?.let { if (it.key == key) return it.value }
        val settings = if (sharpProject != null) {
            ProgramSettings(folder, listOf(folder), listOf("build") + sharpProject.ignoredInsideProject(), "", "")
        } else {
            ProgramSettings(folder, listOf(folder), plainFolderExclusions(project), "", "")
        }
        val layout = ProgramFiles.layoutOf(settings)
        val files = ProgramFiles.list(settings).filter { f -> layout.libraryRoot?.let { !f.startsWith("$it/") } ?: true }
        listByFolder[folder] = Kept(key, files)
        return files
    }

    /** The groups one file declares, from its text in the editor when it is loaded, else from the disk. */
    fun groupsOf(path: String): List<KnownGroup> {
        val virtual = LocalFileSystem.getInstance().findFileByPath(path)
        val document = virtual?.let { FileDocumentManager.getInstance().getCachedDocument(it) }
        val stamp: String
        val text: () -> CharSequence?
        if (document != null) {
            stamp = "d" + document.modificationStamp
            text = { document.immutableCharSequence }
        } else {
            val onDisk = File(path)
            if (!onDisk.isFile) return emptyList()
            stamp = "f" + onDisk.lastModified() + ":" + onDisk.length()
            text = { try { String(onDisk.readBytes(), StandardCharsets.UTF_8) } catch (_: java.io.IOException) { null } }
        }
        byPath[path]?.let { if (it.stamp == stamp) return it.groups }
        val read = text() ?: return emptyList()
        // (a file that cannot declare tests is not read token by token)
        val groups = if (!mayDeclareTests(read)) emptyList() else TestGroupChecks.known(SharpTestTargets.scan(read, path.substringAfterLast('/')), path, read)
        byPath[path] = Read(stamp, groups)
        return groups
    }

    companion object {
        fun getInstance(project: Project): SharpTestGroups = project.service()

        /** The folders a plain folder's TESTS build leaves out: the project's list, without the tests folder (SharpProgramFolders). */
        fun plainFolderExclusions(project: Project): List<String> =
            SharpProgramFolders.excludedInATestsBuild(project.service<SharpProjectSettings>().state.excludedFolders.toList())

        /** `tests "` or `test "` somewhere in the text: else it declares no tests (a quick look before the lexer). */
        fun mayDeclareTests(text: CharSequence): Boolean {
            val s = text.toString()
            var at = s.indexOf("test")
            while (at >= 0) {
                var k = at + 4
                if (k < s.length && s[k] == 's') k++
                // (the name may stand on the next line, or after a comment: the lexer's rule)
                k = sharp.ide.lexer.SharpBuiltInWords.skipSpaceAndComments(s, k, s.length)
                if (k < s.length && s[k] == '"') return true
                at = s.indexOf("test", at + 4)
            }
            return false
        }
    }
}
