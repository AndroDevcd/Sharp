//
// Created by bknun on 9/16/2022.
//
// Memory accounting, the list of all objects, the table of object locks and
// the garbage collector's helper thread. The collector itself is in
// tracing_collector.cpp (see garbage_collector.h for the split).
//

#include "garbage_collector.h"
#include "../virtual_machine.h"
#include "../util/time.h"
#include "../multitasking/thread/thread_controller.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../multitasking/thread_state.h"
#include "../error/vm_exception.h"
#include "../multitasking/fiber/fiber.h"
#include "sharp_object.h"
#include "../telemetry/telemetry.h"
#include "tracing_collector.h"

garbage_collector gc;
recursive_mutex gc_lock;    // guards gc.f_locks (gc.managedBytes and gc.objects are atomic: no lock per allocation)

// ---------------------------------------------------------------------------------
// Memory accounting
// ---------------------------------------------------------------------------------

/**
 * Count `bytes` more of managed memory.
 *
 * unsafe = true:  just count (memory the runtime needs for itself, e.g. a
 *                 fiber's stack; cannot fail).
 * unsafe = false: memory for objects. This is where the collector learns how
 *                 much the program allocates; it may ask for a collection (which
 *                 then runs at the thread's next safe point, never here) and it
 *                 fails with "out of memory" when the limit is really reached.
 */
void reserve_bytes(size_t bytes, bool unsafe = false) {
    if(unsafe) {
        gc.managedBytes.fetch_add(bytes, std::memory_order_relaxed);
        return;
    }

    // a thread that runs Sharp code counts for itself and tells the shared counters in batches
    // (ALLOCATING WITHOUT SHARED MEMORY, below)
    size_t asked = bytes;
    sharp_thread *self = thread_self;
    if(self != nullptr && self->gcSafe == 0) {
        self->uncountedBytes += bytes;
        if(self->uncountedBytes < COUNT_BYTES_EVERY) return;
        bytes = self->uncountedBytes;
        self->uncountedBytes = 0;
    }

    allocation_answer answer = tgc_note_allocation(bytes);
    if(answer == allocation_fits) {
        gc.managedBytes.fetch_add(bytes, std::memory_order_relaxed);
        return;
    }

    // out of memory (tracing_collector.h). What was asked for now is not made and not counted;
    // the rest of the batch was made a while ago.
    gc.managedBytes.fetch_add(bytes - asked, std::memory_order_relaxed);
    if(answer == allocation_raises) next_out_of_memory_can_be_caught();
    else tgc_out_of_memory_is_fatal();
    throw vm_exception(vm.out_of_memory_except, "out of memory");
}

/*
 * ALLOCATING WITHOUT SHARED MEMORY
 *
 * Every new object used to cost three atomic operations on memory all threads
 * share: an add to the bytes since the last collection, an add to the managed
 * bytes, and a compare-and-swap that put it on the one list of young objects.
 * Each is about 5 ns even when nobody else is running - three quarters of
 * what a small `new` took.
 *
 * A thread that runs Sharp code (thread_self is set and gcSafe is 0) now keeps
 * both to itself:
 *
 *      thread->youngObjects    its new objects, a plain list (push_object)
 *      thread->uncountedBytes  its bytes, handed to the shared counters every
 *                              COUNT_BYTES_EVERY bytes (reserve_bytes)
 *
 * The collector only looks while every such thread is stopped at a safe point
 * or inside a safe region, so it reads the lists without a lock: it sweeps the
 * shared list and then every thread's (tgc_... in tracing_collector.cpp). Any
 * other thread - one that has not started, one inside a safe region, one that
 * is not a Sharp thread at all - still uses the shared list and counters, as
 * before. A thread that ends hands what it has over (tgc_unregister_thread).
 *
 * What the batches cost: a collection may be asked for, and the memory limit
 * noticed, up to COUNT_BYTES_EVERY bytes per thread late. The young budget is
 * 8 MB.
 *
 *      C++ comparison: tcmalloc and jemalloc keep a cache per thread for the
 *      same reason; a Java "TLAB" is the same idea for the objects themselves.
 */
void count_uncounted_bytes(sharp_thread *thread) {
    uInt bytes = thread->uncountedBytes;
    if(bytes == 0) return;
    thread->uncountedBytes = 0;
    tgc_note_allocation(bytes, false);
    gc.managedBytes.fetch_add(bytes, std::memory_order_relaxed);
}

void set_memory_limit(Int limit) {
    gc.memoryLimit = limit;
}

/**
 * How much memory the machine has, in bytes; 0 when the operating system
 * will not say.
 */
static uInt physical_memory() {
#ifdef WIN32_
    MEMORYSTATUSEX status;
    status.dwLength = sizeof(status);
    if(GlobalMemoryStatusEx(&status))
        return (uInt) status.ullTotalPhys;
    return 0;
#else
    long pages = sysconf(_SC_PHYS_PAGES);
    long pageSize = sysconf(_SC_PAGE_SIZE);
    if(pages > 0 && pageSize > 0)
        return (uInt) pages * (uInt) pageSize;
    return 0;
#endif
}

/**
 * The heap's ceiling when no -mem is given: a quarter of the machine's memory,
 * at least MINIMUM_HEAP_SIZE (see garbage_collector.h for the reasons).
 */
uInt default_heap_size() {
    uInt quarter = physical_memory() / 4;
    return quarter > MINIMUM_HEAP_SIZE ? quarter : MINIMUM_HEAP_SIZE;
}

void release_bytes(size_t bytes) {
    // managedBytes is unsigned: `managedBytes - bytes >= 0` (what this used to
    // test) is always true, and releasing too much wrapped around to a huge number
    // a compare-and-swap loop instead of taking gc_lock
    uInt now = gc.managedBytes.load(std::memory_order_relaxed);
    while(!gc.managedBytes.compare_exchange_weak(now, bytes <= now ? now - bytes : 0, std::memory_order_relaxed)) { }
}

/** A new object exists: put it on the list the collector sweeps. */
void push_object(sharp_object *o) {
    // a thread that runs Sharp code: its own list, two plain stores (ALLOCATING WITHOUT SHARED MEMORY)
    sharp_thread *self = thread_self;
    if(self != nullptr && self->gcSafe == 0) {
        o->next = self->youngObjects;
        self->youngObjects = o;
        tgc_note_object();
        return;
    }
    push_shared_object(o);
    tgc_note_object();
}

/** onto the shared list of young objects, from any thread (the collector takes the whole list when it sweeps) */
void push_shared_object(sharp_object *o) {
    sharp_object *head = gc.objects.load(std::memory_order_relaxed);
    do {
        o->next = head;
    } while(!gc.objects.compare_exchange_weak(head, o, std::memory_order_release, std::memory_order_relaxed));
}

// ---------------------------------------------------------------------------------
// Object locks ( lock(x) { } ): one fib_mutex per object that was ever locked
//
// They are kept in a table found BY THE OBJECT (a hash map). They used to be a
// linked list that every LOCK and ULOCK walked from its start to find its
// object: a lock cost as much as there were objects that had ever been locked
// and were still alive. Measured: 45 ns for the only locked object of a
// program, 38,000 ns with 20,000 others alive, 174,000 ns per lock when each
// lock was of a new object - and a coroutine locks its own job, so starting
// 20,000 of them walked that list tens of thousands of times.
// ---------------------------------------------------------------------------------

fib_mutex* get_mutex(sharp_object *o) {
    auto found = gc.f_locks.find(o);
    return found != gc.f_locks.end() ? found->second : nullptr;
}

/** The object is being freed: its lock goes with it. */
void remove_mutex(sharp_object *o) {
    guard_mutex(gc_lock)
    auto found = gc.f_locks.find(o);
    if(found == gc.f_locks.end()) return;
    delete found->second;
    gc.f_locks.erase(found);
}

fib_mutex* create_mutex(sharp_object *o) {
    guard_mutex(gc_lock)
    auto mut = get_mutex(o);

    if(mut) return mut;
    else {
        mut = new fib_mutex();
        mut->id = -1;
        mut->o = o;
        mut->count = 0;
        SET_LOCK(o->info, 1);
        gc.f_locks[o] = mut;
        return mut;
    }
}

/**
 * A fiber ends: every lock it still holds is free again. A fiber that left
 * its lock blocks the usual way holds none (fiber::held is empty) and there
 * is nothing to look for; only one that was ended INSIDE a lock block has the
 * whole table looked through.
 */
void release_all_mutexes(fiber *task) {
    if(task->heldCount == 0) return;

    guard_mutex(gc_lock)
    for(auto &entry : gc.f_locks) {
        fib_mutex *mut = entry.second;
        if(mut->id == task->id) {
            mut->id = -1;
            mut->count = 0;
        }
    }
}

// ---------------------------------------------------------------------------------
// Sleep / wake / kill (the program can ask for these: OP_GC_SLEEP ...)
// ---------------------------------------------------------------------------------

/** Manual mode: no collections until wake_gc() but the ones the program asks for (tracing_collector.h). */
void sedate_gc() {
    guard_mutex(gc_lock)
    if(gc.state == RUNNING)
        gc.state = SLEEPING;
}

void wake_gc() {
    guard_mutex(gc_lock)
    if(gc.state == SLEEPING)
        gc.state = RUNNING;
}

/** Stop the helper thread; after this nothing is collected any more. */
void kill_gc() {
    auto gcThread = get_thread(gc_threadid);
    if(gcThread == nullptr) return;

    {
        guard_mutex(gc_lock)
        if(gcThread->state == THREAD_RUNNING) {
            send_interrupt_signal(gcThread);
        }
    }

    wait_for_thread_exit(gcThread);
}

// ---------------------------------------------------------------------------------
// The helper thread
// ---------------------------------------------------------------------------------
//
// Collections run on the threads that run Sharp code, at their safe points.
// This thread does not collect. It exists for one job: a request for a
// collection that no running thread has noticed (it was made by a thread that
// does not run Sharp code, or the signal bit was overwritten) is passed on to
// every running thread once per clock cycle - see tgc_nudge().

void gc_main_loop()
{
    for(;;) {
        CHECK_STATE

        __usleep(GC_CLOCK_CYCLE);
        tgc_nudge();
    }
}

#ifdef WIN32_
DWORD WINAPI
#endif
#ifdef POSIX_
void*
#endif
gc_main(void *pVoid) {
    thread_self = (sharp_thread*)pVoid;
    TELEMETRY(telemetry_name_thread("garbage collector");)
    thread_self->state = THREAD_RUNNING;
    set_thread_priority(thread_self, THREAD_PRIORITY_LOW);

    try {
        gc_main_loop();
    } catch(vm_exception &e){
        /* Should never happen */
        enable_exception_flag(thread_self, true);
    }

    /*
     * Check for uncaught exception in thread before exit
     */
    shutdown_thread(thread_self);
    gc.state = SHUTDOWN;
#ifdef WIN32_
    return 0;
#endif
#ifdef POSIX_
    return nullptr;
#endif
}

void gc_startup() {
    // Here and not in gc_main: the helper thread may get going after the program's first
    // instructions, and "running" written then undid a program that had just chosen manual mode.
    gc.state = RUNNING;
    start_daemon_thread(
            gc_main,
            create_gc_thread()
    );
}

/** Printed when the program runs out of memory. */
void print_memory_diagnostics() {
    cout << "Memory Diagnostics\n";
    cout << "====================================\n\n";

    long types[type_label+1] = {};
    long total = 0, permanent = 0;

    {
        guard_mutex(gc_lock)
        for(sharp_object *obj = gc.objects.load(); obj != nullptr; obj = obj->next) {
            types[obj->type]++;
            total++;
            if(GENERATION(obj->info) == gc_perm) permanent++;
        }
        // (the young objects still on the running threads' own lists are not counted: they cannot be read from here)
        for(sharp_object *obj : gc.oldObjects) {
            types[obj->type]++;
            total++;
            if(GENERATION(obj->info) == gc_perm) permanent++;
        }
    }

    cout << "objects: " << total << " (" << permanent << " permanent)" << endl;
    cout << "managed memory: " << (gc.managedBytes / 1024) << " kb of " << (gc.memoryLimit / 1024) << " kb" << endl;

    int highestIndex = 0;
    long highestCount = 0;
    for(Int i =0; i < (type_label + 1); i++) {
        if(types[i] > highestCount) {
            highestCount = types[i];
            highestIndex = i;
        }
    }

    cout << "most found type: " << highestIndex << ":" << highestCount << endl;
}
