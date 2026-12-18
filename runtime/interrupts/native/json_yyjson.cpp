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
// the place of the first: put() does that).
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
#include <unordered_map>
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

/** may this document be made here: not nested deeper than `max_depth`, no name twice in an object */
bool makeable(yyjson_val *root, Int max_depth) {
    static thread_local std::vector<open_one> open;
    static thread_local std::unordered_set<std::string_view> met;
    open.clear();
    yyjson_val *current = root;
    for(;;) {
        if(current != nullptr) {
            yyjson_val *v = current;
            current = nullptr;
            const bool array = yyjson_is_arr(v), object = yyjson_is_obj(v);
            if(array || object) {
                if((Int) open.size() >= max_depth) return false;
                open_one one{};
                one.object = object;
                if(array) {
                    yyjson_arr_iter_init(v, &one.elements);
                } else {
                    yyjson_obj_iter_init(v, &one.members);
                    // a name twice?
                    const size_t count = yyjson_obj_size(v);
                    if(count > 1) {
                        yyjson_obj_iter names;
                        yyjson_obj_iter_init(v, &names);
                        if(count <= 8) {
                            std::string_view seen[8];
                            size_t have = 0;
                            while(yyjson_val *key = yyjson_obj_iter_next(&names)) {
                                const std::string_view name(yyjson_get_str(key), yyjson_get_len(key));
                                for(size_t i = 0; i < have; i++) { if(seen[i] == name) return false; }
                                seen[have++] = name;
                            }
                        } else {
                            met.clear();
                            while(yyjson_val *key = yyjson_obj_iter_next(&names)) {
                                if(!met.insert(std::string_view(yyjson_get_str(key), yyjson_get_len(key))).second) return false;
                            }
                        }
                    }
                }
                open.push_back(one);
            }
            continue;
        }
        if(open.empty()) return true;
        open_one &top = open.back();
        if(top.object) {
            yyjson_val *key = yyjson_obj_iter_next(&top.members);
            if(key == nullptr) { open.pop_back(); continue; }
            current = yyjson_obj_iter_get_val(key);
        } else {
            current = yyjson_arr_iter_next(&top.elements);
            if(current == nullptr) open.pop_back();
        }
    }
}

struct maker {
    sharp_class *value_class;
    sharp_class *text_class = nullptr;
    std::vector<open_one> open;
    std::unordered_map<std::string_view, sharp_object*> names;      // a name is made once for the whole document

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
        const std::string_view name(yyjson_get_str(key), yyjson_get_len(key));
        auto known = names.find(name);
        if(known != names.end()) return known->second;
        // (not stored anywhere yet: the caller stores it before anything else is made)
        sharp_object *made = create_string(name);
        names.emplace(name, made);
        return made;
    }

    void set_kind(sharp_object *made, Int kind) { made->set_whole_field_at(jv.at[JV_KIND].offset, jv.at[JV_KIND].kind, kind); }
    object* ref(sharp_object *made, int which) { return made->field_ref(jv.at[which].offset); }

    /** the json_value of `v`, stored into `to`; an array or object with members is left open for make_all */
    void make(yyjson_val *v, object *to, sharp_object *owner) {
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
    }

    void make_all(yyjson_val *root, object *first) {
        open.clear();
        names.clear();
        make(root, first, nullptr);
        while(!open.empty()) {
            const size_t innermost = open.size() - 1;       // (by its number: make() may add to `open`)
            yyjson_val *value;
            if(open[innermost].object) {
                yyjson_val *key = yyjson_obj_iter_next(&open[innermost].members);
                if(key == nullptr) { open.pop_back(); continue; }
                sharp_object *names_of_it = open[innermost].names;
                put_into(names_of_it->slot_at(open[innermost].at), names_of_it, name_of(key));
                value = yyjson_obj_iter_get_val(key);
            } else {
                value = yyjson_arr_iter_next(&open[innermost].elements);
                if(value == nullptr) { open.pop_back(); continue; }
            }
            sharp_object *items = open[innermost].items;
            const Int at = open[innermost].at++;
            make(value, items->slot_at(at), items);
        }
    }
};

}

bool json_read_into_values(sharp_object *text, sharp_object *sample, Int max_depth, object *first) {
    if(text == nullptr || !text->holds_numbers() || !text->holds_bytes()) return false;
    if(sample == nullptr || !sample->is_instance() || !jv.of_class(vm.classes + sample->class_id(), JSON_VALUE_NAMES)) return false;
    sharp_class *value_class = vm.classes + sample->class_id();

    yyjson_doc *document = yyjson_read((const char*) text->elements<uint8_t>(), text->length(), YYJSON_READ_NOFLAG);
    if(document == nullptr) return false;
    // (from here on the program's text is not looked at again: yyjson has its own copy)
    static thread_local maker making;
    making.value_class = value_class;
    try {
        yyjson_val *root = yyjson_doc_get_root(document);
        if(root == nullptr || !makeable(root, max_depth)) {
            yyjson_doc_free(document);
            return false;
        }
        making.make_all(root, first);
    } catch(...) {
        yyjson_doc_free(document);
        throw;
    }
    yyjson_doc_free(document);
    return true;
}
