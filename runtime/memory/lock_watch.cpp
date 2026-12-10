//
// LOCK WATCH (lock_watch.h says what it is for)
//
// One mutex (`watch_mut`) guards everything in here. That is fine because none of it runs in a program built
// without -profile, and a program built with it asks for a lock only where it takes one: the cost is a few
// hundred nanoseconds per block, the price of knowing.
//
#include "lock_watch.h"
#include "sharp_object.h"
#include "../multitasking/fiber/fiber.h"
#include "../multitasking/scheduler/scheduler.h"
#include "../multitasking/thread/sharp_thread.h"
#include "../types/sharp_function.h"
#include "../console_helper.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

std::atomic<bool> lock_watch_on { false };

static int64_t nanos_now() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct site_stats {
    sharp_function *fun;
    Int pc;
    uint64_t acquired = 0, waited = 0;
    int64_t wait_total = 0, wait_max = 0, held_total = 0, held_max = 0;
};

/** a fiber that is waiting for a lock right now */
struct waiting_fiber {
    fib_mutex *mut;
    int64_t since;
    int site;           // where it waits
    std::string name;
};

static std::mutex watch_mut;
static std::vector<site_stats> sites;
static std::map<std::pair<sharp_function*, Int>, int> site_ids;
static std::unordered_map<uInt, waiting_fiber> waiting;
static std::vector<std::vector<uInt>> reported_cycles;       // a deadlock is told once

void lock_watch_enable() {
    lock_watch_on.store(true);
}

/** the site of the LOCK the running fiber is at (watch_mut held) */
static int site_of_running(fiber *task) {
    sharp_function *fun = task->current;
    Int pc = (Int)(task->pc - task->rom);
    auto key = std::make_pair(fun, pc);
    auto found = site_ids.find(key);
    if(found != site_ids.end()) return found->second;
    site_stats made;
    made.fun = fun;
    made.pc = pc;
    sites.push_back(made);
    int id = (int) sites.size() - 1;
    site_ids[key] = id;
    return id;
}

/** "http_server.serve, line 212" - the function as a reader knows it, and the line of the pc */
static std::string describe_site(sharp_function *fun, Int pc) {
    if(fun == nullptr) return "?";
    std::string name = fun->fullName;
    size_t made = name.find('$');
    if(made != std::string::npos) name.erase(made);
    Int line = -1;
    for(Int i = 0; i < fun->lineTable.size; i++) {
        auto info = fun->lineTable.node_at(i)->data;
        if(info.pc > pc) break;
        line = info.line_number;
    }
    if(line >= 0) name += ", line " + std::to_string((long long) line);
    return name;
}

static std::string milliseconds(int64_t nanos) {
    char text[32];
    snprintf(text, sizeof(text), "%.2f ms", (double) nanos / 1e6);
    return text;
}

void lock_watch_acquired(fiber *task, held_lock &entry) {
    std::lock_guard<std::mutex> guard(watch_mut);
    const int64_t now = nanos_now();
    int id = site_of_running(task);
    site_stats &stats = sites[id];
    stats.acquired++;
    auto it = waiting.find(task->id);
    if(it != waiting.end()) {
        int64_t waited = now - it->second.since;
        stats.waited++;
        stats.wait_total += waited;
        stats.wait_max = std::max(stats.wait_max, waited);
        waiting.erase(it);
    }
    entry.site = id;
    entry.since = now;
}

void lock_watch_released(const held_lock &entry) {
    if(entry.site < 0) return;
    std::lock_guard<std::mutex> guard(watch_mut);
    int64_t held = nanos_now() - entry.since;
    site_stats &stats = sites[entry.site];
    stats.held_total += held;
    stats.held_max = std::max(stats.held_max, held);
}

// ---------------------------------------------------------------------------
// who waits for whom
// ---------------------------------------------------------------------------

struct fiber_view {
    uInt id;
    std::string name;
    Int waits_for_owner;                        // the id of the fiber that holds the lock it waits for; -1: it waits for none
    fib_mutex *waits_for;
    std::vector<std::pair<fib_mutex*, int>> holds;   // the locks it holds, and the site each was taken at
};

static void view_fiber(fiber *task, void *into) {
    auto *views = (std::vector<fiber_view>*) into;
    fiber_view view;
    view.id = task->id;
    view.name = task->name;
    fib_mutex *wanted = task->f_lock;
    view.waits_for = wanted;
    view.waits_for_owner = wanted == nullptr ? -1 : wanted->id;
    for(Int i = 0; i < task->heldCount; i++) {
        if(task->held[i].site >= 0) view.holds.push_back(std::make_pair(task->held[i].mut, task->held[i].site));
    }
    views->push_back(view);
}

static const fiber_view *find_view(const std::vector<fiber_view> &views, uInt id) {
    for(const fiber_view &view : views) {
        if(view.id == id) return &view;
    }
    return nullptr;
}

/** the site where `holder` took `mut`, as text; "?" when it is not known */
static std::string holder_site(const fiber_view &holder, fib_mutex *mut) {
    for(auto &held : holder.holds) {
        if(held.first == mut && held.second >= 0 && held.second < (int) sites.size()) {
            return describe_site(sites[held.second].fun, sites[held.second].pc);
        }
    }
    return "?";
}

void lock_watch_blocked(fiber *task, fib_mutex *mut) {
    std::vector<fiber_view> views;
    {
        std::lock_guard<std::mutex> guard(watch_mut);
        if(waiting.count(task->id)) return;     // it came again: already known
        waiting_fiber record;
        record.mut = mut;
        record.since = nanos_now();
        record.site = site_of_running(task);
        record.name = task->name;
        waiting[task->id] = record;
    }
    // the others' state, taken with the scheduler's lock held (their holders and what they wait for may still change
    // while it is read: a cycle is only reported when the walk is closed in this one picture of them)
    sched_visit_fibers(view_fiber, &views);

    std::vector<uInt> path;
    uInt at = task->id;
    for(int step = 0; step < 256; step++) {
        path.push_back(at);
        const fiber_view *view = find_view(views, at);
        if(view == nullptr) return;
        Int next = view->waits_for_owner;
        if(at == task->id && view->waits_for == nullptr) next = mut->id;      // (not yet in the picture: it is about to wait)
        if(next < 0) return;
        auto seen = std::find(path.begin(), path.end(), (uInt) next);
        if(seen != path.end()) {
            std::vector<uInt> cycle(seen, path.end());
            std::lock_guard<std::mutex> guard(watch_mut);
            std::vector<uInt> sorted = cycle;
            std::sort(sorted.begin(), sorted.end());
            for(auto &told : reported_cycles) {
                if(told == sorted) return;
            }
            reported_cycles.push_back(sorted);

            std::string text = "deadlock: " + std::to_string(cycle.size()) + " fiber(s) wait for each other\n";
            for(uInt id : cycle) {
                const fiber_view *waiter = find_view(views, id);
                auto record = waiting.find(id);
                std::string where = record == waiting.end() ? "?" : describe_site(sites[record->second.site].fun, sites[record->second.site].pc);
                Int owner_id = (id == task->id && waiter->waits_for == nullptr) ? mut->id : waiter->waits_for_owner;
                const fiber_view *owner = find_view(views, (uInt) owner_id);
                fib_mutex *wanted = (id == task->id && waiter->waits_for == nullptr) ? mut : waiter->waits_for;
                text += "  fiber " + std::to_string((unsigned long long) id) + (waiter->name.empty() ? "" : " \"" + waiter->name + "\"")
                        + " waits at " + where + " for a lock that fiber " + std::to_string((long long) owner_id)
                        + (owner != nullptr ? " took at " + holder_site(*owner, wanted) : std::string()) + "\n";
            }
            console_output_flush();
            fprintf(stderr, "%s", text.c_str());
            fflush(stderr);
            return;
        }
        at = (uInt) next;
    }
}

// ---------------------------------------------------------------------------
// the table, when the program ends
// ---------------------------------------------------------------------------

void lock_watch_at_exit() {
    if(!lock_watch_on.load()) return;

    std::vector<fiber_view> views;
    sched_visit_fibers(view_fiber, &views);

    std::lock_guard<std::mutex> guard(watch_mut);
    std::vector<const site_stats*> rows;
    uint64_t acquired = 0, waited = 0;
    for(const site_stats &stats : sites) {
        if(stats.acquired == 0) continue;
        rows.push_back(&stats);
        acquired += stats.acquired;
        waited += stats.waited;
    }
    if(rows.empty() && waiting.empty()) return;

    std::sort(rows.begin(), rows.end(), [](const site_stats *a, const site_stats *b) {
        if(a->wait_total != b->wait_total) return a->wait_total > b->wait_total;
        return a->held_total > b->held_total;
    });

    std::string out = "\nlocks: " + std::to_string(rows.size()) + " place(s) with a lock(), "
                      + std::to_string((unsigned long long) acquired) + " block(s) entered, "
                      + std::to_string((unsigned long long) waited) + " had to wait first\n";
    if(!rows.empty()) {
        char head[200];
        snprintf(head, sizeof(head), "  %10s %8s %12s %12s %12s %12s   %s\n", "entered", "waited", "wait total", "wait max", "held total", "held max", "where");
        out += head;
    }
    size_t shown = 0;
    for(const site_stats *stats : rows) {
        if(shown++ == 40) { out += "  ... and " + std::to_string(rows.size() - 40) + " more place(s)\n"; break; }
        char line[400];
        snprintf(line, sizeof(line), "  %10llu %8llu %12s %12s %12s %12s   %s\n",
                 (unsigned long long) stats->acquired, (unsigned long long) stats->waited,
                 milliseconds(stats->wait_total).c_str(), milliseconds(stats->wait_max).c_str(),
                 milliseconds(stats->held_total).c_str(), milliseconds(stats->held_max).c_str(),
                 describe_site(stats->fun, stats->pc).c_str());
        out += line;
    }
    if(!waiting.empty()) {
        out += "still waiting for a lock when the program ended:\n";
        const int64_t now = nanos_now();
        for(auto &entry : waiting) {
            const waiting_fiber &record = entry.second;
            std::string who = "fiber " + std::to_string((unsigned long long) entry.first) + (record.name.empty() ? "" : " \"" + record.name + "\"");
            out += "  " + who + " at " + describe_site(sites[record.site].fun, sites[record.site].pc)
                   + ", for " + milliseconds(now - record.since);
            Int owner_id = record.mut->id;
            const fiber_view *owner = owner_id < 0 ? nullptr : find_view(views, (uInt) owner_id);
            if(owner_id >= 0) {
                out += "; the lock is held by fiber " + std::to_string((long long) owner_id);
                if(owner != nullptr) out += ", taken at " + holder_site(*owner, record.mut);
            }
            out += "\n";
        }
    }
    console_output_flush();
    fwrite(out.data(), 1, out.size(), stdout);
    fflush(stdout);
}
