# Pictures: std.image

Read, change and write pictures: PNG, JPEG, GIF (also animated) and BMP. The nearest relatives are Go's `image`,
`image/png`, `image/jpeg`, `image/gif` and `image/draw`, Java's `BufferedImage` with `ImageIO`, and Python's Pillow.

```
import ( std.image )

pic := image.load("photo.jpg");                       // the format is found by the bytes, not by the name
small := pic.fit(800, 600);                           // shrunk to fit, proportions kept, never enlarged
small.save("thumb.png");                              // the format by the ending of the name

jpeg := small.to_jpeg(new encode_options().quality(80));          // or as bytes, for a response of a server
info := image_info.of(upload_bytes);                              // size and format, WITHOUT decoding a pixel
if(info.pixels() > 4000000) { /* too large: refuse before decoding */ }
```

## What there is

| | read | write |
|---|---|---|
| PNG | every colour type and bit depth (1, 2, 4, 8, 16), palettes with `tRNS`, colour keys, interlaced (Adam7); 16-bit is reduced to 8 | gray, gray + alpha, RGB, RGBA and palettes of 1, 2, 4, 8 bits, picked from the pixels or asked for; the filter (none, sub, up, average, paeth, or the best per row) and the compression level 1 to 9 |
| JPEG | baseline and progressive, gray and colour | quality 1 to 100, chroma 4:4:4 or 4:2:0, gray, transparency laid over a background colour |
| GIF | the first frame (`image`) or all frames with delays and loop count (`animated_image`), disposal and transparency applied | a palette of 2 to 256 colours per frame (exact when the frame has few colours, else a median cut), optional dithering, animation with delays and loop count |
| BMP | 1, 4, 8, 16, 24, 32 bits, bottom-up and top-down | 32 bits with alpha |

Everything arrives as **RGBA**, 8 bits a channel, alpha not premultiplied, in one `_int8[]` (`image.pixels`, width * height * 4
bytes, row after row from the top). Colours are numbers `0xRRGGBBAA` (`image.rgba(r, g, b, a)`, `image.red_of(c)` ...).

**Not there:** WebP, TIFF, HEIC, AVIF, SVG; ICC colour profiles (ignored: the pixels are used as stored); 16-bit and floating
point pixels (a 16-bit PNG is reduced to 8 bits when read); EXIF other than the orientation; GIF difference frames when writing
(every frame is a whole canvas); interlaced PNG and progressive JPEG when writing.

## Operations

Return a new picture (and can run on many threads at once): `crop`, `resize(w, h, filter)` and `scale`, `fit` (thumbnail),
`flip_horizontal / flip_vertical / rotate_90 / rotate_180 / rotate_270 / transpose`, `rotate(degrees, expand, background, smooth)`,
`gray / gray_709`, `brightness`, `contrast`, `gamma`, `invert`, `threshold`, `map_colors(table)`, `blur(sigma)`, `flatten(rgb)`,
`copy`. Read-only: `histogram(channel)`, `pixel(x, y)`, `same_as`.

Change this picture (not safe from two threads on one picture): `put`, `fill`, `fill_rect`, `line`, `rect`, `circle`, `fill_circle`,
and `draw(other, x, y [, mode, opacity])`, the compositor, with the twelve Porter-Duff rules of Go's `image/draw` and the canvas
(`blend_mode`). Lines and shapes replace pixels (no blending, no anti-aliasing, one pixel thick): they are for diagrams and tests,
not a vector renderer.

**Resizing.** `resize_filter`: `nearest`, `bilinear`, `bicubic` (Catmull-Rom), `lanczos` (3 lobes), `box`. Making a picture *smaller*
widens the filter by the factor of the reduction, so every source pixel counts (the pre-filtering that prevents jagged edges and
moire: a one-pixel checkerboard shrinks to gray, not to black or white); `nearest` is the one filter that does not. Colours are weighted
by alpha (premultiplied), so a transparent pixel leaves no fringe. Reducing by a whole factor with `box` is the exact average of the
pixels; the tests check it against a plain loop, and bilinear enlarging against the tent formula.

**EXIF orientation.** `image.decode` returns the pixels as stored. `image.decode_upright` (and `load_upright`) turns the picture the
way the JPEG's orientation tag (1 to 8) says; `image_info.orientation` tells it without decoding. A tag that is missing, cut off,
nonsense or points outside its block counts as 1.

## Safety

A picture file is untrusted input, and a small file can ask for a great deal:

* **A header that lies about the size** (a PNG saying 65535 x 65535: 17 GB of RGBA) is refused from the header, before anything is
  allocated: the size is read in Sharp by `image_info` (microseconds) and again by stb's `info` call in the VM, and compared with
  `image_limits.max_pixels` (50 million, 200 MB of RGBA). It throws `image_limit_exception` (the tests refuse a thousand such headers in a row).
  Sizes are compared without overflow (a header of 4294967295 x 4294967295 is refused as invalid, 2147483647 x 2147483647 as a limit).
* **A stream that expands to far more than its header says** (a 1 MB zlib stream of zeros makes a gigabyte whatever the header claims)
  is stopped at twice the size the header promises: stb_image's zlib reader had no ceiling and got one (see below).
* **GIF**: the number of frames is counted from the block structure first (`image_limits.max_frames`, 1000) and the pixels of all
  frames together are limited (`max_animation_pixels`, 100 million) before a frame is decoded. A GIF is also limited to what its
  16-bit logical screen can say.
* **Damaged and cut files** end in `image_exception` with stb's reason in the message, never a crash: the tests cut every prefix of
  a PNG, GIF, BMP and JPEG, damage every byte of each in turn, and decode garbage that begins like each format. JPEG and BMP
  decoders in stb are lenient about cut files (a truncated JPEG may come back with the missing part gray): the contract is "a
  picture of the size the header promised, or `image_exception`".
* A picture you make yourself (`new image(w, h)`) is held only to what an array holds (2 GB: about 500 megapixels,
  `image_limit_exception`).
* Memory while decoding: stb holds the file, its working buffers and the RGBA result; a 50 megapixel interlaced 16-bit PNG can peak
  at 1 GB or more. Lower `image_limits.max_pixels` on a server that decodes uploads (4000 x 4000 = 16 million is plenty for most uses).

The limits are global; set them once at the start of the program.

## How it is built

* **Sharp code** (`stdlib/std/image/`): `image` (pixels, colours, drawing, the operations as calls), `image_info` (the header readers:
  PNG, JPEG with EXIF, GIF block walk, BMP), `animated_image`, `encode_options`, `image_limits`, the enums, `bmp_writer`, the
  exceptions. Nothing in it needs the native library except what is listed next.
* **Native** (`runtime/interrupts/native/area_image.cpp`, the `image` area, numbers 300 to 349; the door is
  `stdlib/platform/kernel/native/door_image.sharp`): decoding (stb_image), the JPEG encoder (stb_image_write), the PNG encoder (own
  code, on the VM's DEFLATE), the GIF encoder (own LZW and a median-cut quantizer), resize, blur, compositing, rotation by any
  angle, the right-angle turns, colour maps, crop. Every function takes a picture and an `_int64[]` of numbers; a failure is a
  negative answer plus a text (never a crash). Without the native library the functions that need it throw `image_exception`;
  `image_info`, pixel access, BMP writing, the histogram and the drawing of lines and shapes work without it.
* **The library**: `stb_image.h` v2.34 and `stb_image_write.h` v1.19 (Sean Barrett), public domain or MIT (we use MIT), vendored in
  `runtime/third_party/stb/` with its LICENCE, `VERSION.txt` (source, hash, our changes) and `sharp_stb.c` (the configuration:
  only PNG, JPEG, GIF and BMP are compiled in; no file access; no HDR).

### Why stb

Candidates, compared: **stb_image + stb_image_write** (public domain / MIT, two headers, the four formats we need, small - the two
object files are 200 KB, compiled with the VM; used all over, and already inside Sharp's GUI library); **lodepng** (zlib licence, PNG
only: would need a second library for JPEG and GIF); **libspng** (BSD-2, faster than stb for PNG, PNG only, wants zlib or miniz);
**libjpeg-turbo** (BSD / IJG, the reference, several hundred KB and a build system: much more than we need); **jpeg-compressor**
(jpgd / jpge, public domain / MIT, a decoder and an encoder, a real alternative for JPEG); **TooJpeg** (a JPEG encoder with the
chroma choice we wanted; its files carry no licence text, only a web page says "zlib licence": not used for that reason);
**NanoJPEG** (its licence restricts commercial use: refused); **libwebp** (BSD-3, but about 15 000 lines and a build of its own: WebP
is not in this first version, no *small* permissive decoder is known). (The licences of the candidates other than stb are
recalled from their READMEs, not read from their files: only stb's LICENSE was read and vendored.)

stb's weaknesses are known: it is single-purpose C with a record of fuzzing findings, so the risky decisions are made *before* it runs
(the header size check, the frame count) and the build has the three changes below. What it gives up against libjpeg / libspng is
speed in the encoders (its JPEG encoder uses the standard Huffman tables and has no progressive mode) and the number of options.

### Changes to stb (all in `runtime/third_party/stb/VERSION.txt`)

1. The JPEG writer's `subsample = quality <= 90 ? 1 : 0` became a macro `STBIW_JPG_SUBSAMPLE(quality)` that `sharp_stb.c` points at a
   thread-local number, so the caller chooses 4:4:4 or 4:2:0 (stb ties it to the quality).
2. A top-down BMP (negative height) was refused as "bad size": `stbi__bmp_load` compared the unsigned height with the limit before the
   code that handles the sign. Now `(int)s->img_y > STBI_MAX_DIMENSIONS`. (An upstream bug, still in the latest master we took.)
3. The zlib stream of a PNG grows without limit while it is expanded: `stbi__zbuf.zmax`, a check in `stbi__zexpand` and
   `stbi__zlib_decode_png` stop it at `2 * (the size the header promises) + 4096`.

**A known quirk we did NOT change:** in a *progressive* JPEG, stb_image stops decoding the blocks of a scan as soon as its bit reader
has *read* the marker that ends the scan, although the last bits of the scan are still in its buffer: the last block or two of a
scan that ends within a few bytes of the marker are left out (a DC scan that ends there loses the brightness of the last 8 x 8
blocks: the bottom right corner of the picture may be gray). Baseline JPEGs, which are most of them, are not affected. The fixture
of the tests carries two bytes of padding after each scan to stay clear of it. A fix is a few lines (decode while real bits are left)
but changes how truncated files come out; it is a decision for the owner, with the option of jpeg-compressor's `jpgd` as the decoder.

## Numbers

One core of an ordinary PC, on this VM (Windows x64 build): 1000 x 1000 pixels (1 MP) of noisy RGB, times in milliseconds.

| | ms |
|---|---|
| decode PNG (1.1 MB) / JPEG (650 KB) / GIF (630 KB) | 11 / 6 / 4 |
| encode PNG, adaptive filter, level 6 (1.1 MB) | 96 |
| encode PNG, filter none, level 1 (2.7 MB) | 52 |
| encode JPEG q90 / GIF 256 colours | 23 / 24 |
| resize 1000 -> 500, `box` / lanczos 1000 -> 333 / bicubic 1000 -> 2000 | 5 / 10 / 46 |
| blur sigma 3 | 56 |
| `rotate_90` + `gray` together | 2 |
| histogram, BMP writing, `fill` (Sharp code) | 3 / 3 / 5 |

A plain Sharp loop (a 2 x 2 box average written in Sharp) takes 4 ms for the same 1 -> 0.25 MP reduction against the native 5 ms: for
loops this simple the VM's compiler is as fast as C++, which is why only the codecs and the weighted, floating point operations
(resize with a real filter, blur, rotation by an angle, compositing with fractions) are native, and histogram, BMP, shapes and pixel
access are Sharp.

## The tests

`tests/suite/library/image/`, 189 tests: `image_decode` and the fixtures (`make_fixtures.py` writes them with the Python standard
library only: PNG of every colour type and depth, interlaced, with colour keys and `tRNS`; BMP of 1, 4, 8, 24 bits top-down and
bottom-up; GIF still, animated with sub-rectangle frames, noisy to fill the LZW table; a progressive JPEG with a hand-made Huffman
table), `image_roundtrip`, `image_encode` (the PNG chunks of every output checked with the standard library's CRC-32, Adler-32 and
inflater, and by Python's zlib during development; the GIF output decoded by an independent LZW decoder in Python during
development), `image_ops` (resize against reference computations, turns, colours, blur), `image_draw` (all 13 compositing modes
against the formulas), `image_exif` (all eight orientations, both byte orders, damaged blocks), `image_safety` (bombs, cut and
damaged files, limits, many threads).

**Not tested:** the VM without its native library (no way to switch it off in a test); the 32-bit ARM and ARM64 builds *run* (they
compile cleanly, warnings off in stb only); JPEGs and PNGs from other encoders beyond the hand-made fixtures (no sample files of
cameras, no Pillow in the environment); very large pictures (the biggest tested is 1000 x 700, memory limits by construction).

## Ideas for later

WebP decoding if a small permissive decoder appears; 16-bit pixels (`image16`); a `std.guikit` bridge (the GUI's `image` takes a path,
not pixels: a texture from pixels is a change in the GUI library); progressive JPEG writing; difference frames and a global palette
for smaller GIFs; resizing in chunks for pictures whose float intermediate is large (a 1500 MB limit is checked today); SIMD for
blur and resize; reading from and writing to streams.
