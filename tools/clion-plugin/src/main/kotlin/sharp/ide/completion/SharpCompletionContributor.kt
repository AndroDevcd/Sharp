/*
 * SharpCompletionContributor - the platform's socket for "Ctrl+Space" and the pop-up while typing.
 *
 * WHAT THIS IS FOR
 *   A completion contributor is called when the list is built. It adds items to a "result set".
 *   Everything that decides WHAT to offer lives in CompletionEngine (pure, tested on strings);
 *   this class only
 *     - finds the file's FileView (the index, the text the compiler saw, the text now),
 *     - asks the engine,
 *     - turns each Candidate into a LookupElement: icon, bold, type text on the right, parameters
 *       after the name, the insert handler (parentheses, the import),
 *     - and tells the result set which prefix the person has typed (`names.fo|` -> `fo`; in an
 *       import list `std.i`, because there the dots belong to the name).
 *
 *   It reads the CURRENT text of the editor and the caret (`parameters.editor`), not the copy of
 *   the file the platform makes for completion with a dummy word typed into it.
 *
 *   It never throws: any failure means "no items" (the platform would show an error balloon),
 *   except the platform's own cancellation, which must pass through.
 */
package sharp.ide.completion

import com.intellij.codeInsight.completion.CompletionContributor
import com.intellij.codeInsight.completion.CompletionParameters
import com.intellij.codeInsight.completion.CompletionProvider
import com.intellij.codeInsight.completion.CompletionResultSet
import com.intellij.codeInsight.completion.CompletionType
import com.intellij.codeInsight.completion.InsertHandler
import com.intellij.codeInsight.completion.InsertionContext
import com.intellij.codeInsight.completion.PrioritizedLookupElement
import com.intellij.codeInsight.lookup.LookupElement
import com.intellij.codeInsight.lookup.LookupElementBuilder
import com.intellij.icons.AllIcons
import com.intellij.openapi.diagnostic.Logger
import com.intellij.openapi.progress.ProcessCanceledException
import com.intellij.patterns.PlatformPatterns
import com.intellij.util.ProcessingContext
import sharp.ide.editor.FileViews
import javax.swing.Icon

class SharpCompletionContributor : CompletionContributor() {
    init {
        extend(CompletionType.BASIC, PlatformPatterns.psiElement(), SharpCompletionProvider())
    }
}

class SharpCompletionProvider : CompletionProvider<CompletionParameters>() {

    override fun addCompletions(parameters: CompletionParameters, context: ProcessingContext, result: CompletionResultSet) {
        try {
            val file = parameters.originalFile.virtualFile
            val text = parameters.editor.document.text
            val caret = parameters.offset
            val project = parameters.editor.project ?: parameters.originalFile.project
            // in the name after `tests`: the groups of the whole program (TestCompletion), and nothing else
            if (file != null && sharp.ide.testing.SharpTestGroups.mayDeclareTests(text)) {
                val tests = sharp.ide.testing.SharpTestTargets.scan(text, file.name)
                val names = TestCompletion.groupNamesAt(tests, caret, sharp.ide.paths.ProgramFiles.normalise(file.path)) {
                    sharp.ide.testing.SharpTestGroups.getInstance(project).groupsAround(file, text)
                }
                if (names != null) {
                    val matching = result.withPrefixMatcher(names.prefix)
                    for (group in TestCompletion.parents(names.offered)) matching.addElement(parentElementFor(group))
                    for (group in TestCompletion.taken(names.offered)) matching.addElement(takenElementFor(group, names.prefix))
                    result.stopHere()
                    return
                }
            }
            val view = file?.let { FileViews.forFile(project, it, text) }
            // after `@` in front of a declaration, and where a value of `@name( ... )` starts: the annotations
            // of the program and the names of their values (AnnotationCompletion), and nothing else
            val annotations = AnnotationCompletion.at(view?.index, text, caret)
            if (annotations != null) {
                val matching = result.withPrefixMatcher(annotations.prefix)
                for (offer in annotations.offers) matching.addElement(annotationElementFor(offer))
                result.stopHere()
                return
            }
            val answer = CompletionEngine.complete(view, text, caret)
            if (answer.candidates.isEmpty()) return
            val matching = result.withPrefixMatcher(answer.prefix)
            // where a statement starts, a word that has a shape of its own writes the whole statement (StatementSnippets)
            val statement = answer.site.kind == SiteKind.PLAIN && StatementSnippets.startsStatement(text, answer.site.prefixStart)
            for (candidate in answer.candidates) {
                val snippet = if (statement && candidate.kind == CandidateKind.KEYWORD) StatementSnippets.of(candidate.name) else null
                matching.addElement(if (snippet != null) snippetElementFor(snippet, candidate.priority) else lookupElementFor(candidate))
            }
            if (statement && answer.candidates.any { it.kind == CandidateKind.KEYWORD }) {
                // `with` and `apply` are no keywords: they are in the list only as their statements
                for (snippet in StatementSnippets.ofPlainNames(sharp.ide.lexer.SharpKeywords.all)) matching.addElement(snippetElementFor(snippet, 40))
            }
        } catch (e: ProcessCanceledException) {
            throw e
        } catch (e: Throwable) {
            LOG.debug("Sharp completion failed quietly", e)
        }
    }

    companion object {
        private val LOG = Logger.getInstance(SharpCompletionProvider::class.java)

        fun lookupElementFor(c: Candidate): LookupElement {
            var builder = LookupElementBuilder.create(c.name).withIcon(iconFor(c.kind)).withBoldness(c.bold)
            // (an override shows the member it writes; it is still found by its name)
            c.shownAs?.let { builder = builder.withPresentableText(it) }
            c.typeText?.let { builder = builder.withTypeText(it, true) }
            c.tailText?.let { builder = builder.withTailText(it, true) }
            if (c.insertion != Insertion.NONE || c.importModule != null) builder = builder.withInsertHandler(SharpInsertHandler(c))
            return PrioritizedLookupElement.withPriority(builder, c.priority.toDouble())
        }

        /**
         * A word that writes its whole statement: `for` -> `for(i : long = 0; i < count; i++) { }` with the caret
         * going from place to place (a template of the platform: Tab or Enter for the next place, Esc to leave).
         * The statement is shown beside the word, so the list says what Enter will write.
         */
        fun snippetElementFor(snippet: StatementSnippets.Snippet, priority: Int): LookupElement {
            val builder = LookupElementBuilder.create(snippet.word)
                .withBoldness(true)
                .withTailText("  " + snippet.shape, true)
                .withInsertHandler { context, _ ->
                    val document = context.document
                    val indent = StatementSnippets.indentAt(document.charsSequence, context.startOffset)
                    document.deleteString(context.startOffset, context.tailOffset)
                    context.editor.caretModel.moveToOffset(context.startOffset)
                    val manager = com.intellij.codeInsight.template.TemplateManager.getInstance(context.project)
                    val template = manager.createTemplate("", "", StatementSnippets.indented(snippet, indent))
                    // (the text is written as it stands: the lines are moved in above, nothing formats it again)
                    template.isToReformat = false
                    template.setToIndent(false)
                    for (place in snippet.places) {
                        val starts = com.intellij.codeInsight.template.impl.ConstantNode(place.starts)
                        template.addVariable(place.name, starts, starts, true)
                    }
                    manager.startTemplate(context.editor, template)
                }
            return PrioritizedLookupElement.withPriority(builder, priority.toDouble())
        }

        fun iconFor(kind: CandidateKind): Icon? = when (kind) {
            CandidateKind.LOCAL -> AllIcons.Nodes.Variable
            CandidateKind.PARAMETER -> AllIcons.Nodes.Parameter
            CandidateKind.FIELD -> AllIcons.Nodes.Field
            CandidateKind.PROPERTY -> AllIcons.Nodes.Property
            CandidateKind.METHOD -> AllIcons.Nodes.Method
            CandidateKind.CLASS -> AllIcons.Nodes.Class
            CandidateKind.INTERFACE -> AllIcons.Nodes.Interface
            CandidateKind.ENUM -> AllIcons.Nodes.Enum
            CandidateKind.ENUM_VALUE -> AllIcons.Nodes.Field
            CandidateKind.ALIAS -> AllIcons.Nodes.Type
            CandidateKind.MODULE -> AllIcons.Nodes.Package
            CandidateKind.TYPE_WORD -> AllIcons.Nodes.Type
            CandidateKind.TYPE_PARAMETER -> AllIcons.Nodes.Parameter
            CandidateKind.KEYWORD -> null
            CandidateKind.TEST_GROUP -> AllIcons.RunConfigurations.TestState.Run_run
        }

        /** An annotation after `@`, or the name of one of its values: what it is on the left, its module or annotation on the right. */
        fun annotationElementFor(offer: AnnotationCompletion.Offer): LookupElement {
            val builder = LookupElementBuilder.create(offer.writes)
                .withPresentableText(offer.shown)
                .withIcon(AllIcons.Nodes.Annotationtype)
                .withTailText(offer.tail, true)
                .withTypeText(offer.type, true)
            return PrioritizedLookupElement.withPriority(builder, 60.0)
        }

        /**
         * A group at the top of a file, offered as a PARENT: `ui.` is written, the caret after the dot, and the
         * list opens again for the next part. Its file on the right. Never written in by itself (a name
         * written in whole would be the same name twice).
         */
        fun parentElementFor(group: sharp.ide.testing.KnownGroup): LookupElement {
            val builder = LookupElementBuilder.create(group, group.fullName + ".")
                .withIcon(iconFor(CandidateKind.TEST_GROUP))
                .withTailText("  a group inside \"${group.fullName}\"", true)
                .withTypeText(group.fileName + ":" + group.line, true)
                .withInsertHandler { context, _ ->
                    com.intellij.codeInsight.AutoPopupController.getInstance(context.project).scheduleAutoPopup(context.editor)
                }
            return com.intellij.codeInsight.lookup.AutoCompletionPolicy.NEVER_AUTOCOMPLETE.applyPolicy(PrioritizedLookupElement.withPriority(builder, 50.0))
        }

        /**
         * A name that is taken and cannot be a parent (a group inside a group, a file's loose tests): shown
         * struck out, "taken", with its file - so that it is not declared twice. Choosing it writes nothing:
         * what was typed stays, and a hint says where the name is declared.
         */
        fun takenElementFor(group: sharp.ide.testing.KnownGroup, typed: String): LookupElement {
            val what = if (group.kind == sharp.ide.testing.GroupKind.FILE) "the loose tests of ${group.fileName}" else "a group inside a group"
            val builder = LookupElementBuilder.create(group, group.fullName)
                .withIcon(iconFor(CandidateKind.TEST_GROUP))
                .withStrikeoutness(true)
                .withItemTextForeground(com.intellij.ui.JBColor.GRAY)
                .withTailText("  taken: $what", true)
                .withTypeText(group.fileName + ":" + group.line, true)
                .withInsertHandler { context, _ ->
                    context.document.replaceString(context.startOffset, context.tailOffset, typed)
                    context.editor.caretModel.moveToOffset(context.startOffset + typed.length)
                    com.intellij.codeInsight.hint.HintManager.getInstance().showInformationHint(context.editor,
                        "\"${group.fullName}\" is taken: ${group.fileName}:${group.line} ($what)")
                }
            return com.intellij.codeInsight.lookup.AutoCompletionPolicy.NEVER_AUTOCOMPLETE.applyPolicy(PrioritizedLookupElement.withPriority(builder, 10.0))
        }
    }
}

/**
 * What choosing an item does besides inserting its name: a function or a class after `new` gets `()` (the caret
 * goes inside when there are parameters), a parameter given by name gets `: `, and a class of a module that is
 * not imported also adds the import.
 */
class SharpInsertHandler(private val candidate: Candidate) : InsertHandler<LookupElement> {

    override fun handleInsert(context: InsertionContext, item: LookupElement) {
        val document = context.document
        val editor = context.editor
        if (candidate.insertion == Insertion.OVERRIDE) {
            // the name the list put in becomes the whole member (OverrideCompletion.plan keeps `def` / `override` typed before it)
            val plan = OverrideCompletion.plan(document.charsSequence, context.startOffset, context.tailOffset, candidate.writes ?: return)
            document.replaceString(plan.change.from, plan.change.to, plan.change.text)
            editor.caretModel.moveToOffset(plan.caret)
            return
        }
        if (candidate.insertion == Insertion.NAMED_ARGUMENT) {
            // `with: |`: the value follows (a `:` that stands there already is kept)
            val tail = context.tailOffset
            val chars = document.charsSequence
            var next = tail
            while (next < chars.length && (chars[next] == ' ' || chars[next] == '\t')) next++
            val already = next < chars.length && chars[next] == ':' && chars.getOrNull(next + 1) != '='
            if (already) {
                editor.caretModel.moveToOffset(if (chars.getOrNull(next + 1) == ' ') next + 2 else next + 1)
            } else {
                document.insertString(tail, ": ")
                editor.caretModel.moveToOffset(tail + 2)
            }
            return
        }
        if (candidate.insertion == Insertion.NAME_TEXT || candidate.insertion == Insertion.BLOCK) {
            // `tests "|"` (and the groups of the program are offered at once) / `before_each { | }`
            val tail = context.tailOffset
            val chars = document.charsSequence
            var next = tail
            while (next < chars.length && (chars[next] == ' ' || chars[next] == '\t')) next++
            val already = next < chars.length && chars[next] == (if (candidate.insertion == Insertion.NAME_TEXT) '"' else '{')
            if (!already) {
                if (candidate.insertion == Insertion.NAME_TEXT) {
                    document.insertString(tail, " \"\"")
                    editor.caretModel.moveToOffset(tail + 2)
                    if (candidate.name == "tests") com.intellij.codeInsight.AutoPopupController.getInstance(context.project).scheduleAutoPopup(editor)
                } else {
                    document.insertString(tail, " {  }")
                    editor.caretModel.moveToOffset(tail + 3)
                }
            }
            return
        }
        if (candidate.insertion != Insertion.NONE) {
            val tail = context.tailOffset
            val alreadyCalled = tail < document.textLength && document.charsSequence[tail] == '('
            if (!alreadyCalled) {
                document.insertString(tail, "()")
                editor.caretModel.moveToOffset(if (candidate.hasParameters) tail + 1 else tail + 2)
            } else {
                editor.caretModel.moveToOffset(tail + 1)
            }
            // the caret stands between the parentheses: show what goes there (SharpParameterInfoHandler)
            if (candidate.hasParameters || alreadyCalled) {
                com.intellij.codeInsight.AutoPopupController.getInstance(context.project).autoPopupParameterInfo(editor, null)
            }
        }
        candidate.importModule?.let { module ->
            // above the caret: the platform's offsets and the caret follow the edit
            val plan = ImportEdit.plan(document.text, module)
            if (plan != null) document.replaceString(plan.from, plan.to, plan.text)
        }
    }
}
