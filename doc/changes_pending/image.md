# Pending changes: pictures (area "image", std.image)

New files: `stdlib/std/image/*.sharp` (9 files), `stdlib/platform/kernel/native/door_image.sharp`,
`runtime/interrupts/native/area_image.cpp` (the stub of the area, filled), `runtime/third_party/stb/` (stb_image.h, stb_image_write.h,
sharp_stb.c, sharp_stb.h, LICENSE, VERSION.txt), `tests/suite/library/image/*.sharp` (+ `make_fixtures.py`), `doc/IMAGES.md`.
No shared file was edited.

## (a) Lines for doc/CHANGELIST.md

"Standard library":

```
        * std.image: PICTURES. `image` is width * height RGBA pixels (8 bits, one `_int8[]`) with `image.load / decode / save /
          to_png / to_jpeg / to_gif / to_bmp / encode`, `pixel / put / fill / fill_rect / line / rect / circle / fill_circle`,
          `crop / resize(filter) / scale / fit / rotate_90 / rotate_180 / rotate_270 / flip_horizontal / flip_vertical / transpose /
          rotate(degrees, expand, background, smooth)`, `gray / brightness / contrast / gamma / invert / threshold / map_colors /
          blur / flatten / histogram`, and `draw(other, x, y, mode, opacity)` with the Porter-Duff rules (`blend_mode`). Reads PNG
          (every colour type and bit depth, interlaced), JPEG (baseline and progressive), GIF and BMP, found by their bytes; writes PNG
          (gray / palette / RGB / RGBA picked from the pixels, filters, compression level), JPEG (quality, 4:4:4 or 4:2:0), GIF
          (median cut, dither) and BMP. `animated_image` reads and writes GIF animations (delays, loop count). `image_info.of(bytes)`
          gives format, size, frames and the EXIF orientation WITHOUT decoding; `image.decode_upright` applies the orientation.
          Resizing has `nearest / bilinear / bicubic / lanczos / box` and filters properly when shrinking (premultiplied alpha).
          SAFETY: the size is read from the header first and refused above `image_limits.max_pixels` (50 million) with
          `image_limit_exception` before anything is allocated; GIF frames and animation pixels are limited too; a PNG stream that
          expands past what its header says is stopped. `encode_options` chains the choices of the encoders. Manual: doc/IMAGES.md.
```

"Virtual machine":

```
        * Native library, area `image` (numbers 300 to 349; runtime/interrupts/native/area_image.cpp, door_image.sharp): decoding
          with stb_image (PNG, JPEG, GIF, BMP), the JPEG encoder of stb_image_write, own PNG and GIF encoders (PNG on the VM's
          DEFLATE, GIF with LZW and a median-cut quantizer), resize (five filters, widened for shrinking), gaussian blur, Porter-Duff
          compositing, rotation by any angle, right-angle turns, colour maps, crop. New: runtime/third_party/stb/ (stb_image 2.34,
          stb_image_write 1.19, public domain / MIT) with three small changes listed in its VERSION.txt (JPEG chroma choice, top-down
          BMP, a ceiling on the zlib expansion of a PNG).
```

## (b) Licence block for doc/THIRD_PARTY_LICENSES.txt

`stb_image` is already in the file (for the GUI library, v2.32, with the full text in "==== stb_image, stb_truetype (in the GUI
library) ===="). The VM now also contains stb_image 2.34 and stb_image_write 1.19: change the list entry to

```
  stb_image,
  stb_image_write,
  stb_truetype         GUI library; the VM (runtime/third_party/stb)           Public domain, or MIT
```

and the heading of the block to `==== stb_image, stb_image_write, stb_truetype (in the GUI library and the VM) ====`. The text is the
same (the repository's LICENSE, kept in `runtime/third_party/stb/LICENSE`): "The software libraries in this repository are in the public
domain. Most of them are also available under the MIT license -- choose whichever you prefer." followed by ALTERNATIVE A (MIT, Copyright
(c) 2017 Sean Barrett) and ALTERNATIVE B (Unlicense). We use it under the MIT licence.

## (c) Changes in shared files

None needed. Two notes for whoever owns the build:

* `build-scripts/steps/vm.py` decides whether a file under `runtime/third_party/` must be compiled again by the modification time of
  the `.c` / `.cpp` file alone, not of the headers it includes: after changing `stb_image.h` or `stb_image_write.h`, `touch
  runtime/third_party/stb/sharp_stb.c` (it cost an hour here: the VM kept the old object). A header-aware check for third-party
  files would be the fix.
* The test files of this area are in modules of their own (`suite.library.image_ops` and so on) because they define helper functions
  with the same names (`worst`, `gradient`); the groups are all under `suite.library.image`.
