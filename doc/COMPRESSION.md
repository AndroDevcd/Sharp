# Compression and archives (std.compress)

DEFLATE (raw, zlib, gzip), Zstandard, bzip2, LZ4 and tar, each in one-shot and in streaming form, with guards against
decompression bombs and path traversal.

```
import ( std.compress )

small := zstd.compress(bytes);                       same := zstd.decompress(small);
gz := gzip.compress(bytes);                          back := gzip.decompress(gz);           // 256 MiB at most
bz := bzip2.compress(bytes, 9);                      fast := lz4.compress(bytes, 9);

tar.extract_file(new file("src.tar.gz"), "/tmp/out");               // any of the four compressions, or none
tar.pack_gzip(new file("project"), new file("project.tar.gz"));
```

`zstd`, `gzip`, `bzip2` and `lz4` also have `compress_text` / `decompress_text` and `compress_file` / `decompress_file`.

## The streaming API

Every codec has the same two shapes:

```
out := new byte_buffer();
packer := new zstd_compressor(5);                    // or deflate_compressor(deflate_format.GZIP, 6), bzip2_compressor(9), lz4_compressor(1)
out.put_bytes(packer.write(piece));                  // what is ready so far; may be empty
out.put_bytes(packer.flush());                       // make what was written readable by a decompressor (see "flush")
out.put_bytes(packer.finish());                      // the rest, with the trailer; once

unpacker := new zstd_decompressor().limit(64 * 1024 * 1024).ratio(200);
out.put_bytes(unpacker.feed(piece));                 // any size of pieces, cut anywhere
unpacker.finish();                                   // throws compress_exception when the data was cut off
unpacker.is_done();  unpacker.unused();              // a complete stream, and the bytes after it
```

`compressing_writer(target, engine)` and `decompressing_reader(source, engine)` put the same objects behind std.io's
`byte_writer` / `byte_reader`. Nothing needs closing: the native state lives in memory the Sharp object owns and goes away
with the object.

**Flush** makes what was written so far readable at once for DEFLATE, zstd and LZ4. For bzip2 it ends the block, and a reader
gets that block once the next bytes have come - bzip2 has no better marker.

## Guards

* One-shot decompress functions (`gzip`, `zlib`, `deflate`, `zstd`, `bzip2`, `lz4`) stop at `compress_limits.output`
  (256 MiB by default) with `compress_limit_exception` (a subclass of `compress_exception`); a second argument gives another limit
  (-1: none) - except `zlib.decompress`, which has only the default.
* Stream objects have `limit(n)` (output bytes) and `ratio(n)` (output per input byte) and none by default - they are meant
  for data of any size; set them for data you do not trust. The limit is checked as bytes come out, not at the end.
* zstd refuses a frame that asks for a larger window than `compress_limits.zstd_window` before memory is taken
  (`max_window(n)` on the decompressor changes it): a few header bytes can ask for gigabytes.
* tar: `tar_limits` (entries, entry size, total size, path length, header size; each has a default you can change) are checked
  when a header is read, before the content. Extraction refuses `..`, absolute paths, drive letters, backslashes and 0
  bytes (`tar_unsafe_exception`), never creates links, devices or fifos (an entry of those kinds throws, or is skipped after
  `skip_special()` on `tar_extract_options`), writes files piece by piece and removes the one that failed half way.

## What was decided and why

* **No handles to close.** zstd and bzip2 keep their native state inside memory owned by the Sharp object, so a compressor
  that is let go is freed by the collector: no `close()` that can be forgotten, no leak. The cost: a compressor cannot change
  its parameters after the first write.
* **DEFLATE streams match one-shot ratios.** The stream classes keep the history window on the Sharp side and call the native
  compressor and decompressor block by block.
* **The LZ4 frame and tar are Sharp.** Only the LZ4 block codec and its checksum are native; the frame format is Sharp, per the
  specification. tar never touches the data bytes, so there is nothing for C to speed up.
* **Brotli: not included.** Its decoder alone carries a large built-in dictionary; web content already gets gzip and zstd.
* **No Sharp fallback for zstd, bzip2 and LZ4.** Without the VM's native library they throw `compress_exception` naming it
  (`native_compress.is_there()` asks). DEFLATE keeps a Sharp fallback.

## The libraries

zstd, libbz2 and LZ4 are the reference implementations of their formats, all under BSD-style licences, vendored in
`runtime/third_party/` with their licence and a `VERSION.txt` (source, version, what was kept or changed). The licence texts
are in `doc/THIRD_PARTY_LICENSES.txt`.

## Tests

`tests/suite/library/compress2/`, with fixtures written by Python's zlib, gzip, bz2 and tarfile. Files written by the
compressors and `tar_writer` were also checked by hand with Python and the GNU tools. zstd and LZ4 were checked against the
specifications' vectors and round trips, not against files of the `zstd` / `lz4` programs.

## Not done / limits

* Zstandard: no dictionary training, no multithreaded compression, no long-distance matching, no legacy formats; a compressor
  cannot change its level or checksum after the first write.
* LZ4: the compressor writes independent blocks only (no linked blocks, no content size in the header, no dictionary).
* tar: no sparse files, no multi-volume archives, no extended attributes (kept as `entry.pax` records, not applied), no symbolic or
  hard links on extraction, ownership is not applied; `tar.pack` follows what the file system shows and keeps no ids.
* xz / lzma, Brotli, zip64 and encrypted zip entries are not here.
