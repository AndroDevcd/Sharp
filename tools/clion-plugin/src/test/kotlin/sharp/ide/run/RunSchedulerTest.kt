package sharp.ide.run

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.concurrent.CountDownLatch
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

/** Debounce, one run at a time, one queued run: the scheduler with a fake "run" and short delays. */
class RunSchedulerTest {
    private val executor = Executors.newScheduledThreadPool(2)
    private val delay = 60L

    @After fun stop() {
        executor.shutdownNow()
    }

    /** A fake run that records its start and finishes only when told. */
    private class FakeRuns {
        val started = AtomicInteger()
        val running = AtomicInteger()
        val mostAtOnce = AtomicInteger()
        var release = CountDownLatch(0)
        val firstStarted = CountDownLatch(1)

        fun start(finished: () -> Unit) {
            started.incrementAndGet()
            mostAtOnce.accumulateAndGet(running.incrementAndGet()) { a, b -> maxOf(a, b) }
            firstStarted.countDown()
            Thread {
                release.await(5, TimeUnit.SECONDS)
                running.decrementAndGet()
                finished()
            }.start()
        }
    }

    private fun waitUntil(what: String, condition: () -> Boolean) {
        val end = System.currentTimeMillis() + 5000
        while (!condition()) {
            if (System.currentTimeMillis() > end) throw AssertionError("timed out waiting for $what")
            Thread.sleep(5)
        }
    }

    @Test fun aBurstOfRequestsIsOneRun() {
        val runs = FakeRuns()
        val scheduler = RunScheduler(executor, { delay }, runs::start)
        repeat(10) { scheduler.request(); Thread.sleep(10) }                 // all within the debounce window
        waitUntil("the run") { runs.started.get() == 1 }
        waitUntil("idle") { scheduler.currentState() == RunScheduler.State.IDLE }
        Thread.sleep(delay * 3)
        assertEquals(1, runs.started.get())
    }

    @Test fun aRequestDuringARunQueuesExactlyOneMoreRunAfterIt() {
        val runs = FakeRuns()
        runs.release = CountDownLatch(1)
        val scheduler = RunScheduler(executor, { delay }, runs::start)
        scheduler.request()
        assertTrue(runs.firstStarted.await(5, TimeUnit.SECONDS))
        repeat(5) { scheduler.request() }                                      // five saves while it runs
        assertEquals(RunScheduler.State.RUNNING, scheduler.currentState())
        assertEquals(1, runs.started.get())                                    // the running one was not disturbed
        runs.release.countDown()
        waitUntil("the queued run") { runs.started.get() == 2 }
        waitUntil("idle") { scheduler.currentState() == RunScheduler.State.IDLE }
        Thread.sleep(delay * 3)
        assertEquals(2, runs.started.get())                                    // five requests made ONE more run
        assertEquals(1, runs.mostAtOnce.get())                                 // never two at once
    }

    @Test fun immediateSkipsTheDebounce() {
        val runs = FakeRuns()
        val scheduler = RunScheduler(executor, { 60_000 }, runs::start)
        scheduler.request(immediate = true)
        waitUntil("an immediate run") { runs.started.get() == 1 }
    }

    @Test fun anImmediateRequestDuringARunMakesTheNextOneStartAtOnce() {
        val runs = FakeRuns()
        runs.release = CountDownLatch(1)
        var wait = 0L
        val scheduler = RunScheduler(executor, { wait }, runs::start)
        scheduler.request()
        assertTrue(runs.firstStarted.await(5, TimeUnit.SECONDS))
        wait = 60_000                                                          // the debounce would hold the next run back
        scheduler.request(immediate = true)
        runs.release.countDown()
        waitUntil("the run that follows at once") { runs.started.get() == 2 }
    }

    @Test fun aLongDelayHoldsTheRunBack() {
        val runs = FakeRuns()
        val scheduler = RunScheduler(executor, { 60_000 }, runs::start)
        scheduler.request()
        Thread.sleep(150)
        assertEquals(0, runs.started.get())
        assertEquals(RunScheduler.State.WAITING, scheduler.currentState())
        scheduler.dispose()
        assertEquals(RunScheduler.State.IDLE, scheduler.currentState())
    }

    @Test fun aStartThatThrowsDoesNotLeaveTheSchedulerStuck() {
        val calls = AtomicInteger()
        val scheduler = RunScheduler(executor, { 10 }) { finished ->
            if (calls.incrementAndGet() == 1) throw IllegalStateException("cannot start")
            finished()
        }
        scheduler.request()
        waitUntil("idle after the failed start") { calls.get() == 1 && scheduler.currentState() == RunScheduler.State.IDLE }
        scheduler.request()
        waitUntil("the second run") { calls.get() == 2 }
    }

    @Test fun afterDisposeNothingStarts() {
        val runs = FakeRuns()
        val scheduler = RunScheduler(executor, { 10 }, runs::start)
        scheduler.dispose()
        scheduler.request()
        Thread.sleep(100)
        assertEquals(0, runs.started.get())
    }

    /** "Recompile Sharp Program": a run that never reports back must not keep every later run waiting. */
    @Test fun restartStartsANewRunAlthoughTheOneGoingNeverEnds() {
        val started = AtomicInteger()
        val ends = java.util.concurrent.CopyOnWriteArrayList<() -> Unit>()
        val scheduler = RunScheduler(executor, { delay }) { finished -> started.incrementAndGet(); ends += finished }

        scheduler.request(immediate = true)
        waitUntil("the first run") { started.get() == 1 }
        // it never reports back: a request only queues behind it, for ever
        scheduler.request(immediate = true)
        Thread.sleep(delay * 3)
        assertEquals(1, started.get())
        assertEquals(RunScheduler.State.RUNNING, scheduler.currentState())

        scheduler.restart()
        waitUntil("the run after restart") { started.get() == 2 }

        // the forgotten run ends late: it is ignored - the second run is still the one that is going
        ends[0]()
        assertEquals(RunScheduler.State.RUNNING, scheduler.currentState())
        ends[1]()
        waitUntil("idle") { scheduler.currentState() == RunScheduler.State.IDLE }
        Thread.sleep(delay * 3)
        assertEquals(2, started.get())
    }

    @Test fun restartFromIdleIsOneRunAtOnce() {
        val runs = FakeRuns()
        val scheduler = RunScheduler(executor, { 5000L }, runs::start)        // (the debounce would be five seconds)
        scheduler.restart()
        waitUntil("the run") { runs.started.get() == 1 }
        waitUntil("idle") { scheduler.currentState() == RunScheduler.State.IDLE }
        assertEquals(1, runs.started.get())
    }

    /** A run that reports its end a second time, late, must not end the run that came after it. */
    @Test fun aLateSecondReportOfAnEndedRunDoesNotEndTheNextOne() {
        val started = AtomicInteger()
        val ends = java.util.concurrent.CopyOnWriteArrayList<() -> Unit>()
        val scheduler = RunScheduler(executor, { delay }) { finished -> started.incrementAndGet(); ends += finished }

        scheduler.request(immediate = true)
        waitUntil("the first run") { started.get() == 1 }
        ends[0]()                                                    // the first run ends
        waitUntil("idle") { scheduler.currentState() == RunScheduler.State.IDLE }

        scheduler.request(immediate = true)
        waitUntil("the second run") { started.get() == 2 }
        ends[0]()                                                    // ... and the first reports its end AGAIN
        assertEquals(RunScheduler.State.RUNNING, scheduler.currentState())

        // a request now only queues behind the second run: no third run beside it
        scheduler.request(immediate = true)
        Thread.sleep(delay * 3)
        assertEquals(2, started.get())
        ends[1]()
        waitUntil("the queued run") { started.get() == 3 }
    }
}
