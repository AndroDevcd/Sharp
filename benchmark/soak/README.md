# The soak test

A real web service, a crowd that uses it, and a window that shows how it goes - to run for a day and see what happens.

- **The service** (`src/server`, `src/api`): a small social network written the way a user of the library writes one: ONE interface
  (`src/api/social.sharp`) with `@api @server`, `@json` classes, the generated `social_server` asked an object that implements the
  interface (`social_app.sharp`). Accounts, posts, follows, likes, comments, a feed, search. All in memory and all **bounded**
  (5,000 accounts, at most 30 posts each, 100 follows, 40 likes and 20 comments a post), so memory should settle; a climb is the
  language's or the library's.
- **The crowd** (`src/load`): virtual users, each with one account and one connection. A cycle is `me` (always), then three to six
  actions drawn by weight (feed, profile, search, post, like, comment, follow ...). The load is a constant rate (10,000 requests
  a second, not a maximum), with a burst of 3x for 2 minutes every hour and 2 quiet minutes every 6 hours (idle connections close
  and must come back). Every answer about the user's own data is checked against the load generator's exact record of it (`wrong`
  in the files is an answer that disagreed). A hostile client every 7 seconds (cut-off request, garbage, a head too large, bad JSON,
  a slow one, one that leaves without reading, a body far too large); afterwards the server must still answer.
- **The window** (`src/monitor`): charts of the files below, read as they grow. `STALE` in red when nothing new has arrived for 30 s.

## Files of a run (JSON lines, one object a line, appended every 10 s, so a crash leaves everything before it)

| file | written by | holds |
|---|---|---|
| `server.jsonl` | the server | requests, 5xx answers, memory (objects, limit, process), GC pauses and counts, threads, CPU, data sizes |
| `load.jsonl` | the load generator | rate, totals (sent / ok / failed / timeouts / wrong), p50 p90 p99 p99.9 max latency, how far behind schedule, the mix of actions |
| `events.jsonl` | both | what went wrong (the first 300, then one in a hundred), and what was started and ended |

A run starts in an EMPTY folder; the launcher refuses one that already holds files.

## Run it (Windows, the installed Sharp)

```
sharpc -P benchmark\soak -O
powershell -File benchmark\soak\run.ps1 -Folder C:\soak\day1                  # 24 hours, 10,000 requests a second, the server with 2 GB
sharp benchmark\soak\build\outputs\soak monitor C:\soak\day1                   # the window, any time, as often as you like
```

`run.ps1 -Seconds 600` is a ten-minute run. The settings are in `src/load/load_config.sharp` (rate, users, bursts, quiet time, hostile
clients, seed ...). Keep the PC awake (power settings: never sleep) and leave Windows Update alone for the day.

`tools/fake_run.py <folder> --hours 3 --live` writes FAKE files to look at the window with; never point a real run at that folder.

## Tests

`sharpc -L benchmark\soak\src\monitor -tests -run benchmark\soak\tests\monitor_tests.sharp` - the monitor's reading of the files.
