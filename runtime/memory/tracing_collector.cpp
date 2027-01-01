//
// The tracing garbage collector. Read tracing_collector.h first: it explains
// what a tracing collector is, what the roots are and what safe points and
// safe regions are. This file is the implementation, in this order:
//
//      1. configuration (options, environment)
//      2. the thread registry and safe regions
//      3. asking for a collection (allocation accounting, limits)
//      4. stopping the world
//      5. marking (roots, then everything reachable)
//      6. sweeping (freeing what was not marked)
//      7. tgc_safepoint(): the function that ties 4-6 together
//

#include "tracing_collector.h"
#include "../sni/sni_runtime.h"
#include "../interrupts/annotations.h"
#include "garbage_collector.h"
#include "heap.h"
#include "../virtual_machine.h"
#include "../types/sharp_class.h"
#include "../types/sharp_field.h"
#include "../types/sharp_function.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../multitasking/fiber/fiber.h"
#include "../multitasking/scheduler/scheduler.h"
#include "../multitasking/thread_state.h"
#include "../../debugger/hooks.h"       // what the debugger build (sdb) adds; empty in the plain VM
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

// defined in garbage_collector.cpp
extern recursive_mutex gc_lock;

// ---------------------------------------------------------------------------------
// 1. Configuration
// ---------------------------------------------------------------------------------

// THE DEBUG VM ONLY (SHARP_DEBUG_VM): stress, the log and the census. In the VM people run the three are the constants
// "off", and everything below that asks one of them is not there: the compiler leaves out what a constant rules out.
#ifdef SHARP_DEBUG_VM
Int stressEvery = 0;                // > 0: ask for a collection every N allocated objects (tgc_note_object, tracing_collector.h)
static bool logging = false;        // one line per collection on stderr
static int census = 0;              // SHARP_GC=census[=n]: after every full collection, the n largest kinds of live object (heap_census)
#else
static const Int stressEvery = 0;
static const bool logging = false;
static const int census = 0;
#endif

// The two numbers that decide WHEN (tracing_collector.h, GENERATIONS). Bytes, not objects:
// a count would treat a 32 byte object and a 10 MB array as the same thing.
static uInt youngBudget = MB_TO_BYTES(32);  // new objects between two collections (sharp -youngmem <size>)
static std::atomic<uInt> trigger(MB_TO_BYTES(32));     // a collection after this many new bytes (section 3): the young budget, or less
static bool forceParallelMarking = false;   // SHARP_GC=parallel: every full collection marks with several threads (for the tests)
static uInt fullPercent = 300;              // full collection: old bytes >= this much of what the last full one left
static const uInt FULL_MIN_GROWTH = MB_TO_BYTES(16);    // ... and at least this much more than it left

#ifdef SHARP_DEBUG_VM
void tgc_set_logging(bool on) { logging = on; }
#endif

// THE YOUNG BUDGET IS THE PROGRAM'S TO SET (sharp -youngmem 64mb). 32 MB unless said (it was 8 until VM 4.1.15). With 8 a
// server with a few hundred threads made that much in a few thousandths of a second, and a collection - which stops
// every thread - then came a hundred times a second: half of each second went into stopping and collecting (the
// conduit benchmark, 24,000 users; 5 % of it with 32 MB). And one large tree - a 1.5 MB JSON document read into
// values - did not fit in it: collections ran in the middle of the reading and its pages went back to the system
// only to be asked for again (reading it: 4.1 ms with 8 MB, 2.7 with 32, 2.4 with 64). A larger budget is fewer
// pauses, each of them longer, and that much more memory held by every program that keeps making objects (about
// 24 MB more than with 8) - which is why it stops at 32: 64 gave a tenth more and held twice as much again.
void tgc_set_young_budget(uInt bytes) {
    if(bytes < MB_TO_BYTES(1)) return;
    youngBudget = bytes;
    trigger.store(bytes);       // (said before the program starts: the first collection goes by it too)
}
uInt tgc_young_budget() { return youngBudget; }
#ifdef SHARP_DEBUG_VM
bool tgc_stress_is_on() { return stressEvery > 0; }

void tgc_set_stress(Int everyNAllocations) {
    stressEvery = everyNAllocations > 0 ? everyNAllocations : 1;
}
#endif

/**
 * SHARP_GC is a comma separated list:  young=<mb>   full=<percent>   parallel   - and, in the debug VM only
 * (`sharp --debug`),   stress=<n>   log   census[=<n>]
 * (parallel: every full collection marks with several threads, however small the heap - so that
 * the tests, collector stress above all, go through that path; PARALLEL MARKING below)
 * It exists so a whole test run can be switched over without touching the
 * command line of every test:   SHARP_GC=stress=1 bash suite.sh
 * A word of the debug VM's given to the other VM is said so, once, and nothing else happens: a run that asked
 * for stress and silently got none would pass for the wrong reason.
 */
void tgc_configure_from_environment() {
    const char *value = getenv("SHARP_GC");
    if(value == nullptr) return;

    string text(value), word;
    stringstream words(text);
    while(std::getline(words, word, ',')) {
#ifdef SHARP_DEBUG_VM
        if(word == "log") tgc_set_logging(true);
        else if(word == "census") census = 30;
        else if(word.rfind("census=", 0) == 0) census = atoi(word.c_str() + 7);
        else if(word.rfind("stress", 0) == 0) {
            Int n = 1;
            if(word.size() > 7 && word[6] == '=') n = (Int)atoll(word.c_str() + 7);
            tgc_set_stress(n);
        }
#else
        if(word == "log" || word.rfind("census", 0) == 0 || word.rfind("stress", 0) == 0) {
            fprintf(stderr, "sharp: SHARP_GC=%s is the debug VM's: run the program with  sharp --debug\n", word.c_str());
        }
#endif
        else if(word == "parallel") forceParallelMarking = true;
        else if(word.rfind("young=", 0) == 0) {
            Int mb = (Int)atoll(word.c_str() + 6);
            if(mb >= 1) youngBudget = MB_TO_BYTES(mb);
        }
        else if(word.rfind("full=", 0) == 0) {
            Int percent = (Int)atoll(word.c_str() + 5);
            if(percent > 100) fullPercent = (uInt)percent;
        }
    }
}

// ---------------------------------------------------------------------------------
// 2. The thread registry and safe regions
// ---------------------------------------------------------------------------------
//
// THE PROTOCOL (three rules, everything else follows from them):
//
//   a. thread->gcSafe == 1 means "this thread is not touching objects and will
//      not start to without taking world_mut first".
//   b. A thread may set gcSafe to 1 at any time WITHOUT a lock (it only
//      promises to do less). It may set it back to 0 and go on ONLY when no
//      collection is running: either while holding world_mut, or - without the
//      lock - by setting it to 0 and THEN finding `collecting` false (and when
//      it finds it true: back to 1, and through world_mut).
//   c. The collecting thread holds world_mut for the whole collection, and
//      sets `collecting` before it looks at any thread's gcSafe.
//
// So once the collector has seen gcSafe == 1 for a thread, that thread cannot
// get back to touching objects until the collection is over: rule b sends it
// through world_mut, which rule c keeps locked.
//
// WHY THE WAY WITHOUT THE LOCK. Every call of a C function - a read of a
// socket, a write, every function of an `extern` block - is a safe region, and
// leaving it took world_mut: ONE lock that every thread of the program went
// through after every such call. Sixteen threads of a server each writing to
// its own socket waited for each other there, and went to sleep and were woken
// for it (the http benchmark: a quarter of the requests of two threads). The
// two steps "gcSafe = 0" and "is someone collecting?" on one side, and
// "collecting = true" and "is its gcSafe 0?" on the other, are each done in
// that order with nothing in between that the other side could miss (both
// numbers are read and written in one agreed order by all threads): either the
// thread sees the collection and steps back before it touches an object, or
// the collector sees the thread as running and waits for it like for any
// running thread. A thread that stepped back was 0 for a moment in which it
// touched nothing.
//
// LOCK ORDER: world_mut is always taken first. Nothing may wait for world_mut
// while holding task_mutex, gc_lock, registry_mut or a thread's own mutex -
// which is why tgc_leave_safe() must not be called with a runtime lock held.

// (never destroyed: a thread may still end - and unregister - while the process runs its exit
// handlers, after main() has returned; see the remembered set below)
static std::mutex &world_mut = *new std::mutex();          // held by the collector while the world is stopped
static std::atomic<bool> collecting(false);                 // ... and true for that long (rule b, the way without the lock)
// where the threads that did not collect wait for the collection to end (tgc_safepoint)
static std::mutex &ended_mut = *new std::mutex();
static std::condition_variable &ended = *new std::condition_variable();
static std::atomic<uInt> collectionsEnded(0);              // counted with ended_mut held, read by anybody
static std::mutex &registry_mut = *new std::mutex();       // guards `threads`
static std::vector<sharp_thread*> &threads = *new std::vector<sharp_thread*>();

void tgc_register_thread(sharp_thread *thread) {
    std::lock_guard<std::mutex> guard(registry_mut);
    thread->gcSafe = 1;             // a thread that has not started touches nothing
    threads.push_back(thread);
}

uInt tgc_unused_credit() {
    // (every thread's credit, as it is now: a reading of the counts while threads allocate is one
    //  moment of them anyway; a thread that ends gives its credit back before it leaves this list)
    std::lock_guard<std::mutex> guard(registry_mut);
    uInt sum = 0;
    for(sharp_thread *thread : threads) sum += (uInt) thread->heap.credit.load(std::memory_order_relaxed);
    return sum;
}

void tgc_unregister_thread(sharp_thread *thread) {
    // the pages it allocates from go to the other threads, with their free blocks (memory/heap.h).
    // First, and on its own: a collection holds the heap and then takes registry_mut, so the two
    // are never held the other way round.
    heap_give_back_cache(&thread->heap);

    std::lock_guard<std::mutex> guard(registry_mut);
    threads.erase(std::remove(threads.begin(), threads.end(), thread), threads.end());
}

void tgc_enter_safe(sharp_thread *thread) {
    // (SDB_THREAD_OUTSIDE, and SDB_THREAD_BACK below: nothing in the plain VM, debugger/hooks.h)
    SDB_THREAD_OUTSIDE(thread)
    if(thread) __atomic_store_n(&thread->gcSafe, 1, __ATOMIC_SEQ_CST);
}

void tgc_leave_safe(sharp_thread *thread) {
    if(thread == nullptr) return;

    // nobody collects (nearly always): on, without a lock - rule b
    __atomic_store_n(&thread->gcSafe, 0, __ATOMIC_SEQ_CST);
    if(collecting.load(std::memory_order_seq_cst)) {
        __atomic_store_n(&thread->gcSafe, 1, __ATOMIC_SEQ_CST);
        // waits here for as long as the collection is running (rule c)
        std::lock_guard<std::mutex> world(world_mut);
        __atomic_store_n(&thread->gcSafe, 0, __ATOMIC_SEQ_CST);
    }
    SDB_THREAD_BACK(thread)
}

gc_safe_region::gc_safe_region() {
    sharp_thread *self = thread_self;

    if(self != nullptr && __atomic_load_n(&self->gcSafe, __ATOMIC_SEQ_CST) == 0) {
        thread = self;
        tgc_enter_safe(self);
    } else {
        thread = nullptr;           // not a Sharp thread, or already inside a region
    }
}

gc_safe_region::~gc_safe_region() {
    if(thread != nullptr)
        tgc_leave_safe(thread);
}

static void set_gc_signal(sharp_thread *thread, bool on) {
    guard_mutex(thread->mut)
    sendSignal(thread->signal, tsig_gc, (on ? 1 : 0));
}

// ---------------------------------------------------------------------------------
// 3. Asking for a collection
// ---------------------------------------------------------------------------------
//
// WHEN: after `trigger` bytes have been allocated since the last collection -
// the young budget, or less when the memory limit is near. Whether that
// collection is a minor or a full one is decided when it runs (collect_now).
// The total work stays proportional to what the program allocates.

static std::atomic<bool> requested(false);
static std::atomic<bool> fullRequested(false);     // the next collection must be a full one
static std::atomic<uInt> bytesSinceCollection(0);
static std::atomic<uInt> objectsSinceCollection(0);
static std::atomic<bool> youngRequested(false);    // the program asked for a minor one (tgc_request_young)
static std::atomic<bool> lastCollectionLeftHeapFull(false);
static uInt collections = 0;

// What the program can ask about (tgc_fact). Written while the world is stopped, read by any thread.
static std::atomic<uInt> collectionsDone(0);
static std::atomic<uInt> fullCollectionsDone(0);
static std::atomic<uInt> lastPauseMicros(0);
static std::atomic<uInt> longestPauseMicros(0);
static std::atomic<uInt> totalPauseMicros(0);

bool tgc_pending() { return requested.load(std::memory_order_relaxed); }

/** make the calling thread look at the request at its next safe point */
static void notice_request_soon() {
    sharp_thread *self = thread_self;
    if(self != nullptr && !hasSignal(self->signal, tsig_gc))
        set_gc_signal(self, true);
}

void tgc_request(bool force) {
    if(gc.state == SHUTDOWN || (gc.state == SLEEPING && !force))
        return;

    requested.store(true);
    if(force) fullRequested.store(true);    // the program asked: look at everything
    notice_request_soon();
}

// the program asked for a full collection marked by one thread (gc.collect(false)): the next
// full collection is, however large the heap - also under SHARP_GC=parallel
static std::atomic<bool> oneThreadRequested(false);

void tgc_request_on_one_thread() {
    if(gc.state == SHUTDOWN) return;
    oneThreadRequested.store(true);
    tgc_request(true);
}

void tgc_request_young() {
    if(gc.state == SHUTDOWN)
        return;

    youngRequested.store(true);
    requested.store(true);
    notice_request_soon();
}

Int tgc_fact(Int which) {
    switch(which) {
        case 0: return (Int)collectionsDone.load();
        case 1: return (Int)fullCollectionsDone.load();
        case 2: return (Int)lastPauseMicros.load();
        case 3: return (Int)longestPauseMicros.load();
        case 4: return (Int)totalPauseMicros.load();
        case 5: {
            // (not the credit threads have counted and not handed out yet: heap.cpp, CREDIT)
            uInt made = bytesSinceCollection.load(), credit = tgc_unused_credit();
            return (Int)(made > credit ? made - credit : 0);
        }
        default: return -1;
    }
}

/**
 * The garbage collector thread calls this every clock cycle. A request made by
 * a thread that does not run Sharp code (or whose signal bit got lost) would
 * otherwise never be seen: tell every running thread to look.
 */
void tgc_nudge() {
    if(!requested.load()) return;

    std::lock_guard<std::mutex> guard(registry_mut);
    for(sharp_thread *thread : threads) {
        if(__atomic_load_n(&thread->gcSafe, __ATOMIC_SEQ_CST) == 0
           && !hasSignal(thread->signal, tsig_gc))
            set_gc_signal(thread, true);
    }
}

#ifdef SHARP_DEBUG_VM
void tgc_count_object_for_stress() {
    uInt count = ++objectsSinceCollection;
    if(stressEvery > 0 && (count % (uInt)stressEvery) == 0)
        tgc_request();
}
#endif

// ---- out of memory (tracing_collector.h, OUT OF MEMORY)
static std::atomic<bool> reserveOpen(false);    // an out of memory is being handled: allocations may use the reserve
static std::atomic<bool> raisedOnce(false);     // ... and its one exception has been raised
static std::atomic<bool> hookSet(false);        // the program has a hook for it (std.system, gc.on_out_of_memory)
static std::atomic<bool> hookPending(false);    // ... which has to run before anything is raised
static std::atomic<bool> hookRan(false);        // ... and has run for this out of memory
static std::atomic<sharp_thread*> hookThread(nullptr);  // the thread that runs it: it never waits for itself
static std::mutex hook_mut;
static std::condition_variable hookChanged;
static bool hookWanted = false;                 // guarded by hook_mut: a thread is waiting for the hook to run

// a full collection just ran for the large array this thread is about to make (tgc_collect_before):
// the array fits now, or it is an out of memory
static thread_local bool collectedFirst = false;

/**
 * The end of the limit that only the handling of an out of memory may use: a 32nd of it, 4 MB at
 * most. At least 64 KB - memory is counted 4 KB at a time (heap.cpp, LINK_BYTES), and a handler
 * needs a few of those - but never more than a quarter of a small limit.
 */
static uInt memory_reserve() {
    uInt part = gc.memoryLimit / 32;
    if(part > MB_TO_BYTES(4)) part = MB_TO_BYTES(4);
    if(part < KB_TO_BYTES(64)) part = KB_TO_BYTES(64);
    if(part > gc.memoryLimit / 4) part = gc.memoryLimit / 4;
    return part;
}

uInt tgc_ordinary_limit() {
    return gc.memoryLimit - memory_reserve();
}

/**
 * THE MEMORY LIMIT IS THE LIMIT: nothing is allocated past it. Its end is the
 * reserve (memory_reserve); ordinary code has what is before it
 * (tgc_ordinary_limit).
 *
 * A collection cannot run inside an allocation, so an allocation that crosses
 * the ordinary part cannot be answered with "collect now and try again".
 * Instead, in NORMAL mode:
 *
 *   - over it for the first time: ask for a full collection and let the
 *     allocation through, into the reserve. The thread collects at its next
 *     safe point, a few instructions later.
 *   - still over it although a collection just ran (it could not free enough),
 *     or too large to fit under the limit: out of memory.
 *
 * A large array made by an instruction does better (tgc_collect_before): the
 * collection runs at the start of the instruction, before the allocation, so
 * the array fails only when a full collection has left no room for it.
 *
 * In MANUAL mode nobody collects but the program. It did not, and the ordinary
 * part is used up: out of memory, at once.
 *
 * What "out of memory" is, is told in tracing_collector.h (OUT OF MEMORY): the
 * reserve opens, the program's hook runs, one exception is raised, and only
 * when the reserve is used up too the program ends.
 *
 * mayFail = false: only count (bytes that were allocated a while ago).
 */
allocation_answer tgc_note_allocation(size_t bytes, bool mayFail) {
    uInt since = (bytesSinceCollection += bytes);
    if(since >= trigger.load(std::memory_order_relaxed))
        tgc_request();
    if(!mayFail)
        return allocation_fits;

    bool collected = collectedFirst;    // (a full collection ran for this very allocation)
    collectedFirst = false;

    uInt inUse = gc.managedBytes;
    uInt wanted = inUse + bytes;
    uInt ordinary = tgc_ordinary_limit();
    if(wanted < ordinary)
        return allocation_fits;

    bool inReserve = wanted < gc.memoryLimit;
    if(!reserveOpen.load()) {
        if(gc.state != SLEEPING && !collected && !lastCollectionLeftHeapFull.load() && inReserve) {
            tgc_request(true);
            return allocation_fits;
        }

        raisedOnce.store(false);
        hookRan.store(false);
        reserveOpen.store(true);
    }

    if(inReserve && hookSet.load() && !hookRan.load()) {
        // the hook first: this thread waits for it at its next safe point (tgc_safepoint)
        hookPending.store(true);
        notice_request_soon();
        return allocation_fits;
    }
    if(!raisedOnce.exchange(true)) {
        // An allocation that could never fit, not even into the reserve (a 2 GB array), takes
        // nothing: that out of memory is over as soon as it is raised, and the next one is a new
        // one. (Memory merely being under the ordinary part again does not end one: memory is
        // counted a few KB at a time - memory/heap.h - so the allocation that ran out may have
        // been a piece that did not fit while memory was under it, and the handler's first
        // objects would then have started a second out of memory instead of using the reserve.
        // A collection that leaves memory under the ordinary part ends it: collect_now.)
        if(!inReserve && inUse < ordinary) reserveOpen.store(false);
        return allocation_raises;
    }
    return inReserve ? allocation_fits : allocation_is_fatal;
}

/**
 * COLLECT FIRST. An instruction is about to make a large array of `bytes`. When
 * the array does not fit in the ordinary part and a collection could make room,
 * a full one runs RIGHT HERE, on the calling thread. The array is then made if
 * it fits, and is an out of memory if it does not (tgc_note_allocation is told
 * that the collection ran).
 *
 * THE CALLER IS AT A SAFE POINT: it is the start of the instruction, every
 * reference the code still needs is in the fiber's stack, and no C++ variable
 * holds an object. That is so wherever an array is made:
 *   - the interpreter keeps nothing outside the fiber;
 *   - the first compiler writes its registers back before it calls C++
 *     (prepare_runtime_call: the same steps its safe point takes);
 *   - the optimizing compiler writes the frame state first (ask_runtime_for_object:
 *     the same steps its safe point takes), and its register allocator refuses a
 *     function that needs a reference across the making of an object which that
 *     state does not name (check_the_collector_sees).
 * Nothing the code holds changes: objects never move.
 */
void tgc_collect_before(uInt bytes) {
    if(gc.state != RUNNING) return;             // manual mode: the program collects; shut down: nobody does

    uInt ordinary = tgc_ordinary_limit();
    uInt counted = (bytes + 4095) & ~(uInt) 4095;       // (a large object is counted in whole 4 KB: heap.cpp, allocate_large)
    if(counted >= ordinary || gc.managedBytes + counted < ordinary)
        return;             // it fits - or never could, whatever is collected

    // (asked again when the collection this thread met was another thread's, under way already
    //  and not a full one: the next is. Not for ever: a program that is ending collects nothing.)
    uInt before = fullCollectionsDone.load();
    for(int asked = 0; asked < 3 && fullCollectionsDone.load() == before; asked++) {
        tgc_request(true);
        tgc_safepoint();
    }
    collectedFirst = fullCollectionsDone.load() != before;
}

/** the hook is not waited for any longer, by anybody */
static void release_hook_waiters() {
    std::lock_guard<std::mutex> guard(hook_mut);
    hookPending.store(false);
    hookWanted = false;
    hookChanged.notify_all();
}

void tgc_out_of_memory_is_fatal() {
    release_hook_waiters();
}

/**
 * The calling thread used the reserve and the program has a hook: wake the
 * thread that runs it and wait until it is done. A safe region: the hook
 * collects, and this thread counts as stopped for that.
 */
static void wait_for_memory_hook(sharp_thread *self) {
    gc_safe_region blocked;
    std::unique_lock<std::mutex> lock(hook_mut);
    if(!hookPending.load()) return;

    hookWanted = true;
    hookChanged.notify_all();
    while(hookPending.load() && hookSet.load() && vm.state == VM_RUNNING
          && self->state != THREAD_KILLED && !hasSignal(self->signal, tsig_kill))
        hookChanged.wait_for(lock, std::chrono::milliseconds(20));
}

Int tgc_memory_hook(Int command, Int millis) {
    switch(command) {
        case 0: {
            hookSet.store(false);
            release_hook_waiters();
            return 0;
        }
        case 1: {
            hookSet.store(true);
            return 0;
        }
        case 2: {
            hookThread.store(thread_self);      // who waits here is who runs the hook
            gc_safe_region blocked;
            std::unique_lock<std::mutex> lock(hook_mut);
            hookChanged.wait_for(lock, std::chrono::milliseconds(millis > 0 ? millis : 0), []{ return hookWanted; });
            if(!hookWanted) return 0;
            hookWanted = false;
            return 1;
        }
        case 3: {
            // still over the limit: the hook did not help, and the next allocation is told so
            hookRan.store(reserveOpen.load());
            release_hook_waiters();
            return 0;
        }
        default: return -1;
    }
}

// ---------------------------------------------------------------------------------
// Pinned and permanent objects
// ---------------------------------------------------------------------------------

static std::vector<sharp_object*> permanentObjects;    // guarded by pin_mut (declared below)

static std::mutex pin_mut;
static std::unordered_map<sharp_object*, Int> pins;   // object -> how many times it is pinned

void tgc_pin(sharp_object *o) {
    if(o == nullptr) return;
    std::lock_guard<std::mutex> guard(pin_mut);
    pins[o]++;
}

void tgc_unpin(sharp_object *o) {
    if(o == nullptr) return;
    std::lock_guard<std::mutex> guard(pin_mut);
    auto it = pins.find(o);
    if(it != pins.end() && --it->second <= 0)
        pins.erase(it);
}

void tgc_make_permanent(sharp_object *o) {
    if(o == nullptr || o->is_permanent()) return;

    o->make_permanent();
    heap_keep_alive(o);         // alive in its page from now on, as an old object is (a minor collection does not mark it)
    {
        std::lock_guard<std::mutex> guard(pin_mut);
        permanentObjects.push_back(o);
    }

    // It counts as old from now on, so a minor collection does not follow it -
    // but what it refers to today may be young: have the next one look.
    gc_remember(o);
}

// ---------------------------------------------------------------------------------
// 4. Stopping the world
// ---------------------------------------------------------------------------------

/**
 * Wait until every registered thread except `self` is in a safe state.
 * Returns false if the virtual machine started shutting down while we waited
 * (the collection is then abandoned: memory is about to be given back anyway).
 */
static bool stop_the_world(sharp_thread *self) {
    for(uInt round = 0; ; round++) {
        bool allSafe = true;

        {
            std::lock_guard<std::mutex> guard(registry_mut);
            for(sharp_thread *thread : threads) {
                if(thread == self) continue;
                if(__atomic_load_n(&thread->gcSafe, __ATOMIC_SEQ_CST) != 0) continue;

                allSafe = false;

                // Ask it to stop. Asked again every so often: other code
                // rewrites the signal word and could drop our bit.
                if(round % 64 == 0)
                    set_gc_signal(thread, true);
            }
        }

        if(allSafe) return true;
        if(vm.state >= VM_SHUTTING_DOWN) return false;

        // Threads normally reach a safe point within microseconds: give up the
        // CPU a few times first, then sleep in short steps.
        if(round < 200) std::this_thread::yield();
        else std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
}

// ---------------------------------------------------------------------------------
// 5. Marking
// ---------------------------------------------------------------------------------
//
// WHERE THE MARK IS: in the bitmap of the object's page (heap_page::mark in memory/heap.h), not
// in the object's header. Three reasons:
//
//   - "reached before?" is answered without reading the object. An object that many others
//     refer to is reached many times; only the first time is its memory read. (Its page's
//     bitmap is a few hundred bytes for thousands of objects, and stays in the cache.)
//   - nothing has to be cleared afterwards: the sweep reads every page's mark bits anyway, and
//     sets them to 0 as it goes. A mark bit in the header had to be cleared object by object -
//     every live object touched once more in every full collection.
//   - the sweep works on the bitmaps alone and never reads a dead object.
//
// A MINOR collection marks young objects only. Old objects are not followed: alive by definition,
// and what they refer to is found through the remembered set. A young object it reaches is marked
// in its page, which is what the sweep keeps, and AGES (tracing_collector.h, GENERATIONS):
//
//      young  --reached-->  aged    young still: the next minor collection frees it when it is not
//                                   reached then
//      aged   --reached-->  old
//
// What has to hold when the collection is over: EVERY OLD OBJECT THAT REFERS TO A YOUNG ONE IS
// REMEMBERED. The write barrier sees to the stores the program makes. Two more ways to such a
// reference are the collector's own, now that a young object can be left behind:
//
//      an object it just made old, or a remembered one it looked at, refers to an object that is
//      aged now                    -> remembered for the next collection too (refersToYoung)
//      a large array's range       -> kept while one of its elements is aged (mark_ranges)
//
// Old the first time: a large object (a block of its own), and a value C++ code stored where it
// could not say (keptYoung: nobody would look at that slot again).
//
// Marking uses an explicit list of objects whose fields still have to be looked at instead of
// recursion: a linked list with a million nodes would otherwise need a million nested C++ calls.

static std::vector<sharp_object*> pending;     // marked, fields not followed yet
static bool minorCollection = false;           // this collection looks at young objects only

/*
 * WHEN AGEING PAYS. An aged object is looked at by two collections. That is work well spent when
 * most of them are dead by the second - they are freed there, not by a full collection much later
 * - and work done twice when most of them live on: a program that builds something it keeps. So
 * the sweep of each minor collection counts how many of the objects the one before aged were
 * reached again (from the bitmaps: heap.cpp, sweep_page). More than AGE_SURVIVAL_LIMIT percent:
 * ageing RESTS for the next AGE_REST minor collections - an object is old the first time it
 * survives, no young object is left behind, and a collection is what it was without ageing - and
 * then goes on again.
 */
#define AGE_SURVIVAL_LIMIT 60
#define AGE_REST 15
#define AGE_ENOUGH_TO_JUDGE 1000       // fewer aged objects than this say nothing
static bool ageing = true;             // the minor collection that runs, or runs next, ages what it reaches
static int restLeft = 0;               // minor collections still to run without ageing
static uInt agedBefore = 0;            // objects the minor collection before this one aged
static bool refersToYoung = false;     // while the slots of ONE object are looked at: one refers to an object that is young after this collection

/** a minor collection is swept - it aged `agedNow` objects and reached `livedOn` of the ones aged before it: does the next one age? */
static void decide_ageing(uInt agedNow, uInt livedOn) {
    if(agedBefore >= AGE_ENOUGH_TO_JUDGE && livedOn * 100 > agedBefore * AGE_SURVIVAL_LIMIT)
        restLeft = AGE_REST;
    ageing = restLeft == 0;
    if(restLeft > 0) restLeft--;
    agedBefore = agedNow;
}

/** a minor collection that does not age: a young object reached for the first time becomes old, an aged one too */
static inline void mark_young(sharp_object *o) {
    o->make_old();
    page_of(o)->mark(o);
    // a number array has nothing to follow, everything else is slots
    // (an instance with no fields has none either)
    if(!o->holds_numbers() && o->length() > 0)
        pending.push_back(o);
}

/**
 * A minor collection that ages: a young object reached for the first time becomes aged, an aged one old.
 * (A function of its own: built into mark() it made mark() too big for the compiler to build into the
 * loops over slots, and every slot of every collection paid for a call - 17 % of a minor collection.)
 */
[[gnu::noinline]] static void age_young(sharp_object *o) {
    heap_page *page = page_of(o);
    if(!page->mark(o)) {            // reached before in this collection, and young still: it aged a moment ago
        refersToYoung = true;
        return;
    }
    if(o->is_aged() || page->size_class == NOT_A_SIZE_CLASS) {
        o->make_old();
    } else {
        o->make_aged();
        refersToYoung = true;
    }
    if(!o->holds_numbers() && o->length() > 0)
        pending.push_back(o);
}

/** minor collection: a young object that is old from now on, whatever its age (keptYoung) */
static void mark_young_as_old(sharp_object *o) {
    if(o == nullptr || o->is_old()) return;

    heap_page *page = page_of(o);
    page->mark(o);
    // (the sweep of a collection that ages keeps as old what was reached and aged before: heap.cpp, sweep_page)
    if(ageing && page->size_class != NOT_A_SIZE_CLASS) page->set_aged(o);
    o->make_old();
    // (looked at once more when this collection aged it a moment ago: old now, it is remembered when it refers to a young object)
    if(!o->holds_numbers() && o->length() > 0)
        pending.push_back(o);
}

/** full collection: an object marked a moment ago, its header in the cache by now */
static inline void look_at(sharp_object *o) {
    if(o->is_young()) o->make_old();       // it survives this collection
    if(!o->holds_numbers() && o->length() > 0)
        pending.push_back(o);
}

/*
 * WAITING FOR MEMORY, ONCE PER OBJECT. Marking reads the header of every object
 * it reaches, and the objects of a large heap are not in the processor's cache:
 * each read waited for memory, about 20 ns an object in a full collection.
 * So an object that is reached for the first time (its page's mark bit says so)
 * is not looked at straight away. Its memory is asked for (a prefetch) and it
 * waits in a short queue; by the time its turn comes - MARK_AHEAD objects
 * later - the header has arrived.
 *
 *      (Cher, Hosking, Vijaykumar: "Software prefetching for mark-sweep
 *       garbage collection", ASPLOS 2004. Java's and Go's collectors do the same.)
 */
#define MARK_AHEAD 16
static sharp_object *reached[MARK_AHEAD];   // reached, their headers on the way; nullptr = an empty place
static unsigned reachedAt = 0;

static inline void mark(sharp_object *o) {
    if(o == nullptr) return;

    // (a minor collection looks at objects made a moment ago: they are in the cache still,
    //  and the queue only cost time there - measured, 4% of a minor collection)
    if(minorCollection) {
        if(o->is_old()) return;
        if(ageing) age_young(o);
        else mark_young(o);
        return;
    }

    if(!page_of(o)->mark(o)) return;       // reached before
    __builtin_prefetch(o);
    sharp_object *due = reached[reachedAt];
    reached[reachedAt] = o;
    reachedAt = (reachedAt + 1) % MARK_AHEAD;
    if(due != nullptr) look_at(due);
}

/** look at every object still waiting in the queue; true when there was one */
static bool mark_the_reached() {
    bool any = false;
    for(unsigned i = 0; i < MARK_AHEAD; i++) {
        sharp_object *o = reached[i];
        if(o == nullptr) continue;
        reached[i] = nullptr;
        look_at(o);
        any = true;
    }
    return any;
}

/** mark what the slots of `o` refer to */
static inline void mark_slots_of(sharp_object *o) {
    if(o->holds_numbers() || o->length() == 0) return;

    // A class instance has number fields in some of its slots: those are
    // not references and must not be followed (their bits are an integer
    // or a decimal, not an address).
    const bool *numbers = number_slots_of(o);
    object *slot = o->slots();
    uInt count = o->length();
    if(numbers == nullptr) {
        for(uInt i = 0; i < count; i++, slot++)
            mark(slot->o);
    } else {
        for(uInt i = 0; i < count; i++, slot++) {
            if(!numbers[i]) mark(slot->o);
        }
    }
}

static std::vector<sharp_object*> rememberedAgain;     // old objects a minor collection found referring to aged ones

/** a minor collection that ages: as below, and an object that is old now and refers to a young one is remembered */
static void mark_everything_reachable_ageing() {
    while(!pending.empty()) {
        sharp_object *o = pending.back();
        pending.pop_back();
        refersToYoung = false;
        mark_slots_of(o);
        if(refersToYoung && o->is_old() && !o->is_remembered()) {
            o->remember();
            rememberedAgain.push_back(o);
        }
    }
}

static void mark_everything_reachable() {
    // (a minor collection that does not age leaves no young object behind: nothing to remember)
    if(minorCollection && ageing) { mark_everything_reachable_ageing(); return; }
    do {
        while(!pending.empty()) {
            sharp_object *o = pending.back();
            pending.pop_back();
            mark_slots_of(o);
        }
    } while(mark_the_reached() || !pending.empty());
}

/*
 * PARALLEL MARKING (full collections of a large heap). Nearly all of a full collection is marking
 * - 33 of 34 ms with 290 MB alive, the sweep reads bitmaps only - and marking is mostly waiting for
 * memory, one object at a time. So the objects are shared out among several threads, each waiting
 * for its own: the collecting thread and helpers that never run Sharp code.
 *
 * Nothing about stopping the world changes: every thread that runs Sharp code is stopped, as for
 * any collection; only the collector's own work is done by more threads. What they share:
 *
 *   - the mark bits: an object is CLAIMED by setting its bit with one atomic operation
 *     (heap_page::mark_shared), so exactly one thread looks at it - and that thread alone writes
 *     its header (young -> old);
 *   - `shared`: objects still to be looked at that a busy thread handed over (half of its list,
 *     while another thread has nothing to do), behind shared_mut;
 *   - the end: every thread has nothing left and `shared` is empty - counted behind shared_mut,
 *     so no thread can be handing work over at that moment.
 *
 * Roots are marked first by the collecting thread alone, as before; the threads take over from
 * what that left. A small full collection, and every minor one, stays on one thread: starting the
 * helpers costs more than it saves there (parallel_marking_wanted).
 */
struct mark_worker {
    std::vector<sharp_object*> pending;         // claimed, slots not followed yet: from `start` on (what is in
    size_t start = 0;                           // front of it was handed over, hand_over)
    sharp_object *reached[MARK_AHEAD] = {};     // claimed, header on the way (WAITING FOR MEMORY above)
    unsigned reachedAt = 0;
};

static std::mutex &shared_mut = *new std::mutex();
static std::vector<sharp_object*> &shared = *new std::vector<sharp_object*>();      // guarded by shared_mut
static std::atomic<int> idleWorkers(0);
static int markWorkers = 0;                                 // threads marking in this collection

static inline void claimed(mark_worker &w, sharp_object *o) {
    if(o->is_young()) o->make_old();
    if(!o->holds_numbers() && o->length() > 0)
        w.pending.push_back(o);
}

static inline void mark_shared(mark_worker &w, sharp_object *o) {
    if(o == nullptr) return;
    if(!page_of(o)->mark_shared(o)) return;     // another thread has it, or had it
    __builtin_prefetch(o);
    sharp_object *due = w.reached[w.reachedAt];
    w.reached[w.reachedAt] = o;
    w.reachedAt = (w.reachedAt + 1) % MARK_AHEAD;
    if(due != nullptr) claimed(w, due);
}

static bool claimed_the_reached(mark_worker &w) {
    bool any = false;
    for(unsigned i = 0; i < MARK_AHEAD; i++) {
        sharp_object *o = w.reached[i];
        if(o == nullptr) continue;
        w.reached[i] = nullptr;
        claimed(w, o);
        any = true;
    }
    return any;
}

static inline void mark_slots_shared(mark_worker &w, sharp_object *o) {
    const bool *numbers = number_slots_of(o);
    object *slot = o->slots();
    uInt count = o->length();
    if(numbers == nullptr) {
        for(uInt i = 0; i < count; i++, slot++) mark_shared(w, slot->o);
    } else {
        for(uInt i = 0; i < count; i++, slot++) if(!numbers[i]) mark_shared(w, slot->o);
    }
}

/** half of what `w` still has to look at (the oldest: the largest parts of a tree) goes to `shared` */
static void hand_over(mark_worker &w) {
    size_t half = (w.pending.size() - w.start) / 2;
    if(half > 4096) half = 4096;
    std::lock_guard<std::mutex> guard(shared_mut);
    shared.insert(shared.end(), w.pending.begin() + (long) w.start, w.pending.begin() + (long)(w.start + half));
    w.start += half;
}

/** up to 256 objects from `shared`; false when it is empty. shared_mut held. */
static bool take_shared(mark_worker &w) {
    if(shared.empty()) return false;
    size_t take = shared.size() < 256 ? shared.size() : 256;
    w.pending.insert(w.pending.end(), shared.end() - (long) take, shared.end());
    shared.resize(shared.size() - take);
    return true;
}

/** one marking thread, until no thread has anything left */
static void mark_as_worker(mark_worker &w) {
    for(;;) {
        do {
            while(w.pending.size() > w.start) {
                sharp_object *o = w.pending.back();
                w.pending.pop_back();
                mark_slots_shared(w, o);
                if(w.pending.size() > w.start + 1 && idleWorkers.load(std::memory_order_relaxed) > 0) hand_over(w);
            }
            w.pending.clear();
            w.start = 0;
        } while(claimed_the_reached(w) || !w.pending.empty());

        // nothing left here: some of somebody else's, or the end
        {
            std::lock_guard<std::mutex> guard(shared_mut);
            if(take_shared(w)) continue;
            idleWorkers++;
        }
        for(uInt round = 0; ; round++) {
            {
                std::lock_guard<std::mutex> guard(shared_mut);
                if(take_shared(w)) { idleWorkers--; break; }
                if(idleWorkers.load() == markWorkers) return;      // nobody has anything: done
            }
            if(round < 64) {
#if defined(__x86_64__) || defined(__i386__)
                __builtin_ia32_pause();
#endif
            } else std::this_thread::yield();
        }
    }
}

// the helpers: threads that wait for a parallel marking, mark, and wait again (made the first time)
static std::mutex &helpers_mut = *new std::mutex();
static std::condition_variable &helpersStart = *new std::condition_variable();
static std::condition_variable &helpersDone = *new std::condition_variable();
static std::vector<mark_worker> &workers = *new std::vector<mark_worker>();
static uInt markingRound = 0;           // guarded by helpers_mut
static int helpersFinished = 0;         // guarded by helpers_mut
static int helpersMade = 0;

static void helper_main(int index, uInt seen) {
    for(;;) {
        {
            std::unique_lock<std::mutex> waiting(helpers_mut);
            helpersStart.wait(waiting, [&]{ return markingRound != seen; });
            seen = markingRound;
            if(index >= markWorkers) continue;     // (fewer threads wanted this time)
        }
        mark_as_worker(workers[index]);
        {
            std::lock_guard<std::mutex> guard(helpers_mut);
            helpersFinished++;
        }
        helpersDone.notify_one();
    }
}

//
// HOW MANY THREADS MARK a full collection. Measured 2026-12-14 (a tree with an array in each node, a full collection, ms; 16 hardware threads):
//
//      alive     1 thread   4 threads   8 threads   16 threads
//      14 MB       0.6        1.1         1.1         1.1
//      36 MB       2.5        3.8         2.8         2.9
//      72 MB       7.3        5.5         4.6         5.1
//     145 MB      16.9       11.1         8.8         8.3
//     290 MB      34.3       26.0        16.5        12.7
//
// So: several threads only when what was alive after the last collection - what marking has to
// look at - is PARALLEL_MARK_LIVE or more, every hardware thread up to 16, and never 2 or 3 (two
// threads were slower than one: claiming an object by an atomic write costs about 12%).
#define PARALLEL_MARK_LIVE MB_TO_BYTES(48)
/** how many threads mark this collection: 1 for a small heap and for every minor collection */
static int parallel_marking_wanted(bool full, uInt liveBefore) {
    if(!full) return 1;
    unsigned cores = std::thread::hardware_concurrency();
    int n = (int)(cores < 16 ? cores : 16);
    if(forceParallelMarking) return n < 2 ? 2 : n;          // (the tests: every full collection, whatever its size)
    if(liveBefore < PARALLEL_MARK_LIVE || n < 4) return 1;
    return n;
}

/** mark_everything_reachable() with `n` threads, this one among them */
static void mark_everything_reachable_in_parallel(int n) {
    // what the roots left: the queue looked at, then everything handed to thread 0 (this one)
    mark_the_reached();
    if((int) workers.size() < n) workers.resize(n);
    for(int i = 0; i < n; i++) { workers[i].pending.clear(); workers[i].start = 0; }
    workers[0].pending.insert(workers[0].pending.end(), pending.begin(), pending.end());
    pending.clear();
    shared.clear();
    idleWorkers.store(0);

    // (helpers are made once and live as long as the program: never joined, so detached. Each is
    //  told the round before this one, so it takes part from this one on - not before it starts.
    //  A system that will not make another thread leaves fewer helpers: the marking is the same.)
    while(helpersMade < n - 1) {
        try {
            std::thread(helper_main, helpersMade + 1, markingRound).detach();
            helpersMade++;
        } catch(const std::exception &) {
            break;
        }
    }
    if(n > helpersMade + 1) n = helpersMade + 1;
    markWorkers = n;
    {
        std::lock_guard<std::mutex> guard(helpers_mut);
        helpersFinished = 0;
        markingRound++;
    }
    helpersStart.notify_all();
    mark_as_worker(workers[0]);
    {
        std::unique_lock<std::mutex> waiting(helpers_mut);
        helpersDone.wait(waiting, [n]{ return helpersFinished == n - 1; });
    }
}

// ---------------------------------------------------------------------------------
// The remembered set (the write barrier's side of a minor collection)
// ---------------------------------------------------------------------------------
//
// rememberedSet    OLD objects a young object was stored into since the last
//                  collection (write_barrier in memory/sharp_object.h): all of
//                  their slots are looked at
// rememberedRanges the same for LARGE ARRAYS, where only the elements that were
//                  stored into are looked at: (array, first element, how many).
// keptYoung        YOUNG objects that C++ code stored into a slot it could not
//                  name the owner of (copy_object): kept alive once, as roots
//
// Both are only added to between collections and emptied by every collection.
// A young object is never freed between collections and an old one only by a
// full collection (which empties the lists first), so no entry can dangle.

// (Made with `new` and never destroyed, these and the two lists of ranges below: a thread that
// ends after main() has returned - while the process runs its exit handlers - still hands its
// ranges over (~range_buffer). Had the lists been destroyed by then, that was a double free.)
static std::mutex &remembered_mut = *new std::mutex();
struct remembered_range { sharp_object *owner; uInt first; uInt count; };

static std::vector<sharp_object*> &rememberedSet = *new std::vector<sharp_object*>();
static std::vector<sharp_object*> &keptYoung = *new std::vector<sharp_object*>();

/*
 * The ranges of ONE thread. A program that fills a large array stores into it
 * millions of times, so this path takes no lock: every thread writes to its
 * own buffer, and the collector reads them all while the threads are stopped.
 * A thread that ends leaves what it had in `orphanRanges`.
 */
struct range_buffer {
    std::vector<remembered_range> ranges;
    range_buffer();
    ~range_buffer();
};

static std::vector<range_buffer*> &rangeBuffers = *new std::vector<range_buffer*>();               // guarded by remembered_mut
static std::vector<remembered_range> &orphanRanges = *new std::vector<remembered_range>();       // guarded by remembered_mut

range_buffer::range_buffer() {
    std::lock_guard<std::mutex> guard(remembered_mut);
    rangeBuffers.push_back(this);
}

range_buffer::~range_buffer() {
    std::lock_guard<std::mutex> guard(remembered_mut);
    orphanRanges.insert(orphanRanges.end(), ranges.begin(), ranges.end());
    rangeBuffers.erase(std::remove(rangeBuffers.begin(), rangeBuffers.end(), this), rangeBuffers.end());
}

static thread_local range_buffer rangesOfThread;
static uInt rememberedSlots;        // slots a minor collection read because of the two lists above (for the log)

static inline bool remembered_by_range(const sharp_object *o) {
    return o->is_object_array() && o->length() > LARGE_ARRAY_SLOTS;
}

void gc_remember_range(sharp_object *owner, Int first, Int count) {
    if(count <= 0 || first < 0) return;
    if(!remembered_by_range(owner)) { gc_remember(owner); return; }

    std::vector<remembered_range> &ranges = rangesOfThread.ranges;
    // the usual case is a list that is appended to: one range that grows
    if(!ranges.empty()) {
        remembered_range &last = ranges.back();
        if(last.owner == owner && (uInt)first >= last.first && (uInt)first <= last.first + last.count) {
            uInt end = (uInt)first + (uInt)count;
            if(end > last.first + last.count) last.count = end - last.first;
            return;
        }
    }
    ranges.push_back({ owner, (uInt)first, (uInt)count });
}

/** minor collection: the elements of large arrays that were stored into */
static void mark_ranges(std::vector<remembered_range> &ranges) {
    size_t kept = 0;
    for(remembered_range &range : ranges) {
        sharp_object *o = range.owner;
        if(o->holds_numbers() || o->length() == 0) continue;
        uInt end = range.first + range.count;
        if(end > o->length()) end = o->length();        // (a range never runs past the end: kept as a guard)
        refersToYoung = false;
        for(uInt i = range.first; i < end; i++)
            mark(o->object_at(i));
        if(end > range.first) rememberedSlots += end - range.first;
        if(refersToYoung) ranges[kept++] = range;       // one of them is young still: looked at again next time
    }
    ranges.resize(kept);
}

void gc_remember_store(sharp_object *owner, object *slot) {
    // Is `slot` one of owner's slots at all? task->ptrOwner is not cleared when
    // ptr moves on to a local or a static (multitasking/fiber/fiber.h), so the
    // store may have had nothing to do with this object. Then there is nothing
    // to remember - and the fiber forgets the owner, so that the next store
    // through the same ptr does not come here again.
    if(owner->holds_numbers() || owner->length() == 0
       || slot < owner->slots() || slot >= owner->slots() + owner->length()) {
        sharp_thread *self = thread_self;
        if(self != nullptr && self->task != nullptr && self->task->ptrOwner == owner)
            self->task->ptrOwner = nullptr;
        return;
    }

    if(remembered_by_range(owner)) gc_remember_range(owner, (Int)(slot - owner->slots()), 1);
    else gc_remember(owner);
}

void gc_remember(sharp_object *owner) {
    std::lock_guard<std::mutex> guard(remembered_mut);
    if(owner->is_remembered()) return;       // another thread was first
    owner->remember();
    rememberedSet.push_back(owner);
}

void gc_keep_young(object *slot, sharp_object *value) {
    // a slot of the running fiber's stack is a root already
    sharp_thread *self = thread_self;
    if(self != nullptr && self->task != nullptr && self->task->stack != nullptr) {
        fiber *task = self->task;
        if(slot >= &task->stack->obj && slot <= &(task->stack + (task->stackSize - 1))->obj)
            return;
    }

    std::lock_guard<std::mutex> guard(remembered_mut);
    if(keptYoung.empty() || keptYoung.back() != value)
        keptYoung.push_back(value);
}

/** minor collection: what the write barrier collected is looked at like a root */
static void mark_from_remembered_set() {
    std::lock_guard<std::mutex> guard(remembered_mut);
    rememberedSlots = 0;
    size_t kept = 0;
    for(sharp_object *o : rememberedSet) {
        refersToYoung = false;
        mark_slots_of(o);
        if(!o->holds_numbers()) rememberedSlots += o->length();
        // it refers to an object that is young still: remembered for the next collection too
        if(refersToYoung) rememberedSet[kept++] = o;
        else o->forget_remembered();
    }
    rememberedSet.resize(kept);
    for(range_buffer *buffer : rangeBuffers)
        mark_ranges(buffer->ranges);
    mark_ranges(orphanRanges);
    for(sharp_object *o : keptYoung)
        mark_young_as_old(o);
    keptYoung.clear();
}

/** minor collection, after the marking: what it found referring to aged objects joins the remembered set */
static void remember_what_refers_to_aged() {
    std::lock_guard<std::mutex> guard(remembered_mut);
    rememberedSet.insert(rememberedSet.end(), rememberedAgain.begin(), rememberedAgain.end());
    rememberedAgain.clear();
}

/** full collection: everything is followed anyway, the lists only have to be emptied */
static void forget_remembered_set() {
    std::lock_guard<std::mutex> guard(remembered_mut);
    for(sharp_object *o : rememberedSet)
        o->forget_remembered();
    rememberedSet.clear();
    for(range_buffer *buffer : rangeBuffers)
        buffer->ranges.clear();
    orphanRanges.clear();
    keptYoung.clear();
    rememberedSlots = 0;
}

/**
 * One fiber: its stack up to sp and everything else it holds on to. Also
 * clears the stack slots above sp (see "STACK SLOTS ABOVE sp" in the header).
 * Called with task_mutex held, so the fiber cannot be freed underneath us.
 */
/**
 * task->ptr points INTO an object (a field or an element): mark that object. The heap finds the
 * block the address is in (memory/heap.h) - the page by rounding down, the block by a multiply -
 * and the slot belongs to its object when it lies inside the object's slots:
 *
 *      o->slots() <= slot < o->slots() + o->length()
 *
 * Not inside them is no slot of anybody's: the compiler writes `movn 0` as the null test of
 * `x!!` on any object, so ptr may also point at the elements of a number array, or just past an
 * object with no slots - the first bytes of the block behind it. That address is never used.
 */
static void mark_owner_of_slot(object *slot) {
    sharp_object *o = heap_object_containing(slot);
    if(o == nullptr || o->holds_numbers() || o->length() == 0) return;
    if(slot >= o->slots() && slot < o->slots() + o->length())
        mark(o);
}

static void mark_fiber(fiber *fib, void *) {
    mark(fib->exceptionObject.o);
    mark(fib->fiberObject.o);
    mark(fib->ptrOwner);        // the write barrier reads it (multitasking/fiber/fiber.h)

    // the object it is waiting to lock and the objects it has locked: a lock
    // is found again through the object's address, so the object must stay
    if(fib->f_lock != nullptr) mark(fib->f_lock->o);
    for(Int i = 0; i < fib->heldCount; i++)
        mark(fib->held[i].mut->o);

    if(fib->stack == nullptr) return;

    stack_item *end = fib->stack + fib->stackSize;
    for(stack_item *item = fib->stack; item <= fib->sp && item < end; item++)
        mark(item->obj.o);

    // task->ptr is the "current object slot" register of the fiber: a pointer
    // to a SLOT, which can be
    //   - a slot of its own stack: fine if at or below sp (marked above); a
    //     slot above sp is a value that was just popped and is about to be
    //     used, so it is kept and not cleared
    //   - a static field: always a root
    //   - a field or element INSIDE some object: that object must stay alive
    //     or the slot itself is freed (mark_owner_of_slot)
    object *keep = nullptr;
    if(fib->ptr != nullptr) {
        object *stackFirst = &fib->stack->obj, *stackLast = &(end - 1)->obj;

        if(fib->ptr >= stackFirst && fib->ptr <= stackLast) {
            if(fib->ptr > &fib->sp->obj || fib->sp < fib->stack) {
                keep = fib->ptr;
                mark(keep->o);
            }
        } else if(!(fib->ptr >= vm.staticHeap && fib->ptr < vm.staticHeap + vm.mf.classes)) {
            mark_owner_of_slot(fib->ptr);
        }
    }

    for(stack_item *item = fib->sp + 1; item < end; item++) {
        if(&item->obj != keep)
            item->obj.o = nullptr;
    }
}

static void mark_roots() {
    // the static fields of every class
    for(Int i = 0; i < vm.mf.classes; i++)
        mark(vm.staticHeap[i].o);

    mark(vm.memoryExcept.o);

    // the annotation lists of classes, fields and functions (interrupts/annotations.cpp)
    annotations_mark(mark);

    // permanent objects, and objects held by native libraries
    {
        std::lock_guard<std::mutex> guard(pin_mut);
        for(sharp_object *o : permanentObjects)
            mark(o);
        for(auto &pin : pins)
            mark(pin.first);
    }

    // threads
    {
        std::lock_guard<std::mutex> guard(registry_mut);
        for(sharp_thread *thread : threads) {
            mark(thread->currentThread.o);
            mark(thread->args.o);
            sni_mark_locals(thread, mark);      // objects a native function on this thread was given or made
        }
    }

    // fibers (running, waiting and not yet started ones alike)
    sched_visit_fibers(mark_fiber, nullptr);
}

// ---------------------------------------------------------------------------------
// 6. Sweeping
// ---------------------------------------------------------------------------------
//
// The sweep is the heap's (heap_sweep in memory/heap.cpp): page by page, from the bitmaps alone.
// A minor collection sweeps the pages threads allocated from since the last collection and the
// ones with aged objects - the only pages a young object can be in - and keeps the old objects
// and what it marked; a full one sweeps every page and keeps what it marked. What is left of the collector's work is
// the lock table: an object that dies takes its lock with it.

/** after the marking: did the object survive this collection? */
static bool survives(sharp_object *o) {
    // (a minor collection marked every young object it reached, and frees no old one; a full one marked everything it reached)
    return (minorCollection && o->is_old()) || page_of(o)->is_marked(o);
}

static heap_sweep_result swept;
// how long the collecting thread waited for the others to stop before this collection (-gclog says it: with many
// threads it can be most of what a collection costs the program, and the pause itself says nothing of it)
static long long stoppingMicros = 0;

// ---------------------------------------------------------------------------------
// 7. The safe point
// ---------------------------------------------------------------------------------

static uInt liveAfterLastFull = 0;      // bytes the last full collection left
static uInt liveAfterLast = 0;          // bytes of old objects the last collection of any kind left

/** one collection, minor or full. Runs with world_mut held and every other thread stopped. */
static void collect(bool full) {
    auto started = std::chrono::steady_clock::now();
    uInt bytesBefore = gc.managedBytes;
    minorCollection = !full;

    {
        // task_mutex: no fiber is created or freed while we look at fibers.
        // gc_lock: nothing else changes the lock table (the scheduler's monitor
        // thread frees dead fibers and their locks).
        // In this order: freeing a fiber takes task_mutex, then gc_lock.
        std::lock_guard<spinning_mutex> noFiberChanges(task_mutex);
        std::lock_guard<recursive_mutex> noHeapChanges(gc_lock);

        // the heap is the collector's until the sweep is done: threads that run no Sharp code
        // allocate behind its lock, and wait. The pages threads were allocating from are swept
        // like the rest; they take new ones afterwards.
        heap_collection_begins();
        {
            std::lock_guard<std::mutex> guard(registry_mut);
            for(sharp_thread *thread : threads) heap_drop_cache(&thread->heap);
        }

        pending.clear();

        mark_roots();

        if(full) {
            forget_remembered_set();
        } else {
            mark_from_remembered_set();
        }

        int markers = parallel_marking_wanted(full, liveAfterLast);
        if(full && oneThreadRequested.exchange(false)) markers = 1;     // gc.collect(false)
        if(markers > 1) mark_everything_reachable_in_parallel(markers);
        else mark_everything_reachable();

        if(!full) remember_what_refers_to_aged();

        forget_locks_of_dead_objects(survives);
        heap_sweep(full ? sweep_everything : ageing ? sweep_young_ageing : sweep_young, swept);
        heap_collection_ends();

        if(full) agedBefore = 0;        // (everything it reached is old: nothing to judge the next minor collection by)
        else decide_ageing(swept.agedBlocks, swept.agedLivedOn);       // (`ageing` is the NEXT minor collection's from here on)
    }

    release_bytes(swept.freedBytes);
    collections++;
    minorCollection = false;

    // what is alive now and old is what the next decision looks at (the aged objects are young still)
    uInt live = gc.managedBytes;
    liveAfterLast = live > swept.agedBytes ? live - swept.agedBytes : 0;
    if(full) liveAfterLastFull = live;

    auto micros = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - started).count();
    collectionsDone++;
    if(full) fullCollectionsDone++;
    lastPauseMicros.store((uInt)micros);
    totalPauseMicros += (uInt)micros;
    if((uInt)micros > longestPauseMicros.load()) longestPauseMicros.store((uInt)micros);

    if(logging) {
        // (blocks, not objects: what a page a thread took had free counts as freed too)
        fprintf(stderr, "[gc %llu %s] freed %llu blocks (%llu kb), %llu %s, %llu pages (%llu empty), %llu large objects, "
                        "heap %llu kb -> %llu kb, pause %lld us",
                (unsigned long long)collections, full ? "full" : "minor", (unsigned long long)swept.freedBlocks,
                (unsigned long long)(swept.freedBytes / 1024),
                (unsigned long long)swept.liveBlocks, full ? "blocks live" : "blocks live in the pages swept",
                (unsigned long long)swept.pages, (unsigned long long)swept.emptyPages,
                (unsigned long long)swept.largeObjects,
                (unsigned long long)(bytesBefore / 1024), (unsigned long long)(live / 1024),
                (long long)micros);
        if(!full) fprintf(stderr, ", %llu remembered slots, %llu objects aged (%llu kb aged now), %llu aged before lived on",
                          (unsigned long long)rememberedSlots, (unsigned long long)swept.agedBlocks,
                          (unsigned long long)(swept.agedBytes / 1024), (unsigned long long)swept.agedLivedOn);
        fprintf(stderr, ", stopping the threads %lld us", stoppingMicros);
        fprintf(stderr, "\n");
    }
    if(full && census > 0) heap_census(census);
}

/** is it time to look at the old objects too? (tracing_collector.h, GENERATIONS) */
static bool full_collection_is_due() {
    if(fullRequested.exchange(false)) return true;

    // under -gcstress: three minor collections, then a full one
    if(stressEvery > 0 && collections % 4 == 3) return true;

    // the old objects have grown to fullPercent of what the last full collection left
    uInt due = liveAfterLastFull / 100 * fullPercent;
    if(due < liveAfterLastFull + FULL_MIN_GROWTH) due = liveAfterLastFull + FULL_MIN_GROWTH;
    if(liveAfterLast >= due) return true;

    // the memory limit is near: a minor collection cannot give back what old garbage holds
    return gc.managedBytes + youngBudget >= tgc_ordinary_limit();
}

/** Runs with world_mut held and every other thread stopped. */
static void collect_now() {
    // the program asked for a minor collection and nobody asked for a full one: a minor one it is,
    // whatever the old objects have grown to
    bool youngOnly = youngRequested.exchange(false) && !fullRequested.load();
    bool full = !youngOnly && full_collection_is_due();
    collect(full);

    // "full" heap = the collection left less than 1/32 of the limit free for ordinary code
    uInt ordinary = tgc_ordinary_limit();
    uInt live = gc.managedBytes;
    if(!full && !youngOnly && live + gc.memoryLimit / 32 >= ordinary) {
        collect(true);      // the minor one was not enough: look at everything before giving up
        live = gc.managedBytes;
    }
    // (a minor one the program asked for says nothing about what a full one could free)
    bool heapFull = live + gc.memoryLimit / 32 >= ordinary;
    if(!youngOnly || !heapFull) lastCollectionLeftHeapFull.store(heapFull);

    // an out of memory is over when memory is back under the ordinary part: the reserve is whole again
    if(reserveOpen.load() && live < ordinary) reserveOpen.store(false);

    // when to collect next (see section 3)
    uInt next = youngBudget;
    if(live < ordinary && next > ordinary - live)
        next = ordinary - live;             // do not plan to run into the reserve
    if(next < MB_TO_BYTES(1)) next = MB_TO_BYTES(1);
    trigger.store(next);
    bytesSinceCollection.store(0);
    objectsSinceCollection.store(0);
}

/**
 * The running thread saw tsig_gc at a safe point. Either another thread is
 * collecting (then we simply wait until it is done) or we do it ourselves.
 */
void tgc_safepoint() {
    sharp_thread *self = thread_self;
    if(self == nullptr) return;

    set_gc_signal(self, false);

    // out of memory, and the program has a hook for it: the hook runs before this thread goes on
    if(hookPending.load() && self != hookThread.load())
        wait_for_memory_hook(self);

    // Safe first (rule b): if another thread is collecting it is waiting for exactly this flag.
    tgc_enter_safe(self);

    // ONE THREAD COLLECTS: the first to get world_mut. The others wait for the end of the collection
    // WITHOUT the lock, and go back to work the way without it (tgc_leave_safe, rule b). Taking the
    // lock one after the other only to find the collection over made a queue: with 16 threads
    // allocating, a collection every 100 microseconds, and two thirds of all their time was spent
    // waiting in that queue (gdb samples, 4 KB arrays: 1,118 ns a 4 KB at 16 threads, 82 at one).
    // (it goes back to work once A collection has ended since it came, or none is wanted: by then
    //  the others may already have asked for the next one, which it then meets at its next safe point)
    uInt seen = collectionsEnded.load();
    for(uInt round = 0; ; round++) {
        if(collectionsEnded.load() != seen || (!requested.load() && !collecting.load())) {
            // back the way without the lock (rule b) - and when the next collection has started
            // already, wait for that one here instead of in a queue on world_mut
            __atomic_store_n(&self->gcSafe, 0, __ATOMIC_SEQ_CST);
            if(!collecting.load(std::memory_order_seq_cst)) {
                SDB_THREAD_BACK(self)
                goto collected;
            }
            __atomic_store_n(&self->gcSafe, 1, __ATOMIC_SEQ_CST);
            seen = collectionsEnded.load();
            round = 0;
            continue;
        }
        if(world_mut.try_lock()) {
            std::lock_guard<std::mutex> world(world_mut, std::adopt_lock);
            __atomic_store_n(&self->gcSafe, 0, __ATOMIC_SEQ_CST);
            SDB_THREAD_BACK(self)           // (it left the region here, not through tgc_leave_safe)

            // Somebody else may have collected while we were on the way.
            if(!requested.load()) return;

            collecting.store(true, std::memory_order_seq_cst);      // (before any thread's gcSafe is looked at: rule c)
            auto asked = std::chrono::steady_clock::now();
            bool stopped = stop_the_world(self);
            stoppingMicros = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - asked).count();
            if(stopped)
                collect_now();

            requested.store(false);
            collecting.store(false, std::memory_order_seq_cst);
            {
                std::lock_guard<std::mutex> waiting(ended_mut);
                collectionsEnded++;
            }
            ended.notify_all();
            goto collected;
        }
        // another thread collects (a minor collection is a few microseconds): look again a few
        // times, then sleep until it says it is done (the timeout: nothing is missed for long)
        if(round < 200) std::this_thread::yield();
        else {
            std::unique_lock<std::mutex> waiting(ended_mut);
            ended.wait_for(waiting, std::chrono::milliseconds(1), [seen]{
                return collectionsEnded.load() != seen || (!requested.load() && !collecting.load());
            });
        }
    }
collected:

    // the world runs again: what the collection freed goes back to the system now, on this
    // thread, not inside the pause (memory/heap.h, heap_give_back_memory)
    heap_give_back_memory();
}
