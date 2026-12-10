/*
 * SharpPackagesService - what a project's packages are, kept up to date, with the three things that follow:
 * the library folders of the IDE, the panel, and the "not installed" notification.
 *
 *   - reads packages.lock / packages.local / settings.json of every Sharp project of the open folder
 *     (SharpPackages.read) and remembers the answer until one of those files changes;
 *   - SharpPackagesFileListener tells it about every change of those files (any change of the IDE's virtual file
 *     system, also one made by `hone` from a terminal);
 *   - then it tells the IDE its library roots changed (the packages' folders), tells the panel, and says once
 *     if a locked package is not in the cache.
 *
 * Where a package's folder lies is SharpPackages' business; this class only wires.
 */
package sharp.ide.packages

import com.intellij.notification.Notification
import com.intellij.notification.NotificationAction
import com.intellij.notification.NotificationGroupManager
import com.intellij.notification.NotificationType
import com.intellij.openapi.application.ApplicationManager
import com.intellij.openapi.components.Service
import com.intellij.openapi.project.Project
import com.intellij.openapi.roots.AdditionalLibraryRootsListener
import com.intellij.openapi.startup.ProjectActivity
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.newvfs.BulkFileListener
import com.intellij.openapi.vfs.newvfs.events.VFileEvent
import com.intellij.openapi.vfs.newvfs.events.VFileMoveEvent
import com.intellij.openapi.vfs.newvfs.events.VFilePropertyChangeEvent
import com.intellij.openapi.vfs.VirtualFile
import com.intellij.util.messages.Topic
import sharp.ide.annotator.DiagnosticHtml
import sharp.ide.project.SharpProjectFiles
import sharp.ide.settings.SharpApplicationSettings

/** Told after the packages of a project were read again. May be called on any thread. */
interface SharpPackagesListener {
    fun packagesChanged()
}

@Service(Service.Level.PROJECT)
class SharpPackagesService(private val project: Project) {

    @Volatile private var cached: List<PackageSet>? = null
    @Volatile private var lastMissing: String? = null
    private var notification: Notification? = null

    /** The packages of every Sharp project of the opened folder (the folder itself, or its direct sub-folders). */
    fun sets(): List<PackageSet> {
        cached?.let { return it }
        val base = project.basePath ?: return emptyList()
        val cache = SharpPackages.cacheRoot()
        val read = SharpProjectFiles.inOrBelow(base).map { SharpPackages.read(it.folder, cache) }
            .filter { it.packages.isNotEmpty() }
        cached = read
        return read
    }

    /** The settings.json folders of the Sharp projects, packages or not (where `hone install` can run). */
    fun projectFolders(): List<String> {
        val base = project.basePath ?: return emptyList()
        return SharpProjectFiles.inOrBelow(base).map { it.folder }
    }

    fun honeCommand(): String? = HoneCommand.find(SharpApplicationSettings.getInstance().toolchain()?.home)

    /** One of the three files changed (or `hone install` ended): read again, and tell everybody. */
    fun changed() {
        if (project.isDisposed) return
        ApplicationManager.getApplication().executeOnPooledThread {
            if (project.isDisposed) return@executeOnPooledThread
            val before = cached?.let { rootsOf(it) } ?: emptyList()
            cached = null
            val after = sets()
            // a folder `hone` just made is not in the virtual file system yet
            val lfs = LocalFileSystem.getInstance()
            for (set in after) for (info in set.packages) if (info.isThere) lfs.refreshAndFindFileByPath(info.folder)
            val fresh = rootsOf(after)
            if (fresh != before) fireRootsChanged(before, fresh)
            if (!project.isDisposed) project.messageBus.syncPublisher(TOPIC).packagesChanged()
            checkMissing()
        }
    }

    private fun rootsOf(sets: List<PackageSet>): List<String> =
        sets.flatMap { it.packages }.filter { it.isThere }.map { it.folder }.distinct()

    private fun fireRootsChanged(before: List<String>, after: List<String>) {
        val lfs = LocalFileSystem.getInstance()
        val old = before.mapNotNull { lfs.findFileByPath(it) }
        val now = after.mapNotNull { lfs.findFileByPath(it) }
        val application = ApplicationManager.getApplication()
        application.invokeLater({
            if (project.isDisposed) return@invokeLater
            application.runWriteAction {
                AdditionalLibraryRootsListener.fireAdditionalLibraryChanged(project, LIBRARY_NAME, old, now, LIBRARY_NAME)
            }
        }, project.disposed)
    }

    /**
     * Says, once per change, that locked packages are not in the cache. The same list again is silent; when
     * everything is there the earlier balloon is taken back.
     */
    fun checkMissing() {
        if (project.isDisposed) return
        val missing = sets().flatMap { it.notInstalled() }
        val text = SharpPackages.missingText(missing)
        synchronized(this) {
            if (text == lastMissing) return
            lastMissing = text
            notification?.expire()
            notification = null
            if (text == null) return
            val note = NotificationGroupManager.getInstance().getNotificationGroup("Sharp")
                .createNotification("Sharp packages", DiagnosticHtml.escape(text), NotificationType.WARNING)
            note.addAction(NotificationAction.createSimple("Run hone install") { HoneRunner.install(project) })
            notification = note
            note.notify(project)
        }
    }

    companion object {
        const val LIBRARY_NAME = "Sharp Packages"
        val TOPIC: Topic<SharpPackagesListener> = Topic.create("Sharp packages", SharpPackagesListener::class.java)

        fun getInstance(project: Project): SharpPackagesService = project.getService(SharpPackagesService::class.java)

        /** Is this the path of a file that decides which packages a project has? */
        fun isPackageFile(path: String): Boolean {
            val name = path.substringAfterLast('/').substringAfterLast('\\')
            return name == SharpPackages.LOCK || name == SharpPackages.LOCAL || name == SharpPackages.SETTINGS
        }
    }
}

/** Every change of packages.lock, packages.local or settings.json reaches the projects that hold it. */
class SharpPackagesFileListener : BulkFileListener {
    override fun after(events: List<VFileEvent>) {
        var paths: ArrayList<String>? = null
        for (event in events) {
            val these = when {
                event is VFileMoveEvent -> listOf(event.oldPath, event.newPath)
                event is VFilePropertyChangeEvent && event.propertyName == VirtualFile.PROP_NAME -> listOf(event.oldPath, event.newPath)
                event is VFilePropertyChangeEvent -> emptyList()
                else -> listOf(event.path)
            }
            for (path in these) if (SharpPackagesService.isPackageFile(path)) (paths ?: ArrayList<String>().also { paths = it }).add(path)
        }
        val found = paths ?: return
        for (project in com.intellij.openapi.project.ProjectManager.getInstance().openProjects) {
            if (project.isDisposed) continue
            val base = project.basePath?.replace('\\', '/') ?: continue
            if (found.any { it.replace('\\', '/').startsWith("$base/") }) SharpPackagesService.getInstance(project).changed()
        }
    }
}

/** When a project opens: the packages are read, and a missing one is said. */
class SharpPackagesStartup : ProjectActivity {
    override suspend fun execute(project: Project) {
        if (ApplicationManager.getApplication().isUnitTestMode) return
        SharpPackagesService.getInstance(project).changed()
    }
}
