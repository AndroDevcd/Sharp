//
// A GUARD THAT WAS PASSED NEED NOT BE ASKED AGAIN (passes.h).
//
//      guard_not_null v3                       guard_not_null v3
//      v12 = length_of v3                      v12 = length_of v3
//      guard_inside v9, v12            ->      guard_inside v9, v12
//      ...                                     ...
//      guard_not_null v3                       (gone)
//      guard_inside v9, v12                    (gone)
//
// A value never changes, so what a guard found out about its inputs stays true. A guard is dropped when another
// guard that asks the same of the same values has always run by then (form_order). GUARD_NOT_NULL and
// GUARD_HOLDS_NUMBERS ask the same thing (code_writer: the same test).
//
// (merge_same_values runs first: two guard_inside against the length of the same array only look the same once
//  both name the one length_of.)
//

#include "passes.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include <map>
#include <tuple>

namespace optimizing {

static bool is_guard(operation_kind kind) {
    return kind == GUARD_NOT_NULL || kind == GUARD_HOLDS_NUMBERS || kind == GUARD_INSIDE || kind == GUARD_NOT_ZERO
           || kind == GUARD_IS_OF_CLASS || kind == GUARD_IS_EXACTLY || kind == GUARD_IS_NUMBER_ARRAY;
}

void remove_repeated_guards(function_form &form) {
    const form_order order(form);
    // (what it asks - "is there" for the two that ask that -, of which values, and of which class) -> the guards that ask it
    std::map<std::tuple<int, value_id, value_id, int64_t>, std::vector<value_id>> asked;
    std::vector<bool> repeated(form.operations.size(), false);

    for(const block &one : form.blocks) {
        for(value_id id : one.operations) {
            const operation &o = form.of(id);
            if(!is_guard(o.kind)) continue;
            const int what = o.kind == GUARD_HOLDS_NUMBERS ? (int) GUARD_NOT_NULL : (int) o.kind;

            std::vector<value_id> &same = asked[std::make_tuple(what, o.inputs[0], o.inputs[1], o.number)];
            for(value_id earlier : same) {
                if(order.is_before(earlier, id)) { repeated[(size_t) id] = true; break; }
            }
            if(!repeated[(size_t) id]) same.push_back(id);
        }
    }

    for(block &one : form.blocks) {
        std::vector<value_id> kept;
        for(value_id id : one.operations) {
            if(repeated[(size_t) id]) form.of(id).removed = true;
            else kept.push_back(id);
        }
        one.operations = kept;
    }
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
