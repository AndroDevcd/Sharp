/*
 * DeclarationModel - what `declarations.json` says, as plain Kotlin objects.
 *
 * WHAT THIS IS FOR
 *   One object per thing a program declares: modules, classes (also interfaces and
 *   enums), fields, functions, enum values, aliases, type parameters (doc/ide.md 4.6).
 *   Members know their owner class, so a hover can say "member of `shapes#circle`"
 *   without a search; the owner is passed in when the member is made.
 *
 *   Identity: a declaration is named by `(file, node)` - the manifest number of the file it
 *   is declared in and its node number in that file's syntax tree. A use in a bodies file
 *   points at exactly that pair. Both numbers mean something only inside ONE run.
 *
 *   Positions are offsets into the SAVED text of the file the compiler read (section 4.1).
 */
package sharp.ide.index

/** `[from, to, line, column]` of a name token: where go-to-declaration jumps to. */
class NamePlace(val from: Int, val to: Int, val line: Int, val column: Int)

/** Anything a use can point at. */
sealed class Declaration {
    abstract val name: String
    /** The manifest number of the file the declaration is written in. */
    abstract val file: Int
    abstract val node: Int
    abstract val at: NamePlace
    /** The modifiers as words: `public static stable`; "" when none. */
    abstract val flags: String
    /** The class it is a member of; null for a module-level declaration. */
    abstract val owner: ClassInfo?
    /** The name of the module it belongs to ("" for the nameless one). */
    abstract val module: String

    val isStatic: Boolean get() = hasFlag("static")
    fun hasFlag(word: String): Boolean = flags.split(' ').contains(word)
    val identity: Pair<Int, Int> get() = file to node
}

class TypeParameterInfo(
    override val name: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    /** The type id of the bound (`T base number`), kept as a value; null when it has none. */
    val bound: SharpType?,
) : Declaration() {
    override val flags: String get() = ""
}

class FieldInfo(
    override val name: String,
    override val flags: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    val type: SharpType?,
    val hasGetter: Boolean,
    val hasSetter: Boolean,
) : Declaration()

/**
 * One parameter. `default` is its default value as it is written and `isRest` says it is declared `type...`
 * (any number of values) - both only when the compiler's index says so; else they are read from the
 * source (sharp.ide.editor.ParameterShapes).
 */
class ParameterInfo(val name: String, val type: SharpType?, val default: String? = null, val isRest: Boolean = false)

class FunctionInfo(
    override val name: String,
    override val flags: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    /** The signature as display text: `at(index: int) : T`. */
    val signature: String,
    val parameters: List<ParameterInfo>,
    /** The type of the result; null when it returns nothing or the compiler did not know it. */
    val result: SharpType?,
    val typeParameters: List<TypeParameterInfo>,
    val isOperator: Boolean,
    val isExtension: Boolean,
    val isConstructor: Boolean,
    /** Declared without a body in a class or an interface: the classes below must write it (doc/ide.md 4.6). */
    val isAbstract: Boolean = false,
    /** Declared `: self`: a call gives the object it was called on, so its type is the receiver's, not [result]. */
    val returnsSelf: Boolean = false,
) : Declaration()

class EnumValueInfo(
    override val name: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    val number: Long?,
) : Declaration() {
    override val flags: String get() = "static"
}

class AliasInfo(
    override val name: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    val target: SharpType?,
) : Declaration() {
    override val flags: String get() = ""
}

/**
 * One value of an `annotation` declaration (`path: string`, `method: string = "GET"`): its name, its
 * type and, when it has one, the default as it is written (doc/ide.md 4.6).
 */
class AnnotationValueInfo(val name: String, val type: SharpType?, val default: String?)

class ClassInfo(
    /** `module#outer.inner`: the id types use. */
    val id: String,
    override val name: String,
    /** `class`, `interface`, `enum` or `annotation` (an `annotation` declaration: its place is the declaration's). */
    val kind: String,
    override val flags: String,
    override val file: Int,
    override val node: Int,
    override val at: NamePlace,
    override val owner: ClassInfo?,
    override val module: String,
    /** `[from, to]` of the `{ ... }` body, braces included; null when unknown. */
    val body: IntRange?,
    val typeParameters: List<TypeParameterInfo>,
    /** The written base class; null when none is written (then `std#_object_` is the base). */
    val base: SharpType?,
    val interfaces: List<SharpType>,
) : Declaration() {
    val fields = ArrayList<FieldInfo>()
    val functions = ArrayList<FunctionInfo>()
    val constructors = ArrayList<FunctionInfo>()
    val values = ArrayList<EnumValueInfo>()
    val nested = ArrayList<ClassInfo>()
    val aliases = ArrayList<AliasInfo>()

    /** An `annotation` declaration: its values in order; empty for every other kind. */
    val annotationValues = ArrayList<AnnotationValueInfo>()
    /** Where an annotation may go: 1 a class, 2 a field, 4 a function, added up; 0 everywhere. */
    var annotationPlaces: Int = 0

    val isAnnotation: Boolean get() = kind == "annotation"

    /** May the annotation stand in front of that kind of declaration ([ON_CLASS], [ON_FIELD], [ON_FUNCTION])? */
    fun goesOn(place: Int): Boolean = annotationPlaces == 0 || (annotationPlaces and place) != 0

    /** `annotation route(path: string, method: string = "GET") on function`: the declaration as it reads. */
    fun annotationText(): String {
        val sb = StringBuilder("annotation ").append(name)
        if (annotationValues.isNotEmpty()) {
            sb.append('(')
            sb.append(annotationValues.joinToString(", ") { it.name + ": " + (it.type?.text ?: "?") + (it.default?.let { d -> " = $d" } ?: "") })
            sb.append(')')
        }
        if (annotationPlaces != 0) {
            val places = ArrayList<String>()
            if (annotationPlaces and ON_CLASS != 0) places.add("class")
            if (annotationPlaces and ON_INTERFACE != 0) places.add("interface")
            if (annotationPlaces and ON_ENUM != 0) places.add("enum")
            if (annotationPlaces and ON_FIELD != 0) places.add("field")
            if (annotationPlaces and ON_FUNCTION != 0) places.add("function")
            if (annotationPlaces and ON_PARAM != 0) places.add("param")
            if (annotationPlaces and ON_TEST != 0) places.add("test")
            sb.append(" on ").append(places.joinToString(", "))
        }
        return sb.toString()
    }

    val isEnum: Boolean get() = kind == "enum"
    val isInterface: Boolean get() = kind == "interface"
}

/** The places of an annotation's `on`, as the compiler counts them. */
const val ON_CLASS = 1
const val ON_FIELD = 2
const val ON_FUNCTION = 4
const val ON_TEST = 8
const val ON_PARAM = 16
const val ON_INTERFACE = 64        // (32 is the compiler's own: what an annotation carries)
const val ON_ENUM = 128

/**
 * One `single { }` or `factory { }` of a component (doc/ide.md 4.6): what `get<t>()` and `inject` are
 * answered by. Its number in the run's list is what a request of a bodies file points at.
 */
class DefinitionInfo(
    /** The type it gives; null when the compiler did not know it. */
    val type: SharpType?,
    /** `single` or `factory`. */
    val kind: String,
    /** Its value is `replaceable<t>()`: a test may put another value in its place. */
    val isReplaceable: Boolean,
    val file: Int,
    /** The word `single` / `factory`. */
    val at: NamePlace,
    /** The name of its component; null for the main one. */
    val component: String?,
    /** Its own name (`single("fast") { }`); null when it has none. */
    val name: String?,
)

/**
 * A group or test written as a declaration (`tests "ui.login" { }`, `test "logs in" { }`), by its full
 * name - `ui.login`, `ui.login > logs in` - from declarations.json `tests` (doc/ide.md 4.6).
 */
class TestPlaceInfo(
    val name: String,
    /** `group` (at the top of a file), `nested`, `file` (a file's loose tests) or `test`. */
    val kind: String,
    val file: Int,
    /** The name's text, quotes included. */
    val at: NamePlace,
) {
    val isTest: Boolean get() = kind == "test"
}

/** A module and everything declared at its top level (nested classes are inside their classes). */
class ModuleInfo(val name: String, val files: List<Int>) {
    val classes = ArrayList<ClassInfo>()
    val globals = ArrayList<FieldInfo>()
    val functions = ArrayList<FunctionInfo>()
    val aliases = ArrayList<AliasInfo>()
}
