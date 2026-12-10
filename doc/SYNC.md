# Synchronisation and context: `std.sync`

Everything Go gives with `sync`, `sync/atomic`, `errgroup`, `singleflight`, `select` and `context`, built as one design that
works from plain threads AND from coroutines. All of it is Sharp code on top of the runtime's wait queues; no new native
function was needed.

Files: `stdlib/std/sync/*.sharp`. Tests: `tests/suite/library/sync/*.sharp` (199 tests). Module: `import ( std.sync )`.

## 1. How Sharp does concurrency (the model, written down)

There are four layers; each one is built on the one below.

| layer | what it is | where |
|---|---|---|
| **thread** | an operating system thread with its own VM state. `new thread("name", fn)`, `start()`, `join()`. | `std/io/thread.sharp` |
| **fiber** | a lightweight stack that runs on a thread; a thread has at least one (its first fiber). The runtime switches fibers only at jumps, calls, returns and object creation. `fiber.suspend / unsuspend`, `delay`. | `std/io/fiber/` |
| **coroutine** | a fiber with a `job`: parent/child structure, cancellation, a dispatcher (pool, a thread, timers). `launch`, `async`, `run_blocking`, `coroutine_scope`, `with_timeout`. | `std/io/coroutines/` |
| **primitives** | `lock(obj) { }` (a few instructions), atomics (`atomic_int` ... no lock at all), `mutex`, `semaphore`, `channel` (coroutine library), and now everything in `std.sync`. | `std/io/atomic.sharp`, `std/io/coroutines/sync`, `std/sync` |

**The one waiting mechanism.** Every blocking operation in the library (mutex, semaphore, channel, job.join, and all of
`std.sync`) is built the same way: a `waiter` (one fiber waiting for one event) put into a `wait_queue` that is guarded by a
lock; the fiber sleeps with `await_waiter(w, ms)` and costs no CPU; whoever makes the event happen *claims* the waiter
(`resume`) under that lock and wakes it (`unpark`) after releasing the lock. A claim happens exactly once, so a timeout, a
cancellation and a normal wake-up can never both win. `await_waiter` makes the wait a **cancellation point** for a coroutine
(its job claims the waiter with CANCELLED); from a plain thread it is a plain park. That is why every primitive here works
from both worlds and why none of them spins.

Rules that come with the model (and that this library follows everywhere):

* **Lock stripes.** A synchronisation object guards itself with a stripe from `lock_stripes.next()`, never with `lock(self)`
  (the runtime's lock list grows with every object ever locked). Because two objects may share a stripe, no code ever takes
  a second library lock while it holds one. The single exception is `select_ticket.gate` (below), which is a private object.
* **No user code under a lock.** Blocks, factories, callbacks run with no lock held (except the two documented cases in
  `sharded_map`, where the shard lock is held while `compute` runs, with the exception safety described there).
* **THE NESTING RULE.** A runtime bug stops a fiber for good when it is switched out while one function is on its call stack
  twice. The in-line block functions of this module (`with_read`, `with_write`, `with_key(s)`, `once.run`, `with_item`,
  `selector.run`, `context.run`, `single_flight.call`, `sharded_map.compute`) therefore refuse to be used inside themselves
  on one fiber (`illegal_state_exception` with a message that says what to do), exactly as `mutex.with_lock` does.
* **ONE THING ABOUT LAMBDAS.** A lambda sees its function's variables *by reference*, and a loop body does not make fresh
  variables per round. Tasks created in one loop that read a variable declared inside the loop body all see its last value
  when they run. Pass per-round values through the parameters of a function that creates the task (each call has its own
  variables). This is a property of the language as it stands today; the tests of this library are written around it and
  say so in their header. (A possible language change - fresh variables per round, as Go 1.22 and Kotlin do - would make the
  helper functions unnecessary.)
* **Threads vs. coroutines.** The waits work on both. A *plain thread* whose first fiber waits uses short timed naps (up to
  8 ms late), because the runtime does not give such a fiber an id to suspend by (`waiter.polling`); work that blocks a lot
  should run in coroutines.

## 2. The catalog

| class | what it does | Go / Java |
|---|---|---|
| `rw_lock` | many readers or one writer; writer-preferring, FIFO writers, readers admitted before the next writer; try, timeouts, `downgrade`, no upgrade | `sync.RWMutex` / `ReentrantReadWriteLock` |
| `once`, `once_value<t>` | run once / compute and cache once; failure counted or remembered, `retrying` variants; `run_for` / `value_for` | `sync.Once`, `OnceValue` |
| `wait_group` | `add` / `done` / `wait`, `go(block)`, `wait_for(ms)` | `sync.WaitGroup` |
| `count_down_latch` | n things must have happened | `CountDownLatch` |
| `cyclic_barrier` | N parties meet, round after round; optional action; breaks on timeout/cancel/failure; `reset` | `CyclicBarrier` |
| `event` | a one-shot broadcast signal that select can wait on | closed `chan struct{}` |
| `select_channel<t>` + `selector` | wait for the first of several receives, sends, events, context endings and timers; `otherwise`; fair | `select` |
| `context` | cancel, deadline, values, parent to child propagation, `done()`, hooks, `attach(job)`, `run(block)` | `context` |
| `error_group` | run tasks, first error cancels the rest, concurrency limit | `errgroup` |
| `single_flight<t>` | collapse identical in-flight calls | `singleflight` |
| `keyed_mutex` | one lock per key, nothing kept for idle keys, `with_keys` sorts to avoid deadlock | (people write it badly) |
| `object_pool<t>` | pool of costly objects; plain (`max_idle`) or `bounded` (a connection pool, waits for a free one) | `sync.Pool`, commons-pool |
| `sharded_map<k, v>` | concurrent hash map in independent shards; `compute`, `get_or_create`, `put_if_absent` | `ConcurrentHashMap`, `sync.Map` |

Atomics (`atomic_int`, `atomic_bool`, `atomic_decimal`, `atomic_ref<t>`) are in `std.io` and unchanged; every class here uses
them where a lock would be heavier. `mutex` and `semaphore` stay in `std.io.coroutines.sync`.

Every class carries its own documentation block (usage, rules, locking discipline, analogue in Go/Java/Kotlin); this file
explains how the pieces fit and why.

### Decisions worth knowing

* **Fairness.** Waiters of one resource are served first come first served and the resource is *handed over* (state is set
  for the next owner before it is woken), so nobody can slip in between. `select` chooses uniformly at random among cases that
  are ready at the same moment (Fisher-Yates over the cases; a deterministic LCG, so runs are reproducible), and among
  several selects waiting on one channel it is first come first served. `rw_lock` is writer-preferring *and* lets the readers
  that queued behind a writer in before the next writer, so neither side starves (tested with hog loops).
* **Timeouts everywhere.** Every blocking call has a `_for(ms)` form (`acquire_read_for`, `wait_for`, `take_for`, `call_for`,
  `run_for`, `receive_for`, `send_for`, ...) that answers false/null/-1 instead of hanging. A time out leaves nothing behind
  (the waiter is removed from the queue; a writer that times out lets the readers behind it in).
* **Cancellation is cooperative and never loses a hand-over.** A coroutine cancelled while waiting leaves the queue; if the
  resource was already handed to it the wait ends as a success and the cancellation is seen at the next cancellation point.
  A select that is cancelled while an element is being delivered either took it or did not: never both, never neither.
* **`select` needs its own channel.** The standard `channel<t>` queues plain waiters only; a select must queue itself in
  several channels and be woken by the first. `select_channel<t>` is a full channel (same two interfaces, same semantics,
  plus `receive_for` / `send_for`, no conflated mode) whose queues hold both kinds of waiter. The cheap path (no select
  involved) never touches the extra machinery. If the standard channel is ever given the same queue, `select_channel` can go;
  the shape of the change is in `doc/changes_pending/sync.md`.
* **How a select claims.** One `select_ticket` per `select()` call; its state (open / case n won / gave up) changes only under
  one private global lock, so "claim my ticket *and* the ticket of the select waiting on the other side" is one step (two
  selects meeting in a channel can never both end up without a partner). Lock order: one channel's lock, then the gate;
  nothing is taken under the gate; wake-ups happen after all locks are released. Plain operations (no select on the other
  side) never touch the gate.
* **context is cooperative.** It does not kill anything: `check()`, `done()` (an event, so it fits select), hooks, `attach(job)`
  (cancels a coroutine's job, interrupting its waits) and `run(block)` (a scope of its own that is cancelled with the context).
  The deadline timer is a coroutine of the global scope that *sleeps* (no thread), cancelled as soon as the context ends.
  `with_value` contexts share their parent's cancellation and cannot be cancelled themselves; keys are texts.
* **`single_flight`**: if the *leader* is cancelled, followers are not cancelled with it (Go's famous wart): one of them runs the
  work again. All other failures are shared (same exception object).
* **`error_group`**: only the first error counts; the group's context is cancelled, all running tasks are cancelled
  (`job.cancel`, so their sleeps end), tasks that wait for a slot or are submitted later do not run.
* **No `upgrade` in `rw_lock`, no reentrancy anywhere:** both are deadlock generators; the timed forms answer false instead.

## 3. Limits (honest list)

* Not built: `sync.Cond` (a condition variable; `event`, `wait_group`, `semaphore` and `select_channel` cover the uses, and a
  Cond is the classic source of lost wake-ups); a resettable event; `select` over the *standard* `channel<t>`;
  conflated `select_channel`; a context for `std.net.http` handlers (just `context.with_timeout(...)` in the handler).
* `selector` cannot name the same channel twice (a select that could send to itself is refused).
* Everything that waits on a *plain thread's first fiber* has the 8 ms polling granularity described above.
* `context.run` and the nesting-rule functions cannot be nested inside themselves on one fiber (runtime bug, see above).
* The tests were run on Windows x64 (interpreter and `-O` JIT) only; the Sharp code has no platform dependence, but ARM was
  not run.

## 4. Tests

`tests/suite/library/sync/`: `waiting` (event, wait_group, latch, barrier), `locks` (rw_lock, once, once_value, keyed_mutex),
`select` (channel, selector, selector stress), `context` (context, error_group), `collections` (single_flight, object_pool,
sharded_map), `stress` (threads and coroutines mixed, starvation, repeated racy set-ups). Highlights: exact counts after
many threads/coroutines; no-lost-wake-up loops (hundreds of rounds; a lost wake-up becomes a failed `wait_for`, not a hang);
cancellation storms (600 contexts cancelled from 6 threads while the parent is cancelled, every hook ran exactly once);
timers are gone after cancel (`global_scope.active_count()`); select exactness (every element exactly once, with
cancellations and timeouts racing the deliveries); starvation checks; deadlock-freedom (`with_keys` crossing transfers,
recursive read lock behind a waiting writer answers false). Tests that could hang run their tasks in `global_scope` and wait
with `wait_for(limit)`.

Run them with `bash test.sh` like the rest of the suite (the suite builds from the branch); the group names are
`suite.library.sync.*`.
