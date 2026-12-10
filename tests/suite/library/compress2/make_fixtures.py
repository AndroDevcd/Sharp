#!/usr/bin/env python3
"""
Makes tests/suite/library/compress2/fixtures.sharp: data that the REFERENCE tools wrote (Python's zlib, gzip, bz2 and tarfile,
which are zlib, libbz2 and the tar formats' own code), as base64 in functions of the module, so that the tests of std.compress
prove that Sharp reads what others write.

    wsl python3 make_fixtures.py > fixtures.sharp

(Zstandard and LZ4 have no tool in the test machine's Python; their vectors are written by hand from the specifications in
zstd.sharp and lz4.sharp of this folder.)
"""
import base64
import bz2
import gzip
import io
import struct
import sys
import tarfile
import time
import zlib

out = []


def fx(name, data, note=""):
    b64 = base64.b64encode(data).decode()
    out.append("/** %s (%d bytes) */" % (note or name, len(data)))
    out.append("def fx_%s() : _int8[] {" % name)
    # long texts are cut in pieces so that no line is gigantic
    pieces = [b64[i:i + 100] for i in range(0, len(b64), 100)] or [""]
    out.append("    text := new char_buffer();")
    for p in pieces:
        out.append('    text.append("%s");' % p)
    out.append("    return base64.decode_bytes(text.build())!!;")
    out.append("}")
    out.append("")


# ---- the plain texts
vocab = ["alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta", "iota", "kappa", "lambda", "mu", "the", "quick", "brown", "fox"]
seed = 12345
words = []
for i in range(1100):
    seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
    words.append(vocab[(seed >> 16) % len(vocab)])
text = (" ".join(words) + "\n").encode()
noise = bytearray()
seed = 99
for i in range(3000):
    seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
    noise.append((seed >> 16) & 0xFF)
noise = bytes(noise)

fx("text", text, "the text everything is packed from")
fx("noise", noise, "bytes that do not repeat")

# ---- gzip
def gz(data, level=6, name=None, mtime=0, comment=None):
    buf = io.BytesIO()
    with gzip.GzipFile(filename=name or "", mode="wb", fileobj=buf, compresslevel=level, mtime=mtime) as f:
        f.write(data)
    raw = bytearray(buf.getvalue())
    if comment is not None:
        # python's GzipFile has no comment: set FCOMMENT and put it after the name
        raw[3] |= 16
        pos = 10
        if raw[3] & 8:
            pos = raw.index(0, pos) + 1
        raw[pos:pos] = comment.encode() + b"\0"
    return bytes(raw)


fx("gzip_plain", gz(text, 6), "the text, gzip level 6, no name, no time")
fx("gzip_named", gz(text, 9, name="report.txt", mtime=1700000000, comment="made by python"), "the text, gzip level 9, name report.txt, time 1700000000, comment")
fx("gzip_level1", gz(text, 1), "the text, gzip level 1")
fx("gzip_multi", gz(b"first member\n") + gz(b"second member\n") + gz(b"third member\n"), "three gzip members one after the other")
fx("gzip_empty", gz(b""), "gzip of nothing")
fx("gzip_zeros", gz(b"\0" * 5000000), "gzip of 5,000,000 zero bytes (a 5 KB bomb of a harmless size)")
fx("gzip_noise", gz(noise), "gzip of random bytes")
# a header with an extra field and a header checksum
body = zlib.compressobj(6, zlib.DEFLATED, -15)
raw_def = body.compress(b"extra and hcrc") + body.flush()
head = bytearray(b"\x1f\x8b\x08\x06" + struct.pack("<I", 0) + b"\x00\x03")
extra = b"AB" + struct.pack("<H", 3) + b"xyz"
head += struct.pack("<H", len(extra)) + extra
hcrc = zlib.crc32(bytes(head)) & 0xFFFF
head += struct.pack("<H", hcrc)
fx("gzip_extra_hcrc", bytes(head) + raw_def + struct.pack("<II", zlib.crc32(b"extra and hcrc"), len(b"extra and hcrc")), "gzip with an extra field and a header checksum")

# ---- zlib and raw deflate
for level in (1, 6, 9):
    fx("zlib_%d" % level, zlib.compress(text, level), "the text, zlib level %d" % level)
zdict = b"the quick brown fox alpha beta gamma delta"
c = zlib.compressobj(6, zlib.DEFLATED, 15, 8, zlib.Z_DEFAULT_STRATEGY, zdict)
fx("zlib_dictionary", c.compress(text) + c.flush(), "the text, zlib with a preset dictionary")
fx("zlib_dictionary_bytes", zdict, "the preset dictionary")
c = zlib.compressobj(6, zlib.DEFLATED, -15)
fx("raw_deflate", c.compress(text) + c.flush(), "the text, raw deflate")
c = zlib.compressobj(6, zlib.DEFLATED, -15)
part_a = text[:3000]
part_b = text[3000:]
first = c.compress(part_a) + c.flush(zlib.Z_SYNC_FLUSH)
second = c.compress(part_b) + c.flush(zlib.Z_FINISH)
fx("raw_sync_first", first, "raw deflate of the first 3000 bytes of the text, ended with a sync flush")
fx("raw_sync_second", second, "the rest of that stream")
fx("zlib_stored", zlib.compress(noise, 0), "zlib level 0: stored blocks")
fx("zlib_fixed", zlib.compress(b"aaaaaaaaaabbbbbbbbbbaaaaaaaaaa", 6), "zlib with a short text (fixed codes)")
fx("zlib_zeros", zlib.compress(b"\0" * 3000000, 9), "zlib of 3,000,000 zero bytes")

# ---- bzip2
fx("bzip2_9", bz2.compress(text, 9), "the text, bzip2 block size 9")
fx("bzip2_1", bz2.compress(text, 1), "the text, bzip2 block size 1")
fx("bzip2_multi", bz2.compress(b"first stream\n") + bz2.compress(b"second stream\n"), "two bzip2 streams one after the other")
fx("bzip2_empty", bz2.compress(b""), "bzip2 of nothing")
fx("bzip2_noise", bz2.compress(noise), "bzip2 of random bytes")
fx("bzip2_zeros", bz2.compress(b"\0" * 4000000), "bzip2 of 4,000,000 zero bytes")
big = (text * 200)
fx("bzip2_big", bz2.compress(big, 1), "bzip2, block size 1, of the text 200 times (more than one block)")


# ---- tar
def tar_bytes(fmt, entries):
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf, mode="w", format=fmt) as t:
        for kind, name, content, extra in entries:
            ti = tarfile.TarInfo(name)
            ti.mtime = extra.get("mtime", 1700000000)
            ti.mode = extra.get("mode", 0o644)
            ti.uname = extra.get("uname", "user")
            ti.gname = extra.get("gname", "group")
            ti.uid = extra.get("uid", 1000)
            ti.gid = extra.get("gid", 1000)
            if kind == "file":
                ti.size = len(content)
                t.addfile(ti, io.BytesIO(content))
            elif kind == "dir":
                ti.type = tarfile.DIRTYPE
                ti.mode = extra.get("mode", 0o755)
                t.addfile(ti)
            elif kind == "symlink":
                ti.type = tarfile.SYMTYPE
                ti.linkname = content
                t.addfile(ti)
            elif kind == "hardlink":
                ti.type = tarfile.LNKTYPE
                ti.linkname = content
                t.addfile(ti)
    return buf.getvalue()


plain = [
    ("dir", "docs", None, {}),
    ("file", "docs/readme.txt", b"read me\n", {"mode": 0o644}),
    ("file", "run.sh", b"#!/bin/sh\necho hi\n", {"mode": 0o755}),
    ("file", "empty.txt", b"", {}),
    ("file", "docs/big.txt", text, {}),
]
fx("tar_ustar", tar_bytes(tarfile.USTAR_FORMAT, plain), "a ustar archive: docs/, docs/readme.txt, run.sh, empty.txt, docs/big.txt")
fx("tar_pax", tar_bytes(tarfile.PAX_FORMAT, plain), "the same entries in pax format")
fx("tar_gnu", tar_bytes(tarfile.GNU_FORMAT, plain), "the same entries in GNU format")

long_name = "/".join(["directory_with_a_long_name_%d" % i for i in range(6)]) + "/file.txt"   # more than 200 bytes
long_flat = "a" * 130 + ".txt"                                                               # more than 100 bytes, no slash to cut at
unicode_name = "café/日本語.txt"
longs = [
    ("file", long_name, b"long path\n", {}),
    ("file", long_flat, b"long flat name\n", {}),
    ("file", unicode_name, b"unicode\n", {}),
    ("symlink", "link_to_readme", "docs/readme.txt", {}),
    ("file", "big_time.txt", b"far future\n", {"mtime": 20000000000, "uid": 5000000, "uname": "u" * 40}),
]
fx("tar_pax_long", tar_bytes(tarfile.PAX_FORMAT, longs), "pax archive: a path of 200+ bytes, a flat name of 134 bytes, unicode, a symlink, a time and uid beyond ustar")
fx("tar_gnu_long", tar_bytes(tarfile.GNU_FORMAT, longs[:2] + longs[3:4]), "GNU archive: long names (L entries) and a symlink")
fx("tar_ustar_long", tar_bytes(tarfile.USTAR_FORMAT, [("file", long_name[:150], b"prefix split\n", {})]), "ustar archive: a 150-byte path that uses the prefix field")
links = [
    ("file", "original.txt", b"the original\n", {}),
    ("hardlink", "copy.txt", "original.txt", {}),
    ("symlink", "sym.txt", "original.txt", {}),
]
fx("tar_links", tar_bytes(tarfile.PAX_FORMAT, links), "a file, a hard link to it, a symbolic link to it")
evil = [
    ("file", "../escape.txt", b"escaped\n", {}),
]
fx("tar_dotdot", tar_bytes(tarfile.GNU_FORMAT, evil), "an entry named ../escape.txt")
fx("tar_absolute", tar_bytes(tarfile.GNU_FORMAT, [("file", "/tmp/absolute_escape.txt", b"absolute\n", {})]), "an entry with an absolute path")
fx("tar_nested_dotdot", tar_bytes(tarfile.GNU_FORMAT, [("file", "a/b/../../../nested_escape.txt", b"nested\n", {})]), "an entry named a/b/../../../nested_escape.txt")
fx("tar_backslash", tar_bytes(tarfile.GNU_FORMAT, [("file", "..\\win_escape.txt", b"backslash\n", {})]), "an entry with a backslash in its name")
fx("tar_strip", tar_bytes(tarfile.USTAR_FORMAT, [("dir", "project", None, {}), ("file", "project/src/main.txt", b"main\n", {}), ("file", "top.txt", b"top\n", {})]), "project/, project/src/main.txt, top.txt")
tg = tar_bytes(tarfile.PAX_FORMAT, plain)
fx("tar_gz", gz(tg), "the pax archive, gzipped")
fx("tar_bz2", bz2.compress(tg), "the pax archive, bzip2 compressed")


# ---- hand-assembled raw deflate (RFC 1951 bit by bit), for what no tool writes: a repeat from before the start
class Bits:
    def __init__(self):
        self.value = 0
        self.count = 0

    def put(self, value, n):            # least significant bit first (header fields, extra bits)
        self.value |= value << self.count
        self.count += n

    def code(self, value, n):           # Huffman codes go from the most significant bit down
        for i in range(n - 1, -1, -1):
            self.put((value >> i) & 1, 1)

    def bytes(self):
        return self.value.to_bytes((self.count + 7) // 8, "little")


b = Bits()
b.put(1, 1)
b.put(1, 2)                              # the last block, fixed codes
b.code(0x30 + 0x61, 8)                   # the literal 'a'
b.code(1, 7)                             # the length symbol 257: 3 bytes
b.code(4, 5)
b.put(0, 1)                              # the distance code 4 with 1 extra bit: 5 back - but only 1 byte is written
b.code(0, 7)                             # the end of the block
fx("raw_bad_distance", b.bytes(), "raw deflate: a literal, then a repeat 5 bytes back")
b = Bits()
b.put(1, 1)
b.put(1, 2)
b.code(0x30 + 0x61, 8)
b.code(1, 7)
b.code(0, 5)                             # distance code 0: 1 back: fine
b.code(0, 7)
fx("raw_good_repeat", b.bytes(), "raw deflate: a literal, then a repeat 1 back, 3 long: aaaa")
b = Bits()
b.put(1, 1)
b.put(2, 2)                              # dynamic block
b.put(31, 5)                             # 257 + 31 = 288 literal codes: more than 286
b.put(0, 5)
b.put(0, 4)
fx("raw_too_many_codes", b.bytes() + b"\0" * 8, "raw deflate: a dynamic block that says 288 literal codes")

# ---- the text of the file
print("mod suite.library.compress2;")
print()
print("import ( std.data, std.io )")
print()
print("/**")
print(" * Data written by the reference tools (Python's zlib, gzip, bz2 and tarfile), as base64. GENERATED by make_fixtures.py in this")
print(" * folder: change that file, not this one.")
print(" */")
print()
print("\n".join(out))
