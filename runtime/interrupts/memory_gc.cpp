//
// System interrupts for the garbage collector and for raw memory.
//
// Moved verbatim from the old switch in virtual_machine.cpp: the OP_GC_* family,
// the memory counters, and the block operations (copy, invert, resized,
// serialize). See interrupt_internal.h for what a handler is.
//

#include "interrupt_internal.h"

//
// gc_explicit(): ask the collector to run. It is only a request - it runs at the
// next safe point, right after this instruction, and may decline.
//
void op_gc_explicit(Int interrupt) {
    tgc_request(true);
}

// gc_sleep(): manual mode - the collector only runs when the program asks.
void op_gc_sleep(Int interrupt) {
    sedate_gc();
}

// gc_wakeup(): let the collector run on its own again.
void op_gc_wakeup(Int interrupt) {
    wake_gc();
}

// gc_explicit_one_thread(): gc_explicit, marked by this thread alone however large the heap
// (gc.collect(false); memory/tracing_collector.cpp, PARALLEL MARKING).
void op_gc_explicit_one_thread(Int interrupt) {
    tgc_request_on_one_thread();
}

// gc_young(): ask for a minor collection, in either mode. Like gc_explicit it
// runs at the next safe point, right after this instruction.
void op_gc_young(Int interrupt) {
    tgc_request_young();
}

// memory_hook(command, millis): the program's out of memory hook (tgc_memory_hook).
// The command in EBX, the time to wait in ECX; the answer in EBX.
void op_memory_hook(Int interrupt) {
    registers[EBX].i = tgc_memory_hook(registers[EBX].i, registers[ECX].i);
}

// gc_fact(which): a number about the collector (tgc_fact), in and out through EBX.
void op_gc_fact(Int interrupt) {
    registers[EBX].i = tgc_fact(registers[EBX].i);
}

// gc_kill(): shut the collector thread down (used while the VM is ending).
void op_gc_kill(Int interrupt) {
    kill_gc();
}

// gc_state(): the collector's current state, into CMT.
void op_gc_state(Int interrupt) {
    registers[CMT].i = gc.state;
}

// memory_limit(): the ceiling on managed memory, into CMT.
void op_memory_limit(Int interrupt) {
    registers[CMT].i = gc.memoryLimit;
}

// memory(): how many managed bytes are in use now, into CMT. (Not the credit threads have counted and
// not handed out yet: what was made reads to the few KB, as without credit - memory/heap.cpp, CREDIT.)
void op_memory(Int interrupt) {
    uInt inUse = gc.managedBytes, credit = tgc_unused_credit();
    registers[CMT].i = inUse > credit ? inUse - credit : 0;
}

// sizeof(object): the size of an object (its slot count), into EBX.
void op_sizeof(Int interrupt) {
    auto task = thread_self->task;
    registers[EBX].i = sizeof_object(pop_stack_object.o);
}

// mem_copy(...): copy a run of elements between two arrays (helper does the work).
void op_mem_copy(Int interrupt) {
    memcopy();
}

// invert(...): reverse a run of elements in place (helper does the work).
void op_invert(Int interrupt) {
    invert();
}

// resized(array, length): a new array of `length`, the old elements copied (helper does the work).
void op_resized(Int interrupt) {
    resized();
}

// copy(...): shallow-copy an object (helper does the work).
void op_copy(Int interrupt) {
    copy();
}

//
// serialize(object): turn an object graph into bytes, in place on the stack.
//
void op_serialize(Int interrupt) {
    auto task = thread_self->task;
    serialize(&task->sp->obj, &task->sp->obj);
}

//
// deserialize(bytes): rebuild an object graph from bytes. Reads the bytes below
// the top slot and leaves the rebuilt object on the stack.
//
void op_deserialize(Int interrupt) {
    auto task = thread_self->task;
    deserialize(&task->sp->obj, &(task->sp+1)->obj);
    copy_object(&task->sp->obj, &(task->sp+1)->obj);
}
