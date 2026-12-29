//
// NEW OBJECTS (code_writer.h).
//
// An instance of a small class is made right here, as the first compiler's code makes it (jit/x64/opcode/
// allocation.cpp): a block off the thread's free list of that size, the header, the fields zeroed - a dozen
// instructions and no call. So is a short array; one of no elements is null, with nothing made at all. Everything
// else - the list is empty, a long array, a string - asks the runtime (ask_runtime_for_object), which needs the
// fiber made right first: it may raise an exception.
//
// The collector never runs inside the making of an object (it is only asked to, and runs at the next safe point),
// so the new object can sit in a register until it is stored somewhere.
//

#include "code_writer.h"

#ifdef SHARP_OPTIMIZING_X64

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
namespace x64 {

// (a class of more words of fields than this is the runtime's: one store a word would be a lot of code for one `new`)
static const int MOST_FIELDS_MADE_HERE = 32;

/** can an instance of the class be made by the code itself? (as the first compiler decides: emit_new_class_inline) */
static bool can_be_made_here(const sharp_class *made_of) {
#if defined(SAFE_EXECUTION) || defined(SHARP_TYPE_CHECK)
    return false;
#else
    return !tgc_stress_is_on() && made_of->size_class != NOT_A_SIZE_CLASS
           && made_of->instanceWords >= 0 && made_of->instanceWords <= MOST_FIELDS_MADE_HERE;
#endif
}

/**
 *      rax = thread->heap.free_blocks[the class's size];       // the next free block of that size
 *      if(rax == null) goto none_left;
 *      thread->heap.free_blocks[...] = rax->next;              // (a free block's second word)
 *      rax->header = an instance of this class, young;
 *      every word of its fields = 0;
 */
void code_writer::make_object_here(const sharp_class *made_of, const Label &none_left) {
    const x86::Mem list = x86::qword_ptr(THREAD, (int32_t) (offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks)
                                                            + sizeof(void*) * made_of->size_class));
    a.mov(rax, list);
    a.test(rax, rax);
    a.jz(none_left);
    a.mov(rcx, x86::qword_ptr(rax, object_layout::free_link));
    a.mov(list, rcx);

    a.mov(rcx, object_heap::header_bits(object_kind::instance, type_class, (uint32_t) made_of->address));
    a.mov(x86::qword_ptr(rax), rcx);
    if(made_of->instanceWords > 0) {
        a.xor_(x86::ecx, x86::ecx);
        for(int word = 0; word < made_of->instanceWords; word++)
            a.mov(x86::qword_ptr(rax, OBJECT_FIELDS_OFFSET + 8 * word), rcx);
    }
}

// (an array with more bytes of elements than this is the runtime's: it clears them faster than the loop here)
static const int MOST_ARRAY_BYTES_MADE_HERE = 512;

/** can arrays be made by the code itself? (the same builds as instances) */
static bool arrays_can_be_made_here() {
#if defined(SAFE_EXECUTION) || defined(SHARP_TYPE_CHECK)
    return false;
#else
    return !tgc_stress_is_on();
#endif
}

/**
 * AN ARRAY, MADE HERE: the same free lists an instance comes from, the list picked by the array's size.
 *
 *      rax = null;
 *      if(length <= 0) goto made;          // an array of no elements is null (create_object): what every new list starts with
 *      if(length * element_bytes > MOST_ARRAY_BYTES_MADE_HERE) goto runtime;
 *      list = &thread->heap.free_blocks[size_class_by_eighths[(16 + length * element_bytes + 7) / 8]];
 *      rax = *list;
 *      if(rax == null) goto runtime;
 *      *list = rax->next;
 *      rax->header = header;  rax->count = length;  rax->hash = 0;
 *      every 8 bytes of its elements = 0;          // (a block is whole 8-byte words: heap.h)
 *  made:
 * `element_bytes`: 1, 2, 4 or 8. Uses rax, rcx and rdx; the length is read twice (rcx is used in between).
 */
void code_writer::make_array_here(value_id length, int element_bytes, uint64_t header, const Label &runtime) {
    const uint32_t shift = element_bytes == 8 ? 3 : element_bytes == 4 ? 2 : element_bytes == 2 ? 1 : 0;
    const int32_t lists = (int32_t) (offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks));
    Label made = a.newLabel();

    whole_register count = whole_in(length, rcx);
    a.xor_(x86::eax, x86::eax);
    a.test(count, count);
    a.jle(made);
    a.cmp(count, MOST_ARRAY_BYTES_MADE_HERE / element_bytes);
    a.ja(runtime);

    a.mov(rdx, count);
    if(shift != 0) a.shl(rdx, shift);
    a.add(rdx, (int32_t) (OBJECT_ELEMENTS_OFFSET + 7));
    a.shr(rdx, 3);
    a.mov(rax, (uint64_t) (uintptr_t) size_class_by_eighths);
    a.movzx(x86::edx, x86::byte_ptr(rax, rdx));
    a.lea(rdx, x86::qword_ptr(THREAD, rdx, 3, lists));

    a.mov(rax, x86::qword_ptr(rdx));
    a.test(rax, rax);
    a.jz(runtime);
    a.mov(rcx, x86::qword_ptr(rax, object_layout::free_link));
    a.mov(x86::qword_ptr(rdx), rcx);

    a.mov(rdx, header);
    a.mov(x86::qword_ptr(rax), rdx);
    count = whole_in(length, rcx);
    a.mov(x86::dword_ptr(rax, OBJECT_COUNT_OFFSET), count.r32());
    a.mov(x86::dword_ptr(rax, OBJECT_COUNT_OFFSET + 4), 0);         // (the hash: the 4 bytes behind the count)

    Label clear = a.newLabel();
    a.lea(rdx, x86::qword_ptr(rax, OBJECT_ELEMENTS_OFFSET));
    a.lea(rcx, x86::qword_ptr(rax, count, shift, OBJECT_ELEMENTS_OFFSET));     // behind the last element
    a.bind(clear);
    a.mov(x86::qword_ptr(rdx), 0);
    a.add(rdx, 8);
    a.cmp(rdx, rcx);
    a.jb(clear);
    a.bind(made);
}

/**
 * The runtime makes the object: rax = the object, or the code falls back with the exception the runtime raised.
 *
 *      the fiber's stack and the register array = the frame state;     // (what the runtime may look at)
 *      the fiber says what runs;                                       // make_fiber_right: an exception lists the callers
 *      rax = jit_rt_new_...(the class / type / string, the size);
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
            a.mov(FIRST_ARGUMENT, o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class);
            break;
        case NEW_NUMBER_ARRAY:      // jit_rt_new_number_array(size, type)
            saved_whole(FIRST_ARGUMENT, o.inputs[0]);
            a.mov(SECOND_ARGUMENT, o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_number_array);
            break;
        case NEW_REFERENCE_ARRAY:   // jit_rt_new_object_array(size)
            saved_whole(FIRST_ARGUMENT, o.inputs[0]);
            helper = reinterpret_cast<void*>(jit_rt_new_object_array);
            break;
        case NEW_CLASS_ARRAY:       // jit_rt_new_class_array(class, size)
            saved_whole(SECOND_ARGUMENT, o.inputs[0]);
            a.mov(FIRST_ARGUMENT, o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_class_array);
            break;
        default:                    // jit_rt_new_string(which)
            a.mov(FIRST_ARGUMENT, o.number);
            helper = reinterpret_cast<void*>(jit_rt_new_string);
            break;
    }
    a.mov(rax, (uint64_t) helper);
    a.call(rax);
    restore_layout_registers();

    a.test(x86::qword_ptr(THREAD, offsetof(sharp_thread, signal)), 1 << tsig_except);
    a.jnz(fall_back_at(o.state, false));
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
        set_whole(id, rax);
        return;
    }
    if(array_here && form.of(o.inputs[0]).kind == WHOLE_CONSTANT && form.of(o.inputs[0]).number <= 0) {
        a.xor_(x86::eax, x86::eax);         // `new long[0]`: null, and nothing to ask anybody
        set_whole(id, rax);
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
    set_whole(id, rax);
}

/** behind the blocks: the objects the code could not make itself (the thread's list was empty) */
void code_writer::write_runtime_made_objects() {
    for(const runtime_made_object &one : runtime_made_objects) {
        a.bind(one.label);
        ask_runtime_for_object(one.id);
        a.jmp(one.back);
    }
}

} // namespace x64
} // namespace optimizing

#endif // SHARP_OPTIMIZING_X64
