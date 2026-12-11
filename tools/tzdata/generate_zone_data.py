#!/usr/bin/env python3
"""
Generates stdlib/std/time/zone_database_data.sharp - the time zone database of std.time - from a PINNED release
of the IANA time zone database (public domain) and the Unicode CLDR windowsZones.xml (Unicode licence).

    python3 tools/tzdata/generate_zone_data.py            (run it on Linux or in WSL: it needs `zic`, the
                                                           compiler that ships with tzcode / the tzdata package)

What it does
  1. downloads tzdata<release>.tar.gz from data.iana.org and windowsZones.xml from the CLDR release tag, and
     REFUSES to go on when a sha256 differs from the one pinned below (so the output is reproducible)
  2. converts the source files to the rearguard form (ziguard.awk, see below) and compiles them with `zic -b slim` into TZif files (version 2+, 64-bit data and the POSIX TZ footer)
  3. reads every TZif file, drops transitions before the year ~ -34,000 (the "big bang" marker zic's fat mode writes),
     turns the POSIX footer into numbers, removes the zones that are copies of another (links share one body)
  4. writes everything as ONE Sharp source file of constant strings: see zone_rules.sharp for the reader

The text format ("digits") is a varint in 6-bit digits: the alphabet below, 5 payload bits per digit, bit 5 set
when another digit follows, least significant group first. Signed numbers are zig-zag coded (n >= 0 -> 2n, n < 0 ->
-2n-1). A zone body is the digits of:

    ntypes, then per type:   zigzag(utc offset in seconds), abbreviation_index * 2 + is_dst
    initial_type             the type in force before the first transition
    ntransitions, then per transition: zigzag(seconds since the previous transition, the first one since 0), type
    footer                   0 = none; 1 = fixed (zigzag(std offset), abbreviation_index);
                             2 = daylight saving: std offset, std abbreviation, dst offset, dst abbreviation,
                             then the start rule and the end rule:
                                 kind 0 (Mm.w.d): month, week, weekday (0 = Sunday), time (zigzag seconds)
                                 kind 1 (Jn)    : day 1..365 (February 29 never counted), time
                                 kind 2 (n)     : day 0..365 (February 29 counted), time

Usage:  generate_zone_data.py [--work DIR] [--out FILE]
"""
import argparse
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tarfile
import urllib.request
import xml.etree.ElementTree as ET

TZDATA_VERSION = "2026f"
TZDATA_URL = "https://data.iana.org/time-zones/releases/tzdata%s.tar.gz" % TZDATA_VERSION
TZDATA_SHA256 = "01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d"
WINDOWS_URL = "https://raw.githubusercontent.com/unicode-org/cldr/release-48-1/common/supplemental/windowsZones.xml"
WINDOWS_SHA256 = "9cf3db6a31fb382fee21b70be6feba1e82766b0fcd06e6261fb7936a73e537ff"
SOURCES = ["africa", "antarctica", "asia", "australasia", "europe", "northamerica", "southamerica", "etcetera", "backward"]
ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+-"
EARLIEST = -(1 << 40)


def fetch(url, path):
    if not os.path.exists(path):
        print("downloading", url)
        urllib.request.urlretrieve(url, path)
    return path


def check_hash(path, wanted):
    digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
    if not digest.startswith(wanted):
        sys.exit("sha256 of %s is %s, pinned is %s" % (path, digest, wanted))
    return digest


def digits(n, signed=True):
    if signed:
        n = 2 * n if n >= 0 else -2 * n - 1
    out = []
    while True:
        low = n & 31
        n >>= 5
        if n:
            out.append(ALPHABET[low | 32])
        else:
            out.append(ALPHABET[low])
            return "".join(out)


def read_tzif(data):
    """Returns (types, initial_type, transitions, footer) from the 64-bit block of a TZif v2+ file."""
    assert data[:4] == b"TZif" and data[4:5] >= b"2", "need TZif version 2 or later"

    def counts(at):
        return struct.unpack(">6l", data[at + 20:at + 44])

    isut, isstd, leap, timecnt, typecnt, charcnt = counts(0)
    second = 44 + timecnt * 4 + timecnt + typecnt * 6 + charcnt + leap * 8 + isstd + isut
    isut, isstd, leap, timecnt, typecnt, charcnt = counts(second)
    at = second + 44
    times = struct.unpack(">%dq" % timecnt, data[at:at + timecnt * 8]); at += timecnt * 8
    idx = list(data[at:at + timecnt]); at += timecnt
    types = []
    for i in range(typecnt):
        utoff, isdst, abbr = struct.unpack(">lBB", data[at + i * 6:at + i * 6 + 6])
        types.append([utoff, isdst, abbr])
    at += typecnt * 6
    chars = data[at:at + charcnt]; at += charcnt
    at += leap * 12 + isstd + isut
    footer = data[at:].decode("ascii").strip("\n")
    for t in types:
        end = chars.index(b"\0", t[2])
        t[2] = chars[t[2]:end].decode("ascii")
    return types, times, idx, footer


def hms(text):
    """[+-]hh[:mm[:ss]] in seconds"""
    sign = -1 if text.startswith("-") else 1
    parts = text.lstrip("+-").split(":")
    secs = int(parts[0]) * 3600 + (int(parts[1]) * 60 if len(parts) > 1 else 0) + (int(parts[2]) if len(parts) > 2 else 0)
    return sign * secs


NAME = r"(<[^>]+>|[A-Za-z]{3,})"
OFFSET = r"([+-]?\d+(?::\d+){0,2})"


def parse_footer(text):
    """POSIX TZ string -> None | ('fixed', off, name) | ('dst', std_off, std_name, dst_off, dst_name, rule1, rule2)"""
    if not text:
        return None
    m = re.fullmatch(NAME + OFFSET + r"(?:" + NAME + "(?:" + OFFSET + ")?(?:,([^,]+),([^,]+))?)?", text)
    if not m:
        sys.exit("cannot read footer " + text)
    std_name, std_off, dst_name, dst_off, r1, r2 = m.groups()
    std = -hms(std_off)
    strip = lambda n: n.strip("<>")
    if not dst_name:
        return ("fixed", std, strip(std_name))
    dst = -hms(dst_off) if dst_off else std + 3600
    r1, r2 = r1 or "M3.2.0", r2 or "M11.1.0"
    return ("dst", std, strip(std_name), dst, strip(dst_name), parse_rule(r1), parse_rule(r2))


def parse_rule(text):
    date, _, when = text.partition("/")
    secs = hms(when) if when else 7200
    if date.startswith("M"):
        month, week, dow = [int(x) for x in date[1:].split(".")]
        return (0, month, week, dow, secs)
    if date.startswith("J"):
        return (1, int(date[1:]), secs)
    return (2, int(date), secs)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--work", default="/tmp/sharp-tzdata")
    ap.add_argument("--out", default=os.path.join(os.path.dirname(__file__), "..", "..", "stdlib", "std", "time", "zone_database_data.sharp"))
    args = ap.parse_args()
    os.makedirs(args.work, exist_ok=True)

    tarball = fetch(TZDATA_URL, os.path.join(args.work, "tzdata.tar.gz"))
    tz_digest = check_hash(tarball, TZDATA_SHA256)
    winfile = fetch(WINDOWS_URL, os.path.join(args.work, "windowsZones.xml"))
    win_digest = check_hash(winfile, WINDOWS_SHA256)

    src = os.path.join(args.work, "src")
    shutil.rmtree(src, ignore_errors=True)
    os.makedirs(src)
    with tarfile.open(tarball) as t:
        t.extractall(src, filter="data")
    compiled = os.path.join(args.work, "zoneinfo")
    shutil.rmtree(compiled, ignore_errors=True)
    # REARGUARD form (what Java and Debian/Ubuntu use): the main data writes Ireland's winter time as "negative
    # daylight saving"; rearguard keeps the meaning everybody expects: summer time is daylight saving. ziguard.awk
    # ships in the tzdata tarball and converts the source files.
    rearguard = os.path.join(args.work, "rearguard")
    shutil.rmtree(rearguard, ignore_errors=True)
    os.makedirs(rearguard)
    for name in SOURCES:
        converted = subprocess.check_output(["awk", "-v", "DATAFORM=rearguard", "-f", os.path.join(src, "ziguard.awk"), os.path.join(src, name)])
        open(os.path.join(rearguard, name), "wb").write(converted)
    subprocess.check_call(["zic", "-b", "slim", "-d", compiled] + [os.path.join(rearguard, s) for s in SOURCES])

    zones = {}
    for root, _, files in os.walk(compiled):
        for f in files:
            path = os.path.join(root, f)
            name = os.path.relpath(path, compiled).replace(os.sep, "/")
            data = open(path, "rb").read()
            if data[:4] == b"TZif" and name != "posixrules":
                zones[name] = data
    print(len(zones), "zones")

    abbreviations = []

    def abbr(name):
        if name not in abbreviations:
            abbreviations.append(name)
        return abbreviations.index(name)

    bodies = {}      # body digits -> offset
    body_text = []
    position = 0
    index = {}
    for name in sorted(zones):
        types, times, idx, footer_text = read_tzif(zones[name])
        initial = 0
        keep = []
        for t, i in zip(times, idx):
            if t < EARLIEST:
                initial = i
            else:
                keep.append((t, i))
        # types that are used (renumbering keeps the body small and identical for identical zones)
        used = sorted({initial} | {i for _, i in keep})
        renum = {old: new for new, old in enumerate(used)}
        out = [digits(len(used), False)]
        for old in used:
            utoff, isdst, ab = types[old]
            out.append(digits(utoff) + digits(abbr(ab) * 2 + isdst, False))
        out.append(digits(renum[initial], False))
        out.append(digits(len(keep), False))
        prev = 0
        for t, i in keep:
            out.append(digits(t - prev) + digits(renum[i], False))
            prev = t
        f = parse_footer(footer_text)
        if f is None:
            out.append(digits(0, False))
        elif f[0] == "fixed":
            out.append(digits(1, False) + digits(f[1]) + digits(abbr(f[2]), False))
        else:
            out.append(digits(2, False) + digits(f[1]) + digits(abbr(f[2]), False) + digits(f[3]) + digits(abbr(f[4]), False))
            for rule in (f[5], f[6]):
                out.append(digits(rule[0], False) + "".join(digits(v) if k == len(rule) - 1 else digits(v, False)
                                                             for k, v in enumerate(rule[1:], start=1)))
        body = "".join(out)
        if body not in bodies:
            bodies[body] = position
            body_text.append(body)
            position += len(body)
        index[name] = bodies[body]

    # CLDR: Windows zone name -> the IANA zone of its default territory (001)
    pairs = []
    for z in ET.parse(winfile).getroot().iter("mapZone"):
        if z.get("territory") == "001":
            pairs.append("%s=%s" % (z.get("other"), z.get("type").split(" ")[0]))
    pairs.sort()

    lines = [
        "mod std.time;",
        "",
        "/**",
        " * GENERATED by tools/tzdata/generate_zone_data.py - do not edit by hand.",
        " *",
        " * The time zone database of std.time, in a compact text form that zone_rules reads (the format is described",
        " * in the generator). Source: the IANA time zone database release %s (public domain; tzdata%s.tar.gz," % (TZDATA_VERSION, TZDATA_VERSION),
        " * sha256 %s)," % tz_digest,
        " * converted to the rearguard form and compiled with `zic -b slim`; the Windows zone names are from the Unicode CLDR windowsZones.xml (release-48-1,",
        " * sha256 %s, Unicode licence)." % win_digest,
        " * %d zone names, %d different bodies." % (len(index), len(bodies)),
        " */",
        "class zone_database_data {",
        "    /** the release of the IANA time zone database in this file, such as \"2026f\" */",
        "    static const release : string = \"%s\";" % TZDATA_VERSION,
        "    /** the 64 digits of the number text */",
        "    static const alphabet : string = \"%s\";" % ALPHABET,
        "    /** the abbreviations (CET, EST, +0530 ...) separated by | */",
        "    static const abbreviations : string = \"%s\";" % "|".join(abbreviations),
        "    /** `name=position` pairs separated by commas: where the body of the zone starts in `bodies` */",
        "    static const index : string = \"%s\";" % ",".join("%s=%d" % (n, p) for n, p in index.items()),
        "    /** Windows zone name = IANA zone, separated by ; */",
        "    static const windows : string = \"%s\";" % ";".join(pairs),
        "    /** the bodies of the zones, one after the other */",
        "    static const bodies : string = \"%s\";" % "".join(body_text),
        "}",
        "",
    ]
    text = "\n".join(lines)
    assert "$" not in text and "\\" not in text
    with open(args.out, "w", newline="\n") as f:
        f.write(text)
    print("wrote", args.out, len(text), "bytes;", len(bodies), "bodies;", len(abbreviations), "abbreviations")


if __name__ == "__main__":
    main()
