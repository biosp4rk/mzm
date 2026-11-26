import struct, zlib, os, re
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../.."))

def lz77(data, off=0):
    assert data[off] == 0x10, hex(data[off])
    size = data[off+1] | data[off+2] << 8 | data[off+3] << 16
    out = bytearray(); i = off + 4
    while len(out) < size:
        flags = data[i]; i += 1
        for b in range(8):
            if len(out) >= size: break
            if flags & (0x80 >> b):
                d = data[i] << 8 | data[i+1]; i += 2
                ln = (d >> 12) + 3; disp = (d & 0xFFF) + 1
                for _ in range(ln): out.append(out[-disp])
            else:
                out.append(data[i]); i += 1
    return bytes(out)

def rle(src, isbg=True):
    # returns (u16 list of blocks); src starts after width/height bytes
    i = 0
    length = 0x3000 if isbg else 0x2000
    if not isbg: i += 1
    dst = bytearray(length)
    for p in range(2):
        d = p
        nb = src[i]; i += 1
        if nb == 1:
            v = src[i]; i += 1
            while v:
                if v & 0x80:
                    v &= 0x7f
                    if src[i]:
                        for _ in range(v): dst[d] = src[i]; d += 2
                    else: d += v*2
                    i += 1
                else:
                    for _ in range(v): dst[d] = src[i]; i += 1; d += 2
                v = src[i]; i += 1
        else:
            v = src[i] << 8 | src[i+1]; i += 2
            while v:
                if v & 0x8000:
                    v &= 0x7fff
                    if src[i]:
                        for _ in range(v): dst[d] = src[i]; d += 2
                    else: d += v*2
                    i += 1
                else:
                    for _ in range(v): dst[d] = src[i]; i += 1; d += 2
                v = src[i] << 8 | src[i+1]; i += 2
    return [dst[k] | dst[k+1] << 8 for k in range(0, length, 2)]

def pal(data):
    cols = []
    for k in range(0, len(data) - 1, 2):
        c = data[k] | data[k+1] << 8
        cols.append(((c & 31) * 255 // 31, (c >> 5 & 31) * 255 // 31, (c >> 10 & 31) * 255 // 31))
    return cols

def write_png(path, w, h, rgb):
    raw = bytearray()
    for y in range(h):
        raw.append(0); raw += rgb[y*w*3:(y+1)*w*3]
    def chunk(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    open(path, "wb").write(png)

class Canvas:
    def __init__(s, w, h, bg=(0,0,0)):
        s.w, s.h = w, h; s.px = bytearray(bytes(bg) * (w*h))
    def put(s, x, y, c):
        if 0 <= x < s.w and 0 <= y < s.h:
            o = (y*s.w + x)*3; s.px[o:o+3] = bytes(c)
    def save(s, p): write_png(p, s.w, s.h, s.px)

def draw_tile(cv, vram, tileaddr, palette, palrow, x0, y0, hf, vf, transparent=True):
    t = vram[tileaddr:tileaddr+32]
    if len(t) < 32: return
    for py in range(8):
        for px in range(8):
            b = t[py*4 + px//2]
            ci = (b >> 4) if px & 1 else (b & 15)
            if ci == 0 and transparent: continue
            sx = 7-px if hf else px; sy = 7-py if vf else py
            cv.put(x0+sx, y0+sy, palette[palrow*16+ci])

def draw_entry(cv, vram, palette, e, x, y, charbase=0):
    tile = e & 0x3ff; hf = e >> 10 & 1; vf = e >> 11 & 1; pr = e >> 12
    draw_tile(cv, vram, charbase + tile*32, palette, pr, x, y, hf, vf)

_symidx = None
def symbols():
    global _symidx
    if _symidx: return _symidx
    _symidx = {}
    pat = re.compile(r'const\s+\w+\s+(s\w+)\s*\[[^\]]*\]\s*=\s*\{\s*#include\s+"extracted/([^"]+)\.inc"', re.S)
    for dp, dn, fn in os.walk(ROOT + "/src/data"):
        for f in fn:
            if f.endswith(".c"):
                txt = open(os.path.join(dp, f)).read()
                for m in pat.finditer(txt):
                    _symidx[m.group(1)] = ROOT + "/" + m.group(2)
    return _symidx

def symdata(name):
    return open(symbols()[name], "rb").read()

def parse_struct_array(path, arrname):
    txt = open(path).read()
    start = txt.index(arrname + "[")
    body = txt[start:]
    body = body[body.index("= {")+3:]
    entries = {}
    for m in re.finditer(r'\[(\d+)\]\s*=\s*\{(.*?)\n\t?\s*\}', body, re.S):
        d = {}
        for fm in re.finditer(r'\.(\w+)\s*=\s*([^,\n]+)', m.group(2)):
            d[fm.group(1)] = fm.group(2).strip()
        entries[int(m.group(1))] = d
        if body[m.end():m.end()+5].strip().startswith("};"): break
    return entries

def tilesets():
    return parse_struct_array(ROOT + "/src/data/rooms_data.c", "sTilesetEntries")

AREAS = ["Brinstar", "Kraid", "Norfair", "Ridley", "Tourian", "Crateria", "Chozodia"]
def rooms(area):
    return parse_struct_array(ROOT + "/src/data/rooms_data.c", "s%sRoomEntries" % area)

def tileset_env(tsid):
    t = tilesets()[tsid]
    vram = bytearray(0x10000)
    common = open(ROOT + "/data/common/common_tiles.gfx", "rb").read()
    vram[0x4800:0x4800+len(common)] = common
    g = lz77(symdata(t['pTileGraphics']))
    vram[0x5800:0x5800+len(g)] = g[:0x10000-0x5800]
    bg = lz77(symdata(t['pBackgroundGraphics']))
    a = 0xFDE0 - len(bg); vram[a:a+len(bg)] = bg
    palette = [(0,0,0)] * 256
    cp = pal(open(ROOT + "/data/common/common_tiles.pal", "rb").read())
    dp = pal(open(ROOT + "/data/common/door_transition.pal", "rb").read())
    palette[0:16] = cp; palette[16:48] = dp[0:32]
    tp = pal(symdata(t['pPalette']))
    for i in range(16, len(tp)):
        if 32 + i < 256: palette[32 + i] = tp[i]
    tm = symdata(t['pTilemap'])[2:]
    tmap = [tm[k] | tm[k+1] << 8 for k in range(0, len(tm) - 1, 2)]
    backdrop = tp[0]
    return vram, palette, tmap, backdrop

def draw_block(cv, env, block, x, y):
    vram, palette, tmap, _ = env
    for k, (dx, dy) in enumerate(((0,0),(8,0),(0,8),(8,8))):
        idx = block*4 + k
        if idx < len(tmap):
            draw_entry(cv, vram, palette, tmap[idx], x+dx, y+dy, 0x4000)

def load_layer(sym):
    d = symdata(sym); w, h = d[0], d[1]
    return w, h, rle(d[2:])

def render_room(area, room, path, x0=0, y0=0, wblocks=None, hblocks=None, layers=("pBg2Data","pBg1Data")):
    r = rooms(area)[room]
    ts = int(r['tileset'])
    env = tileset_env(ts)
    w, h, _ = load_layer(r['pBg1Data'])
    wb = wblocks or w; hb = hblocks or h
    cv = Canvas(wb*16, hb*16, env[3])
    for L in layers:
        prop = r[L.replace('pBg','bg').replace('Data','Prop')]
        if 'RLE' not in prop: continue
        lw, lh, bl = load_layer(r[L])
        for by in range(hb):
            for bx in range(wb):
                X, Y = x0+bx, y0+by
                if X < lw and Y < lh:
                    draw_block(cv, env, bl[Y*lw+X], bx*16, by*16)
    cv.save(path)
    return ts, w, h
