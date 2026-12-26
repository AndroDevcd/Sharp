// json (Are We Fast Yet): a recursive-descent JSON parser written in the language itself. A JSON text of about
// 100 KB is built once at start-up by a fixed generator (nested objects and arrays, strings with escapes, whole
// numbers, decimals, true / false / null); a round parses it 200 times into a tree of values and walks every tree.
// The result is a number counted from the tree of the last parse (objects, arrays, text lengths, numbers, names
// found again through each object's hash table) plus the length of the text.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#define PARSES 200
#define ITEMS 400
#define MAX_DEPTH 4

static long long now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (long long) t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void fail(const char *message) {
    fprintf(stderr, "%s\n", message);
    exit(1);
}

// ---------------------------------------------------------------- the text that is parsed

typedef struct {
    char *chars;
    long long length;
    long long capacity;
} TextBuilder;

static void append_char(TextBuilder *out, char c) {
    if (out->length + 1 >= out->capacity) {
        out->capacity = out->capacity * 2;
        out->chars = realloc(out->chars, out->capacity);
    }
    out->chars[out->length++] = c;
    out->chars[out->length] = 0;
}

static void append_text(TextBuilder *out, const char *text) {
    for (const char *c = text; *c != 0; c++) append_char(out, *c);
}

static void append_int(TextBuilder *out, long long number) {
    char digits[32];
    snprintf(digits, sizeof digits, "%lld", number);
    append_text(out, digits);
}

static const char *WORDS[8] = { "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta" };

static const char *FRAGMENTS[8] = {
    "plain text", "with \\\"quotes\\\"", "line\\nbreak", "tab\\tstop",
    "back\\\\slash", "sol\\/idus", "uni\\u0041code", "form\\ffeed\\bback\\rreturn"
};

static long long seed = 74755;

static long long next_random(void) {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

static void generate_value(TextBuilder *out, long long depth);

static void generate_string(TextBuilder *out) {
    append_char(out, '"');
    long long count = 1 + next_random() % 3;
    for (long long i = 0; i < count; i++) {
        if (i > 0) append_char(out, ' ');
        append_text(out, FRAGMENTS[next_random() % 8]);
    }
    append_char(out, '"');
}

static void generate_number(TextBuilder *out) {
    long long kind = next_random() % 4;
    if (kind == 0) {
        append_int(out, next_random());
    } else if (kind == 1) {
        append_char(out, '-');
        append_int(out, next_random());
    } else if (kind == 2) {
        append_int(out, next_random());
        append_char(out, '.');
        append_int(out, next_random() % 1000);
    } else {
        append_int(out, next_random() % 100);
        append_char(out, '.');
        append_int(out, next_random() % 10);
        if (next_random() % 2 == 0) append_text(out, "e"); else append_text(out, "E-");
        append_int(out, next_random() % 20);
    }
}

static void generate_object(TextBuilder *out, long long depth) {
    append_char(out, '{');
    long long count = next_random() % 6;
    for (long long i = 0; i < count; i++) {
        if (i > 0) append_char(out, ',');
        append_char(out, '\n');
        for (long long s = 0; s <= depth; s++) append_char(out, ' ');
        append_char(out, '"');
        append_text(out, WORDS[next_random() % 8]);
        append_int(out, i);
        append_text(out, "\": ");
        generate_value(out, depth + 1);
    }
    if (count > 0) {
        append_char(out, '\n');
        for (long long s = 0; s < depth; s++) append_char(out, ' ');
    }
    append_char(out, '}');
}

static void generate_array(TextBuilder *out, long long depth) {
    append_char(out, '[');
    long long count = next_random() % 7;
    for (long long i = 0; i < count; i++) {
        if (i > 0) append_text(out, ", ");
        generate_value(out, depth + 1);
    }
    append_char(out, ']');
}

static void generate_value(TextBuilder *out, long long depth) {
    long long kind = next_random() % 12;
    if (kind < 5) {
        if (depth < MAX_DEPTH) {
            if (kind < 3) generate_object(out, depth); else generate_array(out, depth);
        } else {
            if (kind < 3) generate_string(out); else generate_number(out);
        }
    } else if (kind < 8) {
        generate_string(out);
    } else if (kind < 10) {
        generate_number(out);
    } else if (kind == 10) {
        if (next_random() % 2 == 0) append_text(out, "true"); else append_text(out, "false");
    } else {
        append_text(out, "null");
    }
}

static char *generate_text(void) {
    TextBuilder out;
    out.capacity = 1024;
    out.length = 0;
    out.chars = malloc(out.capacity);
    out.chars[0] = 0;
    append_text(&out, "{\"head\": {\"kind\": \"generated\", \"version\": 3, \"ready\": true},\n \"operations\": [");
    for (long long i = 0; i < ITEMS; i++) {
        if (i > 0) append_text(&out, ",\n  ");
        generate_object(&out, 2);
        append_text(&out, ", ");
        generate_value(&out, 1);
    }
    append_text(&out, "]}\n");
    return out.chars;
}

// ---------------------------------------------------------------- the values

typedef struct {
    long long objects, arrays, strings, string_chars, numbers, number_chars, name_chars, found, trues, falses, nulls;
} Counter;

typedef struct JsonValue JsonValue;

typedef struct {
    void (*count)(JsonValue *self, Counter *counter);
    void (*destroy)(JsonValue *self);
} JsonValueClass;

struct JsonValue {
    const JsonValueClass *type;
};

typedef struct {
    void **items;
    long long size;
    long long capacity;
} Vector;

static void vector_init(Vector *v) {
    v->items = NULL;
    v->size = 0;
    v->capacity = 0;
}

static void vector_add(Vector *v, void *item) {
    if (v->size == v->capacity) {
        v->capacity = v->capacity == 0 ? 8 : v->capacity * 2;
        v->items = realloc(v->items, v->capacity * sizeof(void *));
    }
    v->items[v->size++] = item;
}

// JsonLiteral: null, true, false (one of each)
typedef struct {
    JsonValue base;
    const char *value;
    bool is_null, is_true, is_false;
} JsonLiteral;

static void literal_count(JsonValue *self, Counter *counter) {
    JsonLiteral *literal = (JsonLiteral *) self;
    if (literal->is_true) counter->trues++;
    else if (literal->is_false) counter->falses++;
    else counter->nulls++;
}

static void literal_destroy(JsonValue *self) { (void) self; }

static const JsonValueClass LITERAL_CLASS = { literal_count, literal_destroy };
static JsonLiteral LITERAL_NULL = { { &LITERAL_CLASS }, "null", true, false, false };
static JsonLiteral LITERAL_TRUE = { { &LITERAL_CLASS }, "true", false, true, false };
static JsonLiteral LITERAL_FALSE = { { &LITERAL_CLASS }, "false", false, false, true };

// JsonString
typedef struct {
    JsonValue base;
    char *string;
} JsonString;

static void string_count(JsonValue *self, Counter *counter) {
    counter->strings++;
    counter->string_chars += (long long) strlen(((JsonString *) self)->string);
}

static void string_destroy(JsonValue *self) {
    free(((JsonString *) self)->string);
    free(self);
}

static const JsonValueClass STRING_CLASS = { string_count, string_destroy };

static JsonValue *new_json_string(char *string) {
    JsonString *made = malloc(sizeof(JsonString));
    made->base.type = &STRING_CLASS;
    made->string = string;
    return &made->base;
}

// JsonNumber: keeps the text of the number
typedef struct {
    JsonValue base;
    char *string;
} JsonNumber;

static void number_count(JsonValue *self, Counter *counter) {
    counter->numbers++;
    counter->number_chars += (long long) strlen(((JsonNumber *) self)->string);
}

static void number_destroy(JsonValue *self) {
    free(((JsonNumber *) self)->string);
    free(self);
}

static const JsonValueClass NUMBER_CLASS = { number_count, number_destroy };

static JsonValue *new_json_number(char *string) {
    JsonNumber *made = malloc(sizeof(JsonNumber));
    made->base.type = &NUMBER_CLASS;
    made->string = string;
    return &made->base;
}

// JsonArray
typedef struct {
    JsonValue base;
    Vector values;
} JsonArray;

static void array_count(JsonValue *self, Counter *counter) {
    JsonArray *array = (JsonArray *) self;
    counter->arrays++;
    for (long long i = 0; i < array->values.size; i++) {
        JsonValue *value = array->values.items[i];
        value->type->count(value, counter);
    }
}

static void array_destroy(JsonValue *self) {
    JsonArray *array = (JsonArray *) self;
    for (long long i = 0; i < array->values.size; i++) {
        JsonValue *value = array->values.items[i];
        value->type->destroy(value);
    }
    free(array->values.items);
    free(array);
}

static const JsonValueClass ARRAY_CLASS = { array_count, array_destroy };

static JsonArray *new_json_array(void) {
    JsonArray *made = malloc(sizeof(JsonArray));
    made->base.type = &ARRAY_CLASS;
    vector_init(&made->values);
    return made;
}

// HashIndexTable: from the hash of a name to the place of the member, for the first 255 members
typedef struct {
    long long hash_table[32];
} HashIndexTable;

static long long string_hash(const char *text) {
    long long hash = 0;
    for (const char *c = text; *c != 0; c++) hash = (hash * 31 + *c) & 16777215;
    return hash;
}

static long long hash_slot_for(const char *name) {
    return string_hash(name) & 31;
}

static void table_add(HashIndexTable *table, const char *name, long long index) {
    long long slot = hash_slot_for(name);
    if (index < 255) {
        table->hash_table[slot] = index + 1;
    } else {
        table->hash_table[slot] = 0;
    }
}

static long long table_get(HashIndexTable *table, const char *name) {
    long long slot = hash_slot_for(name);
    return table->hash_table[slot] - 1;
}

// JsonObject
typedef struct {
    JsonValue base;
    Vector names;
    Vector values;
    HashIndexTable table;
} JsonObject;

static void object_add(JsonObject *object, char *name, JsonValue *value) {
    table_add(&object->table, name, object->names.size);
    vector_add(&object->names, name);
    vector_add(&object->values, value);
}

static long long object_index_of(JsonObject *object, const char *name) {
    long long index = table_get(&object->table, name);
    if (index != -1 && strcmp(name, object->names.items[index]) == 0) return index;
    for (long long i = object->names.size - 1; i >= 0; i--) {
        if (strcmp(name, object->names.items[i]) == 0) return i;
    }
    return -1;
}

static JsonValue *object_get(JsonObject *object, const char *name) {
    long long index = object_index_of(object, name);
    return index == -1 ? NULL : object->values.items[index];
}

static void object_count(JsonValue *self, Counter *counter) {
    JsonObject *object = (JsonObject *) self;
    counter->objects++;
    for (long long i = 0; i < object->names.size; i++) {
        const char *name = object->names.items[i];
        JsonValue *value = object->values.items[i];
        counter->name_chars += (long long) strlen(name);
        if (object_get(object, name) == value) counter->found++;
        value->type->count(value, counter);
    }
}

static void object_destroy(JsonValue *self) {
    JsonObject *object = (JsonObject *) self;
    for (long long i = 0; i < object->names.size; i++) {
        JsonValue *value = object->values.items[i];
        free(object->names.items[i]);
        value->type->destroy(value);
    }
    free(object->names.items);
    free(object->values.items);
    free(object);
}

static const JsonValueClass OBJECT_CLASS = { object_count, object_destroy };

static JsonObject *new_json_object(void) {
    JsonObject *made = malloc(sizeof(JsonObject));
    made->base.type = &OBJECT_CLASS;
    vector_init(&made->names);
    vector_init(&made->values);
    for (int i = 0; i < 32; i++) made->table.hash_table[i] = 0;
    return made;
}

// ---------------------------------------------------------------- the parser

typedef struct {
    const char *input;
    long long length;
    long long index;
    long long line;
    long long column;
    int current;                    // the character at index, -1 at the end of the text
    char *capture_buffer;           // NULL when empty
    long long capture_start;
} Parser;

static JsonValue *read_value(Parser *p);

static void parser_init(Parser *p, const char *input) {
    p->input = input;
    p->length = (long long) strlen(input);
    p->index = -1;
    p->line = 1;
    p->column = 0;
    p->current = -1;
    p->capture_buffer = NULL;
    p->capture_start = -1;
}

static void expected(Parser *p, const char *what) {
    fprintf(stderr, "Expected %s at %lld:%lld\n", what, p->line, p->index - p->column);
    exit(1);
}

static void read_next(Parser *p) {
    if (p->current == '\n') {
        p->line++;
        p->column = p->index;
    }
    p->index++;
    if (p->index < p->length) {
        p->current = p->input[p->index];
    } else {
        p->current = -1;
    }
}

static bool read_char(Parser *p, int ch) {
    if (p->current != ch) return false;
    read_next(p);
    return true;
}

static void read_required_char(Parser *p, int ch) {
    if (!read_char(p, ch)) {
        char what[8] = { '\'', (char) ch, '\'', 0 };
        expected(p, what);
    }
}

static bool is_white_space(Parser *p) {
    return p->current == ' ' || p->current == '\t' || p->current == '\n' || p->current == '\r';
}

static bool is_digit(Parser *p) {
    return p->current >= '0' && p->current <= '9';
}

static bool is_hex_digit(Parser *p) {
    return (p->current >= '0' && p->current <= '9') || (p->current >= 'a' && p->current <= 'f')
        || (p->current >= 'A' && p->current <= 'F');
}

static bool is_end_of_text(Parser *p) {
    return p->current == -1;
}

static void skip_white_space(Parser *p) {
    while (is_white_space(p)) read_next(p);
}

static bool read_digit(Parser *p) {
    if (!is_digit(p)) return false;
    read_next(p);
    return true;
}

static char *substring(const char *text, long long start, long long end) {
    char *made = malloc(end - start + 1);
    memcpy(made, text + start, end - start);
    made[end - start] = 0;
    return made;
}

static void buffer_append(Parser *p, const char *text, long long length) {
    long long had = p->capture_buffer == NULL ? 0 : (long long) strlen(p->capture_buffer);
    p->capture_buffer = realloc(p->capture_buffer, had + length + 1);
    memcpy(p->capture_buffer + had, text, length);
    p->capture_buffer[had + length] = 0;
}

static void buffer_append_char(Parser *p, char c) {
    buffer_append(p, &c, 1);
}

static void start_capture(Parser *p) {
    p->capture_start = p->index;
}

static void pause_capture(Parser *p) {
    buffer_append(p, p->input + p->capture_start, p->index - p->capture_start);
    p->capture_start = -1;
}

static char *end_capture(Parser *p) {
    char *captured;
    if (p->capture_buffer == NULL) {
        captured = substring(p->input, p->capture_start, p->index);
    } else {
        buffer_append(p, p->input + p->capture_start, p->index - p->capture_start);
        captured = p->capture_buffer;
        p->capture_buffer = NULL;
    }
    p->capture_start = -1;
    return captured;
}

static long long hex_value(int ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return ch - 'A' + 10;
}

static void read_escape(Parser *p) {
    read_next(p);
    switch (p->current) {
        case '"':
        case '/':
        case '\\':
            buffer_append_char(p, (char) p->current);
            break;
        case 'b':
            buffer_append_char(p, '\b');
            break;
        case 'f':
            buffer_append_char(p, '\f');
            break;
        case 'n':
            buffer_append_char(p, '\n');
            break;
        case 'r':
            buffer_append_char(p, '\r');
            break;
        case 't':
            buffer_append_char(p, '\t');
            break;
        case 'u': {
            long long code = 0;
            for (int i = 0; i < 4; i++) {
                read_next(p);
                if (!is_hex_digit(p)) expected(p, "hexadecimal digit");
                code = code * 16 + hex_value(p->current);
            }
            buffer_append_char(p, (char) code);
            break;
        }
        default:
            expected(p, "valid escape sequence");
    }
    read_next(p);
}

static char *read_string_internal(Parser *p) {
    read_next(p);
    start_capture(p);
    while (p->current != '"') {
        if (p->current == '\\') {
            pause_capture(p);
            read_escape(p);
            start_capture(p);
        } else if (p->current == -1) {
            expected(p, "valid string character");
        } else {
            read_next(p);
        }
    }
    char *string = end_capture(p);
    read_next(p);
    return string;
}

static JsonValue *read_string(Parser *p) {
    return new_json_string(read_string_internal(p));
}

static char *read_name(Parser *p) {
    if (p->current != '"') expected(p, "name");
    return read_string_internal(p);
}

static JsonValue *read_null(Parser *p) {
    read_next(p);
    read_required_char(p, 'u');
    read_required_char(p, 'l');
    read_required_char(p, 'l');
    return &LITERAL_NULL.base;
}

static JsonValue *read_true(Parser *p) {
    read_next(p);
    read_required_char(p, 'r');
    read_required_char(p, 'u');
    read_required_char(p, 'e');
    return &LITERAL_TRUE.base;
}

static JsonValue *read_false(Parser *p) {
    read_next(p);
    read_required_char(p, 'a');
    read_required_char(p, 'l');
    read_required_char(p, 's');
    read_required_char(p, 'e');
    return &LITERAL_FALSE.base;
}

static bool read_fraction(Parser *p) {
    if (!read_char(p, '.')) return false;
    if (!read_digit(p)) expected(p, "digit");
    while (read_digit(p)) { }
    return true;
}

static bool read_exponent(Parser *p) {
    if (!read_char(p, 'e') && !read_char(p, 'E')) return false;
    if (!read_char(p, '+')) read_char(p, '-');
    if (!read_digit(p)) expected(p, "digit");
    while (read_digit(p)) { }
    return true;
}

static JsonValue *read_number(Parser *p) {
    start_capture(p);
    read_char(p, '-');
    int first_digit = p->current;
    if (!read_digit(p)) expected(p, "digit");
    if (first_digit != '0') {
        while (read_digit(p)) { }
    }
    read_fraction(p);
    read_exponent(p);
    return new_json_number(end_capture(p));
}

static JsonValue *read_array(Parser *p) {
    read_next(p);
    JsonArray *array = new_json_array();
    skip_white_space(p);
    if (read_char(p, ']')) return &array->base;
    do {
        skip_white_space(p);
        vector_add(&array->values, read_value(p));
        skip_white_space(p);
    } while (read_char(p, ','));
    if (!read_char(p, ']')) expected(p, "',' or ']'");
    return &array->base;
}

static JsonValue *read_object(Parser *p) {
    read_next(p);
    JsonObject *object = new_json_object();
    skip_white_space(p);
    if (read_char(p, '}')) return &object->base;
    do {
        skip_white_space(p);
        char *name = read_name(p);
        skip_white_space(p);
        if (!read_char(p, ':')) expected(p, "':'");
        skip_white_space(p);
        object_add(object, name, read_value(p));
        skip_white_space(p);
    } while (read_char(p, ','));
    if (!read_char(p, '}')) expected(p, "',' or '}'");
    return &object->base;
}

static JsonValue *read_value(Parser *p) {
    switch (p->current) {
        case 'n':
            return read_null(p);
        case 't':
            return read_true(p);
        case 'f':
            return read_false(p);
        case '"':
            return read_string(p);
        case '[':
            return read_array(p);
        case '{':
            return read_object(p);
        case '-':
        case '0': case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9':
            return read_number(p);
        default:
            expected(p, "value");
            return NULL;
    }
}

static JsonValue *parse(Parser *p) {
    read_next(p);
    skip_white_space(p);
    JsonValue *result = read_value(p);
    skip_white_space(p);
    if (!is_end_of_text(p)) fail("Unexpected character");
    return result;
}

// ---------------------------------------------------------------- the round

static long long one_round(const char *text) {
    long long result = 0;
    for (int n = 0; n < PARSES; n++) {
        Parser parser;
        parser_init(&parser, text);
        JsonValue *root = parse(&parser);
        Counter counter = { 0 };
        root->type->count(root, &counter);
        result = counter.objects * 1000003 + counter.arrays * 1009 + counter.strings * 101 + counter.string_chars
            + counter.numbers * 103 + counter.number_chars * 17 + counter.name_chars * 3 + counter.found * 11
            + counter.trues * 5 + counter.falses * 7 + counter.nulls * 13 + parser.length;
        root->type->destroy(root);
    }
    return result;
}

int main(int argc, char **argv) {
    int rounds = argc > 1 ? atoi(argv[1]) : 1;
    char *text = generate_text();
    long long result = 0;
    for (int r = 1; r <= rounds; r++) {
        long long started = now_micros();
        result = one_round(text);
        printf("round %d: %lld\n", r, now_micros() - started);
    }
    printf("result: %lld\n", result);
    free(text);
    return 0;
}
