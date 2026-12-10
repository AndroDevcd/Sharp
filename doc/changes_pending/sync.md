# Pending changes: sync (std.sync)

## (a) Lines for doc/CHANGELIST.md, section "Standard library"

* `std.sync` (new module, manual `doc/SYNC.md`): concurrency primitives and `context`, for threads and coroutines alike, built on
  the runtime's wait queues (no busy waiting, every wait has a `_for(ms)` form)
  * `rw_lock`: read-write lock, writer-preferring, `try_acquire_*`, `acquire_*_for(ms)`, `downgrade`, `with_read` / `with_write`
  * `once`, `once_value<t>`: run / compute once; `once.retrying()`, `once_value<t>.retrying(...)`, `run_for`, `value_for`
  * `wait_group` (`add`, `done`, `go`, `wait`, `wait_for`), `count_down_latch`, `cyclic_barrier` (with action, `barrier_broken_exception`, `reset`)
  * `event` (one-shot broadcast signal), `select_channel<t>` and `selector`: `new selector().receive(c, {...}).send(c, v, {...}).on_event(e, {...}).on_done(ctx, {...}).after(ms, {...}).otherwise({...}).run()`; random choice among ready cases
  * `context`: `background`, `with_cancel`, `with_timeout`, `with_deadline`, `with_value`, `cancel`, `check`, `err`, `done()`, `on_cancel`, `attach(job)`, `run(block)`; `context_cancelled_exception`, `deadline_exceeded_exception`
  * `error_group` (`with_context`, `set_limit`, `go`, `go_with`, `try_go`, `wait`, `wait_result`): the first error cancels the rest
  * `single_flight<t>`, `keyed_mutex` (`with_keys` locks in sorted order), `object_pool<t>` (plain and `bounded`), `sharded_map<k, v>` (`compute`, `get_or_create`)

(No "Virtual machine" lines: no native code and no runtime change.)

## (b) Third party licences

None: no library was vendored.

## (c) Changes wanted in shared files

None required. Optional follow-up (not done, because `std/io/coroutines/channels/channel.sharp` is not part of this area): make
`channel<t>` select-capable so that `select_channel<t>` can be dropped. The shape is in `stdlib/std/sync/select_channel.sharp`:
queue `chan_node`s (plain waiter or select ticket) instead of bare `waiter`s in `senders` / `receivers`, claim them with
`chan_node.claim_queued(arrival, queued, result)` under the channel lock, wake them with `node.wake()` after the lock, and
add `enter_receive` / `enter_send`.

## Language findings (for the user, not changed)

* A lambda captures the variables of its function by reference and a loop body has no fresh variables per round, so tasks created
  in one loop all see the last value of a variable declared in the loop body (`key := "k" + i; launch({ -> use(key); })` uses
  the last key in every task). The library and its tests work around it with helper functions; the manual explains it.
* A file that imports both `std.io.fiber` and `std.io.coroutines` and calls `delay(ms)` silently gets the fiber one, which cannot be
  cancelled (found when a deadline timer would not stop). Write `std.io.coroutines#delay(ms)`. A compile warning for the ambiguity would help.
* `null` literal in `expect(x == null).should_be(true)` does not compile (`expect(<bool>)` has no `should_be`); `expect_true(x == null)` does.
