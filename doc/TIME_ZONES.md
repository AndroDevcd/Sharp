# Time zones (std.time)

`std.time` is a java.time-style library. Next to fixed offsets (`zone_offset`, `offset_date_time`) it has real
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
a.plus_days(1) - a   // 23h                              one moment minus another: the real time between them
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

`instant.at_zone`, `date_time.at_zone` and `offset_date_time.at_zone_same_instant` lead from the other time classes to a zone.

## Patterns

`date_time_formatter` letters plus: `VV` the zone id; `z` / `zz` / `zzz` the short name; `O` the offset as `GMT+2`, `OOOO` as `GMT+02:00`;
`X x Z` for offsets work as before. `zzzz` (the long name, "Central European Summer Time") is **not** supported: it needs locale
data the library does not carry. Parsing reads `VV` (and offset letters); `z` and `O` are refused because abbreviations are not
unique (`IST` is India, Israel and Ireland).

## The data

**Source:** the IANA time zone database (public domain), plus the Unicode CLDR `windowsZones.xml` (Unicode License v3) for Windows
zone names. `zone_database.release()` says which release is bundled; the generator pins the release and the sha256 of the files it downloads.

**One source of truth.** Decision: the library carries its own copy and never reads the system's `/usr/share/zoneinfo` or the Windows
registry. Windows and Linux therefore give identical answers, a container without tzdata works, and a test run on any machine
means the same. The price: the database is a snapshot; when a government changes its rules the library must be regenerated.

**Where it lives.** `stdlib/std/time/zone_database_data.sharp` - generated Sharp source, on purpose: the installers copy the whole
`stdlib` folder, while a binary data file beside the library would need a way to be found at run time. It is part of the compiled
program only when the program uses zones, and a zone is decoded only when first asked for.

**What is in it.** The whole history of every zone, including the 1800s local mean times (`America/New_York` is `-04:56:02` until 1883),
and the rule that continues after the last change, so the far future works too.

**Rearguard form.** The generator converts the sources to the rearguard form before compiling them. The main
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

`tests/suite/library/time/`: hand-written checks across many zones (gaps and overlaps, half-hour and 45-minute zones, a day that was
skipped, abolished daylight saving, the far future, the 1800s, text in and out), and an oracle test against answers computed by
Python's `zoneinfo` - an implementation that shares nothing with this library but the database.

## Limits

* The database is a snapshot of one release; there is no update mechanism at run time.
* `zzzz` long names, locale-specific names and the Windows-name -> IANA reverse mapping are not there. `zone_id.of_windows_name` uses CLDR's one
  primary zone per Windows name (`W. Europe Standard Time` is `Europe/Berlin`).
* `standard_offset` while daylight saving is in force is estimated from the neighbouring standard-time period; a zone that changed its
  standard offset in the middle of a daylight period may be off for that period.
* Leap seconds are not modelled: a day has 86,400 seconds.
* `system_default()` finds the system zone from `TZ`, `/etc/timezone`, the `/etc/localtime` link or `tzutil /g`; on a machine where none
  of them says (a container with only UTC and no files) it returns the clock's fixed offset as a zone, without rules.
* macOS was not tested.
