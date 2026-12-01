/*
 * THE GREEN ARROW BESIDE A PROGRAM'S `main`
 *
 *     def main(args: string[]) {      <- an arrow in the gutter: Run, Debug
 *
 * The function a program starts at gets the same arrow a test gets (sharp.ide.testing). A click
 * builds the program the file belongs to and runs it - nothing has to be set up first.
 *
 * WHICH PROGRAM is the question "Run" on the file already answers (SharpProgramFolders.folderToRun,
 * through SharpRunConfigurationProducer): the nearest folder above the file that is a Sharp project
 * (it has a settings.json: built with `sharpc -P`) or the program folder, else the file's own folder,
 * built as a plain folder of Sharp files. So a project is not assumed - it is used when there is one.
 *
 * Only a `main` written OUTSIDE every class and function is where a program starts. A file of a
 * project's tests folder is left to the test arrows: its `main` runs the tests.
 *
 *     SharpMainPlaces          where `def main` stands in a text
 *     SharpMainRunLineMarker   "does this word get an arrow?"
 */
package sharp.ide.execution

import com.intellij.execution.lineMarker.ExecutorAction
import com.intellij.execution.lineMarker.RunLineMarkerContributor
import com.intellij.icons.AllIcons
import com.intellij.openapi.util.Key
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiFile
import sharp.ide.lexer.CodeTokens
import sharp.ide.lexer.SharpTokenKinds
import sharp.ide.project.SharpProjectFiles

object SharpMainPlaces {
    /** Where the word `main` of each `def main` outside every block starts, in the order written. */
    fun of(text: CharSequence): List<Int> {
        val code = CodeTokens.scan(text).code
        val found = ArrayList<Int>()
        var depth = 0
        for (i in code.indices) {
            val token = code[i]
            when {
                token.type == SharpTokenKinds.LBRACE -> depth++
                token.type == SharpTokenKinds.RBRACE -> if (depth > 0) depth--
                depth == 0 && token.isKeyword("def") && i + 2 < code.size && code[i + 1].isIdentifier &&
                    code[i + 1].text == "main" && code[i + 2].type == SharpTokenKinds.LPAREN -> found += code[i + 1].start
            }
        }
        return found
    }

    private class Kept(val stamp: Long, val places: List<Int>)
    private val KEPT = Key.create<Kept>("sharp.main.places")

    /** The same for a file as its text is now; found once for each change of the text. */
    fun of(file: PsiFile): List<Int> {
        val stamp = file.modificationStamp
        file.getUserData(KEPT)?.let { if (it.stamp == stamp) return it.places }
        val places = of(file.text)
        file.putUserData(KEPT, Kept(stamp, places))
        return places
    }
}

class SharpMainRunLineMarker : RunLineMarkerContributor() {
    override fun getInfo(element: PsiElement): Info? {
        if (!SharpTokenKinds.NAMES.contains(element.node?.elementType) || element.text != "main") return null
        val file = element.containingFile ?: return null
        val onDisk = file.virtualFile ?: return null
        // (a project's tests are run as tests: sharp.ide.testing.SharpTestRunLineMarker)
        if (SharpProjectFiles.projectOfTest(onDisk.path) != null) return null
        if (element.textRange.startOffset !in SharpMainPlaces.of(file)) return null
        val folder = SharpProgramFolders.folderToRun(element.project, onDisk) ?: return null
        val name = SharpProjectFiles.read(folder)?.name ?: folder.substringAfterLast('/').ifEmpty { "the program" }
        return Info(AllIcons.RunConfigurations.TestState.Run, ExecutorAction.getActions(0)) { "Run $name" }
    }
}
