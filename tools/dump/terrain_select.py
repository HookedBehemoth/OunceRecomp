# CDLOD tile selection (docs/graphics/terrain.md STOPGAP(terrain-lod)) against a capture's terrain tiles: work/venv/bin/python -I tools/dump/terrain_select.py <run> <tscb> [3d|2d] [max level] [--near]
# Lists the tiles only one side has, then every modelled tile with its clip-space extent (cap = captured, xtr = not drawn).
import sys, os, struct, collections, numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
# (bd.py, the capture reader, stays with the captures' tools in work/handover/tools)
sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(HERE, '..', '..', 'work', 'handover', 'tools'))
from bd import load, data
import tera
run, tscb = sys.argv[1], sys.argv[2]
rows, B = load(run)
cams = collections.Counter(r['addr'] for r in rows if r['type'] == 'u' and r['size'] == '0x3500')
cb = data(B, [r for r in rows if r['addr'] == cams.most_common(1)[0][0] and r['size'] == '0x3500'][0])
VP = np.array(struct.unpack_from('<16f', cb, 0x30)).reshape(4, 4)
# captured tiles (colour and prepass programs)
MAIN = {'c03eaa16b910a708': 'L0', 'f4abe021f98f0e43': 'L1', '413ef39aea7f63f6': 'L2hx', 'd8fb2215aaaa28fe': 'L2hy', '490bfe23af80e3a7': 'z', '63a1a81067e91eec': 'z', '1aea2d8205bb6a0e': 'zh', '3b09769bed11c369': 'zh'}
cap = {}
u0 = None
for r in rows:
    if r['prog'] in MAIN and r['stage'] == '0' and r['type'] == 'u':
        b = data(B, r)
        if len(b) == 5024 and u0 is None: u0 = struct.unpack_from('<1256f', b)
        if len(b) != 320: continue
        f = struct.unpack_from('<80f', b)
        key = (round(f[2], 3), round(f[3], 3), round(f[0], 3), int(f[4]), int(f[8]))
        cap.setdefault(key, set()).add(MAIN[r['prog']])
cam = np.array(u0[8:11])
rng = [u0[(0x10a0 >> 2) + 4 * L + 1] for L in range(16)]
t = tera.Tscb(open(tscb, 'rb').read())
W = t.root_size * t.world_scale; S = t.world_scale
hareas = []
for a in t.areas:
    for fl in a['files']:
        if fl['kind'] == 'height':
            L = 0 if a['name'] == '1000000000' else int(a['name'][1])
            hareas.append((L, (a['x'] - a['size'] / 2) * S, (a['z'] - a['size'] / 2) * S, a['size'] * S, fl['lo'] * t.max_height, fl['hi'] * t.max_height))
def yrange(x0, z0, s):
    best = None
    for L, ax, az, asz, lo, hi in hareas:
        if ax <= x0 + 1e-3 and az <= z0 + 1e-3 and x0 + s <= ax + asz + 1e-3 and z0 + s <= az + asz + 1e-3:
            if best is None or L > best[0]: best = (L, lo, hi)
    return best
def dist2(x0, z0, s, lo, hi, mode):
    p = cam
    dx = max(x0 - p[0], 0, p[0] - (x0 + s)); dz = max(z0 - p[2], 0, p[2] - (z0 + s)); dy = max(lo - p[1], 0, p[1] - hi)
    return dx * dx + dz * dz + (dy * dy if mode == '3d' else 0)
def infrustum(x0, z0, s, lo, hi):
    pts = np.array([[x, y, z, 1] for x in (x0, x0 + s) for y in (lo, hi) for z in (z0, z0 + s)])
    c = pts @ VP.T
    for i in range(3):
        if (c[:, i] > c[:, 3]).all() or (c[:, i] < -c[:, 3]).all(): return False
    if (c[:, 2] < 0 * c[:, 3]).all() and False: return False
    return True
mode = sys.argv[3] if len(sys.argv) > 3 else '3d'
MAXL = int(sys.argv[4]) if len(sys.argv) > 4 else int(round(np.log2(W / 15.625)))   # (leaves of 15.625 m)
out = {}
def sel(x0, z0, s, L):
    yr = yrange(x0, z0, s)
    if yr is None: return True   # no terrain: nothing (I)
    _, lo, hi = yr
    if dist2(x0, z0, s, lo, hi, mode) > rng[L] ** 2: return False
    if not infrustum(x0, z0, s, lo, hi): return True
    if L == MAXL or dist2(x0, z0, s, lo, hi, mode) > rng[L + 1] ** 2:
        near = L == MAXL and dist2(x0, z0, s, lo, hi, mode) <= rng[L + 1] ** 2   # (the LOD-0 program: I)
        out[(round(x0, 3), round(z0, 3), round(s, 3), L, 32)] = 'near' if near else 'whole'; return True
    h = s / 2
    for cx, cz in ((x0, z0), (x0 + h, z0), (x0, z0 + h), (x0 + h, z0 + h)):
        if not sel(cx, cz, h, L + 1):
            out[(round(cx, 3), round(cz, 3), round(h, 3), L, 16)] = 'quad'
    return True
sel(-W / 2, -W / 2, W, 0)
print('camera', cam, 'ranges', rng)
ks = set(cap) | set(out)
ok = 0
for k in sorted(ks, key=lambda k: (k[3], k[0], k[1])):
    a, b = k in cap, k in out
    ok += a and b
    if not (a and b): print('  ', 'captured' if a else '        ', 'model' if b else '     ', k, sorted(cap.get(k, ())))
print('both', ok, 'captured', len(cap), 'model', len(out))
bad = [k for k in out if k in cap and (out[k] == 'near') != ('L0' in cap[k])]
print('LOD-0 program rule (max level, distance <= range[max + 1]):', 'all agree' if not bad else 'disagree at %s' % bad)
print('VP', VP.round(4).tolist())
def clipinfo(k):
    x0, z0, s = k[0], k[1], k[2]
    yr = yrange(x0, z0, s); lo, hi = yr[1], yr[2]
    pts = np.array([[x, y, z, 1] for x in (x0, x0 + s) for y in (lo, hi) for z in (z0, z0 + s)])
    c = pts @ VP.T
    return [(c[:, i] / c[:, 3]).round(2).tolist() for i in range(3)], c[:, 3].round(1).tolist(), (lo, hi)
for k in sorted(out, key=lambda k: (k[3], k[0], k[1])):
    xs, ws, yr = clipinfo(k)
    print('cap' if k in cap else 'xtr', k, 'yr %.1f..%.1f' % yr, 'w', ws[:4], 'x', min(xs[0]), max(xs[0]), 'y', min(xs[1]), max(xs[1]))
if '--near' in sys.argv:
    for k in sorted(out):
        if k[3] == MAXL and k in cap:
            yr = yrange(k[0], k[1], k[2])
            print('  near?', k, sorted(cap[k]), 'd2d %.2f d3d %.2f' % (dist2(k[0], k[1], k[2], yr[1], yr[2], '2d') ** .5, dist2(k[0], k[1], k[2], yr[1], yr[2], '3d') ** .5),
                  'centre %.2f' % np.hypot(k[0] + k[2] / 2 - cam[0], k[1] + k[2] / 2 - cam[2]))
