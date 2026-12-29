//
// THE SLOT FORMS (runtime/opcode/opcode.h, 0xa4 .. 0xf0; jit/x64/opcode/slot_forms.cpp): one
// instruction that reads its operands from frame slots and writes its result into one.
//
//      add_s d, a, b               V0 = fp[a];  V1 = fp[b];  V0 = V0 + V1;  fp[d] = V0
//      jlt_s a, b, sense -> L      V0 = fp[a];  V1 = fp[b];  if((V0 < V1) == sense) goto L
//      aload64_s d, array, index   ptr = &fp[array].obj (as `movl` would), null and bounds checked,
//                                  fp[d] = the element
//
// Written with the machine's operations, so it is the same for both ARM processors. Arithmetic and
// jumps are asked of the machine in one piece (slot_operation, slot_jump_if ...): one that keeps
// slots in registers (home_locals) computes in them; the rest goes through v_load / v_store.
//
#include "../arm_generator.h"

namespace armjit {

/**
 * `to` = the object in the slot, or the null exception. The interpreter puts the object pointer on the slot first
 * (as `movl` does); here that is done only on the way to an exception - the one place that reads it
 * (sections/slow_paths.cpp) - and not on every access.
 *
 *      to = fp[slot].obj;
 *      if(to == null) { ptr = &fp[slot].obj; throw nullptr_exception; }     // not where an instruction right before
 *                                                                           // tested this slot (arm_generator.cpp,
 *                                                                           // "A TEST IS NOT MADE TWICE")
 */
void ArmGenerator::slot_object_or_throw(Int slot, PReg to) {
    m.p_load(to, FP, slot_object(slot));
    if(object_is_known(slot)) return;
    int null = request_slow_path(slow_null, pc);
    slowPaths.back().objectSlot = slot;
    m.p_jump_if_zero(to, null);
}

/**
 * ... and the index in slot `index` is inside the array, or the bounds exception (PB is used).
 * indexInV1: V1 = the index as well, for the caller; else the index is tested where it lives (the machine's
 * slot_jump_if_not_below) and the caller reads it there too (slot_item_load, slot_item_store).
 *
 *      to = fp[array].obj;  if(indexInV1) V1 = fp[index];
 *      if(this element is not [PROVEN-ELEMENT]) {
 *          if(to == null) throw nullptr_exception;
 *          if((unsigned) fp[index] >= to->size) throw out of bounds;
 *      }
 */
void ArmGenerator::slot_element_or_throw(Int array, Int index, PReg to, bool indexInV1) {
    // (nothing to test: the compiler proved the element, or an instruction right before tested this very one)
    if(is_proven_element() || element_is_known(array, index)) {
        m.p_load(to, FP, slot_object(array));
        if(indexInV1) m.v_load(V1, FP, slot_number(index));
        return;
    }
    slot_object_or_throw(array, to);
    int outside = request_slow_path(slow_bounds, pc);       // (it reads the index from V1, or from its slot)
    slowPaths.back().objectSlot = array;
    m.p_load_32(PB, to, OBJECT_COUNT_OFFSET);
    if(indexInV1) {
        m.v_load(V1, FP, slot_number(index));
        m.v_jump_if_not_below(V1, PB, outside);             // (a negative index is a huge one)
    } else {
        slowPaths.back().indexSlot = index;
        m.slot_jump_if_not_below(slot_number(index), PB, outside);
    }
}

emit_result ArmGenerator::emit_slot_forms() {
    switch(op) {
        // ---- whole numbers: fp[a] = fp[b] op fp[c]
        case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S: case Opcode::AND_S:
        case Opcode::OR_S: case Opcode::XOR_S: case Opcode::SHL_S: case Opcode::SHR_S: {
            static const VOp operations[8] = { V_ADD, V_SUB, V_MUL, V_AND, V_OR, V_XOR, V_SHL, V_SAR };
            m.slot_operation(operations[op - Opcode::ADD_S], slot_number(triple1), slot_number(triple2), slot_number(triple3));
            return emitted;
        }

        // ---- decimals
        case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S: {
            static const DOp operations[4] = { D_ADD, D_SUB, D_MUL, D_DIV };
            m.slot_decimal_operation(operations[op - Opcode::DADD_S], slot_number(triple1), slot_number(triple2), slot_number(triple3));
            return emitted;
        }
        case Opcode::DMATH_S:   // fp[a] = math function c of fp[b]
            m.d_load(D0, FP, slot_number(triple2));
            if(triple3 == 0xe) m.d_square_root(D0, D0);
            else if(triple3 == 0x11) m.d_absolute(D0, D0);
            else if((triple3 == 0x10 || triple3 == 0xf) && m.d_round(D0, D0, triple3 == 0xf)) { }
            else {
                m.d_constant(D1, 0);
                m.call(reinterpret_cast<void*>(jit_rt_math_numbered), { Arg::constant((int64_t) triple3), Arg::decimal(D0), Arg::decimal(D1) });
                m.result_to_decimal(D0);
            }
            m.d_store(D0, FP, slot_number(triple1));
            return emitted;
        case Opcode::I2D_S:
            m.slot_whole_to_decimal(slot_number(triple1), slot_number(triple2));
            return emitted;
        case Opcode::D2I_S:     // fp[a] = decimal_to_integer(fp[b]): the processor's conversion where it answers the same, else the runtime's
            m.d_load(D0, FP, slot_number(triple2));
            if(!m.v_from_decimal(V0, D0)) {
                m.call(reinterpret_cast<void*>(jit_rt_decimal_to_integer), { Arg::decimal(D0) });
                m.result_to_value(V0);
            }
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;

        // ---- compare and jump: if((fp[a] ? fp[b]) == c) goto <second word>
        case Opcode::JLT_S: case Opcode::JGT_S: case Opcode::JLE_S: case Opcode::JGE_S:
        case Opcode::JEQ_S: case Opcode::JNE_S:
        case Opcode::DJLT_S: case Opcode::DJGT_S: case Opcode::DJLE_S: case Opcode::DJGE_S:
        case Opcode::DJEQ_S: case Opcode::DJNE_S: {
            static const Cond conditions[6] = { LT, GT, LE, GE, EQ, NE };
            if(!before_conditional_jump(raw)) return cannot_compile;
            // jump when the comparison is what the instruction asks for
            if(op >= Opcode::DJLT_S)
                m.slot_decimal_jump_if(slot_number(triple1), slot_number(triple2), conditions[op - Opcode::DJLT_S], triple3 != 0, labels[raw]);
            else
                m.slot_jump_if(slot_number(triple1), slot_number(triple2), conditions[op - Opcode::JLT_S], triple3 != 0, labels[raw]);
            return emitted;
        }

        // ---- elements of a number array
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S: {
            int bytes = op == Opcode::ALOAD8_S || op == Opcode::ALOADU8_S ? 1 : op == Opcode::ALOAD16_S || op == Opcode::ALOADU16_S ? 2
                      : op == Opcode::ALOAD32_S || op == Opcode::ALOADU32_S ? 4 : 8;
            bool is_signed = op == Opcode::ALOAD8_S || op == Opcode::ALOAD16_S || op == Opcode::ALOAD32_S;
            // (a machine that keeps whole numbers in homes tests and uses the index where it lives; one that does
            //  not reads it once, into V1)
            const bool inHomes = m.keeps_whole_homes();
            slot_element_or_throw(triple2, triple3, PA, !inHomes);
            m.p_add(PA, PA, OBJECT_ELEMENTS_OFFSET);            // where the elements start: right behind the header
            if(inHomes) m.slot_item_load(slot_number(triple1), PA, slot_number(triple3), bytes, is_signed);
            else {
                m.v_to_pointer(PB, V1);
                m.item_load(V0, PA, PB, bytes, is_signed);
                m.v_store(V0, FP, slot_number(triple1));
            }
            return emitted;
        }
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S: {
            int bytes = op == Opcode::ASTORE8_S ? 1 : op == Opcode::ASTORE16_S ? 2 : op == Opcode::ASTORE32_S ? 4 : 8;
            const bool inHomes = m.keeps_whole_homes();
            slot_element_or_throw(triple1, triple2, PA, !inHomes);
            m.p_add(PA, PA, OBJECT_ELEMENTS_OFFSET);
            if(inHomes) m.slot_item_store(slot_number(triple3), PA, slot_number(triple2), bytes);
            else {
                m.v_to_pointer(PB, V1);
                m.v_load(V0, FP, slot_number(triple3));
                m.item_store(V0, PA, PB, bytes);
            }
            return emitted;
        }

        // ---- number fields
        case Opcode::GETF_S:    // fp[a] = (fp[b].obj).<field c>
            slot_object_or_throw(triple2, PA);
            // the field: right behind the header; of the kind the instruction says, widened coming in
            if(fieldKind == FK_CELL) m.slot_load(slot_number(triple1), PA, (int32_t) (OBJECT_FIELDS_OFFSET + fieldOffset));
            else m.slot_narrow_load(slot_number(triple1), PA, (int32_t) (OBJECT_FIELDS_OFFSET + fieldOffset), field_size(fieldKind),
                                    fieldKind == FK_INT8 || fieldKind == FK_INT16 || fieldKind == FK_INT32);
            return emitted;
        case Opcode::PUTF_S:    // (fp[a].obj).<field b> = fp[c]
            slot_object_or_throw(triple1, PA);
            if(fieldKind == FK_CELL) m.slot_store(slot_number(triple3), PA, (int32_t) (OBJECT_FIELDS_OFFSET + fieldOffset));
            else m.slot_narrow_store(slot_number(triple3), PA, (int32_t) (OBJECT_FIELDS_OFFSET + fieldOffset), field_size(fieldKind));
            return emitted;
        case Opcode::SIZEOF_S: {    // fp[a] = the length of fp[b].obj, 0 for null
            int done = m.label();
            m.v_constant(V0, 0);
            m.p_load(PA, FP, slot_object(triple2));
            m.p_jump_if_zero(PA, done);
            if(triple3 == 1) {              // an array by its type (the compiler says so): the header's length
                m.p_load_32(PB, PA, OBJECT_COUNT_OFFSET);
                m.v_from_pointer(V0, PB);
            } else {
                sizeof_into_v0();           // elements, characters or fields
            }
            m.bind(done);
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        }

        // ---- references out of an array and out of an object, into a slot (a stack slot is a root
        // of the collector: no write barrier, as PUSHL and POPL have none)
        case Opcode::AGETOBJ_S:
            slot_element_or_throw(triple2, triple3, PA, true);
            m.v_to_pointer(PB, V1);
            m.p_add_scaled(PA, PA, PB, 3);
            m.p_load(PA, PA, OBJECT_ELEMENTS_OFFSET);                  // element i: right behind the header
            m.p_store_object(PA, FP, slot_object(triple1));
            return emitted;
        case Opcode::GETOBJ_S:
            slot_object_or_throw(triple2, PA);
            m.p_load(PA, PA, (int32_t) (OBJECT_FIELDS_OFFSET + triple3 * 8));
            m.p_store_object(PA, FP, slot_object(triple1));
            return emitted;

        // ================================================================ the second group
        case Opcode::JNZ_S: case Opcode::JZ_S: {    // if(fp[a] != 0) / if(fp[a] == 0) goto <second word>
            if(!before_conditional_jump(raw)) return cannot_compile;
            m.slot_jump_if_zero(slot_number(single), op == Opcode::JZ_S, labels[raw]);
            return emitted;
        }
        case Opcode::JNULL_S: {     // if((fp[a].obj is null) == c) goto <second word>
            if(!before_conditional_jump(raw)) return cannot_compile;
            m.p_load(PA, FP, slot_object(triple1));
            if(triple3 != 0) m.p_jump_if_zero(PA, labels[raw]); else m.p_jump_if_not_zero(PA, labels[raw]);
            return emitted;
        }
        case Opcode::ISNULL_S: {    // fp[a] = fp[b].obj is null
            int done = m.label();
            m.v_constant(V0, 1);
            m.p_load(PA, FP, slot_object(triple2));
            m.p_jump_if_zero(PA, done);
            m.v_constant(V0, 0);
            m.bind(done);
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        }
        case Opcode::NOT_S:         // fp[a] = !fp[b]
            m.v_load(V0, FP, slot_number(triple2));
            m.v_constant(V1, 0);
            m.v_compare(V0, V0, V1, EQ);
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
        case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S:
            m.v_load(V0, FP, slot_number(triple2));
            m.v_extend(V0, op == Opcode::MOV8_S || op == Opcode::MOVU8_S ? 8 : op == Opcode::MOV16_S || op == Opcode::MOVU16_S ? 16 : 32,
                       op == Opcode::MOV8_S || op == Opcode::MOV16_S || op == Opcode::MOV32_S);
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        case Opcode::RETURNVAL_S:   // fp->var = fp[a]
            m.v_load(V0, FP, slot_number(single));
            m.v_store(V0, FP, slot_number(0));
            return emitted;
        case Opcode::RETURNOBJ_S:   // fp->obj = fp[a].obj
            m.p_load(PA, FP, slot_object(single));
            m.p_store_object(PA, FP, slot_object(0));
            return emitted;
        case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S:     // fp[a] = fp[b] op <second word>
            m.slot_operation_constant(op == Opcode::IADD_S ? V_ADD : op == Opcode::ISUB_S ? V_SUB : V_MUL,
                                      slot_number(triple1), slot_number(triple2), (int64_t) raw);
            return emitted;
        case Opcode::PUTOBJ_S: {    // (fp[a].obj).<reference field b> = fp[c].obj: movl, movn and popobj together
            slot_object_or_throw(triple1, PA);                              // PA = the owner
            m.p_store(PA, TASK, (int32_t) offsetof(fiber, ptrOwner));
            m.p_add(PTR, PA, (int32_t) (OBJECT_FIELDS_OFFSET + triple2 * 8));     // the field
            m.p_load(PA, FP, slot_object(triple3));                         // PA = the value
            m.p_store_object(PA, PTR, 0);
            // the write barrier, as POPOBJ (opcode/objects.cpp)
            int done = m.label();
            int remember = request_slow_path(slow_barrier, pc, done);
            m.p_jump_if_zero(PA, done);
            m.p_load_32(PB, PA, OBJECT_COLLECTOR_OFFSET);
            m.p_jump_if_bits(PB, OBJECT_GENERATION_BITS, true, done);       // the value is not young
            m.p_load(PA, TASK, (int32_t) offsetof(fiber, ptrOwner));
            m.p_load_32(PB, PA, OBJECT_COLLECTOR_OFFSET);
            m.p_jump_if_bits(PB, OBJECT_GENERATION_BITS, false, done);      // the owner is young
            m.p_jump_if_bits(PB, OBJECT_REMEMBERED_BIT, false, remember);   // not remembered yet (the same word)
            m.bind(done);
            return emitted;
        }
        case Opcode::MOVOBJ_S:      // fp[a].obj = fp[b].obj
            m.p_load(PA, FP, slot_object(triple2));
            m.p_store_object(PA, FP, slot_object(triple1));
            return emitted;

        // ================================================================ the third group: a constant operand
        case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S: {
            static const VOp operations[5] = { V_AND, V_OR, V_XOR, V_SHL, V_SAR };
            m.slot_operation_constant(operations[op - Opcode::IAND_S], slot_number(triple1), slot_number(triple2), (int64_t) raw);
            return emitted;
        }
        // ---- ATOMIC_S a, b, c; first, second: one step on the atomic number in the array of slot b (opcode.h).
        //      The runtime does the step (and raises for a cell that is none): the processor's own instructions
        //      for it are not written here yet.
        //          V0 = fp[first];  V1 = fp[second];  PA = fp[b].obj
        //          V0 = jit_rt_atomic(PA, c, V0, V1)
        //          if(a >= 0) fp[a] = V0
        case Opcode::ATOMIC_S: {
            const Int first = GET_Ba((uint32_t) raw), second = GET_Bb((uint32_t) raw);
            m.v_load(V0, FP, slot_number(first));
            m.v_load(V1, FP, slot_number(second));
            // (prepare_runtime_call first: it uses PA to write the instruction's address into the fiber)
            prepare_runtime_call();
            m.p_load(PA, FP, slot_object(triple2));
            call_checked(reinterpret_cast<void*>(jit_rt_atomic),
                         { Arg::pointer(PA), Arg::constant((int64_t) triple3), Arg::value(V0), Arg::value(V1) });
            m.result_to_value(V0);
            if(triple1 >= 0) m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        }
        case Opcode::IDIV_S: case Opcode::IMOD_S:      // fp[a] = fp[b] / <second word>, and the remainder
            m.v_load(V0, FP, slot_number(triple2));
            m.v_constant(V1, (int64_t) raw);
            if(op == Opcode::IDIV_S) quotient_into_v0((int64_t) raw); else remainder_into_v0((int64_t) raw);
            m.v_store(V0, FP, slot_number(triple1));
            return emitted;
        case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K:
        case Opcode::JEQ_K: case Opcode::JNE_K:
        case Opcode::DJLT_K: case Opcode::DJGT_K: case Opcode::DJLE_K: case Opcode::DJGE_K:
        case Opcode::DJEQ_K: case Opcode::DJNE_K: {    // if((fp[a] ? b) == c) goto <second word>
            static const Cond conditions[6] = { LT, GT, LE, GE, EQ, NE };
            if(!before_conditional_jump(raw)) return cannot_compile;
            if(op >= Opcode::DJLT_K)
                m.slot_decimal_jump_if_constant(slot_number(triple1), (double) triple2, conditions[op - Opcode::DJLT_K], triple3 != 0, labels[raw]);
            else
                m.slot_jump_if_constant(slot_number(triple1), (int64_t) triple2, conditions[op - Opcode::JLT_K], triple3 != 0, labels[raw]);
            return emitted;
        }
        // ---- fp[d] = the (fp[a] - low)-th of the `count` numbers behind the instruction, or `other`.
        //      The numbers are read where they are, in the bytecode: each is the upper 24 bits of a NOP.
        //          V0 = fp[a] - low;  V1 = other
        //          if(V0 < count) V1 = (the word at code + pc + 5 + V0) >> 8
        //          fp[d] = V1
        case Opcode::VTAB_S: {
            if(pc + 4 >= count) return cannot_compile;
            const Int from = (int32_t) code[pc + 1];
            const Int low = (int32_t) code[pc + 2];
            const Int entries = (Int) (uint32_t) code[pc + 3];
            const Int other = (int32_t) code[pc + 4];
            if(entries <= 0 || pc + 5 + entries > count) return cannot_compile;
            for(Int i = 0; i < entries; i++)
                if(GET_OP(code[pc + 5 + i]) != Opcode::NOP) return cannot_compile;

            int outside = m.label();
            m.v_load(V0, FP, slot_number(from));
            if(low != 0) {
                m.v_constant(V1, (int64_t) low);
                m.v_operation(V_SUB, V0, V0, V1);
            }
            m.v_constant(V1, (int64_t) other);
            m.p_constant(PB, (uintptr_t) entries);
            m.v_jump_if_not_below(V0, PB, outside);
            m.v_to_pointer(PA, V0);
            m.p_constant(PB, (uintptr_t) (code + pc + 5));
            m.item_load(V1, PB, PA, 4, true);
            m.v_constant(V0, 8);
            m.v_operation(V_SAR, V1, V1, V0);
            m.bind(outside);
            m.v_store(V1, FP, slot_number(single));
            return emitted;
        }
        // ---- fp[d] = the class number of the object in fp[<second word>], -1 when it has none
        //      read off the header (sharp_object::has_class says which objects have one):
        //          V0 = -1;  PA = fp[b].obj
        //          if(PA != null && it has a class) V0 = its header & OBJECT_CLASS_ID_MASK
        //          fp[d] = V0
        case Opcode::CLASSOF_S: {
            int done = m.label();
            m.v_constant(V0, -1);
            m.p_load(PA, FP, slot_object(raw));
            m.p_jump_if_zero(PA, done);
            m.p_load_32(PA, PA, OBJECT_CLASS_OFFSET);
            jump_unless_has_class(PA, PB, done);
            m.p_and(PA, OBJECT_CLASS_ID_MASK);
            m.v_from_pointer(V0, PA);
            m.bind(done);
            m.v_store(V0, FP, slot_number(single));
            return emitted;
        }
        // ---- STRHASH: regs[a] = the hash of the text of the object in slot b (what string.hash_code() gives).
        //      A string keeps the hash in its header once it is worked out (sharp_object::kept_hash; 0 is "not
        //      yet"): the header is read here, and the runtime is asked only the first time, for null, and for
        //      an object that is no string. The 32 bits are the signed number they were.
        //          PA = fp[b].obj
        //          if(PA != null && PA is a string && PA->hash != 0) regs[a] = (int32) PA->hash
        //          else regs[a] = jit_rt_text_hash(PA)
        case Opcode::STRHASH: {
            int slow = m.label(), done = m.label();
            m.p_load(PA, FP, slot_object(dual2));
            m.p_jump_if_zero(PA, slow);
            jump_unless_string(PA, PB, slow);
            m.p_load_32(PB, PA, object_layout::hash);
            m.p_jump_if_zero(PB, slow);
            m.v_from_pointer(V0, PB);
            m.v_extend(V0, 32, true);
            store_register(dual1, V0);
            m.jump(done);
            m.bind(slow);
            // (prepare_runtime_call first: it uses PA to write the instruction's address into the fiber)
            prepare_runtime_call();
            m.p_load(PA, FP, slot_object(dual2));
            call_checked(reinterpret_cast<void*>(jit_rt_text_hash), { Arg::pointer(PA) });
            m.result_to_value(V0);
            store_register(dual1, V0);
            m.bind(done);
            return emitted;
        }
        // ---- STREQ: regs[a] = 1 when the objects of slots b and c hold the same characters.
        //      In this order, each step ending the matter when it can (jit/x64/opcode/slot_forms.cpp, the same steps):
        //          the same object (or both null)                  -> 1
        //          a null against a text                           -> the runtime ("" equals null)
        //          different lengths                               -> 0
        //          no characters                                   -> 1
        //          up to 8 characters                              -> one 8-byte read of each (the data starts on a
        //                                                             multiple of 8 in a block that is a multiple of
        //                                                             8), the bytes past the end shifted out
        //          two strings with different hashes, both known   -> 0
        //          anything else                                   -> the runtime (memcmp)
        case Opcode::STREQ: {
            int same = m.label(), differ = m.label(), slow = m.label(), done = m.label();
            int longer = m.label(), store = m.label();
            m.p_load(PA, FP, slot_object(triple2));
            m.p_load(PB, FP, slot_object(triple3));
            m.p_jump_if(PA, PB, P_EQ, same);
            m.p_jump_if_zero(PA, slow);
            m.p_jump_if_zero(PB, slow);
            m.p_load_32(PC, PB, OBJECT_COUNT_OFFSET);
            m.v_from_pointer(V1, PC);
            m.p_load_32(PC, PA, OBJECT_COUNT_OFFSET);       // PC = the count of the first
            m.v_from_pointer(V0, PC);
            m.v_jump_if(V0, V1, NE, true, differ);
            m.p_jump_if_zero(PC, same);
            m.v_constant(V1, 8);
            m.v_jump_if(V0, V1, GT, true, longer);
            m.v_load(V0, PA, OBJECT_ELEMENTS_OFFSET);
            m.v_load(V1, PB, OBJECT_ELEMENTS_OFFSET);
            m.v_operation(V_XOR, V0, V0, V1);
            m.p_constant(PA, 0);                            // PC = (64 - 8 * count) mod 64: how far to shift the bytes past the end out
            m.p_add_scaled(PC, PA, PC, 3);
            m.p_subtract(PC, PA, PC);
            m.p_low_bits(PC, 6);
            m.v_from_pointer(V1, PC);
            m.v_operation(V_SHL, V0, V0, V1);
            m.v_jump_if_zero(V0, same);
            m.jump(differ);
            m.bind(longer);
            jump_unless_string(PA, PC, slow);
            jump_unless_string(PB, PC, slow);
            m.p_load_32(PC, PA, object_layout::hash);
            m.p_jump_if_zero(PC, slow);                     // (not worked out yet: look at the characters)
            m.v_from_pointer(V0, PC);
            m.p_load_32(PC, PB, object_layout::hash);
            m.p_jump_if_zero(PC, slow);
            m.v_from_pointer(V1, PC);
            m.v_jump_if(V0, V1, EQ, true, slow);
            m.bind(differ);
            m.v_constant(V0, 0);
            m.jump(store);
            m.bind(same);
            m.v_constant(V0, 1);
            m.bind(store);
            store_register(triple1, V0);
            m.jump(done);
            m.bind(slow);
            prepare_runtime_call();
            m.p_load(PA, FP, slot_object(triple2));
            m.p_load(PB, FP, slot_object(triple3));
            call_checked(reinterpret_cast<void*>(jit_rt_text_same), { Arg::pointer(PA), Arg::pointer(PB) });
            m.result_to_value(V0);
            store_register(triple1, V0);
            m.bind(done);
            return emitted;
        }
        // ---- a number looked up: on to the (fp[a] - low)-th of the `count` jumps that follow, or behind them.
        //      The jumps are instructions, and the function's jump table (sections/dispatch.cpp) already
        //      holds the address of every instruction: one indexed jump through it.
        //          V0 = fp[a] - low
        //          if(V0 >= count) goto behind             (unsigned: a number below `low` is "above" too)
        //          goto jumpTable[pc + 3 + V0]
        case Opcode::JTAB_S: {
            if(pc + 2 >= count) return cannot_compile;
            const Int entries = (Int) (uint32_t) code[pc + 2];
            const Int behind = pc + 3 + entries;
            if(entries <= 0 || behind >= count) return cannot_compile;
            for(Int i = 0; i < entries; i++)
                if(GET_OP(code[pc + 3 + i]) != Opcode::JMP) return cannot_compile;

            m.v_load(V0, FP, slot_number(single));
            if(raw != 0) {
                m.v_constant(V1, (int64_t) raw);
                m.v_operation(V_SUB, V0, V0, V1);
            }
            m.p_constant(PB, (uintptr_t) entries);
            m.v_jump_if_not_below(V0, PB, labels[behind]);
            m.v_to_pointer(PA, V0);
            m.p_add(PA, PA, (int32_t) (pc + 3));
            m.p_constant(PB, (uintptr_t) record);
            m.p_load(PB, PB, (int32_t) offsetof(jit_compiled_function, jumpTable));
            m.jump_through_table(PB, PA);
            return emitted;
        }
        default:
            return not_mine;
    }
}

} // namespace armjit
