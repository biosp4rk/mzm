import sys, json
import os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mzmgfx as m

SOLID = {0x02,0x09,0x10,0x18,0x19,0x1A,0x1C,0x1D,0x1E,0x2C,0x2D}
AIR = {0x00,0x07,0x17} | set(range(0x80,0x8C))
W, H, FLOOR = 15, 10, 7

def candidates():
    out = {}
    for ai, area in enumerate(m.AREAS):
        for ri, r in m.rooms(area).items():
            ts = int(r['tileset'])
            if 'RLE' not in r['bg1Prop']: continue
            cw, ch, clip = m.load_layer(r['pClipData'])
            for y0 in range(0, ch - H + 1):
                for x0 in range(0, cw - W + 1):
                    c = lambda x, y: clip[(y0+y)*cw + x0+x]
                    if any(c(x, FLOOR) not in SOLID for x in range(W)): continue
                    if any(c(x, FLOOR-1) not in AIR for x in range(W)): continue
                    if any(c(x, FLOOR-2) not in AIR for x in range(W)): continue
                    air = sum(c(x, y) in AIR for y in range(1, FLOOR-2) for x in range(W))
                    below = sum(c(x, y) in SOLID for y in range(FLOOR+1, H) for x in range(W))
                    bad = sum(c(x, y) not in AIR and c(x, y) not in SOLID for y in range(H) for x in range(W))
                    # Anything solid in the fighting space (where Samus and the enemies stand/jump) is bad
                    blocked = sum(c(x, y) not in AIR for y in range(1, FLOOR) for x in range(W))
                    score = air * 2 + below - bad * 5 - blocked * 40
                    key = ts
                    if key not in out or score > out[key][0]:
                        out[key] = (score, ai, ri, x0, y0)
    return out

if __name__ == "__main__":
    res = candidates()
    json.dump({str(k): v for k, v in sorted(res.items())}, open(sys.argv[2], "w"), indent=0)
    print(len(res), "tilesets with arenas")
    print(sorted(res.keys()))

def strips():
    # fallback: longest run of floor (solid with 2 air above) per tileset
    out = {}
    for ai, area in enumerate(m.AREAS):
        for ri, r in m.rooms(area).items():
            ts = int(r['tileset'])
            if 'RLE' not in r['bg1Prop']: continue
            cw, ch, clip = m.load_layer(r['pClipData'])
            for y in range(FLOOR, ch - (H - FLOOR) + 1):
                run = 0
                for x in range(cw):
                    ok = clip[y*cw+x] in SOLID and clip[(y-1)*cw+x] in AIR and clip[(y-2)*cw+x] in AIR \
                        and all(clip[yy*cw+x] in SOLID for yy in range(y+1, y + H - FLOOR))
                    run = run + 1 if ok else 0
                    if run >= 2:
                        sc = min(run, 15) * 10 + sum(clip[(y-k)*cw+x] in AIR for k in range(3, 7))
                        if ts not in out or sc > out[ts][0]:
                            out[ts] = (sc, ai, ri, x - run + 1, y - FLOOR, min(run, 15))
    return out

def all_arenas():
    full = candidates(); st = strips(); res = {}
    for ts, v in st.items():
        res[ts] = dict(area=v[1], room=v[2], x=v[3], y=v[4], w=v[5], rowStart=FLOOR)
    for ts, v in full.items():
        res[ts] = dict(area=v[1], room=v[2], x=v[3], y=v[4], w=W, rowStart=0)
    return res

def preview(res, path):
    keys = sorted(res); cols = 6
    rows = (len(keys) + cols - 1) // cols
    cv = m.Canvas(cols * 244, rows * 164, (40, 40, 40))
    for i, ts in enumerate(keys):
        a = res[ts]; r = m.rooms(m.AREAS[a['area']])[a['room']]
        env = m.tileset_env(ts)
        ox, oy = (i % cols) * 244, (i // cols) * 164
        for y in range(160):
            for x in range(240): cv.put(ox+x, oy+y, env[3])
        for L in ("pBg2Data", "pBg1Data"):
            if 'RLE' not in r[L.replace('pBg','bg').replace('Data','Prop')]: continue
            lw, lh, bl = m.load_layer(r[L])
            for by in range(a['rowStart'], H):
                for bx in range(W):
                    X = a['x'] + bx % a['w']; Y = a['y'] + by
                    m.draw_block(cv, env, bl[Y*lw+X], ox+bx*16, oy+by*16)
    cv.save(path)
