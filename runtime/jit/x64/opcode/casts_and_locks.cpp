//
// Casts, type tests, SWAP and the object lock. All of them are calls into the
// runtime (jit_runtime.h): prepare_runtime_call(), the call, load_vm_registers().
//

#include "../x64_generator.h"

using namespace asmjit;

namespace x64jit {

/**
 * `header` holds the first 32 bits of an object's header: go to `none` unless the object has a
 * class - its element type is type_class (an instance, statics, an array of a class) or it is a
 * string (sharp_object::has_class). `scratch` is used up; `header` is kept.
 */
void X64Generator::emit_has_class(const x86::Gp &header, const x86::Gp &scratch, const Label &none) {
    Label has = a.newLabel();
    a.mov(scratch, header);
    a.shr(scratch, OBJECT_ELEMENT_TYPE_SHIFT);
    a.and_(scratch, OBJECT_ELEMENT_TYPE_MASK);
    a.cmp(scratch, (int)type_class);
    a.je(has);
    a.mov(scratch, header);
    a.shr(scratch, OBJECT_KIND_SHIFT);
    a.and_(scratch, OBJECT_KIND_MASK);
    a.cmp(scratch, (int)object_kind::string);
    a.jne(none);
    a.bind(has);
}

emit_result X64Generator::emit_casts_and_locks() {
    switch(op) {
        case Opcode::CAST: {    // cast_object(ptr, a)
            // The usual cast is right: the object is of the class asked for, which is one bit of the
            // table of class relations (types/sharp_class.h) - read here, no call. Everything else -
            // null, an array, a class that is not it - goes to the runtime, which raises the exception.
            Label fine = a.newLabel(), ask = a.newLabel();
            if(class_relations != nullptr && single >= 0 && single < (Int)vm.mf.classes) {
                a.test(PTR, PTR);
                a.jz(ask);
                a.mov(rcx, x86::qword_ptr(PTR));
                a.test(rcx, rcx);
                a.jz(ask);
                a.mov(x86::ecx, x86::dword_ptr(rcx, OBJECT_CLASS_OFFSET));
                emit_has_class(x86::ecx, x86::edx, ask);
                a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);
                a.mov(rdx, (uint64_t)(uintptr_t)(class_relations + (size_t)single * class_relation_row_bytes));
                a.bt(x86::dword_ptr(rdx), x86::ecx);
                a.jc(fine);
            }
            a.bind(ask);
            prepare_runtime_call();
            a.mov(rdi, (int64_t)single);
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_cast));
            load_vm_registers();
            a.bind(fine);
            return emitted;
        }
        case Opcode::VARCAST:   // cast_numeric_array(ptr, a)
            prepare_runtime_call();
            a.mov(rdi, (int64_t)dual1);
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_cast_number_array));
            load_vm_registers();
            return emitted;
        case Opcode::IS: {      // regs[a] = is_type(ptr, b)
            // Answered here, without a call, from the object's header and the table of class
            // relations (types/sharp_class.h), as is_type answers it (types/sharp_type.cpp):
            //      null                    0
            //      a number array          its element type == b
            //      an object with a class  bit (its class) of row b       (b a class of the program)
            //      anything else           0
            if(class_relations == nullptr) {
                prepare_runtime_call();
                a.mov(rdi, (int64_t)raw);
                call_runtime_checked(reinterpret_cast<void*>(jit_rt_is));
                load_vm_registers();
                store_vm_register(single, rax);
                return emitted;
            }
            Label done = a.newLabel(), with_class = a.newLabel();
            a.xor_(x86::eax, x86::eax);
            a.test(PTR, PTR);
            a.jz(done);
            a.mov(rcx, x86::qword_ptr(PTR));
            a.test(rcx, rcx);
            a.jz(done);
            a.mov(x86::ecx, x86::dword_ptr(rcx, OBJECT_CLASS_OFFSET));
            // a number array: its element type against b
            a.mov(x86::edx, x86::ecx);
            a.shr(x86::edx, OBJECT_KIND_SHIFT);
            a.and_(x86::edx, OBJECT_KIND_MASK);
            a.cmp(x86::edx, (int)object_kind::number_array);
            a.jne(with_class);
            a.mov(x86::edx, x86::ecx);
            a.shr(x86::edx, OBJECT_ELEMENT_TYPE_SHIFT);
            a.and_(x86::edx, OBJECT_ELEMENT_TYPE_MASK);
            a.cmp(x86::edx, Imm((int64_t)raw));
            a.sete(x86::al);
            a.jmp(done);
            a.bind(with_class);
            if(raw >= 0 && raw < (Int)vm.mf.classes) {
                emit_has_class(x86::ecx, x86::edx, done);
                a.and_(x86::ecx, OBJECT_CLASS_ID_MASK);
                a.mov(rdx, (uint64_t)(uintptr_t)(class_relations + (size_t)raw * class_relation_row_bytes));
                a.bt(x86::dword_ptr(rdx), x86::ecx);
                a.setc(x86::al);
            }
            a.bind(done);
            store_vm_register(single, rax);
            return emitted;
        }
        case Opcode::SWAP:      // swap the two slots on top of the stack
            prepare_runtime_call();
            a.mov(rdi, THREAD);
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_swap));
            load_vm_registers();
            return emitted;
        case Opcode::LOCK:      // if(lock_object(ptr->o)) return;   (the fiber waits, and runs LOCK again)
            prepare_runtime_call();
            a.mov(rdi, THREAD);
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_lock));
            a.test(x86::eax, x86::eax);
            a.jnz(exitSwitch);                  // task->pc is this LOCK
            load_vm_registers();
            return emitted;
        case Opcode::ULOCK:
            prepare_runtime_call();
            a.mov(rdi, THREAD);
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_unlock));
            load_vm_registers();
            return emitted;

        default:
            return not_mine;
    }
}

} // namespace x64jit
