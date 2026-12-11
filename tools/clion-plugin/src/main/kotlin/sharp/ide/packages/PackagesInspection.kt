/*
 * An inspection on the `packages` of a project's settings.json: a package the lock does not list, or lists at
 * another version, gets a weak warning ("not locked: run hone install"). Registered in sharp-json.xml, so it
 * exists only where the IDE's JSON support is.
 */
package sharp.ide.packages

import com.intellij.codeInspection.LocalInspectionTool
import com.intellij.codeInspection.ProblemHighlightType
import com.intellij.codeInspection.ProblemsHolder
import com.intellij.json.psi.JsonFile
import com.intellij.json.psi.JsonObject
import com.intellij.json.psi.JsonProperty
import com.intellij.json.psi.JsonStringLiteral
import com.intellij.openapi.vfs.VfsUtilCore
import com.intellij.psi.PsiElement
import com.intellij.psi.PsiElementVisitor

object PackageChecks {
    /** The warning for one line of `packages`, or null when the lock agrees. `lock`: address to version. */
    fun problemFor(address: String, version: String, lock: Map<String, String>): String? {
        val locked = lock[address.lowercase()] ?: return "not locked: run hone install"
        return if (locked != version) "the lock has $locked: run hone install" else null
    }
}

class SharpUnlockedPackageInspection : LocalInspectionTool() {
    override fun buildVisitor(holder: ProblemsHolder, isOnTheFly: Boolean): PsiElementVisitor = object : PsiElementVisitor() {
        override fun visitElement(element: PsiElement) {
            if (element !is JsonProperty || element.name != "packages") return
            val file = element.containingFile as? JsonFile ?: return
            if (file.name != SharpPackages.SETTINGS) return
            // only the top-level member of the file's object
            if (element.parent !== file.topLevelValue) return
            val packages = element.value as? JsonObject ?: return
            val lockFile = file.virtualFile?.parent?.findChild(SharpPackages.LOCK)
            val lock = SharpPackages.parseLock(lockFile?.let { runCatching { VfsUtilCore.loadText(it) }.getOrNull() })
            for (entry in packages.propertyList) {
                val version = (entry.value as? JsonStringLiteral)?.value ?: continue
                val message = PackageChecks.problemFor(entry.name, version, lock) ?: continue
                holder.registerProblem(entry.nameElement, message, ProblemHighlightType.WEAK_WARNING)
            }
        }
    }
}
