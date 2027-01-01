//
// THE HEAP: where objects live (heap.cpp).
//
// Every object is one block of a 64 KB PAGE. A page holds blocks of ONE size - a SIZE CLASS - and
// says at its start how big they are, which of them are alive and which the collector reached:
//
//      a page (64 KB, starting at a multiple of 64 KB)
//      +--------------------------------------------------------------------------------------+
//      | header: block size, count, three bitmaps   | block 0 | block 1 | block 2 | ...       |
//      +--------------------------------------------------------------------------------------+
//
// So the page of an object is found by rounding its address down to 64 KB - no table, no search -
// and the number of its block by one multiply. An object larger than the largest class (8 KB) is
// a LARGE OBJECT, one block with the same header in front: a page of its own when it fits in one
// (up to about 63 KB - the page comes from the same empty pages as every other), else a region of
// its own from the system.
//
//      SIZE CLASSES (39)   16 24 32 ... 128 in steps of 8, then 4 to each doubling:
//                          160 192 224 256 | 320 384 448 512 | ... | 5120 6144 7168 8192
//
// ALLOCATING. Each thread takes a page per size class for itself and allocates from that page's
// free list with no lock (heap_cache, below; compiled code does the same: jit/x64/opcode/
// allocation.cpp). The list is linked a few KB at a time, not the whole page at once
// (heap_page::linked_up_to): a block is written as free just before it is used, while it is in
// the cache anyway, and only what is linked counts as in use. An empty list means: link more of
// the page, else take another page - one with free blocks of the class, else an empty one of any
// class, else a new one from the system.
//
// FREEING is the collector's (tracing_collector.cpp). It marks what it reaches in the pages'
// mark bitmaps and the sweep then works on the bitmaps alone, page by page: it never reads a
// dead object. A page with nothing alive goes to the EMPTY PAGES, which any size class reuses;
// the ones beyond a reserve are handed back to the operating system - after the collection, once
// the program runs again (heap_give_back_memory): that takes a system call per piece, and the
// pause should last as long as the live objects take to mark, not as long as the dead ones take
// to give back.
//
//      C++ comparison: what tcmalloc and mimalloc do for malloc, with a garbage collector
//      instead of free(): pages of one size class, a free list per thread.
//
// Nothing ever moves: an object keeps its address for its life.
//

#ifndef SHARP_HEAP_H
#define SHARP_HEAP_H

#include "../stdimports.h"
#include <cstddef>
#include <cstdint>
#include <atomic>

struct sharp_object;
struct sharp_class;

#define HEAP_PAGE_BYTES ((size_t) 64 * 1024)
#define SIZE_CLASSES 39
#define LARGEST_BLOCK 8192             // bigger than this: a large object (the owner's limit: never raised with 64 KB pages)
#define NOT_A_SIZE_CLASS (-1)          // the size class of a large object

/** the bytes of a block of size class c */
size_t size_class_bytes(int c);

extern uint8_t size_class_by_eighths[LARGEST_BLOCK / 8 + 1];   // the size class of (bytes + 7) / 8 (heap.cpp)

/** the size class an object of `bytes` (header included) is made in; NOT_A_SIZE_CLASS above LARGEST_BLOCK */
inline int size_class_of(size_t bytes) {
    if(bytes > LARGEST_BLOCK) return NOT_A_SIZE_CLASS;
    return size_class_by_eighths[(bytes + 7) >> 3];
}

/*
 * THE HEADER OF A PAGE. Three bitmaps follow it, one bit per block:
 *
 *      mark bits   reached by the collection that is running (0 between collections)
 *      live bits   the OLD objects of the page: a minor collection leaves them alone
 *      aged bits   young objects that survived one minor collection (tracing_collector.h,
 *                  GENERATIONS): not free - nothing is linked over them - and not old, the next
 *                  minor collection frees the ones it does not reach
 *
 * A block that is in none of them was free after the last collection, or has been allocated since
 * (a young object): only a page a thread took since then can have those (`taken`), and only in
 * front of `linked_up_to` - the blocks behind it have not been handed out since.
 */
struct heap_page {
    uint32_t block_size;        // the bytes of one block; a large object: the object's bytes
    uint32_t block_count;       // blocks in the page; 1 for a large object
    uint32_t first_block;       // where block 0 starts, counted from the start of the page
    uint32_t reciprocal;        // 2^32 / block_size, rounded up: the block of an address by a multiply (0 for a large object)
    uint32_t words;             // 64-bit words in each bitmap
    uint32_t live_count;        // blocks alive after the last collection, old and aged
    uint32_t aged_count;        // ... the aged ones of them
    uint32_t counted_blocks;    // blocks counted as in use in gc.managedBytes right now
    uint32_t given_back;        // blocks on free_list (a page handed back half used)
    uint32_t linked_up_to;      // the free blocks in front of this block were linked into a free list since the last collection
    int16_t  size_class;        // NOT_A_SIZE_CLASS for a large object
    uint8_t  place;             // where the page is (page_place in heap.cpp)
    uint8_t  taken;             // a minor collection sweeps it: a thread allocated from it since the last collection, or it has aged blocks
    uint32_t idle;              // a spare large region (heap.cpp): collections since it was put aside
    uint32_t touched;           // the bytes from the page's start written since the system gave it memory (what an empty page holds on to)
    size_t   mapped_bytes;      // a large object: the bytes of its region, this header included
    void    *free_list;         // a page handed back half used by a thread that ended; otherwise null
    struct heap_cache *owner;   // the thread cache that took it since the last collection (null: none, or the thread ended)
    uint64_t bits[1];           // the mark bits (`words` of them), then the live bits, then the aged bits

    /** the number of the block `address` is in (the address must be in a block of this page) */
    uint32_t index_of(const void *address) const {
        uint64_t offset = (uint64_t)((const char*) address - (const char*) this - first_block);
        return (uint32_t)((offset * reciprocal) >> 32);
    }
    char* block(uint32_t index) const { return (char*) this + first_block + (size_t) index * block_size; }

    uint64_t* mark_bits() { return bits; }
    uint64_t* live_bits() { return bits + words; }
    uint64_t* aged_bits() { return bits + 2 * words; }

    /** marks the block of `o`; true when it was not marked yet */
    bool mark(const void *o) {
        uint32_t i = index_of(o);
        uint64_t bit = (uint64_t) 1 << (i & 63), &word = bits[i >> 6];
        if(word & bit) return false;
        word |= bit;
        return true;
    }
    /** mark() for several marking threads at once: exactly one of them gets true for an object */
    bool mark_shared(const void *o) {
        uint32_t i = index_of(o);
        uint64_t bit = (uint64_t) 1 << (i & 63), *word = &bits[i >> 6];
        if(__atomic_load_n(word, __ATOMIC_RELAXED) & bit) return false;     // (reached before: no locked write)
        return !(__atomic_fetch_or(word, bit, __ATOMIC_RELAXED) & bit);
    }
    bool is_marked(const void *o) const {
        uint32_t i = index_of(o);
        return (bits[i >> 6] >> (i & 63)) & 1;
    }
    bool is_live(uint32_t index) const { return (bits[words + (index >> 6)] >> (index & 63)) & 1; }
    bool is_aged(uint32_t index) const { return (bits[2 * words + (index >> 6)] >> (index & 63)) & 1; }
    /** the block of `o` counts as aged before this collection: reached, it is old when the collection is over (heap.cpp, sweep_page) */
    void set_aged(const void *o) {
        uint32_t i = index_of(o);
        bits[2 * words + (i >> 6)] |= (uint64_t) 1 << (i & 63);
    }
};

/** the page of an object: its address rounded down to 64 KB */
inline heap_page* page_of(const void *o) {
    return (heap_page*)((uintptr_t) o & ~(uintptr_t)(HEAP_PAGE_BYTES - 1));
}

/*
 * WHAT A THREAD ALLOCATES FROM, without a lock: for each size class the free list of the page it
 * took for that class (the blocks are linked through their first word). In sharp_thread for a
 * thread that runs Sharp code - compiled code pops free_blocks[c] itself - and one more, behind a
 * lock, for every other thread (heap.cpp).
 */
#define OWN_PAGES 32                // a thread's own empty pages, kept for it: 2 MB (heap.cpp, OWN PAGES)

struct heap_cache {
    void *free_blocks[SIZE_CLASSES];
    heap_page *pages[SIZE_CLASSES];
    // (the fields below have no lock: only the thread itself, outside any safe state, and the collector
    //  while that thread is stopped touch them - heap.cpp, fill)
    heap_page *own[OWN_PAGES];      // pages this thread wrote that came back empty: the first it takes again, without a lock
    uint32_t ownCount;
    heap_page *ownTaken[OWN_PAGES]; // ... the ones it took since the last collection (the collector adds them to its list)
    uint32_t ownTakenCount;
    std::atomic<size_t> credit;     // bytes counted as in use for this thread already and not handed out yet (heap.cpp, CREDIT);
                                    // written by the thread alone, read by any thread that asks for the counts (tgc_unused_credit)
};

void init_struct(heap_cache *cache);

/**
 * A block for an object of `bytes` (header included), from the calling thread's pages. Its
 * contents are whatever was there: the caller writes the header and clears the rest - unless
 * `zeroed` comes back true (a large object in memory fresh from the system). Out of memory raises
 * out_of_memory_exception, unless `unsafe` (counted, never refused: tracing_collector.h, OUT OF MEMORY).
 */
void* heap_allocate(size_t bytes, bool &zeroed, bool unsafe = false);
/** ... the same for an object whose size class is known already (a class instance: sharp_class::size_class) */
void* heap_allocate_in_class(int sizeClass, bool unsafe = false);

/** A thread ends: the pages it allocates from are for the others now, their free blocks with them. */
void heap_give_back_cache(heap_cache *cache);


/** o counts as alive in its page from now on, like an old object (tgc_make_permanent) */
void heap_keep_alive(sharp_object *o);

// ---- the collector's side (tracing_collector.cpp). Every other thread is stopped.

/** a collection starts: the heap is the collector's until heap_collection_ends() */
void heap_collection_begins();
/** the thread will take new pages after the collection (its current ones are swept) */
void heap_drop_cache(heap_cache *cache);
/** the object whose block holds `address`, if it is an object that exists; null otherwise */
sharp_object* heap_object_containing(const void *address);

struct heap_sweep_result {
    uInt freedBlocks, freedBytes, liveBlocks;   // what the sweep found
    uInt agedBlocks, agedBytes;                 // ... of what is alive: aged, young still (a minor sweep)
    uInt agedLivedOn;                           // blocks that were aged before this collection and that it reached: old now
    uInt pages, emptyPages, largeObjects;       // what the heap is made of after it
};
/** which objects a collection frees when it did not reach them, and what becomes of the young ones it did reach */
enum sweep_kind {
    sweep_young,            // minor: young and aged objects; every one reached is old
    sweep_young_ageing,     // minor: young and aged objects; a young one reached is aged, an aged one old
    sweep_everything        // full: every object; every one reached is old
};
void heap_sweep(sweep_kind kind, heap_sweep_result &result);

/**
 * THE CENSUS (SHARP_GC=census): after a full collection, what the live objects are - per class for
 * instances, per element for arrays - with how many there are and the bytes their blocks take, the
 * largest first, on stderr. To find where a program's memory goes; the heap must hold still (the
 * collector calls it with every other thread stopped).
 */
void heap_census(int shown);
/** the heap is everybody's again (what goes back to the system is put aside for heap_give_back_memory) */
void heap_collection_ends();
/**
 * After a collection, once the world runs again (the thread that collected, tgc_safepoint): the
 * regions of large objects that died and the spare empty pages go back to the system now. No
 * lock of the heap is taken - another collection may already be running.
 */
void heap_give_back_memory();

/** the objects that exist, with the lock held (for the memory report of an out of memory) */
void heap_visit_objects(void (*visit)(sharp_object *o, void *data), void *data);

/** sharp_class::object_bytes and size_class of every class, worked out once when the program is loaded */
void work_out_object_sizes();

#endif //SHARP_HEAP_H
