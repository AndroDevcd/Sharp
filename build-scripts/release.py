#!/usr/bin/env python3
"""
THE WHOLE RELEASE, one command: builds everything, checks it, and packs ONE ARCHIVE PER PLATFORM:
releases/<version>/sharp-<version>-<platform>.zip (windows-x64) or .tar.gz (linux-x64, linux-arm64 and linux-arm32)
(later linux-x86), all with the same version number.   (Windows, on a PC that has WSL)

    python build-scripts\\release.py 0.7.1             release version 0.7.1 - about 25 minutes
    python build-scripts\\release.py 0.7.1 install     the same, then installs it on this PC
    python build-scripts\\release.py                   release the version the sources already say
    python build-scripts\\release.py 0.7.1 notests     without step 2, the tests: only for a release that changed
                                                       nothing but the standard library, and you say so yourself

THE VERSION NUMBER is the language version (the compiler and the standard library); the zip is
named after it. Given a number, this script writes it into the three places of the sources that
hold it (steps/sources.py). Given none, it uses the number that is already there.
(The VM has its own number, runtime/main.h `#define progvers`: change it by hand when the VM changed.)

THE CHANGE LIST COMES FIRST. doc/CHANGELIST.md must have a section for the version being released (the section below it a
PUBLISHED release, asked of gh: the release page shows one section, so it holds everything since the last published one),
and nothing left under "Current development"; else this script stops before anything is built or
changed.

THE PIN DOES NOT MOVE with a release. build-scripts/seed.txt names a SNAPSHOT (README.md, "The chain"): a snapshot holds both
VMs and the compiler in one zip, which a release - one zip per platform - no longer does.

A PLATFORM WHOSE PROGRAMS ARE MISSING IS SKIPPED, LOUDLY (step 13 lists what to build), and the last lines of the run say how
many of the four required platforms have a zip. A release is the four archives; upload all four to the GitHub release.
The ARM platforms are built here by cross compilers (step 7: g++-aarch64-linux-gnu, g++-arm-linux-gnueabihf) with their GUI
library when SDL2 for that CPU is installed (multiarch: doc/RELEASE_CHECKLIST.md; else VERSION.txt says `gui library: not
included`). Step 7 builds linux-x86 too (`g++ -m32`, interpreter only, no GUI library): optional, a release never waits for it.

EVERY PLATFORM HAS TWO VMs: sharp-vm, which `sharp` runs, and sharp-vm-debug, which `sharp --debug` runs (steps/vm.py). A
platform whose debug VM did not build is packed without one, said loudly: everything but `sharp --debug` works there.

IT NEVER REPLACES A RELEASE SILENTLY. When a releases/<version>/sharp-<version>-<platform>.zip already exists it asks
    Replace it? [Y/n]
and goes on only after a typed Y. Anything else - n, or no answer at all (a run with nobody at the
keyboard) - stops before anything is built or changed.

A release holds programs for two systems, so it is built on both: the Linux half inside WSL, the
Windows half here. THE STEPS, each of which also runs alone (the command is beside it):

     1  WSL      build.py                         the Linux VM and the compiler
     2  WSL      test.py short                    the short tests - must end TESTS: PASS
     3  WSL      build.py release-compilers       the three compilers that ship
     4  WSL      build.py gui                     sharpgui.so, and the bridge for step 10
     5  WSL      build.py sdb                     sdb, the debugger
     6  WSL      build.py vm-debug                the Linux debug VM (not fatal: packed without one, said loudly)
     7  WSL      build.py arm-vms                 the VM, the debug VM and sdb of linux-arm64 and linux-arm32, cross compiled (not
                                               fatal: a platform that does not build is skipped by step 13, said loudly)
     8  Windows  build.py vm                      the Windows VM (sharp-vm.exe) and the starter
     9  Windows  build.py vm-debug                the Windows debug VM (sharp-vm-debug.exe; not fatal)
    10  Windows  build.py gui                     sharpgui.dll
    11  Windows  build.py sdb                     sdb.exe
    12  Windows  build.py plugin                  the CLion / IntelliJ plugin (its own version: tools/clion-plugin/gradle.properties)
    13  WSL      build.py pack-release            the archives (.zip Windows, .tar.gz Linux), one per platform whose programs are there

It stops at the first step that fails; fix the cause and run it again (every step only redoes what
changed, so a second run is quick up to the point of failure).

NOT DONE HERE: the full tests (test.py full - run them yourself before a release that changed code
generation, the optimizer or the VM), the commit, and the push.

THE RELEASE ON GITHUB (.github/workflows/release.yml) runs the same steps on GitHub's machines when a tag v<version> is
pushed, and makes a DRAFT release with the four archives; the site follows when the draft is published (site.yml). Its
pieces, each of which runs alone, on any system (no WSL needed):

    python build-scripts/release.py set-version 0.7.5     writes the version into the sources (before the commit that is tagged)
    python build-scripts/release.py check 0.7.5           the change list has the section and nothing waits, and the sources say 0.7.5
    python build-scripts/release.py notes 0.7.5           the section of the change list as Markdown: the body of the GitHub release
                                                          (with the sizes and sha256 of releases/0.7.5/* when they are there)
"""
import hashlib
import datetime
import re
import subprocess
import sys

from steps import chain, development, gui_library, places, plugin, sources, vm
from steps.shell import fail, need_wsl, run, say, wsl_command

BUILD_SCRIPT = places.SCRIPTS / "build.py"
STEPS = 13
TEST_SCRIPT = places.REPO / "test.py"
CHANGE_LIST = places.REPO / "doc" / "CHANGELIST.md"


def main(words):
    if words and words[0] in ("set-version", "check", "notes"):
        return by_itself(words)
    version, install, with_tests = "", False, True
    for word in words:
        if word == "install":
            install = True
        elif word == "notests":
            with_tests = False
        elif re.fullmatch(r"\d+\.\d+\.\d+", word):
            version = word
        else:
            print("release.py: unknown word '%s'   (a version like 0.7.1, and/or: install, notests)" % word)
            return 2
    if not places.ON_WINDOWS:
        fail("a release holds programs for Windows and Linux: start it on a Windows PC that has WSL (the top of this script)")
    current = places.language_version()
    if not current:
        fail("the version was not found in %s" % places.CONFIGURATION)
    version = version or current

    check_the_change_list(version)
    check_the_version_below(version)
    say("release: Sharp %s   (%s)" % (version, "the version in the sources" if version == current else "the sources say %s now" % current))
    ask_before_replacing(version)

    # Every time, also when the number is the one there (sources.set_language_version says why).
    sources.set_language_version(version)
    need_wsl()

    in_wsl(1, BUILD_SCRIPT)
    if with_tests:
        in_wsl(2, TEST_SCRIPT, "short")
    else:
        say("", "======== 2 of %d: test.py short   SKIPPED (notests): this release was not tested" % STEPS)
    in_wsl(3, BUILD_SCRIPT, "release-compilers")
    in_wsl(4, BUILD_SCRIPT, "gui")
    in_wsl(5, BUILD_SCRIPT, "sdb")
    in_wsl(6, BUILD_SCRIPT, "vm-debug", stop=False)
    in_wsl(7, BUILD_SCRIPT, "arm-vms", stop=False)
    here(8, "build.py vm", vm.build_vm)
    here(9, "build.py vm-debug", vm.build_vm_debug, stop=False)
    here(10, "build.py gui", gui_library.build_for_windows)
    here(11, "build.py sdb", vm.build_sdb)
    here(12, "build.py plugin", plugin.build)
    in_wsl(13, BUILD_SCRIPT, "pack-release")

    if install:
        say("", "======== installing on this PC")
        development.install_release()
    have = [platform for platform in places.REQUIRED_PLATFORMS if chain.zip_of("release", version, platform).exists()]
    lacking = [platform for platform in places.REQUIRED_PLATFORMS if platform not in have]
    say("", "RELEASE DONE. Not done for you: the commit and the push; the archives go to the GitHub release v%s (all of them, BEFORE the site is published)." % version)
    for platform in have:
        say("    releases/%s/%s" % (version, chain.zip_of("release", version, platform).name))
    if lacking:
        say("", "INCOMPLETE: %d of the %d required platforms have a zip. NO ZIP FOR: %s" % (len(have), len(places.REQUIRED_PLATFORMS), ", ".join(lacking)),
            "A release is the four archives: build what step %d listed, and run" % STEPS + "  python3 build-scripts/build.py pack-release  in WSL again.")
    return 0


def by_itself(words):
    """The pieces the GitHub workflow runs one by one (the top of this file): set-version, check, notes - each with a version."""
    if len(words) != 2 or not re.fullmatch(r"\d+\.\d+\.\d+", words[1]):
        print("release.py %s: a version like 0.7.5 follows" % words[0])
        return 2
    what, version = words
    if what == "set-version":
        sources.set_language_version(version)
        return 0
    if what == "check":
        check_the_change_list(version)
        check_the_version_below(version)
        current = places.language_version()
        if current != version:
            fail("the sources say %s, the release is %s: run  python build-scripts/release.py set-version %s  and commit before tagging"
                 % (current, version, version))
        say("release %s: the change list has its section, the one below it was published, nothing waits under Current development, the sources agree" % version)
        return 0
    print(release_notes(version))
    return 0


def release_notes(version):
    """
    The section of doc/CHANGELIST.md for `version`, as the Markdown of the GitHub release: `# Language` headings become `###`, the
    `* ` lines bullets with their continuation lines, the version lines at the end a small code block. When releases/<version>/ holds
    the archives, a table with their sizes and SHA-256 follows (what hone and a careful person check).
    """
    lines = CHANGE_LIST.read_text(encoding="utf-8").splitlines()
    inside, body, facts = False, [], []
    for line in lines:
        if line.startswith("#####"):
            if inside:
                break
            inside = line.startswith("##### Version %s (" % version)
            continue
        if not inside:
            continue
        bare = line.strip()
        if not bare:
            continue
        if bare.startswith("# "):
            body.append("")
            body.append("### " + bare[2:])
        elif bare.startswith("* "):
            body.append("- " + bare[2:])
        elif re.match(r"[A-Za-z ().]+: ", bare) and len(line) - len(line.lstrip()) <= 4:
            facts.append(bare)                      # runtime version: ..., compiler version: ...
        elif body:
            body[-1] += " " + bare                  # a continuation line of the bullet above
    if not body and not facts:
        fail("doc/CHANGELIST.md has no section '##### Version %s ('" % version)
    text = ["Sharp %s. The change list, as kept in doc/CHANGELIST.md:" % version, *body, ""]
    if facts:
        text += ["```", *facts, "```", ""]
    folder = places.RELEASES / version
    archives = sorted(list(folder.glob("sharp-%s-*.zip" % version)) + list(folder.glob("sharp-%s-*.tar.gz" % version))) if folder.is_dir() else []
    if archives:
        text += ["### Downloads", "", "`hone sharp install %s` takes the right one. By hand: the archive of your platform, unpacked anywhere; "
                 "its START-HERE.txt says the rest." % version, "", "| archive | size | SHA-256 |", "|---|---|---|"]
        for path in archives:
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            text.append("| %s | %.1f MB | `%s` |" % (path.name, path.stat().st_size / 1048576.0, digest))
        text.append("")
    return "\n".join(text)


def check_the_change_list(version):
    """The change list names this release (doc/CHANGELIST.md says how it is kept)."""
    lines = CHANGE_LIST.read_text(encoding="utf-8").splitlines()

    def stop(*why):
        fail(*why, "nothing was built or changed")

    if not any(line.startswith("##### Version %s (" % version) for line in lines):
        stop("THE CHANGE LIST HAS NO SECTION FOR %s: doc/CHANGELIST.md" % version,
             '    Rename its "Current development" section to   ##### Version %s (<date>)   with the runtime' % version,
             '    and compiler version lines at its end, and put a new, empty "Current development" above it.')
    if not any(line.startswith("##### Current development") for line in lines):
        stop('doc/CHANGELIST.md has no "Current development" section: put an empty one at its top')
    waiting, inside = 0, False
    for line in lines:
        if line.startswith("#####"):
            inside = line.startswith("##### Current development")
        elif inside and line.lstrip().startswith("* "):
            waiting += 1
    if waiting:
        stop('THE CHANGE LIST STILL HAS %d LINES UNDER "Current development": doc/CHANGELIST.md' % waiting,
             "    They belong to the release being made: move them into the section of %s." % version)


def version_below(version, lines):
    """The version of the change list's section right below `version`'s, or "" when it is the last one."""
    found = False
    for line in lines:
        named = re.match(r"##### Version (\d+\.\d+\.\d+) \(", line)
        if not named:
            continue
        if found:
            return named.group(1)
        found = named.group(1) == version
    return ""


def check_the_version_below(version):
    """
    THE SECTION BELOW WAS PUBLISHED. The release page shows this version's section only, so it must hold everything since the
    last PUBLISHED release. A version whose release never went out (its build failed, it was only tagged) has no section of its
    own: its lines belong to the next one. So the section right below must be a published GitHub release, asked of `gh`.
    """
    lines = CHANGE_LIST.read_text(encoding="utf-8").splitlines()
    below = version_below(version, lines)
    if not below:
        return
    try:
        asked = subprocess.run(["gh", "release", "view", "v" + below, "--json", "isDraft", "--jq", ".isDraft"],
                               capture_output=True, text=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as why:
        fail("could not ask GitHub whether %s was published (%s): gh must be installed and signed in" % (below, why),
             "nothing was built or changed")
    if asked.returncode != 0 or asked.stdout.strip() != "false":
        state = "is only a draft" if asked.returncode == 0 else "has no GitHub release"
        fail("%s, THE SECTION BELOW %s IN doc/CHANGELIST.md, %s: it was never published" % (below, version, state),
             "    The release page shows the %s section only, so the changes of %s would be missing from it." % (version, below),
             "    Merge the %s section into %s's (one section, the %s heading gone), and delete the tag v%s if it exists."
             % (below, version, below, below),
             "nothing was built or changed")


def ask_before_replacing(version):
    """An existing release of this version (any platform's zip) is replaced only after a typed Y."""
    existing = [chain.zip_of("release", version, platform) for platform in places.PLATFORMS] + [chain.zip_of("release", version)]
    existing = [path for path in existing if path.exists()]
    if not existing:
        return
    made = datetime.datetime.fromtimestamp(max(path.stat().st_mtime for path in existing)).strftime("made %Y-%m-%d %H:%M")
    say("", "releases/%s/ ALREADY HAS %s  (%s)." % (version, ", ".join(path.name for path in existing), made),
        "Going on builds it again and replaces those files. For a new release, give a new number:  release.py <version>")
    answer = ""
    while answer not in ("y", "n"):
        try:
            answer = input("Replace it? [Y/n] ").strip().lower()
        except EOFError:
            fail("", "no answer: nothing was built or changed")
    if answer != "y":
        fail("stopped: nothing was built or changed")


def _stop_at(number, what):
    fail("", "RELEASE STOPPED at step %d (%s): fix what it reports above and run release.py again" % (number, what))


def in_wsl(number, script, *words, stop=True):
    """A step of the Linux half: one of the repository's scripts, run inside WSL. stop=False: a step that may fail without ending the release."""
    what = " ".join([script.name, *words])
    say("", "======== %d of %d: %s" % (number, STEPS, what))
    if run(wsl_command(script, *words)) != 0:
        if stop:
            _stop_at(number, what)
        say("", "STEP %d (%s) DID NOT FINISH: the release goes on without what it builds, and step %d says what is missing from which zip" % (number, what, STEPS))


def here(number, what, build, stop=True):
    """A step of the Windows half: `build` returns what it built, or None when it failed. stop=False: it may fail without ending the release."""
    say("", "======== %d of %d: %s" % (number, STEPS, what))
    if not build():
        if stop:
            _stop_at(number, what)
        say("", "STEP %d (%s) DID NOT FINISH: the release goes on without what it builds, and step %d says what is missing from which zip" % (number, what, STEPS))


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
