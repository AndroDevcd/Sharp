#!/usr/bin/env python3
"""
Fake files for the soak monitor: server.jsonl, load.jsonl and events.jsonl in a folder, in the format the real run writes
(one JSON object per line, a line every `--interval` seconds). For trying the monitor without waiting for a run.

    python fake_run.py <folder> [--hours 3] [--interval 10] [--live] [--every 3] [--seed 1]

    --hours H     the history written at once (as if the run had been going for H hours; the newest line is "now")
    --live        after the history, keep appending a line to each file every `--every` seconds (real time; the lines
                  are stamped with the real time, so the monitor's STALE rule works on them; their numbers go on as if `--interval`
                  seconds had passed) until Ctrl+C
    --stall       leave a hole of two minutes in the middle of the history (a run that hung and went on)
    --end         end the history with a "done" line (a run that ended on purpose)
    --plain       leave out every optional field (the files of the first version of the run)

All the optional fields are written (the server's collector window figures, its own handler times, the status totals, the
load generator's own health and the per-action times); `--plain` leaves them out, as a run of the first version wrote.

What the numbers do: the data sizes and the memory level off (the bounded store), latency has a spike at 40% of the history, a
burst phase every hour, and a few errors and events.
"""
import argparse, json, math, os, random, sys, time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("folder")
    ap.add_argument("--hours", type=float, default=3.0)
    ap.add_argument("--interval", type=float, default=10.0)
    ap.add_argument("--live", action="store_true")
    ap.add_argument("--every", type=float, default=3.0)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--stall", action="store_true")
    ap.add_argument("--end", action="store_true")
    ap.add_argument("--plain", action="store_true")
    args = ap.parse_args()

    random.seed(args.seed)
    os.makedirs(args.folder, exist_ok=True)
    for name in ("server.jsonl", "load.jsonl", "events.jsonl"):
        open(os.path.join(args.folder, name), "w").close()

    step = int(args.interval * 1000)
    lines = int(args.hours * 3600 / args.interval)
    now = int(time.time() * 1000)
    start = now - lines * step

    state = Fake(start, step, args.stall, lines, args.plain)
    srv = open(os.path.join(args.folder, "server.jsonl"), "a")
    lod = open(os.path.join(args.folder, "load.jsonl"), "a")
    evt = open(os.path.join(args.folder, "events.jsonl"), "a")

    def write(i, last=False, real=False):
        server, load, events = state.line(i, last, int(time.time() * 1000) if real else None)
        if server is not None:
            srv.write(json.dumps(server) + "\n")
            lod.write(json.dumps(load) + "\n")
        for e in events:
            evt.write(json.dumps(e) + "\n")
        for f in (srv, lod, evt):
            f.flush()

    for i in range(lines):
        write(i, last=(args.end and i == lines - 1 and not args.live))
    print("history: %d lines in %s" % (lines, args.folder))

    if args.live:
        i = lines
        print("live: a line every %.1f s, Ctrl+C stops" % args.every)
        try:
            while True:
                time.sleep(args.every)
                write(i, real=True)
                i += 1
        except KeyboardInterrupt:
            pass


class Fake:
    """the numbers of a run that is healthy, with a few things going wrong on purpose"""

    def __init__(self, start, step, stall, lines, plain=False):
        self.start, self.step, self.stall, self.lines = start, step, stall, lines
        self.plain = plain
        self.sent = self.ok = self.failed = self.timeouts = self.wrong = 0
        self.requests = self.errors = 0
        self.collections = self.full = 0
        self.gc_total = 0.0
        self.cpu = 0.0
        self.longest = 3.0
        self.codes = {"200": 0, "201": 0, "204": 0, "400": 0, "401": 0, "403": 0, "404": 0, "409": 0, "422": 0, "429": 0, "5xx": 0, "other": 0}
        self.own_cpu = 0.0
        self.own_longest = 2.0
        self.first_stall = int(lines * 0.55)
        self.spike = int(lines * 0.40)

    def line(self, i, last=False, real_t=None):
        t = real_t if real_t is not None else self.start + i * self.step
        if self.stall and self.first_stall <= i < self.first_stall + int(120000 / self.step):
            return None, None, []
        seconds = i * self.step / 1000.0
        hour = (seconds / 3600.0) % 1.0
        phase = "burst" if 0.50 <= hour < 0.53 else ("quiet" if 0.80 <= hour < 0.83 else "steady")
        target = {"steady": 10000, "burst": 40000, "quiet": 500}[phase]
        spiking = self.spike <= i < self.spike + 12
        rate = target * random.uniform(0.985, 1.0) * (0.55 if spiking else 1.0)
        window = self.step / 1000.0
        done = int(rate * window)
        f = 1 if random.random() < 0.02 else 0
        to = 3 if spiking else 0
        wr = 1 if random.random() < 0.004 else 0
        self.sent += done
        self.failed += f
        self.timeouts += to
        self.wrong += wr
        self.ok += done - f - to - wr
        p50 = random.uniform(0.35, 0.5) * (4 if spiking else 1) * (3 if phase == "burst" else 1)
        p99 = p50 * random.uniform(4, 7) * (6 if spiking else 1)
        p999 = p99 * random.uniform(1.5, 3)
        mx = p999 * random.uniform(1.2, 4)
        load = {
            "t": t, "elapsed": round(seconds, 1), "phase": phase, "target": target, "rate": round(rate, 1),
            "sent": self.sent, "ok": self.ok, "failed": self.failed, "timeouts": self.timeouts, "wrong": self.wrong,
            "behind_ms": round(random.uniform(0, 3) + (900 if spiking else 0), 1),
            "p50": round(p50, 3), "p90": round(p50 * 2.2, 3), "p99": round(p99, 3), "p999": round(p999, 3), "max": round(mx, 3),
            "users": 400,
            "actions": {"feed": int(done * 0.45), "profile": int(done * 0.2), "search": int(done * 0.15),
                        "post": int(done * 0.1), "follow": int(done * 0.1)},
            "action_p50": {"feed": round(p50 * 1.4, 3), "profile": round(p50 * 0.8, 3), "search": round(p50 * 2.5, 3),
                           "post": round(p50 * 1.1, 3), "follow": round(p50 * 0.9, 3)},
            "action_p99": {"feed": round(p99 * 1.3, 3), "profile": round(p99 * 0.7, 3), "search": round(p99 * 2.2, 3),
                           "post": round(p99 * 1.0, 3), "follow": round(p99 * 0.8, 3)},
        }
        self.requests += done
        self.errors += f
        # the answers by code: nearly all 200, some 201 and 204, a few of the caller's mistakes, the server's 500s are `f`
        self.codes["200"] += int(done * 0.80)
        self.codes["201"] += int(done * 0.12)
        self.codes["204"] += int(done * 0.07)
        self.codes["404"] += random.randint(5, 20)
        self.codes["409"] += random.randint(0, 6)
        self.codes["401"] += random.randint(0, 3)
        self.codes["400"] += random.randint(0, 2)
        self.codes["429"] += random.randint(300, 500) if phase == "burst" else 0
        self.codes["5xx"] += f
        self.codes["other"] += 0
        level = 1 - math.exp(-seconds / 1800.0)             # levels off: the store is bounded
        young = random.randint(40, 60) if phase != "quiet" else random.randint(2, 6)
        full = 1 if random.random() < 0.05 else 0
        self.collections += young + full
        self.full += full
        pause = random.uniform(1.0, 4.0) + (40 if full else 0)
        self.longest = max(self.longest, pause)
        self.gc_total += pause * (young + full) * 0.2
        self.cpu += window * (6.0 * rate / 10000.0 + random.uniform(0, 0.3))
        window_max = pause + random.uniform(0, 2)
        slow = (random.randint(1, 4) if full else 0) + (random.randint(0, 2) if spiking else 0)
        srv50 = p50 * random.uniform(0.55, 0.7)
        srv99 = srv50 * random.uniform(4, 6) * (6 if spiking else 1)
        self.own_cpu += window * random.uniform(0.9, 1.6)
        self.own_longest = max(self.own_longest, window_max * 0.4)
        sawtooth = 20 * ((i % 40) / 40.0)
        memory = 60 + 140 * level + sawtooth
        server = {
            "t": t + 40, "up": round(seconds + 5, 1), "requests": self.requests, "errors": self.errors,
            "memory_mb": round(memory, 1), "memory_limit_mb": 2048, "pressure": round(memory / 2048, 4),
            "rss_mb": -1 if i % 97 == 0 and i > 0 else round(memory * 1.6 + 30, 1),
            "threads": 34, "open_files": 420 + random.randint(0, 6), "gc_collections": self.collections, "gc_full": self.full,
            "gc_longest_ms": round(self.longest, 2), "gc_last_ms": round(pause, 2), "gc_total_ms": round(self.gc_total, 1),
            "cpu_s": round(self.cpu, 2), "users": int(5000 * level), "posts": int(100000 * level), "follows": int(60000 * level),
            "comments": int(80000 * level), "likes": int(250000 * level), "sessions": int(380 + 20 * math.sin(i / 7.0)),
            "gc_window_max_ms": round(window_max, 2), "gc_slow_pauses": slow,
            "srv_p50": round(srv50, 3), "srv_p90": round(srv50 * 2.1, 3), "srv_p99": round(srv99, 3),
            "srv_p999": round(srv99 * 2.0, 3), "srv_max": round(srv99 * 3.5, 3),
            "status": dict(self.codes),
        }
        load.update({
            "own_memory_mb": round(45 + 25 * level + random.uniform(0, 6), 1), "own_rss_mb": round(110 + 40 * level, 1),
            "own_threads": 22, "own_cpu_s": round(self.own_cpu, 2),
            "own_gc_window_max_ms": round(window_max * 0.4, 2), "own_gc_longest_ms": round(self.own_longest, 2),
        })
        if self.plain:
            for name in ("gc_window_max_ms", "gc_slow_pauses", "srv_p50", "srv_p90", "srv_p99", "srv_p999", "srv_max", "status"):
                server.pop(name, None)
            for name in ("own_memory_mb", "own_rss_mb", "own_threads", "own_cpu_s", "own_gc_window_max_ms", "own_gc_longest_ms",
                         "action_p50", "action_p99"):
                load.pop(name, None)
        events = []
        if f:
            events.append({"t": t + 100, "kind": "error", "text": "GET /feed answered 500 for user u%d" % random.randint(1, 5000)})
        if wr:
            events.append({"t": t + 120, "kind": "wrong", "text": "profile of u%d had %d follows, the model says %d" % (random.randint(1, 5000), 41, 40)})
        if spiking and i == self.spike:
            events.append({"t": t + 50, "kind": "chaos", "text": "chaos: 200 slow readers connected"})
        if i == 0:
            events.append({"t": t + 10, "kind": "info", "text": "run started: 400 users, 10000 requests a second"})
        if last:
            load["phase"] = "done"
            events.append({"t": t + 200, "kind": "info", "text": "run ended on purpose"})
        return server, load, events


if __name__ == "__main__":
    main()
