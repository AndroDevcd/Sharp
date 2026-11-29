/*
 * PlacesInEditor - the places of the compiler's index, found in the files as they are NOW.
 *
 * WHAT THIS IS FOR
 *   Usages.find answers with (file number, offsets in the text the compiler read). Find Usages has
 *   to show them and Rename has to change them in the editor's files, whose text may have been
 *   edited since. For every file this finds the editor's file, the text the compiler saw (the
 *   snapshot, or the file on disk when its hash is still the run's: doc/ide.md 3.6) and the text
 *   now, and moves each range with ONE OffsetMap per file.
 *
 *   A place that cannot be moved - the file is gone, nothing is known of the text the compiler
 *   saw, or the name itself was edited - is counted in `lost`, never guessed: Rename refuses to
 *   run with a lost place, Find Usages shows the rest.
 */
package sharp.ide.usages

import com.intellij.openapi.fileEditor.FileDocumentManager
import com.intellij.openapi.project.Project
import com.intellij.openapi.vfs.VirtualFile
import sharp.ide.annotator.OffsetMap
import sharp.ide.editor.FileViews
import sharp.ide.index.RunIndex
import sharp.ide.navigation.TargetPlaces
import sharp.ide.run.AnalysisService
import sharp.ide.run.SavedText

/** A place in a file of the editor: [start, end) of the text now, and the text that stands there. */
class EditorPlace(
    val file: VirtualFile, val start: Int, val end: Int, val text: String, val isDeclaration: Boolean,
    /** A letter stands right against the text (`size` became `sizes`): the word there is another one now. */
    val grown: Boolean,
)

class EditorPlaces(val places: List<EditorPlace>, val lost: Int)

object PlacesInEditor {

    fun resolve(project: Project, index: RunIndex, places: List<UsagePlace>): EditorPlaces {
        val service = AnalysisService.getInstance(project)
        val found = ArrayList<EditorPlace>()
        var lost = 0
        for ((number, ofFile) in places.groupBy { it.file }) {
            val moved = inFile(project, service, index, number, ofFile)
            if (moved == null) lost += ofFile.size else { found.addAll(moved); lost += ofFile.size - moved.size }
        }
        return EditorPlaces(found, lost)
    }

    private fun inFile(project: Project, service: AnalysisService, index: RunIndex, number: Int, places: List<UsagePlace>): List<EditorPlace>? {
        val compilerPath = index.fileEntry(number)?.path ?: return null
        val file = TargetPlaces.fileFor(project, compilerPath) ?: return null
        val snapshot = FileViews.snapshotOf(service, index, compilerPath, number, file) ?: return null
        val now = FileDocumentManager.getInstance().getCachedDocument(file)?.text
            ?: try { SavedText.decode(file.contentsToByteArray()) } catch (_: java.io.IOException) { return null }
        val map = OffsetMap(snapshot, now)
        return places.mapNotNull { place ->
            val range = map.mapRange(place.from, place.to) ?: return@mapNotNull null
            if (range.start < 0 || range.end > now.length || range.end < range.start) return@mapNotNull null
            val text = now.substring(range.start, range.end)
            EditorPlace(file, range.start, range.end, text, place.isDeclaration, grown = !Usages.nameStandsAt(now, range.start, range.end, text))
        }
    }
}
