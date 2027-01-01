//
// Created by bknun on 9/16/2022.
//

#include <algorithm>
#include "sharp_object.h"
#include "lock_watch.h"
#include "garbage_collector.h"
#include "../types/sharp_class.h"
#include "../error/vm_exception.h"
#include "memory_helpers.h"
#include "../types/sharp_field.h"
#include "../types/sharp_type.h"
#include "../multitasking/fiber/fiber.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../multitasking/thread/thread_controller.h"
#include "../multitasking/thread_state.h"
#include "../types/access_flag.h"
#include "../telemetry/telemetry.h"
#include "../multitasking/scheduler/scheduler.h"
#include "../reflect/reflect_helpers.h"
#include "../virtual_machine.h"
#include "tracing_collector.h"
#include "object_heap.h"
#include "heap.h"
#include <atomic>
#include <mutex>

void init_struct(object *o) {
    o->o = nullptr;
}

static_assert(sizeof(sharp_object) % 8 == 0 && sizeof(sized_object) % 8 == 0, "what is stored right behind the header holds 8-byte numbers");

const uint32_t *class_instance_words = nullptr;
const uint32_t *class_static_words = nullptr;

/*
 * ONE BLOCK PER OBJECT: the header and its data (the slots of an instance, the elements of an
 * array) are one block of the heap (memory/heap.h), the data right behind the header - for an
 * object of any size. A block of the heap holds whatever was there before, so the header is
 * written in full and the data set to 0 bits (0, 0.0, null) - unless the heap says the memory is
 * fresh from the system (a large object), where it is 0 already.
 *
 *      C++ comparison: std::make_shared (one block for the control block and the object).
 */
/**
 * `bytes` behind a header set to 0 bits. Small ones - the fields of most instances - by plain
 * 8-byte stores, not a call to memset (a call cost more than the stores). The block always has
 * room for `bytes` rounded up to 8: blocks come in multiples of 8 (16 for a large object).
 */
static inline void clear_data(char *at, size_t bytes) {
    uint64_t *word = (uint64_t*) at;
    switch((bytes + 7) >> 3) {
        case 8: word[7] = 0; [[fallthrough]];
        case 7: word[6] = 0; [[fallthrough]];
        case 6: word[5] = 0; [[fallthrough]];
        case 5: word[4] = 0; [[fallthrough]];
        case 4: word[3] = 0; [[fallthrough]];
        case 3: word[2] = 0; [[fallthrough]];
        case 2: word[1] = 0; [[fallthrough]];
        case 1: word[0] = 0; [[fallthrough]];
        case 0: break;
        default: memset(at, 0, bytes);
    }
}

/** where the data of a new object starts: `header` bytes behind it - 8 for an instance or statics, 16 for an array or a string */
static inline char* data_behind(sharp_object *o, size_t header) { return (char*) o + header; }

/**
 * A block of size class c, inline: the calling thread's own free list, when it has a block left
 * (nearly always). heap_allocate_in_class does everything else - an empty list, a thread that runs
 * no Sharp code - out of line.
 */
static inline void* block_in_class(int c, bool unsafe) {
    sharp_thread *self = thread_self;
    if(self != nullptr && self->gcSafe == 0) {
        void *block = self->heap.free_blocks[c];
        if(block != nullptr) {
            self->heap.free_blocks[c] = object_heap::next_free(block);
            return block;
        }
    }
    return heap_allocate_in_class(c, unsafe);
}

/** a block for an object of `bytes`, header included (heap_allocate, with the common case inline) */
static inline void* block_of(size_t bytes, bool &zeroed, bool unsafe) {
    int c = size_class_of(bytes);
    if(c != NOT_A_SIZE_CLASS) {
        zeroed = false;
        return block_in_class(c, unsafe);
    }
    return heap_allocate(bytes, zeroed, unsafe);
}

static inline sharp_object* new_object(void *block, size_t header, size_t dataBytes, bool zeroed) {
    sharp_object *o = (sharp_object*) block;
    if(dataBytes > 0 && !zeroed) clear_data(data_behind(o, header), dataBytes);
    tgc_note_object();
    return o;
}

/**
 * The bytes of the data of an array of `length` elements of `elementBytes` each. Refused before
 * anything is made when the length is more than the header can say (its count is 32 bits) - it
 * would be cut short - or the bytes more than an address can (a 32-bit machine: 1073741825
 * _int32s are 4 GB + 4 bytes, which wrapped round to 4: the array got a 24-byte block, and its
 * bounds checks let it write over the objects next to it).
 */
static size_t array_data_bytes(Int length, size_t elementBytes) {
    if((uInt) length > (uInt) UINT32_MAX)
        throw vm_exception(vm.invalid_operation_except, "an array of " + to_string((long long) length)
                           + " elements is longer than an array can be (at most 4294967295)");
    size_t bytes;
    if(__builtin_mul_overflow((size_t) length, elementBytes, &bytes) || bytes > SIZE_MAX - sizeof(sized_object) - HEAP_PAGE_BYTES) {
        // (more than any machine of this size could ever hold, like a request past the memory
        //  limit: an out of memory the program can catch - tracing_collector.h, OUT OF MEMORY)
        allow_out_of_memory_catch();
        throw vm_exception(vm.out_of_memory_except, "out of memory");
    }
    return bytes;
}

/*
 * ROOM FOR A LARGE ARRAY, made by the instruction that is about to make the array. An array that
 * does not fit in the memory ordinary code may use is not an out of memory before a full
 * collection has run: the collection runs here, and then the array is made, or there really is no
 * room for it (tracing_collector.h, A COLLECTION COMES FIRST).
 *
 * THE CALLER IS AT THE START OF ITS INSTRUCTION: what it works on is still in the fiber's stack
 * (nothing popped yet), and no C++ variable holds an object the collector cannot see.
 *
 * Nothing for an array that is no large object: small ones come from lists counted long before.
 */
void make_room_for_array(Int length, size_t elementBytes) {
    if(length <= 0 || (uInt) length > (uInt) UINT32_MAX) return;       // (none is made, or create_object refuses it)
    uInt bytes = sizeof(sized_object) + (uInt) length * elementBytes;
    if(bytes <= LARGEST_BLOCK) return;
    tgc_collect_before(bytes);
}

/*
 * The identity hash of an object (sharp_object::identity_hash): numbers from a counter, spread by
 * a multiply by an odd constant (Knuth's golden-ratio hash) so that objects made one after the
 * other do not get neighbouring numbers. Never 0: 0 in the header means "not made yet".
 */
uint32_t next_identity_hash() {
    static std::atomic<uint32_t> counter{0};
    uint32_t hash;
    do hash = (counter.fetch_add(1, std::memory_order_relaxed) + 1) * 2654435761u;
    while(hash == 0);
    return hash;
}

/** an object with `dataBytes` of data behind a header of `header` bytes (8: fields; 16: elements) */
static sharp_object* new_object_of(size_t header, size_t dataBytes, bool unsafe) {
    bool zeroed;
    void *block = block_of(header + dataBytes, zeroed, unsafe);
    return new_object(block, header, dataBytes, zeroed);
}

sharp_object* create_static_object(sharp_class* sc) {
    TELEMETRY_COUNT(tm_objects_created)
    // every field starts as zero bits: 0 for an integer field, 0.0 for a decimal field, null for a
    // reference (see "THE FIELDS OF A CLASS INSTANCE" in sharp_object.h)
    auto o = new_object_of(sizeof(sharp_object), sizeof(object) * (size_t) sc->staticWords, false);
    object_heap::describe(o, sc->staticWords, object_kind::statics, type_class, sc->address);
    return o;
}

sharp_object* create_object(sharp_class* sc, bool unsafe) {
    TELEMETRY_COUNT(tm_objects_created)
    // (its block's size class was worked out when the program was loaded: memory/heap.h)
    size_t dataBytes = sizeof(object) * (size_t) sc->instanceWords;
    sharp_object *o;
    if(sc->size_class != NOT_A_SIZE_CLASS) o = new_object(block_in_class(sc->size_class, unsafe), sizeof(sharp_object), dataBytes, false);
    else o = new_object_of(sizeof(sharp_object), dataBytes, unsafe);

    object_heap::describe(o, sc->instanceWords, object_kind::instance, type_class, sc->address);
    return o;
}

sharp_object* create_object(sharp_class* sc, Int size, bool unsafe) {
    TELEMETRY_COUNT(tm_objects_created)
    if(size > 0)
    {
        auto o = new_object_of(sizeof(sized_object), array_data_bytes(size, sizeof(object)), unsafe);

        object_heap::describe(o, (uint32_t) size, object_kind::object_array, type_class, sc->address);
        return o;
    }

    return nullptr;
}

Int sizeof_object(sharp_object *o) {
    double size =0;
    if(o != nullptr) {

        if(!o->holds_numbers()) {
            const bool *numbers = number_slots_of(o);
            object *slots = o->slots();
            for(uInt i = 0; i < o->length(); i++) {
                if(numbers != nullptr && numbers[i]) continue;     // a number, counted with the slots below
                if(slots[i].o != nullptr) {
                    size += sizeof_object(slots[i].o);
                }
            }
        }
        size += o->data_bytes();

        size += o->header_bytes();
    }

    return size;
}

sharp_object* create_object(Int size, bool unsafe) {
    TELEMETRY_COUNT(tm_objects_created)
    if(size > 0)
    {
        auto o = new_object_of(sizeof(sized_object), array_data_bytes(size, sizeof(object)), unsafe);

        object_heap::describe(o, (uint32_t) size, object_kind::object_array, type_object, 0);
        return o;
    }

    return nullptr;
}

sharp_object* create_object(Int size, data_type type, bool unsafe) {
    TELEMETRY_COUNT(tm_objects_created)
    if(size > 0)
    {
        auto o = new_object_of(sizeof(sized_object), array_data_bytes(size, element_size(type)), unsafe);     // see element_size() in sharp_object.h

        object_heap::describe(o, (uint32_t) size, object_kind::number_array, type, 0);
        return o;
    }

    return nullptr;
}

/*
 * A NEW ARRAY LIKE `from`, `length` long: the same kind and element type (a string gives the
 * _int8[] of its bytes), its first elements copied from `from` - as many as fit - and the rest 0,
 * 0.0 or null. resized(array, length) in the library: how a list or a string builder grows.
 *
 * Its block is not cleared first and then copied over: what is copied is written once, and only
 * the rest is cleared (a list that doubles cleared half its new array for nothing; one that
 * shrinks, all of it).
 */
sharp_object* create_resized(sharp_object *from, Int length) {
    TELEMETRY_COUNT(tm_objects_created)
    bool numbers = from->holds_numbers();
    size_t elementBytes = numbers ? (size_t) from->element_bytes() : sizeof(object);
    size_t bytes = array_data_bytes(length, elementBytes);
    size_t kept = (size_t)(length < (Int) from->length() ? length : (Int) from->length()) * elementBytes;

    bool zeroed;
    sharp_object *o = (sharp_object*) block_of(sizeof(sized_object) + bytes, zeroed, false);
    tgc_note_object();
    if(numbers) object_heap::describe(o, (uint32_t) length, object_kind::number_array, (data_type) from->element_type(), 0);
    else if(from->has_class()) object_heap::describe(o, (uint32_t) length, object_kind::object_array, type_class, from->class_id());
    else object_heap::describe(o, (uint32_t) length, object_kind::object_array, type_object, 0);

    // (no write barrier for the references copied: `o` is new, and a new object is young - the
    //  next collection looks at all of it)
    char *into = data_behind(o, sizeof(sized_object));
    if(kept > 0) memcpy(into, data_behind(from, sizeof(sized_object)), kept);
    if(!zeroed && bytes > kept) memset(into + kept, 0, bytes - kept);
    return o;
}

/*
 * A number array of length 0 that IS an object (create_object() above gives
 * null for size 0, which is how a program's own `new _int8[0]` is held).
 * Needed only where the library insists on an object. It is a header alone:
 * every access is out of bounds, as it should be for length 0.
 *
 * C++ comparison: `new char[0]` - a real, empty array.
 */
sharp_object* create_empty_array(data_type type) {
    TELEMETRY_COUNT(tm_objects_created)
    auto o = new_object_of(sizeof(sized_object), 0, false);
    object_heap::describe(o, 0, object_kind::number_array, type, 0);
    return o;
}

/*
 * A STRING IS ONE OBJECT: the header - kind string, element type _int8, the class std#string,
 * count = the number of bytes - and the UTF-8 bytes right behind it. "hi" is 16 + 2 bytes, one
 * 24-byte block of the heap. An empty text is a string too (the header alone), never null.
 *
 * Every reader of an _int8[] reads a string as one (sharp_object::holds_numbers), so a string
 * goes wherever an _int8[] is read: `sizeof`, the array instructions, every native that takes
 * text. The program never changes a string once it is made (std.string has no function that
 * does), which is what lets the header keep the hash of its text.
 *
 *      C++ comparison: a std::string with its characters in the same allocation (like the
 *      small-string buffer, but for every length); Java's String since 9 is a header and a
 *      byte[] - two objects.
 */
sharp_object* create_string(std::string_view first, std::string_view second, bool unsafe) {
    TELEMETRY_COUNT(tm_objects_created)
    size_t bytes;
    // (on a 32-bit machine the sum of two long texts can wrap around to a small number)
    if(__builtin_add_overflow(first.size(), second.size(), &bytes) || (uInt) bytes > (uInt) UINT32_MAX
       || bytes > SIZE_MAX - sizeof(sized_object) - HEAP_PAGE_BYTES)
        throw vm_exception(vm.invalid_operation_except, "a text of " + to_string((unsigned long long) bytes) + " bytes is longer than a string can be");
    bool zeroed;
    void *block = block_of(sizeof(sized_object) + bytes, zeroed, unsafe);
    auto o = new_object(block, sizeof(sized_object), 0, zeroed);      // (no zeroing: every byte is written below)
    object_heap::describe(o, (uint32_t) bytes, object_kind::string, type_int8,
                          vm.string_class != nullptr ? (uint32_t) vm.string_class->address : 0);
    char *into = o->elements<char>();
    if(!first.empty()) memcpy(into, first.data(), first.size());
    if(!second.empty()) memcpy(into + first.size(), second.data(), second.size());
    return o;
}

sharp_object* create_string(std::string_view text, bool unsafe) {
    return create_string(text, std::string_view(), unsafe);
}

/*
 * SHARED TEXT: one string for a text literal, however often its line runs.
 *
 * `newstring s` makes a new string every time: the program may write into it through `_int8[]`
 * (`buffer : _int8[] = "    "`), and the next run of the line must see the text as written.
 * Where the compiler has proved that the text is only ever READ (never written into, never kept
 * anywhere, never compared by identity) it writes a NEGATIVE operand, -(s + 1), and the
 * instruction gives the same string every time:
 *
 *      if(name == "brian")         one string for the life of the program, not one per test
 *
 * The strings are made the first time they are asked for and are permanent (never freed, and
 * roots for the collector).
 *
 *      C++ comparison: a string literal in C++ is one `const char[]` in the
 *      program's read-only data; Java keeps one String per literal (the pool).
 */
static std::mutex sharedTextMut;
static std::atomic<sharp_object*> *sharedStrings = nullptr;   // per string of vm.strings
static std::atomic<bool> sharedTextReady{false};

sharp_object* shared_text(Int operand) {
    Int index = -operand - 1;
    if(index < 0 || index >= (Int) vm.mf.strings)
        throw vm_exception("newstring: no string " + to_string((long long) index) + " in the string table");

    if(sharedTextReady.load(std::memory_order_acquire)) {
        sharp_object *made = sharedStrings[index].load(std::memory_order_acquire);
        if(made != nullptr) return made;
    }

    std::lock_guard<std::mutex> guard(sharedTextMut);
    if(!sharedTextReady.load(std::memory_order_acquire)) {
        size_t count = (size_t) vm.mf.strings + 1;
        sharedStrings = new std::atomic<sharp_object*>[count];
        for(size_t i = 0; i < count; i++) sharedStrings[i] = nullptr;
        sharedTextReady.store(true, std::memory_order_release);
    }

    sharp_object *made = sharedStrings[index].load(std::memory_order_acquire);
    if(made == nullptr) {
        made = create_string(vm.strings[index]);
        tgc_make_permanent(made);
        sharedStrings[index].store(made, std::memory_order_release);
    }
    return made;
}

void cast_object(object *from, Int toClass) {
    if(!(from->o->has_class() && is_type(from, toClass))) {
        stringstream ss;
        if(from->o->has_class()) {
            ss << "invalid cast from: "
                  + vm.classes[from->o->class_id()].fullName + " to: " + vm.classes[toClass].fullName;
        } else {
            // (the class asked for: what is cast is no object of a class, so it names none itself)
            auto clazz = vm.classes[toClass].fullName;
            switch(type_of(from->o)) {
                case type_int8:
                    ss << "invalid cast from: _int8" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_int16:
                    ss << "invalid cast from: _int16" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_int32:
                    ss << "invalid cast from: _int32" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_int64:
                    ss << "invalid cast from: _int64" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_uint8:
                    ss << "invalid cast from: _uint8" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_uint16:
                    ss << "invalid cast from: _uint16" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_uint32:
                    ss << "invalid cast from: _uint32" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_uint64:
                    ss << "invalid cast from: _uint64" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_function_ptr:
                    ss << "invalid cast from: func_ptr*" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                case type_object:
                    ss << "invalid cast from: object" << (from->o->is_array() ? "[]" : "") << " to: " << clazz;
                    break;
                default:
                    ss << "casted object does not match expected type";
                    break;
            }
        }

        vm_exception err(vm.class_cast_except, ss.str());   // a cast that cannot succeed
        enable_exception_flag(thread_self, true);
        throw err;
    }
}

void cast_numeric_array(object *from, Int toType) {
    // (a string is read as the _int8[] of its bytes: `text as _int8[]`)
    if(!(from->o->holds_numbers() && (Int) from->o->element_type() == toType)) {
        stringstream ss;
        switch(type_of(from->o)) {
            case type_int8:
                ss << "illegal cast from _int8" << (from->o->is_array() ? "[]" : "");
                break;
            case type_int16:
                ss << "illegal cast from _int16" << (from->o->is_array() ? "[]" : "");
                break;
            case type_int32:
                ss << "illegal cast from _int32" << (from->o->is_array() ? "[]" : "");
                break;
            case type_int64:
                ss << "illegal cast from _int64" << (from->o->is_array() ? "[]" : "");
                break;
            case type_uint8:
                ss << "illegal cast from _uint8" << (from->o->is_array() ? "[]" : "");
                break;
            case type_uint16:
                ss << "illegal cast from _uint16" << (from->o->is_array() ? "[]" : "");
                break;
            case type_uint32:
                ss << "illegal cast from _uint32" << (from->o->is_array() ? "[]" : "");
                break;
            case type_uint64:
                ss << "illegal cast from _uint64" << (from->o->is_array() ? "[]" : "");
                break;
            case type_function_ptr:
                ss << "illegal cast from func_ptr*" << (from->o->is_array() ? "[]" : "");
                break;
            case type_object:
                ss << "illegal cast from object" << (from->o->is_array() ? "[]" : "");
                break;
            case type_class: {
                auto clazz = vm.classes[from->o->class_id()].fullName;
                ss << "illegal cast from class " << clazz;
                break;
            }
            default:
                ss << "illegal cast object does not match expected type";
                break;
        }

        vm_exception err(vm.class_cast_except, ss.str());   // a cast that cannot succeed
        enable_exception_flag(thread_self, true);
        throw err;
    }
}

// ---------------------------------------------------------------------------
// lock(x) { ... }
//
//   LOCK   -> lock_object(x)       at the start of the block
//   ULOCK  -> unlock_object(x)     at its end (the compiler also emits it in
//                                  front of a return / break / continue that
//                                  leaves the block)
//
// Two things a lock block has to get right, and did not:
//
//   1. Nesting. lock(x) { lock(x) { } ...rest... } - the same fiber may enter
//      a lock it already holds. The lock counts how often (fib_mutex::count)
//      and is only given back when the outermost block ends. It used to be
//      released by the first ULOCK, so "rest" ran unprotected.
//
//   2. Exceptions. An exception that leaves the block skips its ULOCK. Every
//      block a fiber is inside of is therefore written down (fiber::held, with
//      the call depth and pc of its LOCK); when an exception is caught further
//      out, or unwinds a function, the blocks it left are released by
//      release_locks_left_by_exception(). Before this the fiber kept the lock
//      until it ended.
//
// C++ comparison: std::lock_guard<std::recursive_mutex> - released by leaving
// the scope in any way, and re-entrant for the owner.
// ---------------------------------------------------------------------------

static held_lock* note_lock_held(fiber *task, fib_mutex *mut) {
    if(task->heldCount == task->heldCapacity) {
        Int capacity = task->heldCapacity == 0 ? 4 : task->heldCapacity * 2;
        held_lock *grown = (held_lock*)realloc(task->held, sizeof(held_lock) * capacity);
        if(grown == nullptr) return nullptr;    // out of memory: this block is simply not tracked
        task->held = grown;
        task->heldCapacity = capacity;
    }

    held_lock &entry = task->held[task->heldCount++];
    entry.mut = mut;
    entry.depth = task->callFramePtr;
    entry.pc = (Int)(task->pc - task->rom);
    entry.since = 0;
    entry.site = -1;
    return &entry;
}

/** Forget the innermost block of `task` that holds `mut` (its ULOCK ran). */
static void forget_lock_held(fiber *task, fib_mutex *mut) {
    for(Int i = task->heldCount - 1; i >= 0; i--) {
        if(task->held[i].mut == mut) {
            if(lock_watch_on.load(std::memory_order_relaxed)) lock_watch_released(task->held[i]);
            for(Int j = i; j < task->heldCount - 1; j++)
                task->held[j] = task->held[j + 1];
            task->heldCount--;
            return;
        }
    }
}

/** One block less; the lock is free again when it was the last one. */
static void leave_lock(fiber *task, fib_mutex *mut) {
    if(mut->id != task->id) return;

    if(--mut->count > 0) return;    // still inside an outer lock(x) block

    mut->count = 0;
    __atomic_store_n(&mut->id, (Int) -1, __ATOMIC_RELEASE);     // (lock_object takes it with a compare and swap)

    // fibers that failed to take this lock are waiting to be told it is free
    sched_lock_released(mut);
}

void unlock_object(sharp_object *o) {
    auto task = thread_self->task;

    // THE USUAL CASE needs no look in the table of locks: the block that ends is the innermost one the fiber is in,
    // and its record (taken in lock_object) already holds the lock. (Its object is alive: the collector marks the
    // objects of the locks a fiber holds, so the lock is not freed under it.)
    fib_mutex *mut;
    if(task->heldCount > 0 && task->held[task->heldCount - 1].mut->o == o) mut = task->held[task->heldCount - 1].mut;
    else mut = find_mutex(o);

    if(mut->id == task->id) {
        forget_lock_held(task, mut);
        leave_lock(task, mut);
    }
}

/**
 * An exception is leaving code of the current fiber. Give back the locks of
 * every lock block it leaves:
 *
 *   - blocks entered in functions ABOVE `depth` (those functions are gone), and
 *   - blocks entered in the function at `depth` at a pc inside
 *     [fromPc, toPc] - the try block whose handler is about to run. Blocks
 *     nest, so a lock taken inside that try block also ends inside it.
 *
 * When the function at `depth` itself is unwound (nothing in it catches the
 * exception) the range is the whole function: fromPc = 0, toPc = max.
 *
 * Called by catch_exception() (virtual_machine.cpp), which both the
 * interpreter and the JIT use.
 */
void release_locks_left_by_exception(fiber *task, Int depth, Int fromPc, Int toPc) {
    for(Int i = task->heldCount - 1; i >= 0; i--) {
        held_lock &entry = task->held[i];

        if(entry.depth > depth
           || (entry.depth == depth && entry.pc >= fromPc && entry.pc <= toPc)) {
            fib_mutex *mut = entry.mut;

            if(lock_watch_on.load(std::memory_order_relaxed)) lock_watch_released(entry);
            for(Int j = i; j < task->heldCount - 1; j++)
                task->held[j] = task->held[j + 1];
            task->heldCount--;

            leave_lock(task, mut);
        }
    }
}

bool lock_object(sharp_object *o) {
    auto mut = find_mutex(o);
    auto task = thread_self->task;
    auto thread = thread_self;

    if(mut->id == task->id) {
        // already ours: one more block inside the same lock
        mut->count++;
        note_lock_held(task, mut);
        return false;
    } else {
        task->f_lock = mut;
    }

    // Taking a free lock is ONE compare and swap of its owner: two fibers that want it at the same moment cannot
    // both get it. (It was a global mutex around "look, then set", for every lock of every object.)
    Int free_lock = -1;
    if(__atomic_compare_exchange_n(&mut->id, &free_lock, (Int) task->id, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        mut->count = 1;
        task->f_lock = nullptr;
        held_lock *entry = note_lock_held(task, mut);
        if(entry != nullptr && lock_watch_on.load(std::memory_order_relaxed)) lock_watch_acquired(task, *entry);
        TELEMETRY_COUNT(tm_lock_acquired)
    } else {
        TELEMETRY_COUNT(tm_lock_contended)
        if(lock_watch_on.load(std::memory_order_relaxed)) lock_watch_blocked(task, mut);
        enable_context_switch(thread, true); // todo: check if in c++ env if so throw an exception
        return true;
    }

    return false;
}

#ifdef SHARP_CHECKED
/*
 * A check of an accessor failed (SHARP_CHECKED in sharp_object.h): one line, in the form the
 * kind-check test looks for, and on. At most 100 of them: a loop that keeps doing it would
 * otherwise bury everything else.
 */
void object_check_failed(const sharp_object *o, const char *accessor, const char *problem, Int index) {
    static std::atomic<int> reports{0};
    if(reports.fetch_add(1) >= 100) return;
    const char *kinds[] = { "an instance", "an object array", "a number array", "a string", "statics" };
    // where the program was: the function and pc of the running fiber (the pc of `sharpc -d`)
    string where;
    sharp_thread *thread = thread_self;
    if(thread != nullptr && thread->task != nullptr && thread->task->current != nullptr && thread->task->pc != nullptr)
        where = " in " + thread->task->current->fullName + " pc " + to_string((long long)(thread->task->pc - thread->task->rom));
    fprintf(stderr, "[type check] object %s(%lld): %s (%s of class %u, length %u)%s\n",
            accessor, (long long) index, problem, kinds[(int) o->kind()], (unsigned) o->class_id(), (unsigned) o->length(), where.c_str());
}
#endif
