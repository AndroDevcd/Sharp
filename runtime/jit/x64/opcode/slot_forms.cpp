//
// THE SLOT FORMS (runtime/opcode/opcode.h, 0xa4 .. 0xf0): one instruction that reads its operands
// from frame slots and writes its result into one.
//
//      add_s d, a, b               mov rax, [fp + a*16]            ; or the slot's home, see below
//                                  add rax, [fp + b*16]
//                                  mov [fp + d*16], rax
//
//      djlt_s a, b, 1 -> L         movsd xmm0, [fp + b*16]
//                                  ucomisd xmm0, [fp + a*16]
//                                  ja L                            ; (a < b) is (b > a)
//
//      aload64_s d, arr, i         mov rax, [fp + arr*16 + 8]  /  null?
//                                  mov rcx, [fp + i*16]
//                                  cmp rcx, size  /  outside?
//                                  mov rdx, [rax + data];  mov rax, [rdx + rcx*8];  mov [fp + d*16], rax
//
// None of them touches a VM register, so the two modes of x64_generator.h do not come into it:
// they are written in register mode like every instruction and leave the VM registers' homes alone.
//
// THE SLOTS A FUNCTION USES MOST HAVE HOMES of their own (x64_generator.cpp, "LOCAL NUMBERS IN CPU
// REGISTERS"): with `i` in r8 and `total` in xmm2,
//
//      dadd_s total, total, x      addsd xmm2, [fp + x*16]
//                                  ; (memory is written when the homes are written back)
//
// Every operand is taken through slot_in_register / slot_operand / store_slot and their decimal
// twins, which know about the homes.
//
#include "../x64_generator.h"

using namespace asmjit;

namespace x64jit {

/** jump to `to` when (fp[a] <how> fp[b]) is `when`. how: 0 lt, 1 gt, 2 le, 3 ge, 4 eq, 5 ne */
void X64Generator::slot_jump_integers(int how, Int left, Int right, bool when, const Label &to) {
    x86::Gp value = slot_in_register(left, rax);
    a.emit(x86::Inst::kIdCmp, value, slot_operand(right));
    jump_after_integer_compare(how, when, to);
}

/** ... when (fp[slot] <how> constant) is `when` */
void X64Generator::slot_jump_integer_constant(int how, Int slot, Int constant, bool when, const Label &to) {
    a.emit(x86::Inst::kIdCmp, slot_operand(slot), Imm(constant));
    jump_after_integer_compare(how, when, to);
}

void X64Generator::jump_after_integer_compare(int how, bool when, const Label &to) {
    // the condition to jump on: `how` itself, or its opposite
    static const int opposite[6] = { 3, 2, 1, 0, 5, 4 };
    switch(when ? how : opposite[how]) {
        case 0: a.jl(to); break;
        case 1: a.jg(to); break;
        case 2: a.jle(to); break;
        case 3: a.jge(to); break;
        case 4: a.je(to); break;
        default: a.jne(to); break;
    }
}

/**
 * The same for decimals. A comparison with "not a number" is false, except != which is true:
 * so "not less" is NOT "greater or equal", and each case is written out. ucomisd sets
 * CF = ZF = PF = 1 for "not a number"; ja / jae are false then, jb / jbe true.
 */
void X64Generator::slot_jump_decimals(int how, Int left, Int right, bool when, const Label &to) {
    // a < b is asked as b > a, and a <= b as b >= a: `ja` and `jae` are the tests that are false for NaN
    bool swapped = how == 0 || how == 2;
    x86::Xmm value = slot_in_decimal_register(swapped ? right : left, xmm0);
    a.emit(x86::Inst::kIdUcomisd, value, slot_decimal_operand(swapped ? left : right));
    jump_after_decimal_compare(how, when, to);
}

/** ... when (fp[slot] <how> constant) is `when`, the constant a small whole number */
void X64Generator::slot_jump_decimal_constant(int how, Int slot, Int constant, bool when, const Label &to) {
    load_decimal_constant((double)constant);            // xmm1
    if(how == 0 || how == 2) a.emit(x86::Inst::kIdUcomisd, xmm1, slot_decimal_operand(slot));     // swapped, as above
    else a.ucomisd(slot_in_decimal_register(slot, xmm0), xmm1);
    jump_after_decimal_compare(how, when, to);
}

/** the jump after `ucomisd` whose operands were swapped for < and <= (slot_jump_decimals says why) */
void X64Generator::jump_after_decimal_compare(int how, bool when, const Label &to) {
    switch(how) {
        case 0: case 1:         // strictly greater (after the swap)
            if(when) a.ja(to); else a.jbe(to);
            break;
        case 2: case 3:         // greater or equal
            if(when) a.jae(to); else a.jb(to);
            break;
        case 4: {               // equal: ZF and not PF
            if(when) { Label no = a.newLabel(); a.jp(no); a.je(to); a.bind(no); }
            else { a.jp(to); a.jne(to); }
            break;
        }
        default: {              // not equal: not ZF, or PF
            if(when) { a.jp(to); a.jne(to); }
            else { Label no = a.newLabel(); a.jp(no); a.je(to); a.bind(no); }
            break;
        }
    }
}

/**
 * rax = the object in the slot, or the null exception. The interpreter puts the object pointer on
 * the slot first (as `movl` does); here that is done only on the way to an exception - the one
 * place that reads it (sections/slow_paths.cpp) - and not on every access.
 */
void X64Generator::slot_object_or_throw(Int slot) {
    a.mov(rax, local_object(slot));
    a.test(rax, rax);
    a.jz(request_slow_path(slow_null, pc));
    slowPaths.back().objectSlot = slot;
}

/** ... and rcx = the index in slot `index`, inside the array or the bounds exception */
void X64Generator::slot_element_or_throw(Int array, Int index) {
    if(is_proven_element()) {                   // [PROVEN-ELEMENT] (opcode.h): nothing to test, or in check mode a ud2
        a.mov(rax, local_object(array));
        a.emit(x86::Inst::kIdMov, rcx, slot_operand(index));
        if(unchecked_mode() == 2) {
            a.test(rax, rax);
            a.jz(factWasWrong);
            a.mov(x86::edx, x86::dword_ptr(rax, OBJECT_COUNT_OFFSET));
            a.cmp(rcx, rdx);
            a.jae(factWasWrong);
        }
        return;
    }
    slot_object_or_throw(array);
    a.emit(x86::Inst::kIdMov, rcx, slot_operand(index));
    a.mov(x86::edx, x86::dword_ptr(rax, OBJECT_COUNT_OFFSET));
    a.cmp(rcx, rdx);                    // unsigned: a negative index is a huge one
    a.jae(request_slow_path(slow_bounds, pc));
    slowPaths.back().objectSlot = array;
}

emit_result X64Generator::emit_slot_forms() {
    switch(op) {
        // ---- whole numbers: fp[a] = fp[b] op fp[c]
        case Opcode::ADD_S: case Opcode::SUB_S: case Opcode::MUL_S:
        case Opcode::AND_S: case Opcode::OR_S: case Opcode::XOR_S: {
            InstId inst = op == Opcode::ADD_S ? x86::Inst::kIdAdd : op == Opcode::SUB_S ? x86::Inst::kIdSub
                        : op == Opcode::MUL_S ? x86::Inst::kIdImul : op == Opcode::AND_S ? x86::Inst::kIdAnd
                        : op == Opcode::OR_S ? x86::Inst::kIdOr : x86::Inst::kIdXor;
            // in the result's home when it has one; `i = i + n` with i at home has its left side there already
            x86::Gp result = whole_result_register(triple1, triple3);
            bool inPlace = result.id() != rax.id() && triple1 == triple2;
            if(!inPlace) a.emit(x86::Inst::kIdMov, result, slot_operand(triple2));
            a.emit(inst, result, slot_operand(triple3));
            store_slot(triple1, result);
            return emitted;
        }
        case Opcode::SHL_S: case Opcode::SHR_S: {   // (the count modulo 64, as the register forms)
            a.emit(x86::Inst::kIdMov, rcx, slot_operand(triple3));
            x86::Gp result = whole_result_register(triple1);
            bool inPlace = result.id() != rax.id() && triple1 == triple2;
            if(!inPlace) a.emit(x86::Inst::kIdMov, result, slot_operand(triple2));
            if(op == Opcode::SHL_S) a.shl(result, x86::cl); else a.sar(result, x86::cl);
            store_slot(triple1, result);
            return emitted;
        }

        // ---- decimals
        case Opcode::DADD_S: case Opcode::DSUB_S: case Opcode::DMUL_S: case Opcode::DDIV_S: {
            InstId inst = op == Opcode::DADD_S ? x86::Inst::kIdAddsd : op == Opcode::DSUB_S ? x86::Inst::kIdSubsd
                        : op == Opcode::DMUL_S ? x86::Inst::kIdMulsd : x86::Inst::kIdDivsd;
            // `s = t + s` and `s = t * s`: the answer is the same the other way round, and then it is worked out in
            // s's own home - no copy through xmm0 and back
            Int left = triple2, right = triple3;
            if((op == Opcode::DADD_S || op == Opcode::DMUL_S) && triple1 == triple3 && decimal_home(triple1) >= 0) {
                left = triple3;
                right = triple2;
            }
            x86::Xmm result = decimal_result_register(triple1, right);
            bool inPlace = result.id() != xmm0.id() && triple1 == left;
            if(!inPlace) {
                x86::Xmm from = slot_in_decimal_register(left, result);
                static const bool threeRegisters = CpuInfo::host().hasFeature(CpuFeatures::X86::kAVX);
                if(from.id() != result.id() && threeRegisters) {
                    // the three-register form: result = left op right, no copy of left first
                    InstId vex = op == Opcode::DADD_S ? x86::Inst::kIdVaddsd : op == Opcode::DSUB_S ? x86::Inst::kIdVsubsd
                               : op == Opcode::DMUL_S ? x86::Inst::kIdVmulsd : x86::Inst::kIdVdivsd;
                    a.emit(vex, result, from, slot_decimal_operand(right));
                    store_slot_decimal(triple1, result);
                    return emitted;
                }
                if(from.id() != result.id()) a.movaps(result, from);
            }
            a.emit(inst, result, slot_decimal_operand(right));
            store_slot_decimal(triple1, result);
            return emitted;
        }
        case Opcode::DMATH_S: {     // fp[a] = math function c of fp[b]
            x86::Xmm result = decimal_result_register(triple1);
            static const bool rounds = CpuInfo::host().hasFeature(CpuFeatures::X86::kSSE4_1);
            if(triple3 == 0xe) {                                        // sqrt: the processor's own
                a.sqrtsd(result, slot_in_decimal_register(triple2, xmm0));
            } else if((triple3 == 0x10 || triple3 == 0xf) && rounds) {  // floor, ceil: roundsd down (9) or up (10)
                a.roundsd(result, slot_in_decimal_register(triple2, xmm0), triple3 == 0x10 ? 9 : 10);
            } else if(triple3 == 0x11) {                                // abs: the sign bit cleared
                a.mov(rax, 0x7fffffffffffffffull);
                a.movq(xmm1, rax);
                x86::Xmm from = slot_in_decimal_register(triple2, xmm0);
                if(result.id() != from.id()) a.movaps(result, from);
                a.andpd(result, xmm1);
            } else {                                                    // the C library's function
                x86::Xmm from = slot_in_decimal_register(triple2, xmm0);
                if(from.id() != xmm0.id()) a.movaps(xmm0, from);
                a.xorps(xmm1, xmm1);
                enter_memory_mode();   // [HOMES-OWN]
                a.mov(rax, bits_of((double)triple3));
                a.movq(x86::xmm2, rax);
                call_runtime(reinterpret_cast<void*>(jit_rt_math));
                load_vm_registers();
                result = xmm0;
            }
            store_slot_decimal(triple1, result);
            return emitted;
        }
        case Opcode::I2D_S: {
            x86::Xmm result = decimal_result_register(triple1);
            a.xorps(result, result);                // (cvtsi2sd keeps the upper half: do not wait for it)
            a.emit(x86::Inst::kIdCvtsi2sd, result, slot_operand(triple2));
            store_slot_decimal(triple1, result);
            return emitted;
        }
        case Opcode::D2I_S: {
            // as D2I (opcode/decimal_math.cpp): the runtime answers for what the CPU cannot convert
            Label done = a.newLabel();
            x86::Xmm value = slot_in_decimal_register(triple2, xmm0);
            if(value.id() != xmm0.id()) a.movaps(xmm0, value);
            a.cvttsd2si(rax, xmm0);
            a.cmp(rax, 1);                          // only 0x8000000000000000 - 1 overflows: the CPU's "cannot convert"
            a.jno(done);
            enter_memory_mode();   // [HOMES-OWN]
            call_runtime(reinterpret_cast<void*>(jit_rt_decimal_to_integer));
            load_vm_registers();
            a.bind(done);
            store_slot(triple1, rax);
            return emitted;
        }

        // ---- compare and jump: if((fp[a] ? fp[b]) == c) goto <second word>
        case Opcode::JLT_S: case Opcode::JGT_S: case Opcode::JLE_S: case Opcode::JGE_S:
        case Opcode::JEQ_S: case Opcode::JNE_S:
        case Opcode::DJLT_S: case Opcode::DJGT_S: case Opcode::DJLE_S: case Opcode::DJGE_S:
        case Opcode::DJEQ_S: case Opcode::DJNE_S: {
            if(!before_conditional_jump(raw)) return cannot_compile;
            bool sense = triple3 != 0;
            if(op >= Opcode::DJLT_S) slot_jump_decimals(op - Opcode::DJLT_S, triple1, triple2, sense, labels[raw]);
            else slot_jump_integers(op - Opcode::JLT_S, triple1, triple2, sense, labels[raw]);
            return emitted;
        }

        // ---- elements of a number array
        case Opcode::ALOAD8_S: case Opcode::ALOADU8_S: case Opcode::ALOAD16_S: case Opcode::ALOADU16_S:
        case Opcode::ALOAD32_S: case Opcode::ALOADU32_S: case Opcode::ALOAD64_S:
        {
            if(tracking != 0) { tracked_element_read(); return emitted; }      // [REG-TRACK] tracked_slot_forms.cpp
            slot_element_or_throw(triple2, triple3);
            a.lea(rdx, x86::qword_ptr(rax, OBJECT_ELEMENTS_OFFSET));    // the elements: right behind the header
            if(op == Opcode::ALOAD64_S && decimal_home(triple1) >= 0) {
                // an element of a decimal array, straight into the slot's decimal home
                x86::Xmm home = decimal_home_register(decimal_home(triple1));
                a.movsd(home, x86::qword_ptr(rdx, rcx, 3));
                store_slot_decimal(triple1, home);
                return emitted;
            }
            x86::Gp result = whole_result_register(triple1);
            switch(op) {
                case Opcode::ALOAD8_S:   a.movsx(result, x86::byte_ptr(rdx, rcx)); break;
                case Opcode::ALOADU8_S:  a.movzx(result.r32(), x86::byte_ptr(rdx, rcx)); break;
                case Opcode::ALOAD16_S:  a.movsx(result, x86::word_ptr(rdx, rcx, 1)); break;
                case Opcode::ALOADU16_S: a.movzx(result.r32(), x86::word_ptr(rdx, rcx, 1)); break;
                case Opcode::ALOAD32_S:  a.movsxd(result, x86::dword_ptr(rdx, rcx, 2)); break;
                case Opcode::ALOADU32_S: a.mov(result.r32(), x86::dword_ptr(rdx, rcx, 2)); break;
                default:                 a.mov(result, x86::qword_ptr(rdx, rcx, 3)); break;
            }
            store_slot(triple1, result);
            return emitted;
        }
        case Opcode::ASTORE8_S: case Opcode::ASTORE16_S: case Opcode::ASTORE32_S: case Opcode::ASTORE64_S:
            if(tracking != 0) { tracked_element_write(); return emitted; }     // [REG-TRACK]
            slot_element_or_throw(triple1, triple2);
            a.lea(rdx, x86::qword_ptr(rax, OBJECT_ELEMENTS_OFFSET));    // the elements: right behind the header
            if(op == Opcode::ASTORE64_S && decimal_home(triple3) >= 0) {
                // a decimal that is at home in a register: from there, straight into the array
                a.movsd(x86::qword_ptr(rdx, rcx, 3), decimal_home_register(decimal_home(triple3)));
                return emitted;
            }
            {
                x86::Gp value = slot_in_register(triple3, rax);     // its home, or rax
                switch(op) {
                    case Opcode::ASTORE8_S:  a.mov(x86::byte_ptr(rdx, rcx), value.r8()); break;
                    case Opcode::ASTORE16_S: a.mov(x86::word_ptr(rdx, rcx, 1), value.r16()); break;
                    case Opcode::ASTORE32_S: a.mov(x86::dword_ptr(rdx, rcx, 2), value.r32()); break;
                    default:                 a.mov(x86::qword_ptr(rdx, rcx, 3), value); break;
                }
            }
            return emitted;

        // ---- number fields
        case Opcode::GETF_S:    // fp[a] = (fp[b].obj).<field c>
            if(tracking != 0) { tracked_field_read(); return emitted; }        // [REG-TRACK]
            slot_object_or_throw(triple2);
            if(decimal_home(triple1) >= 0 && fieldKind == FK_CELL) {    // a decimal field, straight into the slot's decimal home
                x86::Xmm home = decimal_home_register(decimal_home(triple1));
                a.movsd(home, x86::qword_ptr(rax, (int32_t)(OBJECT_FIELDS_OFFSET + fieldOffset)));
                store_slot_decimal(triple1, home);
                return emitted;
            }
            {
                x86::Gp result = whole_result_register(triple1);
                load_field(result, rax, (int32_t)(OBJECT_FIELDS_OFFSET + fieldOffset), fieldKind);
                store_slot(triple1, result);
            }
            return emitted;
        case Opcode::PUTF_S:    // (fp[a].obj).<field b> = fp[c]
            if(tracking != 0) { tracked_field_write(); return emitted; }       // [REG-TRACK]
            slot_object_or_throw(triple1);
            store_field(rax, (int32_t)(OBJECT_FIELDS_OFFSET + fieldOffset), slot_in_register(triple3, rdx), fieldKind);   // [HOMES-OWN] from the home: memory may be behind
            return emitted;
        case Opcode::SIZEOF_S: {    // fp[a] = the length of fp[b].obj, 0 for null
            Label done = a.newLabel();
            a.mov(rcx, local_object(triple2));
            a.xor_(x86::eax, x86::eax);
            a.test(rcx, rcx);
            a.jz(done);
            // c = 1: the compiler knows it is an array (by its type), so the length is the header's - one load, and
            // rdx is left alone (register_tracking.cpp keeps what it knows there). Otherwise it may be an object,
            // whose field count is its class's.
            if(triple3 == 1) { a.mov(x86::eax, x86::dword_ptr(rcx, OBJECT_COUNT_OFFSET)); }
            else { sizeof_into_eax(rcx); }  // elements, characters or fields
            a.bind(done);
            store_slot(triple1, rax);
            return emitted;
        }

        // ---- references out of an array and out of an object, into a slot (a stack slot is a root
        // of the collector: storing into it needs no write barrier, as PUSHL and POPL do not)
        case Opcode::AGETOBJ_S:
            if(tracking != 0) { tracked_element_read(); return emitted; }      // [REG-TRACK]
            slot_element_or_throw(triple2, triple3);
            a.mov(rax, x86::qword_ptr(rax, rcx, 3, OBJECT_ELEMENTS_OFFSET));
            store_object(triple1, rax);
            return emitted;
        case Opcode::GETOBJ_S:
            if(tracking != 0) { tracked_reference_field_read(); return emitted; }   // [REG-TRACK]
            slot_object_or_throw(triple2);
            a.mov(rdx, x86::qword_ptr(rax, (int32_t)(OBJECT_FIELDS_OFFSET + triple3 * 8)));
            store_object(triple1, rdx);
            return emitted;

        // ================================================================ the second group
        // ---- jump on a slot: if(fp[a] != 0) / if(fp[a] == 0) goto <second word>
        case Opcode::JNZ_S: case Opcode::JZ_S: {
            if(!before_conditional_jump(raw)) return cannot_compile;
            if(whole_home(single) >= 0 || decimal_home(single) >= 0) {
                x86::Gp value = slot_in_register(single, rax);   // [HOMES-OWN] (a decimal home too: memory may be behind)
                a.test(value, value);
            }
            else a.cmp(local_number(single), 0);
            if(op == Opcode::JNZ_S) a.jne(labels[raw]); else a.je(labels[raw]);
            return emitted;
        }
        case Opcode::JNULL_S: {     // if((fp[a].obj is null) == c) goto <second word>
            if(!before_conditional_jump(raw)) return cannot_compile;
            a.cmp(local_object(triple1), 0);
            if(triple3 != 0) a.je(labels[raw]); else a.jne(labels[raw]);
            return emitted;
        }
        case Opcode::ISNULL_S:      // fp[a] = fp[b].obj is null
            a.xor_(x86::eax, x86::eax);
            a.cmp(local_object(triple2), 0);
            a.sete(x86::al);
            store_slot(triple1, rax);
            return emitted;
        case Opcode::NOT_S:         // fp[a] = !fp[b]
            a.xor_(x86::eax, x86::eax);
            a.emit(x86::Inst::kIdCmp, slot_operand(triple2), Imm(0));
            a.sete(x86::al);
            store_slot(triple1, rax);
            return emitted;

        // ---- [HOMES-OWN] fp[a] = fp[b] cut to a narrower whole number: from the slot's home when it has one,
        // else from memory (the low bytes come first on this processor)
        case Opcode::MOV8_S: case Opcode::MOV16_S: case Opcode::MOV32_S:
        case Opcode::MOVU8_S: case Opcode::MOVU16_S: case Opcode::MOVU32_S: {
            if(whole_home(triple2) >= 0 || decimal_home(triple2) >= 0) {
                x86::Gp from = slot_in_register(triple2, rax);
                switch(op) {
                    case Opcode::MOV8_S:   a.movsx(rax, from.r8()); break;
                    case Opcode::MOV16_S:  a.movsx(rax, from.r16()); break;
                    case Opcode::MOV32_S:  a.movsxd(rax, from.r32()); break;
                    case Opcode::MOVU8_S:  a.movzx(x86::eax, from.r8()); break;
                    case Opcode::MOVU16_S: a.movzx(x86::eax, from.r16()); break;
                    default:               a.mov(x86::eax, from.r32()); break;
                }
            } else {
                const int32_t at = (int32_t)(triple2 * 16);
                switch(op) {
                    case Opcode::MOV8_S:   a.movsx(rax, x86::byte_ptr(FP, at)); break;
                    case Opcode::MOV16_S:  a.movsx(rax, x86::word_ptr(FP, at)); break;
                    case Opcode::MOV32_S:  a.movsxd(rax, x86::dword_ptr(FP, at)); break;
                    case Opcode::MOVU8_S:  a.movzx(x86::eax, x86::byte_ptr(FP, at)); break;
                    case Opcode::MOVU16_S: a.movzx(x86::eax, x86::word_ptr(FP, at)); break;
                    default:               a.mov(x86::eax, x86::dword_ptr(FP, at)); break;
                }
            }
            store_slot(triple1, rax);
            return emitted;
        }

        // ---- what a function hands back: into fp[0], where its caller finds it
        case Opcode::RETURNVAL_S:
            store_slot(0, slot_in_register(single, rax));
            return emitted;
        case Opcode::RETURNOBJ_S:
            if(tracking != 0) { tracked_object_copy(0, single); return emitted; }        // [REG-TRACK]
            a.mov(rax, local_object(single));
            store_object(0, rax);
            return emitted;

        // ---- fp[a] = fp[b] op <second word>
        case Opcode::IADD_S: case Opcode::ISUB_S: case Opcode::IMUL_S: {
            int home = whole_home(triple1);
            if(home >= 0 && triple1 == triple2) {
                x86::Gp at = whole_home_register(home);
                if(op == Opcode::IADD_S) a.add(at, Imm(raw)); else if(op == Opcode::ISUB_S) a.sub(at, Imm(raw));
                else a.imul(at, at, Imm(raw));
                write_through(triple1, at);   // [HOMES-OWN]
                return emitted;
            }
            if(op == Opcode::IMUL_S) a.emit(x86::Inst::kIdImul, rax, slot_operand(triple2), Imm(raw));
            else {
                a.emit(x86::Inst::kIdMov, rax, slot_operand(triple2));
                if(op == Opcode::IADD_S) a.add(rax, Imm(raw)); else a.sub(rax, Imm(raw));
            }
            store_slot(triple1, rax);
            return emitted;
        }

        // ---- (fp[a].obj).<reference field b> = fp[c].obj: what movl, movn and popobj do together.
        // ptr and the fiber's ptrOwner are left as they leave them: the write barrier's slow path
        // (sections/slow_paths.cpp) reads both.
        case Opcode::PUTOBJ_S: {
            slot_object_or_throw(triple1);                                  // rax = the owner
            a.mov(fiber_field(offsetof(fiber, ptrOwner)), rax);
            a.lea(PTR, x86::qword_ptr(rax, (int32_t)(OBJECT_FIELDS_OFFSET + triple2 * 8)));     // the field
            a.mov(rdx, local_object(triple3));
            a.mov(x86::qword_ptr(PTR), rdx);
            // write_barrier(owner, value): only a YOUNG value stored into an OLD object that is not
            // remembered yet goes to the runtime (as POPOBJ, opcode/objects.cpp)
            Label done = a.newLabel();
            Label remember = request_slow_path(slow_barrier, pc, done);
            a.test(rdx, rdx);
            a.jz(done);
            a.test(x86::dword_ptr(rdx, OBJECT_COLLECTOR_OFFSET), OBJECT_GENERATION_BITS);
            a.jnz(done);                                // the value is not young
            a.test(x86::dword_ptr(rax, OBJECT_COLLECTOR_OFFSET), OBJECT_GENERATION_BITS);
            a.jz(done);                                 // the owner is young
            a.test(x86::dword_ptr(rax, OBJECT_COLLECTOR_OFFSET), OBJECT_REMEMBERED_BIT);
            a.jz(remember);                             // not remembered yet
            a.bind(done);
            return emitted;
        }
        case Opcode::MOVOBJ_S:      // fp[a].obj = fp[b].obj
            if(tracking != 0) { tracked_object_copy(triple1, triple2); return emitted; }   // [REG-TRACK]
            a.mov(rax, local_object(triple2));
            store_object(triple1, rax);
            return emitted;

        // ================================================================ the third group: a constant operand
        // ---- fp[a] = fp[b] op <second word>
        case Opcode::IAND_S: case Opcode::IOR_S: case Opcode::IXOR_S: case Opcode::ISHL_S: case Opcode::ISHR_S: {
            InstId inst = op == Opcode::IAND_S ? x86::Inst::kIdAnd : op == Opcode::IOR_S ? x86::Inst::kIdOr
                        : op == Opcode::IXOR_S ? x86::Inst::kIdXor : op == Opcode::ISHL_S ? x86::Inst::kIdShl : x86::Inst::kIdSar;
            Imm constant = op == Opcode::ISHL_S || op == Opcode::ISHR_S ? Imm(raw & 63) : Imm(raw);
            int home = whole_home(triple1);
            if(home >= 0 && triple1 == triple2) {
                a.emit(inst, whole_home_register(home), constant);
                write_through(triple1, whole_home_register(home));   // [HOMES-OWN]
                return emitted;
            }
            a.emit(x86::Inst::kIdMov, rax, slot_operand(triple2));
            a.emit(inst, rax, constant);
            store_slot(triple1, rax);
            return emitted;
        }
        // ---- ATOMIC_S a, b, c; first, second: one step on the atomic number in the array of slot b (opcode.h).
        //      Each step is the processor's own instruction; the runtime is asked - and raises - for null, for
        //      an array without an item and for a step that is none.
        //          load                mov  rax, [item]
        //          store, exchange     xchg [item], rax                 (an xchg with memory locks by itself)
        //          compare_and_set     lock cmpxchg [item], second      (rax: the expected value; "equal": it was)
        //          add                 lock xadd [item], rax            (rax: the value before)
        case Opcode::ATOMIC_S: {
            const Int first = GET_Ba((uint32_t)raw), second = GET_Bb((uint32_t)raw);
            Label slow = a.newLabel(), done = a.newLabel();
            a.mov(rdx, local_object(triple2));
            a.test(rdx, rdx);
            a.jz(slow);
            a.cmp(x86::dword_ptr(rdx, OBJECT_COUNT_OFFSET), 0);
            a.je(slow);
            const x86::Mem item = x86::qword_ptr(rdx, OBJECT_ELEMENTS_OFFSET);
            switch(triple3) {
                case step_load:
                    a.mov(rax, item);
                    break;
                case step_store: case step_exchange:
                    a.emit(x86::Inst::kIdMov, rax, slot_operand(first));
                    a.xchg(item, rax);
                    if(triple3 == step_store) a.xor_(x86::eax, x86::eax);
                    break;
                case step_compare_and_set: {
                    a.emit(x86::Inst::kIdMov, rax, slot_operand(first));
                    x86::Gp wanted = slot_in_register(second, rcx);
                    a.lock().cmpxchg(item, wanted);
                    a.sete(x86::al);
                    a.movzx(x86::eax, x86::al);
                    break;
                }
                case step_add:
                    a.emit(x86::Inst::kIdMov, rax, slot_operand(first));
                    a.mov(rcx, rax);
                    a.lock().xadd(item, rax);
                    a.add(rax, rcx);
                    break;
                default:
                    a.jmp(slow);
                    break;
            }
            if(triple1 >= 0) store_slot(triple1, rax);
            a.jmp(done);
            a.bind(slow);
            prepare_runtime_call();
            a.mov(rdi, local_object(triple2));
            a.mov(rsi, (int64_t)triple3);
            a.mov(rdx, local_number(first));
            a.mov(rcx, local_number(second));
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_atomic));
            load_vm_registers();
            if(triple1 >= 0) store_slot(triple1, rax);
            a.bind(done);
            return emitted;
        }
        // ---- fp[a] = fp[b] / <second word>, and the remainder: no division for a number that is known
        //      (x64_generator.cpp, constant_remainder). 0 raises and -1 is special: those are the runtime's.
        case Opcode::IDIV_S: case Opcode::IMOD_S: {
            const bool quotient = op == Opcode::IDIV_S;
            const int64_t divisor = (int64_t)raw;
            if(divisor != 0 && divisor != -1) {
                a.emit(x86::Inst::kIdMov, rax, slot_operand(triple2));
                if(quotient ? constant_quotient(divisor) : constant_remainder(divisor)) {
                    store_slot(triple1, quotient ? rax : rdx);
                    return emitted;
                }
            }
            prepare_runtime_call();
            a.mov(rdi, local_number(triple2));
            a.mov(rsi, divisor);
            call_runtime_checked(reinterpret_cast<void*>(quotient ? jit_rt_quotient : jit_rt_remainder));
            load_vm_registers();
            store_slot(triple1, rax);
            return emitted;
        }
        // ---- compare with a constant and jump: if((fp[a] ? b) == c) goto <second word>
        case Opcode::JLT_K: case Opcode::JGT_K: case Opcode::JLE_K: case Opcode::JGE_K:
        case Opcode::JEQ_K: case Opcode::JNE_K:
        case Opcode::DJLT_K: case Opcode::DJGT_K: case Opcode::DJLE_K: case Opcode::DJGE_K:
        case Opcode::DJEQ_K: case Opcode::DJNE_K: {
            if(!before_conditional_jump(raw)) return cannot_compile;
            bool sense = triple3 != 0;
            if(op >= Opcode::DJLT_K) slot_jump_decimal_constant(op - Opcode::DJLT_K, triple1, triple2, sense, labels[raw]);
            else slot_jump_integer_constant(op - Opcode::JLT_K, triple1, triple2, sense, labels[raw]);
            return emitted;
        }
        // ---- fp[d] = the (fp[a] - low)-th of the `count` numbers behind the instruction, or `other`:
        //          rax = fp[a] - low;  rcx = other
        //          if(rax < count) rcx = the number in the word of the function's code at pc + 5 + rax
        //          fp[d] = rcx
        //      The numbers are read where they are, in the bytecode (it is never moved or changed):
        //      each is the upper 24 bits of a NOP, which makes no machine code of its own.
        case Opcode::VTAB_S: {
            if(pc + 4 >= count) return cannot_compile;
            const Int from = (int32_t)code[pc + 1];
            const Int low = (int32_t)code[pc + 2];
            const Int entries = (Int)(uint32_t)code[pc + 3];
            const Int other = (int32_t)code[pc + 4];
            if(entries <= 0 || pc + 5 + entries > count) return cannot_compile;
            for(Int i = 0; i < entries; i++)
                if(GET_OP(code[pc + 5 + i]) != Opcode::NOP) return cannot_compile;

            Label outside = a.newLabel();
            a.emit(x86::Inst::kIdMov, rax, slot_operand(from));
            if(low != 0) a.sub(rax, Imm(low));
            a.mov(rcx, (int64_t)other);
            a.cmp(rax, Imm(entries));
            a.jae(outside);
            a.mov(rdx, (uint64_t)(uintptr_t)(code + pc + 5));
            a.movsxd(rcx, x86::dword_ptr(rdx, rax, 2));
            a.sar(rcx, 8);
            a.bind(outside);
            store_slot(single, rcx);
            return emitted;
        }
        // ---- fp[d] = the class number of the object in fp[<second word>], -1 when it has none:
        //      read off the header. An object has a class when its element type is type_class (an
        //      instance, statics, an array of a class) or it is a string (sharp_object::has_class).
        case Opcode::CLASSOF_S: {
            Label none = a.newLabel(), has = a.newLabel(), done = a.newLabel();
            a.mov(rax, local_object(raw));
            a.test(rax, rax);
            a.jz(none);
            a.mov(x86::eax, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
            a.mov(x86::ecx, x86::eax);
            a.shr(x86::ecx, OBJECT_ELEMENT_TYPE_SHIFT);
            a.mov(x86::edx, x86::ecx);
            a.and_(x86::edx, OBJECT_ELEMENT_TYPE_MASK);
            a.cmp(x86::edx, (int)type_class);
            a.je(has);
            a.shr(x86::ecx, OBJECT_KIND_SHIFT - OBJECT_ELEMENT_TYPE_SHIFT);
            a.and_(x86::ecx, OBJECT_KIND_MASK);
            a.cmp(x86::ecx, (int)object_kind::string);
            a.jne(none);
            a.bind(has);
            a.and_(x86::eax, OBJECT_CLASS_ID_MASK);          // (the upper half of rax is cleared with it)
            a.jmp(done);
            a.bind(none);
            a.mov(rax, (int64_t)-1);
            a.bind(done);
            store_slot(single, rax);
            return emitted;
        }
        // ---- STRHASH: regs[a] = the hash of the text of the object in slot b (what string.hash_code() gives).
        //      A string keeps the hash in its header once it is worked out (sharp_object::kept_hash; 0 is "not
        //      yet"): the header is read here, and the runtime is asked only the first time, for null, and for
        //      an object that is no string. The 32 bits are the signed number they were.
        case Opcode::STRHASH: {
            Label slow = a.newLabel(), done = a.newLabel();
            a.mov(rax, local_object(dual2));
            a.test(rax, rax);
            a.jz(slow);
            a.mov(x86::edx, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
            a.and_(x86::edx, Imm((int32_t)(OBJECT_KIND_MASK << OBJECT_KIND_SHIFT)));
            a.cmp(x86::edx, Imm((int32_t)((uint32_t)object_kind::string << OBJECT_KIND_SHIFT)));
            a.jne(slow);
            a.movsxd(rcx, x86::dword_ptr(rax, object_layout::hash));
            a.test(x86::ecx, x86::ecx);
            a.jz(slow);
            store_vm_register(dual1, rcx);
            a.jmp(done);
            a.bind(slow);
            prepare_runtime_call();
            a.mov(rdi, local_object(dual2));
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_text_hash));
            load_vm_registers();
            store_vm_register(dual1, rax);
            a.bind(done);
            return emitted;
        }
        // ---- STREQ: regs[a] = 1 when the objects of slots b and c hold the same characters.
        //      In this order, each step ending the matter when it can:
        //          the same object (or both null)                  -> 1
        //          a null against a text                           -> the runtime ("" equals null)
        //          different lengths                               -> 0
        //          no characters                                   -> 1
        //          up to 8 characters                              -> one 8-byte read of each (the data starts
        //                                                             on a multiple of 8 in a block that is a
        //                                                             multiple of 8), the bytes past the end
        //                                                             shifted out
        //          two strings with different hashes, both known   -> 0
        //          anything else                                   -> the runtime (memcmp)
        case Opcode::STREQ: {
            Label same = a.newLabel(), differ = a.newLabel(), slow = a.newLabel(), done = a.newLabel();
            Label longer = a.newLabel(), store = a.newLabel();
            a.mov(rax, local_object(triple2));
            a.mov(rdx, local_object(triple3));
            a.cmp(rax, rdx);
            a.je(same);
            a.test(rax, rax);
            a.jz(slow);
            a.test(rdx, rdx);
            a.jz(slow);
            a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_COUNT_OFFSET));
            a.cmp(x86::ecx, x86::dword_ptr(rdx, OBJECT_COUNT_OFFSET));
            a.jne(differ);
            a.test(x86::ecx, x86::ecx);
            a.jz(same);
            a.cmp(x86::ecx, 8);
            a.ja(longer);
            a.mov(rax, x86::qword_ptr(rax, OBJECT_ELEMENTS_OFFSET));
            a.xor_(rax, x86::qword_ptr(rdx, OBJECT_ELEMENTS_OFFSET));
            a.shl(x86::ecx, 3);                         // 8 * the count of characters ...
            a.neg(x86::ecx);                            // ... shifted by 64 - that (the processor takes the shift count mod 64)
            a.shl(rax, x86::cl);
            a.test(rax, rax);
            a.jz(same);
            a.jmp(differ);
            a.bind(longer);
            a.mov(x86::ecx, x86::dword_ptr(rax, OBJECT_CLASS_OFFSET));
            a.and_(x86::ecx, Imm((int32_t)(OBJECT_KIND_MASK << OBJECT_KIND_SHIFT)));
            a.cmp(x86::ecx, Imm((int32_t)((uint32_t)object_kind::string << OBJECT_KIND_SHIFT)));
            a.jne(slow);
            a.mov(x86::ecx, x86::dword_ptr(rdx, OBJECT_CLASS_OFFSET));
            a.and_(x86::ecx, Imm((int32_t)(OBJECT_KIND_MASK << OBJECT_KIND_SHIFT)));
            a.cmp(x86::ecx, Imm((int32_t)((uint32_t)object_kind::string << OBJECT_KIND_SHIFT)));
            a.jne(slow);
            a.mov(x86::ecx, x86::dword_ptr(rax, object_layout::hash));
            a.test(x86::ecx, x86::ecx);
            a.jz(slow);                                 // (not worked out yet: look at the characters)
            a.cmp(x86::ecx, x86::dword_ptr(rdx, object_layout::hash));
            a.je(slow);
            a.cmp(x86::dword_ptr(rdx, object_layout::hash), 0);
            a.je(slow);
            a.bind(differ);
            a.xor_(x86::eax, x86::eax);
            a.jmp(store);
            a.bind(same);
            a.mov(x86::eax, 1);
            a.bind(store);
            store_vm_register(triple1, rax);
            a.jmp(done);
            a.bind(slow);
            prepare_runtime_call();
            a.mov(rdi, local_object(triple2));
            a.mov(rsi, local_object(triple3));
            call_runtime_checked(reinterpret_cast<void*>(jit_rt_text_same));
            load_vm_registers();
            store_vm_register(triple1, rax);
            a.bind(done);
            return emitted;
        }
        // ---- a number looked up: on to the (fp[a] - low)-th of the `count` jumps that follow, or behind them
        //          rax = fp[a] - low
        //          if(rax >= count) goto behind            (unsigned: a number below `low` is "above" too)
        //          goto table[rax]                         one indexed jump; the table holds, for each
        //                                                  entry, how far its target is from the table
        // An entry is a `jmp`: the table leads straight to where that one goes when it goes FORWARD
        // (nothing is lost by passing it over), and to the `jmp` itself when it goes back - the
        // bottom of a loop, which looks at the thread's signals.
        case Opcode::JTAB_S: {
            if(pc + 2 >= count) return cannot_compile;
            const Int entries = (Int)(uint32_t)code[pc + 2];
            const Int behind = pc + 3 + entries;
            if(entries <= 0 || behind >= count) return cannot_compile;
            for(Int i = 0; i < entries; i++)
                if(GET_OP(code[pc + 3 + i]) != Opcode::JMP) return cannot_compile;
            auto through = [&](Int at) -> Int {         // where the instruction at `at` leads, when it is a jump forward
                if(GET_OP(code[at]) != Opcode::JMP) return at;
                const Int target = GET_Da(code[at]);
                return target > at && target < count && starts[target] ? target : at;
            };

            Label table = a.newLabel();
            a.emit(x86::Inst::kIdMov, rax, slot_operand(single));
            if(raw != 0) a.sub(rax, Imm(raw));
            a.cmp(rax, Imm(entries));
            a.jae(labels[through(behind)]);
            a.lea(rcx, x86::ptr(table));
            a.movsxd(rax, x86::dword_ptr(rcx, rax, 2));
            a.add(rax, rcx);
            a.jmp(rax);
            a.align(AlignMode::kData, 4);
            a.bind(table);
            for(Int i = 0; i < entries; i++)
                a.embedLabelDelta(labels[through(pc + 3 + i)], table, 4);
            return emitted;
        }
        default:
            return not_mine;
    }
}

} // namespace x64jit
