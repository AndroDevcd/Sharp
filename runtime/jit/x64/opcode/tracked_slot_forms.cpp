//
// The slot forms of objects and arrays, written to use what the scratch registers already hold and to
// leave behind what they know (register tracking: register_tracking.cpp, tag [REG-TRACK]).
//
// They do exactly what the cases in slot_forms.cpp do - those stay as they are, for when tracking is
// off - but each one first asks `known`:
//
//      getf_s   k, o, kind      fields_of_slot(o): where the fields start in rcx, worked out only if not there yet
//      astore64_s a, i, v       element_ready(a, i): checked only if a[i] was not checked already
//
// and afterwards says what is left in rax, rcx and rdx.
//

#include "../x64_generator.h"

using namespace asmjit;

namespace x64jit {

/**
 * Make a[i] ready: rcx = the index, and the index checked to be inside the array (a null array goes to the null
 * exception, an index outside it to the bounds exception). The register that holds the array is given back - the
 * array's own home when it has one ([REF-HOMES]: its address stays in a register while the function runs), else rax -
 * and the element is at `[that + rcx * size + OBJECT_ELEMENTS_OFFSET]`: right behind the header, so nothing is worked out
 * first. Nothing is emitted when the last instruction left exactly that.
 */
x86::Gp X64Generator::element_ready(Int array, Int index, x86::Gp &indexRegister) {
    const int home = ref_home(array);
    const x86::Gp base = home >= 0 ? ref_home_register(home) : rax;
    const int indexHome = whole_home(index);
    indexRegister = rcx;
    const bool alreadyReady = known.checkedArray == array && known.indexInRcx == index
                              && (home >= 0 || (known.objectInRax == array && known.raxObjectNotNull));
    if(alreadyReady) {
        if(tracking == 2) {
            verify_index(index);
            verify_elements(array, base);
        }
        if(indexHome >= 0) indexRegister = whole_home_register(indexHome);      // (rcx holds it too: the home always does)
        return base;
    }

    // [PROVEN-ELEMENT] the compiler proved it: no null test, no length test. In check mode they are made, and a wrong
    // proof is a ud2 (a crash with a stack trace) instead of a wrong answer.
    if(is_proven_element()) {
        x86::Gp object = object_of_slot(array, false);
        if(home < 0 && object.id() == rdx.id()) a.mov(rax, rdx);
        if(indexHome >= 0) {
            // the index is in a register already: the element is addressed with it, and rcx is left alone
            indexRegister = whole_home_register(indexHome);
        } else if(known.indexInRcx != index) {
            a.emit(x86::Inst::kIdMov, rcx, slot_operand(index));
        }
        if(unchecked_mode() == 2) {
            a.test(base, base);
            a.jz(factWasWrong);
            a.mov(x86::edx, x86::dword_ptr(base, OBJECT_COUNT_OFFSET));
            a.cmp(indexRegister, rdx);
            a.jae(factWasWrong);
            known.objectInRdx = -1;             // (the test of the check mode reads the length through rdx)
        }
        if(home < 0) {
            known.objectInRax = array;
            known.raxObjectNotNull = true;
        }
        if(indexHome < 0) {
            known.fieldsInRcx = -1;
            known.indexInRcx = index;
            known.checkedArray = array;
        }
        return base;
    }

    x86::Gp object = object_of_slot(array, true);
    if(home < 0 && object.id() == rdx.id()) {   // the elements are reached through rax: the object goes there
        a.mov(rax, rdx);
        known.objectInRax = array;
        known.raxObjectNotNull = true;
    }

    if(known.indexInRcx == index) {
        if(tracking == 2) verify_index(index);
    } else {
        a.emit(x86::Inst::kIdMov, rcx, slot_operand(index));
    }

    a.mov(x86::edx, x86::dword_ptr(base, OBJECT_COUNT_OFFSET));
    a.cmp(rcx, rdx);                            // unsigned: a negative index is a huge one
    a.jae(request_slow_path(slow_bounds, pc));
    slowPaths.back().objectSlot = array;

    // (no lea: the elements are right behind the header, so every access says `base + rcx * size + OBJECT_ELEMENTS_OFFSET`)
    known.fieldsInRcx = -1;
    known.indexInRcx = index;
    known.objectInRdx = -1;                     // (the length went through rdx)
    known.checkedArray = array;
    return base;
}

/** getf_s  d, s, field:   fp[d] = fp[s].obj.field */
void X64Generator::tracked_field_read() {
    const Int to = triple1, object = triple2;
    x86::Gp fields = fields_of_slot(object);

    if(decimal_home(to) >= 0 && fieldKind == FK_CELL) {     // a decimal field, straight into the slot's decimal home
        x86::Xmm home = decimal_home_register(decimal_home(to));
        a.movsd(home, x86::qword_ptr(fields, (int32_t) fieldOffset));
        store_slot_decimal(to, home);
    } else {
        x86::Gp result = whole_result_register(to);
        load_field(result, fields, (int32_t) fieldOffset, fieldKind);
        store_slot(to, result);
        if(result.id() == rax.id()) {           // the object that was in rax is gone
            known.objectInRax = -1;
            known.raxObjectNotNull = false;
        }
    }
    slot_number_changed(to);
}

/** putf_s  s, field, v:   fp[s].obj.field = fp[v] */
void X64Generator::tracked_field_write() {
    const Int object = triple1, value = triple3;
    x86::Gp fields = fields_of_slot(object);

    const bool valueGoesThroughRdx = whole_home(value) < 0;
    x86::Gp number = slot_in_register(value, rdx);
    store_field(fields, (int32_t) fieldOffset, number, fieldKind);

    if(valueGoesThroughRdx) known.objectInRdx = -1;     // what rdx held is gone
}

/** getobj_s  d, s, field:   fp[d].obj = fp[s].obj.field   (a reference field) */
void X64Generator::tracked_reference_field_read() {
    const Int to = triple1, object = triple2, field = triple3;
    x86::Gp fields = fields_of_slot(object);

    a.mov(rdx, x86::qword_ptr(fields, (int32_t)(field * 8)));
    store_object(to, rdx);

    slot_object_changed(to);                    // (to may be the slot the object came from: o = o.next)
    known.objectInRdx = to;                     // rdx now holds the new object of `to` (maybe null)
}

/** aload*_s d, a, i  and  agetobj_s d, a, i:   fp[d] = fp[a].obj[fp[i]] */
void X64Generator::tracked_element_read() {
    const Int to = triple1, array = triple2, index = triple3;
    const bool references = op == Opcode::AGETOBJ_S;
    x86::Gp at = rcx;
    const x86::Gp base = element_ready(array, index, at);

    if(references) {
        a.mov(rax, x86::qword_ptr(base, at, 3, OBJECT_ELEMENTS_OFFSET));
        store_object(to, rax);
        slot_object_changed(to);                // (if `to` was the array, its elements in rdx are old now)
        known.objectInRax = to;                 // rax holds the new object of `to` (maybe null)
        known.raxObjectNotNull = false;
        return;
    }

    if(op == Opcode::ALOAD64_S && decimal_home(to) >= 0) {
        // an element of a decimal array, straight into the slot's decimal home
        x86::Xmm home = decimal_home_register(decimal_home(to));
        a.movsd(home, x86::qword_ptr(base, at, 3, OBJECT_ELEMENTS_OFFSET));
        store_slot_decimal(to, home);
    } else {
        x86::Gp result = whole_result_register(to);
        switch(op) {
            case Opcode::ALOAD8_S:   a.movsx(result, x86::byte_ptr(base, at, 0, OBJECT_ELEMENTS_OFFSET)); break;
            case Opcode::ALOADU8_S:  a.movzx(result.r32(), x86::byte_ptr(base, at, 0, OBJECT_ELEMENTS_OFFSET)); break;
            case Opcode::ALOAD16_S:  a.movsx(result, x86::word_ptr(base, at, 1, OBJECT_ELEMENTS_OFFSET)); break;
            case Opcode::ALOADU16_S: a.movzx(result.r32(), x86::word_ptr(base, at, 1, OBJECT_ELEMENTS_OFFSET)); break;
            case Opcode::ALOAD32_S:  a.movsxd(result, x86::dword_ptr(base, at, 2, OBJECT_ELEMENTS_OFFSET)); break;
            case Opcode::ALOADU32_S: a.mov(result.r32(), x86::dword_ptr(base, at, 2, OBJECT_ELEMENTS_OFFSET)); break;
            default:                 a.mov(result, x86::qword_ptr(base, at, 3, OBJECT_ELEMENTS_OFFSET)); break;
        }
        store_slot(to, result);
        if(result.id() == rax.id()) {
            known.objectInRax = -1;
            known.raxObjectNotNull = false;
        }
    }
    slot_number_changed(to);                    // (if `to` was the index slot, the index in rcx is old now)
}

/** astore*_s a, i, v:   fp[a].obj[fp[i]] = fp[v] */
void X64Generator::tracked_element_write() {
    const Int array = triple1, index = triple2, value = triple3;
    x86::Gp at = rcx;
    const x86::Gp base = element_ready(array, index, at);

    if(op == Opcode::ASTORE64_S && decimal_home(value) >= 0) {
        // a decimal that is at home in a register: from there, straight into the array
        a.movsd(x86::qword_ptr(base, at, 3, OBJECT_ELEMENTS_OFFSET), decimal_home_register(decimal_home(value)));
        return;
    }

    x86::Gp number = slot_in_register(value, rdx);     // its home, or rdx (rax is the array)
    switch(op) {
        case Opcode::ASTORE8_S:  a.mov(x86::byte_ptr(base, at, 0, OBJECT_ELEMENTS_OFFSET), number.r8()); break;
        case Opcode::ASTORE16_S: a.mov(x86::word_ptr(base, at, 1, OBJECT_ELEMENTS_OFFSET), number.r16()); break;
        case Opcode::ASTORE32_S: a.mov(x86::dword_ptr(base, at, 2, OBJECT_ELEMENTS_OFFSET), number.r32()); break;
        default:                 a.mov(x86::qword_ptr(base, at, 3, OBJECT_ELEMENTS_OFFSET), number); break;
    }
    if(number.id() == rdx.id()) known.objectInRdx = -1;     // what rdx held is gone
}

/** movobj_s d, s  (fp[d].obj = fp[s].obj)  and  returnobj_s s  (the same into slot 0) */
void X64Generator::tracked_object_copy(Int to, Int from) {
    if(known.objectInRdx == from) {
        if(tracking == 2) verify_object(rdx, from);
        store_object(to, rdx);
        slot_object_changed(to);
        known.objectInRdx = to;
        return;
    }
    if(known.objectInRax == from) {
        if(tracking == 2) verify_object(rax, from);
    } else {
        a.mov(rax, local_object(from));
        known.objectInRax = from;
        known.raxObjectNotNull = false;
    }
    store_object(to, rax);
    const bool notNull = known.raxObjectNotNull;
    slot_object_changed(to);
    known.objectInRax = to;                     // rax holds the object of both slots now
    known.raxObjectNotNull = notNull;
}

} // namespace x64jit
