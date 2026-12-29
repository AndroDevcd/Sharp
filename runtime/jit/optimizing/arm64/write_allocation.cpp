//
// NEW OBJECTS (code_writer.h).
//
// An instance of a small class is made right here, as the first compiler's code makes it: a block off the thread's
// free list of that size, the header, the fields zeroed - a dozen instructions and no call. So is a short array; one
// of no elements is null, with nothing made at all. Everything else - the list is empty, a long array, a string -
// asks the runtime (ask_runtime_for_object), which needs the fiber made right first: it may raise an exception.
//
// The collector never runs inside the making of an object (it is only asked to, and runs at the next safe point),
// so the new object can sit in a register until it is stored somewhere.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_ARM64

#include "../../jit_runtime.h"
#include "../../../memory/sharp_object.h"
#include "../../../memory/object_heap.h"
#include "../../../memory/heap.h"
#include "../../../memory/tracing_collector.h"
#include "../../../multitasking/thread/sharp_thread.h"
#include "../../../multitasking/thread_state.h"
#include "../../../virtual_machine.h"

using namespace asmjit;

namespace optimizing {
namespace arm64 {

// (a class of more words of fields than this is the runtime's: one store a word would be a lot of code for one `new`)
static const int MOST_FIELDS_MADE_HERE = 32;
// (an array with more bytes of elements than this is the runtime's: it clears them faster than the loop here)
static const int MOST_ARRAY_BYTES_MADE_HERE = 512;
// where a thread's free lists start, in bytes from the thread
static const int64_t FREE_LISTS = (int64_t) (offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks));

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
 *      x0 = *list;                     // the next free block of that size; x16 = the list
 *      if(x0 == null) goto none_left;
 *      *list = x0->next;               // (a free block's link)
 * `list`: how far the list is from the thread, in bytes - or -1: x16 holds its address already.
 */
void code_writer::take_free_block(int64_t list, const Label &none_left) {
    if(list >= 0) {
        constant(x16, (uint64_t) list);
        a.add(x16, THREAD, x16);
    }
    a.ldr(x0, a64::ptr(x16));
    a.cbz(x0, none_left);
    a.ldr(x17, a64::ptr(x0, object_layout::free_link));
    a.str(x17, a64::ptr(x16));
}

/**
 *      x0 = a block off the thread's free list of the class's size, or goto none_left;
 *      x0->header = an instance of this class, young;
 *      every word of its fields = 0;
 */
void code_writer::make_object_here(const sharp_class *made_of, const Label &none_left) {
    take_free_block(FREE_LISTS + (int64_t) sizeof(void*) * made_of->size_class, none_left);
    constant(x17, object_heap::header_bits(object_kind::instance, type_class, (uint32_t) made_of->address));
    a.str(x17, a64::ptr(x0));
    for(int word = 0; word < made_of->instanceWords; word++)
        a.str(xzr, a64::ptr(x0, OBJECT_FIELDS_OFFSET + 8 * word));
}

/**
 * AN ARRAY, MADE HERE: the same free lists an instance comes from, the list picked by the array's size.
 *
 *      x0 = null;
 *      if(length <= 0) goto made;          // an array of no elements is null (create_object): what every new list starts with
 *      if(length * element_bytes > MOST_ARRAY_BYTES_MADE_HERE) goto runtime;
 *      list = &thread->heap.free_blocks[size_class_by_eighths[(16 + length * element_bytes + 7) / 8]];
 *      x0 = a block off that list, or goto runtime;
 *      x0->header = header;  x0->count = length;  x0->hash = 0;
 *      every 8 bytes of its elements = 0;          // (a block is whole 8-byte words: heap.h)
 *  made:
 * `element_bytes`: 1, 2, 4 or 8. The length stays in its register, or in x9.
 */
void code_writer::make_array_here(value_id length, int element_bytes, uint64_t header, const Label &runtime) {
    const uint32_t shift = element_bytes == 8 ? 3 : element_bytes == 4 ? 2 : element_bytes == 2 ? 1 : 0;
    Label made = a.newLabel(), clear = a.newLabel();

    const whole_register count = whole_in(length, x9);
    constant(x0, 0);
    a.cmp(count, Imm(0));
    a.b_le(made);
    a.cmp(count, Imm(MOST_ARRAY_BYTES_MADE_HERE / element_bytes));
    a.b_hi(runtime);

    a.lsl(x10, count, Imm(shift));
    a.add(x10, x10, Imm(OBJECT_ELEMENTS_OFFSET + 7));
    a.lsr(x10, x10, Imm(3));
    constant(x16, (uint64_t) (uintptr_t) size_class_by_eighths);
    a.ldrb(x10.w(), a64::ptr(x16, x10));
    constant(x16, (uint64_t) FREE_LISTS);
    a.add(x16, THREAD, x16);
    a.add(x16, x16, x10, a64::lsl(3));
    take_free_block(-1, runtime);

    constant(x17, header);
    a.str(x17, a64::ptr(x0));
    a.str(count.w(), a64::ptr(x0, OBJECT_COUNT_OFFSET));
    a.str(wzr, a64::ptr(x0, OBJECT_COUNT_OFFSET + 4));          // (the hash: the 4 bytes behind the count)

    a.add(x16, x0, Imm(OBJECT_ELEMENTS_OFFSET));
    a.add(x17, x16, count, a64::lsl(shift));                    // behind the last element
    a.bind(clear);
    a.str(xzr, a64::ptr_post(x16, 8));
    a.cmp(x16, x17);
    a.b_lo(clear);
    a.bind(made);
}

/**
 * The runtime makes the object: x0 = the object, or the code falls back with the exception the runtime raised.
 *
 *      the fiber's stack and the register array = the frame state;     // (what the runtime may look at)
 *      the fiber says what runs;                                       // make_fiber_right: an exception lists the callers
 *      x0 = jit_rt_new_...(the class / type / string, the size);
 *      if(thread->signal has "an exception") fall back;
 * The layout's registers are saved around it.
 */
void code_writer::ask_runtime_for_object(value_id id) {
    const operation &o = form.of(id);
    const frame_state &state = form.states[(size_t) o.state];

    write_state_to_memory(state);
    save_layout_registers();
    make_fiber_right(state);
    void *helper;
    switch(o.kind) {
        case NEW_OBJECT:            // jit_rt_new_class(class)
            constant(x0, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class);
            break;
        case NEW_NUMBER_ARRAY:      // jit_rt_new_number_array(size, type)
            saved_whole(x0, o.inputs[0]);
            constant(a64::x1, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_number_array);
            break;
        case NEW_REFERENCE_ARRAY:   // jit_rt_new_object_array(size)
            saved_whole(x0, o.inputs[0]);
            helper = reinterpret_cast<void*>(jit_rt_new_object_array);
            break;
        case NEW_CLASS_ARRAY:       // jit_rt_new_class_array(class, size)
            saved_whole(a64::x1, o.inputs[0]);
            constant(x0, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class_array);
            break;
        default:                    // jit_rt_new_string(which)
            constant(x0, (uint64_t) o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_string);
            break;
    }
    call_cpp(helper);
    restore_layout_registers();

    a.ldr(x16, memory(THREAD, offsetof(sharp_thread, signal), 8));
    constant(x17, (uint64_t) 1 << tsig_except);
    a.tst(x16, x17);
    a.b_ne(fall_back_at(o.state, false));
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
        set_whole(id, x0);
        return;
    }
    if(array_here && form.of(o.inputs[0]).kind == WHOLE_CONSTANT && form.of(o.inputs[0]).number <= 0) {
        constant(x0, 0);                    // `new long[0]`: null, and nothing to ask anybody
        set_whole(id, x0);
        return;
    }

    runtime_made_object from_runtime;
    from_runtime.label = a.newLabel();
    from_runtime.back = a.newLabel();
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
    a.bind(from_runtime.back);
    set_whole(id, x0);
}

/** behind the blocks: the objects the code could not make itself (the thread's list was empty) */
void code_writer::write_runtime_made_objects() {
    for(const runtime_made_object &one : runtime_made_objects) {
        a.bind(one.label);
        ask_runtime_for_object(one.id);
        a.b(one.back);
    }
}

} // namespace arm64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_ARM64
