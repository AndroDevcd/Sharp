//
// Created by bknun on 9/16/2022.
//
// Memory accounting, the table of object locks and the garbage collector's
// helper thread. The collector itself is in tracing_collector.cpp, the heap
// in heap.cpp (see garbage_collector.h for the split).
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
#include "heap.h"
#include "../telemetry/telemetry.h"
#include "tracing_collector.h"

garbage_collector gc;
recursive_mutex gc_lock;    // guards gc.f_locks (gc.managedBytes is atomic)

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
 *
 * Objects are not counted one by one: a thread counts the free blocks of its page
 * that it links into its free list, a few KB at a time (memory/heap.cpp,
 * link_more), and the sweep gives back what died. So this runs once per few KB -
 * every few dozen or hundred objects - and a new object touches no memory that
 * other threads share. (Every new object used to cost atomic operations on shared
 * counters and a shared list, about 5 ns each.)
 *
 *      C++ comparison: tcmalloc and jemalloc keep a cache per thread for the
 *      same reason; a Java "TLAB" is the same idea for the objects themselves.
 */
void reserve_bytes(size_t bytes, bool unsafe = false) {
    if(!reserve_bytes_if_room(bytes, unsafe))
        throw vm_exception(vm.out_of_memory_except, "out of memory");
}

/**
 * reserve_bytes() without the throw: false = out of memory, nothing counted, and the
 * out_of_memory_exception is the caller's to throw. For code that holds a lock the exception
 * must not be made under (making it makes objects: the heap, memory/heap.cpp).
 */
bool reserve_bytes_if_room(size_t bytes, bool unsafe) {
    if(unsafe) {
        gc.managedBytes.fetch_add(bytes, std::memory_order_relaxed);
        return true;
    }

    allocation_answer answer = tgc_note_allocation(bytes);
    if(answer == allocation_fits) {
        gc.managedBytes.fetch_add(bytes, std::memory_order_relaxed);
        return true;
    }

    // out of memory (tracing_collector.h). What was asked for now is not made and not counted.
    if(answer == allocation_raises) allow_out_of_memory_catch();
    else tgc_out_of_memory_is_fatal();
    return false;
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

static std::atomic<uInt> lockTableEpoch { 0 };     // changes whenever locks leave the table (find_mutex, below)

fib_mutex* get_mutex(sharp_object *o) {
    if(!o->has_lock()) return nullptr;      // never locked: nothing to look for
    auto found = gc.f_locks.find(o);
    return found != gc.f_locks.end() ? found->second : nullptr;
}

/*
 * An object that dies takes its lock with it. The sweep never reads a dead object (memory/heap.h),
 * so it cannot see the object's has_lock() bit; instead the collector walks the lock table - it
 * holds only objects that were ever locked, few - after the marking and before the sweep, while
 * the dead objects are still there to be asked. A block that is freed may soon hold a new object:
 * an entry left behind would hand that object somebody else's lock.
 */
void forget_locks_of_dead_objects(bool (*alive)(sharp_object *o)) {
    guard_mutex(gc_lock)
    bool removed = false;
    for(auto entry = gc.f_locks.begin(); entry != gc.f_locks.end(); ) {
        if(alive(entry->first)) { ++entry; continue; }
        delete entry->second;
        entry = gc.f_locks.erase(entry);
        removed = true;
    }

    // the threads' remembered locks (find_mutex) may be among those that went
    if(removed) lockTableEpoch.fetch_add(1, std::memory_order_release);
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
        o->note_lock();
        gc.f_locks[o] = mut;
        return mut;
    }
}

/*
 * THE LOCK OF AN OBJECT WITHOUT THE LOCK OF THE TABLE. Every lock(x) block looks up the lock of x, and the table is
 * guarded by gc_lock: a mutex taken and given back, and a hash lookup, for each block of each thread - a coroutine
 * locks its own job a few times, and four threads locking one object queued up behind the table instead of behind
 * the lock.
 *
 * Each thread therefore remembers the locks it found last (lockCache: the object, and its lock). An entry is right
 * for as long as the table is not cleaned: a lock is only ever removed by forget_locks_of_dead_objects, with every
 * thread stopped, and only for an object that died; when it removes any, lockTableEpoch changes and every thread
 * throws its entries away at its next lock. (An object a thread uses is alive, so its lock is not among them; an
 * entry of a dead object cannot match a new object at the same address, because the entry is gone first.)
 */
#define LOCK_CACHE_SLOTS 64     // a power of two

struct cached_lock {
    sharp_object *o;
    fib_mutex *mut;
};

static thread_local cached_lock lockCache[LOCK_CACHE_SLOTS];
static thread_local uInt lockCacheEpoch = 0;

fib_mutex* find_mutex(sharp_object *o) {
    uInt epoch = lockTableEpoch.load(std::memory_order_acquire);
    if(lockCacheEpoch != epoch) {
        for(cached_lock &entry : lockCache) entry.o = nullptr;
        lockCacheEpoch = epoch;
    }

    cached_lock &slot = lockCache[((uintptr_t) o >> 4) & (LOCK_CACHE_SLOTS - 1)];
    if(slot.o == o) return slot.mut;

    fib_mutex *mut = create_mutex(o);
    if(lockTableEpoch.load(std::memory_order_acquire) == epoch) {   // (the table was not cleaned meanwhile)
        slot.o = o;
        slot.mut = mut;
    }
    return mut;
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

#ifdef SHARP_DEBUG_VM
struct object_count {
    long types[type_label + 1] = {};
    long total = 0, permanent = 0;
};

static void count_object(sharp_object *o, void *data) {
    object_count &count = *(object_count*) data;
    count.types[type_of(o)]++;
    count.total++;
    if(o->is_permanent()) count.permanent++;
}

/** Printed when the program runs out of memory (the debug VM only). */
void print_memory_diagnostics() {
    cout << "Memory Diagnostics\n";
    cout << "====================================\n\n";

    object_count count;
    heap_visit_objects(count_object, &count);       // every object in the heap's pages (memory/heap.h)
    long *types = count.types, total = count.total, permanent = count.permanent;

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
#endif
