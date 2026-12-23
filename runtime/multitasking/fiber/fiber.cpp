//
// Created by BNunnally on 9/5/2020.
//
#include "fiber.h"
#include <atomic>
#include "../../memory/garbage_collector.h"
#include "task_controller.h"
#include "../../memory/sharp_object.h"
#include "../thread/sharp_thread.h"
#include "../../memory/memory_helpers.h"
#include "../thread/stack_limits.h"
#include "../../virtual_machine.h"
#include "../../telemetry/telemetry.h"
#include "../../interrupts/timings.h"

void fiber::free() {
    release_all_mutexes(this);
    if(held != NULL) {
        std::free(held); held = NULL;
    }
    heldCount = 0;
    heldCapacity = 0;
    timings_fiber_gone(this);

    if(stack != NULL) {
        release_bytes(sizeof(stack_item) * stackSize);
        std::free(this->stack); stack = NULL;
    }

    TC(if(slotTags != NULL) { std::free(slotTags); slotTags = NULL; })

    if(registers != NULL) {
        release_bytes(sizeof(vm_cell) * REGISTER_SIZE);
        std::free(registers); registers = NULL;
    }

    if(frames != NULL) {
        release_bytes(sizeof(frame) * frameSize);
        std::free(frames); frames = NULL;
    }

    copy_object(&fiberObject, (sharp_object*)nullptr);
    copy_object(&exceptionObject, (sharp_object*)nullptr);
    release_bytes(sizeof(fiber));
    fp = NULL;
    sp = NULL;
    name.clear();
    id = -1;
}

void fiber::growFrame() {
    TELEMETRY_COUNT(tm_frame_grows)
    guard_mutex(mut)

    // The list of call frames DOUBLES (at least FRAME_GROW_SIZE more), like the
    // stack in growStack below and for the same reason: with a ceiling of a
    // million frames, growing by a fixed 150 would copy the list thousands of
    // times on the way up. Doubling copies it about a dozen times.
    //      C++ comparison: how std::vector grows on push_back.
    uInt more = frameSize > FRAME_GROW_SIZE ? frameSize : FRAME_GROW_SIZE;

    if(frameSize + more < frameLimit) {
        frames = realloc_mem<frame>(
                frames, sizeof(frame) * (frameSize + more),
                sizeof(frame) * frameSize
        );

        frameSize += more;
    }
    else if(frameSize != frameLimit) {
        frames = realloc_mem<frame>(
                frames, sizeof(frame) * (frameLimit),
                sizeof(frame) * frameSize
        );

        frameSize = frameLimit;
    }
    
}

/**
 * Every field of a fiber that says WHERE IT IS IN ITS LIFE, set to what a new fiber has: not the buffers (stack, frames,
 * registers, the list of held locks), which a new fiber allocates and a recycled one keeps. One list for both, so a
 * field added to the fiber is reset for both or for none. (`isReused` is not here: see recycle_fiber.)
 */
static void reset_life(fiber *fib) {
    fib->main = nullptr;
    fib->pc = 0;
    fib->id = -1;
    fib->rom = 0;
    fib->state = FIB_CREATED;
    fib->exitVal = 0;
    fib->delayTime = -1;
    fib->wakeable = true;
    fib->finished = false;
    fib->attachedThread = NULL;
    fib->boundThread = NULL;
    fib->exceptionObject.o = NULL;
    fib->fiberObject.o = NULL;
    fib->f_lock = NULL;
    fib->calls = 0;
    fib->callFramePtr = -1;
    fib->rebuildDepth = 0;
    fib->rebuilding = false;
    fib->heldCount = 0;
    fib->timed = NULL;
    fib->current = NULL;
    fib->ptr = NULL;
    fib->ptrOwner = NULL;
    fib->readyNext = NULL;
    fib->queued = false;
    fib->lockWaiting = false;
    fib->timerArmed = -1;
    fib->stackLimit = virtualStackSize;
    fib->fp = &fib->stack[vm.mf.threadLocals];
    fib->sp = (&fib->stack[vm.mf.threadLocals]) - 1;
}

/** the number of stack slots a new fiber starts with */
static uInt initial_stack_size() {
    if(virtualStackSize < INITIAL_STACK_SIZE) {
        return virtualStackSize;
    }
    else if((vm.mf.threadLocals + 50) < INITIAL_STACK_SIZE) {
        return INITIAL_STACK_SIZE;
    }
    return vm.mf.threadLocals + INITIAL_STACK_SIZE;
}

/** the number of call frames a new fiber starts with */
static uInt initial_frame_size() {
    if(virtualStackSize - vm.mf.threadLocals < INITIAL_FRAME_SIZE) {
        return virtualStackSize - vm.mf.threadLocals;
    }
    return INITIAL_FRAME_SIZE;
}

void init_struct(fiber *fib) {
    fib = new (fib)fiber();
    fib->stack = NULL;
    fib->registers = NULL;
    fib->frames = NULL;
    fib->held = NULL;
    fib->heldCapacity = 0;
    fib->isReused = false;
    fib->registers = malloc_mem<vm_cell>(REGISTER_SIZE * sizeof(vm_cell));
    // (fib->mut was made by `new (fib) fiber()` at the top, with the other members: it is not made a second time)

    fib->stackSize = initial_stack_size();

    // a new stack is all zero: every slot's reference null and its number 0, which is what
    // init_struct(stack_item*) sets one slot at a time (and what growStack gives the slots it
    // adds). One cleared block, not a call for each of the 200 slots - of every fiber made.
    fib->stack = calloc_mem<stack_item>(fib->stackSize, sizeof(stack_item));
    fib->growAt = fib->stack + fib->stackSize - 1;
    TC(fib->slotTags = (unsigned char*)calloc(fib->stackSize, 1); memset(fib->regTags, 0, sizeof(fib->regTags));)
    fib->frameSize = initial_frame_size();

    fib->frames = malloc_mem<frame>(fib->frameSize * sizeof(frame));
    fib->frameLimit = virtualStackSize - vm.mf.threadLocals;
    reset_life(fib);        // (after the buffers: it puts fp and sp into the stack)
}

// ---------------------------------------------------------------------------------------------
// THE POOL OF FINISHED FIBERS
//
// A fiber that has ended is not freed at once: its struct and its buffers (stack, frames, registers) wait here and
// the next fiber that is made takes one instead of allocating four blocks and clearing a stack. The pool is limited
// by BYTES, not by a number: a fiber that recursed deeply owns a stack many times the size of a new one. A fiber that
// does not fit is freed as before. Pooled fibers STAY counted as managed memory: gc.memory_in_use() and the memory limit
// see them, and a fiber that goes into the pool or comes out of it touches no counter (only a fiber that is cut down to
// the starting size, or freed, gives its bytes back).
//
// The program can ask for the pool to be emptied (request_fiber_pool_clear) and ask how much it holds
// (fiber_pool_bytes). The request is a flag: the next use of the pool frees everything in it first.
// ---------------------------------------------------------------------------------------------

static std::mutex poolMutex;
static std::vector<fiber*> poolFibers;
static std::atomic<size_t> poolBytes{0};               // what the fibers in poolFibers own, held lists included (changed under poolMutex, read by anyone)
static std::atomic<bool> poolClearRequested{false};
static const size_t FIBER_POOL_MAX_BYTES = 16 * 1024 * 1024;

/** what the fiber owns and the memory counters know about (free() gives exactly these back) */
static size_t counted_bytes(const fiber *fib) {
    return sizeof(fiber) + sizeof(stack_item) * fib->stackSize + sizeof(vm_cell) * REGISTER_SIZE + sizeof(frame) * fib->frameSize;
}

static size_t owned_bytes(const fiber *fib) {
    return counted_bytes(fib) + sizeof(held_lock) * fib->heldCapacity;
}

/** gives back a fiber that is in the pool, or was about to be, and the managed bytes it still counts */
static void free_pooled(fiber *fib) {
    release_bytes(counted_bytes(fib));
    if(fib->held != NULL) std::free(fib->held);
    std::free(fib->stack);
    std::free(fib->registers);
    std::free(fib->frames);
    TC(std::free(fib->slotTags);)
    fib->~fiber();
    std::free(fib);
}

/**
 * Carries out a request to empty the pool. Only the fibers that are in poolFibers are freed: one that recycle_fiber
 * is cleaning right now has its bytes in poolBytes and joins the pool when it is done, so poolBytes goes down by what
 * was freed, never to zero.
 */
static void clear_pool_if_requested() {
    if(!poolClearRequested.exchange(false)) return;

    std::vector<fiber*> freed;
    {
        std::lock_guard<std::mutex> hold(poolMutex);
        freed.swap(poolFibers);
        for(fiber *fib : freed) poolBytes -= owned_bytes(fib);
    }
    for(fiber *fib : freed) free_pooled(fib);
}

void request_fiber_pool_clear() {
    poolClearRequested.store(true);
}

size_t fiber_pool_bytes() {
    clear_pool_if_requested();
    return poolBytes.load();
}

/**
 * A stack or a list of frames that grew to more than this many times the size a new fiber starts with is not kept:
 * it is replaced by a new one of the starting size. A fiber that recursed once would otherwise hand its big stack to
 * the next, unrelated fiber, which clears all of it and holds it for as long as it lives, and use up the pool alone.
 * (A stack grows by at least 512 slots, so one that grew at all is over this.)
 */
static const uInt KEPT_SIZE_TIMES = 2;

bool recycle_fiber(fiber *fib) {
    clear_pool_if_requested();
    uInt startStack = initial_stack_size();
    uInt startFrames = initial_frame_size();
    bool newStack = fib->stackSize > KEPT_SIZE_TIMES * startStack;
    bool newFrames = fib->frameSize > KEPT_SIZE_TIMES * startFrames;

    // what it will own when it is in the pool
    size_t owned = sizeof(fiber) + sizeof(vm_cell) * REGISTER_SIZE + sizeof(held_lock) * fib->heldCapacity
                 + sizeof(stack_item) * (newStack ? startStack : fib->stackSize)
                 + sizeof(frame) * (newFrames ? startFrames : fib->frameSize);
    {
        std::lock_guard<std::mutex> hold(poolMutex);
        if(poolBytes + owned > FIBER_POOL_MAX_BYTES) return false;
        poolBytes += owned;                            // (room is taken before the clean up: nobody else can fill it)
    }

    // what free() does for what is NOT kept
    release_all_mutexes(fib);
    timings_fiber_gone(fib);
    copy_object(&fib->fiberObject, (sharp_object*)nullptr);
    copy_object(&fib->exceptionObject, (sharp_object*)nullptr);
    fib->name.clear();
    size_t counted = counted_bytes(fib);               // (the sizes it had: they are what was counted)

    bool lost = false;
    if(newStack) {
        std::free(fib->stack);
        fib->stackSize = startStack;
        fib->stack = (stack_item*) std::calloc(startStack, sizeof(stack_item));      // (all zero, as a new stack)
        fib->growAt = fib->stack == nullptr ? nullptr : fib->stack + fib->stackSize - 1;
        TC(std::free(fib->slotTags); fib->slotTags = (unsigned char*) std::calloc(startStack, 1);)
        if(fib->stack == nullptr) lost = true;
    } else {
        // a stack is all zero when it is new (the collector reads its slots as roots: nothing stale may stay in one)
        memset(fib->stack, 0, sizeof(stack_item) * fib->stackSize);
        TC(memset(fib->slotTags, 0, fib->stackSize);)
    }
    TC(memset(fib->regTags, 0, sizeof(fib->regTags));)

    if(newFrames) {
        std::free(fib->frames);
        fib->frameSize = startFrames;
        fib->frames = (frame*) std::malloc(sizeof(frame) * startFrames);
        if(fib->frames == nullptr) lost = true;
    }
    if(newStack || newFrames) release_bytes(counted - counted_bytes(fib));     // (what was cut away; the rest stays counted)

    if(lost) {
        // no memory for the new buffer: nothing is left worth keeping
        {
            std::lock_guard<std::mutex> hold(poolMutex);
            poolBytes -= owned;
        }
        free_pooled(fib);
        return true;
    }

    std::lock_guard<std::mutex> hold(poolMutex);
    poolFibers.push_back(fib);
    return true;
}

fiber *take_recycled_fiber() {
    clear_pool_if_requested();
    fiber *fib = nullptr;
    {
        std::lock_guard<std::mutex> hold(poolMutex);
        if(poolFibers.empty()) return nullptr;
        fib = poolFibers.back();
        poolFibers.pop_back();
        poolBytes -= owned_bytes(fib);
    }

    reset_life(fib);
    fib->isReused = true;                              // for good: DEBUGGING ONLY, see fiber.h
    return fib;
}

void fiber::growStack(Int requiredSize) {
    TELEMETRY_COUNT(tm_stack_grows)
    guard_mutex(mut)
    TC(uInt tagsBefore = stackSize;)
    if(requiredSize < STACK_GROW_SIZE)
      requiredSize = STACK_GROW_SIZE;
    else requiredSize += STACK_GROW_SIZE;

    // The stack DOUBLES: it grows by at least as many slots as it has. With
    // the ceiling at a million slots (INTERNAL_STACK_SIZE), growing 512 slots
    // at a time would copy the whole stack two thousand times on the way up -
    // each copy longer than the last. Doubling gets from 200 slots to the
    // ceiling in thirteen copies, and a fiber that never recurses deeply still
    // never grows at all.
    //      C++ comparison: how std::vector grows on push_back; Go grows a
    //      goroutine's stack the same way.
    if(requiredSize < stackSize)
      requiredSize = stackSize;

    if(stackSize + requiredSize < stackLimit) {
        Int spIdx = sp-stack, fpIdx = fp-stack, ptrIdx = -1;
        if(ptr) {
            for(Int i = 0; i < stackSize; i++) {
                if(ptr == &stack[i].obj)
                {
                    ptrIdx = i;
                    break;
                }
            }
        }

        stack = realloc_mem<stack_item>(
                stack, sizeof(stack_item) * (stackSize + requiredSize),
                sizeof(stack_item) * stackSize
        );

        stack_item *stackItem = stack+stackSize;
        for(Int i = stackSize; i < stackSize+requiredSize; i++) {
            stackItem->obj.o = NULL;
            stackItem->var.i=0;
            stackItem++;
        }

        if(ptrIdx >= 0) ptr = &stack[ptrIdx].obj;
        sp = stack+spIdx;
        fp = stack+fpIdx;
        stackSize += requiredSize;
    }
    else if(stackSize != stackLimit) {
        Int spIdx = sp-stack, fpIdx = fp-stack, ptrIdx = -1;
        if(ptr) {
            for(Int i = 0; i < stackSize; i++) {
                if(ptr == &stack[i].obj)
                {
                    ptrIdx = i;
                    break;
                }
            }
        }

        stack = realloc_mem<stack_item>(
                stack, sizeof(stack_item) * (stackLimit),
                sizeof(stack_item) * stackSize
        );

        stack_item *stackItem = stack+stackSize;
        for(Int i = stackSize; i < stackLimit; i++) {
            stackItem->obj.o = NULL;
            stackItem->var.i=0;
            stackItem++;
        }

        if(ptrIdx >= 0) ptr = &stack[ptrIdx].obj;
        sp = stack+spIdx;
        fp = stack+fpIdx;
        stackSize = stackLimit;
    }

    growAt = stack + stackSize - 1;     // the stack may have moved and is longer

    TC(if(stackSize != tagsBefore) {
        slotTags = (unsigned char*)realloc(slotTags, stackSize);
        memset(slotTags + tagsBefore, 0, stackSize - tagsBefore);
    })
}

