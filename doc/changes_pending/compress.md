# Pending changes of the area `compress` (2026-12-10)

## (a) Lines for doc/CHANGELIST.md

Under "Standard library":

* `std.compress`: streaming compression and decompression for every format, one interface (`stream_compressor` / `stream_decompressor`: write / flush / finish, feed / finish / is_done / unused)
  * `deflate_compressor` / `deflate_decompressor` (raw, zlib, gzip: `deflate_format.RAW / ZLIB / GZIP`): flush modes, preset dictionaries (zlib), multi-member gzip, `gzip_header` (name, comment, time, system, extra field), checksums kept as the data passes, data cut anywhere
  * `zstd` (+ `zstd_compressor`, `zstd_decompressor`): Zstandard 1.5.7, levels -7 to 22, dictionaries, checksums, concatenated and skippable frames, streams
  * `bzip2` (+ streams): libbzip2 1.0.8, block sizes 1 - 9, several streams in one file, small-memory decoding
  * `lz4` (+ streams): the LZ4 frame format (written in Sharp over liblz4 1.10.0's blocks), `lz4.compress_block` / `decompress_block`, `xxhash32_running`
  * `tar_reader` / `tar_writer` / `tar_extractor` and `tar`: ustar, pax and GNU long names, base-256 numbers, streaming events, byte for byte what Python's tarfile writes in ustar; `tar.extract_file` reads `.tar`, `.tar.gz`, `.tar.bz2`, `.tar.zst`, `.tar.lz4` in pieces; `tar.pack`, `tar.pack_gzip`
  * `crc32_running`, `adler32_running`, `compressing_writer`, `decompressing_reader` (std.io byte streams)
* `std.compress`: guards against hostile data. The one-shot `decompress` functions stop at `compress_limits.output` (256 MiB) with `compress_limit_exception` and take a limit of their own (`gzip.decompress(data, limit)`, `deflate.decompress(data, limit)`, `zstd.decompress(data, limit)`, ...); stream objects take `limit(n)` and `ratio(n)`; zstd refuses windows over 64 MiB; tar has `tar_limits` and refuses `..`, absolute paths, drive letters, backslashes, and links / devices on extraction (`tar_unsafe_exception`)
* `inflater` (deflate.sharp) has a `limit` (default `compress_limits.output`) and reads the stream through the native `which` 241 when the VM has the compress area

Under "Virtual machine":

* Native library: the area `compress` (`which` 200 - 249, `runtime/interrupts/native/area_compress.cpp`): Zstandard, bzip2, LZ4 blocks, xxHash32, DEFLATE in parts (`sn_deflate_part` / `sn_inflate_part` added to `runtime/native_library/deflate.cpp` and `inflate.cpp`)
* Libraries of others in `runtime/third_party/`: zstd 1.5.7 (BSD-3-Clause), bzip2 1.0.8 (bzip2 licence), lz4 1.10.0 (BSD-2-Clause); stream state lives in arrays of the VM's own (zstd static contexts, bzip2 allocator hooks), so nothing is allocated outside the VM and nothing can leak

## (b) Block for doc/THIRD_PARTY_LICENSES.txt

```
Zstandard (zstd) 1.5.7
https://github.com/facebook/zstd  (release archive sha256 eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3)
Used under the BSD-3-Clause option of its dual licence (BSD / GPLv2). Source in runtime/third_party/zstd.

BSD License

For Zstandard software

Copyright (c) Meta Platforms, Inc. and affiliates. All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

 * Redistributions of source code must retain the above copyright notice, this
   list of conditions and the following disclaimer.

 * Redistributions in binary form must reproduce the above copyright notice,
   this list of conditions and the following disclaimer in the documentation
   and/or other materials provided with the distribution.

 * Neither the name Facebook, nor Meta, nor the names of its contributors may
   be used to endorse or promote products derived from this software without
   specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
(Changed from upstream: one line in lib/common/portability_macros.h, `#define ZSTD_DISABLE_ASM 1`.)

------------------------------------------------------------------------------

bzip2 and libbzip2 1.0.8
https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz  (sha256 ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269)
Source in runtime/third_party/bzip2 (unchanged).

This program, "bzip2", the associated library "libbzip2", and all
documentation, are copyright (C) 1996-2019 Julian R Seward.  All
rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions
are met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. The origin of this software must not be misrepresented; you must
   not claim that you wrote the original software.  If you use this
   software in a product, an acknowledgment in the product
   documentation would be appreciated but is not required.

3. Altered source versions must be plainly marked as such, and must
   not be misrepresented as being the original software.

4. The name of the author may not be used to endorse or promote
   products derived from this software without specific prior written
   permission.

THIS SOFTWARE IS PROVIDED BY THE AUTHOR ``AS IS'' AND ANY EXPRESS
OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

Julian Seward, jseward@acm.org
bzip2/libbzip2 version 1.0.8 of 13 July 2019

------------------------------------------------------------------------------

LZ4 Library 1.10.0
https://github.com/lz4/lz4/releases/download/v1.10.0/lz4-1.10.0.tar.gz  (sha256 537512904744b35e232912055ccf8ec66d768639ff3abe5788d90d792ec5f48b)
The library (lib/LICENSE, BSD-2-Clause) only; the programs of the project are GPLv2 and are not included.
Source in runtime/third_party/lz4 (unchanged).

Copyright (c) 2011-2020, Yann Collet
All rights reserved.

Redistribution and use in source and binary forms, with or without modification,
are permitted provided that the following conditions are met:

* Redistributions of source code must retain the above copyright notice, this
  list of conditions and the following disclaimer.

* Redistributions in binary form must reproduce the above copyright notice, this
  list of conditions and the following disclaimer in the documentation and/or
  other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## (c) Changes in shared files

None are needed:

* `runtime/interrupts/native_library.cpp` already routes `which` 200 - 249 to `op_native_area_compress`; `native_areas.h` already lists it.
* The door is the new file `stdlib/platform/kernel/native/door_compress.sharp` (`compress_door`), so `door.sharp` is untouched.
* `build-scripts/steps/vm.py` already compiles `runtime/third_party/*/*.c` and up to three levels down: `zstd/{common,compress,decompress}/*.c`, `bzip2/*.c`, `lz4/*.c` are picked up. Note that the build passes `-DHAVE_CONFIG_H -DPCRE2_*` to every third-party `.c`; none of the three libraries looks at them.
* Edits I made to files of the existing compression code (additive, listed so nobody is surprised): `runtime/native_library/deflate.cpp` (`run(level, last_block, start)`, `sn_deflate_part`), `runtime/native_library/inflate.cpp` (`sn_inflate_part`), `stdlib/std/compress/deflate.sharp` (`limit` of the inflater, `deflate.decompress(data, limit)`, the native path now calls `which` 241), `stdlib/std/compress/gzip.sharp` (`gzip.decompress(data, limit)`). `sharp_native.h` was not touched: the two new functions are declared in `area_compress.cpp`.
* `which` 21 of `native_library.cpp` (the old one-shot inflate) is no longer called by the library code (the inflater uses 241); it can be removed by whoever owns that file (no compatibility to keep).
* The files of this area are listed for the release checklist: `runtime/third_party/{zstd,bzip2,lz4}/`, `runtime/interrupts/native/area_compress.cpp`, `stdlib/platform/kernel/native/door_compress.sharp`, `stdlib/std/compress/*.sharp`, `tests/suite/library/compress2/*` (fixtures.sharp is generated by `make_fixtures.py`, 360 KB), `doc/COMPRESSION.md`.
