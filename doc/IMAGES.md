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
| PNG | every colour type and bit depth, palettes with `tRNS`, colour keys, interlaced; 16-bit is reduced to 8 | gray, gray + alpha, RGB, RGBA and palettes, picked from the pixels or asked for; the filter and the compression level |
| JPEG | baseline and progressive, gray and colour | quality 1 to 100, chroma 4:4:4 or 4:2:0, gray, transparency laid over a background colour |
| GIF | the first frame (`image`) or all frames with delays and loop count (`animated_image`), disposal and transparency applied | a palette of up to 256 colours per frame, optional dithering, animation with delays and loop count |
| BMP | the common bit depths, bottom-up and top-down | 32 bits with alpha |

Everything arrives as **RGBA**, 8 bits a channel, alpha not premultiplied, in one `_int8[]` (`image.pixels`, width * height * 4
bytes, row after row from the top). Colours are numbers `0xRRGGBBAA` (`image.rgba(r, g, b, a)`, `image.red_of(c)` ...).
`encode_options` holds the choices for writing (`quality`, `chroma_subsampled`, `png_level`, `png_palette` ...).

**Not there:** WebP, TIFF, HEIC, AVIF, SVG; ICC colour profiles (ignored: the pixels are used as stored); 16-bit and floating
point pixels; EXIF other than the orientation; GIF difference frames when writing (every frame is a whole canvas); interlaced PNG
and progressive JPEG when writing.

## Operations

Return a new picture (and can run on many threads at once): `crop`, `resize(w, h, filter)` and `scale`, `fit` (thumbnail),
`flip_horizontal / flip_vertical / rotate_90 / rotate_180 / rotate_270 / transpose`, `rotate(degrees, expand, background, smooth)`,
`gray / gray_709`, `brightness`, `contrast`, `gamma`, `invert`, `threshold`, `map_colors(table)`, `blur(sigma)`, `flatten(rgb)`,
`copy`. Read-only: `histogram(channel)`, `pixel(x, y)`, `same_as`.

Change this picture (not safe from two threads on one picture): `put`, `fill`, `fill_rect`, `line`, `rect`, `circle`, `fill_circle`,
and `draw(other, x, y [, mode, opacity])`, the compositor, with the Porter-Duff rules (`blend_mode`). Lines and shapes replace pixels
(no blending, no anti-aliasing, one pixel thick): they are for diagrams and tests, not a vector renderer.

**Resizing.** `resize_filter`: `nearest`, `bilinear`, `bicubic` (Catmull-Rom), `lanczos`, `box`. Making a picture *smaller*
widens the filter by the factor of the reduction, so every source pixel counts (no jagged edges or moire: a one-pixel checkerboard
shrinks to gray, not to black or white); `nearest` is the one filter that does not. Colours are weighted by alpha, so a transparent
pixel leaves no fringe. Reducing by a whole factor with `box` is the exact average of the pixels.

**EXIF orientation.** `image.decode` returns the pixels as stored. `image.decode_upright` (and `load_upright`) turns the picture the
way the JPEG's orientation tag says; `image_info.orientation` tells it without decoding. A tag that is missing or damaged counts as 1.

## Safety

A picture file is untrusted input, and a small file can ask for a great deal:

* **A header that lies about the size** is refused from the header, before anything is allocated: the size is read by `image_info`
  and compared with `image_limits.max_pixels` (by default 50 million pixels). It throws `image_limit_exception`.
* **A stream that expands to far more than its header says** (a small zlib stream of zeros can make a gigabyte) is stopped well
  before that.
* **GIF**: the number of frames (`image_limits.max_frames`) and the pixels of all frames together (`max_animation_pixels`) are
  counted from the block structure before a frame is decoded.
* **Damaged and cut files** end in `image_exception` with the decoder's reason in the message, never a crash. JPEG and BMP are
  decoded leniently (a truncated JPEG may come back with the missing part gray): the contract is "a picture of the size the header
  promised, or `image_exception`".
* A picture you make yourself (`new image(w, h)`) is held only to what an array holds (`image_limit_exception` beyond).
* Decoding a large picture takes several times its RGBA size in memory for a moment. Lower `image_limits.max_pixels` on a server
  that decodes uploads (4000 x 4000 = 16 million is plenty for most uses).

The limits are global; set them once at the start of the program.

## How it is built

* **Sharp code** (`stdlib/std/image/`): the `image` class, the header readers (`image_info`), `animated_image`, `encode_options`,
  `image_limits`, the BMP writer, the drawing of shapes, the histogram and pixel access.
* **Native** (in the VM's native library): decoding, the JPEG, PNG and GIF encoders, resizing, blur, compositing, rotation and
  colour maps. A failure there is an `image_exception`, never a crash. Without the native library those functions throw
  `image_exception`; `image_info`, pixel access, BMP writing, the histogram and the drawing of lines and shapes still work.
* **The decoder** is stb_image, with stb_image_write's JPEG encoder (Sean Barrett; public domain or MIT, used under MIT), vendored
  in `runtime/third_party/stb/` with its licence and a `VERSION.txt` that lists the source and the few changes made to it (a top-down
  BMP fix, a ceiling on the PNG zlib stream, and the choice of chroma subsampling). Only PNG, JPEG, GIF and BMP are compiled in.

### Why stb

stb is small (two headers), permissively licensed, covers the four formats in one library and was already inside Sharp's GUI
library. The alternatives were either one format only (lodepng, libspng), much larger with their own build systems (libjpeg-turbo,
libwebp), or had licences that did not fit. stb is single-purpose C with a record of fuzzing findings, so the risky decisions are
made *before* it runs (the header size check, the frame count). What it gives up is speed and options in the encoders.

**A known quirk:** in a *progressive* JPEG, stb_image can leave out the last block or two of a scan that ends right at the next
marker (the bottom right corner of the picture may come out gray). Baseline JPEGs, which are most of them, are not affected.

Only the codecs and the floating point operations are native: for simple loops (the histogram, shapes, pixel access) Sharp code is
as fast as C++ on this VM.

## The tests

`tests/suite/library/image/`, with fixtures written by a Python script from the standard library only. Not tested: the VM without
its native library; the ARM builds *run* (they compile cleanly); files from cameras and other encoders beyond the hand-made fixtures;
very large pictures.

## Ideas for later

WebP decoding if a small permissive decoder appears; 16-bit pixels; a `std.guikit` bridge (the GUI's `image` takes a path, not
pixels); progressive JPEG writing; difference frames and a global palette for smaller GIFs; reading from and writing to streams.
