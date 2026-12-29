//
// NEW OBJECTS (code_writer.h).
//
// An instance of a small class is made right here, as the first compiler's code makes it: a block off the thread's
// free list of that size, the header, the fields zeroed - and no call. So is a short array; one of no elements is
// null, with nothing made at all. Everything else - the list is empty, a long array, a string - asks the runtime
// (ask_runtime_for_object), which needs the fiber made right first: it may raise an exception.
//
// The collector never runs inside the making of an object (it is only asked to, and runs at the next safe point),
// so the new object can sit in a register until it is stored somewhere.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM32

#include "../../jit_runtime.h"
#include "../../../memory/sharp_object.h"
#include "../../../memory/object_heap.h"
#include "../../../memory/heap.h"
#include "../../../memory/tracing_collector.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include "../../../virtual_machine.h"

namespace optimizing {
namespace arm32 {

typedef assembler as;

// (a class of more words of fields than this is the runtime's: two stores a word would be a lot of code for one `new`)
static const int MOST_FIELDS_MADE_HERE = 16;
// (an array with more bytes of elements than this is the runtime's: it clears them faster than the loop here)
static const int MOST_ARRAY_BYTES_MADE_HERE = 512;
// where a thread's free lists start, in bytes from the thread
static const int32_t FREE_LISTS = (int32_t) (offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks));

/** can an instance of the class be made by the code itself? */
static bool can_be_made_here(const sharp_class *made_of) {
#if defined(SAFE_EXECUTION) || defined(SHARP_TYPE_CHECK)
    return false;
#else
    return !tgc_stress_is_on() && made_of->size_class != NOT_A_SIZE_CLASS
           && made_of->instanceWords >= 0 && made_of->instanceWords <= MOST_FIELDS_MADE_HERE;
#endif
}

/** can arrays be made by the code itself? (the same builds as instances) */
static bool arrays_can_be_made_here() {
#if defined(SAFE_EXECUTION) || defined(SHARP_TYPE_CHECK)
    return false;
#else
    return !tgc_stress_is_on();
#endif
}

/**
 *      r0 = *list;                     // the next free block of that size; ADDRESS = the list
 *      if(r0 == null) goto none_left;
 *      *list = r0->next;               // (a free block's link)
 */
void code_writer::take_free_block(int none_left) {
    a.memory(true, false, as::R0, ADDRESS, 0);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, as::R0, 0);
    a.branch_to(as::C_EQ, none_left);
    a.memory(true, false, TEMP, as::R0, object_layout::free_link);
    a.memory(false, false, TEMP, ADDRESS, 0);
}

/**
 *      r0 = a block off the thread's free list of the class's size, or goto none_left;
 *      r0->header = an instance of this class, young;
 *      every word of its fields = 0;
 */
void code_writer::make_object_here(const sharp_class *made_of, int none_left) {
    read_thread(ADDRESS);
    a.add_constant(ADDRESS, ADDRESS, FREE_LISTS + (int32_t) sizeof(void*) * made_of->size_class);
    take_free_block(none_left);
    const uint64_t header = object_heap::header_bits(object_kind::instance, type_class, (uint32_t) made_of->address);
    a.constant(TEMP, (uint32_t) (header & 0xFFFFFFFFu));
    a.memory(false, false, TEMP, as::R0, 0);
    a.constant(TEMP, (uint32_t) (header >> 32));
    a.memory(false, false, TEMP, as::R0, 4);
    if(made_of->instanceWords > 0 && (uint32_t) (header >> 32) != 0) a.constant(TEMP, 0);
    for(int word = 0; word < made_of->instanceWords; word++) {
        a.memory(false, false, TEMP, as::R0, OBJECT_FIELDS_OFFSET + 8 * word);
        a.memory(false, false, TEMP, as::R0, OBJECT_FIELDS_OFFSET + 8 * word + 4);
    }
}

/**
 * AN ARRAY, MADE HERE: the same free lists an instance comes from, the list picked by the array's size.
 *
 *      r0 = null;
 *      if(length <= 0) goto made;          // an array of no elements is null (create_object): what every new list starts with
 *      if(length * element_bytes > MOST_ARRAY_BYTES_MADE_HERE) goto runtime;
 *      list = &thread->heap.free_blocks[size_class_by_eighths[(16 + length * element_bytes + 7) / 8]];
 *      r0 = a block off that list, or goto runtime;
 *      r0->header = header;  r0->count = length;  r0->hash = 0;
 *      every 8 bytes of its elements = 0;          // (a block is whole 8-byte words: heap.h)
 *  made:
 * `element_bytes`: 1, 2, 4 or 8. The length is a whole number: it stays in its pair, or in B.
 */
void code_writer::make_array_here(value_id length, int element_bytes, uint64_t header, int runtime) {
    const int shift = element_bytes == 8 ? 3 : element_bytes == 4 ? 2 : element_bytes == 2 ? 1 : 0;
    const int made = a.new_label(), clear = a.new_label();

    const pair count = whole_in(length, B);
    a.constant(as::R0, 0);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, count.low, 1);                 // count < 1, over both halves
    a.data_constant(as::ALWAYS, as::O_SBC, true, TEMP, count.high, 0);
    a.branch_to(as::C_LT, made);
    a.data_constant(as::ALWAYS, as::O_CMP, true, 0, count.high, 0);
    a.branch_to(as::C_NE, runtime);
    compare_to(count.low, (uint32_t) (MOST_ARRAY_BYTES_MADE_HERE / element_bytes));
    a.branch_to(as::C_HI, runtime);

    if(shift == 0) a.move(as::R1, count.low);
    else a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, count.low, as::LSL, shift);
    a.add_constant(as::R1, as::R1, OBJECT_ELEMENTS_OFFSET + 7);
    a.data(as::ALWAYS, as::O_MOV, false, as::R1, 0, as::R1, as::LSR, 3);
    a.constant(TEMP, (uint32_t) (uintptr_t) size_class_by_eighths);
    a.memory_indexed(true, true, as::R1, TEMP, as::R1, 0);
    read_thread(ADDRESS);
    a.add_constant(ADDRESS, ADDRESS, FREE_LISTS);
    a.data(as::ALWAYS, as::O_ADD, false, ADDRESS, ADDRESS, as::R1, as::LSL, 2);    // (a list is one address: 4 bytes)
    take_free_block(runtime);

    a.constant(TEMP, (uint32_t) (header & 0xFFFFFFFFu));
    a.memory(false, false, TEMP, as::R0, 0);
    a.constant(TEMP, (uint32_t) (header >> 32));
    a.memory(false, false, TEMP, as::R0, 4);
    a.memory(false, false, count.low, as::R0, OBJECT_COUNT_OFFSET);
    a.constant(TEMP, 0);
    a.memory(false, false, TEMP, as::R0, OBJECT_COUNT_OFFSET + 4);                 // (the hash: the 4 bytes behind the count)

    a.add_constant(as::R1, as::R0, OBJECT_ELEMENTS_OFFSET);
    a.data(as::ALWAYS, as::O_ADD, false, ADDRESS, as::R1, count.low, as::LSL, shift);          // behind the last element
    a.place_label(clear);
    a.memory(false, false, TEMP, as::R1, 0);
    a.memory(false, false, TEMP, as::R1, 4);
    a.add_constant(as::R1, as::R1, 8);
    a.data(as::ALWAYS, as::O_CMP, true, 0, as::R1, ADDRESS);
    a.branch_to(as::C_LO, clear);
    a.place_label(made);
}

/**
 * The runtime makes the object: r0 = the object, or the code falls back with the exception the runtime raised.
 *
 *      the fiber's stack and the register array = the frame state;     // (what the runtime may look at)
 *      the fiber says what runs;                                       // make_fiber_right: an exception lists the callers
 *      r0 = jit_rt_new_...(the class / type / string, the size);       // (each a 64-bit number: r0:r1, r2:r3)
 *      if(thread->signal has "an exception") fall back;
 */
void code_writer::ask_runtime_for_object(value_id id) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];

    write_state_to_memory(state);
    make_fiber_right(state);
    void *helper;
    switch(o.kind) {
        case NEW_OBJECT:            // jit_rt_new_class(class)
            whole_constant(A, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class);
            break;
        case NEW_NUMBER_ARRAY: {    // jit_rt_new_number_array(size, type)
            const pair size = whole_in(o.inputs[0], A);
            a.move(A.low, size.low);
            a.move(A.high, size.high);
            whole_constant(B, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_number_array);
            break;
        }
        case NEW_REFERENCE_ARRAY: { // jit_rt_new_object_array(size)
            const pair size = whole_in(o.inputs[0], A);
            a.move(A.low, size.low);
            a.move(A.high, size.high);
            helper = reinterpret_cast<void*>(jit_rt_new_object_array);
            break;
        }
        case NEW_CLASS_ARRAY: {     // jit_rt_new_class_array(class, size)
            const pair size = whole_in(o.inputs[0], B);
            a.move(B.low, size.low);
            a.move(B.high, size.high);
            whole_constant(A, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class_array);
            break;
        }
        default:                    // jit_rt_new_string(which)
            whole_constant(A, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_string);
            break;
    }
    call_cpp(helper);
    jump_if_exception(fall_back_at(o.state, false));
}

/**
 *      v = a new object        (NEW_OBJECT, NEW_NUMBER_ARRAY, NEW_REFERENCE_ARRAY, NEW_CLASS_ARRAY, NEW_STRING)
 *
 * An instance of a small class and a short array: made here (make_object_here, make_array_here); only when the
 * thread's list is empty - or the array turns out long - the runtime is asked, behind the blocks
 * (write_runtime_made_objects). Everything else: the runtime, right here.
 */
void code_writer::write_new_object(value_id id) {
    const operation &o = form.of(id);
    const bool instance_here = o.kind == NEW_OBJECT && can_be_made_here(vm.classes + o.number);
    const bool array_here = arrays_can_be_made_here()
                            && (o.kind == NEW_NUMBER_ARRAY || o.kind == NEW_REFERENCE_ARRAY || o.kind == NEW_CLASS_ARRAY);
    if(!instance_here && !array_here) {
        ask_runtime_for_object(id);
        set_reference(id, as::R0);
        return;
    }
    if(array_here && form.of(o.inputs[0]).kind == WHOLE_CONSTANT && form.of(o.inputs[0]).number <= 0) {
        a.constant(as::R0, 0);              // `new long[0]`: null, and nothing to ask anybody
        set_reference(id, as::R0);
        return;
    }

    runtime_made_object from_runtime;
    from_runtime.label = a.new_label();
    from_runtime.back = a.new_label();
    from_runtime.id = id;
    runtime_made_objects.push_back(from_runtime);

    if(instance_here) {
        make_object_here(vm.classes + o.number, from_runtime.label);
    } else if(o.kind == NEW_NUMBER_ARRAY) {
        make_array_here(o.inputs[0], element_size((int) o.number),
                        object_heap::header_bits(object_kind::number_array, (data_type) o.number, 0), from_runtime.label);
    } else {
        const bool of_a_class = o.kind == NEW_CLASS_ARRAY;
        make_array_here(o.inputs[0], (int) sizeof(object),
                        object_heap::header_bits(object_kind::object_array, of_a_class ? type_class : type_object,
                                                 of_a_class ? (uint32_t) o.number : 0), from_runtime.label);
    }
    a.place_label(from_runtime.back);
    set_reference(id, as::R0);
}

/** behind the blocks: the objects the code could not make itself (the thread's list was empty) */
void code_writer::write_runtime_made_objects() {
    for(size_t i = 0; i < runtime_made_objects.size(); i++) {
        const runtime_made_object one = runtime_made_objects[i];
        a.place_label(one.label);
        ask_runtime_for_object(one.id);
        a.branch_to(as::ALWAYS, one.back);
    }
}

} // namespace arm32
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM32
