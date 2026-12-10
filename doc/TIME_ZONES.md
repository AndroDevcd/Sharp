# Time zones (std.time)

`std.time` was a java.time-style library with fixed offsets only (`zone_offset`, `offset_date_time`). It now has real
time zones: names such as `Europe/Paris`, daylight saving, the history back to the local mean times of the 1800s, and the
rules that keep running into the far future. The classes are the ones of java.time:

| class | what it is | java.time |
|---|---|---|
| `zone_id` | the name of a zone: a region (`Europe/Paris`), an offset (`+02:00`), or `UTC+2`; `system_default()` | `ZoneId` |
| `zone_rules` | the offsets of one zone over time: `offset_at`, `valid_offsets`, `next_transition`, ... | `ZoneRules` |
| `zone_offset_transition` | one change of offset (a gap or an overlap) | `ZoneOffsetTransition` |
| `zoned_date_time` | date, time, zone and offset together; the arithmetic that knows about daylight saving | `ZonedDateTime` |
| `zone_text` | the zone letters of patterns (`VV`, `z`, `O`) for `format` / `parse` | part of `DateTimeFormatter` |
| `zone_database` | the bundled database and the list of names | (the tzdb provider) |

```sharp
import ( std.time )

ny := zone_id.of("America/New_York");
a := zoned_date_time.of(date_time.of(2024, 3, 9, 12, 0), ny);   // 2024-03-09T12:00:00-05:00[America/New_York]
a.plus_days(1)       // 2024-03-10T12:00:00-04:00[...]   the same time tomorrow (23 real hours)
a.plus_hours(24)     // 2024-03-10T13:00:00-04:00[...]   24 real hours later
a.with_zone_same_instant(zone_id.of("Europe/Paris"))      // 2024-03-09T18:00:00+01:00[Europe/Paris]

zoned_date_time.of(date_time.of(2024, 3, 10, 2, 30), ny)  // in the gap -> 03:30-04:00
zoned_date_time.of(date_time.of(2024, 11, 3, 1, 30), ny)  // in the overlap -> 01:30-04:00 (the earlier)
   .with_later_offset_at_overlap()                        //                   01:30-05:00

instant.now().at_zone(zone_id.system_default())
zoned_date_time.parse("2024-03-10T03:30:00-04:00[America/New_York]")
a.format("yyyy-MM-dd HH:mm z (VV)")                       // "2024-03-09 12:00 EST (America/New_York)"
```

## The rules of java.time, which this follows

* A local time that does not exist (a **gap**: the clocks jump forward) is moved forward by the length of the gap.
* A local time that exists twice (an **overlap**: the clocks go back) takes the earlier offset, unless `of_local(..., preferred)` or
  `with_later_offset_at_overlap()` says otherwise.
* `plus_days / weeks / months / years` and `plus(period)` work on the local date and time, then resolve it as above, keeping the
  current offset where the overlap allows it. A day is "the same time tomorrow", whatever its length.
* `plus_hours / minutes / seconds / nanos` and `plus(duration)` work on the time line.
* A value built from an offset **and** a zone (`parse`, `of_instant`) names a moment; it is shown in the zone.
* `==` needs the same moment, the same local fields and the same zone; `is_same_instant` looks only at the moment.

`zone_rules` answers the questions a calendar needs: `offset_at(instant)`, `is_daylight_saving`, `standard_offset`,
`daylight_saving` (30 minutes on Lord Howe Island), `abbreviation_at` (`CET`, `CEST`, `EST`, `PST`, `+0545`),
`valid_offsets(local)` (none, one, two), `transition_at(local)`, `next_transition` / `previous_transition`,
`transitions_between(from, to)` (also for the years the rules produce by formula), `is_fixed_offset`.

## Patterns

`date_time_formatter` letters plus: `VV` the zone id; `z` / `zz` / `zzz` the short name; `O` the offset as `GMT+2`, `OOOO` as `GMT+02:00`;
`X x Z` for offsets work as before. `zzzz` (the long name, "Central European Summer Time") is **not** supported: it needs locale
data the library does not carry. Parsing reads `VV` (and offset letters); `z` and `O` are refused because abbreviations are not
unique (`IST` is India, Israel and Ireland). To parse `VV` the zone id is searched in the text and cut out, then the rest is
parsed with the rest of the pattern (see `zone_text`).

## The data

**Source:** the IANA time zone database, release **2026f** (public domain), `tzdata2026f.tar.gz`, sha256
`01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d`, plus the Unicode CLDR `windowsZones.xml` (release-48-1,
sha256 `9cf3db6a31fb382fee21b70be6feba1e82766b0fcd06e6261fb7936a73e537ff`, Unicode License v3) for Windows zone names.

**One source of truth.** Decision: the library carries its own copy and never reads the system's `/usr/share/zoneinfo` or the Windows
registry. Windows and Linux therefore give identical answers, a container without tzdata works, and a test run on any machine
means the same. The price: the database is a snapshot; when a government changes its rules the library must be regenerated.

**Where it lives.** `stdlib/std/time/zone_database_data.sharp` - generated, 143 KB of constant strings (597 zone names, 344 different
bodies: links share a body). It is a `.sharp` source on purpose: the installers copy the whole `stdlib` folder, but a binary data file
beside the library would need a way to find it at run time. As Sharp code it is part of the compiled program only when the program
uses zones (a hello-world executable is 93 KB, the same program using `zoned_date_time` is 305 KB), and it compiles in well under
0.1 s. Zone bodies are decoded one at a time when first asked for (about 4 ms for all 597 together).

**The format** (described in `tools/tzdata/generate_zone_data.py`): per zone the offset types, the transitions (time deltas, zig-zag
varints in 6-bit text digits) and the POSIX TZ rule ("EST5EDT,M3.2.0,M11.1.0") that continues after the last transition, pre-parsed into
numbers. Transitions before the year -34,000 (zic's "big bang" marker) are dropped - nothing else is: the 1800s local mean times
are in (`America/New_York` is `-04:56:02` until 1883), no zone is truncated to 1970.

**Rearguard form.** The generator converts the sources with the `ziguard.awk` that ships with tzdata before compiling them. The main
form expresses Irish winter time as "negative daylight saving", which would make `Europe/Dublin` report daylight saving in January.
Rearguard (what Java and Debian use) keeps the meaning everyone expects: summer is daylight saving.

**Regenerating** (needs `zic`, Linux or WSL):

```
python3 tools/tzdata/generate_zone_data.py       # downloads the pinned release, checks the sha256, writes zone_database_data.sharp
python3 tools/tzdata/generate_test_data.py       # needs the system tzdata of the SAME release: it refuses otherwise
```

To move to a new release change `TZDATA_VERSION` / `TZDATA_SHA256` in the first script, run both, run the zone tests, and add the
changelist line.

## Tests

`tests/suite/library/time/zones.sharp` (226 hand-written checks: the gap and overlap of New York 2024, London / Paris / Berlin,
Sydney, Lord Howe (30 minutes), Kolkata, Kathmandu, Chatham, Apia (the day that never was, 2011-12-30), Sao Paulo (daylight saving
abolished), Greenland (a rule with a negative time of day), Dublin, the far future by the POSIX rule (years 2100, 2200, 2400, 2500, 3000,
9999), the 1800s and 1900, arithmetic across changes in both hemispheres, text in and out, patterns, mistakes, threads) and
`zones_oracle.sharp`: **3,906 moments, 2,826 transitions and 895 local date-times in 50 zones, computed by Python's `zoneinfo`**, an
implementation that shares nothing with this library but the database (`zones_oracle_data.sharp`, made by
`tools/tzdata/generate_test_data.py`). The moments run 1850-2200 and include the seconds just before and at every transition. All agree:
offsets, daylight saving flags, abbreviations, every change of offset 1990-2040 to the second (forward and backward), and the valid
offsets of local times in gaps and overlaps.

## Limits (honest)

* The database is a snapshot of one release; there is no update mechanism at run time.
* `zzzz` long names, locale-specific names and the Windows-name -> IANA reverse mapping are not there. `of_windows_name` uses CLDR's one
  primary zone per Windows name (`W. Europe Standard Time` is `Europe/Berlin`).
* `standard_offset` while daylight saving is in force is estimated from the neighbouring standard-time period; a zone that changed its
  standard offset in the middle of a daylight period may be off for that period.
* Leap seconds are not modelled: a day has 86,400 seconds.
* `system_default()` finds the system zone from `TZ`, `/etc/timezone`, the `/etc/localtime` link or `tzutil /g`; on a machine where none
  of them says (a container with only UTC and no files) it returns the clock's fixed offset as a zone, without rules.
* Tested on Windows and, for `system_default` and the zone calculations, by running the library on a Linux VM (WSL, version 0.6.24 with
  the new files laid over its library). The macOS paths are not tested. No native code was written, so there is nothing for ARM to build.

## Where the code is

`stdlib/std/time/`: `zone_id.sharp`, `zone_rules.sharp`, `zone_offset_transition.sharp`, `zoned_date_time.sharp`, `zone_text.sharp`,
`zone_database.sharp` (the reader and the name index), `zone_database_data.sharp` (generated). Small additions to existing classes:
`instant.at_zone`, `date_time.at_zone`, `offset_date_time.at_zone_same_instant`. The generators are in `tools/tzdata/`.
