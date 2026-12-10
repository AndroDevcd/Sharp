//
// LOCK WATCH: what the `lock(x) { }` blocks of a program did - who waited, for how long, who holds what.
//
// The compiler asks for it with `sharpc -profile` (also `-profile all`, `-profile locks`, `-profile marked,locks`):
// it marks the program's entry function with flag_watches_locks, and the VM that loads the file switches the
// watch on (lock_watch_enable). A program built without it never calls anything in here: every hook below is
// behind one look at `lock_watch_on`, a flag that is false.
//
// WHAT IS KEPT. For every place a `lock` is written (the function and the pc of its LOCK instruction, a "site"):
//
//      acquired        how often the block was entered (a block inside a lock the fiber already holds is not counted)
//      waited          how often the fiber had to wait first
//      wait total/max  how long it waited, over all of them / at the longest
//      held total/max  how long it stayed inside, over all of them / at the longest
//
// A DEADLOCK is found the moment a fiber is about to wait: from the lock it wants, to the fiber that holds it,
// to the lock THAT one waits for, and so on. When the walk comes back to a fiber it has been through, they all
// wait for each other: one report on stderr names each of them, where it waits and who holds what it wants.
// (The program then hangs as it would have anyway; the report is what is new.)
//
// WHEN THE PROGRAM ENDS - or is asked to stop, so closing a program that hangs is the dump - the table of the sites
// is written after the timing table, and the fibers still waiting for a lock are listed with the fiber that holds it.
//
#ifndef SHARP_LOCK_WATCH_H
#define SHARP_LOCK_WATCH_H

#include <atomic>

class fiber;
struct fib_mutex;
struct held_lock;

/** true when the program was built to watch its locks; every hook is behind a look at this */
extern std::atomic<bool> lock_watch_on;

/** the loader found flag_watches_locks on a function */
void lock_watch_enable();

/** `task` took `mut` (a block of its own, not one inside a lock it holds): `entry` is its record in fiber::held */
void lock_watch_acquired(fiber *task, held_lock &entry);

/** `task` could not take `mut` and is about to wait (it comes again, and gets here only the first time): looks for a deadlock */
void lock_watch_blocked(fiber *task, fib_mutex *mut);

/** a block ended (or an exception left it): `entry` is its record */
void lock_watch_released(const held_lock &entry);

/** the program ends: the table, and who still waits */
void lock_watch_at_exit();

#endif //SHARP_LOCK_WATCH_H
