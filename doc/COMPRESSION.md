# Compression and archives (std.compress)

DEFLATE (raw, zlib, gzip), Zstandard, bzip2, LZ4 and tar, each in one-shot and in streaming form, with guards against
decompression bombs and path traversal. Written 2026-12-10.

```
import ( std.compress )

small := zstd.compress(bytes);                       same := zstd.decompress(small);
small := gzip.compress(bytes);                       same := gzip.decompress(small);        // 256 MiB at most
small := bzip2.compress(bytes, 9);                   small := lz4.compress(bytes, 9);

tar.extract_file(new file("src.tar.gz"), "/tmp/out");               // any of the four compressions, or none
tar.pack_gzip(new file("project"), new file("project.tar.gz"));
```

## What is where

| File (stdlib/std/compress) | What |
|---|---|
| `deflate.sharp`, `gzip.sharp`, `zip.sharp` | the one-shot DEFLATE, gzip, zlib and zip (existing; `decompress` got a limit, see below) |
| `stream.sharp` | the two interfaces `stream_compressor` / `stream_decompressor`, `output_guard`, `compress_limits`, `crc32_running`, `adler32_running`, `compressing_writer` / `decompressing_reader` (adapters to std.io byte streams) |
| `deflate_stream.sharp` | `deflate_compressor` / `deflate_decompressor` for raw, zlib and gzip; `gzip_header`; preset dictionaries; multi-member gzip; flush modes |
| `zstd.sharp` | `zstd`, `zstd_compressor`, `zstd_decompressor` (levels -7 to 22, dictionaries, checksums, skippable frames, concatenated frames) |
| `bzip2.sharp` | `bzip2`, `bzip2_compressor`, `bzip2_decompressor` (multi-stream, small mode) |
| `lz4.sharp` | `lz4` (frame format and raw blocks), `lz4_compressor`, `lz4_decompressor`, `xxhash32_running` |
| `tar.sharp`, `tar_writer.sharp`, `tar_extract.sharp` | `tar_reader` (streaming events), `tar_writer`, `tar_extractor`, `tar_paths`, `tar_limits`, `tar_extract_options`, and the functions of `tar` |
| `runtime/interrupts/native/area_compress.cpp` | the native part (area `compress`, `which` 200 - 249); `stdlib/platform/kernel/native/door_compress.sharp` is its door |
| `runtime/third_party/{zstd,bzip2,lz4}` | the libraries (below) |

## The streaming API

Every codec has the same two shapes:

```
packer := new zstd_compressor(5);                    // or deflate_compressor(deflate_format.GZIP, 6), bzip2_compressor(9), lz4_compressor(1)
out.write_all(packer.write(piece));                  // what is ready so far; may be empty
out.write_all(packer.flush());                       // make what was written readable by a decompressor (see "flush")
out.write_all(packer.finish());                      // the rest, with the trailer; once

unpacker := new zstd_decompressor().limit(64 * 1024 * 1024).ratio(200);
out.put_bytes(unpacker.feed(piece));                 // any size of pieces, cut anywhere
unpacker.finish();                                   // throws compress_exception when the data was cut off
unpacker.is_done();  unpacker.unused();              // a complete stream, and the bytes after it
```

`compressing_writer(target, engine)` and `decompressing_reader(source, engine)` put the same objects behind std.io's
`byte_writer` / `byte_reader`. Nothing needs closing: every native state lives in an array of the VM's own (see
"how the native part works") and goes away with the object.

**Flush** is the sync flush of DEFLATE (readable at once), zstd's flush (readable at once), LZ4's block end (readable at
once). For bzip2 it ends the block, and a reader gets that block once the next bytes have come - bzip2 has no better marker.

## Guards

* One-shot decompress functions (`gzip`, `zlib`, `deflate`, `zstd`, `bzip2`, `lz4`) stop at `compress_limits.output`
  (256 MiB) with `compress_limit_exception` (a subclass of `compress_exception`); a second argument gives another limit
  (-1: none). zstd frames that state their size are refused before a byte is made.
* Stream objects have `limit(n)` (output bytes) and `ratio(n)` (output per input byte, with 64 KiB of allowance) and
  none by default - they are meant for data of any size; set them for data you do not trust. The limit is checked
  as bytes come out, not at the end.
* zstd refuses a frame whose window is larger than `compress_limits.zstd_window` (64 MiB) before memory is taken
  (`max_window(n)` on the decompressor changes it): a few header bytes can ask for gigabytes.
* tar: `tar_limits` (entries 1,000,000, entry 8 GiB, total 64 GiB, path 4096 bytes, pax / long-name header 1 MiB), checked
  when a header is read, before the content. Extraction refuses `..`, absolute paths, drive letters, backslashes and 0
  bytes (`tar_unsafe_exception`), never creates links, devices or fifos (an entry of those kinds throws, or is skipped after
  `skip_special()`), writes files piece by piece and removes the one that failed half way.

## What was decided and why

* **Native state in a Sharp array, not handles.** zstd and bzip2 keep their contexts inside an `_int8[]` that the Sharp object
  owns: zstd's *static* contexts (`ZSTD_initStaticCStream`), bzip2 with allocator hooks that carve the same array. The collector
  never moves an object, so the C pointers inside stay valid; and a context that is let go is freed by the collector: no
  `close()` that can be forgotten, no table of handles, no leak. Each call gets the array. (Costs: the array is zero-filled when
  made - about 1 MiB at zstd level 3, 8 MiB at 19 - and a context cannot change its parameters after the first write.)
* **DEFLATE streams without a native stream.** The existing native compressor/decompressor are one-shot. The stream classes
  use two small additions (`sn_deflate_part`, `sn_inflate_part`): a compressor that takes the last 32 KiB of earlier input as
  history and can end with a sync flush, and a decompressor that decodes whole blocks and stops cleanly where a block is not all
  there. The Sharp side keeps the 32 KiB window and the bit position and calls again when more has come (re-reading is kept linear
  for huge blocks). This is why the streams match one-shot ratios.
* **The LZ4 frame in Sharp.** Only the block compressor/decompressor and xxHash32 are native; the frame (header with its check
  byte, blocks, block and content checksums, content size, skippable frames, dictionaries) is Sharp, per the specification. The
  compressor writes independent blocks; the decompressor reads linked ones too.
* **tar is all Sharp.** Parsing and writing a header is a few hundred bytes of work per entry; the data bytes are never touched,
  so there is nothing for C to speed up.
* **Brotli: not included.** Its decoder alone drags a 122 KB built-in dictionary (the compressor several times that); web content
  already gets gzip and zstd, and Brotli adds a dependency without a use the other formats do not cover. It can be added as another
  codec in this area (MIT licence) if wanted.
* **No separate Sharp fallback for zstd, bzip2 and LZ4.** They throw `compress_exception` naming the missing native library
  (`native_compress.is_there()` asks). DEFLATE keeps a Sharp fallback (stored blocks for streams, the existing inflater for reading).

## The libraries chosen

| Library | Version | Licence | Why this one | Code size at -O2 (object files, x64) |
|---|---|---|---|---|
| zstd | 1.5.7 | BSD-3-Clause (the dual licence's BSD option; the GPLv2 option is not used or included) | the reference implementation, the only complete one; compress + decompress, no multithreading, assembly decoder disabled (needs a `.S` file) | about 590 KB (the decoder side alone: about 130 KB) |
| libbz2 | 1.0.8 | bzip2 licence (BSD-style) | the reference implementation, 9 small C files, allocator hooks built in, no dependencies | about 60 KB |
| LZ4 | 1.10.0 (lib: `lz4.c`, `lz4hc.c`) | BSD-2-Clause (the library; the programs are GPLv2 and not here) | the reference; its `lz4frame.c` and `xxhash.c` are left out (the frame is Sharp, xxHash32 is 40 lines in the area file) | about 135 KB |

Considered and not taken: zstd's decompression-only amalgamation (the user asked for compression too), miniz and zlib-ng
(DEFLATE already exists natively), libdeflate (faster DEFLATE; not needed), lzma-sdk / xz (not asked for), Brotli (above).

Every vendored folder has its `LICENSE` and a `VERSION.txt` (source URL, version, SHA-256 of the archive, what was kept, what was
changed). The only change to upstream is one line in zstd's `common/portability_macros.h` (`#define ZSTD_DISABLE_ASM 1`).
The licence texts for `doc/THIRD_PARTY_LICENSES.txt` are in `doc/changes_pending/compress.md`.

## Numbers (Windows x64, this machine, 32 MB of text-like data, one thread)

| | size | compress | decompress |
|---|---|---|---|
| zstd level 1 | 16 % | 690 MB/s | 1200 MB/s |
| zstd level 3 | 16 % | 820 MB/s | 1200 MB/s |
| zstd level 19 | 9 % | 2.5 MB/s | 1200 MB/s |
| zstd level 3, stream, 64 KiB pieces | 16 % | 710 MB/s | 1000 MB/s |
| LZ4 level 1 (frame) | 43 % | 610 MB/s | 740 MB/s |
| LZ4 level 9 | 17 % | 15 MB/s | 730 MB/s |
| gzip level 6, one-shot (existing native) | 12 % | 44 MB/s | 640 MB/s |
| gzip level 6, stream, 64 KiB pieces | 12 % | 41 MB/s | 420 MB/s |
| bzip2, block size 9 | 9 % | 18 MB/s | 70 MB/s |
| CRC-32 / xxHash32 / Adler-32 (Sharp) | | 3800 / 2500 / 1050 MB/s | |
| tar reader (64 KiB pieces) | | | 2500 MB/s |

(The data is words from a list of ten, so ratios flatter every codec; the speeds are the point. Run
`benchmark`-style checks on your own data.)

## Tests

`tests/suite/library/compress2/`: `deflate_streams.sharp`, `zstd.sharp`, `bzip2.sharp`, `lz4.sharp`, `tar.sharp`, with
`helpers.sharp` and the generated `fixtures.sharp` (`make_fixtures.py`, run in WSL, writes data with Python's zlib, gzip,
bz2 and tarfile). They cover: round trips over sizes around every block boundary (0, 1, 32767/8/9, 65535/6/7, megabytes) and
kinds of data (noise, words, zeros); the same data in pieces of 1 byte to a megabyte; flush; streams cut at every place; a bit turned
everywhere; checksum and length errors with their messages; bombs, limits and ratios; known vectors (RFC 8878 frames assembled by
hand, the empty LZ4 frame the lz4 tool writes, xxHash32 reference values, Python's files); preset and zstd dictionaries; threads; tar
in ustar, pax and GNU formats, long names, unicode, big numbers, links, every traversal attack, limits, sparse refusal. Our ustar
archive is byte for byte what Python's tarfile writes.

Checked by hand against the reference tools (not in the suite): files written by our `deflate_compressor` (gzip with name, comment
and time; zlib with and without a preset dictionary; raw with sync-flushed parts), `bzip2_compressor` (also several blocks) and
`tar_writer` (pax and GNU long names, symlink, unicode, times and ids beyond ustar) are read by Python's gzip, zlib, bz2 and tarfile,
and GNU `gzip -t`, `bzip2 -t`, `tar tvf` accept them.

## Not done / limits

* No zstd or lz4 reference tool was on the machine: those two are checked against vectors assembled from the specifications, the
  libraries' own checksums and round trips, not against files of the `zstd` / `lz4` programs. (The library is the reference.)
* Zstandard: no dictionary training (the `zstd --train` tool), no multithreaded compression, no long-distance matching option, no
  legacy formats; a compressor cannot change its level or checksum after the first write; a dictionary on a stream is copied into
  its memory.
* LZ4: the compressor writes independent blocks only (no linked blocks, no content size in the header, no dictionary).
* tar: no sparse files, no multi-volume archives, no extended attributes (kept as `entry.pax` records, not applied), no symbolic or
  hard links on extraction, ownership is not applied (no chown); `tar.pack` follows what the file system shows and keeps no ids.
* xz / lzma, Brotli, zip64 and encrypted zip entries are not here.
* Not run: the VM on Linux, ARM64 and ARM32 - the native files were only compiled for them (`crosscheck.py`).
