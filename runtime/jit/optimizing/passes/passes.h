//
// THE PASSES: each takes the form (form/form.h) and leaves it smaller or cheaper, with the same meaning.
// They are run in the order optimizing_compiler.cpp names; the debug VM checks the form after each one
// (form_checker.cpp) and can print it (SHARP_OPTIMIZE_FORM).
//

#ifndef SHARP_OPTIMIZING_PASSES_H
#define SHARP_OPTIMIZING_PASSES_H

#include "../form/form.h"

namespace optimizing {

/** does the operation do anything besides making its value? (a store, a guard, the end of a block ...) */
bool has_effect(operation_kind kind);

/** takes out every operation whose value nothing uses and that does nothing else (remove_unused.cpp) */
void remove_unused(function_form &form);

/** what is worked out twice is worked out once (merge_same_values.cpp) */
void merge_same_values(function_form &form);

/** a guard that has always been passed already is not asked again (remove_repeated_guards.cpp) */
void remove_repeated_guards(function_form &form);

/**
 * the numbers narrower than 64 bits: no cut of a number that fits already, 32-bit arithmetic done in 32 bits, a
 * rotation written with two shifts made one operation (narrow_numbers.cpp)
 */
void narrow_numbers(function_form &form);

/** a number that is only ever read as a decimal is a decimal all the way, not its bits (keep_decimals_decimal.cpp) */
void keep_decimals_decimal(function_form &form);

/**
 * Every use of a value v with stands_for[v] != NO_ID becomes a use of that value, and v's operation leaves the form.
 * (What the passes that drop operations share: merge_same_values.cpp.)
 */
void replace_values(function_form &form, const std::vector<value_id> &stands_for);

} // namespace optimizing

#endif //SHARP_OPTIMIZING_PASSES_H
