//
// New objects. The runtime makes the object (jit_rt_new_...), compiled code
// pushes the reference.
//
// The arguments are read from the register ARRAY: prepare_runtime_call() has written
// the homes there, and rdi / rsi - the argument registers - are homes
// themselves (see "Calling C++" in x64_generator.cpp).
//

#include "../x64_generator.h"
#include "../../../memory/tracing_collector.h"
#include "../../../memory/object_heap.h"
#include "../../../memory/heap.h"
#include "../../../types/sharp_class.h"
#include <cstring>

using namespace asmjit;

namespace x64jit {

/*
 * A CLASS INSTANCE MADE BY COMPILED CODE (newclass)
 *
 * What create_object(class) does (memory/sharp_object.cpp; the heap: memory/heap.h, ALLOCATING)
 * is a dozen plain instructions once the class is known - and here it is known when the code is
 * made, size class and all (sharp_class::size_class, worked out when the program was loaded):
 *
 *      block = thread->heap.free_blocks[c]     the free list of the thread's page of that class
 *      none left                               -> the runtime (it takes another page)
 *      thread->heap.free_blocks[c] = the next free block (the block's first word)
 *      the header: two words - the class and the kind, then the length   (worked out here, once)
 *      the fields = 0
 *
 * No C++ call, so the VM registers in their CPU registers are not saved and loaded around it
 * either. The runtime is called when the list is empty - once a page, every few hundred objects.
 * Nothing is counted here: the heap counts blocks when it links them into the list.
 *
 * Not done here (the runtime makes the object as before): a class of more than
 * INLINE_NEW_MOST_FIELDS fields, a collector under -gcstress (every object is counted there), and builds that count or check
 * allocations.
 */
#if !defined(SAFE_EXECUTION) && !defined(SHARP_TELEMETRY) && !defined(SHARP_TYPE_CHECK)
#define SHARP_JIT_INLINE_NEW
#endif
#define INLINE_NEW_MOST_FIELDS 32

/** emits the fast path for `newclass` of this class and returns true; false when it has to be the runtime's */
bool X64Generator::emit_new_class_inline(Int classAddress, Label slow, Label done) {
#ifndef SHARP_JIT_INLINE_NEW
    return false;
#else
    if(tgc_stress_is_on() || classAddress < 0 || classAddress >= (Int) vm.mf.classes) return false;
    sharp_class *sc = vm.classes + classAddress;
    int c = sc->size_class;
    // (a class of many words of fields: one store each would make a lot of code for one `new`)
    if(sc->instanceWords < 0 || sc->instanceWords > INLINE_NEW_MOST_FIELDS || c == NOT_A_SIZE_CLASS) return false;
    size_t fields = (size_t) sc->instanceWords;     // (the words the fields are packed into)

    // the header as create_object() leaves it: the first word (class, element type, kind, young)
    // and the second (the length, and an identity hash not made yet: 0)
    static_assert(OBJECT_HEADER_BYTES == 16 && OBJECT_COUNT_OFFSET == 8,
                  "the inline newclass writes the header as two words - and a free block's first word is "
                  "the link to the next one (memory/object_heap.h)");
    uint64_t firstWord = object_heap::header_bits(object_kind::instance, type_class, (uint32_t) sc->address);
    uint64_t secondWord = (uint64_t) fields;        // count = the words of fields, hash_value = 0

    x86::Mem list = x86::qword_ptr(THREAD, (int32_t)(offsetof(sharp_thread, heap) + offsetof(heap_cache, free_blocks) + sizeof(void*) * c));

    a.mov(rax, list);                               // block = the thread's free list of class c
    a.test(rax, rax);
    a.jz(slow);
    a.mov(rcx, x86::qword_ptr(rax));                // the list = the next free block
    a.mov(list, rcx);

    a.mov(rcx, firstWord);                          // the class, the kind ...
    a.mov(x86::qword_ptr(rax), rcx);
    a.mov(rcx, secondWord);                         // ... the length
    a.mov(x86::qword_ptr(rax, OBJECT_COUNT_OFFSET), rcx);

    if(fields > 0) {                                // every field starts as zero bits
        a.xor_(x86::ecx, x86::ecx);
        for(size_t i = 0; i < fields; i++)
            a.mov(x86::qword_ptr(rax, (int32_t)(OBJECT_DATA_OFFSET + sizeof(object) * i)), rcx);
    }
    a.jmp(done);
    return true;
#endif
}

emit_result X64Generator::emit_allocation() {
    switch(op) {
        case Opcode::NEWCLASS:
        case Opcode::NEWARRAY:
        case Opcode::NEWOBJARRAY:
        case Opcode::NEWCLASSARRAY:
        case Opcode::NEWSTRING: {
            // a small class instance: made right here, the runtime only when the thread's list is empty
            Label fromRuntime = a.newLabel(), made = a.newLabel();
            bool inlined = op == Opcode::NEWCLASS && emit_new_class_inline((Int) raw, fromRuntime, made);
            if(inlined) a.bind(fromRuntime);

            prepare_runtime_call();
            void *helper;
            switch(op) {
                case Opcode::NEWCLASS:      // create_object(&vm.classes[b])
                    a.mov(rdi, (int64_t)raw);
                    helper = reinterpret_cast<void*>(jit_rt_new_class);
                    break;
                case Opcode::NEWARRAY:      // create_object(regs[a], (data_type)b)
                    a.mov(rdi, vm_register_in_memory(dual1));
                    a.mov(rsi, (int64_t)dual2);
                    helper = reinterpret_cast<void*>(jit_rt_new_number_array);
                    break;
                case Opcode::NEWOBJARRAY:   // create_object(regs[a])
                    a.mov(rdi, vm_register_in_memory(single));
                    helper = reinterpret_cast<void*>(jit_rt_new_object_array);
                    break;
                case Opcode::NEWCLASSARRAY: // create_object(vm.classes + b, regs[a])
                    a.mov(rdi, (int64_t)raw);
                    a.mov(rsi, vm_register_in_memory(single));
                    helper = reinterpret_cast<void*>(jit_rt_new_class_array);
                    break;
                default:                    // the string constant a
                    a.mov(rdi, (int64_t)single);
                    helper = reinterpret_cast<void*>(jit_rt_new_string);
                    break;
            }
            call_runtime_checked(helper);
            load_vm_registers();
            if(inlined) a.bind(made);
            a.mov(machine_frame_slot(FRAME_SCRATCH), rax);   // the push below may call a helper
            push_stack_slot();
            a.mov(rax, machine_frame_slot(FRAME_SCRATCH));
            a.mov(stack_object(), rax);
            return emitted;
        }

        default:
            return not_mine;
    }
}

} // namespace x64jit
