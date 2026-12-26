"""
THE CHAIN: which published compiler builds the compiler.   (README.md, "The chain")

Sharp's compiler is written in Sharp, so only a Sharp compiler can build it. EVERY build starts from
the pin - the latest snapshot, committed with the sources (compiler.py): never from a compiler that
exists on one machine only. So the sources can always be built again, at every commit:

THE PIN. build-scripts/seed.txt names the ONE published compiler that builds these sources - a
release (releases/<version>/sharp-<version>.zip) or a snapshot (snapshots/sharp-snapshot-<version>.zip) - and
the sha256 of its zip. It is written by  build.py snapshot <version>  and by release.py, never by hand.

THE CHECK (check() below) builds the compiler up from the pin, the way a machine that has nothing
else would, in three generations:

    1  the pin's compiler compiles the sources          (run by the pin's own VM, where it runs here)
    2  generation 1 compiles the sources
    3  generation 2 compiles the sources                 2 and 3 must be the same bytes

It is test 20, and the check a snapshot makes before it moves the pin. (The day-to-day build,
compiler.py, is generations 1 and 2 of it.)

WHEN IT FAILS at generation 1 or 2, the compiler's own source (or the library it is compiled with)
uses something the pinned compiler does not know. Either take that use out for now, or move the pin
first: set the change aside,  build.py snapshot <next version>  from the sources that still pass,
then put the change back.
"""
import hashlib
import json
import re
import shutil
import urllib.request
import tarfile
import zipfile

from . import compiler, places, sources
from .shell import errors_in, fail, newest, read, say, show_errors, show_last_lines, version_line

PIN_FILE = places.SCRIPTS / "seed.txt"
PROJECT_RELEASES = "https://github.com/AndroDevcd/Sharp/releases"
NEWEST_RELEASE = "https://api.github.com/repos/AndroDevcd/Sharp/releases/latest"

# what check() answers
HOLDS = 0           # the chain holds; the compiler it built is BUILT_COMPILER
BROKEN = 1          # the pin cannot build these sources (or its zip is not the one the pin names)
NOT_CHECKED = 2     # the pin's zip is not on this machine and could not be downloaded
BUILT_COMPILER = places.WORK / "out" / "bootstrap" / "g3" / "sharpc_boot"


class Pin:
    """What seed.txt names: a kind ("release" or "snapshot"), a version, and its zip's sha256."""

    def __init__(self, kind, version, sha256):
        self.kind, self.version, self.sha256 = kind, version, sha256
        self.zip = zip_of(kind, version)
        self.name = "%s %s" % (kind, version)


# THE LATEST SNAPSHOT, in the repository: one file, replaced by every snapshot, kept with git LFS
# (.gitattributes). Every commit carries the snapshot its pin names - a checkout of any commit can
# rebuild its own compiler - and a clone downloads only the one of the commit it checks out.
LATEST_SNAPSHOT = places.SNAPSHOTS / "latest" / "sharp-snapshot.zip"


def archive_extension(platform):
    """.zip for a Windows platform, .tar.gz for every other one (a tar keeps what a zip loses: the "can be run" bit, and every tool of Unix reads it)"""
    return ".zip" if platform.startswith("windows-") else ".tar.gz"


def zip_of(kind, version, platform=None):
    """
    Where the archive of a release or a snapshot belongs in the repository's folder. A release is one archive per PLATFORM
    (sharp-<version>-<platform>.zip for Windows, .tar.gz for the others: places.PLATFORMS); without a platform the name is
    the old all-in-one release's zip. Every release has a folder of its own: releases/<version>/.
    """
    if kind == "release":
        return places.RELEASES / version / (("sharp-%s-%s%s" % (version, platform, archive_extension(platform))) if platform else ("sharp-%s.zip" % version))
    if kind == "snapshot":
        return places.SNAPSHOTS / ("sharp-snapshot-%s.zip" % version)
    return None


def sha256_of(path):
    digest = hashlib.sha256()
    with open(path, "rb") as file:
        for block in iter(lambda: file.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def read_pin():
    """The pin, or None after saying what is wrong with seed.txt."""
    if not PIN_FILE.exists():
        say("no pin: %s is missing" % PIN_FILE)
        return None
    named = {}
    for line in PIN_FILE.read_text(encoding="utf-8").splitlines():
        words = line.split()
        if len(words) == 2 and not line.startswith("#"):
            named[words[0]] = words[1]
    pin = Pin(named.get("kind"), named.get("version"), named.get("sha256"))
    if pin.zip is None or not pin.version or not pin.sha256:
        say("%s does not name a kind (release or snapshot), a version and a sha256" % PIN_FILE)
        return None
    return pin


def write_pin(kind, version):
    """Points the pin at that zip, which must be there."""
    archive = zip_of(kind, version)
    if archive is None or not archive.exists():
        fail("the pin was NOT moved: no zip for %s %s" % (kind, version))
    lines = ['# THE PIN: the published compiler that builds these sources (build-scripts/README.md, "The chain").',
             "# Written by  build.py snapshot <version>  and by release.py - not by hand.",
             "kind     %s" % kind,
             "version  %s" % version,
             "sha256   %s" % sha256_of(archive)]
    with open(PIN_FILE, "w", encoding="utf-8", newline="\n") as file:
        file.write("\n".join(lines) + "\n")
    say("the pin now names %s %s   (build-scripts/seed.txt - part of what you commit)" % (kind, version))


# ---------------------------------------------------------------------------------------------
# getting a zip that is not on the machine
# ---------------------------------------------------------------------------------------------

def _download(url, target):
    """Downloads into `target` (through a .part file, so a broken download leaves nothing). True when it arrived."""
    part = target.with_name(target.name + ".part")
    target.parent.mkdir(parents=True, exist_ok=True)
    try:
        with urllib.request.urlopen(url, timeout=60) as answer, open(part, "wb") as file:
            shutil.copyfileobj(answer, file)
    except Exception:           # no network, not published, GitHub did not answer: all the same to the caller
        part.unlink(missing_ok=True)
        return False
    if part.stat().st_size == 0:
        part.unlink()
        return False
    part.replace(target)
    return True


def fetch_pin(pin):
    """
    Gets the pin's zip when it is not on this machine. A release is downloaded from the project's
    GitHub Releases page (the tag v<version>). A snapshot comes out of the repository itself:
    snapshots/latest/sharp-snapshot.zip of this commit (git LFS), when it is the one the pin names.
    """
    if pin.kind == "snapshot":
        latest = LATEST_SNAPSHOT
        if latest.exists() and latest.stat().st_size < 1024:
            # (a file of a few lines: LFS has not put the zip there, only what points to it)
            say("%s is only git LFS's pointer: get the zip with  git lfs pull  (install git LFS first: git-lfs.com)" % latest)
            return False
        if latest.exists() and sha256_of(latest) == pin.sha256:
            pin.zip.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(latest, pin.zip)
            say("%s taken from %s (the snapshot this commit carries)" % (pin.zip.name, latest))
            return True
        say("%s is not on this machine, and snapshots/latest/ of this commit holds another one: copy it from a backup into %s/"
            % (pin.zip.name, pin.zip.parent))
        return False
    url = "%s/download/v%s/%s" % (PROJECT_RELEASES, pin.version, pin.zip.name)
    say("%s is not on this machine: downloading %s ..." % (pin.zip.name, url))
    if _download(url, pin.zip):
        return True
    say("it could not be downloaded (not published, or no network). Put %s into %s/ by hand." % (pin.zip.name, pin.zip.parent))
    return False


def linux_release_zip(version=None):
    """
    A release zip that holds a Linux VM, for installing from source (install_from_source.py: only its compiler and library are
    used, which every platform's zip has alike): the Linux x86-64 one when there is one, else another Linux platform's, else the
    old all-in-one zip. `version`: that release's; None: the newest on this machine. None when there is none.
    """
    found = []
    for path in list(places.RELEASES.glob("*/sharp-*.zip")) + list(places.RELEASES.glob("*/sharp-*.tar.gz")):
        match = re.fullmatch(r"sharp-(\d+(?:\.\d+)*)(?:-(linux-[a-z0-9]+))?(?:\.zip|\.tar\.gz)", path.name)
        if match and (version is None or match.group(1) == version):
            found.append((tuple(int(n) for n in match.group(1).split(".")), 0 if match.group(2) == "linux-x64" else (1 if match.group(2) else 2), path))
    if not found:
        return None
    if version is None:
        newest_number = max(number for number, _, _ in found)
        found = [item for item in found if item[0] == newest_number]
    return min(found, key=lambda item: item[1])[2]


def fetch_newest_release():
    """
    A FIRST COMPILER FOR A MACHINE THAT HAS NONE: the newest release's zip, downloaded from the
    project's GitHub Releases page into releases/. Returns its path; stops, having said what to do
    by hand, when it cannot.
    """
    by_hand = "download sharp-<version>-linux-x64.tar.gz from %s/latest into %s/<version>/ by hand, then run this again" % (PROJECT_RELEASES, places.RELEASES)
    try:
        with urllib.request.urlopen(NEWEST_RELEASE, timeout=60) as answer:
            files = json.load(answer).get("assets", [])
    except Exception:
        files = []
    # (a release is one zip per platform: the Linux x86-64 one is taken - only its compiler and library are used)
    urls = [file["browser_download_url"] for file in files
            if re.fullmatch(r"sharp-\d+(?:\.\d+)*(?:-linux-x64\.tar\.gz|\.zip)", file.get("name", ""))]
    if not urls:
        fail("NO COMPILER TO START FROM, and the newest release could not be found (no network, or GitHub did not answer): " + by_hand)
    name = urls[0].rsplit("/", 1)[1]
    target = places.RELEASES / re.match(r"sharp-(\d+(?:\.\d+)*)", name).group(1) / name
    say("no Sharp compiler on this machine to start from: downloading %s from the project's GitHub Releases page ..." % target.name)
    if not _download(urls[0], target):
        fail("the download of %s did not finish: %s" % (urls[0], by_hand))
    return target


# ---------------------------------------------------------------------------------------------
# toolchains: releases and snapshots unpacked, ready to run
# ---------------------------------------------------------------------------------------------

def extract(archive, into):
    """Unpacks a .zip or a .tar.gz (what a release is) into a folder; a tar keeps the "can be run" bit."""
    if str(archive).endswith(".tar.gz"):
        with tarfile.open(archive, "r:gz") as file:
            file.extractall(into, filter="data") if hasattr(tarfile, "data_filter") else file.extractall(into)
    else:
        with zipfile.ZipFile(archive) as file:
            file.extractall(into)


def unpack_toolchain(archive, name):
    """
    A release or snapshot unpacked, ready to run, in build/toolchains/<name>/ (linux/sharp,
    windows/sharp.exe, shared/compiler, shared/lib). Returns the folder. Nothing there is precious:
    it is unpacked again when the zip is another one.
    """
    folder = places.REPO / "build" / "toolchains" / name
    marker = folder / ".unpacked-from"
    sha = sha256_of(archive)
    if read(marker).strip() != sha:
        unpacking = folder.with_name(name + ".unpacking")
        shutil.rmtree(folder, ignore_errors=True)
        shutil.rmtree(unpacking, ignore_errors=True)
        extract(archive, unpacking)
        # the archive holds one folder, sharp-<version>/: its contents are the toolchain
        inside = [entry for entry in unpacking.iterdir() if entry.is_dir()]
        if len(inside) != 1:
            fail("could not unpack %s: it does not hold one folder" % archive)
        inside[0].rename(folder)
        shutil.rmtree(unpacking, ignore_errors=True)
        for program in (folder / "linux").glob("*"):       # (a zip does not say "can be run" in a way unpacking keeps)
            program.chmod(0o755)
        marker.write_text(sha + "\n")
    return folder


def unpack_every_toolchain():
    """Every release and snapshot that is on this machine, unpacked into build/toolchains/."""
    archives = (sorted(places.RELEASES.glob("*/sharp-*.zip")) + sorted(places.RELEASES.glob("*/sharp-*.tar.gz"))
                + sorted(places.SNAPSHOTS.glob("sharp-snapshot-*.zip")))
    for archive in archives:
        name = archive.name[len("sharp-"):].removesuffix(".tar.gz").removesuffix(".zip")
        if not name.startswith("snapshot-"):
            name = "release-" + name
        say("%s   %s" % (name, unpack_toolchain(archive, name)))


# ---------------------------------------------------------------------------------------------
# the check
# ---------------------------------------------------------------------------------------------

class Pinned:
    """The pin's compiler, unpacked and ready to run: `vm` runs `compiler`."""

    def __init__(self, pin, vm, compiler):
        self.pin, self.vm, self.compiler = pin, vm, compiler


def pinned():
    """
    The pinned compiler, ready to run - or HOLDS is not what it is: NOT_CHECKED when its zip cannot
    be had here, BROKEN when the zip is not the one the pin names (said why, both). Returns a Pinned,
    or one of those two numbers.
    """
    pin = read_pin()
    if pin is None:
        return NOT_CHECKED
    if not pin.zip.exists() and not fetch_pin(pin):
        say("the pin is %s, and its zip is not here" % pin.name)
        return NOT_CHECKED
    if sha256_of(pin.zip) != pin.sha256:
        say("%s IS NOT THE FILE THE PIN NAMES (another sha256 than build-scripts/seed.txt says): damaged, "
            "or built again under the same number. Get the published one." % pin.zip.name)
        return BROKEN
    toolchain = unpack_toolchain(pin.zip, "%s-%s" % (pin.kind, pin.version))
    pinned_compiler = newest((toolchain / "shared" / "compiler").glob("sharpc-v*"))
    if pinned_compiler is None:
        say("no compiler (shared/compiler/sharpc-v...) in %s" % pin.zip.name)
        return BROKEN
    # the pin's own VM runs its compiler: a newer VM need not be able to. (Where that VM does not
    # run - another kind of machine - the VM of the sources has to do.)
    # (linux/sharp-vm; linux/sharp in a snapshot or release from before the VM had two programs)
    pinned_vm = places.installed_vm(toolchain / "linux")
    if not version_line(pinned_vm).startswith("sharp"):
        pinned_vm = places.VM
    return Pinned(pin, pinned_vm, pinned_compiler)


def check():
    """
    Builds the compiler from the pin in three generations (the top of this file). Must end
    "the chain: OK". Returns HOLDS, BROKEN or NOT_CHECKED.
    """
    if not places.VM.exists():
        fail("no Linux VM at %s: run  python3 build-scripts/build.py  first" % places.VM)
    if not (places.WORK / "src" / "compiler").is_dir():
        sources.copy_sources()

    found = pinned()
    if not isinstance(found, Pinned):
        if found == NOT_CHECKED:
            say("the chain was NOT checked")
        return found
    pin, pinned_vm, pinned_compiler = found.pin, found.vm, found.compiler

    out = places.WORK / "out" / "bootstrap"
    shutil.rmtree(out, ignore_errors=True)

    def generation(number, vm, with_compiler):
        """The sources compiled into out/g<number>/sharpc_boot. True when it worked."""
        folder = out / ("g%d" % number)
        folder.mkdir(parents=True, exist_ok=True)
        # (every generation is written under one name and then moved: the name given to -o is written into the file)
        written = out / "sharpc_boot"
        if not compiler.compile_itself(vm, with_compiler, written, folder / "c.txt"):
            return False
        written.rename(folder / "sharpc_boot")
        return True

    def broken(number, what_happened):
        said = read(out / ("g%d" % number) / "c.txt")
        say("THE CHAIN IS BROKEN at generation %d: %s" % (number, what_happened))
        show_errors(said, limit=30)
        if errors_in(said) == 0:
            show_last_lines(said, 5, 190)
        say("    (whole output: %s/g%d/c.txt; the top of build-scripts/steps/chain.py says what to do)" % (out, number))
        return BROKEN

    say("the pin: %s   (%s)" % (pin.name, pin.zip.name))
    if not generation(1, pinned_vm, pinned_compiler):
        return broken(1, "the compiler of %s cannot compile these sources" % pin.name)
    # generation 1 is the new compiler in the old compiler's code: the VM of the sources runs it, or the pin's
    first = out / "g1" / "sharpc_boot"
    if not generation(2, places.VM, first) and not generation(2, pinned_vm, first):
        return broken(2, "the compiler that %s built does not compile the sources" % pin.name)
    if not generation(3, places.VM, out / "g2" / "sharpc_boot"):
        return broken(3, "the second generation does not compile the sources")
    second, third = (out / "g2" / "sharpc_boot").read_bytes(), (out / "g3" / "sharpc_boot").read_bytes()
    if second != third:
        say("THE CHAIN IS BROKEN: generations 2 and 3 are not the same bytes (%s/g2, %s/g3) - the compiler does not reproduce itself" % (out, out))
        return BROKEN
    say("the chain: OK   (%s builds these sources; generations 2 and 3 are the same %d bytes)" % (pin.name, len(third)))
    return HOLDS
