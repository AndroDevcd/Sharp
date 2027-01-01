//
//
// System interrupts for atomic values: one cell that many threads read and
// change at the same time, WITHOUT a lock (stdlib std/io/atomic.sharp).
//
//      atomic_number       a whole number or a decimal
//      atomic_reference    a reference to an object
//
// WHERE THE VALUE IS. An atomic of the library keeps its value in an array of
// ONE item - `_int64[1]`, `decimal[1]` or `object[1]` - and hands that array to
// these handlers. An array, not a field: the bytecode has plain instructions
// for fields that the compiler (and the JITs) may use freely, and a value that
// is read with a plain 8-byte move on one thread while another swaps it is not
// atomic on every CPU (two 4-byte moves on 32-bit ARM). Nothing but these
// handlers touches the item, so every access is one atomic step.
//
// HOW. The item is 8 bytes, 8-byte aligned (number arrays are packed at their
// item size, object arrays are slots of 8 bytes): the compiler's __atomic_*
// built-ins work on it in place - a `lock cmpxchg` on x64, an exclusive
// load / store pair on ARM - with the strongest ordering (sequentially
// consistent: every thread sees the operations in ONE order). No ordering is
// offered to the program: picking a weaker one is how lock-free code breaks.
//
// A decimal is compared and swapped as its 64 bits: `compare_and_set` holds
// when the bits are the same, so 0.0 and -0.0 are two values and a NaN is
// equal to itself. Only `add` on a decimal looks at the number.
//
// THE COLLECTOR. It never moves an object and stops the program only at safe
// points, which a handler is not: the references popped here stay good until
// the handler returns. A reference that is stored gets the write barrier the
// plain store has (sharp_object.h) - after the swap; no collection can run
// between the two.
//
// See interrupt_internal.h for what a handler is.
//
#include "interrupt_internal.h"
#include "atomics.h"

// (what `ebx` asks for: atomic_step, atomics.h. `ecx` is the first value, `egx` the second.)

/** the one item of the array an atomic keeps its value in; refused when it is not such an array */
static sharp_object* atomic_cell(sharp_object *cell, bool numbers) {
    if(cell == nullptr)
        throw vm_exception(vm.nullptr_except, "an atomic value without its cell");
    bool is_numbers = cell->is_number_array();
    if(!cell->is_array() || cell->length() < 1 || is_numbers != numbers || (numbers && cell->element_bytes() != 8))
        throw vm_exception(vm.ill_state_except, numbers
            ? "an atomic number keeps its value in an array of one 8-byte number"
            : "an atomic reference keeps its value in an array of one object");
    return cell;
}

int64_t atomic_whole_step(sharp_object *of, int64_t step, int64_t first, int64_t second) {
    sharp_object *cell = atomic_cell(of, true);
    int64_t *value = &cell->element<int64_t>(0);

    switch(step) {
        case step_load:
            return __atomic_load_n(value, __ATOMIC_SEQ_CST);
        case step_store:
            __atomic_store_n(value, first, __ATOMIC_SEQ_CST);
            return 0;
        case step_exchange:
            return __atomic_exchange_n(value, first, __ATOMIC_SEQ_CST);
        case step_compare_and_set:
            return __atomic_compare_exchange_n(value, &first, second, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) ? 1 : 0;
        case step_add:
            return __atomic_add_fetch(value, first, __ATOMIC_SEQ_CST);
        default:
            throw vm_exception(vm.ill_state_except, "atomic_s: a step that is not one");
    }
}

//
// atomic_number(cell): `ebx` is the operation, `ecx` and `egx` its values, the
// answer comes back in `ebx`. Whole numbers and decimals travel as the same 64
// bits (a register holds either); only the two `add`s differ.
//
void op_atomic_number(Int interrupt) {
    auto task = thread_self->task;
    sharp_object *cell = atomic_cell(pop_stack_object.o, true);
    int64_t *value = &cell->element<int64_t>(0);

    switch(registers[EBX].i) {
        case step_load:
            registers[EBX].i = __atomic_load_n(value, __ATOMIC_SEQ_CST);
            break;
        case step_store:
            __atomic_store_n(value, registers[ECX].i, __ATOMIC_SEQ_CST);
            break;
        case step_exchange:
            registers[EBX].i = __atomic_exchange_n(value, registers[ECX].i, __ATOMIC_SEQ_CST);
            break;
        case step_compare_and_set: {
            int64_t expected = registers[ECX].i;
            registers[EBX].i = __atomic_compare_exchange_n(value, &expected, registers[EGX].i, false,
                                                           __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST) ? 1 : 0;
            break;
        }
        case step_add:
            registers[EBX].i = __atomic_add_fetch(value, registers[ECX].i, __ATOMIC_SEQ_CST);
            break;
        case step_add_decimal: {
            // there is no "add" for a decimal's bits: read, add, and swap when nobody was faster
            vm_cell seen, made;
            seen.i = __atomic_load_n(value, __ATOMIC_SEQ_CST);
            do {
                made.d = seen.d + registers[ECX].d;
            } while(!__atomic_compare_exchange_n(value, &seen.i, made.i, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
            registers[EBX].d = made.d;
            break;
        }
        default:
            throw vm_exception(vm.ill_state_except, "atomic_number: an operation that is not one");
    }
}

//
// atomic_reference(cell, ...): `ebx` is the operation.
//
//      load                pop: cell;                      push: the object
//      store               pop: the object, cell
//      exchange            pop: the object, cell;          push: the object it held
//      compare_and_set     pop: the new one, the expected one, cell;   ebx: 1 when it did
//
// "The expected one" is compared as a reference: the very same object, not one
// that looks alike.
//
void op_atomic_reference(Int interrupt) {
    auto task = thread_self->task;
    Int operation = registers[EBX].i;

    sharp_object *given = nullptr, *expected = nullptr;
    if(operation == step_store || operation == step_exchange || operation == step_compare_and_set)
        given = pop_stack_object.o;
    if(operation == step_compare_and_set)
        expected = pop_stack_object.o;
    sharp_object *cell = atomic_cell(pop_stack_object.o, false);
    object *slot = cell->slot_at(0);
    sharp_object **value = &slot->o;

    switch(operation) {
        case step_load: {
            sharp_object *held = __atomic_load_n(value, __ATOMIC_SEQ_CST);
            copy_object(&push_stack_object, held);
            break;
        }
        case step_store:
            __atomic_store_n(value, given, __ATOMIC_SEQ_CST);
            write_barrier(cell, given, slot);
            break;
        case step_exchange: {
            sharp_object *held = __atomic_exchange_n(value, given, __ATOMIC_SEQ_CST);
            write_barrier(cell, given, slot);
            copy_object(&push_stack_object, held);
            break;
        }
        case step_compare_and_set: {
            bool swapped = __atomic_compare_exchange_n(value, &expected, given, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
            if(swapped) write_barrier(cell, given, slot);
            registers[EBX].i = swapped ? 1 : 0;
            break;
        }
        default:
            throw vm_exception(vm.ill_state_except, "atomic_reference: an operation that is not one");
    }
}
