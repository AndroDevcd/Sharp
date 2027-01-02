//
// THE INSTRUCTION FAMILIES: calls (form_builder.h).
//
// The bytecode pushes the arguments (the object first, for a function of a class), and a call makes the frame slots
// they are in the first slots of the callee's frame. The callee puts its result into ITS frame slot 0 - which is
// the caller's slot where the first argument was - and that is what is left on the caller's stack afterwards.
//
//      before          ... | self | a | b |                top
//      the callee's    ... | 0    | 1 | 2 | its locals
//      after           ... | the result |                  top     (nothing is left of a function that hands none back)
//
// The form keeps the call as ONE operation with the picture before it as its frame state. The whole of that state is
// written to the fiber's stack before the call is made: the callee reads its arguments from there, the collector
// finds the references there, and the first compiler's code can take the call over from there (when the callee has no
// machine code yet, when the stack has to grow). The callee may change every VM register and owns the argument
// slots: all of them hold new values afterwards - AFTER_CALL_... operations, which read them back.
//
// Behind a call stands a SAFE_POINT (the bytecode looks at the thread's signal when a call comes back). It needs the
// picture at the NEXT instruction, so it is made when that instruction is reached (build_block, safe_point_wanted).
//
// A VIRTUAL CALL (INVOKE_DELEGATE) runs the function the object's class has for it, which the bytecode does not
// know. The first compiler's code keeps, for every such call, the classes it has met there (jit_runtime.h, "a virtual
// call's cache"). When that is ONE class, the form guesses it stays so: a guard that the object is of exactly that
// class, and then an ordinary call of that class's function - one that later passes can look into, as they can into
// any call of a known function. Another class at run time fails the guard, and the first compiler's code makes the
// call as it always did.
//

#include "form_builder.h"

#ifdef SHARP_OPTIMIZING_COMPILER

#include "../../jit_runtime.h"
#include "../../../virtual_machine.h"

namespace optimizing {

/** a value the call left behind: the number or the reference of frame slot `number`, or VM register `number` */
value_id form_builder::after_call(operation_kind kind, int number) {
    const value_id made = make(kind, kind == AFTER_CALL_REFERENCE ? REFERENCE : WHOLE);
    form.of(made).number = number;
    return made;
}

/** can this compiler's code call the function itself? (a `native` one, or one with no body, is the runtime's) */
bool form_builder::can_be_called(const sharp_function *callee) {
    return !callee->nativeFunc && callee->bytecode != nullptr && callee->bytecodeSize > 0;
}

/**
 * BUILDING A CALLEE IN: the call at this instruction is not made. The callee's blocks are part of the form
 * (builder_blocks.cpp put them there), and this block simply runs on into the first of them.
 *
 *      (a virtual call: guard that the object is of the one class this call has met)
 *      guard that the list of callers has room for the callee           - see below
 *      -> the callee's first block
 *
 * Nothing is passed and nothing is copied: the arguments were pushed into frame slots, and those slots ARE the
 * callee's first slots (form.h, built_function) - the callee's instructions read the same variables. Where the
 * callee's frame starts in ours is written down for it (first_slot), and the picture before the call (call_state):
 * a frame state inside the callee is the callee's AND ours, and falling back there has to make both functions'
 * frames as the first compiler's code would have them - the callee's on top of a record of this call in the fiber's
 * list of callers. That list must have room for it when the time comes, so it is asked now, while the call can
 * still be handed to the first compiler's code whole.
 */
form_builder::built form_builder::enter_built_in_callee(int which, int words) {
    const sharp_function *callee = form.functions[(size_t) which].function;
    if(blocks_of[(size_t) which].guarded_class >= 0) {
        const value_id receiver = reference_in_slot(top - callee->fpOffset);
        form.of(guard(GUARD_IS_EXACTLY, receiver)).number = blocks_of[(size_t) which].guarded_class;
    }
    form.of(guard(GUARD_ROOM_FOR_CALLERS, NO_ID)).number = form.depth_of(which);

    form.functions[(size_t) which].first_slot = first_slot + top - callee->fpOffset;
    form.functions[(size_t) which].call_state = state_here();
    form.functions[(size_t) which].call_words = words;
    blocks_of[(size_t) which].top_behind_call = top - callee->spOffset;

    make(JUMP, NO_VALUE);
    connect(blocks_of[(size_t) which].block_at[0], callee->fpOffset + callee->frameStackOffset);
    ended = true;
    return BUILT;
}

/**
 * A RET in a callee that was built in: on into the caller's block behind the call. The result is in the callee's
 * frame slot 0 - which is the slot the caller finds it in.
 */
void form_builder::leave_built_in_callee() {
    make(JUMP, NO_VALUE);
    connect(blocks_of[(size_t) at_function].continues_at, blocks_of[(size_t) at_function].top_behind_call);
    ended = true;
}

/**
 * The call of `callee`, whose arguments are on top of the stack. `words`: how long the calling instruction is
 * (the VM keeps the place of its LAST word as the place the call was made from).
 */
form_builder::built form_builder::call_function(const sharp_function *callee, int words) {
    const int first = top - callee->fpOffset;       // the callee's frame slot 0
    const int top_after = top - callee->spOffset;
    if(first < 0) return refuse("a call with more arguments than the stack holds");

    // (the callee reads its arguments from the fiber's stack: they are live, so the frame state names them)
    for(int slot = first; slot <= top; slot++) {
        read(number_slot(slot));
        read(reference_slot(slot));
    }
    const value_id made = make(CALL, NO_VALUE);
    last_call = made;
    form.of(made).number = callee->address;
    form.of(made).detail = words;
    form.of(made).state = state_here();
    using_now->calls = true;

    a_call_is_writing = true;
    for(int n = 0; n < REGISTERS; n++) number_to_register(n, after_call(AFTER_CALL_REGISTER, n));
    a_call_is_writing = false;
    // (a function with no argument at all still has its frame slot 0: the slot above our top, where its result is left)
    const int last = top > top_after ? top : top_after;
    for(int slot = first; slot <= last; slot++) {
        if(slot <= top_after) {
            // (an operation names a frame slot as the outermost function's: form.h, built_function)
            number_to_slot(slot, after_call(AFTER_CALL_NUMBER, first_slot + slot));
            reference_to_slot(slot, after_call(AFTER_CALL_REFERENCE, first_slot + slot));
        } else {
            // (popped, and the callee's to do with as it liked: what it holds now is nobody's value)
            number_to_slot(slot, unwritten(false));
            reference_to_slot(slot, unwritten(true));
        }
    }
    top = top_after;
    point_at(place());                              // the callee left the object pointer wherever it liked
    safe_point_wanted = true;
    return BUILT;
}

/**
 *      CALL f              f(the arguments on top of the stack); its result, when it has one, is left there
 */
form_builder::built form_builder::build_call() {
    const Int address = GET_Da(word);
    if(address <= 0 || address >= (Int) vm.mf.methods) return NOT_BUILT;
    const sharp_function *callee = vm.methods + address;
    if(!can_be_called(callee)) return NOT_BUILT;
    return call_function(callee, 1);
}

/**
 * The one class the virtual call at this instruction has met so far, and the function that class runs for it - from
 * the first compiler's cache of the call. false: no class yet, or more than one.
 * (Every virtual call the builder looks at comes through here: how many classes each has met is added up.)
 */
bool form_builder::only_class_met(const sharp_function *of, Int at_pc, Int &class_address, Int &function_address) {
    const uint64_t *cache = jit_virtual_call_cache_of(of, at_pc);
    if(cache == nullptr) return false;

    int met = 0;
    for(int i = 0; i < VIRTUAL_CALL_CACHE_ENTRIES; i++) {
        const uint64_t entry = cache[i];
        if(entry == ~(uint64_t) 0) continue;
        class_address = (Int) (uint32_t) entry;
        function_address = (Int) (entry >> 32);
        met++;
    }
    classes_met += met;
    return met == 1 && class_address >= 0 && class_address < (Int) vm.mf.classes
           && function_address > 0 && function_address < (Int) vm.mf.methods;
}

/**
 * A virtual call that has met SEVERAL classes (the first compiler's cache of the call holds up to four): one CALL
 * with the object as its input and a way for each class - form.h, ways_of_call. The code writer tests the class and
 * makes the call of that way's function; an object of a class not met so far falls back.
 * Not built when one of the functions cannot be called from here, or they do not all leave the stack the same.
 */
form_builder::built form_builder::build_call_by_class(int count) {
    const uint64_t *cache = jit_virtual_call_cache_of(function, pc);
    if(cache == nullptr) return NOT_BUILT;

    std::vector<call_way> ways;
    for(int i = 0; i < VIRTUAL_CALL_CACHE_ENTRIES; i++) {
        const uint64_t entry = cache[i];
        if(entry == ~(uint64_t) 0) continue;
        const call_way way = { (Int) (uint32_t) entry, (Int) (entry >> 32) };
        if(way.class_address < 0 || way.class_address >= (Int) vm.mf.classes) return NOT_BUILT;
        if(way.function_address <= 0 || way.function_address >= (Int) vm.mf.methods) return NOT_BUILT;

        const sharp_function *callee = vm.methods + way.function_address;
        if(!can_be_called(callee) || callee->fpOffset != count) return NOT_BUILT;
        if(!ways.empty() && callee->spOffset != vm.methods[ways[0].function_address].spOffset) return NOT_BUILT;
        ways.push_back(way);
    }
    if(ways.size() < 2) return NOT_BUILT;

    const value_id receiver = reference_in_slot(top - count);
    const built result = call_function(vm.methods + ways[0].function_address, 2);
    if(result != BUILT) return result;
    form.of(last_call).inputs[0] = receiver;
    form.ways_of_call[last_call] = ways;
    return BUILT;
}

/**
 *      INVOKE_DELEGATE f; static, count        the function `f` stands for in the class of the object under the
 *                                              `count` arguments (see the top of this file)
 * Built when the call has met one class so far: a guard that it is that class again, then a call of its function.
 * (static: a `native` function called through the runtime - not built.)
 */
form_builder::built form_builder::build_virtual_call() {
    const opcode_instr second = code[pc + 1];
    const bool is_static = GET_Ca(second) != 0;
    const int count = GET_Cb(second);
    if(is_static) return NOT_BUILT;

    Int class_address = 0, function_address = 0;
    if(!only_class_met(function, pc, class_address, function_address)) return build_call_by_class(count);
    const sharp_function *callee = vm.methods + function_address;
    if(!can_be_called(callee) || callee->fpOffset != count) return NOT_BUILT;

    const value_id receiver = reference_in_slot(top - count);
    form.of(guard(GUARD_IS_EXACTLY, receiver)).number = class_address;
    return call_function(callee, 2);
}

} // namespace optimizing

#endif // SHARP_OPTIMIZING_COMPILER
