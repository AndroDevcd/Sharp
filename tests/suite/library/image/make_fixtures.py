"""
Makes image_fixtures.sharp: small pictures of every colour type and bit depth, written by hand with only the Python standard
library (no Pillow), and the pixels each of them must decode to. Run from this folder:

    python make_fixtures.py

Every fixture is a pair: the file's bytes and the expected RGBA pixels (8 bits a channel, as the library gives them), both as base64
in image_fixtures.sharp. The PNG writer here is independent of the library's own encoder, so decoding is tested against files the
library did not make. 16-bit samples decode to their high byte, samples of 1, 2 and 4 bits are scaled to 0..255 (value * 255 / max).

The JPEG is a small progressive one (spectral selection, own Huffman tables) made by the encoder below; there is no JPEG encoder
in the Python standard library. The GIF fixtures use a plain LZW writer of this file.
"""
import base64
import math
import struct
import zlib


def b64(data):
    return base64.b64encode(bytes(data)).decode("ascii")


# ---------------------------------------------------------------- PNG

def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def filter_row(kind, row, prev, bpp):
    out = bytearray()
    for i, v in enumerate(row):
        a = row[i - bpp] if i >= bpp else 0
        b = prev[i]
        c = prev[i - bpp] if i >= bpp else 0
        if kind == 0:
            p = 0
        elif kind == 1:
            p = a
        elif kind == 2:
            p = b
        elif kind == 3:
            p = (a + b) // 2
        else:
            p = paeth(a, b, c)
        out.append((v - p) & 255)
    return bytes([kind]) + bytes(out)


def pack_row(samples, depth):
    """samples: list of ints, each `depth` bits; packed MSB first"""
    if depth == 8:
        return bytes(samples)
    if depth == 16:
        return b"".join(struct.pack(">H", s) for s in samples)
    bits = "".join(format(s, "0%db" % depth) for s in samples)
    bits += "0" * (-len(bits) % 8)
    return bytes(int(bits[i:i + 8], 2) for i in range(0, len(bits), 8))


ADAM7 = [(0, 0, 8, 8), (4, 0, 8, 8), (0, 4, 4, 8), (2, 0, 4, 4), (0, 2, 2, 4), (1, 0, 2, 2), (0, 1, 1, 2)]


def make_png(w, h, ctype, depth, pixel, palette=None, trns=None, interlace=False):
    """pixel(x, y) -> tuple of the samples of the pixel (1, 2, 3 or 4 of them, as the colour type says)"""
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    bpp = max(1, channels * depth // 8)
    raw = bytearray()
    passes = ADAM7 if interlace else [(0, 0, 1, 1)]
    for (x0, y0, dx, dy) in passes:
        xs = list(range(x0, w, dx))
        ys = list(range(y0, h, dy))
        if not xs or not ys:
            continue
        prev = bytes(len(pack_row([0] * (len(xs) * channels), depth)))
        for n, y in enumerate(ys):
            samples = []
            for x in xs:
                samples.extend(pixel(x, y))
            row = pack_row(samples, depth)
            raw += filter_row(n % 5, row, prev, bpp)
            prev = row
    data = b"\x89PNG\r\n\x1a\n"
    data += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, depth, ctype, 0, 0, 1 if interlace else 0))
    if palette is not None:
        data += chunk(b"PLTE", bytes(c for rgb in palette for c in rgb))
    if trns is not None:
        data += chunk(b"tRNS", bytes(trns))
    # (two IDAT chunks, to test that the pixels are read across chunks)
    z = zlib.compress(bytes(raw), 9)
    cut = len(z) // 2
    data += chunk(b"IDAT", z[:cut]) + chunk(b"IDAT", z[cut:]) + chunk(b"IEND", b"")
    return data


fixtures = {}     # name -> (file bytes, expected RGBA bytes or None, width, height)


def add(name, data, w, h, expected):
    fixtures[name] = (data, bytes(expected) if expected is not None else None, w, h)


def scale(v, depth):
    if depth == 16:
        return v >> 8
    if depth == 8:
        return v
    return v * 255 // ((1 << depth) - 1)


W, H = 9, 7


def gray_png(depth, interlace=False, alpha=False, key=None):
    top = (1 << depth) - 1

    def sample(x, y):
        return (x * 7 + y * 13 + x * y) % (top + 1)

    def pixel(x, y):
        if alpha:
            return (sample(x, y), (x * 31 + y * 17) % (top + 1))
        return (sample(x, y),)

    exp = []
    for y in range(H):
        for x in range(W):
            v = scale(sample(x, y), depth)
            a = 255
            if alpha:
                a = scale((x * 31 + y * 17) % (top + 1), depth)
            if key is not None and sample(x, y) == key:
                a = 0
            exp += [v, v, v, a]
    trns = struct.pack(">H", key) if key is not None else None
    name = "png_gray%d%s%s%s" % (depth, "_alpha" if alpha else "", "_key" if key is not None else "", "_adam7" if interlace else "")
    add(name, make_png(W, H, 4 if alpha else 0, depth, pixel, trns=trns, interlace=interlace), W, H, exp)


for d in (1, 2, 4, 8, 16):
    gray_png(d)
gray_png(8, alpha=True)
gray_png(16, alpha=True)
gray_png(8, interlace=True)
gray_png(4, interlace=True)
gray_png(8, key=7)


def rgb_png(depth, alpha, interlace=False, key=None):
    top = (1 << depth) - 1

    def sample(x, y, c):
        return (x * (c + 3) + y * (c * 5 + 7) + c * 40 + x * y) % (top + 1)

    def pixel(x, y):
        s = tuple(sample(x, y, c) for c in range(3))
        return s + (sample(x, y, 3),) if alpha else s

    exp = []
    for y in range(H):
        for x in range(W):
            s = [sample(x, y, c) for c in range(3)]
            a = scale(sample(x, y, 3), depth) if alpha else 255
            if key is not None and tuple(s) == key:
                a = 0
            exp += [scale(v, depth) for v in s] + [a]
    trns = struct.pack(">HHH", *key) if key is not None else None
    name = "png_rgb%s%d%s%s" % ("a" if alpha else "", depth, "_adam7" if interlace else "", "_key" if key is not None else "")
    add(name, make_png(W, H, 6 if alpha else 2, depth, pixel, trns=trns, interlace=interlace), W, H, exp)


rgb_png(8, False)
rgb_png(16, False)
rgb_png(8, True)
rgb_png(16, True)
rgb_png(8, False, interlace=True)
rgb_png(8, True, interlace=True)
rgb_png(16, True, interlace=True)
# a colour key: the pixel at (3, 2) is the key colour
_key_probe = tuple((3 * (c + 3) + 2 * (c * 5 + 7) + c * 40 + 3 * 2) % 256 for c in range(3))
rgb_png(8, False, key=_key_probe)


def palette_png(depth, interlace=False, with_trns=True):
    size = 1 << depth
    palette = [((i * 53 + 20) % 256, (i * 97 + 5) % 256, (i * 29 + 200) % 256) for i in range(size)]
    alphas = [(i * 37 + 90) % 256 if with_trns else 255 for i in range(size)]
    if with_trns:
        alphas[0] = 0

    def index(x, y):
        return (x + y * 2 + (x * y)) % size

    exp = []
    for y in range(H):
        for x in range(W):
            i = index(x, y)
            exp += list(palette[i]) + [alphas[i] if with_trns else 255]
    trns = alphas[:size] if with_trns else None
    name = "png_palette%d%s%s" % (depth, "_adam7" if interlace else "", "" if with_trns else "_opaque")
    add(name, make_png(W, H, 3, depth, lambda x, y: (index(x, y),), palette=palette, trns=trns, interlace=interlace), W, H, exp)


for d in (1, 2, 4, 8):
    palette_png(d)
palette_png(4, interlace=True)
palette_png(8, interlace=True)
palette_png(8, with_trns=False)

# ---------------------------------------------------------------- BMP


def make_bmp(w, h, bits, pixel, top_down=False):
    """pixel(x, y) -> (r, g, b); for 1/4/8 bits a palette is made of the colours that occur"""
    colors = []
    index_of = {}
    if bits <= 8:
        for y in range(h):
            for x in range(w):
                c = pixel(x, y)
                if c not in index_of:
                    index_of[c] = len(colors)
                    colors.append(c)
        assert len(colors) <= (1 << bits)
    rows = []
    for y in range(h):
        if bits == 24:
            row = bytearray()
            for x in range(w):
                r, g, b = pixel(x, y)
                row += bytes([b, g, r])
        else:
            row = pack_row([index_of[pixel(x, y)] for x in range(w)], bits)
        row = bytes(row) + bytes(-len(row) % 4)
        rows.append(row)
    if not top_down:
        rows.reverse()
    table = b"".join(bytes([b, g, r, 0]) for (r, g, b) in colors) if bits <= 8 else b""
    if bits <= 8:
        table += bytes(4 * ((1 << bits) - len(colors)))
    offset = 14 + 40 + len(table)
    body = b"".join(rows)
    header = struct.pack("<2sIHHI", b"BM", offset + len(body), 0, 0, offset)
    dib = struct.pack("<IiiHHIIiiII", 40, w, -h if top_down else h, 1, bits, 0, len(body), 2835, 2835, (1 << bits) if bits <= 8 else 0, 0)
    return header + dib + table + body


def bmp_fixture(name, w, h, bits, pixel, top_down=False):
    exp = []
    for y in range(h):
        for x in range(w):
            exp += list(pixel(x, y)) + [255]
    add(name, make_bmp(w, h, bits, pixel, top_down), w, h, exp)


def colorful(x, y):
    return ((x * 40) % 256, (y * 50 + x) % 256, (x * y * 9) % 256)


def few(x, y):
    return [(255, 0, 0), (0, 255, 0), (0, 0, 255), (10, 20, 30)][(x + y) % 4]


def two(x, y):
    return [(0, 0, 0), (255, 255, 255)][(x // 2 + y) % 2]


bmp_fixture("bmp_24", 5, 3, 24, colorful)               # 5 * 3 = 15 bytes a row: padded to 16
bmp_fixture("bmp_24_topdown", 7, 4, 24, colorful, top_down=True)
bmp_fixture("bmp_8", 6, 5, 8, few)
bmp_fixture("bmp_4", 7, 5, 4, few)
bmp_fixture("bmp_1", 11, 4, 1, two)

# ---------------------------------------------------------------- GIF


def lzw(indices, min_code_size):
    clear = 1 << min_code_size
    eoi = clear + 1
    out = bytearray()
    state = {"acc": 0, "n": 0}

    def put(code, size):
        state["acc"] |= code << state["n"]
        state["n"] += size
        while state["n"] >= 8:
            out.append(state["acc"] & 255)
            state["acc"] >>= 8
            state["n"] -= 8

    table = {}
    size = min_code_size + 1
    nxt = eoi + 1
    put(clear, size)
    cur = indices[0]
    for c in indices[1:]:
        if (cur, c) in table:
            cur = table[(cur, c)]
            continue
        put(cur, size)
        if nxt == 4096:
            put(clear, size)
            table = {}
            size = min_code_size + 1
            nxt = eoi + 1
        else:
            if nxt == (1 << size):
                size += 1
            table[(cur, c)] = nxt
            nxt += 1
        cur = c
    put(cur, size)
    put(eoi, size)
    if state["n"]:
        out.append(state["acc"] & 255)
    blocks = bytearray()
    for i in range(0, len(out), 255):
        part = out[i:i + 255]
        blocks.append(len(part))
        blocks += part
    blocks.append(0)
    return bytes([min_code_size]) + bytes(blocks)


def gif_frame(x, y, w, h, indices, palette, delay=10, disposal=0, transparent=None):
    gce = bytes([0x21, 0xF9, 4, (disposal << 2) | (1 if transparent is not None else 0)]) + struct.pack("<H", delay) + bytes([transparent or 0, 0])
    bits = 1
    while (1 << bits) < len(palette):
        bits += 1
    table = b"".join(bytes(c) for c in palette) + bytes(3 * ((1 << bits) - len(palette)))
    desc = bytes([0x2C]) + struct.pack("<HHHH", x, y, w, h) + bytes([0x80 | (bits - 1)])
    return gce + desc + table + lzw(indices, max(2, bits))


def make_gif(w, h, frames, loop=None, background=0):
    head = b"GIF89a" + struct.pack("<HH", w, h) + bytes([0x00, background, 0])
    if loop is not None:
        head += bytes([0x21, 0xFF, 11]) + b"NETSCAPE2.0" + bytes([3, 1]) + struct.pack("<H", loop) + bytes([0])
    return head + b"".join(frames) + b"\x3B"


# one frame, a global-table-free picture with a gradient of 5 colours
pal5 = [(255, 0, 0), (0, 255, 0), (0, 0, 255), (255, 255, 0), (255, 255, 255)]
gw, gh = 8, 6
idx = [(x + y) % 5 for y in range(gh) for x in range(gw)]
add("gif_still", make_gif(gw, gh, [gif_frame(0, 0, gw, gh, idx, pal5)]), gw, gh,
    [v for i in idx for v in (list(pal5[i]) + [255])])

# an animation: a red canvas, then a blue piece on it that stays, then a transparent-and-green piece on top (frames are pieces)
cw, ch = 6, 4
red, blue, green = (255, 0, 0), (0, 0, 255), (0, 255, 0)
f1 = gif_frame(0, 0, cw, ch, [0] * (cw * ch), [red, blue, green], delay=10, disposal=1)
f2 = gif_frame(2, 1, 3, 2, [1] * 6, [red, blue, green], delay=20, disposal=1)
f3 = gif_frame(0, 0, 2, 2, [1, 2, 2, 1], [red, green, blue], delay=30, disposal=1, transparent=0)
anim = make_gif(cw, ch, [f1, f2, f3], loop=3)


def canvas(pieces):
    px = [[(0, 0, 0, 0)] * cw for _ in range(ch)]
    for (x, y, w, h, color) in pieces:
        for j in range(h):
            for i in range(w):
                c = color(i, j)
                if c is not None:
                    px[y + j][x + i] = c + (255,)
    return px


frame1 = canvas([(0, 0, cw, ch, lambda i, j: red)])
frame2 = [row[:] for row in frame1]
for j in range(2):
    for i in range(3):
        frame2[1 + j][2 + i] = blue + (255,)
frame3 = [row[:] for row in frame2]
# f3 colours: index 0 transparent (red slot), 1 green, 2 blue: pixels [1, 2, 2, 1] -> green blue / blue green
for (i, j, c) in ((0, 0, green), (1, 0, blue), (0, 1, blue), (1, 1, green)):
    frame3[j][i] = c + (255,)
flat = lambda f: [v for row in f for p in row for v in p]
add("gif_animation", anim, cw, ch, flat(frame1) + flat(frame2) + flat(frame3))

# a noisy picture with 256 colours: the string table of LZW fills up and is cleared (more than 4096 codes)
import random
rng = random.Random(7)
nw, nh = 40, 40
noise_palette = [((i * 37) % 256, (i * 101) % 256, (i * 11) % 256) for i in range(256)]
noise = [rng.randrange(256) for _ in range(nw * nh)]
add("gif_noise256", make_gif(nw, nh, [gif_frame(0, 0, nw, nh, noise, noise_palette)]), nw, nh,
    [v for i in noise for v in (list(noise_palette[i]) + [255])])

# ---------------------------------------------------------------- a progressive JPEG (gray, 16 x 16, spectral selection)

ZIGZAG = [0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
          35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63]


# stb_image skips the blocks of a progressive scan that it has not begun to decode when it reads the marker that ends the scan, even when
# their bits are already in its buffer (a known quirk of the decoder: the last block or two of a scan that ends right at the marker
# come out wrong). Two bytes of padding after every scan keep the fixture clear of it; see doc/IMAGES.md.
PAD = bytes(2)


def jpeg_gray_progressive(w, h, pixel, q=8):
    blocks = []
    for by in range(0, h, 8):
        for bx in range(0, w, 8):
            coef = []
            for v in range(8):
                for u in range(8):
                    s = 0.0
                    for y in range(8):
                        for x in range(8):
                            s += (pixel(bx + x, by + y) - 128) * math.cos((2 * x + 1) * u * math.pi / 16) * math.cos((2 * y + 1) * v * math.pi / 16)
                    cu = 1 / math.sqrt(2) if u == 0 else 1
                    cv = 1 / math.sqrt(2) if v == 0 else 1
                    coef.append(int(round(0.25 * cu * cv * s / q)))
            blocks.append([coef[ZIGZAG[k]] for k in range(64)])      # in zigzag order

    def size_of(v):
        return abs(v).bit_length()

    def bits_of(v, n):
        return v if v >= 0 else v + (1 << n) - 1

    bands = [(1, 5), (6, 63)]
    # the symbols of the AC scans
    ac_symbols = set()
    scan_items = []
    for (ss, se) in bands:
        items = []
        for blk in blocks:
            run = 0
            last = max([k for k in range(ss, se + 1) if blk[k] != 0], default=ss - 1)
            row = []
            for k in range(ss, last + 1):
                v = blk[k]
                if v == 0:
                    run += 1
                    continue
                while run > 15:
                    row.append((0xF0, 0, 0))
                    ac_symbols.add(0xF0)
                    run -= 16
                n = size_of(v)
                row.append(((run << 4) | n, bits_of(v, n), n))
                ac_symbols.add((run << 4) | n)
                run = 0
            if last < se:
                row.append((0x00, 0, 0))     # EOB (a run of one block)
                ac_symbols.add(0x00)
            items.append(row)
        scan_items.append(items)
    ac_list = sorted(ac_symbols)
    assert len(ac_list) < 255
    ac_code = {s: i for i, s in enumerate(ac_list)}          # all of length 8
    dc_code = {s: s for s in range(12)}                      # all of length 4

    class Bits:
        def __init__(self):
            self.out = bytearray()
            self.acc = 0
            self.n = 0

        def put(self, code, size):
            self.acc = (self.acc << size) | code
            self.n += size
            while self.n >= 8:
                byte = (self.acc >> (self.n - 8)) & 255
                self.out.append(byte)
                if byte == 255:
                    self.out.append(0)
                self.n -= 8
            self.acc &= (1 << self.n) - 1

        def finish(self):
            if self.n:
                self.put((1 << (8 - self.n)) - 1, 8 - self.n)
            return bytes(self.out)

    def seg(marker, payload):
        return bytes([0xFF, marker]) + struct.pack(">H", len(payload) + 2) + payload

    out = b"\xFF\xD8"
    out += seg(0xDB, bytes([0]) + bytes([q] * 64))
    out += seg(0xC2, bytes([8]) + struct.pack(">HH", h, w) + bytes([1, 1, 0x11, 0]))
    out += seg(0xC4, bytes([0x00]) + bytes([0, 0, 0, 12] + [0] * 12) + bytes(range(12)))
    out += seg(0xC4, bytes([0x10]) + bytes([0] * 7 + [len(ac_list)] + [0] * 8) + bytes(ac_list))
    # DC scan
    out += seg(0xDA, bytes([1, 1, 0x00, 0, 0, 0x00]))
    bits = Bits()
    prev = 0
    for blk in blocks:
        diff = blk[0] - prev
        prev = blk[0]
        n = size_of(diff)
        bits.put(dc_code[n], 4)
        if n:
            bits.put(bits_of(diff, n), n)
    out += bits.finish() + PAD
    for (ss, se), items in zip(bands, scan_items):
        out += seg(0xDA, bytes([1, 1, 0x00, ss, se, 0x00]))
        bits = Bits()
        for row in items:
            for (sym, value, n) in row:
                bits.put(ac_code[sym], 8)
                if n:
                    bits.put(value, n)
        out += bits.finish() + PAD
    return out + b"\xFF\xD9"


def jpeg_pixel(x, y):
    return min(255, max(0, 40 + x * 9 + y * 5 + (60 if (x // 4 + y // 4) % 2 else 0)))


jw, jh = 16, 16
add("jpeg_progressive_gray", jpeg_gray_progressive(jw, jh, jpeg_pixel), jw, jh,
    [v for y in range(jh) for x in range(jw) for v in (jpeg_pixel(x, y),) * 3 + (255,)])

# ---------------------------------------------------------------- the Sharp file

lines = []
lines.append("mod suite.library.image;")
lines.append("")
lines.append("import ( std.data, std.io )")
lines.append("")
lines.append("/**")
lines.append(" * GENERATED by make_fixtures.py (this folder): small pictures made without the library under test, and the pixels they must give.")
lines.append(" * `file(name)` is the file's bytes, `pixels(name)` the RGBA it decodes to, `names()` every fixture.")
lines.append(" */")
lines.append("class image_fixtures {")
lines.append("    private static def table() : hash_map<string, string> {")
lines.append("        t := new hash_map<string, string>();")
for name, (data, exp, w, h) in sorted(fixtures.items()):
    lines.append('        t.put("%s", "%s");' % (name, b64(data)))
    if exp is not None:
        lines.append('        t.put("%s:pixels", "%s");' % (name, b64(exp)))
    lines.append('        t.put("%s:size", "%d x %d");' % (name, w, h))
lines.append("        return t;")
lines.append("    }")
lines.append("")
lines.append("    private static cache : hash_map<string, string>? = null;")
lines.append("")
lines.append("    private static def entries() : hash_map<string, string> {")
lines.append("        if(cache == null) { cache = table(); }")
lines.append("        return cache!!;")
lines.append("    }")
lines.append("")
lines.append("    /** the bytes of the fixture file */")
lines.append("    static def file(name: string) : _int8[] {")
lines.append("        text := entries().at(name);")
lines.append("        if(text == null) { throw new illegal_argument_exception(\"no fixture named \" + name); }")
lines.append("        return base64.decode_bytes(text!!)!!;")
lines.append("    }")
lines.append("")
lines.append("    /** the RGBA pixels the file must decode to (the first frame for a GIF; all frames one after the other for gif_animation) */")
lines.append("    static def pixels(name: string) : _int8[] {")
lines.append("        text := entries().at(name + \":pixels\");")
lines.append("        if(text == null) { throw new illegal_argument_exception(\"no pixels for the fixture \" + name); }")
lines.append("        return base64.decode_bytes(text!!)!!;")
lines.append("    }")
lines.append("")
lines.append("    /** \"w x h\" of the fixture */")
lines.append("    static def size(name: string) : string {")
lines.append("        return entries().at(name + \":size\")!!;")
lines.append("    }")
lines.append("")
lines.append("    static def names() : list<string> {")
lines.append("        found := new list<string>();")
for name in sorted(fixtures):
    lines.append('        found.add("%s");' % name)
lines.append("        return found;")
lines.append("    }")
lines.append("}")
lines.append("")
with open("image_fixtures.sharp", "w", newline="\n") as f:
    f.write("\n".join(lines))
print("%d fixtures, %d bytes of Sharp" % (len(fixtures), sum(len(l) + 1 for l in lines)))
