//
// Number fields of a class instance (GETF / PUTF) and elements of number arrays
// (ALOAD* / ASTORE*). The object is the one ptr points at.
//
//      getf ebx, field at 8, int  (null checks)  mov rax, [rbp]   ; the object
//                                 movsxd rdx, dword [rax + 16 + 8]   ; the fields are right behind the 16-byte header
//                                 mov rsi, rdx                    ; ebx lives in rsi
//
// The field's byte offset and kind are in the instruction (the compiler placed it): a constant
// displacement, and a load or store of the field's own size.
//
// The array instruction says how wide an element is and whether it is signed
// (see element_size() in memory/sharp_object.h). The index was checked by a
// CHECKLEN the compiler put in front.
//

#include "../x64_generator.h"

using namespace asmjit;

namespace x64jit {

void X64Generator::load_field(const x86::Gp &to, const x86::Gp &base, int32_t at, int kind) {
    switch(kind) {
        case FK_INT8:   a.movsx(to.r64(), x86::byte_ptr(base, at)); break;
        case FK_UINT8:  a.movzx(to.r32(), x86::byte_ptr(base, at)); break;
        case FK_INT16:  a.movsx(to.r64(), x86::word_ptr(base, at)); break;
        case FK_UINT16: a.movzx(to.r32(), x86::word_ptr(base, at)); break;
        case FK_INT32:  a.movsxd(to.r64(), x86::dword_ptr(base, at)); break;
        case FK_UINT32: a.mov(to.r32(), x86::dword_ptr(base, at)); break;
        default:        a.mov(to.r64(), x86::qword_ptr(base, at)); break;
    }
}

void X64Generator::store_field(const x86::Gp &base, int32_t at, const x86::Gp &from, int kind) {
    switch(field_size(kind)) {
        case 1:  a.mov(x86::byte_ptr(base, at), from.r8()); break;
        case 2:  a.mov(x86::word_ptr(base, at), from.r16()); break;
        case 4:  a.mov(x86::dword_ptr(base, at), from.r32()); break;
        default: a.mov(x86::qword_ptr(base, at), from.r64()); break;
    }
}

/**
 * rax = what `sizeof` gives for the object in `o` (not null; sizeof_count in virtual_machine.h): the
 * header's length for an array or a string; for an instance or a static object, its class record's
 * instanceFields or staticFields. Kinds: instance 0, statics 4, the arrays and strings 1 - 3, so bits
 * 28 and 29 of the class word say "an array or a string", bit 30 "a static object". Uses rdx.
 */
void X64Generator::sizeof_into_eax(const x86::Gp &o) {
    static_assert((int) object_kind::instance == 0 && (int) object_kind::statics == 4
                  && (int) object_kind::object_array == 1 && (int) object_kind::number_array == 2
                  && (int) object_kind::string == 3 && OBJECT_KIND_SHIFT == 28,
                  "sizeof_into_eax tells the kinds apart by bits 28 - 30 of the class word");
    Label counted = a.newLabel(), statics = a.newLabel(), done = a.newLabel();
    a.mov(x86::edx, x86::dword_ptr(o, OBJECT_CLASS_OFFSET));
    a.test(x86::edx, 3u << 28);
    a.jnz(counted);                                 // an array or a string: its length
    a.mov(x86::eax, x86::edx);
    a.and_(x86::edx, OBJECT_CLASS_ID_MASK);
    a.imul(x86::rdx, x86::rdx, (int32_t) sizeof(sharp_class));
    a.test(x86::eax, 1u << 30);
    a.mov(x86::rax, (uint64_t) vm.classes);         // (mov and lea leave the flags alone)
    a.lea(x86::rax, x86::ptr(x86::rax, x86::rdx));  // the class record
    a.jnz(statics);
    a.mov(x86::rax, x86::qword_ptr(x86::rax, (int32_t) offsetof(sharp_class, instanceFields)));
    a.jmp(done);
    a.bind(statics);
    a.mov(x86::rax, x86::qword_ptr(x86::rax, (int32_t) offsetof(sharp_class, staticFields)));
    a.jmp(done);
    a.bind(counted);
    a.mov(x86::eax, x86::dword_ptr(o, OBJECT_COUNT_OFFSET));
    a.bind(done);
}

emit_result X64Generator::emit_fields_and_arrays() {
    switch(op) {
        // number fields of the object in ptr (a whole number widened coming in, cut going out)
        case Opcode::GETF:      // regs[a] = ptr->o.<field b>
            load_object_or_throw();
            load_field(rdx, rax, (int32_t)(OBJECT_FIELDS_OFFSET + fieldOffset), fieldKind);
            store_vm_register(dual1, rdx);
            return emitted;
        case Opcode::PUTF:      // ptr->o.<field b> = regs[a]
            load_object_or_throw();
            load_vm_register(rdx, dual1);
            store_field(rax, (int32_t)(OBJECT_FIELDS_OFFSET + fieldOffset), rdx, fieldKind);
            return emitted;

        // elements of the number array in ptr: regs[a] = array[regs[b]]
        case Opcode::ALOAD8: case Opcode::ALOADU8: case Opcode::ALOAD16: case Opcode::ALOADU16:
        case Opcode::ALOAD32: case Opcode::ALOADU32: case Opcode::ALOAD64:
            load_object_or_throw();
            load_vm_register(rdx, dual2);
            switch(op) {
                case Opcode::ALOAD8:   a.movsx(rax, x86::byte_ptr(rax, rdx, 0, OBJECT_ELEMENTS_OFFSET)); break;
                case Opcode::ALOADU8:  a.movzx(x86::eax, x86::byte_ptr(rax, rdx, 0, OBJECT_ELEMENTS_OFFSET)); break;
                case Opcode::ALOAD16:  a.movsx(rax, x86::word_ptr(rax, rdx, 1, OBJECT_ELEMENTS_OFFSET)); break;
                case Opcode::ALOADU16: a.movzx(x86::eax, x86::word_ptr(rax, rdx, 1, OBJECT_ELEMENTS_OFFSET)); break;
                case Opcode::ALOAD32:  a.movsxd(rax, x86::dword_ptr(rax, rdx, 2, OBJECT_ELEMENTS_OFFSET)); break;
                case Opcode::ALOADU32: a.mov(x86::eax, x86::dword_ptr(rax, rdx, 2, OBJECT_ELEMENTS_OFFSET)); break;
                default:               a.mov(rax, x86::qword_ptr(rax, rdx, 3, OBJECT_ELEMENTS_OFFSET)); break;
            }
            store_vm_register(dual1, rax);
            return emitted;
        // array[regs[a]] = regs[b]
        case Opcode::ASTORE8: case Opcode::ASTORE16: case Opcode::ASTORE32: case Opcode::ASTORE64:
            load_object_or_throw();
            a.mov(rcx, rax);
            load_vm_register(rdx, dual1);
            load_vm_register(rax, dual2);
            switch(op) {
                case Opcode::ASTORE8:  a.mov(x86::byte_ptr(rcx, rdx, 0, OBJECT_ELEMENTS_OFFSET), x86::al); break;
                case Opcode::ASTORE16: a.mov(x86::word_ptr(rcx, rdx, 1, OBJECT_ELEMENTS_OFFSET), x86::ax); break;
                case Opcode::ASTORE32: a.mov(x86::dword_ptr(rcx, rdx, 2, OBJECT_ELEMENTS_OFFSET), x86::eax); break;
                default:               a.mov(x86::qword_ptr(rcx, rdx, 3, OBJECT_ELEMENTS_OFFSET), rax); break;
            }
            return emitted;
        default:
            return not_mine;
    }
}

} // namespace x64jit
