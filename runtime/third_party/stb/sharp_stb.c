/*
 * The configuration of stb_image and stb_image_write (the libraries are used as they are but for one line, see VERSION.txt).
 * Only PNG, JPEG, GIF and BMP are compiled in: the less of the decoders, the less there is to attack. No files, no floating-point
 * pictures: the VM hands over bytes.
 */
#include <stdlib.h>
#include <string.h>
#include "sharp_stb.h"

#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#if defined(_MSC_VER)
#define SHARP_TLS __declspec(thread)
#else
#define SHARP_TLS __thread
#endif

/* the chroma choice of the JPEG being written by this thread (-1: stb's own: 4:2:0 up to quality 90) */
static SHARP_TLS int jpg_chroma = -1;
#define STBIW_JPG_SUBSAMPLE(quality) (jpg_chroma < 0 ? ((quality) <= 90 ? 1 : 0) : jpg_chroma)

#define STBI_WRITE_NO_STDIO
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

int sharp_stb_info(const unsigned char *data, int length, int *width, int *height, int *components) {
    int ok = stbi_info_from_memory(data, length, width, height, components);
    /* (a BMP stored from the top says so with a negative height) */
    if(ok && *height < 0) *height = -*height;
    return ok;
}

unsigned char *sharp_stb_decode(const unsigned char *data, int length, int *width, int *height) {
    int components = 0;
    return stbi_load_from_memory(data, length, width, height, &components, 4);
}

unsigned char *sharp_stb_decode_gif(const unsigned char *data, int length, int **delays, int *width, int *height, int *frames) {
    int components = 0;
    return stbi_load_gif_from_memory(data, length, delays, width, height, frames, &components, 4);
}

void sharp_stb_free(void *memory) { stbi_image_free(memory); }

const char *sharp_stb_reason(void) {
    const char *why = stbi_failure_reason();
    return why ? why : "unknown";
}

struct sink_call { sharp_stb_sink sink; void *context; };

static void forward(void *context, void *data, int size) {
    struct sink_call *call = (struct sink_call*) context;
    call->sink(call->context, data, size);
}

int sharp_stb_write_jpg(sharp_stb_sink sink, void *context, int width, int height, int components, const void *pixels, int quality, int chroma) {
    struct sink_call call;
    int ok;
    call.sink = sink;
    call.context = context;
    jpg_chroma = chroma;
    ok = stbi_write_jpg_to_func(forward, &call, width, height, components, pixels, quality);
    jpg_chroma = -1;
    return ok;
}
