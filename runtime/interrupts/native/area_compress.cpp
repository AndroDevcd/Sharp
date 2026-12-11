//
// Native library area `compress`: the numbers 200 to 249 of `which` (runtime/interrupts/native_areas.h).
//
// What is here are the parts that must be fast or that are other people's work worth using whole: Zstandard (runtime/third_party/zstd),
// bzip2 (third_party/bzip2), the LZ4 block format (third_party/lz4), and the pieces that let DEFLATE be used in a stream
// (deflate_part / inflate_part on top of native_library/deflate.cpp and inflate.cpp). The API, the framing (LZ4 frames, tar, gzip
// headers), the checksums of containers and every limit are Sharp code: std.compress.
//
// STREAMS WITHOUT HANDLES. A stream of zstd or bzip2 keeps a lot of state, and C code points into it. Here that state lives in an
// array of bytes that SHARP owns (`_int8[]`, the "workspace"): the C library is told to build its context inside it (zstd's
// static contexts, bzip2's allocator hooks), and every later call is given the same array. The collector never moves an object, so
// the pointers stay good; and when the Sharp object is let go, the memory goes with it - nothing is allocated outside the VM that
// a forgotten close() could leak. The workspace begins with a header of this file's own (`ws_header`).
//
//   200   is this area there? (1)
//   201   the version of zstd (10507 is 1.5.7)
//   202   zstd, compress in one go:        push dictionary, data; ECX level, EGX flags (1: checksum)   -> bytes
//   203   zstd, decompress in one go:      push dictionary, data; ECX most bytes to give, EGX most window log -> bytes
//   205   zstd, look at a frame's header:  push data; -> 0 more bytes needed, -1 no frame, window size, or (1 << 40) + size of a skippable frame
//   206   zstd, bytes a decompression workspace needs:  ECX window size, EGX size of the dictionary
//   207   zstd, begin decompressing:       push dictionary, workspace; EGX most window log
//   208   zstd, decompress some:           push workspace, data; ECX from, EGX most bytes to give -> bytes; EBX consumed + (1 << 32 when the frame is complete)
//   209   zstd, bytes a compression workspace needs:  ECX level, EGX size of the dictionary
//   210   zstd, begin compressing:         push dictionary, workspace; ECX level, EGX flags
//   211   zstd, compress some:             push workspace, data; ECX from, EGX 0 go on / 1 flush / 2 end the frame -> bytes
//   220   bzip2, bytes a workspace needs:  ECX 0 compress / 1 decompress / 2 decompress small, EGX block size 1 - 9
//   221   bzip2, begin compressing:        push workspace; ECX block size 1 - 9, EGX work factor (0: the default)
//   222   bzip2, compress some:            push workspace, data; ECX from, EGX 0 go on / 1 finish / 2 flush -> bytes
//   224   bzip2, begin decompressing:      push workspace; ECX 1 for the small and slow way
//   225   bzip2, decompress some:          push workspace, data; ECX from, EGX most bytes to give -> bytes; EBX consumed + (1 << 32 at the end of the stream)
//   230   LZ4, compress a block:           push data; ECX level (<= 1 the fast way, 2 - 12 high compression), EGX from + (length << 32) -> bytes (null: did not fit)
//   231   LZ4, decompress a block:         push dictionary, data; ECX from + (length << 32), EGX the room for the result -> bytes
//   233   xxHash32, begin:                 push state (an _int8[64]); ECX seed
//   234   xxHash32, more bytes:            push state, data; ECX from + (length << 32)
//   235   xxHash32, the hash so far:       push state -> EBX
//   240   DEFLATE, compress a part:        push data (history first); ECX level + 16 * (1: the last part), EGX the bytes of history -> bytes
//   241   DEFLATE, decompress what is whole: push history, data; ECX the bit to begin at, EGX most bytes to give -> bytes;
//                                          EBX the bit after the last whole block + (1 << 48 when the last block of the stream was read)
//
// An error is a negative EBX and, where an object is pushed, a text of what happened (zstd: its own).
//
#define ZSTD_STATIC_LINKING_ONLY
#include "../native_areas.h"
#include "../../native_library/sharp_native.h"
#include "../../third_party/zstd/zstd.h"
#include "../../third_party/bzip2/bzlib.h"
#include "../../third_party/lz4/lz4.h"
#include "../../third_party/lz4/lz4hc.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

// two functions of native_library/deflate.cpp and inflate.cpp that sharp_native.h does not list
size_t sn_deflate_part(const uint8_t *in, size_t total, size_t start, uint8_t *out, size_t room, int level, bool last_block);
long long sn_inflate_part(const uint8_t *in, size_t count, size_t start_bit, size_t dict_size, uint8_t *out, size_t room, size_t *end_bit, bool *final_block);

namespace {

// ---- arguments and results (as op_native_library does them)

const uint8_t* bytes_of(sharp_object *data, size_t &count) {
    count = 0;
    if(data == nullptr) return nullptr;
    if(!data->holds_numbers() || !data->holds_bytes())
        throw vm_exception(vm.ill_state_except, "the native library works on an array of bytes (an _int8[])");
    count = data->length();
    return data->elements<uint8_t>();
}

uint8_t* bytes_to_write(sharp_object *data, size_t &count) {
    return const_cast<uint8_t*>(bytes_of(data, count));
}

void push_bytes(const uint8_t *bytes, size_t count) {
    auto task = thread_self->task;
    if(count == 0) {
        copy_object(&push_stack_object, (sharp_object*) nullptr);
        return;
    }
    sharp_object *made = create_object((Int) count, type_int8);
    memcpy(made->elements<uint8_t>(), bytes, count);
    copy_object(&push_stack_object, made);
}

void push_text(const char *text) {
    push_bytes((const uint8_t*) text, strlen(text));
}

void push_nothing() {
    auto task = thread_self->task;
    copy_object(&push_stack_object, (sharp_object*) nullptr);
}

/** a limit on output as a size: a number too big for the machine's size_t (32 bits on ARM32 and x86) means "as much as fits", not a wrapped-around small one */
size_t limit_of(Int value) {
    if(value < 0) return (size_t) -1;
    if((unsigned long long) value > (unsigned long long) (size_t) -1) return (size_t) -1;
    return (size_t) value;
}

/** the two halves of a number: `from` in the low 32 bits, a length in the high 32 */
void halves(Int packed, size_t &low, size_t &high) {
    low = (size_t)(packed & 0xFFFFFFFFll);
    high = (size_t)((packed >> 32) & 0xFFFFFFFFll);
}

/** the part [from, from + length) of data of `count` bytes, or an error when it reaches outside */
void check_part(size_t from, size_t length, size_t count) {
    if(from > count || length > count - from)
        throw vm_exception(vm.ill_state_except, "a part of the data reaches past its end");
}

// ---- workspaces

const uint64_t WS_ZSTD_C = 0x5a53544443535452ull, WS_ZSTD_D = 0x5a53544444535452ull, WS_BZ_C = 0x425a32435354524full, WS_BZ_D = 0x425a32445354524full;

/** the first bytes of every workspace; the rest (from `body`) is the library's */
struct ws_header {
    uint64_t magic;
    uint64_t body;               // where the library's memory begins (from the start of the aligned workspace)
    uint64_t size;               // and how much the aligned workspace has
    uint64_t context;            // zstd: where the stream object is
    uint64_t dictionary;         // zstd: where the dictionary (a CDict / DDict) is, 0 for none
    uint64_t used;               // bzip2: the allocator's top
    uint64_t pad[2];
    bz_stream bz;                // bzip2: the stream
};

const size_t HEADER_SIZE = (sizeof(ws_header) + 63) & ~(size_t) 63;

ws_header* workspace_of(sharp_object *object, uint64_t magic, size_t &whole) {
    size_t count;
    uint8_t *raw = bytes_to_write(object, count);
    if(raw == nullptr) throw vm_exception(vm.ill_state_except, "no workspace given to a stream");
    uint8_t *aligned = (uint8_t*)(((uintptr_t) raw + 63) & ~(uintptr_t) 63);
    const size_t lost = (size_t)(aligned - raw);
    if(count < lost + HEADER_SIZE) throw vm_exception(vm.ill_state_except, "the workspace of a stream is too small");
    whole = count - lost;
    ws_header *h = (ws_header*) aligned;
    if(magic != 0 && h->magic != magic) throw vm_exception(vm.ill_state_except, "the workspace does not belong to this kind of stream");
    return h;
}

uint8_t* at_offset(ws_header *h, uint64_t offset) { return (uint8_t*) h + offset; }

const size_t SLACK = 256;       // the workspaces are asked for with room for the alignment

// ---- zstd

void zstd_error(size_t code) {
    registers[EBX].i = -(Int) ZSTD_getErrorCode(code);
    if(registers[EBX].i == 0) registers[EBX].i = -1;
    push_text(ZSTD_getErrorName(code));
}

/** zstd, compress in one go */
void zstd_compress_whole() {
    auto task = thread_self->task;
    size_t count, dict_count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    const int level = (int) registers[ECX].i;
    const Int flags = registers[EGX].i;
    ZSTD_CCtx *cctx = ZSTD_createCCtx();
    if(cctx == nullptr) throw vm_exception(vm.ill_state_except, "no memory to compress into");
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, (flags & 1) ? 1 : 0);
    ZSTD_CCtx_setPledgedSrcSize(cctx, count);
    size_t status = 0;
    if(dict_count > 0) status = ZSTD_CCtx_loadDictionary(cctx, dict, dict_count);
    size_t room = ZSTD_compressBound(count), written = 0;
    uint8_t *out = nullptr;
    if(!ZSTD_isError(status)) {
        out = (uint8_t*) malloc(room == 0 ? 1 : room);
        if(out == nullptr) { ZSTD_freeCCtx(cctx); throw vm_exception(vm.ill_state_except, "no memory to compress into"); }
        ZSTD_inBuffer in = { data, count, 0 };
        ZSTD_outBuffer ob = { out, room, 0 };
        status = ZSTD_compressStream2(cctx, &ob, &in, ZSTD_e_end);
        written = ob.pos;
    }
    ZSTD_freeCCtx(cctx);
    if(ZSTD_isError(status)) { free(out); zstd_error(status); return; }
    try { push_bytes(out, written); } catch(...) { free(out); throw; }
    free(out);
    registers[EBX].i = 1;
}

/** zstd, decompress in one go; every frame of the data, up to `most` bytes: a frame that would give more is an error (-1000) */
void zstd_decompress_whole() {
    auto task = thread_self->task;
    size_t count, dict_count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    const size_t most = limit_of(registers[ECX].i);
    const int window_log = (int) registers[EGX].i;
    ZSTD_DCtx *dctx = ZSTD_createDCtx();
    if(dctx == nullptr) throw vm_exception(vm.ill_state_except, "no memory to decompress into");
    ZSTD_DCtx_setParameter(dctx, ZSTD_d_windowLogMax, window_log);
    size_t status = 0;
    if(dict_count > 0) status = ZSTD_DCtx_loadDictionary(dctx, dict, dict_count);
    std::vector<uint8_t> out;
    int failure = 0;
    size_t made = 0;
    if(!ZSTD_isError(status)) {
        ZSTD_inBuffer in = { data, count, 0 };
        size_t last = 0;                // what the last call said: 0 is "the frame is complete" (or nothing begun)
        while(true) {
            if(last == 0) {
                if(in.pos >= in.size) break;
                // a frame says how much it gives: refuse at once what is over the limit
                const unsigned long long content = ZSTD_getFrameContentSize(data + in.pos, count - in.pos);
                if(content != ZSTD_CONTENTSIZE_UNKNOWN && content != ZSTD_CONTENTSIZE_ERROR && content > most - made) { failure = -1000; break; }
            }
            if(out.size() < made + 65536 && out.size() < most + 1) {
                size_t grown = out.size() * 2 + 65536;
                if(grown > most + 1) grown = most + 1;
                out.resize(grown);
            }
            ZSTD_outBuffer ob = { out.data(), out.size(), made };
            last = ZSTD_decompressStream(dctx, &ob, &in);
            if(ZSTD_isError(last)) { status = last; break; }
            made = ob.pos;
            if(made > most) { failure = -1000; break; }
            if(in.pos >= in.size && last != 0 && ob.pos < ob.size) { failure = 1; break; }      // the data ends inside a frame
        }
        if(failure == 0 && !ZSTD_isError(status)) out.resize(made);
    }
    ZSTD_freeDCtx(dctx);
    if(failure == -1000) { registers[EBX].i = -1000; push_text("the data decompresses to more than the limit"); return; }
    if(failure == 1) { registers[EBX].i = -1001; push_text("the zstd data ends in the middle of a frame"); return; }
    if(ZSTD_isError(status)) { zstd_error(status); return; }
    push_bytes(out.data(), out.size());
    registers[EBX].i = 1;
}

void zstd_frame_info() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    ZSTD_frameHeader header;
    const size_t status = ZSTD_getFrameHeader(&header, data, count);
    if(ZSTD_isError(status)) { registers[EBX].i = -1; return; }
    if(status > 0) { registers[EBX].i = 0; return; }
    if(header.frameType == ZSTD_skippableFrame) registers[EBX].i = ((Int) 1 << 40) + (Int) header.frameContentSize;
    else registers[EBX].i = header.windowSize == 0 ? 1 : (Int) header.windowSize;      // (0 is "more bytes needed")
}

void zstd_decompress_size() {
    const size_t window = (size_t) registers[ECX].i, dictionary = (size_t) registers[EGX].i;
    size_t need = HEADER_SIZE + SLACK + ZSTD_estimateDStreamSize(window) + (1 << 16);
    if(dictionary > 0) need += ZSTD_estimateDDictSize(dictionary, ZSTD_dlm_byCopy) + 64;
    registers[EBX].i = (Int) need;
}

void zstd_decompress_begin() {
    auto task = thread_self->task;
    size_t whole, dict_count;
    ws_header *h = workspace_of(pop_stack_object.o, 0, whole);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    memset(h, 0, HEADER_SIZE);
    h->body = HEADER_SIZE;
    h->size = whole;
    size_t at = HEADER_SIZE;
    const ZSTD_DDict *ddict = nullptr;
    if(dict_count > 0) {
        const size_t need = ZSTD_estimateDDictSize(dict_count, ZSTD_dlm_byCopy);
        if(at + need > whole) throw vm_exception(vm.ill_state_except, "the workspace is too small for the dictionary");
        ddict = ZSTD_initStaticDDict(at_offset(h, at), need, dict, dict_count, ZSTD_dlm_byCopy, ZSTD_dct_auto);
        if(ddict == nullptr) throw vm_exception(vm.ill_state_except, "the workspace is too small for the dictionary");
        h->dictionary = at;
        at += (need + 63) & ~(size_t) 63;
    }
    ZSTD_DCtx *dctx = ZSTD_initStaticDStream(at_offset(h, at), whole - at);
    if(dctx == nullptr) throw vm_exception(vm.ill_state_except, "the workspace is too small for the stream");
    h->context = at;
    ZSTD_DCtx_setParameter(dctx, ZSTD_d_windowLogMax, (int) registers[EGX].i);
    if(ddict != nullptr) ZSTD_DCtx_refDDict(dctx, ddict);
    h->magic = WS_ZSTD_D;
    registers[EBX].i = 1;
}

void zstd_decompress_some() {
    auto task = thread_self->task;
    size_t count, whole;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    ws_header *h = workspace_of(pop_stack_object.o, WS_ZSTD_D, whole);
    const size_t from = (size_t) registers[ECX].i, most = limit_of(registers[EGX].i);
    check_part(from, 0, count);
    ZSTD_DCtx *dctx = (ZSTD_DCtx*) at_offset(h, h->context);
    std::vector<uint8_t> out(most);
    ZSTD_inBuffer in = { data + from, count - from, 0 };
    ZSTD_outBuffer ob = { out.data(), most, 0 };
    bool complete = false;
    size_t status = 0;
    while(true) {
        status = ZSTD_decompressStream(dctx, &ob, &in);
        if(ZSTD_isError(status)) break;
        if(status == 0) { complete = true; break; }
        if(in.pos >= in.size || ob.pos >= ob.size) break;
    }
    if(ZSTD_isError(status)) { zstd_error(status); return; }
    push_bytes(out.data(), ob.pos);
    registers[EBX].i = (Int) in.pos + (complete ? ((Int) 1 << 32) : 0);
}

void zstd_compress_size() {
    const int level = (int) registers[ECX].i;
    const size_t dictionary = (size_t) registers[EGX].i;
    size_t need = HEADER_SIZE + SLACK + ZSTD_estimateCStreamSize(level) + (1 << 16);
    if(dictionary > 0) need += 2 * ZSTD_estimateCDictSize(dictionary, ZSTD_dlm_byCopy) + 4096;
    registers[EBX].i = (Int) need;
}

void zstd_compress_begin() {
    auto task = thread_self->task;
    size_t whole, dict_count;
    ws_header *h = workspace_of(pop_stack_object.o, 0, whole);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    const int level = (int) registers[ECX].i;
    const Int flags = registers[EGX].i;
    memset(h, 0, HEADER_SIZE);
    h->body = HEADER_SIZE;
    h->size = whole;
    size_t at = HEADER_SIZE;
    const ZSTD_CDict *cdict = nullptr;
    if(dict_count > 0) {
        const size_t need = ZSTD_estimateCDictSize(dict_count, ZSTD_dlm_byCopy);
        if(at + need > whole) throw vm_exception(vm.ill_state_except, "the workspace is too small for the dictionary");
        cdict = ZSTD_initStaticCDict(at_offset(h, at), need, dict, dict_count, ZSTD_dlm_byCopy, ZSTD_dct_auto, ZSTD_getCParams(level, 0, dict_count));
        if(cdict == nullptr) throw vm_exception(vm.ill_state_except, "the workspace is too small for the dictionary");
        h->dictionary = at;
        at += (need + 63) & ~(size_t) 63;
    }
    ZSTD_CCtx *cctx = ZSTD_initStaticCStream(at_offset(h, at), whole - at);
    if(cctx == nullptr) throw vm_exception(vm.ill_state_except, "the workspace is too small for the stream");
    h->context = at;
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_compressionLevel, level);
    ZSTD_CCtx_setParameter(cctx, ZSTD_c_checksumFlag, (flags & 1) ? 1 : 0);
    if(cdict != nullptr) {
        const size_t status = ZSTD_CCtx_refCDict(cctx, cdict);
        if(ZSTD_isError(status)) { zstd_error(status); return; }
    }
    h->magic = WS_ZSTD_C;
    registers[EBX].i = 1;
}

void zstd_compress_some() {
    auto task = thread_self->task;
    size_t count, whole;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    ws_header *h = workspace_of(pop_stack_object.o, WS_ZSTD_C, whole);
    const size_t from = (size_t) registers[ECX].i;
    const Int mode = registers[EGX].i;
    check_part(from, 0, count);
    ZSTD_CCtx *cctx = (ZSTD_CCtx*) at_offset(h, h->context);
    std::vector<uint8_t> out;
    out.resize(ZSTD_CStreamOutSize() + (count - from) + (count - from) / 128 + 1024);
    ZSTD_inBuffer in = { data + from, count - from, 0 };
    size_t made = 0, status = 0;
    const ZSTD_EndDirective directive = mode == 2 ? ZSTD_e_end : mode == 1 ? ZSTD_e_flush : ZSTD_e_continue;
    while(true) {
        if(out.size() - made < 65536) out.resize(out.size() + 65536 + out.size() / 2);
        ZSTD_outBuffer ob = { out.data(), out.size(), made };
        status = ZSTD_compressStream2(cctx, &ob, &in, directive);
        made = ob.pos;
        if(ZSTD_isError(status)) break;
        if(directive == ZSTD_e_continue) { if(in.pos >= in.size) break; }
        else if(status == 0 && in.pos >= in.size) break;
    }
    if(ZSTD_isError(status)) { zstd_error(status); return; }
    push_bytes(out.data(), made);
    registers[EBX].i = 1;
}

// ---- bzip2

/** where the stream's allocator takes its memory from: the workspace after the header */
void* bz_take(void *opaque, int items, int size) {
    ws_header *h = (ws_header*) opaque;
    const uint64_t bytes = (uint64_t) items * (uint64_t) size;
    const uint64_t at = (h->used + 15) & ~(uint64_t) 15;
    if(bytes > h->size || at + bytes > h->size) return nullptr;
    h->used = at + bytes;
    return at_offset(h, at);
}

void bz_leave(void *, void *) {}

void bz_size() {
    const Int kind = registers[ECX].i, level = registers[EGX].i;
    if(level < 1 || level > 9) throw vm_exception(vm.ill_state_except, "the block size of bzip2 is 1 to 9 (hundreds of kilobytes)");
    const size_t n = (size_t) level * 100000;
    size_t need;
    if(kind == 0) need = n * 9 + 700000;            // two arrays of n numbers (4 bytes), the table, the state
    else if(kind == 1) need = n * 4 + 400000;
    else need = n * 3 + 400000;
    registers[EBX].i = (Int)(need + HEADER_SIZE + SLACK);
}

void bz_compress_begin() {
    auto task = thread_self->task;
    size_t whole;
    ws_header *h = workspace_of(pop_stack_object.o, 0, whole);
    const Int level = registers[ECX].i, work = registers[EGX].i;
    memset(h, 0, HEADER_SIZE);
    h->size = whole;
    h->used = HEADER_SIZE;
    h->bz.bzalloc = bz_take;
    h->bz.bzfree = bz_leave;
    h->bz.opaque = h;
    const int status = BZ2_bzCompressInit(&h->bz, (int) level, 0, (int) work);
    if(status != BZ_OK) { registers[EBX].i = -1 - (Int) status; return; }
    h->magic = WS_BZ_C;
    registers[EBX].i = 1;
}

const char* bz_message(int status) {
    switch(status) {
        case BZ_CONFIG_ERROR: return "bzip2 was built wrongly";
        case BZ_SEQUENCE_ERROR: return "bzip2 was used in the wrong order";
        case BZ_PARAM_ERROR: return "bzip2 was given wrong parameters";
        case BZ_MEM_ERROR: return "bzip2 has no memory left in its workspace";
        case BZ_DATA_ERROR: return "the bzip2 data is damaged";
        case BZ_DATA_ERROR_MAGIC: return "this is not bzip2 data";
        case BZ_UNEXPECTED_EOF: return "the bzip2 data ends in the middle";
        default: return "bzip2 failed";
    }
}

void bz_compress_some() {
    auto task = thread_self->task;
    size_t count, whole;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    ws_header *h = workspace_of(pop_stack_object.o, WS_BZ_C, whole);
    const size_t from = (size_t) registers[ECX].i;
    const Int mode = registers[EGX].i;
    check_part(from, 0, count);
    bz_stream *s = &h->bz;
    std::vector<uint8_t> out(65536);
    size_t made = 0;
    int status = BZ_RUN_OK;
    s->next_in = (char*)(data + from);
    s->avail_in = (unsigned int)(count - from);
    int action = BZ_RUN;
    bool work = true;
    if(s->avail_in == 0) {                      // (BZ_RUN with nothing to take is an error of the library's: go straight to the end or the flush)
        if(mode == 0) work = false;
        action = mode == 1 ? BZ_FINISH : BZ_FLUSH;
    }
    while(work) {
        if(out.size() - made < 32768) out.resize(out.size() * 2);
        s->next_out = (char*)(out.data() + made);
        s->avail_out = (unsigned int)(out.size() - made);
        const unsigned int before = s->avail_out;
        status = BZ2_bzCompress(s, action);
        made += before - s->avail_out;
        if(status < 0) break;
        if(action == BZ_RUN) {
            if(s->avail_in > 0) continue;
            if(mode == 0) break;
            action = mode == 1 ? BZ_FINISH : BZ_FLUSH;
            continue;
        }
        if(action == BZ_FLUSH && status == BZ_RUN_OK) break;
        if(action == BZ_FINISH && status == BZ_STREAM_END) break;
    }
    s->next_in = nullptr;
    s->next_out = nullptr;
    if(status < 0) {
        registers[EBX].i = -1 - (Int) (-status);
        push_text(bz_message(status));
        return;
    }
    push_bytes(out.data(), made);
    registers[EBX].i = 1;
}

void bz_decompress_begin() {
    auto task = thread_self->task;
    size_t whole;
    ws_header *h = workspace_of(pop_stack_object.o, 0, whole);
    const Int small = registers[ECX].i;
    memset(h, 0, HEADER_SIZE);
    h->size = whole;
    h->used = HEADER_SIZE;
    h->bz.bzalloc = bz_take;
    h->bz.bzfree = bz_leave;
    h->bz.opaque = h;
    const int status = BZ2_bzDecompressInit(&h->bz, 0, small ? 1 : 0);
    if(status != BZ_OK) { registers[EBX].i = -1 - (Int) (-status); return; }
    h->magic = WS_BZ_D;
    registers[EBX].i = 1;
}

void bz_decompress_some() {
    auto task = thread_self->task;
    size_t count, whole;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    ws_header *h = workspace_of(pop_stack_object.o, WS_BZ_D, whole);
    const size_t from = (size_t) registers[ECX].i, most = limit_of(registers[EGX].i);
    check_part(from, 0, count);
    bz_stream *s = &h->bz;
    std::vector<uint8_t> out(most);
    s->next_in = (char*)(data + from);
    s->avail_in = (unsigned int)(count - from);
    s->next_out = (char*) out.data();
    s->avail_out = (unsigned int) most;
    int status = BZ_OK;
    bool end = false;
    while(true) {
        status = BZ2_bzDecompress(s);
        if(status == BZ_STREAM_END) { end = true; break; }
        if(status != BZ_OK) break;
        if(s->avail_in == 0 || s->avail_out == 0) break;
    }
    const size_t taken = (count - from) - s->avail_in, produced = most - s->avail_out;
    s->next_in = nullptr;
    s->next_out = nullptr;
    if(status < 0) {
        registers[EBX].i = -1 - (Int) (-status);
        push_text(bz_message(status));
        return;
    }
    push_bytes(out.data(), produced);
    registers[EBX].i = (Int) taken + (end ? ((Int) 1 << 32) : 0);
}

// ---- LZ4 blocks and xxHash32 (for the frames, which are Sharp's)

void lz4_compress_block() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const int level = (int) registers[ECX].i;
    size_t from, length;
    halves(registers[EGX].i, from, length);
    check_part(from, length, count);
    if(length > 0x7E000000u) throw vm_exception(vm.ill_state_except, "an LZ4 block is at most 2 GB");
    const int room = LZ4_compressBound((int) length);
    std::vector<char> out((size_t) room + 1);
    int made;
    if(level <= 1) made = LZ4_compress_default((const char*)(data + from), out.data(), (int) length, room);
    else made = LZ4_compress_HC((const char*)(data + from), out.data(), (int) length, room, level > 12 ? 12 : level);
    if(made <= 0) { registers[EBX].i = -1; push_nothing(); return; }
    push_bytes((const uint8_t*) out.data(), (size_t) made);
    registers[EBX].i = made;
}

void lz4_decompress_block() {
    auto task = thread_self->task;
    size_t count, dict_count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    size_t from, length;
    halves(registers[ECX].i, from, length);
    check_part(from, length, count);
    const Int room = registers[EGX].i;
    if(room < 0 || room > 0x7E000000) throw vm_exception(vm.ill_state_except, "an LZ4 block is at most 2 GB");
    std::vector<char> out((size_t) room + 1);
    const int made = LZ4_decompress_safe_usingDict((const char*)(data + from), out.data(), (int) length, (int) room, (const char*) dict, (int) dict_count);
    if(made < 0) { registers[EBX].i = -1; push_nothing(); return; }
    push_bytes((const uint8_t*) out.data(), (size_t) made);
    registers[EBX].i = made;
}

struct xxh_state {
    uint64_t total;
    uint32_t v[4];
    uint32_t held;
    uint8_t memory[16];
    uint32_t seed;
    uint32_t pad;
};

inline uint32_t rotate_left(uint32_t x, int r) { return (x << r) | (x >> (32 - r)); }
const uint32_t P1 = 2654435761u, P2 = 2246822519u, P3 = 3266489917u, P4 = 668265263u, P5 = 374761393u;
inline uint32_t read32(const uint8_t *p) { return (uint32_t) p[0] | ((uint32_t) p[1] << 8) | ((uint32_t) p[2] << 16) | ((uint32_t) p[3] << 24); }
inline uint32_t round_of(uint32_t acc, uint32_t input) { return rotate_left(acc + input * P2, 13) * P1; }

/** the state lives in an array of bytes of Sharp's; it is copied out and back, so that its alignment does not matter */
struct xxh_hold {
    uint8_t *raw;
    xxh_state state;
    xxh_hold(sharp_object *object) {
        size_t count;
        raw = bytes_to_write(object, count);
        if(raw == nullptr || count < sizeof(xxh_state)) throw vm_exception(vm.ill_state_except, "the state of a hash is an _int8[64]");
        memcpy(&state, raw, sizeof(xxh_state));
    }
    void store() { memcpy(raw, &state, sizeof(xxh_state)); }
};

void xxh_begin() {
    auto task = thread_self->task;
    xxh_hold hold(pop_stack_object.o);
    xxh_state *s = &hold.state;
    const uint32_t seed = (uint32_t) registers[ECX].i;
    memset(s, 0, sizeof(*s));
    s->seed = seed;
    s->v[0] = seed + P1 + P2;
    s->v[1] = seed + P2;
    s->v[2] = seed;
    s->v[3] = seed - P1;
    hold.store();
    registers[EBX].i = 1;
}

void xxh_more() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    xxh_hold hold(pop_stack_object.o);
    xxh_state *s = &hold.state;
    size_t from, length;
    halves(registers[ECX].i, from, length);
    check_part(from, length, count);
    const uint8_t *p = data + from, *end = p + length;
    s->total += length;
    if(s->held + length < 16) {
        memcpy(s->memory + s->held, p, length);
        s->held += (uint32_t) length;
        hold.store();
        registers[EBX].i = 1;
        return;
    }
    if(s->held > 0) {
        memcpy(s->memory + s->held, p, 16 - s->held);
        for(int i = 0; i < 4; i++) s->v[i] = round_of(s->v[i], read32(s->memory + 4 * i));
        p += 16 - s->held;
        s->held = 0;
    }
    while(p + 16 <= end) {
        for(int i = 0; i < 4; i++) s->v[i] = round_of(s->v[i], read32(p + 4 * i));
        p += 16;
    }
    if(p < end) {
        memcpy(s->memory, p, (size_t)(end - p));
        s->held = (uint32_t)(end - p);
    }
    hold.store();
    registers[EBX].i = 1;
}

void xxh_digest() {
    auto task = thread_self->task;
    xxh_hold hold(pop_stack_object.o);
    xxh_state *s = &hold.state;
    uint32_t h;
    if(s->total >= 16) h = rotate_left(s->v[0], 1) + rotate_left(s->v[1], 7) + rotate_left(s->v[2], 12) + rotate_left(s->v[3], 18);
    else h = s->seed + P5;
    h += (uint32_t) s->total;
    const uint8_t *p = s->memory, *end = s->memory + s->held;
    while(p + 4 <= end) { h = rotate_left(h + read32(p) * P3, 17) * P4; p += 4; }
    while(p < end) { h = rotate_left(h + (*p) * P5, 11) * P1; p++; }
    h ^= h >> 15; h *= P2; h ^= h >> 13; h *= P3; h ^= h >> 16;
    registers[EBX].i = (Int) h;
}

// ---- DEFLATE in parts

void deflate_part() {
    auto task = thread_self->task;
    size_t count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const Int packed = registers[ECX].i;
    const size_t history = (size_t) registers[EGX].i;
    const int level = (int)(packed & 15);
    const bool last = ((packed >> 4) & 1) != 0;
    if(history > count || history > 32768) throw vm_exception(vm.ill_state_except, "the history of a DEFLATE stream is at most 32768 bytes");
    const size_t room = sn_deflate_bound(count - history) + 64;
    uint8_t *stream = (uint8_t*) malloc(room);
    if(stream == nullptr) throw vm_exception(vm.ill_state_except, "no memory to compress into");
    const size_t written = sn_deflate_part(data, count, history, stream, room, level < 1 ? 1 : level, last);
    try { push_bytes(stream, written); } catch(...) { free(stream); throw; }
    free(stream);
    registers[EBX].i = 1;
}

void inflate_part() {
    auto task = thread_self->task;
    size_t count, dict_count;
    const uint8_t *data = bytes_of(pop_stack_object.o, count);
    const uint8_t *dict = bytes_of(pop_stack_object.o, dict_count);
    const size_t start_bit = (size_t) registers[ECX].i, most = limit_of(registers[EGX].i);
    if(dict_count > 32768) throw vm_exception(vm.ill_state_except, "the history of a DEFLATE stream is at most 32768 bytes");
    if(start_bit > count * 8) throw vm_exception(vm.ill_state_except, "the stream begins past the end of the data");
    // memory for the result grows until it holds it (or the limit is met)
    size_t room = (count - start_bit / 8) * 4 + 4096;
    if(room > most) room = most;
    uint8_t *buffer = nullptr;
    long long made = -2;
    size_t end_bit = start_bit;
    bool final_block = false;
    while(made == -2) {
        free(buffer);
        buffer = (uint8_t*) malloc(dict_count + room + 1);
        if(buffer == nullptr) throw vm_exception(vm.ill_state_except, "no memory to decompress into");
        if(dict_count > 0) memcpy(buffer, dict, dict_count);
        made = sn_inflate_part(data, count, start_bit, dict_count, buffer, room, &end_bit, &final_block);
        if(made == -2) {
            if(room >= most) break;
            room = room * 2 + 4096;
            if(room > most) room = most;
        }
    }
    if(made < 0) {
        free(buffer);
        push_nothing();
        registers[EBX].i = (Int) made;
        return;
    }
    try { push_bytes(buffer + dict_count, (size_t) made); } catch(...) { free(buffer); throw; }
    free(buffer);
    registers[EBX].i = (Int) end_bit + (final_block ? ((Int) 1 << 48) : 0);
}

}

void op_native_area_compress(Int which) {
    switch(which) {
        case 200: registers[EBX].i = 1; return;
        case 201: registers[EBX].i = (Int) ZSTD_versionNumber(); return;
        case 202: zstd_compress_whole(); return;
        case 203: zstd_decompress_whole(); return;
        case 205: zstd_frame_info(); return;
        case 206: zstd_decompress_size(); return;
        case 207: zstd_decompress_begin(); return;
        case 208: zstd_decompress_some(); return;
        case 209: zstd_compress_size(); return;
        case 210: zstd_compress_begin(); return;
        case 211: zstd_compress_some(); return;
        case 220: bz_size(); return;
        case 221: bz_compress_begin(); return;
        case 222: bz_compress_some(); return;
        case 224: bz_decompress_begin(); return;
        case 225: bz_decompress_some(); return;
        case 230: lz4_compress_block(); return;
        case 231: lz4_decompress_block(); return;
        case 233: xxh_begin(); return;
        case 234: xxh_more(); return;
        case 235: xxh_digest(); return;
        case 240: deflate_part(); return;
        case 241: inflate_part(); return;
        default: registers[EBX].i = -1; return;
    }
}
