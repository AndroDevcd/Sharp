//
// The heap: pages of one size class, large objects, the empty pages. Read heap.h first.
//
// In this order:
//      1. the size classes and the shape of a page of each
//      2. memory from the system (arenas of pages, large objects)
//      3. the heap's lists
//      4. allocating
//      5. the collector's side: finding an object by an address, the sweep, the empty pages
//

#include "heap.h"
#include "object_heap.h"
#include "garbage_collector.h"
#include "tracing_collector.h"
#include "../types/sharp_class.h"
#include "../virtual_machine.h"
#include "../error/vm_exception.h"
#include "../multitasking/thread/sharp_thread.h"
#include <algorithm>
#include <atomic>
#include <map>
#include <mutex>
#include <vector>
#include <unordered_map>
#include <string>
#include <cstdio>
#ifdef POSIX_
#include <sys/mman.h>
#endif

// ---------------------------------------------------------------------------------
// 1. The size classes
// ---------------------------------------------------------------------------------

static const uint32_t classBytes[SIZE_CLASSES] = {
    16, 24, 32, 40, 48, 56, 64, 72, 80, 88, 96, 104, 112, 120, 128,
    160, 192, 224, 256,
    320, 384, 448, 512,
    640, 768, 896, 1024,
    1280, 1536, 1792, 2048,
    2560, 3072, 3584, 4096,
    5120, 6144, 7168, 8192
};

/*
 * What a page of each class looks like: how many blocks, where the first one starts (behind the
 * header and its three bitmaps, at a multiple of 16), how many bitmap words. Worked out once.
 */
struct page_shape {
    uint32_t blockSize, blockCount, firstBlock, words, reciprocal;
};

static page_shape shapes[SIZE_CLASSES];
uint8_t size_class_by_eighths[LARGEST_BLOCK / 8 + 1];     // the size class of (bytes + 7) / 8 (size_class_of in heap.h)

static size_t header_bytes(uint32_t words) {
    size_t bytes = offsetof(heap_page, bits) + 3 * sizeof(uint64_t) * words;      // (mark, live and aged bits)
    return (bytes + 15) & ~(size_t) 15;
}

static bool work_out_shapes() {
    int c = 0;
    for(uint32_t eighths = 0; eighths <= LARGEST_BLOCK / 8; eighths++) {
        while(classBytes[c] < eighths * 8) c++;
        size_class_by_eighths[eighths] = (uint8_t) c;
    }
    for(c = 0; c < SIZE_CLASSES; c++) {
        page_shape &shape = shapes[c];
        shape.blockSize = classBytes[c];
        uint32_t most = (uint32_t)(HEAP_PAGE_BYTES / shape.blockSize);
        shape.words = (most + 63) / 64;
        shape.firstBlock = (uint32_t) header_bytes(shape.words);
        shape.blockCount = (uint32_t)((HEAP_PAGE_BYTES - shape.firstBlock) / shape.blockSize);
        // the bitmaps behind the header may leave fewer blocks than were planned for: then they
        // need fewer words too (the 16-byte class: 3995 blocks, 63 words, not 64). Every word is a
        // word of blocks that exist - link_free_blocks() and the sweep count on it.
        shape.words = (shape.blockCount + 63) / 64;
        shape.reciprocal = (uint32_t)(((uint64_t) 1 << 32) / shape.blockSize + (((uint64_t) 1 << 32) % shape.blockSize ? 1 : 0));
    }
    return true;
}
static bool shapesReady = work_out_shapes();

size_t size_class_bytes(int c) { return classBytes[c]; }

void work_out_object_sizes() {
    // an object's header has 24 bits for its class (class_id() in sharp_object.h)
    if(vm.mf.classes > (Int) OBJECT_CLASS_ID_MASK + 1)
        throw vm_exception("the program has " + to_string((long long) vm.mf.classes) + " classes; an object can name at most "
                           + to_string((long long) OBJECT_CLASS_ID_MASK + 1));
    // the length of an instance and of the statics is not in the object: it is its class's, by the class id in the header
    // (sharp_object::length()). Two small tables, worked out here once.
    uint32_t *instanceWords = new uint32_t[(size_t) vm.mf.classes + 1]();
    uint32_t *staticWords = new uint32_t[(size_t) vm.mf.classes + 1]();
    for(Int i = 0; i < vm.mf.classes; i++) {
        sharp_class *sc = vm.classes + i;
        // (its fields' words: build_number_slot_maps worked them out from the fields' offsets just before)
        // an instance is its header word and its fields: 8 bytes less than an array of the same bytes
        sc->object_bytes = (uint32_t)(sizeof(sharp_object) + sizeof(object) * (size_t)(sc->instanceWords > 0 ? sc->instanceWords : 0));
        sc->size_class = size_class_of(sc->object_bytes);
        instanceWords[i] = (uint32_t)(sc->instanceWords > 0 ? sc->instanceWords : 0);
        staticWords[i] = (uint32_t)(sc->staticWords > 0 ? sc->staticWords : 0);
    }
    class_instance_words = instanceWords;
    class_static_words = staticWords;
}

// ---------------------------------------------------------------------------------
// 2. Memory from the system
// ---------------------------------------------------------------------------------
//
// Pages come from ARENAS: a stretch of address space reserved in one go and handed out page by
// page (reserving costs nothing until a page is written to). A large object that does not fit
// in a page maps a region of its own and gives it back when it dies. Both start at a multiple of
// 64 KB, so page_of() finds the header by rounding down.

#define ARENA_BYTES (sizeof(void*) == 8 ? (size_t) 64 * 1024 * 1024 : (size_t) 16 * 1024 * 1024)

/** `bytes` of address space at a multiple of 64 KB, readable and writable, all of it zero; null when there is none */
static char* map_region(size_t bytes, bool commitAll) {
#ifdef WIN32_
    // (Windows hands out address space at multiples of 64 KB already)
    return (char*) VirtualAlloc(nullptr, bytes, commitAll ? (MEM_RESERVE | MEM_COMMIT) : MEM_RESERVE, PAGE_READWRITE);
#else
    (void) commitAll;
    size_t asked = bytes + HEAP_PAGE_BYTES;
    char *at = (char*) mmap(nullptr, asked, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if(at == (char*) MAP_FAILED) return nullptr;
    // give back what lies in front of the first multiple of 64 KB and behind the region
    char *start = (char*)(((uintptr_t) at + HEAP_PAGE_BYTES - 1) & ~(uintptr_t)(HEAP_PAGE_BYTES - 1));
    if(start > at) munmap(at, (size_t)(start - at));
    char *end = start + bytes, *mappedEnd = at + asked;
    if(mappedEnd > end) munmap(end, (size_t)(mappedEnd - end));
    return start;
#endif
}

static void unmap_region(char *start, size_t bytes) {
#ifdef WIN32_
    (void) bytes;
    VirtualFree(start, 0, MEM_RELEASE);
#else
    munmap(start, bytes);
#endif
}

/** a page of an arena is about to be used (Windows only reserved it) */
static bool commit_page(heap_page *page) {
#ifdef WIN32_
    return VirtualAlloc(page, HEAP_PAGE_BYTES, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
    (void) page;
    return true;
#endif
}

/*
 * Does a page whose memory went back to the system read as zero when it is used again? Windows
 * (decommit, then commit) and Linux (MADV_DONTNEED on private anonymous memory) promise it. Other
 * systems do not (macOS and the BSDs may keep what was there), and the call itself can fail: from
 * then on such a page is taken as holding old bytes, and whoever gets it clears what it uses.
 */
#if defined(WIN32_) || defined(__linux__)
static std::atomic<bool> releasedPagesReadAsZero{true};
#else
static std::atomic<bool> releasedPagesReadAsZero{false};
#endif

/** the memory of empty pages, one after the other in one arena, goes back to the system; the pages stay ours */
static void release_pages(heap_page *first, size_t bytes) {
#ifdef WIN32_
    if(!VirtualFree(first, bytes, MEM_DECOMMIT)) releasedPagesReadAsZero.store(false);
#else
    if(madvise(first, bytes, MADV_DONTNEED) != 0) releasedPagesReadAsZero.store(false);
#endif
}

// ---------------------------------------------------------------------------------
// 3. The heap's lists
// ---------------------------------------------------------------------------------

enum page_place : uint8_t {
    page_in_use,        // a thread allocates from it, or it has no free block: on no list
    page_partial,       // it has free blocks: on the list of its size class
    page_empty          // nothing in it: on the empty pages, ready for any class (or, when its arena
                        // says so, its memory went back to the system: arena::released)
};

// the empty pages a collection leaves are kept ready while what was written of them - the memory
// they hold on to (heap_page::touched) - comes to no more than this; the rest go back to the
// system. Bytes written, not pages: a page that held one array of 9 KB holds 9 KB of memory, not
// 64, and giving it back only to have the next such array fault its memory in afresh made each
// one cost ten times as much.
#define SPARE_EMPTY_BYTES (sizeof(void*) == 8 ? (size_t) 16 * 1024 * 1024 : (size_t) 8 * 1024 * 1024)
// ... and never less than the young memory (sharp -youngmem): that much is made again before the next
// collection, so pages given back beyond 16 MB were asked for again at once and their memory faulted in
// afresh - with 128 MB of young memory small objects cost twice as much to make as with 8.
static size_t spare_empty_bytes() {
    const size_t young = (size_t) tgc_young_budget();
    return young > SPARE_EMPTY_BYTES ? young : SPARE_EMPTY_BYTES;
}
// the regions of large objects that died, kept for the next ones; the rest go back. A list that
// doubles its array up to a million numbers leaves 9 MB, 4.5 MB, ... behind each time, and the
// arrays a list held when a minor collection ran die old, so a full collection frees several
// lists' worth at once: measured on lists of a million numbers made again and again, 32 MB still
// sent half of them back to the system to be faulted in afresh, 64 MB kept the time and the peak
// memory where they were with realloc.
#define SPARE_LARGE_BYTES (sizeof(void*) == 8 ? (size_t) 64 * 1024 * 1024 : (size_t) 16 * 1024 * 1024)
// ... and for how many collections a spare region no new one fitted is kept. Such regions often
// die together in a full collection and are wanted again only a few minor ones later (the next
// list that grows): with 3, the biggest went back one collection before they were asked for.
#define SPARE_LARGE_COLLECTIONS 8
// the partial pages of a class a thread leaves for its own empty pages (fill, PARTIAL PAGES FIRST): 1 MB a class
#define PARTIAL_PILE 16
// how much of a page a thread links into its free list at a time - and counts as in use
#define LINK_BYTES 4096
// CREDIT: what a thread counts as in use in one go, from the counters every thread shares (the young
// budget, gc.managedBytes), and then hands out a link at a time without touching them: counting each
// 4 KB link there made 16 threads fight over those cache lines (a link cost 266 cycles at 16 threads,
// 47 at one). What is left of it goes back at every collection (heap_drop_cache) and when the thread
// ends, so gc.managedBytes is never below what is handed out. 16 KB, not more: another thread's
// unused credit shows in what a program reads (gc.allocated_since_collection), and with 64 KB a
// test that allows a few 4 KB pieces saw 64 KB; 16 KB was as fast (measured 2026-12-14).
#define CREDIT_BYTES ((size_t) 16 * 1024)

// an arena: its start, how much of it is pages, and which of those pages gave their memory back
// to the system (kept here, not in the page: on Windows the header of such a page cannot be read)
struct arena { char *start; size_t used; std::vector<bool> released; };

// an empty page whose memory goes back to the system after the collection, and the start of its arena
struct page_to_release { heap_page *page; char *arenaStart; };

/*
 * THE HEAP'S LOCK spins a while before it gives up the processor. What it guards is short - a page
 * taken off a list, about 250 cycles - and threads that allocate take it often: a lock that put a
 * waiting thread to sleep made 16 such threads wait 4,000 to 5,700 cycles a page for each other
 * (measured 2026-12-14), and a thread waiting there is not at a safe point, so collections waited
 * too. The collector holds it for a whole collection, but only once every thread that allocates is
 * stopped: who waits that long is a thread that runs no Sharp code, and it yields.
 */
class heap_lock {
    std::atomic<bool> held{false};
public:
    bool try_lock() { return !held.load(std::memory_order_relaxed) && !held.exchange(true, std::memory_order_acquire); }
    void lock() {
        for(uint32_t spins = 0; !try_lock(); spins++) {
            if(spins < 2000) {
#if defined(__x86_64__) || defined(__i386__)
                __builtin_ia32_pause();
#elif defined(__aarch64__) || defined(__arm__)
                __asm__ __volatile__("yield");
#endif
            } else std::this_thread::yield();
        }
    }
    void unlock() { held.store(false, std::memory_order_release); }
};

struct heap_state {
    heap_lock mut;                                      // every list below up to `outside`; held by the collector for a whole collection
    std::vector<arena> arenas;                          // in the order of their addresses
    std::vector<heap_page*> partial[SIZE_CLASSES];      // pages with free blocks, the emptiest last (taken first)
    std::atomic<uint32_t> partialCount[SIZE_CLASSES];   // ... how many: read without the lock (fill, PARTIAL PAGES FIRST)
    std::vector<heap_page*> empty, released;            // empty pages: ready / given back to the system
    std::vector<heap_page*> taken;                      // pages threads took since the last collection
    std::vector<heap_page*> large;                      // the regions of large objects older than the running collection, by address
    std::vector<heap_page*> youngLarge;                 // ... and the ones made since the last collection
    std::multimap<size_t, heap_page*> spareLarge;       // regions of large objects that died, by their bytes, for new ones
    size_t spareLargeBytes = 0;
    heap_cache outside;                                 // the pages of threads that run no Sharp code (behind `mut`)

    // what goes back to the system once a collection is over (heap_give_back_memory). The
    // collector fills the first two (in this order: mut, then laterMut); the thread that
    // collected empties them without `mut` - a collection may be running again by then.
    std::mutex laterMut;
    std::vector<std::pair<char*, size_t>> unmapLater;   // regions of large objects: their start and bytes
    std::vector<page_to_release> releaseLater;          // empty pages (marked released in their arena already: nobody reads them)
    std::vector<heap_page*> releasedLater;              // ... whose memory went back: for new_page, like `released`
    std::atomic<bool> laterWork{false};
};

// (made once and never freed: a thread that ends while the program exits still gives its pages
//  back. `new heap_state()` starts every list and the outside cache empty.)
static heap_state &heap = *new heap_state();

/** partialCount follows heap.partial[c]; heap.mut held */
static void partial_changed(int c) { heap.partialCount[c].store((uint32_t) heap.partial[c].size(), std::memory_order_relaxed); }

/** the cache allocates from no page (its own empty pages stay) */
static void drop_lists(heap_cache *cache) {
    for(int c = 0; c < SIZE_CLASSES; c++) {
        cache->free_blocks[c] = nullptr;
        cache->pages[c] = nullptr;
    }
}

void init_struct(heap_cache *cache) {
    drop_lists(cache);
    cache->ownCount = 0;
    cache->ownTakenCount = 0;
    cache->credit.store(0, std::memory_order_relaxed);
}

/** what is left of a thread's credit is no longer counted as in use */
static void return_credit(heap_cache *cache) {
    size_t left = cache->credit.load(std::memory_order_relaxed);
    if(left != 0) release_bytes(left);
    cache->credit.store(0, std::memory_order_relaxed);
}

/**
 * `bytes` handed to a cache's free list are counted as in use: from the thread's credit (CREDIT_BYTES at
 * a time from the shared counters), or - for the heap's own cache, which threads that run no Sharp code
 * use behind the lock - from the shared counters directly. False: out of memory, nothing counted.
 */
static bool count_as_in_use(heap_cache *cache, size_t bytes, bool unsafe) {
    // (relaxed loads and stores: plain moves - only this thread writes its credit; others only read it)
    size_t credit = cache->credit.load(std::memory_order_relaxed);
    if(credit >= bytes) {
        cache->credit.store(credit - bytes, std::memory_order_relaxed);
        return true;
    }
    if(unsafe || cache == &heap.outside) return reserve_bytes_if_room(bytes, unsafe);
    size_t wanted = bytes - credit;
    size_t more = wanted > CREDIT_BYTES ? wanted : CREDIT_BYTES;
    // (near the memory limit only what is wanted: out of memory comes exactly where it did without credit)
    if(gc.managedBytes.load(std::memory_order_relaxed) + more + CREDIT_BYTES >= gc.memoryLimit) more = wanted;
    if(!reserve_bytes_if_room(more, false)) return false;
    cache->credit.store(credit + more - bytes, std::memory_order_relaxed);
    return true;
}

/** the page header written for size class c: nothing alive, nothing marked */
static void shape_page(heap_page *page, int c) {
    const page_shape &shape = shapes[c];
    page->block_size = shape.blockSize;
    page->block_count = shape.blockCount;
    page->first_block = shape.firstBlock;
    page->reciprocal = shape.reciprocal;
    page->words = shape.words;
    page->live_count = 0;
    page->aged_count = 0;
    page->counted_blocks = 0;
    page->given_back = 0;
    page->linked_up_to = 0;
    page->size_class = (int16_t) c;
    page->place = page_in_use;
    page->taken = 0;
    page->idle = 0;
    page->mapped_bytes = HEAP_PAGE_BYTES;
    page->free_list = nullptr;
    page->owner = nullptr;
    memset(page->bits, 0, 3 * sizeof(uint64_t) * shape.words);
    if(page->touched < shape.firstBlock) page->touched = shape.firstBlock;
}

/** the arena a page of it is in */
static arena& arena_of(const void *at) {
    auto after = std::upper_bound(heap.arenas.begin(), heap.arenas.end(), (const char*) at,
            [](const char *a, const arena &b) { return a < b.start; });
    return *(after - 1);
}
static size_t number_in(const arena &in, const heap_page *page) { return (size_t)((const char*) page - in.start) / HEAP_PAGE_BYTES; }
static void set_released(heap_page *page, bool released) { arena &in = arena_of(page); in.released[number_in(in, page)] = released; }

/** every page of every arena, except those whose memory went back to the system */
template<class F> static void each_page(F visit) {
    for(arena &in : heap.arenas)
        for(size_t i = 0; i < in.used / HEAP_PAGE_BYTES; i++)
            if(!in.released[i]) visit((heap_page*)(in.start + i * HEAP_PAGE_BYTES));
}

/** a page whose memory went back to the system after a collection (heap_give_back_memory); null when there is none */
static heap_page* released_later_page() {
    std::lock_guard<std::mutex> guard(heap.laterMut);
    if(heap.releasedLater.empty()) return nullptr;
    heap_page *page = heap.releasedLater.back();
    heap.releasedLater.pop_back();
    return page;
}

/**
 * A page no one uses: an empty one, one whose memory went back to the system, or a new one.
 * `fresh`: its memory is all zero (not an empty page with dead objects in it).
 */
static heap_page* new_page(bool &fresh) {
    heap_page *page = nullptr;
    fresh = true;
    if(!heap.empty.empty()) {
        page = heap.empty.back();
        heap.empty.pop_back();
        fresh = false;
    } else if(!heap.released.empty() || (page = released_later_page()) != nullptr) {
        if(page == nullptr) {
            page = heap.released.back();
            heap.released.pop_back();
        }
        if(!commit_page(page)) {
            heap.released.push_back(page);
            return nullptr;
        }
        set_released(page, false);
        fresh = releasedPagesReadAsZero.load();
    } else {
        // (only the newest arena has room - the others were used up - but the system may have put
        //  it anywhere among them)
        arena *room = nullptr;
        for(arena &a : heap.arenas) if(a.used + HEAP_PAGE_BYTES <= ARENA_BYTES) { room = &a; break; }
        if(room == nullptr) {
            char *start = map_region(ARENA_BYTES, false);
            if(start == nullptr) return nullptr;
            arena made = { start, 0, std::vector<bool>(ARENA_BYTES / HEAP_PAGE_BYTES, false) };
            auto at = heap.arenas.insert(std::upper_bound(heap.arenas.begin(), heap.arenas.end(), made,
                    [](const arena &a, const arena &b) { return a.start < b.start; }), made);
            room = &*at;
        }
        page = (heap_page*)(room->start + room->used);
        if(!commit_page(page)) return nullptr;
        room->used += HEAP_PAGE_BYTES;
    }
    if(fresh) page->touched = 0;     // (the header written next is all of it that is written so far)
    return page;
}

/**
 * The next free blocks of a page, from its live and aged bits: at most `most` of the blocks not alive from
 * page->linked_up_to on, linked in the order of their addresses (new objects then fill the page
 * from one end to the other), each marked free. `stoppedAt`: the first block not looked at.
 *
 * Linking a whole page at once wrote every one of its blocks - up to 3995 of them, 64 KB - before
 * the first object was made, and each was written again when it was used: 7% of all the work of
 * binarytrees went there. A few KB at a time, a block is written just before it is used, while
 * it is in the cache anyway.
 */
static void* link_free_blocks(heap_page *page, uint32_t most, uint32_t &count, uint32_t &stoppedAt) {
    void *first = nullptr;
    char *last = nullptr;
    count = 0;
    const uint64_t *live = page->live_bits(), *aged = page->aged_bits();
    uint32_t i = page->linked_up_to, end = page->block_count;
    while(i < end && count < most) {
        uint32_t w = i >> 6, wordEnd = (w + 1) * 64;
        uint64_t freeBits = ~(live[w] | aged[w]) & (~(uint64_t) 0 << (i & 63));
        if(wordEnd > end) {             // (the last word: no bits for blocks that do not exist)
            freeBits &= ((uint64_t) 1 << (end & 63)) - 1;
            wordEnd = end;
        }
        i = wordEnd;
        if(freeBits == 0) continue;

        // the usual case - a fresh or emptied page: the free blocks of the word are one run, one
        // block after the other, and are linked without looking for each one's bit
        uint64_t lowest = freeBits & (~freeBits + 1);
        if(((freeBits + lowest) & freeBits) == 0) {
            uint32_t from = w * 64 + (uint32_t) __builtin_ctzll(freeBits);
            uint32_t run = (uint32_t) __builtin_popcountll(freeBits);
            if(run > most - count) {
                run = most - count;
                i = from + run;             // (the rest of the run is for next time)
            }
            char *block = page->block(from);
            if(last == nullptr) { first = block; last = block; block += page->block_size; run--; count++; }
            for(; run > 0; run--, count++, block += page->block_size) {
                object_heap::make_free(last, block);
                last = block;
            }
            continue;
        }

        for(; freeBits != 0; freeBits &= freeBits - 1) {
            uint32_t index = w * 64 + (uint32_t) __builtin_ctzll(freeBits);
            if(count == most) { i = index; break; }
            char *block = page->block(index);
            if(last == nullptr) first = block; else object_heap::make_free(last, block);
            last = block;
            count++;
        }
    }
    if(last != nullptr) object_heap::make_free(last, nullptr);
    stoppedAt = i;
    return first;
}

// ---------------------------------------------------------------------------------
// 4. Allocating
// ---------------------------------------------------------------------------------

/**
 * More of the free blocks of `page` - the cache's page of class c - onto the cache's empty list:
 * LINK_BYTES of them, from where linking stopped last time, counted as in use from now on (that
 * is how the collector learns what is allocated: by the blocks handed to a thread, not object by
 * object; the sweep gives back what died).
 *
 * Counting a few KB at a time, not a page, matters for threads: every collection takes every
 * thread's pages away, and a thread that then made one object of each of 20 sizes counted 20
 * pages - 1.3 MB of an 8 MB young budget - that nobody had asked for. 16 threads made twice the
 * collections the work needed.
 *
 * False: nothing left behind where linking stopped, or `outOfMemory` (nothing linked or counted;
 * the caller throws).
 *
 * THE BLOCKS BEHIND THESE ARE ASKED FOR ALREADY (fetch_ahead): they are linked - written for the
 * first time since they were last used - when this list is used up, a microsecond or so from
 * now, and by then the processor has their memory in its cache. Without it every link waited for
 * that memory: a fifth of the time of a program that does little but make objects.
 */
static inline void fetch_ahead(const char *from, const char *end) {
    for(; from < end; from += 64) __builtin_prefetch(from, 1);
}

static bool link_more(heap_cache *cache, int c, heap_page *page, bool unsafe, bool &outOfMemory) {
    uint32_t most = LINK_BYTES / page->block_size;
    if(most == 0) most = 1;
    uint32_t count, stoppedAt;
    void *list = link_free_blocks(page, most, count, stoppedAt);
    if(count == 0) {
        page->linked_up_to = page->block_count;
        return false;
    }
    // (out of memory: the blocks just marked free stay behind where linking stopped - free, and
    //  linked again by whoever comes next)
    if(!count_as_in_use(cache, (size_t) count * page->block_size, unsafe)) {
        outOfMemory = true;
        return false;
    }
    page->linked_up_to = stoppedAt;
    page->counted_blocks += count;
    uint32_t written = page->first_block + stoppedAt * page->block_size;
    if(page->touched < written) page->touched = written;
    cache->free_blocks[c] = list;

    // (one lot ahead. Two lots ahead was measured and was slower: it is more than the processor keeps at hand.)
    const char *next = (const char*) page + written, *end = (const char*) page + HEAP_PAGE_BYTES;
    fetch_ahead(next, next + LINK_BYTES < end ? next + LINK_BYTES : end);
    return true;
}

/**
 * The cache needs another page for class c: one with free blocks of the class, else an empty one
 * of any class, else a new one. With heap.mut held. A page a thread handed back half used comes
 * with its free list, which is counted as in use again here; the rest of a page is linked by
 * link_more.
 *
 * Null: out of memory, and the caller throws - after letting go of heap.mut, because making the
 * exception makes objects.
 */
static heap_page* take_page(heap_cache *cache, int c, bool unsafe) {
    heap_page *page;
    if(!heap.partial[c].empty()) {
        page = heap.partial[c].back();
        heap.partial[c].pop_back();
        partial_changed(c);
    } else {
        bool fresh;
        page = new_page(fresh);
        if(page == nullptr) return nullptr;       // the system has no memory left
        shape_page(page, c);
    }

    if(page->free_list != nullptr) {        // handed back half used by a thread that ended
        if(!count_as_in_use(cache, (size_t) page->given_back * page->block_size, unsafe)) {
            // out of memory: the page is for somebody else later, with its list
            page->place = page_partial;
            heap.partial[c].push_back(page);
            partial_changed(c);
            return nullptr;
        }
        page->counted_blocks += page->given_back;
        cache->free_blocks[c] = page->free_list;
        page->free_list = nullptr;
        page->given_back = 0;
    }

    page->place = page_in_use;
    if(!page->taken) {
        page->taken = 1;
        heap.taken.push_back(page);
    }
    page->owner = cache == &heap.outside ? nullptr : cache;
    cache->pages[c] = page;
    return page;
}

/**
 * OWN PAGES, the way without the lock: one of the thread's own empty pages becomes its page of class
 * c. Nobody else touches a thread's own pages - the sweep fills `own` while every thread is stopped,
 * and moves `ownTaken` onto heap.taken then (heap_drop_cache) - so heap.mut is not needed. Taking every
 * page behind that one lock made 16 threads that allocate wait 5,744 cycles a page for it (28 for one
 * thread), and a thread waiting for it holds up every collection too: it is not at a safe point.
 */
static void take_own_page(heap_cache *cache, int c) {
    heap_page *page = cache->own[--cache->ownCount];
    shape_page(page, c);
    page->taken = 1;
    page->owner = cache;
    cache->ownTaken[cache->ownTakenCount++] = page;
    cache->pages[c] = page;
}

/**
 * The cache's list for class c is empty: link more of its page, or take another one. `locked`:
 * heap.mut is held already (the cache of the threads that run no Sharp code). False: out of
 * memory.
 *
 * NEVER WHILE A COLLECTION RUNS. A thread's own cache (`locked` false) is only safe to use while
 * the thread is not in a safe state (gcSafe == 0, which heap_allocate_in_class checks): its own
 * pages, its credit and the pages it is linking are touched here without any lock, and the
 * collector touches the same things (heap_drop_cache, the sweep) only once every such thread is
 * stopped. So nothing between here and the use of the block may be a safe point or enter a safe
 * region - no tgc_safepoint, no gc_safe_region, no call that waits for another thread.
 */
static bool fill(heap_cache *cache, int c, bool unsafe, bool locked) {
    for(;;) {
        heap_page *page = cache->pages[c];
        if(page != nullptr && page->linked_up_to < page->block_count) {
            bool outOfMemory = false;
            if(link_more(cache, c, page, unsafe, outOfMemory)) return true;
            if(outOfMemory) return false;
        }
        // (each time round one page fewer is left to look at, or a new one is made: this ends)
        // PARTIAL PAGES FIRST when they pile up: past PARTIAL_PILE pages of this class with free blocks, one of
        // them before one of the thread's own empty pages. With own pages always first nobody took the partial
        // pages, and a class found none of its own and took new pages from the system (heap_sweep, A THREAD KEEPS
        // THE PAGE IT WAS FILLING, says what that cost). A few partial pages are the usual turnover: the own page,
        // taken without the lock, stays first for them.
        if(!locked && cache->ownCount != 0 && cache->ownTakenCount < OWN_PAGES
           && heap.partialCount[c].load(std::memory_order_relaxed) <= PARTIAL_PILE) {
            take_own_page(cache, c);
            continue;
        }
        if(locked) page = take_page(cache, c, unsafe);
        else {
            std::lock_guard<heap_lock> guard(heap.mut);
            page = take_page(cache, c, unsafe);
        }
        if(page == nullptr) return false;
        if(cache->free_blocks[c] != nullptr) return true;     // a page handed back with its list
    }
}

/*
 * A LARGE OBJECT: one block with the page header in front, in
 *
 *      a page of its own   when header and object fit in 64 KB. The page is one of the empty
 *                          pages every size class takes from, and goes back to them when the
 *                          object dies: the next large object, or any small ones, use it again
 *                          with no system call and no fresh memory. Lists and string builders
 *                          that double their arrays pass through these sizes all the time.
 *      a region of its own anything larger: memory from the system, given back when it dies -
 *                          or kept for the next one (below).
 *
 * The region of one that died is kept for the next (up to SPARE_LARGE_BYTES of them) and used
 * again for one that fits it with at most half of it to spare. A program that makes a large
 * array again and again - a 100 KB buffer per line of input - would otherwise ask the system for
 * memory and give it back every time, and have every page of it zeroed afresh: measured, base64
 * of kostya's benchmarks took twice as long that way. A page or region used again is not zero:
 * `zeroed` says which it is.
 */
static heap_page* spare_region_for(size_t mapped) {
    // (the smallest that fits: the spares are kept by their bytes)
    auto fits = heap.spareLarge.lower_bound(mapped);
    if(fits == heap.spareLarge.end() || fits->first - mapped > mapped / 2) return nullptr;
    heap_page *page = fits->second;
    heap.spareLargeBytes -= fits->first;
    heap.spareLarge.erase(fits);
    return page;
}

/** the page header of a large object of `bytes` (block_size: the bytes it counts as in use) */
static void shape_large(heap_page *page, size_t blockBytes, size_t front, size_t mapped) {
    page->block_size = (uint32_t)(blockBytes < 0xFFFFFFFFu ? blockBytes : 0xFFFFFFFFu);
    page->block_count = 1;
    page->first_block = (uint32_t) front;
    page->reciprocal = 0;           // (every address of it is in block 0)
    page->words = 1;
    page->live_count = 0;
    page->aged_count = 0;
    page->counted_blocks = 1;
    page->given_back = 0;
    page->linked_up_to = 1;         // (its one block is handed out: an object from now on)
    page->size_class = NOT_A_SIZE_CLASS;
    page->place = page_in_use;
    page->taken = 0;
    page->idle = 0;
    page->mapped_bytes = mapped;
    page->free_list = nullptr;
    page->owner = nullptr;
    page->bits[0] = page->bits[1] = page->bits[2] = 0;
}

static void* allocate_large(size_t bytes, bool unsafe, bool &zeroed) {
    size_t front = header_bytes(1);
    if(bytes > SIZE_MAX - front - HEAP_PAGE_BYTES) {        // (a size that wraps around)
        next_out_of_memory_can_be_caught();     // (no machine could hold it: the program may catch it)
        throw vm_exception(vm.out_of_memory_except, "out of memory");
    }

    if(front + bytes <= HEAP_PAGE_BYTES) {
        // a page of its own. It counts as what it holds (in 16 bytes), not the whole page: what
        // the page has beyond the object is never written to, and the system never gives it memory.
        size_t counted = (bytes + 15) & ~(size_t) 15;
        if(!reserve_bytes_if_room(counted, unsafe)) throw vm_exception(vm.out_of_memory_except, "out of memory");
        heap_page *page;
        bool fresh = false;
        {
            std::lock_guard<heap_lock> guard(heap.mut);
            page = new_page(fresh);
            if(page != nullptr) {
                shape_large(page, counted, front, HEAP_PAGE_BYTES);
                if(page->touched < front + counted) page->touched = (uint32_t)(front + counted);
                page->taken = 1;        // (a minor collection sweeps it: it is young)
                heap.taken.push_back(page);
            }
        }
        if(page == nullptr) {
            release_bytes(counted);
            throw vm_exception(vm.out_of_memory_except, "out of memory");
        }
        zeroed = fresh;
        return page->block(0);
    }

    size_t mapped = (front + bytes + 4095) & ~(size_t) 4095;
    if(!reserve_bytes_if_room(mapped, unsafe)) throw vm_exception(vm.out_of_memory_except, "out of memory");

    heap_page *reused;
    {
        std::lock_guard<heap_lock> guard(heap.mut);
        reused = spare_region_for(mapped);
        if(reused != nullptr) {
            shape_large(reused, bytes, front, reused->mapped_bytes);
            heap.youngLarge.push_back(reused);
        }
    }
    if(reused != nullptr) {
        // (a spare a little larger than asked for counts as all of it: the sweep gives back all of it)
        if(reused->mapped_bytes > mapped) reserve_bytes_if_room(reused->mapped_bytes - mapped, true);
        zeroed = false;
        return reused->block(0);
    }

    char *region = map_region(mapped, true);
    if(region == nullptr) {
        release_bytes(mapped);
        throw vm_exception(vm.out_of_memory_except, "out of memory");
    }
    heap_page *page = (heap_page*) region;
    shape_large(page, bytes, front, mapped);
    {
        std::lock_guard<heap_lock> guard(heap.mut);
        heap.youngLarge.push_back(page);
    }
    zeroed = true;
    return page->block(0);
}

static inline void* pop(heap_cache *cache, int c) {
    void *block = cache->free_blocks[c];
    cache->free_blocks[c] = object_heap::next_free(block);
    return block;
}

void* heap_allocate_in_class(int c, bool unsafe) {
    // a thread that runs Sharp code: its own pages, no lock (heap.h, ALLOCATING) - and only while it
    // is not in a safe state, when no collection can be running (fill, NEVER WHILE A COLLECTION RUNS)
    sharp_thread *self = thread_self;
    if(self != nullptr && self->gcSafe == 0) {
        if(self->heap.free_blocks[c] == nullptr && !fill(&self->heap, c, unsafe, false))
            throw vm_exception(vm.out_of_memory_except, "out of memory");
        return pop(&self->heap, c);
    }

    // any other thread: the heap's own pages, behind the lock (a collection may be running)
    {
        std::lock_guard<heap_lock> guard(heap.mut);
        if(heap.outside.free_blocks[c] != nullptr || fill(&heap.outside, c, unsafe, true))
            return pop(&heap.outside, c);
    }
    throw vm_exception(vm.out_of_memory_except, "out of memory");
}

void* heap_allocate(size_t bytes, bool &zeroed, bool unsafe) {
    int c = size_class_of(bytes);
    if(c == NOT_A_SIZE_CLASS) {
        return allocate_large(bytes, unsafe, zeroed);
    }
    zeroed = false;
    return heap_allocate_in_class(c, unsafe);
}

/** the blocks a cache has left, back to their pages; heap.mut held */
static void give_back(heap_cache *cache) {
    for(int c = 0; c < SIZE_CLASSES; c++) {
        heap_page *page = cache->pages[c];
        void *list = cache->free_blocks[c];
        cache->pages[c] = nullptr;
        cache->free_blocks[c] = nullptr;
        // (a page with nothing linked and nothing left to link is full: no list wants it)
        if(page == nullptr || (list == nullptr && page->linked_up_to >= page->block_count)) continue;

        uint32_t count = 0;
        for(void *block = list; block != nullptr; block = object_heap::next_free(block)) count++;
        // no longer counted as in use; whoever takes the page next counts them again, and links
        // the rest of the page from where this thread stopped
        release_bytes((size_t) count * page->block_size);
        page->counted_blocks -= count;
        page->free_list = list;
        page->given_back = count;
        page->place = page_partial;
        heap.partial[c].push_back(page);
        partial_changed(c);
    }
}

/** the own pages a thread took since the last collection join heap.taken, where the sweep looks; heap.mut held */
static void list_own_taken(heap_cache *cache) {
    heap.taken.insert(heap.taken.end(), cache->ownTaken, cache->ownTaken + cache->ownTakenCount);
    cache->ownTakenCount = 0;
}

void heap_give_back_cache(heap_cache *cache) {
    std::lock_guard<heap_lock> guard(heap.mut);
    list_own_taken(cache);
    give_back(cache);
    return_credit(cache);
    // its own empty pages are everybody's now, and no page names it as its owner any more
    for(uint32_t i = 0; i < cache->ownCount; i++) heap.empty.push_back(cache->own[i]);
    cache->ownCount = 0;
    for(heap_page *page : heap.taken) if(page->owner == cache) page->owner = nullptr;
}

void heap_keep_alive(sharp_object *o) {
    // (a permanent object made young: a minor collection does not mark it - it is "old" - so its
    //  page has to know it is alive)
    std::lock_guard<heap_lock> guard(heap.mut);
    heap_page *page = page_of(o);
    uint32_t i = page->index_of(o);
    page->live_bits()[i >> 6] |= (uint64_t) 1 << (i & 63);
}

// ---------------------------------------------------------------------------------
// 5. The collector's side
// ---------------------------------------------------------------------------------

void heap_collection_begins() {
    heap.mut.lock();
    // what threads that run no Sharp code were allocating from is swept like everything else
    init_struct(&heap.outside);

    // the regions of large objects made since the last collection join the others, in the order
    // of their addresses, for heap_object_containing (one sort per collection, not an insert into
    // the middle of a list per object). youngLarge keeps them too: what a minor sweep looks at.
    if(!heap.youngLarge.empty()) {
        std::vector<heap_page*> young(heap.youngLarge);
        std::sort(young.begin(), young.end());
        size_t old = heap.large.size();
        heap.large.insert(heap.large.end(), young.begin(), young.end());
        std::inplace_merge(heap.large.begin(), heap.large.begin() + (long) old, heap.large.end());
    }

    // the pages whose memory went back after the last collection are released pages like the others
    std::lock_guard<std::mutex> guard(heap.laterMut);
    heap.released.insert(heap.released.end(), heap.releasedLater.begin(), heap.releasedLater.end());
    heap.releasedLater.clear();
}

void heap_drop_cache(heap_cache *cache) {
    // (the blocks left on its lists are not alive: the sweep finds them free again)
    list_own_taken(cache);
    return_credit(cache);
    drop_lists(cache);
    // own pages it did not take again since the last collection are everybody's: a thread keeps
    // only what it emptied in the cycle that just ended (the sweep gives those to it next), so an
    // idle thread holds none, and those pages can go back to the system like other empty ones
    for(uint32_t i = 0; i < cache->ownCount; i++) heap.empty.push_back(cache->own[i]);
    cache->ownCount = 0;
}

/** does block i of the page hold an object? */
static bool holds_object(heap_page *page, uint32_t i) {
    if(page->is_live(i) || page->is_aged(i)) return true;
    // not alive after the last collection: an object made since, if a thread took the page since
    // and the block was handed out - linked, and not on a free list now
    return page->taken && i < page->linked_up_to && !object_heap::is_free(page->block(i));
}

sharp_object* heap_object_containing(const void *address) {
    const char *at = (const char*) address;

    // a page of an arena
    auto arenaAfter = std::upper_bound(heap.arenas.begin(), heap.arenas.end(), at,
            [](const char *a, const arena &b) { return a < b.start; });
    if(arenaAfter != heap.arenas.begin()) {
        const arena &in = *(arenaAfter - 1);
        if(at < in.start + in.used) {
            heap_page *page = page_of(at);
            if(in.released[number_in(in, page)] || page->place == page_empty) return nullptr;
            if((size_t)(at - (char*) page) < page->first_block) return nullptr;
            uint32_t i = page->index_of(at);
            if(i >= page->block_count || !holds_object(page, i)) return nullptr;
            return (sharp_object*) page->block(i);
        }
    }

    // a large object in a region of its own
    auto largeAfter = std::upper_bound(heap.large.begin(), heap.large.end(), (heap_page*) at,
            [](heap_page *a, heap_page *b) { return a < b; });
    if(largeAfter != heap.large.begin()) {
        heap_page *page = *(largeAfter - 1);
        if(at >= (char*) page + page->first_block && at < (char*) page + page->mapped_bytes)
            return (sharp_object*) page->block(0);
    }
    return nullptr;
}

/*
 * A page after a collection, from its bitmaps alone; what died is no longer counted. What stays:
 *
 *      sweep_everything        reached                                 -> live
 *      sweep_young             live before, or reached                 -> live
 *      sweep_young_ageing      live before, or reached and aged before -> live
 *                              reached and not aged before             -> aged
 *
 * An aged block that was not reached is free in all three. A large object's page has no aged
 * blocks: the object is old the first time it survives. A page without aged blocks in a collection
 * that does not age is the two bitmaps it always was: the aged bits are not read.
 */
static void sweep_page(heap_page *page, sweep_kind kind, heap_sweep_result &result) {
    uint64_t *mark = page->mark_bits(), *live = page->live_bits(), *aged = page->aged_bits();
    uint32_t alive = 0, agedNow = 0, livedOn = 0;
    if(kind == sweep_young_ageing && page->size_class != NOT_A_SIZE_CLASS) {
        for(uint32_t w = 0; w < page->words; w++) {
            uint64_t reached = mark[w], before = aged[w];
            live[w] |= reached & before;
            aged[w] = reached & ~before;
            mark[w] = 0;
            livedOn += (uint32_t) __builtin_popcountll(reached & before);
            agedNow += (uint32_t) __builtin_popcountll(aged[w]);
            alive += (uint32_t) __builtin_popcountll(live[w] | aged[w]);
        }
    } else if(page->aged_count != 0) {
        for(uint32_t w = 0; w < page->words; w++) {
            uint64_t now = kind == sweep_everything ? mark[w] : (live[w] | mark[w]);
            livedOn += (uint32_t) __builtin_popcountll(mark[w] & aged[w]);
            live[w] = now;
            aged[w] = 0;
            mark[w] = 0;
            alive += (uint32_t) __builtin_popcountll(now);
        }
    } else {
        for(uint32_t w = 0; w < page->words; w++) {
            uint64_t now = kind == sweep_everything ? mark[w] : (live[w] | mark[w]);
            live[w] = now;
            mark[w] = 0;
            alive += (uint32_t) __builtin_popcountll(now);
        }
    }
    page->aged_count = agedNow;
    result.agedBlocks += agedNow;
    result.agedBytes += (uInt) agedNow * page->block_size;
    result.agedLivedOn += livedOn;

    uint32_t freed = page->counted_blocks > alive ? page->counted_blocks - alive : 0;
    result.freedBytes += (uInt) freed * page->block_size;
    result.freedBlocks += freed;
    result.liveBlocks += alive;
    page->counted_blocks = alive;
    page->live_count = alive;
    page->free_list = nullptr;      // (a half used page handed back: its list is made again from the bits)
    page->given_back = 0;
    page->taken = 0;
    // (a large object's page: nothing to link - alive, or empty and shaped again when it is used)
    page->linked_up_to = page->size_class == NOT_A_SIZE_CLASS ? 1 : 0;
}

/**
 * A page with nothing alive in it. OWN PAGES: when a thread wrote it since the last collection and
 * keeps fewer than OWN_PAGES, it goes back to that thread - the first page it takes again. What the
 * thread wrote is still in its own cache, and new objects there cost a fraction of new objects in
 * pages another thread wrote, or nobody did for a while: 16 threads that each took whatever empty
 * page came next went through 27 MB of pages, more than the processor's cache, and each 4 KB of new
 * objects cost ten times what it costs one thread (measured 2026-12-14).
 */
static void to_empty_pages(heap_page *page) {
    page->place = page_empty;
    heap_cache *owner = page->owner;
    page->owner = nullptr;
    if(owner != nullptr && owner->ownCount < OWN_PAGES) owner->own[owner->ownCount++] = page;
    else heap.empty.push_back(page);
}

static void sweep_large(heap_page *page, bool full, heap_sweep_result &result, std::vector<heap_page*> &dead) {
    bool alive = (page->bits[0] & 1) || (!full && (page->bits[1] & 1));
    page->bits[0] = 0;
    if(alive) {
        page->bits[1] = 1;
        page->live_count = 1;
        result.liveBlocks++;
    } else {
        dead.push_back(page);
    }
}

/** a region goes back to the system after the collection (heap_give_back_memory); heap.mut held */
static void unmap_later(heap_page *page) {
    std::lock_guard<std::mutex> guard(heap.laterMut);
    heap.unmapLater.emplace_back((char*) page, page->mapped_bytes);
    heap.laterWork.store(true);
}

/** what a live object is, for the census: its class, or what an array holds */
static std::string census_name(sharp_object *o) {
    switch(o->kind()) {
        case object_kind::instance: return vm.classes[o->class_id()].fullName;
        case object_kind::statics: return "(the static fields of " + vm.classes[o->class_id()].fullName + ")";
        case object_kind::string: return "(string)";
        case object_kind::object_array:
            return o->has_class() ? vm.classes[o->class_id()].fullName + "[]" : std::string("object[]");
        case object_kind::number_array: return "(number array of " + std::to_string(o->element_bytes()) + "-byte elements)";
    }
    return "(?)";
}

void heap_census(int shown) {
    struct tally { uint64_t count = 0, bytes = 0; };
    std::unordered_map<std::string, tally> by;
    uint64_t totalCount = 0, totalBytes = 0;
    auto add = [&](sharp_object *o, uint64_t bytes) {
        tally &t = by[census_name(o)];
        t.count++; t.bytes += bytes;
        totalCount++; totalBytes += bytes;
    };
    each_page([&](heap_page *page) {
        if(page->place == page_empty || page->size_class == NOT_A_SIZE_CLASS) return;
        for(uint32_t i = 0; i < page->block_count; i++)
            if(page->is_live(i)) add((sharp_object*) page->block(i), page->block_size);
    });
    for(heap_page *page : heap.large) add((sharp_object*) page->block(0), page->mapped_bytes);

    std::vector<std::pair<std::string, tally>> rows(by.begin(), by.end());
    std::sort(rows.begin(), rows.end(), [](const std::pair<std::string, tally> &a, const std::pair<std::string, tally> &b) {
        return a.second.bytes > b.second.bytes;
    });
    fprintf(stderr, "[census] %llu live objects, %llu kb in their blocks; the largest:\n",
            (unsigned long long) totalCount, (unsigned long long) (totalBytes / 1024));
    for(size_t i = 0; i < rows.size() && (int) i < shown; i++) {
        fprintf(stderr, "[census] %10llu kb %5.1f%% %10llu  %s\n", (unsigned long long) (rows[i].second.bytes / 1024),
                totalBytes ? 100.0 * rows[i].second.bytes / totalBytes : 0.0,
                (unsigned long long) rows[i].second.count, rows[i].first.c_str());
    }
}

void heap_sweep(sweep_kind kind, heap_sweep_result &result) {
    const bool full = kind == sweep_everything;
    result = heap_sweep_result();
    std::vector<std::pair<heap_page*, heap_cache*>> kept;       // the pages their threads go on in (below)
    std::vector<heap_page*> withAged;                           // the pages that have aged blocks now

    if(full) {
        // every page: what was reached lives, nothing else
        for(int c = 0; c < SIZE_CLASSES; c++) heap.partial[c].clear();
        each_page([&result](heap_page *page) {
            if(page->place == page_empty) return;
            sweep_page(page, sweep_everything, result);
            if(page->live_count == 0) to_empty_pages(page);
            else if(page->live_count < page->block_count) {
                page->place = page_partial;
                heap.partial[page->size_class].push_back(page);
            } else page->place = page_in_use;
        });
        // the emptiest pages are taken first: new objects fill whole pages, not the holes between old ones
        for(int c = 0; c < SIZE_CLASSES; c++)
            std::sort(heap.partial[c].begin(), heap.partial[c].end(),
                      [](heap_page *a, heap_page *b) { return a->live_count > b->live_count; });
    } else {
        // the pages threads took since the last collection and the ones with aged blocks: the only
        // ones young objects can be in
        // (a large object's page among them has one block: alive and in use, or empty)
        for(heap_page *page : heap.taken) {
            uint32_t countedBefore = page->counted_blocks;
            sweep_page(page, kind, result);
            if(page->aged_count != 0) withAged.push_back(page);
            bool listed = page->place == page_partial;
            if(page->live_count == 0) {
                if(listed) {
                    std::vector<heap_page*> &list = heap.partial[page->size_class];
                    list.erase(std::remove(list.begin(), list.end(), page), list.end());
                }
                to_empty_pages(page);
            } else if(page->live_count < page->block_count) {
                // A THREAD KEEPS THE PAGE IT WAS FILLING: blocks of it died just now, so its thread wrote it since
                // the last collection and goes on in it (one page a class), with no lock and the page still in its
                // processor's cache. On the list of partial pages instead, nobody took it while threads had empty
                // pages of their own, and each collection left one more page a thread and class there, most of it
                // free: the soak server grew 60 MB a minute that way, with 15 MB of objects alive (2026-12-18).
                heap_cache *owner = page->owner;
                if(!listed && owner != nullptr && page->size_class != NOT_A_SIZE_CLASS && countedBefore > page->live_count
                   && owner->pages[page->size_class] == nullptr) {
                    owner->pages[page->size_class] = page;
                    kept.emplace_back(page, owner);
                } else if(!listed) {
                    page->place = page_partial;
                    heap.partial[page->size_class].push_back(page);
                }
            } else {
                if(listed) {
                    std::vector<heap_page*> &list = heap.partial[page->size_class];
                    list.erase(std::remove(list.begin(), list.end(), page), list.end());
                }
                page->place = page_in_use;
            }
        }
    }
    for(heap_page *page : heap.taken) { page->taken = 0; page->owner = nullptr; }
    heap.taken.clear();
    // (the pages threads keep are taken already for the next collection: on their thread's list, as own pages are)
    for(auto &one : kept) {
        heap_page *page = one.first;
        heap_cache *owner = one.second;
        if(owner->ownTakenCount < OWN_PAGES) {
            page->place = page_in_use;
            page->taken = 1;
            page->owner = owner;
            owner->ownTaken[owner->ownTakenCount++] = page;
        } else {        // no room on its list: a partial page like the others
            owner->pages[page->size_class] = nullptr;
            page->place = page_partial;
            heap.partial[page->size_class].push_back(page);
        }
    }
    // a page with aged blocks is swept by the next minor collection whether a thread takes it or not:
    // that sweep is what frees the aged blocks nobody reached
    for(heap_page *page : withAged) {
        if(page->taken) continue;       // (its thread keeps it: listed already)
        page->taken = 1;
        heap.taken.push_back(page);
    }
    for(int c = 0; c < SIZE_CLASSES; c++) partial_changed(c);

    // large objects in regions: every one in a full collection, the new ones in a minor one
    std::vector<heap_page*> dead;
    if(full) for(heap_page *page : heap.large) sweep_large(page, true, result, dead);
    else for(heap_page *page : heap.youngLarge) sweep_large(page, false, result, dead);
    heap.youngLarge.clear();
    if(!dead.empty()) {
        std::sort(dead.begin(), dead.end());
        heap.large.erase(std::remove_if(heap.large.begin(), heap.large.end(),
                [&dead](heap_page *page) { return std::binary_search(dead.begin(), dead.end(), page); }), heap.large.end());
        for(heap_page *page : dead) {
            result.freedBytes += (uInt) page->mapped_bytes;
            result.freedBlocks++;
            if(heap.spareLargeBytes + page->mapped_bytes <= SPARE_LARGE_BYTES) {
                page->idle = 0;
                heap.spareLarge.emplace(page->mapped_bytes, page);      // for the next large object (allocate_large)
                heap.spareLargeBytes += page->mapped_bytes;
            } else {
                unmap_later(page);
            }
        }
    }

    size_t pages = 0, released = heap.released.size();
    for(arena &in : heap.arenas) pages += in.used / HEAP_PAGE_BYTES;
    {
        std::lock_guard<std::mutex> guard(heap.laterMut);
        released += heap.releaseLater.size() + heap.releasedLater.size();
    }
    result.pages = (uInt)(pages - released);
    result.emptyPages = (uInt) heap.empty.size();
    result.largeObjects = (uInt) heap.large.size();
}

void heap_collection_ends() {
    // the spare regions of large objects no new one fitted for SPARE_LARGE_COLLECTIONS collections: back to the system
    for(auto spare = heap.spareLarge.begin(); spare != heap.spareLarge.end(); ) {
        heap_page *page = spare->second;
        if(++page->idle < SPARE_LARGE_COLLECTIONS) { ++spare; continue; }
        heap.spareLargeBytes -= spare->first;
        spare = heap.spareLarge.erase(spare);
        unmap_later(page);
    }

    // the empty pages beyond the spares: their memory back to the system (the pages stay ours) -
    // the ones that hold the most first, so that what is kept is as many pages as can be. Marked
    // released in their arena now, so that nobody reads them from here on - on Windows their
    // headers go with the memory.
    size_t held = 0;
    for(heap_page *page : heap.empty) held += page->touched;
    const size_t spare = spare_empty_bytes();
    if(held > spare) {
        std::sort(heap.empty.begin(), heap.empty.end(), [](heap_page *a, heap_page *b) { return a->touched < b->touched; });
        std::lock_guard<std::mutex> guard(heap.laterMut);
        while(held > spare) {
            heap_page *page = heap.empty.back();
            heap.empty.pop_back();
            held -= page->touched;
            arena &in = arena_of(page);
            in.released[number_in(in, page)] = true;
            heap.releaseLater.push_back({ page, in.start });
        }
        heap.laterWork.store(true);
    }
    heap.mut.unlock();
}

void heap_give_back_memory() {
    if(!heap.laterWork.exchange(false)) return;

    std::vector<std::pair<char*, size_t>> regions;
    std::vector<page_to_release> pages;
    {
        std::lock_guard<std::mutex> guard(heap.laterMut);
        regions.swap(heap.unmapLater);
        pages.swap(heap.releaseLater);
    }

    for(auto &region : regions) unmap_region(region.first, region.second);

    // pages next to each other in one arena go back in one call
    std::sort(pages.begin(), pages.end(), [](const page_to_release &a, const page_to_release &b) { return a.page < b.page; });
    for(size_t i = 0; i < pages.size(); ) {
        size_t run = 1;
        while(i + run < pages.size() && pages[i + run].arenaStart == pages[i].arenaStart
              && (char*) pages[i + run].page == (char*) pages[i].page + run * HEAP_PAGE_BYTES) run++;
        release_pages(pages[i].page, run * HEAP_PAGE_BYTES);
        i += run;
    }

    if(!pages.empty()) {
        std::lock_guard<std::mutex> guard(heap.laterMut);
        for(page_to_release &released : pages) heap.releasedLater.push_back(released.page);
    }
}

void heap_visit_objects(void (*visit)(sharp_object *o, void *data), void *data) {
    // (a report only: when somebody holds the heap - the collector - it says nothing about objects)
    std::unique_lock<heap_lock> guard(heap.mut, std::try_to_lock);
    if(!guard.owns_lock()) return;
    each_page([&](heap_page *page) {
        if(page->place == page_empty) return;
        for(uint32_t i = 0; i < page->block_count; i++)
            if(holds_object(page, i)) visit((sharp_object*) page->block(i), data);
    });
    for(heap_page *page : heap.large)
        visit((sharp_object*) page->block(0), data);
    for(heap_page *page : heap.youngLarge)
        visit((sharp_object*) page->block(0), data);
}
