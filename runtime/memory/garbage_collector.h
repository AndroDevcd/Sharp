//
// Created by bknun on 9/16/2022.
//
// What the garbage collector needs around it:
//
//   - the count of managed bytes and the memory limit     (reserve_bytes ...)
//   - the table of object locks                           (create_mutex ...)
//   - the garbage collector's helper thread               (gc_startup ...)
//
// What the collector keeps in an object's header (its generation, the lock bit) is read and
// written through the accessors of sharp_object (memory/sharp_object.h). Where objects live -
// the pages, and the bitmaps that say which objects are alive - is the heap (memory/heap.h).
//
// The collector itself - deciding which objects are dead and freeing them - is
// in tracing_collector.h/.cpp. Read the top of tracing_collector.h first.
//
// HISTORY: objects used to be freed by reference counting, with a mark & sweep
// over three generations (young / adult / old) that looked for objects whose
// count had reached zero. All of that is gone; nothing counts references any
// more.
//

#ifndef SHARP_GARBAGE_COLLECTOR_H
#define SHARP_GARBAGE_COLLECTOR_H

#include <unordered_map>
#include "../stdimports.h"
#include "../util/linked_list.h"
#include "sharp_object.h"
#include <atomic>
#include <vector>

struct fib_mutex;
struct fiber;

/** What OP_GC_STATE reports to the program (std library: gc state). */
enum gc_state
{
    RUNNING,    // collections happen when memory is needed
    SLEEPING,   // manual mode: only collects when the program asks; the memory limit is "out of memory"
    SHUTDOWN    // killed by the program or the VM is exiting: never collects
};

#define GC_CLOCK_CYCLE (500) // microseconds between two wake-ups of the helper thread

struct garbage_collector {
    gc_state state;
    // bytes handed out through reserve_bytes: the blocks of the heap's pages threads took (alive,
    // or free in a page a thread allocates from), large objects, and what the runtime needs for
    // itself (fiber stacks ...)
    std::atomic<uInt> managedBytes;
    uInt memoryLimit;           // the program's limit (-mem)
    // the lock of every object that was ever locked, found by the object (see garbage_collector.cpp, Object locks)
    std::unordered_map<sharp_object*, fib_mutex*> f_locks;
};

extern garbage_collector gc;

void reserve_bytes(size_t bytes, bool unsafe);
bool reserve_bytes_if_room(size_t bytes, bool unsafe);
void release_bytes(size_t bytes);
void set_memory_limit(Int limit);
fib_mutex* create_mutex(sharp_object*);
/** the lock of an object (made when it has none), through the calling thread's remembered locks: no look in the table */
fib_mutex* find_mutex(sharp_object*);
/** after the marking of a collection: the locks of objects that died go (`alive` says which did not) */
void forget_locks_of_dead_objects(bool (*alive)(sharp_object *o));
void release_all_mutexes(fiber *task);
#ifdef SHARP_DEBUG_VM
void print_memory_diagnostics();
#endif
void gc_startup();
void sedate_gc();
void wake_gc();
void kill_gc();

#define CHECK_STATE \
    if(hasSignal(thread_self->signal, tsig_suspend)) \
        suspend_self(); \
    if(thread_self->state == THREAD_KILLED || hasSignal(thread_self->signal, tsig_kill)) { \
        return; \
    }
/**
 * Bytes are used via the JEDEC Standard 100B.01
 */
#define KB_TO_BYTES(bytes) (((uInt)bytes)*1024)
#define MB_TO_BYTES(bytes) (((uInt)bytes)*1048576)
#define GB_TO_BYTES(bytes) (((uInt)(bytes))*1073741824)

/*
 * THE DEFAULT CEILING OF THE HEAP (what -mem replaces)
 *
 * A quarter of the machine's memory, and never less than MINIMUM_HEAP_SIZE:
 * default_heap_size() in garbage_collector.cpp works it out when the VM starts.
 * It used to be a fixed 250 MB, which every real use had to override (the test
 * suite ran with -mem 1gb, the benchmarks with 2.8 GB, the compiler compiling
 * itself with 4 GB). The number is only a CEILING - the collector runs whenever
 * the heap has about doubled since its last run, whatever the ceiling is - so a
 * higher default costs a small program nothing.
 *
 *      C++ comparison: none (C++ has no heap limit); it is Java's rule for -Xmx:
 *      a quarter of physical memory.
 */
#define MINIMUM_HEAP_SIZE (MB_TO_BYTES(64))     // the owner's choice (2026-11-15): on a small machine, a quarter may be little
#define DEFAULT_HEAP_SIZE (default_heap_size())

uInt default_heap_size();

#define guard_mutex(mut) \
    std::lock_guard<decltype(mut)> guard((mut));

#endif //SHARP_GARBAGE_COLLECTOR_H
