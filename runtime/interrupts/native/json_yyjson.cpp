//
// JSON READ BY YYJSON (runtime/interrupts/native/yyjson: the library, as its author publishes it)
// - and the document's values made HERE, in the VM, straight from what it read.
//
// yyjson reads the whole text in one go (it is one of the fastest readers there are); then every
// value of the document is made as the std.data#json_value the program gets - no list handed
// back to Sharp, no code of the program run for a value. The layout of a json_value is said in
// one place, json_write.cpp beside this file; what is set here:
//
//      0 value_kind   1 number   2 text   3 items   4 names   5 count
//
// and what a json_value made in Sharp would hold besides is as `new` leaves it (nothing).
//
// WHAT IS LEFT TO THE READER IN SHARP (the answer here is then "not read"): a text yyjson
// refuses - the reader in Sharp says what is wrong with it, and where; a document nested
// deeper than the caller allows; an object in which a name comes twice (the later one takes
// the place of the first: put() does that). The last two are found WHILE the values are made
// (the document is gone through once, not twice): what was made until then is let go.
//
// YYJSON'S MEMORY IS THE THREAD'S OWN, kept from one text to the next (reading_room): a text
// read costs no memory asked of the system and none given back. A text too large for it is
// read with memory of its own.
//
// THE COLLECTOR MAY RUN whenever memory is asked for. Nothing made here is lost to it: an object
// never moves, and every new one is stored into its place - the caller's slot for the first,
// a slot of its array for every other - before the next is made. The text is copied by yyjson
// before anything is made, so the program's string is not needed after that.
//
#include "../../types/field_places.h"
#include "../interrupt_internal.h"
#include "json_yyjson.h"
#include "yyjson/yyjson.h"
#include <cstring>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

// the fields of a std.data#json_value, by name (types/field_places.h)
const char *const JSON_VALUE_NAMES[8] = { "value_kind", "number", "text", "items", "names", "count", "whole", "is_whole" };
enum { JV_KIND, JV_NUMBER, JV_TEXT, JV_ITEMS, JV_NAMES, JV_COUNT, JV_WHOLE, JV_IS_WHOLE };
thread_local field_places<8> jv;

/** an array or object whose members are being gone through */
struct open_one {
    yyjson_arr_iter elements;
    yyjson_obj_iter members;
    sharp_object *items;        // the json_value[] they go into
    sharp_object *names;        // an object: the string[] of their names
    Int at;
    bool object;
};

/** has this object (more members than are compared one by one) a name twice? */
bool a_name_twice(yyjson_val *object) {
    static thread_local std::unordered_set<std::string_view> met;
    met.clear();
    yyjson_obj_iter names;
    yyjson_obj_iter_init(object, &names);
    while(yyjson_val *key = yyjson_obj_iter_next(&names)) {
        if(!met.insert(std::string_view(yyjson_get_str(key), yyjson_get_len(key))).second) return true;
    }
    return false;
}

/**
 * The memory yyjson reads a text into: one block a thread, used again for every text. It grows to what the
 * texts need (up to ROOM_MOST) and is made small again when a long row of texts needed far less than it holds.
 */
struct reading_room {
    static constexpr size_t ROOM_LEAST = 16 * 1024, ROOM_MOST = 8 * 1024 * 1024, ROOM_KEPT = 512 * 1024;
    char *block = nullptr;
    size_t size = 0;
    int small_in_a_row = 0;

    ~reading_room() { free(block); }

    /** what a text of `length` bytes is read with: its copy, its values (seldom more than a byte of them for a byte of text), yyjson's own */
    static size_t wanted_for(size_t length) { return length * 3 + ROOM_LEAST; }

    bool resize(size_t to) {
        free(block);
        block = (char*) malloc(to);
        size = block == nullptr ? 0 : to;
        small_in_a_row = 0;
        return block != nullptr;
    }

    /** the room for a text of `length` bytes; false: it is too large (or there is no memory), and is read without */
    bool open(size_t length, yyjson_alc *allocator) {
        const size_t wanted = wanted_for(length);
        if(wanted > ROOM_MOST) return false;
        if(wanted > size) {
            if(!resize(wanted)) return false;
        } else if(size > ROOM_KEPT && wanted < size / 8) {
            // a large room that small texts are read in: after enough of them it is made small again
            if(++small_in_a_row >= 256 && !resize(ROOM_KEPT)) return false;
        } else {
            small_in_a_row = 0;
        }
        return yyjson_alc_pool_init(allocator, block, size);
    }
};

/**
 * The names of a document, each made once: found by its characters. The table is emptied by counting
 * (`round`), so a small text pays nothing for the names of the one before it.
 */
struct name_table {
    struct slot { const char *text; uint32_t length, hash, round; sharp_object *made; };
    std::vector<slot> slots = std::vector<slot>(64);
    uint32_t round = 0;
    size_t used = 0;

    void start() {
        used = 0;
        if(++round == 0) {
            for(slot &one : slots) one.round = 0;
            round = 1;
        }
    }

    static uint32_t hash_of(const char *text, size_t length) {
        uint32_t h = 2166136261u;
        for(size_t i = 0; i < length; i++) { h = (h ^ (uint8_t) text[i]) * 16777619u; }
        return h;
    }

    /** the slot of this name: `made` is null when it was not met in this document yet */
    slot& of(const char *text, size_t length) {
        if(used * 2 >= slots.size()) grow();
        const uint32_t hash = hash_of(text, length);
        size_t at = hash & (slots.size() - 1);
        for(;;) {
            slot &one = slots[at];
            if(one.round != round) {
                one = slot{ text, (uint32_t) length, hash, round, nullptr };
                used++;
                return one;
            }
            if(one.hash == hash && one.length == length && memcmp(one.text, text, length) == 0) return one;
            at = (at + 1) & (slots.size() - 1);
        }
    }

    void grow() {
        std::vector<slot> old = std::move(slots);
        slots = std::vector<slot>(old.size() * 2);
        for(const slot &one : old) {
            if(one.round != round) continue;
            size_t at = one.hash & (slots.size() - 1);
            while(slots[at].round == round) at = (at + 1) & (slots.size() - 1);
            slots[at] = one;
        }
    }
};

struct maker {
    sharp_class *value_class;
    sharp_class *text_class = nullptr;
    Int max_depth = 0;
    std::vector<open_one> open;
    name_table names;                                               // a name is made once for the whole document
    /** objects of at most this many members have their names compared one by one, as they are made */
    static constexpr size_t COMPARED_ONE_BY_ONE = 32;

    /** `value` into the slot `to` of `owner` (null: the caller's slot, where the first one goes) */
    static inline void put_into(object *to, sharp_object *owner, sharp_object *value) {
        if(owner == nullptr) {
            copy_object(to, value);
        } else {
            store_object(to, value);
            write_barrier(owner, value, to);
        }
    }

    sharp_object* name_of(yyjson_val *key) {
        name_table::slot &known = names.of(yyjson_get_str(key), yyjson_get_len(key));
        // (a new one is not stored anywhere yet: the caller stores it before anything else is made)
        if(known.made == nullptr) known.made = create_string(std::string_view(known.text, known.length));
        return known.made;
    }

    void set_kind(sharp_object *made, Int kind) { made->set_whole_field_at(jv.at[JV_KIND].offset, jv.at[JV_KIND].kind, kind); }
    object* ref(sharp_object *made, int which) { return made->field_ref(jv.at[which].offset); }

    /**
     * The json_value of `v`, stored into `to`; an array or object with members is left open for make_all.
     * False: the document is not one that is made here (nested too deep, a name twice).
     */
    bool make(yyjson_val *v, object *to, sharp_object *owner) {
        if(yyjson_is_ctn(v)) {
            if((Int) open.size() >= max_depth) return false;
            if(yyjson_is_obj(v) && yyjson_obj_size(v) > COMPARED_ONE_BY_ONE && a_name_twice(v)) return false;
        }
        sharp_object *made = create_object(value_class);
        put_into(to, owner, made);
        switch(yyjson_get_type(v)) {
            case YYJSON_TYPE_NULL:
                set_kind(made, 0);
                break;
            case YYJSON_TYPE_BOOL:
                set_kind(made, 1);
                made->set_decimal_field_at(jv.at[JV_NUMBER].offset, yyjson_get_bool(v) ? 1 : 0);
                break;
            case YYJSON_TYPE_NUM:
                set_kind(made, 2);
                made->set_decimal_field_at(jv.at[JV_NUMBER].offset, yyjson_is_real(v) ? yyjson_get_real(v)
                                        : yyjson_is_uint(v) ? (double) yyjson_get_uint(v) : (double) yyjson_get_sint(v));
                // a whole number that fits 64 bits with a sign is kept exactly beside it (json_value.as_long)
                if(yyjson_is_sint(v) || (yyjson_is_uint(v) && yyjson_get_uint(v) <= 9223372036854775807ull)) {
                    made->set_whole_field_at(jv.at[JV_WHOLE].offset, jv.at[JV_WHOLE].kind,
                                             yyjson_is_uint(v) ? (int64_t) yyjson_get_uint(v) : yyjson_get_sint(v));
                    made->set_whole_field_at(jv.at[JV_IS_WHOLE].offset, jv.at[JV_IS_WHOLE].kind, 1);
                }
                break;
            case YYJSON_TYPE_STR: {
                set_kind(made, 3);
                sharp_object *text = create_string(std::string_view(yyjson_get_str(v), yyjson_get_len(v)));
                put_into(ref(made, JV_TEXT), made, text);
                break;
            }
            case YYJSON_TYPE_ARR:
            case YYJSON_TYPE_OBJ: {
                const bool object = yyjson_is_obj(v);
                const size_t count = object ? yyjson_obj_size(v) : yyjson_arr_size(v);
                set_kind(made, object ? 5 : 4);
                made->set_whole_field_at(jv.at[JV_COUNT].offset, jv.at[JV_COUNT].kind, (Int) count);
                if(count == 0) break;
                open_one one{};
                one.object = object;
                one.items = create_object(value_class, (Int) count);
                put_into(ref(made, JV_ITEMS), made, one.items);
                if(object) {
                    if(text_class == nullptr) {
                        // (the class of a string, taken from one: an array of strings is made with it)
                        sharp_object *sample = create_string(std::string_view(""));
                        put_into(ref(made, JV_TEXT), made, sample);
                        text_class = vm.classes + sample->class_id();
                        put_into(ref(made, JV_TEXT), made, nullptr);
                    }
                    one.names = create_object(text_class, (Int) count);
                    put_into(ref(made, JV_NAMES), made, one.names);
                    yyjson_obj_iter_init(v, &one.members);
                } else {
                    yyjson_arr_iter_init(v, &one.elements);
                }
                open.push_back(one);
                break;
            }
            default:
                throw vm_exception(vm.ill_state_except, "a JSON value of a kind that is none");
        }
        return true;
    }

    bool make_all(yyjson_val *root, object *first) {
        open.clear();
        names.start();
        if(!make(root, first, nullptr)) return false;
        while(!open.empty()) {
            const size_t innermost = open.size() - 1;       // (by its number: make() may add to `open`)
            yyjson_val *value;
            if(open[innermost].object) {
                yyjson_val *key = yyjson_obj_iter_next(&open[innermost].members);
                if(key == nullptr) { open.pop_back(); continue; }
                sharp_object *names_of_it = open[innermost].names;
                sharp_object *name = name_of(key);
                // a name twice in this object? (a name is one string for the whole document: the same one, then)
                const Int before = open[innermost].at;
                if((size_t) names_of_it->length() <= COMPARED_ONE_BY_ONE) {
                    for(Int i = 0; i < before; i++) { if(names_of_it->slot_at(i)->o == name) return false; }
                }
                put_into(names_of_it->slot_at(before), names_of_it, name);
                value = yyjson_obj_iter_get_val(key);
            } else {
                value = yyjson_arr_iter_next(&open[innermost].elements);
                if(value == nullptr) { open.pop_back(); continue; }
            }
            sharp_object *items = open[innermost].items;
            const Int at = open[innermost].at++;
            if(!make(value, items->slot_at(at), items)) return false;
        }
        return true;
    }
};

}

bool json_read_into_values(sharp_object *text, sharp_object *sample, Int max_depth, object *first) {
    if(text == nullptr || !text->holds_numbers() || !text->holds_bytes()) return false;
    if(sample == nullptr || !sample->is_instance() || !jv.of_class(vm.classes + sample->class_id(), JSON_VALUE_NAMES)) return false;
    sharp_class *value_class = vm.classes + sample->class_id();

    const char *characters = (const char*) text->elements<uint8_t>();
    const size_t length = (size_t) text->length();
    static thread_local reading_room room;
    yyjson_alc in_the_room;
    yyjson_doc *document = nullptr;
    if(room.open(length, &in_the_room)) {
        yyjson_read_err problem;
        document = yyjson_read_opts((char*) characters, length, YYJSON_READ_NOFLAG, &in_the_room, &problem);
        // (not JSON: the reader in Sharp says so. The room too small - very many very short values: read without it)
        if(document == nullptr && problem.code != YYJSON_READ_ERROR_MEMORY_ALLOCATION) return false;
    }
    if(document == nullptr) document = yyjson_read(characters, length, YYJSON_READ_NOFLAG);
    if(document == nullptr) return false;
    // (from here on the program's text is not looked at again: yyjson has its own copy)
    static thread_local maker making;
    making.value_class = value_class;
    making.max_depth = max_depth;
    bool made = false;
    try {
        yyjson_val *root = yyjson_doc_get_root(document);
        made = root != nullptr && making.make_all(root, first);
    } catch(...) {
        yyjson_doc_free(document);
        throw;
    }
    yyjson_doc_free(document);
    // (not one that is made here: what was made of it until then is let go, and the reader in Sharp reads it)
    if(!made) copy_object(first, (sharp_object*) nullptr);
    return made;
}
