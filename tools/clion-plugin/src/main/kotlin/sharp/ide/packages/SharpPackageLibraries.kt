/*
 * The folders of the packages as library roots, and the banner over their files.
 *
 * A package's Sharp files are library source, exactly like the standard library or an `extern_lib` folder: the
 * compiler's index (which `sharpc -P` writes with the packages in the build) answers completion, go to
 * declaration, usages and documentation for them; the IDE needs to know the folders to list them under External
 * Libraries, to find them in "Go to symbol / Find in files", and to open them. Both come from here:
 *
 *     SharpPackageLibraryRootsProvider   additionalLibraryRootsProvider: one library per package that is there
 *     SharpPackageBanner                 editorNotificationProvider: "... from the packages cache (read-only) ..."
 *
 * A package inside the project folder (a link to a folder of the project) is not listed: the Project view has it.
 */
package sharp.ide.packages

import com.intellij.navigation.ItemPresentation
import com.intellij.openapi.fileEditor.FileEditor
import com.intellij.openapi.project.Project
import com.intellij.openapi.roots.AdditionalLibraryRootsProvider
import com.intellij.openapi.roots.SyntheticLibrary
import com.intellij.openapi.vfs.LocalFileSystem
import com.intellij.openapi.vfs.VirtualFile
import com.intellij.ui.EditorNotificationPanel
import com.intellij.ui.EditorNotificationProvider
import sharp.ide.language.SharpIcons
import java.util.function.Function
import javax.swing.Icon
import javax.swing.JComponent

class SharpPackageLibraryRootsProvider : AdditionalLibraryRootsProvider() {

    override fun getAdditionalProjectLibraries(project: Project): Collection<SyntheticLibrary> =
        if (project.isDisposed) emptyList()
        else librariesOf(SharpPackagesService.getInstance(project).sets(), project.basePath)

    override fun getRootsToWatch(project: Project): Collection<VirtualFile> =
        getAdditionalProjectLibraries(project).flatMap { it.sourceRoots }

    companion object {
        /** One library for every package of the sets whose folder is there (and not in the project). */
        fun librariesOf(sets: List<PackageSet>, projectBase: String?): List<SharpPackageLibrary> {
            val base = projectBase?.let { SharpPackages.normalise(it) }
            val seen = HashSet<String>()
            val found = ArrayList<SharpPackageLibrary>()
            for (set in sets) for (info in set.packages) {
                if (!info.isThere || !seen.add(info.folder)) continue
                if (base != null && (info.folder == base || info.folder.startsWith("$base/"))) continue
                val root = LocalFileSystem.getInstance().findFileByPath(info.folder) ?: continue
                if (!root.isValid || !root.isDirectory) continue
                val left = info.leftOut.mapNotNull { root.findChild(it) }.filter { it.isDirectory }.toSet()
                found.add(SharpPackageLibrary(info.address, info.version, root, left))
            }
            return found
        }
    }
}

/** One package as the IDE sees it: its folder, a name, an icon. Equal when the folder is: the platform compares before and after a change. */
class SharpPackageLibrary(
    val address: String,
    val version: String,
    private val root: VirtualFile,
    private val left: Set<VirtualFile> = emptySet(),
) : SyntheticLibrary(), ItemPresentation {

    override fun getSourceRoots(): Collection<VirtualFile> = listOf(root)
    override fun getExcludedRoots(): Set<VirtualFile> = left
    override fun getPresentableText(): String = "$address $version".trim()
    override fun getLocationString(): String = root.presentableUrl
    override fun getIcon(unused: Boolean): Icon = SharpIcons.FILE
    override fun equals(other: Any?): Boolean = other is SharpPackageLibrary && other.root == root && other.left == left
    override fun hashCode(): Int = root.hashCode()
}

/** The banner over a file of a package: read-only in the cache, a working copy when linked. */
class SharpPackageBanner : EditorNotificationProvider {
    override fun collectNotificationData(project: Project, file: VirtualFile): Function<in FileEditor, out JComponent?>? {
        if (!file.isInLocalFileSystem) return null
        val text = SharpPackages.bannerFor(file.path, SharpPackagesService.getInstance(project).sets()) ?: return null
        val readOnly = !text.startsWith("linked")
        return Function { editor ->
            EditorNotificationPanel(editor, if (readOnly) EditorNotificationPanel.Status.Warning else EditorNotificationPanel.Status.Info).text(text)
        }
    }
}
