//
// stb_image / stb_image_write behind a small door of Sharp's own (sharp_stb.c holds the configuration). Compiles as C and C++.
// The VM's area `image` (runtime/interrupts/native/area_image.cpp) is the only user.
//
#ifndef SHARP_STB_H
#define SHARP_STB_H

#ifdef __cplusplus
extern "C" {
#endif

/** the size of a PNG / JPEG / GIF / BMP from its header, without decoding: 1 when the format is known, 0 when not (see sharp_stb_reason) */
int sharp_stb_info(const unsigned char *data, int length, int *width, int *height, int *components);

/** decode to RGBA, 8 bits a channel (16-bit pictures are reduced); NULL when it cannot be read. Free the result with sharp_stb_free. */
unsigned char *sharp_stb_decode(const unsigned char *data, int length, int *width, int *height);

/** decode every frame of a GIF, each a whole picture of the canvas (RGBA), one after the other; `delays` is malloc'ed (milliseconds) */
unsigned char *sharp_stb_decode_gif(const unsigned char *data, int length, int **delays, int *width, int *height, int *frames);

void sharp_stb_free(void *memory);

/** why the last call of this thread failed (stb's own short words) */
const char *sharp_stb_reason(void);

/** the sink for an encoded JPEG: called with pieces of it; returns nothing, the caller appends */
typedef void (*sharp_stb_sink)(void *context, void *data, int size);

/** encode a JPEG from `components` (1: gray, 3: RGB) interleaved bytes. `chroma` 0: 4:4:4, 1: 4:2:0, -1: stb's own choice by quality. 1 on success */
int sharp_stb_write_jpg(sharp_stb_sink sink, void *context, int width, int height, int components, const void *pixels, int quality, int chroma);

#ifdef __cplusplus
}
#endif

#endif
