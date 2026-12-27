//
// New objects (jit/x64/opcode/allocation.cpp): the runtime makes them, the result is pushed.
//
#include "../arm_generator.h"
#include "../../../memory/tracing_collector.h"
#include "../../../memory/object_heap.h"
#include "../../../memory/heap.h"
#include "../../../types/sharp_class.h"

namespace armjit {

/*
 * A CLASS INSTANCE MADE BY COMPILED CODE (newclass) - jit/x64/opcode/allocation.cpp says what and why; the same steps:
 *
 *      PA = thread->heap.free_blocks[c];           // the free list of the thread's page of the class's size class
 *      if(PA == null) goto slow;                   // none left: the runtime (it takes another page)
 *      thread->heap.free_blocks[c] = PA->free_link;
 *      PA->header = the class, the kind, young;    // one 64-bit word, worked out here
 *      every word of its fields = 0;
 *      goto done;
 *
 * Not done here (the runtime makes the object as before): a class of more than INLINE_NEW_MOST_FIELDS words of
 * fields, a collector under -gcstress (the debug VM: every object is counted there), builds that check allocations.
 */
#if !defined(SAFE_EXECUTION) && !defined(SHARP_TYPE_CHECK)
#define SHARP_ARM_JIT_INLINE_NEW
#endif
#define INLINE_NEW_MOST_FIELDS 32

/** emits the fast path for `newclass` of this class (the object in PA) and returns true; false when it has to be the runtime's */
bool ArmGenerator::emit_new_class_inline(Int classAddress, int slow, int done) {
#ifndef SHARP_ARM_JIT_INLINE_NEW
    (void) classAddress; (void) slow; (void) done;
    return false;
#else
    if(tgc_stress_is_on() || classAddress < 0 || classAddress >= (Int) vm.mf.classes) return false;
    sharp_class *sc = vm.classes + classAddress;
    int c = sc->size_class;
    if(sc->instanceWords < 0 || sc->instanceWords > INLINE_NEW_MOST_FIELDS || c == NOT_A_SIZE_CLASS) return false;
    size_t fields = (size_t) sc->instanceWords;     // (the words the fields are packed into)

    static_assert(OBJECT_FIELDS_OFFSET == 8 && object_layout::free_link == 8,
                  "the inline newclass writes the header as one word, the fields come right behind it - and a free "
                  "block's second word is the link to the next one (memory/object_heap.h)");
    uint64_t firstWord = object_heap::header_bits(object_kind::instance, type_class, (uint32_t) sc->address);
    int32_t list = (int32_t) (offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks) + sizeof(void*) * c);

    m.p_load(PA, THREAD, list);                     // block = the thread's free list of class c
    m.p_jump_if_zero(PA, slow);
    m.p_load(PB, PA, object_layout::free_link);     // the list = the next free block
    m.p_store(PB, THREAD, list);
    m.v_constant(V0, (int64_t) firstWord);          // the class, the kind, young: the whole header
    m.v_store(V0, PA, 0);
    if(fields > 0) {                                // every field starts as zero bits
        m.v_constant(V0, 0);
        for(size_t i = 0; i < fields; i++)
            m.v_store(V0, PA, (int32_t) (OBJECT_FIELDS_OFFSET + sizeof(object) * i));
    }
    m.jump(done);
    return true;
#endif
}

emit_result ArmGenerator::emit_allocation() {
    switch(op) {
        case Opcode::NEWCLASS:
        case Opcode::NEWARRAY:
        case Opcode::NEWOBJARRAY:
        case Opcode::NEWCLASSARRAY:
        case Opcode::NEWSTRING: {
            // a small class instance: made right here, the runtime only when the thread's list is empty
            int fromRuntime = m.label(), made = m.label();
            bool inlined = op == Opcode::NEWCLASS && emit_new_class_inline((Int) raw, fromRuntime, made);
            if(inlined) m.bind(fromRuntime);
            prepare_runtime_call();
            switch(op) {
                case Opcode::NEWCLASS:      // create_object(&vm.classes[b])
                    call_checked(reinterpret_cast<void*>(jit_rt_new_class), { Arg::constant(raw) });
                    break;
                case Opcode::NEWARRAY:      // create_object(regs[a], (data_type)b)
                    load_register(V0, dual1);
                    call_checked(reinterpret_cast<void*>(jit_rt_new_number_array), { Arg::value(V0), Arg::constant(dual2) });
                    break;
                case Opcode::NEWOBJARRAY:   // create_object(regs[a])
                    load_register(V0, single);
                    call_checked(reinterpret_cast<void*>(jit_rt_new_object_array), { Arg::value(V0) });
                    break;
                case Opcode::NEWCLASSARRAY: // create_object(vm.classes + b, regs[a])
                    load_register(V0, single);
                    call_checked(reinterpret_cast<void*>(jit_rt_new_class_array), { Arg::constant(raw), Arg::value(V0) });
                    break;
                default:                    // the string constant a
                    call_checked(reinterpret_cast<void*>(jit_rt_new_string), { Arg::constant(single) });
                    break;
            }
            m.result_to_pointer(PA);
            if(inlined) m.bind(made);
            m.keep_pointer(PA);                 // the push below may call the runtime
            push_stack_slot();
            m.kept_pointer(PA);
            m.p_store_object(PA, SP, slot_object(0));
            return emitted;
        }
        default:
            return not_mine;
    }
}

} // namespace armjit
