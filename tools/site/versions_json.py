#!/usr/bin/env python3
"""
versions_json.py  -  makes versions.json, the list of Sharp releases that `hone sharp` reads.

    python3 tools/site/versions_json.py                 prints the manifest (a preview); the notes go to stderr
    python3 tools/site/versions_json.py <file>          writes it there
    (build_site.py calls make() and writes it as <site>/versions.json)

ONE ARCHIVE PER PLATFORM (format 2): releases/<version>/sharp-<version>-<platform>.zip (Windows) or .tar.gz (Linux), platform = windows-x64, linux-x64, linux-arm64,
linux-arm32 (later linux-x86). A release lists the platforms it has a zip for under "downloads"; a machine takes its own.
The `platform:` line of the zip's VERSION.txt must be the platform of the file name, else that zip is left out (and said).
Old zips named sharp-<version>.zip (no platform) are the historical all-in-one: never listed.

WHERE EACH THING COMES FROM
    version                 the file name releases/<version>/sharp-<version>-<platform>.zip (a -dev or -snapshot name is never listed)
    size, sha256            each zip, per platform
    vm                      the "virtual machine:" line of VERSION.txt inside the zips (the first platform's)
    released                the date in the heading of doc/CHANGELIST.md ("##### Version 0.6.10 (December 4, 2026)"),
                            else the "built:" line of the zip's VERSION.txt
    notes                   the GitHub release page of the tag v<version> (the site has no page of its own per version)
    downloads.<platform>.url   https://github.com/AndroDevcd/Sharp/releases/download/v<version>/sharp-<version>-<platform>.zip | .tar.gz

tools/site/managed_since.txt     one line: the first release that contains hone. Older versions are never listed.
                                 Without the file NOTHING is listed (and it is said loudly).
tools/site/released_versions.json  optional, kept by hand: a list of {version, released, vm, size, sha256, notes} for
                                 releases whose zips are no longer in releases/:
                                 {version, released, vm, notes, downloads: {<platform>: {size, sha256}}}. A zip that is there wins.
"""
import hashlib
import json
import os
import re
import sys
import tarfile
import zipfile
from datetime import datetime

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
GITHUB = "https://github.com/AndroDevcd/Sharp"
FORMAT = 2
MANAGED_FILE = os.path.join(HERE, "managed_since.txt")
RELEASED_FILE = os.path.join(HERE, "released_versions.json")
NOT_MANAGED = ("no versions are managed yet: write the first release that contains hone "
               "into tools/site/managed_since.txt")
# an archive is a .zip for Windows and a .tar.gz for every other platform
ZIP_NAME = re.compile(r"^sharp-(\d+(?:\.\d+)*)-((?:windows|linux|mac)-[a-z0-9]+)\.(zip|tar\.gz)$")


def extension(platform):
    return "zip" if platform.startswith("windows-") else "tar.gz"
# the order the platforms are written in (any other platform comes after these, by name)
PLATFORMS = ["windows-x64", "linux-x64", "linux-arm64", "linux-arm32", "linux-x86"]
VERSION = re.compile(r"^\d+(?:\.\d+)*$")


def number(version):
    """0.6.10 -> (0, 6, 10): numeric, so that 0.6.9 < 0.6.10 < 0.7.0"""
    return tuple(int(n) for n in version.split("."))


def first_managed_version(path=MANAGED_FILE):
    """FIRST_MANAGED_VERSION: the first line of managed_since.txt, or None when there is no such file"""
    try:
        with open(path, encoding="utf-8") as file:
            for line in file:
                line = line.strip()
                if line:
                    return line if VERSION.match(line) else None
    except OSError:
        pass
    return None


FIRST_MANAGED_VERSION = first_managed_version()


def sha256_and_size(path):
    digest, size = hashlib.sha256(), 0
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1 << 20), b""):
            digest.update(block)
            size += len(block)
    return digest.hexdigest(), size


def version_file(path):
    """the text of VERSION.txt inside the archive (sharp-<v>/VERSION.txt), or ''"""
    try:
        if path.endswith(".tar.gz"):
            with tarfile.open(path, "r:gz") as archive:
                for name in archive.getnames():
                    if name.endswith("VERSION.txt") and name.count("/") <= 1:
                        return archive.extractfile(name).read().decode("utf-8", errors="replace")
            return ""
        with zipfile.ZipFile(path) as archive:
            for name in archive.namelist():
                if name.endswith("VERSION.txt") and name.count("/") <= 1:
                    return archive.read(name).decode("utf-8", errors="replace")
    except (OSError, zipfile.BadZipFile, tarfile.TarError, EOFError):
        pass
    return ""


def changelist_dates(path):
    """{version: 'YYYY-MM-DD'} from the headings '##### Version 0.6.10 (December 4, 2026)'"""
    dates = {}
    try:
        with open(path, encoding="utf-8", errors="replace") as file:
            for line in file:
                found = re.match(r"^#####\s+Version\s+(\d+(?:\.\d+)*)\s*\(([A-Za-z]+ \d+, \d{4})\)", line)
                if found:
                    try:
                        dates[found.group(1)] = datetime.strptime(found.group(2), "%B %d, %Y").strftime("%Y-%m-%d")
                    except ValueError:
                        pass
    except OSError:
        pass
    return dates


def platform_order(platform):
    return (PLATFORMS.index(platform), "") if platform in PLATFORMS else (len(PLATFORMS), platform)


def download_entry(version, platform, size, sha256):
    return {
        "url": "%s/releases/download/v%s/sharp-%s-%s.%s" % (GITHUB, version, version, platform, extension(platform)),
        "size": size,
        "sha256": sha256,
    }


def release_entry(version, released, vm, downloads, notes=None):
    """downloads: {platform: (size, sha256)}"""
    return {
        "version": version,
        "released": released,
        "vm": vm,
        "notes": notes or "%s/releases/tag/v%s" % (GITHUB, version),
        "downloads": {platform: download_entry(version, platform, *downloads[platform])
                      for platform in sorted(downloads, key=platform_order)},
    }


def platform_line(text):
    """the platform VERSION.txt says ('platform: linux-x64'), or ''"""
    found = re.search(r"^platform:[ \t]*(\S+)", text, re.M)
    return found.group(1) if found else ""


def from_zips(version, paths, dates, problems):
    """
    One release from its zips ({platform: path}). A zip whose VERSION.txt does not say the platform of its name is left out
    and said in `problems`. None when no zip is left.
    """
    downloads, vm, built = {}, "", ""
    for platform in sorted(paths, key=platform_order):
        text = version_file(paths[platform])
        said = platform_line(text)
        if said != platform:
            problems.append("%s is left out: its VERSION.txt says %s, its name says %s"
                            % (os.path.basename(paths[platform]), ("platform: " + said) if said else "no platform line", platform))
            continue
        downloads[platform] = sha256_and_size(paths[platform])[::-1]
        vm = vm or (re.search(r"^virtual machine:\s*(\S+)", text, re.M) or [None, ""])[1]
        built = built or (re.search(r"^built:\s*(\d{4}-\d{2}-\d{2})", text, re.M) or [None, ""])[1]
    if not downloads:
        return None
    return release_entry(version, dates.get(version) or built, vm, downloads)


def from_history(item):
    """an entry of released_versions.json, or None when it is not usable"""
    try:
        version = str(item["version"])
        if not VERSION.match(version):
            return None
        downloads = {str(platform): (int(one["size"]), str(one["sha256"])) for platform, one in item["downloads"].items()}
        if not downloads:
            return None
        return release_entry(version, str(item.get("released", "")), str(item.get("vm", "")), downloads, item.get("notes"))
    except (KeyError, TypeError, ValueError, AttributeError):
        return None


def make(releases=None, changelist=None, managed=None, history=None):
    """
    The manifest: (text, count, notice). `notice` is '' or a sentence to show the user.
    The same inputs give the same text, byte for byte.
    """
    releases = releases or os.path.join(ROOT, "releases")
    changelist = changelist or os.path.join(ROOT, "doc", "CHANGELIST.md")
    first = first_managed_version(managed or MANAGED_FILE)
    history = history or RELEASED_FILE
    if first is None:
        text = json.dumps({"format": FORMAT, "latest": None, "releases": []}, indent=2) + "\n"
        return text, 0, NOT_MANAGED

    found = {}
    try:
        with open(history, encoding="utf-8") as file:
            for item in json.load(file):
                entry = from_history(item)
                if entry:
                    found[entry["version"]] = entry
    except (OSError, ValueError, TypeError):
        pass
    dates = changelist_dates(changelist)
    problems = []
    if os.path.isdir(releases):
        zips = {}
        for folder in sorted(os.listdir(releases)):
            if not os.path.isdir(os.path.join(releases, folder)):
                continue
            for name in sorted(os.listdir(os.path.join(releases, folder))):
                match = ZIP_NAME.match(name)
                if match and match.group(3) == extension(match.group(2)):     # (a .tar.gz for Windows or a .zip for Linux is not a release file)
                    zips.setdefault(match.group(1), {})[match.group(2)] = os.path.join(releases, folder, name)
        for version, paths in zips.items():
            entry = from_zips(version, paths, dates, problems)
            if entry:
                found[version] = entry      # the zips win

    listed = sorted((e for v, e in found.items() if number(v) >= number(first)),
                    key=lambda e: number(e["version"]), reverse=True)
    manifest = {"format": FORMAT, "latest": listed[0]["version"] if listed else None, "releases": listed}
    notice = "" if listed else "no release at or above %s was found: the list is empty" % first
    if problems:
        notice = "; ".join(([notice] if notice else []) + problems)
    return json.dumps(manifest, indent=2) + "\n", len(listed), notice


def main():
    text, count, notice = make()
    if notice:
        print(notice.upper() if count == 0 and notice == NOT_MANAGED else notice, file=sys.stderr)
    if len(sys.argv) > 1:
        with open(sys.argv[1], "w", encoding="utf-8", newline="\n") as file:
            file.write(text)
        print("versions.json: %d releases -> %s" % (count, sys.argv[1]), file=sys.stderr)
    else:
        sys.stdout.write(text)


if __name__ == "__main__":
    main()
