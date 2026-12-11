#!/usr/bin/env python3
"""
Generates tests/suite/library/time/zones_oracle_data.sharp: expected answers for the time zone tests, computed by
PYTHON's zoneinfo (an implementation that shares nothing with std.time except the IANA database itself, which must be
the same release as the library's: the script refuses to run when the system's tzdata is another release).

    python3 tools/tzdata/generate_test_data.py        (Linux / WSL; needs the system's /usr/share/zoneinfo)

Four tables, all deterministic (fixed seed):
  instants   zone | epoch:offset_seconds:is_dst:abbreviation ...      random moments 1850-2200 plus moments just before
                                                                         and at the transitions found below
  edges      zone | epoch ...                                          every change of the UTC offset from 1990 to 2040,
                                                                         found by scanning and bisecting zoneinfo to the second
  locals     zone | local_epoch:valid offsets ...                      local date-times (seconds counted as UTC) near the
                                                                         transitions and random ones: the offsets that are valid
                                                                         for them, earlier moment first ("" for a gap)
  The abbreviation and the dst flag are Python's tzname() and bool(dst()).
"""
import os
import random
import re
import sys
from datetime import datetime, timedelta, timezone
from zoneinfo import ZoneInfo

ZONES = """America/New_York America/Chicago America/Denver America/Los_Angeles America/Anchorage America/Sao_Paulo
America/Mexico_City America/Havana America/St_Johns America/Nuuk America/Santiago America/Caracas Europe/London Europe/Paris
Europe/Berlin Europe/Moscow Europe/Istanbul Europe/Dublin Europe/Lisbon Europe/Kyiv Africa/Cairo Africa/Casablanca Africa/Johannesburg
Africa/Lagos Asia/Kolkata Asia/Kathmandu Asia/Tokyo Asia/Shanghai Asia/Tehran Asia/Dubai Asia/Jerusalem Asia/Singapore
Asia/Karachi Asia/Gaza Asia/Pyongyang Australia/Sydney Australia/Lord_Howe Australia/Adelaide Australia/Perth Pacific/Auckland
Pacific/Apia Pacific/Chatham Pacific/Kiritimati Pacific/Honolulu Antarctica/Troll Atlantic/Azores UTC Etc/GMT+5 Asia/Colombo
Asia/Manila America/Argentina/Buenos_Aires""".split()

def at(zone, s):
    """the zoneinfo answer for epoch second s"""
    return datetime.fromtimestamp(s, zone)


def offset_at(zone, s):
    return int(at(zone, s).utcoffset().total_seconds())


def edges(zone, first, last):
    found = []
    step = 6 * 3600
    t = first
    prev = offset_at(zone, t)
    while t < last:
        n = t + step
        o = offset_at(zone, n)
        if o != prev:
            lo, hi = t, n          # offset(lo) == prev, offset(hi) != prev
            while hi - lo > 1:
                mid = (lo + hi) // 2
                if offset_at(zone, mid) == prev:
                    lo = mid
                else:
                    hi = mid
            found.append(hi)
            prev = o
        t = n
    return found


def local_offsets(zone, local_seconds):
    """the offsets valid for a local time (seconds counted as UTC), earliest moment first"""
    naive = datetime(1970, 1, 1) + timedelta(seconds=local_seconds)
    valid = []
    for fold in (0, 1):
        o = int(naive.replace(tzinfo=zone, fold=fold).utcoffset().total_seconds())
        if offset_at(zone, local_seconds - o) == o and o not in valid:
            valid.append(o)
    valid.sort(reverse=True)    # the larger offset is the earlier moment
    return valid


def main():
    out_path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", "tests", "suite", "library", "time", "zones_oracle_data.sharp")
    system_release = open("/usr/share/zoneinfo/tzdata.zi").readline().split()[-1]
    library = open(os.path.join(os.path.dirname(__file__), "..", "..", "stdlib", "std", "time", "zone_database_data.sharp")).read()
    wanted = re.search(r'release : string = "([^"]+)"', library).group(1)
    if system_release != wanted:
        sys.exit("the system's tzdata is %s, the library has %s" % (system_release, wanted))

    rng = random.Random(20261210)
    lo, hi = int(datetime(1850, 1, 1, tzinfo=timezone.utc).timestamp()), int(datetime(2200, 1, 1, tzinfo=timezone.utc).timestamp())
    e_lo, e_hi = int(datetime(1990, 1, 1, tzinfo=timezone.utc).timestamp()), int(datetime(2040, 1, 1, tzinfo=timezone.utc).timestamp())
    instants, edge_rows, locals_rows = [], [], []
    for name in ZONES:
        zone = ZoneInfo(name)
        found = edges(zone, e_lo, e_hi)
        edge_rows.append("%s|%s" % (name, " ".join(str(e) for e in found)))
        moments = [rng.randint(lo, hi) for _ in range(60)]
        for e in rng.sample(found, min(len(found), 12)):
            moments += [e - 1, e]
        rows = []
        for s in moments:
            d = at(zone, s)
            rows.append("%d:%d:%d:%s" % (s, int(d.utcoffset().total_seconds()), 1 if d.dst() else 0, d.tzname()))
        instants.append("%s|%s" % (name, " ".join(rows)))
        locs = [rng.randint(lo, hi) for _ in range(8)]
        for e in rng.sample(found, min(len(found), 14)):
            o = offset_at(zone, e - 1)
            locs.append(e + o + rng.choice([-7200, -3600, -1800, -1, 0, 1, 1800, 3600, 7200]))
        rows = []
        for s in locs:
            rows.append("%d:%s" % (s, ",".join(str(o) for o in local_offsets(zone, s))))
        locals_rows.append("%s|%s" % (name, " ".join(rows)))

    lines = [
        "mod suite.library.time.zones_oracle;",
        "",
        "/**",
        " * GENERATED by tools/tzdata/generate_test_data.py - do not edit. Expected answers of the time zone tests,",
        " * computed by Python's zoneinfo with the IANA release %s (see the generator for the format)." % wanted,
        " */",
        "class zones_oracle_data {",
    ]
    for field, rows in (("instants", instants), ("edges", edge_rows), ("locals", locals_rows)):
        lines.append("    /** one zone per line: name | rows */")
        lines.append("    static const %s : string[] = new string[] {" % field)
        lines.append(",\n".join('        "%s"' % r for r in rows))
        lines.append("    };")
    lines.append("}")
    text = "\n".join(lines) + "\n"
    assert "$" not in text and "\\" not in text
    open(out_path, "w", newline="\n").write(text)
    print("wrote", out_path, len(text), "bytes;", sum(len(r.split("|")[1].split()) for r in instants), "instants;",
          sum(len(r.split("|")[1].split()) for r in edge_rows), "edges;", sum(len(r.split("|")[1].split()) for r in locals_rows), "locals")


main()
