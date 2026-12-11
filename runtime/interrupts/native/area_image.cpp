//
// Native library area `image` (decoding and encoding of pictures): the numbers 300 to 349 of `which` (runtime/interrupts/native_areas.h).
//
// THE PICTURE IS ALWAYS "RGBA8": width * height * 4 bytes in an _int8[], row after row from the top, red green blue alpha (alpha NOT
// premultiplied). Decoders turn every format into it; encoders take it.
//
// Libraries: stb_image decodes PNG, JPEG, GIF and BMP and stb_image_write encodes JPEG (runtime/third_party/stb, public domain / MIT,
// with the checks below in front of them). PNG, GIF and BMP are encoded here (PNG through the DEFLATE of runtime/native_library), and
// resizing, blurring, compositing, rotating and the colour maps are written here: they are plain loops over pixels.
//
// Arguments: every function takes its pictures and its numbers as objects the way std.image's door does - the NUMBERS in an _int64[]
// `params` (pushed first), then the byte arrays (the picture last pushed = first popped). Results: a new _int8[] (pushed) and in ebx
// a number; for a picture that is (width << 32) | height; failures are negative (see each), and the object pushed then holds the
// reason as text.
//
//      300  is the area there?                      ebx: 1
//      301  decode a picture                        pop: the file's bytes, params [max pixels]; push: the pixels;
//                                                   ebx: (width << 32) | height; -1 no known format, -2 damaged or not supported
//                                                   (push: the reason), -3 more pixels than allowed, -4 no memory
//      302  decode all frames of a GIF              pop: the file, params [max pixels, max total pixels]; push: the frames (each a
//                                                   whole canvas, one after the other); ebx: as 301
//      303  look through a GIF                      pop: the file, params [max frames]; push: an _int64[] [width, height, frames,
//                                                   loop count (-1: none given), delays in 1/100 s...]; ebx: 1; -1 not a GIF,
//                                                   -2 damaged, -5 more frames than allowed
//      310  resize                                  pop: pixels, params [w, h, new w, new h, filter 0 nearest 1 bilinear 2 bicubic
//                                                   3 lanczos 4 box]; push: the pixels; ebx 1
//      311  gaussian blur                           pop: pixels, params [w, h, sigma * 1000]; push: the pixels
//      312  composite (in place)                    pop: dst pixels, src pixels, params [dst w, dst h, src w, src h, x, y, mode,
//                                                   opacity * 1000]; the dst is changed; ebx 1
//      313  encode PNG                              pop: pixels, params [w, h, type (-1 auto, 0 gray, 2 rgb, 3 palette, 4 gray
//                                                   + alpha, 6 rgba), filter (-1 adaptive, 0-4), level (1-9)]; push: the file;
//                                                   ebx 1; -6 palette wanted and there are more than 256 colours
//      314  encode JPEG                             pop: pixels, params [w, h, quality, chroma (-1 stb's own, 0 4:4:4, 1 4:2:0),
//                                                   gray (0/1), background 0xRRGGBB]; push: the file
//      315  encode GIF                              pop: the frames (one after the other), params [w, h, frames, loop (-1 none,
//                                                   0 forever), colors (2-256), dither (0/1), delays in 1/100 s...]; push: the file
//      316  colour map                              pop: pixels, params [kind (0 tables, 1 gray by Rec. 601, 2 by Rec. 709),
//                                                   then 4 tables of 256 for kind 0]; push: the pixels
//      317  flip / turn                             pop: pixels, params [w, h, kind (0 mirror left-right, 1 mirror top-bottom, 2 turn
//                                                   90 clockwise, 3 turn 180, 4 turn 90 counter-clockwise, 5 transpose,
//                                                   6 transverse)]; push: the pixels; ebx: (new w << 32) | new h
//      318  turn by any angle                       pop: pixels, params [w, h, degrees * 1000000 (clockwise), filter (0 nearest,
//                                                   1 bilinear), background 0xRRGGBBAA, expand (0/1)]; push: the pixels; ebx:
//                                                   (new w << 32) | new h
//      319  crop                                    pop: pixels, params [w, h, x, y, new w, new h]; push: the pixels
//
#include "../native_areas.h"
#include "../../third_party/stb/sharp_stb.h"
#include "../../native_library/sharp_native.h"
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <unordered_map>

namespace {

/** the longest array the VM makes (about 2 GB) */
const size_t MAX_BYTES = 2147483000ull;

const uint8_t* bytes_arg(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the image library works on an array of bytes (an _int8[])");
    count = data->length();
    return data->elements<uint8_t>();
}

uint8_t* bytes_arg_mutable(sharp_object *data, size_t &count) {
    return const_cast<uint8_t*>(bytes_arg(data, count));
}

const int64_t* params_arg(sharp_object *data, size_t need) {
    if(data == nullptr || !data->is_number_array() || data->element_bytes() != 8 || data->length() < need)
        throw vm_exception(vm.ill_state_except, "the image library takes its numbers in an _int64[] of the right length");
    return data->elements<int64_t>();
}

/** a new _int8[] of `count` bytes, pushed; the bytes are for the caller to fill - nothing else may be asked of the VM until then */
uint8_t* make_bytes(size_t count) {
    auto task = thread_self->task;
    if(count == 0 || count > MAX_BYTES)
        throw vm_exception(vm.ill_state_except, "the result is larger than an array can be (2 GB)");
    sharp_object *made = create_object((Int) count, type_int8);
    copy_object(&push_stack_object, made);
    return made->elements<uint8_t>();
}

void push_bytes_of(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    if(count > MAX_BYTES) throw vm_exception(vm.ill_state_except, "the result is larger than an array can be (2 GB)");
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

void push_text(const char *text) { push_bytes_of((const uint8_t*) text, strlen(text)); }

int64_t pack(int64_t w, int64_t h) { return (w << 32) | h; }

/** checks that `count` bytes are a picture of w * h pixels */
void check_picture(size_t count, int64_t w, int64_t h) {
    if(w <= 0 || h <= 0 || w > 2147483647 || h > 2147483647 || (uint64_t) w * (uint64_t) h * 4 != count)
        throw vm_exception(vm.ill_state_except, "the pixels are not width * height * 4 bytes");
}

float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
uint8_t to_byte(float v) { return (uint8_t) (v <= 0 ? 0 : v >= 255 ? 255 : v + 0.5f); }

// ---------------------------------------------------------------- decoding

enum { ERR_FORMAT = -1, ERR_DAMAGED = -2, ERR_LARGE = -3, ERR_MEMORY = -4, ERR_FRAMES = -5, ERR_COLORS = -6 };

bool known_format(const uint8_t *d, size_t n) {
    if(n >= 8 && d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G') return true;
    if(n >= 3 && d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return true;
    if(n >= 6 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F' && d[3] == '8') return true;
    if(n >= 2 && d[0] == 'B' && d[1] == 'M') return true;
    return false;
}

void fail(int64_t code, const char *why) {
    push_text(why);
    registers[EBX].i = code;
}

void do_decode(bool gif_frames) {
    auto task = thread_self->task;
    size_t n;
    const uint8_t *data = bytes_arg(pop_stack_object.o, n);
    const int64_t *p = params_arg(pop_stack_object.o, gif_frames ? 2 : 1);
    const int64_t max_pixels = p[0];
    const int64_t max_total = gif_frames ? p[1] : p[0];
    if(!known_format(data, n)) { fail(ERR_FORMAT, "not a PNG, JPEG, GIF or BMP picture"); return; }
    if(n > 2147483000ull) { fail(ERR_LARGE, "the file is larger than 2 GB"); return; }
    int w = 0, h = 0, c = 0;
    if(!sharp_stb_info(data, (int) n, &w, &h, &c)) { fail(ERR_DAMAGED, sharp_stb_reason()); return; }
    if(w <= 0 || h <= 0) { fail(ERR_DAMAGED, "the picture has no size"); return; }
    // (the check that matters: the size is known from the header, nothing has been made yet)
    if((uint64_t) w * (uint64_t) h > (uint64_t) max_pixels) { fail(ERR_LARGE, "the picture has more pixels than the limit"); return; }
    unsigned char *pixels;
    size_t total;
    int frames = 1;
    if(gif_frames) {
        int *delays = nullptr;
        pixels = sharp_stb_decode_gif(data, (int) n, &delays, &w, &h, &frames);
        free(delays);
        total = pixels ? (size_t) w * h * 4 * (size_t) frames : 0;
        if(pixels && (uint64_t) w * h * (uint64_t) frames > (uint64_t) max_total) {
            sharp_stb_free(pixels);
            fail(ERR_LARGE, "the frames have more pixels than the limit");
            return;
        }
    } else {
        pixels = sharp_stb_decode(data, (int) n, &w, &h);
        total = pixels ? (size_t) w * h * 4 : 0;
    }
    if(pixels == nullptr) {
        const char *why = sharp_stb_reason();
        fail(strcmp(why, "outofmem") == 0 ? ERR_MEMORY : ERR_DAMAGED, why);
        return;
    }
    try {
        push_bytes_of(pixels, total);
    } catch(...) {
        sharp_stb_free(pixels);
        throw;
    }
    sharp_stb_free(pixels);
    registers[EBX].i = pack(w, h);
}

/** the blocks of a GIF without decoding any pixels: size, frames, delays, loop count */
void do_gif_scan() {
    auto task = thread_self->task;
    size_t n;
    const uint8_t *d = bytes_arg(pop_stack_object.o, n);
    const int64_t *p = params_arg(pop_stack_object.o, 1);
    const int64_t max_frames = p[0];
    if(n < 6 || memcmp(d, "GIF8", 4) != 0) { fail(ERR_FORMAT, "not a GIF"); return; }
    if(n < 13) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
    const int w = d[6] | d[7] << 8, h = d[8] | d[9] << 8;
    size_t at = 13;
    if(d[10] & 0x80) at += 3 * ((size_t) 2 << (d[10] & 7));
    std::vector<int64_t> info = { w, h, 0, -1 };
    int64_t pending_delay = 0, frames = 0;
    auto skip_blocks = [&]() -> bool {
        while(true) {
            if(at >= n) return false;
            const size_t len = d[at++];
            if(len == 0) return true;
            if(at + len > n) return false;
            at += len;
        }
    };
    bool ended = false;
    while(!ended) {
        if(at >= n) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
        const uint8_t b = d[at++];
        if(b == 0x3B) { ended = true; }
        else if(b == 0x21) {
            if(at >= n) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
            const uint8_t label = d[at++];
            if(label == 0xF9 && at + 5 < n && d[at] == 4) {
                pending_delay = d[at + 2] | d[at + 3] << 8;
            } else if(label == 0xFF && at + 14 < n && d[at] == 11 && memcmp(d + at + 1, "NETSCAPE2.0", 11) == 0
                      && d[at + 12] == 3 && d[at + 13] == 1) {
                info[3] = d[at + 14] | d[at + 15] << 8;
            }
            if(!skip_blocks()) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
        } else if(b == 0x2C) {
            if(at + 9 > n) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
            const uint8_t flags = d[at + 8];
            at += 9;
            if(flags & 0x80) at += 3 * ((size_t) 2 << (flags & 7));
            if(at >= n) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
            at++;    // the smallest code size
            if(!skip_blocks()) { fail(ERR_DAMAGED, "the GIF is cut off"); return; }
            frames++;
            if(frames > max_frames) { fail(ERR_FRAMES, "the GIF has more frames than the limit"); return; }
            info.push_back(pending_delay);
            pending_delay = 0;
        } else {
            fail(ERR_DAMAGED, "the GIF has a block that is not known");
            return;
        }
    }
    if(frames == 0) { fail(ERR_DAMAGED, "the GIF has no frame"); return; }
    info[2] = frames;
    sharp_object *made = create_object((Int) info.size(), type_int64);
    memcpy(made->elements<int64_t>(), info.data(), info.size() * sizeof(int64_t));
    copy_object(&push_stack_object, made);
    registers[EBX].i = 1;
}

// ---------------------------------------------------------------- resizing and blurring

struct taps {
    std::vector<int> first, count;
    std::vector<float> weight;
    int most = 0;
};

float kernel(int filter, double x) {
    x = std::fabs(x);
    switch(filter) {
        case 1: return x < 1 ? (float) (1 - x) : 0;
        case 2:    // Catmull-Rom
            if(x < 1) return (float) (1.5 * x * x * x - 2.5 * x * x + 1);
            if(x < 2) return (float) (-0.5 * x * x * x + 2.5 * x * x - 4 * x + 2);
            return 0;
        case 3: {
            if(x < 1e-9) return 1;
            if(x >= 3) return 0;
            const double px = 3.14159265358979323846 * x;
            return (float) (std::sin(px) / px * std::sin(px / 3) / (px / 3));
        }
        default: return x < 0.5 ? 1.0f : 0.0f;    // box
    }
}

double support_of(int filter) { return filter == 1 ? 1 : filter == 2 ? 2 : filter == 3 ? 3 : 0.5; }

/** which source pixels and what weights make each of `out` pixels along one side; scaled down, the filter widens (the pre-filtering) */
void make_taps(taps &t, int in, int out, int filter) {
    const double scale = (double) in / (double) out;
    const double widen = scale > 1 ? scale : 1;
    const double support = support_of(filter) * widen;
    t.first.resize(out);
    t.count.resize(out);
    t.most = (int) std::ceil(support * 2) + 2;
    t.weight.assign((size_t) out * t.most, 0.0f);
    for(int o = 0; o < out; o++) {
        const double center = (o + 0.5) * scale;
        int lo = (int) std::ceil(center - support - 0.5), hi = (int) std::floor(center + support - 0.5);
        if(lo < 0) lo = 0;
        if(hi > in - 1) hi = in - 1;
        if(hi < lo) { lo = std::min(std::max((int) std::floor(center), 0), in - 1); hi = lo; }
        if(hi - lo + 1 > t.most) hi = lo + t.most - 1;
        float *w = &t.weight[(size_t) o * t.most];
        double sum = 0;
        for(int i = lo; i <= hi; i++) { w[i - lo] = kernel(filter, (i + 0.5 - center) / widen); sum += w[i - lo]; }
        if(std::fabs(sum) < 1e-9) {
            for(int i = lo; i <= hi; i++) w[i - lo] = 0;
            w[std::min(std::max((int) std::floor(center), lo), hi) - lo] = 1;
            sum = 1;
        }
        for(int i = lo; i <= hi; i++) w[i - lo] = (float) (w[i - lo] / sum);
        t.first[o] = lo;
        t.count[o] = hi - lo + 1;
    }
}

inline void premultiply(const uint8_t *px, float *out) {
    const float a = px[3];
    out[0] = px[0] * a / 255.0f;
    out[1] = px[1] * a / 255.0f;
    out[2] = px[2] * a / 255.0f;
    out[3] = a;
}

inline void unpremultiply(const float *in, uint8_t *px) {
    float a = in[3];
    if(a <= 0.0f) { px[0] = px[1] = px[2] = px[3] = 0; return; }
    if(a > 255.0f) a = 255.0f;
    const float k = 255.0f / a;
    px[0] = to_byte(std::min(in[0], a) * k);
    px[1] = to_byte(std::min(in[1], a) * k);
    px[2] = to_byte(std::min(in[2], a) * k);
    px[3] = to_byte(a);
}

void do_resize() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 5);
    const int64_t w = p[0], h = p[1], nw = p[2], nh = p[3];
    const int filter = (int) p[4];
    check_picture(count, w, h);
    if(nw <= 0 || nh <= 0 || nw > 2147483647 || nh > 2147483647 || (uint64_t) nw * (uint64_t) nh * 4 > MAX_BYTES)
        throw vm_exception(vm.ill_state_except, "the new size of the picture is not possible");
    if(filter < 0 || filter > 4) throw vm_exception(vm.ill_state_except, "the filter is not known");
    std::vector<float> middle;
    if(filter != 0) {
        if((uint64_t) h * (uint64_t) nw * 16 > 1500000000ull) throw vm_exception(vm.ill_state_except, "the picture is too large to resize in memory");
        try { middle.resize((size_t) h * (size_t) nw * 4); } catch(...) { throw vm_exception(vm.ill_state_except, "no memory to resize the picture"); }
    }
    uint8_t *out = make_bytes((size_t) nw * (size_t) nh * 4);
    if(filter == 0) {
        for(int64_t y = 0; y < nh; y++) {
            const int64_t sy = std::min<int64_t>((int64_t) ((y + 0.5) * h / nh), h - 1);
            for(int64_t x = 0; x < nw; x++) {
                const int64_t sx = std::min<int64_t>((int64_t) ((x + 0.5) * w / nw), w - 1);
                memcpy(out + (y * nw + x) * 4, src + (sy * w + sx) * 4, 4);
            }
        }
        registers[EBX].i = 1;
        return;
    }
    taps tx, ty;
    make_taps(tx, (int) w, (int) nw, filter);
    make_taps(ty, (int) h, (int) nh, filter);
    for(int64_t y = 0; y < h; y++) {
        const uint8_t *row = src + y * w * 4;
        float *dst = &middle[(size_t) y * (size_t) nw * 4];
        for(int64_t x = 0; x < nw; x++) {
            const float *wt = &tx.weight[(size_t) x * tx.most];
            float r = 0, g = 0, b = 0, a = 0, q[4];
            for(int i = 0; i < tx.count[x]; i++) {
                premultiply(row + (tx.first[x] + i) * 4, q);
                r += wt[i] * q[0]; g += wt[i] * q[1]; b += wt[i] * q[2]; a += wt[i] * q[3];
            }
            dst[x * 4] = r; dst[x * 4 + 1] = g; dst[x * 4 + 2] = b; dst[x * 4 + 3] = a;
        }
    }
    for(int64_t y = 0; y < nh; y++) {
        const float *wt = &ty.weight[(size_t) y * ty.most];
        for(int64_t x = 0; x < nw; x++) {
            float acc[4] = { 0, 0, 0, 0 };
            for(int i = 0; i < ty.count[y]; i++) {
                const float *q = &middle[((size_t) (ty.first[y] + i) * (size_t) nw + (size_t) x) * 4];
                acc[0] += wt[i] * q[0]; acc[1] += wt[i] * q[1]; acc[2] += wt[i] * q[2]; acc[3] += wt[i] * q[3];
            }
            unpremultiply(acc, out + ((size_t) y * (size_t) nw + (size_t) x) * 4);
        }
    }
    registers[EBX].i = 1;
}

void do_blur() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 3);
    const int64_t w = p[0], h = p[1];
    const double sigma = (double) p[2] / 1000.0;
    check_picture(count, w, h);
    if(sigma < 0 || sigma > 1000) throw vm_exception(vm.ill_state_except, "the blur radius is not possible");
    std::vector<float> middle;
    try { middle.resize((size_t) w * (size_t) h * 4); } catch(...) { throw vm_exception(vm.ill_state_except, "no memory to blur the picture"); }
    uint8_t *out = make_bytes(count);
    if(sigma < 0.05) { memcpy(out, src, count); registers[EBX].i = 1; return; }
    const int radius = (int) std::ceil(sigma * 3);
    std::vector<float> k(radius + 1);
    double sum = 0;
    for(int i = 0; i <= radius; i++) { k[i] = (float) std::exp(-(double) i * i / (2 * sigma * sigma)); sum += i == 0 ? k[i] : 2 * k[i]; }
    for(auto &v : k) v = (float) (v / sum);
    for(int64_t y = 0; y < h; y++) {
        const uint8_t *row = src + y * w * 4;
        float *dst = &middle[(size_t) y * (size_t) w * 4];
        for(int64_t x = 0; x < w; x++) {
            float acc[4] = { 0, 0, 0, 0 }, q[4];
            for(int i = -radius; i <= radius; i++) {
                int64_t at = x + i;
                at = at < 0 ? 0 : at >= w ? w - 1 : at;
                premultiply(row + at * 4, q);
                const float wt = k[i < 0 ? -i : i];
                acc[0] += wt * q[0]; acc[1] += wt * q[1]; acc[2] += wt * q[2]; acc[3] += wt * q[3];
            }
            memcpy(dst + x * 4, acc, sizeof acc);
        }
    }
    for(int64_t y = 0; y < h; y++) {
        for(int64_t x = 0; x < w; x++) {
            float acc[4] = { 0, 0, 0, 0 };
            for(int i = -radius; i <= radius; i++) {
                int64_t at = y + i;
                at = at < 0 ? 0 : at >= h ? h - 1 : at;
                const float *q = &middle[((size_t) at * (size_t) w + (size_t) x) * 4];
                const float wt = k[i < 0 ? -i : i];
                acc[0] += wt * q[0]; acc[1] += wt * q[1]; acc[2] += wt * q[2]; acc[3] += wt * q[3];
            }
            unpremultiply(acc, out + ((size_t) y * (size_t) w + (size_t) x) * 4);
        }
    }
    registers[EBX].i = 1;
}

// ---------------------------------------------------------------- compositing

void do_composite() {
    auto task = thread_self->task;
    size_t dcount, scount;
    uint8_t *dst = bytes_arg_mutable(pop_stack_object.o, dcount);
    const uint8_t *src = bytes_arg(pop_stack_object.o, scount);
    const int64_t *p = params_arg(pop_stack_object.o, 8);
    const int64_t dw = p[0], dh = p[1], sw = p[2], sh = p[3], x0 = p[4], y0 = p[5];
    const int mode = (int) p[6];
    const float opacity = clamp01((float) p[7] / 1000.0f);
    check_picture(dcount, dw, dh);
    check_picture(scount, sw, sh);
    if(mode < 0 || mode > 12) throw vm_exception(vm.ill_state_except, "the compositing mode is not known");
    const int64_t ya = std::max<int64_t>(0, -y0), yb = std::min<int64_t>(sh, dh - y0);
    const int64_t xa = std::max<int64_t>(0, -x0), xb = std::min<int64_t>(sw, dw - x0);
    for(int64_t sy = ya; sy < yb; sy++) {
        for(int64_t sx = xa; sx < xb; sx++) {
            const uint8_t *s = src + (sy * sw + sx) * 4;
            uint8_t *d = dst + ((sy + y0) * dw + (sx + x0)) * 4;
            if(mode == 3 && opacity >= 1.0f) {
                if(s[3] == 255) { memcpy(d, s, 4); continue; }
                if(s[3] == 0) continue;
            }
            const float as = s[3] / 255.0f * opacity, ad = d[3] / 255.0f;
            float fa, fb;
            switch(mode) {
                case 0: fa = 0; fb = 0; break;
                case 1: fa = 1; fb = 0; break;
                case 2: fa = 0; fb = 1; break;
                case 3: fa = 1; fb = 1 - as; break;
                case 4: fa = 1 - ad; fb = 1; break;
                case 5: fa = ad; fb = 0; break;
                case 6: fa = 0; fb = as; break;
                case 7: fa = 1 - ad; fb = 0; break;
                case 8: fa = 0; fb = 1 - as; break;
                case 9: fa = ad; fb = 1 - as; break;
                case 10: fa = 1 - ad; fb = as; break;
                case 11: fa = 1 - ad; fb = 1 - as; break;
                default: fa = 1; fb = 1; break;
            }
            const float oa = std::min(1.0f, as * fa + ad * fb);
            if(oa <= 0) { d[0] = d[1] = d[2] = d[3] = 0; continue; }
            for(int c = 0; c < 3; c++) {
                const float cs = s[c] / 255.0f * as, cd = d[c] / 255.0f * ad;
                const float oc = std::min(oa, cs * fa + cd * fb);
                d[c] = to_byte(oc / oa * 255.0f);
            }
            d[3] = to_byte(oa * 255.0f);
        }
    }
    registers[EBX].i = 1;
}

// ---------------------------------------------------------------- colour maps, flips, turns, crop


void do_color_map() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    sharp_object *params_object = pop_stack_object.o;
    const int64_t *p = params_arg(params_object, 1);
    const int kind = (int) p[0];
    if(count == 0 || count % 4 != 0) throw vm_exception(vm.ill_state_except, "the pixels are not a multiple of 4 bytes");
    if(kind < 0 || kind > 2) throw vm_exception(vm.ill_state_except, "the colour map is not known");
    if(kind == 0) params_arg(params_object, 1 + 1024);
    uint8_t *out = make_bytes(count);
    if(kind == 0) {
        uint8_t table[4][256];
        for(int c = 0; c < 4; c++)
            for(int i = 0; i < 256; i++) table[c][i] = (uint8_t) std::min<int64_t>(255, std::max<int64_t>(0, p[1 + c * 256 + i]));
        for(size_t i = 0; i < count; i += 4) {
            out[i] = table[0][src[i]];
            out[i + 1] = table[1][src[i + 1]];
            out[i + 2] = table[2][src[i + 2]];
            out[i + 3] = table[3][src[i + 3]];
        }
    } else {
        const int kr = kind == 1 ? 299 : 2126, kg = kind == 1 ? 587 : 7152, kb = kind == 1 ? 114 : 722, div = kind == 1 ? 1000 : 10000;
        for(size_t i = 0; i < count; i += 4) {
            const uint8_t y = (uint8_t) ((src[i] * kr + src[i + 1] * kg + src[i + 2] * kb + div / 2) / div);
            out[i] = out[i + 1] = out[i + 2] = y;
            out[i + 3] = src[i + 3];
        }
    }
    registers[EBX].i = 1;
}

void do_transform() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 3);
    const int64_t w = p[0], h = p[1];
    const int kind = (int) p[2];
    check_picture(count, w, h);
    if(kind < 0 || kind > 6) throw vm_exception(vm.ill_state_except, "the turn is not known");
    uint8_t *out = make_bytes(count);
    const bool swaps = kind == 2 || kind == 4 || kind == 5 || kind == 6;
    const int64_t nw = swaps ? h : w, nh = swaps ? w : h;
    for(int64_t y = 0; y < h; y++) {
        for(int64_t x = 0; x < w; x++) {
            int64_t dx, dy;
            switch(kind) {
                case 0: dx = w - 1 - x; dy = y; break;
                case 1: dx = x; dy = h - 1 - y; break;
                case 2: dx = h - 1 - y; dy = x; break;
                case 3: dx = w - 1 - x; dy = h - 1 - y; break;
                case 4: dx = y; dy = w - 1 - x; break;
                case 5: dx = y; dy = x; break;
                default: dx = h - 1 - y; dy = w - 1 - x; break;
            }
            memcpy(out + (dy * nw + dx) * 4, src + (y * w + x) * 4, 4);
        }
    }
    registers[EBX].i = pack(nw, nh);
}

void do_crop() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 6);
    const int64_t w = p[0], h = p[1], x = p[2], y = p[3], nw = p[4], nh = p[5];
    check_picture(count, w, h);
    if(x < 0 || y < 0 || nw <= 0 || nh <= 0 || x + nw > w || y + nh > h)
        throw vm_exception(vm.ill_state_except, "the part to cut out reaches outside the picture");
    uint8_t *out = make_bytes((size_t) nw * (size_t) nh * 4);
    for(int64_t row = 0; row < nh; row++) memcpy(out + row * nw * 4, src + ((y + row) * w + x) * 4, (size_t) nw * 4);
    registers[EBX].i = pack(nw, nh);
}

void do_rotate() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 6);
    const int64_t w = p[0], h = p[1];
    const double angle = (double) p[2] / 1000000.0 * 3.14159265358979323846 / 180.0;
    const int filter = (int) p[3];
    const uint32_t bg = (uint32_t) p[4];
    const bool expand = p[5] != 0;
    check_picture(count, w, h);
    const double c = std::cos(angle), s = std::sin(angle);
    int64_t nw = w, nh = h;
    if(expand) {
        nw = (int64_t) std::ceil(std::fabs(w * c) + std::fabs(h * s) - 1e-6);
        nh = (int64_t) std::ceil(std::fabs(w * s) + std::fabs(h * c) - 1e-6);
        if(nw < 1) nw = 1;
        if(nh < 1) nh = 1;
    }
    if((uint64_t) nw * (uint64_t) nh * 4 > MAX_BYTES) throw vm_exception(vm.ill_state_except, "the turned picture is too large");
    float bgp[4];
    {
        const uint8_t b[4] = { (uint8_t) (bg >> 24), (uint8_t) (bg >> 16), (uint8_t) (bg >> 8), (uint8_t) bg };
        premultiply(b, bgp);
    }
    uint8_t *out = make_bytes((size_t) nw * (size_t) nh * 4);
    auto texel = [&](int64_t x, int64_t y, float *q) {
        if(x < 0 || y < 0 || x >= w || y >= h) memcpy(q, bgp, sizeof bgp);
        else premultiply(src + (y * w + x) * 4, q);
    };
    for(int64_t y = 0; y < nh; y++) {
        for(int64_t x = 0; x < nw; x++) {
            const double dx = x + 0.5 - nw / 2.0, dy = y + 0.5 - nh / 2.0;
            const double sx = dx * c + dy * s + w / 2.0 - 0.5, sy = -dx * s + dy * c + h / 2.0 - 0.5;
            float acc[4] = { 0, 0, 0, 0 }, q[4];
            if(filter == 0) {
                texel((int64_t) std::floor(sx + 0.5), (int64_t) std::floor(sy + 0.5), acc);
            } else {
                const int64_t ix = (int64_t) std::floor(sx), iy = (int64_t) std::floor(sy);
                const float fx = (float) (sx - ix), fy = (float) (sy - iy);
                for(int j = 0; j < 2; j++)
                    for(int i = 0; i < 2; i++) {
                        const float wt = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
                        texel(ix + i, iy + j, q);
                        for(int k = 0; k < 4; k++) acc[k] += wt * q[k];
                    }
            }
            unpremultiply(acc, out + ((size_t) y * (size_t) nw + (size_t) x) * 4);
        }
    }
    registers[EBX].i = pack(nw, nh);
}

// ---------------------------------------------------------------- PNG

void be32(std::vector<uint8_t> &o, uint32_t v) {
    o.push_back((uint8_t) (v >> 24)); o.push_back((uint8_t) (v >> 16)); o.push_back((uint8_t) (v >> 8)); o.push_back((uint8_t) v);
}

void add_chunk(std::vector<uint8_t> &o, const char *type, const uint8_t *data, size_t n) {
    be32(o, (uint32_t) n);
    const size_t start = o.size();
    o.insert(o.end(), type, type + 4);
    if(n) o.insert(o.end(), data, data + n);
    be32(o, sn_crc32(0, o.data() + start, n + 4));
}

uint32_t adler32(const uint8_t *d, size_t n) {
    uint32_t a = 1, b = 0;
    while(n > 0) {
        const size_t part = std::min<size_t>(n, 5552);
        for(size_t i = 0; i < part; i++) { a += d[i]; b += a; }
        a %= 65521; b %= 65521;
        d += part; n -= part;
    }
    return (b << 16) | a;
}

inline int paeth(int a, int b, int c) {
    const int pa = std::abs(b - c), pb = std::abs(a - c), pc = std::abs(a + b - 2 * c);
    return (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
}

void apply_filter(int filter, const uint8_t *row, const uint8_t *prev, size_t stride, size_t bpp, uint8_t *out) {
    for(size_t i = 0; i < stride; i++) {
        const int left = i >= bpp ? row[i - bpp] : 0, up = prev[i], upleft = i >= bpp ? prev[i - bpp] : 0;
        int predicted = 0;
        switch(filter) {
            case 1: predicted = left; break;
            case 2: predicted = up; break;
            case 3: predicted = (left + up) / 2; break;
            case 4: predicted = paeth(left, up, upleft); break;
        }
        out[i] = (uint8_t) (row[i] - predicted);
    }
}

void do_png() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 5);
    const int64_t w = p[0], h = p[1];
    int type = (int) p[2];
    const int filter_mode = (int) p[3];
    int level = (int) p[4];
    check_picture(count, w, h);
    if(w > 0x7fffffff || h > 0x7fffffff) throw vm_exception(vm.ill_state_except, "the picture is too large for a PNG");
    if(type != -1 && type != 0 && type != 2 && type != 3 && type != 4 && type != 6) throw vm_exception(vm.ill_state_except, "the PNG colour type is not known");
    if(filter_mode < -1 || filter_mode > 4) throw vm_exception(vm.ill_state_except, "the PNG filter is not known");
    level = std::min(9, std::max(1, level));
    const size_t pixels = (size_t) w * (size_t) h;
    // what the picture holds: opaque? gray? how many colours (up to 257)?
    bool opaque = true, gray = true;
    std::unordered_map<uint32_t, int> colors;
    std::vector<uint32_t> palette;
    bool few = true;
    for(size_t i = 0; i < pixels; i++) {
        const uint8_t *s = src + i * 4;
        if(s[3] != 255) opaque = false;
        if(s[0] != s[1] || s[1] != s[2]) gray = false;
        if(few) {
            const uint32_t key = (uint32_t) s[0] << 24 | (uint32_t) s[1] << 16 | (uint32_t) s[2] << 8 | s[3];
            if(colors.find(key) == colors.end()) {
                if(palette.size() == 256) { few = false; colors.clear(); }
                else { colors[key] = (int) palette.size(); palette.push_back(key); }
            }
        }
    }
    if(type == -1) {
        if(gray && opaque) type = 0;
        else if(few) type = 3;
        else if(opaque) type = 2;
        else type = gray ? 4 : 6;
    }
    if(type == 3 && !few) { fail(ERR_COLORS, "the picture has more than 256 colours: no palette"); return; }
    int depth = 8;
    size_t bits_per_pixel = type == 0 ? 8 : type == 2 ? 24 : type == 4 ? 16 : type == 6 ? 32 : 8;
    if(type == 3) {
        depth = palette.size() <= 2 ? 1 : palette.size() <= 4 ? 2 : palette.size() <= 16 ? 4 : 8;
        bits_per_pixel = (size_t) depth;
    }
    const size_t stride = ((size_t) w * bits_per_pixel + 7) / 8, bpp = std::max<size_t>(1, bits_per_pixel / 8);
    if((stride + 1) * (size_t) h > MAX_BYTES) throw vm_exception(vm.ill_state_except, "the picture is too large to write as a PNG");
    std::vector<uint8_t> raw, line(stride), prev(stride, 0), candidate(stride), best(stride);
    try {
        raw.resize((stride + 1) * (size_t) h);
        for(int64_t y = 0; y < h; y++) {
            const uint8_t *s = src + (size_t) y * (size_t) w * 4;
            std::fill(line.begin(), line.end(), 0);
            for(int64_t x = 0; x < w; x++, s += 4) {
                switch(type) {
                    case 0: line[x] = gray ? s[0] : (uint8_t) ((s[0] * 299 + s[1] * 587 + s[2] * 114 + 500) / 1000); break;
                    case 2: line[x * 3] = s[0]; line[x * 3 + 1] = s[1]; line[x * 3 + 2] = s[2]; break;
                    case 4: line[x * 2] = gray ? s[0] : (uint8_t) ((s[0] * 299 + s[1] * 587 + s[2] * 114 + 500) / 1000); line[x * 2 + 1] = s[3]; break;
                    case 6: memcpy(&line[x * 4], s, 4); break;
                    default: {
                        const int index = colors[(uint32_t) s[0] << 24 | (uint32_t) s[1] << 16 | (uint32_t) s[2] << 8 | s[3]];
                        if(depth == 8) line[x] = (uint8_t) index;
                        else line[(size_t) x * depth / 8] |= (uint8_t) (index << (8 - depth - (int) ((size_t) x * depth % 8)));
                    }
                }
            }
            int chosen = filter_mode < 0 ? 0 : filter_mode;
            if(filter_mode < 0 && type != 3 && depth == 8) {
                uint64_t best_score = ~0ull;
                for(int f = 0; f < 5; f++) {
                    apply_filter(f, line.data(), prev.data(), stride, bpp, candidate.data());
                    uint64_t score = 0;
                    for(size_t i = 0; i < stride; i++) score += (uint64_t) std::abs((int) (int8_t) candidate[i]);
                    if(score < best_score) { best_score = score; chosen = f; best = candidate; }
                }
            } else {
                apply_filter(chosen, line.data(), prev.data(), stride, bpp, best.data());
            }
            uint8_t *dst = &raw[(size_t) y * (stride + 1)];
            dst[0] = (uint8_t) chosen;
            memcpy(dst + 1, best.data(), stride);
            prev = line;
        }
    } catch(const std::bad_alloc&) {
        fail(ERR_MEMORY, "no memory to write the PNG");
        return;
    }
    std::vector<uint8_t> compressed;
    try {
        compressed.resize(sn_deflate_bound(raw.size()));
    } catch(const std::bad_alloc&) {
        fail(ERR_MEMORY, "no memory to write the PNG");
        return;
    }
    const size_t written = sn_deflate(raw.data(), raw.size(), compressed.data(), compressed.size(), level);
    if(written == 0) { fail(ERR_DAMAGED, "the compressor failed"); return; }
    std::vector<uint8_t> file = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    uint8_t ihdr[13];
    ihdr[0] = (uint8_t) (w >> 24); ihdr[1] = (uint8_t) (w >> 16); ihdr[2] = (uint8_t) (w >> 8); ihdr[3] = (uint8_t) w;
    ihdr[4] = (uint8_t) (h >> 24); ihdr[5] = (uint8_t) (h >> 16); ihdr[6] = (uint8_t) (h >> 8); ihdr[7] = (uint8_t) h;
    ihdr[8] = (uint8_t) depth; ihdr[9] = (uint8_t) type; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    try {
        file.reserve(written + 256 + palette.size() * 4);
        add_chunk(file, "IHDR", ihdr, 13);
        if(type == 3) {
            std::vector<uint8_t> plte, trns;
            for(uint32_t key : palette) { plte.push_back((uint8_t) (key >> 24)); plte.push_back((uint8_t) (key >> 16)); plte.push_back((uint8_t) (key >> 8)); trns.push_back((uint8_t) key); }
            add_chunk(file, "PLTE", plte.data(), plte.size());
            while(!trns.empty() && trns.back() == 255) trns.pop_back();
            if(!trns.empty()) add_chunk(file, "tRNS", trns.data(), trns.size());
        }
        std::vector<uint8_t> idat;
        idat.reserve(written + 6);
        idat.push_back(0x78);
        idat.push_back(level <= 1 ? 0x01 : level <= 5 ? 0x5E : level == 6 ? 0x9C : 0xDA);
        idat.insert(idat.end(), compressed.begin(), compressed.begin() + written);
        be32(idat, adler32(raw.data(), raw.size()));
        add_chunk(file, "IDAT", idat.data(), idat.size());
        add_chunk(file, "IEND", nullptr, 0);
    } catch(const std::bad_alloc&) {
        fail(ERR_MEMORY, "no memory to write the PNG");
        return;
    }
    push_bytes_of(file.data(), file.size());
    registers[EBX].i = 1;
}

// ---------------------------------------------------------------- JPEG

void jpeg_sink(void *context, void *data, int size) {
    auto *out = (std::vector<uint8_t>*) context;
    const uint8_t *bytes = (const uint8_t*) data;
    out->insert(out->end(), bytes, bytes + size);
}

void do_jpeg() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    const int64_t *p = params_arg(pop_stack_object.o, 6);
    const int64_t w = p[0], h = p[1];
    int quality = (int) p[2];
    const int chroma = (int) p[3];
    const bool gray = p[4] != 0;
    const uint32_t bg = (uint32_t) p[5];
    check_picture(count, w, h);
    if(w > 65535 || h > 65535) throw vm_exception(vm.ill_state_except, "a JPEG is at most 65535 pixels on a side");
    if(quality < 1 || quality > 100) throw vm_exception(vm.ill_state_except, "the JPEG quality is 1 to 100");
    const int comps = gray ? 1 : 3;
    std::vector<uint8_t> flat, file;
    try {
        flat.resize((size_t) w * (size_t) h * comps);
        const int br = (bg >> 16) & 255, bgc = (bg >> 8) & 255, bb = bg & 255;
        for(size_t i = 0; i < (size_t) w * (size_t) h; i++) {
            const uint8_t *s = src + i * 4;
            const int a = s[3];
            const int r = (s[0] * a + br * (255 - a) + 127) / 255, g = (s[1] * a + bgc * (255 - a) + 127) / 255, b = (s[2] * a + bb * (255 - a) + 127) / 255;
            if(gray) flat[i] = (uint8_t) ((r * 299 + g * 587 + b * 114 + 500) / 1000);
            else { flat[i * 3] = (uint8_t) r; flat[i * 3 + 1] = (uint8_t) g; flat[i * 3 + 2] = (uint8_t) b; }
        }
        file.reserve(flat.size() / 4 + 1024);
        if(!sharp_stb_write_jpg(jpeg_sink, &file, (int) w, (int) h, comps, flat.data(), quality, chroma)) { fail(ERR_DAMAGED, "the JPEG could not be written"); return; }
    } catch(const std::bad_alloc&) {
        fail(ERR_MEMORY, "no memory to write the JPEG");
        return;
    }
    flat.clear(); flat.shrink_to_fit();
    push_bytes_of(file.data(), file.size());
    registers[EBX].i = 1;
}

// ---------------------------------------------------------------- GIF

struct bit_writer {
    std::vector<uint8_t> *out;
    std::vector<uint8_t> block;
    uint32_t buffer = 0;
    int have = 0;
    void flush_block() {
        if(block.empty()) return;
        out->push_back((uint8_t) block.size());
        out->insert(out->end(), block.begin(), block.end());
        block.clear();
    }
    void put(uint32_t code, int size) {
        buffer |= code << have;
        have += size;
        while(have >= 8) {
            block.push_back((uint8_t) buffer);
            buffer >>= 8;
            have -= 8;
            if(block.size() == 255) flush_block();
        }
    }
    void finish() {
        if(have > 0) { block.push_back((uint8_t) buffer); buffer = 0; have = 0; }
        flush_block();
        out->push_back(0);
    }
};

void lzw_encode(const uint8_t *index, size_t n, int min_code_size, std::vector<uint8_t> &out) {
    const int clear = 1 << min_code_size, eoi = clear + 1;
    bit_writer bits;
    bits.out = &out;
    const size_t table_size = 1 << 14;
    std::vector<int32_t> keys(table_size, -1);
    std::vector<uint16_t> codes(table_size, 0);
    int next = eoi + 1, size = min_code_size + 1;
    auto reset = [&]() { std::fill(keys.begin(), keys.end(), -1); next = eoi + 1; size = min_code_size + 1; };
    bits.put((uint32_t) clear, size);
    int current = index[0];
    for(size_t i = 1; i < n; i++) {
        const int c = index[i];
        const int32_t key = (current << 8) | c;
        size_t slot = ((uint32_t) key * 2654435761u) >> 18;
        while(keys[slot] != -1 && keys[slot] != key) slot = (slot + 1) & (table_size - 1);
        if(keys[slot] == key) { current = codes[slot]; continue; }
        bits.put((uint32_t) current, size);
        if(next == 4096) {
            bits.put((uint32_t) clear, size);
            reset();
        } else {
            if(next >= (1 << size)) size++;
            keys[slot] = key;
            codes[slot] = (uint16_t) next++;
        }
        current = c;
    }
    bits.put((uint32_t) current, size);
    bits.put((uint32_t) clear, size);
    bits.put((uint32_t) eoi, min_code_size + 1);
    bits.finish();
}

struct box { size_t begin, end; };

/** a palette of at most `limit` colours for the pixels (median cut over a histogram of 5 bits a channel) */
void make_palette(const uint8_t *px, size_t pixels, size_t limit, std::vector<uint32_t> &palette) {
    std::vector<uint32_t> histogram(32768, 0);
    for(size_t i = 0; i < pixels; i++) {
        const uint8_t *s = px + i * 4;
        if(s[3] < 128) continue;
        histogram[(s[0] >> 3) << 10 | (s[1] >> 3) << 5 | (s[2] >> 3)]++;
    }
    std::vector<uint16_t> entries;
    for(size_t k = 0; k < histogram.size(); k++) if(histogram[k]) entries.push_back((uint16_t) k);
    if(entries.empty()) return;
    std::vector<box> boxes = { { 0, entries.size() } };
    auto channel = [](uint16_t key, int c) { return c == 0 ? key >> 10 : c == 1 ? (key >> 5) & 31 : key & 31; };
    while(boxes.size() < limit) {
        // the box with the most pixels that can still be cut
        size_t pick = boxes.size();
        uint64_t most = 0;
        for(size_t b = 0; b < boxes.size(); b++) {
            if(boxes[b].end - boxes[b].begin < 2) continue;
            uint64_t total = 0;
            for(size_t i = boxes[b].begin; i < boxes[b].end; i++) total += histogram[entries[i]];
            if(total > most) { most = total; pick = b; }
        }
        if(pick == boxes.size()) break;
        box cut = boxes[pick];
        int best_channel = 0, best_range = -1;
        for(int c = 0; c < 3; c++) {
            int lo = 31, hi = 0;
            for(size_t i = cut.begin; i < cut.end; i++) { const int v = (int) channel(entries[i], c); lo = std::min(lo, v); hi = std::max(hi, v); }
            if(hi - lo > best_range) { best_range = hi - lo; best_channel = c; }
        }
        std::sort(entries.begin() + cut.begin, entries.begin() + cut.end, [&](uint16_t a, uint16_t b) { return channel(a, best_channel) < channel(b, best_channel); });
        uint64_t half = 0, seen = 0;
        for(size_t i = cut.begin; i < cut.end; i++) half += histogram[entries[i]];
        half /= 2;
        size_t at = cut.begin + 1;
        for(size_t i = cut.begin; i < cut.end - 1; i++) { seen += histogram[entries[i]]; at = i + 1; if(seen >= half) break; }
        boxes[pick] = { cut.begin, at };
        boxes.push_back({ at, cut.end });
    }
    for(const box &b : boxes) {
        uint64_t r = 0, g = 0, bl = 0, total = 0;
        for(size_t i = b.begin; i < b.end; i++) {
            const uint64_t n = histogram[entries[i]];
            const int cr = (int) channel(entries[i], 0), cg = (int) channel(entries[i], 1), cb = (int) channel(entries[i], 2);
            r += n * ((cr << 3) | (cr >> 2)); g += n * ((cg << 3) | (cg >> 2)); bl += n * ((cb << 3) | (cb >> 2)); total += n;
        }
        palette.push_back((uint32_t) ((r + total / 2) / total) << 16 | (uint32_t) ((g + total / 2) / total) << 8 | (uint32_t) ((bl + total / 2) / total));
    }
}

void do_gif() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *src = bytes_arg(pop_stack_object.o, count);
    sharp_object *params_object = pop_stack_object.o;
    const int64_t *p = params_arg(params_object, 6);
    const int64_t w = p[0], h = p[1], frames = p[2], loop = p[3];
    const int colors = (int) p[4];
    const bool dither = p[5] != 0;
    if(w <= 0 || h <= 0 || w > 65535 || h > 65535) throw vm_exception(vm.ill_state_except, "a GIF is at most 65535 pixels on a side");
    if(frames < 1 || frames > 100000 || (uint64_t) w * (uint64_t) h * 4 * (uint64_t) frames != count)
        throw vm_exception(vm.ill_state_except, "the frames are not width * height * 4 bytes each");
    if(colors < 2 || colors > 256) throw vm_exception(vm.ill_state_except, "a GIF has 2 to 256 colours");
    params_arg(params_object, 6 + (size_t) frames);
    const size_t pixels = (size_t) w * (size_t) h;
    std::vector<uint8_t> file = { 'G', 'I', 'F', '8', '9', 'a', (uint8_t) w, (uint8_t) (w >> 8), (uint8_t) h, (uint8_t) (h >> 8), 0, 0, 0 };
    try {
        if(frames > 1 && loop >= 0) {
            const uint8_t app[] = { 0x21, 0xFF, 11, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 3, 1, (uint8_t) loop, (uint8_t) (loop >> 8), 0 };
            file.insert(file.end(), app, app + sizeof app);
        }
        std::vector<uint8_t> index(pixels);
        std::vector<int16_t> error;
        for(int64_t f = 0; f < frames; f++) {
            const uint8_t *px = src + (size_t) f * pixels * 4;
            bool transparent = false;
            for(size_t i = 0; i < pixels; i++) if(px[i * 4 + 3] < 128) { transparent = true; break; }
            const size_t limit = (size_t) colors - (transparent ? 1 : 0);
            // an exact palette when the frame has few enough colours, else a median cut
            std::vector<uint32_t> palette;
            std::unordered_map<uint32_t, int> exact;
            bool is_exact = true;
            for(size_t i = 0; i < pixels && is_exact; i++) {
                const uint8_t *s = px + i * 4;
                if(s[3] < 128) continue;
                const uint32_t key = (uint32_t) s[0] << 16 | (uint32_t) s[1] << 8 | s[2];
                if(exact.find(key) == exact.end()) {
                    if(palette.size() == limit) is_exact = false;
                    else { exact[key] = (int) palette.size(); palette.push_back(key); }
                }
            }
            std::vector<int16_t> nearest;
            if(!is_exact) {
                palette.clear();
                make_palette(px, pixels, limit, palette);
                nearest.assign(32768, -1);
            }
            const int transparent_index = transparent ? (int) palette.size() : -1;
            if(palette.empty()) palette.push_back(0);
            const size_t table_entries = (size_t) std::max(2, transparent_index >= 0 ? (int) palette.size() + 1 : (int) palette.size());
            auto closest = [&](int r, int g, int b) -> int {
                const int key = (r >> 3) << 10 | (g >> 3) << 5 | (b >> 3);
                if(nearest[key] >= 0) return nearest[key];
                // (the middle of the bin of 5 bits is what is looked for)
                const int cr = (r & 0xF8) | 4, cg = (g & 0xF8) | 4, cb = (b & 0xF8) | 4;
                int best = 0; long best_d = -1;
                for(size_t k = 0; k < palette.size(); k++) {
                    const int dr = cr - (int) ((palette[k] >> 16) & 255), dg = cg - (int) ((palette[k] >> 8) & 255), db = cb - (int) (palette[k] & 255);
                    const long d = 3L * dr * dr + 4L * dg * dg + 2L * db * db;
                    if(best_d < 0 || d < best_d) { best_d = d; best = (int) k; }
                }
                nearest[key] = (int16_t) best;
                return best;
            };
            if(dither && !is_exact) error.assign((size_t) (w + 2) * 2 * 3, 0);
            for(int64_t y = 0; y < h; y++) {
                for(int64_t x = 0; x < w; x++) {
                    const uint8_t *s = px + ((size_t) y * (size_t) w + (size_t) x) * 4;
                    uint8_t &slot = index[(size_t) y * (size_t) w + (size_t) x];
                    if(s[3] < 128) { slot = (uint8_t) transparent_index; continue; }
                    if(is_exact) { slot = (uint8_t) exact[(uint32_t) s[0] << 16 | (uint32_t) s[1] << 8 | s[2]]; continue; }
                    int r = s[0], g = s[1], b = s[2];
                    if(dither) {
                        int16_t *here = &error[(size_t) ((y & 1) * (w + 2) + x + 1) * 3];
                        r = std::min(255, std::max(0, r + here[0] / 16)); g = std::min(255, std::max(0, g + here[1] / 16)); b = std::min(255, std::max(0, b + here[2] / 16));
                        const int k = closest(r, g, b);
                        slot = (uint8_t) k;
                        const int er = r - (int) ((palette[k] >> 16) & 255), eg = g - (int) ((palette[k] >> 8) & 255), eb = b - (int) (palette[k] & 255);
                        int16_t *right = here + 3;
                        int16_t *below = &error[(size_t) (((y + 1) & 1) * (w + 2) + x + 1) * 3];
                        for(int c = 0; c < 3; c++) {
                            const int e = c == 0 ? er : c == 1 ? eg : eb;
                            right[c] = (int16_t) (right[c] + e * 7);
                            below[c - 3] = (int16_t) (below[c - 3] + e * 3);
                            below[c] = (int16_t) (below[c] + e * 5);
                            below[c + 3] = (int16_t) (below[c + 3] + e * 1);
                        }
                    } else {
                        slot = (uint8_t) closest(r, g, b);
                    }
                }
                if(dither && !is_exact) {
                    // (this row's errors are used up: clear it for the row after the next)
                    std::fill(error.begin() + (size_t) (y & 1) * (w + 2) * 3, error.begin() + (size_t) ((y & 1) + 1) * (w + 2) * 3, (int16_t) 0);
                }
            }
            int table_bits = 1;
            while(((size_t) 1 << table_bits) < table_entries) table_bits++;
            const int min_code_size = std::max(2, table_bits);
            // graphic control: the delay, the transparent colour, "restore the background" (a frame is a whole canvas)
            const int delay = (int) p[6 + f];
            const uint8_t gce[] = { 0x21, 0xF9, 4, (uint8_t) ((frames > 1 ? 2 : 0) << 2 | (transparent ? 1 : 0)), (uint8_t) delay, (uint8_t) (delay >> 8), (uint8_t) std::max(0, transparent_index), 0 };
            file.insert(file.end(), gce, gce + sizeof gce);
            const uint8_t desc[] = { 0x2C, 0, 0, 0, 0, (uint8_t) w, (uint8_t) (w >> 8), (uint8_t) h, (uint8_t) (h >> 8), (uint8_t) (0x80 | (table_bits - 1)) };
            file.insert(file.end(), desc, desc + sizeof desc);
            for(size_t k = 0; k < ((size_t) 1 << table_bits); k++) {
                const uint32_t c = k < palette.size() ? palette[k] : 0;
                file.push_back((uint8_t) (c >> 16)); file.push_back((uint8_t) (c >> 8)); file.push_back((uint8_t) c);
            }
            file.push_back((uint8_t) min_code_size);
            lzw_encode(index.data(), pixels, min_code_size, file);
        }
        file.push_back(0x3B);
    } catch(const std::bad_alloc&) {
        fail(ERR_MEMORY, "no memory to write the GIF");
        return;
    }
    push_bytes_of(file.data(), file.size());
    registers[EBX].i = 1;
}

}   // namespace

void op_native_area_image(Int which) {
    switch(which) {
        case 300: registers[EBX].i = 1; return;
        case 301: do_decode(false); return;
        case 302: do_decode(true); return;
        case 303: do_gif_scan(); return;
        case 310: do_resize(); return;
        case 311: do_blur(); return;
        case 312: do_composite(); return;
        case 313: do_png(); return;
        case 314: do_jpeg(); return;
        case 315: do_gif(); return;
        case 316: do_color_map(); return;
        case 317: do_transform(); return;
        case 318: do_rotate(); return;
        case 319: do_crop(); return;
        default: registers[EBX].i = -1; return;
    }
}
