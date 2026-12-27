//
// Casts, `is`, swap, lock and unlock (jit/x64/opcode/casts_and_locks.cpp). A cast that is right and `is` are
// answered from the object's header and the table of class relations; the rest is done by the runtime.
//
#include "../arm_generator.h"

namespace armjit {

emit_result ArmGenerator::emit_casts_and_locks() {
    switch(op) {
        case Opcode::CAST: {    // cast_object(ptr, a)
            // The usual cast is right: the object is of the class asked for, which is one bit of the
            // table of class relations (types/sharp_class.h) - read here, no call. Everything else -
            // null, an array, a class that is not it - goes to the runtime, which raises the exception.
            //      if(ptr != null && ptr->o != null && ptr->o has a class && relation(a, its class)) goto fine;
            //      jit_rt_cast(a);
            //      fine:
            int fine = m.label(), ask = m.label();
            if(class_relations != nullptr && single >= 0 && single < (Int) vm.mf.classes) {
                m.p_jump_if_zero(PTR, ask);
                m.p_load(PA, PTR, 0);
                m.p_jump_if_zero(PA, ask);
                m.p_load_32(PA, PA, OBJECT_CLASS_OFFSET);
                jump_unless_has_class(PA, PB, ask);
                m.p_and(PA, OBJECT_CLASS_ID_MASK);
                class_relation_bit(single);
                m.p_jump_if_bits(PA, 1, true, fine);
            }
            m.bind(ask);
            prepare_runtime_call();
            call_checked(reinterpret_cast<void*>(jit_rt_cast), { Arg::constant(single) });
            m.bind(fine);
            return emitted;
        }
        case Opcode::VARCAST:   // cast_numeric_array(ptr, a)
            prepare_runtime_call();
            call_checked(reinterpret_cast<void*>(jit_rt_cast_number_array), { Arg::constant(dual1) });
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
                call_checked(reinterpret_cast<void*>(jit_rt_is), { Arg::constant(raw) });
                m.result_to_value(V0);
                store_register(single, V0);
                return emitted;
            }
            int no = m.label(), yes = m.label(), store = m.label(), numbers = m.label();
            m.p_jump_if_zero(PTR, no);
            m.p_load(PA, PTR, 0);
            m.p_jump_if_zero(PA, no);
            m.p_load_32(PA, PA, OBJECT_CLASS_OFFSET);
            m.p_move(PB, PA);
            m.p_shift_right(PB, OBJECT_KIND_SHIFT);
            m.p_and(PB, OBJECT_KIND_MASK);
            m.p_jump_if_equals(PB, (int32_t) object_kind::number_array, numbers);
            if(raw >= 0 && raw < (Int) vm.mf.classes) {
                jump_unless_has_class(PA, PB, no);
                m.p_and(PA, OBJECT_CLASS_ID_MASK);
                class_relation_bit(raw);
                m.p_jump_if_bits(PA, 1, true, yes);
            }
            m.jump(no);
            m.bind(numbers);            // a number array: its element type against b
            m.p_shift_right(PA, OBJECT_ELEMENT_TYPE_SHIFT);
            m.p_and(PA, OBJECT_ELEMENT_TYPE_MASK);
            m.p_jump_if_equals(PA, (int32_t) raw, yes);
            m.bind(no);
            m.v_constant(V0, 0);
            m.jump(store);
            m.bind(yes);
            m.v_constant(V0, 1);
            m.bind(store);
            store_register(single, V0);
            return emitted;
        }
        case Opcode::SWAP:      // swap the two slots on top of the stack
            prepare_runtime_call();
            call_checked(reinterpret_cast<void*>(jit_rt_swap), { Arg::pointer(THREAD) });
            m.stack_numbers_changed();
            return emitted;
        case Opcode::LOCK:      // if(lock_object(ptr->o)) return;   (the fiber waits, and runs LOCK again)
            prepare_runtime_call();
            call_checked(reinterpret_cast<void*>(jit_rt_lock), { Arg::pointer(THREAD) });
            m.result_to_pointer(PA);
            m.p_jump_if_not_zero(PA, exitSwitch);       // task->pc is this LOCK
            return emitted;
        case Opcode::ULOCK:
            prepare_runtime_call();
            call_checked(reinterpret_cast<void*>(jit_rt_unlock), { Arg::pointer(THREAD) });
            return emitted;
        default:
            return not_mine;
    }
}

} // namespace armjit
