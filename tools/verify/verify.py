"""The pass verifier: the zoo's frame checked against a game capture step by step, not by the final image.

    work/venv/bin/python -I tools/verify/verify.py targets <run> <zoo out> [--map M] [--all]
    work/venv/bin/python -I tools/verify/verify.py inputs <run> <zoo out> [--top N] [--draws] [--pass N] [--words] [--isolate FILE]

<run> is a folder of work/oot/runs (or its name) captured at the sample's present P with
    --set debug.dump=P --set debug.dumpw=4096 --set debug.dumpraw=1 --set debug.drawlog=P --set debug.blockdump=P
(plus the sample's own settings: its overlay, debug.seed, ...). The renderer then writes dump_P/index.tsv and the
lossless texels of every pass's targets (.f32 / .u32 / .s32: u32 width, u32 height, RGBA32 rows), in submission order;
the drawlog and blockdump name each draw and dispatch by its list's serial and its number in the list (ls, dn).
<zoo out> is the zoo's --out of `--scene <scene> --dump-bloom --trace` (bloom/*.bin: HSTEX1 files; trace.tsv,
trace.bin, trace_names.tsv: every draw and dispatch of the frame, renderer.cpp Trace).

targets: walks tools/verify/targets.json (the zoo's targets in the game's pass order, docs/graphics/pass-manifest.md
"The frame's passes") and compares each zoo target with the game's: per target the max and mean |difference| and the
pixels beyond both formats' rounding. It stops at the first target that diverges (--all: every target).

inputs: aligns the zoo's passes (--trace's) with the game's (list and render-target setting; a job's draws are its
caller's) by size and order, keeping the alignment with the most shared draws; within a pass it matches draws by
vertex and fragment code keys and world position (the shape block c4, within 1 cm; else the game's order). It then
compares the uniform words each stage reads (tools/shaders/cbufreads over the game's shader seed) and the textures
bound. The output is the ranked runs of words the zoo gets wrong (stage, bank, offsets, draws, game vs zoo, the
STOPGAP id from tools/verify/stopgaps.json) and the textures bound differently. --pass N: one zoo pass only.
Words read at a computed offset are compared over the offsets cbufreads bounds for them (lo..hi in steps of its
stride; an index it cannot bound, such as one taken from a texel or an attribute, covers the block from lo to its
end, so such a word may be one the draw never reads). Their offsets print with '*' instead of '+', and a table counts
them per stage and bank.
(The zoo's dispatches are traced without their uniform bytes: their words are not compared.) With the run's
debug.modelwalk cullwalk/, the zoo draws with no game draw at their world are classed by the game's cull of the
instanced placement there (cull_classes); a main-view draw the game's occluder removed is not a mismatch.

--isolate FILE (isolation mode): writes the game's value of every word listed as wrong (with --pass N, that pass's
only), keyed by the zoo draw's trace number. The zoo's `--isolate FILE` (with --trace) then writes them over its own
words in those draws, so the pass runs on the game's inputs and its targets show what the pass itself gets wrong.
Textures are not substituted. Re-running `inputs` on the isolated output lists no wrong word in the isolated draws.
score: the acceptance scoreboard. The game's own output is the target: for each scene of tools/verify/scoreboard.json
with an unprobed reference capture (a run with dump_P), it runs the zoo (`--scene S --dump-bloom --trace`, into
work/zoo/score/<commit>/<scene>; refused while a game process runs) or takes --zoo DIR/<scene>, compares every target
of targets.json in pass order (percent of pixels beyond rounding, mean and max |d|, the first diverging target) and,
for scenes that list crop regions, the region means of the scene target. --write records the entry (commit, reference
runs) in docs/graphics/scoreboard.json and regenerates docs/graphics/scoreboard.md. It prints the delta against the
last recorded entry: per target that moved, before -> after. A change is accepted on that delta (no target worse, or
a worsening explained), not on the zoo's goldens (snapshots of its own output: side-effect checks only).
Only the traced (second) frame is isolated, so the zoo's two-frame check reports the frames differ: expected there.
"""
import argparse, collections, csv, json, os, re, struct, subprocess, sys
import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
RUNS = os.path.join(ROOT, 'work/oot/runs')
SEED = os.path.join(ROOT, 'work/shadercensus/m0/oot.seed')
CBUFREADS = os.path.join(ROOT, 'work/shaders/cbufreads')
CACHE = os.path.join(ROOT, 'work/verify')

# ---- formats: VkFormat -> (channels, decoder kind, rounding per channel: ('rel', ulp) or ('abs', step))
F16, R11, R10, F32 = ('rel', 2.0 ** -10), ('rel', 2.0 ** -6), ('rel', 2.0 ** -5), ('rel', 2.0 ** -20)
U8, U16 = ('abs', 1 / 255), ('abs', 1 / 65535)
FORMATS = {
    9: (1, 'u8', [U8]), 16: (2, 'u8', [U8] * 2), 37: (4, 'u8', [U8] * 4), 44: (4, 'u8', [U8] * 4),
    70: (1, 'u16', [U16]), 76: (1, 'f16', [F16]), 77: (2, 'u16', [U16] * 2), 83: (2, 'f16', [F16] * 2),
    91: (4, 'u16', [U16] * 4), 97: (4, 'f16', [F16] * 4), 100: (1, 'f32', [F32]), 103: (2, 'f32', [F32] * 2),
    109: (4, 'f32', [F32] * 4), 122: (3, 'r11', [R11, R11, R10]), 124: (1, 'u16', [U16]), 126: (1, 'f32', [F32]),
    74: (1, 'u16i', [('abs', 0)]), 81: (2, 'u16i', [('abs', 0)] * 2), 98: (1, 'u32i', [('abs', 0)]),
    13: (1, 'u8i', [('abs', 0)]),
}


def run_dir(run):
    return run if os.path.isdir(run) else os.path.join(RUNS, run)


def r11(v, bits):
    """an unsigned float of 5 exponent bits and `bits` mantissa bits"""
    e = (v >> bits) & 31
    m = (v & ((1 << bits) - 1)).astype(np.float64)
    return np.where(e == 0, m / (1 << bits) * 2.0 ** -14, (1 + m / (1 << bits)) * 2.0 ** (e.astype(np.float64) - 15))


def decode(raw, fmt, w, h):
    """bytes of one image level in its format -> float64 (h, w, channels)"""
    ch, kind, _ = FORMATS[fmt]
    n = w * h
    if kind == 'u8': a = np.frombuffer(raw, np.uint8, n * ch) / 255.0
    elif kind == 'u8i': a = np.frombuffer(raw, np.uint8, n * ch).astype(np.float64)
    elif kind == 'u16': a = np.frombuffer(raw, np.uint16, n * ch) / 65535.0
    elif kind == 'u16i': a = np.frombuffer(raw, np.uint16, n * ch).astype(np.float64)
    elif kind == 'u32i': a = np.frombuffer(raw, np.uint32, n * ch).astype(np.float64)
    elif kind == 'f16': a = np.frombuffer(raw, np.float16, n * ch).astype(np.float64)
    elif kind == 'f32': a = np.frombuffer(raw, np.float32, n * ch).astype(np.float64)
    elif kind == 'r11':
        v = np.frombuffer(raw, np.uint32, n).astype(np.int64)
        a = np.stack([r11(v & 0x7ff, 6), r11((v >> 11) & 0x7ff, 6), r11((v >> 22) & 0x3ff, 5)], -1)
    else: raise ValueError(kind)
    return a.reshape(h, w, ch)


# ---- the game's capture
def game_items(run):
    d = [x for x in os.listdir(run) if x.startswith('dump_')]
    if not d: sys.exit('verify: %s has no dump_<present> (debug.dump)' % run)
    dd = os.path.join(run, d[0])
    rows = list(csv.DictReader(open(os.path.join(dd, 'index.tsv')), delimiter='\t'))
    for r in rows:
        r['dir'] = dd
        for k in ('step', 'image', 'format', 'src_w', 'src_h', 'w', 'h', 'level', 'layer'): r[k] = int(r[k])
    return rows


def game_texels(it):
    """the item's lossless texels: (h, w, channels of its format)"""
    if not it['raw']: sys.exit('verify: %s has no raw texels (debug.dumpraw)' % it['png'])
    if (it['w'], it['h']) != (it['src_w'], it['src_h']): sys.exit('verify: %s is scaled (debug.dumpw:4096)' % it['png'])
    b = open(os.path.join(it['dir'], it['raw']), 'rb').read()
    w, h = struct.unpack_from('<2I', b)
    dt = np.uint32 if it['raw'].endswith('.u32') else np.int32 if it['raw'].endswith('.s32') else np.float32
    a = np.frombuffer(b, dt, w * h * 4, 8).reshape(h, w, 4).astype(np.float64)
    fmt = it['format']
    ch = FORMATS[fmt][0] if fmt in FORMATS else 4
    if it['att'].startswith('d'): ch = 1
    return a[:, :, :ch]


def select(items, sel):
    """targets.json's game selector -> the item (see targets.json's description)"""
    def ok(it):
        return (it['prog'].startswith(sel['prog']) and it['att'] == sel.get('att', 'c0') and
                ('w' not in sel or it['src_w'] == sel['w']) and ('level' not in sel or it['level'] == sel['level']) and
                ('layer' not in sel or it['layer'] == sel['layer']))
    hit = [it for it in items if ok(it)]
    if not hit: return None
    it = hit[-1] if sel.get('pick', 'first') == 'last' else hit[sel.get('nth', 0)] if sel.get('nth', 0) < len(hit) else None
    if it and 'until_prog' in sel:   # (the image's state just before that program's first pass: the last write of it)
        stop = next((x['step'] for x in items if x['prog'].startswith(sel['until_prog']) and x['step'] > it['step']), 1 << 30)
        same = [x for x in items if x['image'] == it['image'] and x['level'] == it['level'] and x['layer'] == it['layer']
                and x['att'] == it['att'] and x['step'] < stop]
        it = same[-1]
    return it


# ---- the zoo's targets (HSTEX1, vk_dump.h texdump layout)
def zoo_target(path, level=0, layer=0):
    b = open(path, 'rb').read()
    if b[:6] != b'HSTEX1': sys.exit('verify: %s is not HSTEX1' % path)
    w = struct.unpack_from('<14I', b, 8)
    fmt, width, height, levels, layers = w[0], w[3], w[4], w[6], w[7]
    off0, size0 = struct.unpack_from('<2Q', b, 80)
    ch = FORMATS[fmt][0]
    bpp = {'u8': 1, 'u8i': 1, 'u16': 2, 'u16i': 2, 'f16': 2, 'f32': 4, 'u32i': 4, 'r11': 4}[FORMATS[fmt][1]]
    bpp = 4 if FORMATS[fmt][1] == 'r11' else bpp * ch
    second = struct.unpack_from('<Q', b, 96)[0] if levels > 1 and len(b) >= 104 else 0
    if levels > 1 and not second:   # (one region of layers, each its levels: the cube's read_cube)
        at = off0
        for ly in range(layers):
            for lv in range(levels):
                lw, lh = max(1, width >> lv), max(1, height >> lv)
                if (ly, lv) == (layer, level): return fmt, decode(b[at:at + lw * lh * bpp], fmt, lw, lh)
                at += lw * lh * bpp
    off, size = struct.unpack_from('<2Q', b, 80 + 16 * level)
    lw, lh = max(1, width >> level), max(1, height >> level)
    return fmt, decode(b[off + layer * lw * lh * bpp: off + (layer + 1) * lw * lh * bpp], fmt, lw, lh)


def rounding(fmt, ch):
    r = FORMATS.get(fmt, (4, '', [F32] * 4))[2]
    return r[min(ch, len(r) - 1)]


def compare(g, gfmt, z, zfmt):
    """per pixel: beyond both formats' rounding in any channel; the max and mean |difference|"""
    ch = min(g.shape[2], z.shape[2])
    g, z = g[:, :, :ch], z[:, :, :ch]
    d = np.abs(g - z)
    tol = np.zeros_like(d)
    for c in range(ch):
        for fmt in (gfmt, zfmt):
            kind, q = rounding(fmt, c)
            tol[:, :, c] += q * np.maximum(np.abs(g[:, :, c]), np.abs(z[:, :, c])) if kind == 'rel' else q
            if kind == 'rel': tol[:, :, c] += 2.0 ** -14 * (q > 2.0 ** -12)   # (the smallest normal half / packed float)
    over = (d > tol).any(axis=2)
    return float(d.max()), float(d.mean()), int(over.sum()), over


def cmd_targets(a):
    run = run_dir(a.run)
    items = game_items(run)
    spec = json.load(open(a.map))
    print('game: %s, %d pass targets; zoo: %s' % (run, len(items), a.zoo))
    first = None
    for t in spec['targets']:
        it = select(items, t.get('game_runs', {}).get(os.path.basename(run.rstrip('/')), t['game']))
        zp = os.path.join(a.zoo, t['zoo'])
        head = '#%-3s %-20s' % (t['row'], t['name'])
        if not it:
            print('%s game: no pass matches %s' % (head, t['game']))
            continue
        if not os.path.exists(zp):
            print('%s zoo: no %s' % (head, t['zoo']))
            continue
        g = game_texels(it)
        zfmt, z = zoo_target(zp, t.get('zoo_level', 0), t.get('zoo_layer', 0))
        if t.get('flip_y'): z = z[::-1]
        where = 'step %d prog %s %s #%d L%d/%d %dx%d f%d' % (it['step'], it['prog'][:8], it['att'], it['image'], it['level'], it['layer'],
                                                              it['src_w'], it['src_h'], it['format'])
        if g.shape[:2] != z.shape[:2]:
            print('%s DIVERGES: size game %dx%d, zoo %dx%d (%s)' % (head, g.shape[1], g.shape[0], z.shape[1], z.shape[0], where))
            first = first or t['name']
            if not a.all: break
            continue
        mx, mean, over, mask = compare(g, it['format'], z, zfmt)
        n = mask.size
        verdict = 'ok' if over == 0 else 'DIVERGES'
        print('%s %-8s max %.4g mean %.4g, %d px of %d beyond rounding (%.2f%%)  [game %s; zoo f%d]' %
              (head, verdict, mx, mean, over, n, 100.0 * over / n, where, zfmt))
        if over:
            ys, xs = np.nonzero(mask)
            print('     first at x %d y %d: game %s zoo %s; mean game %s zoo %s' % (
                xs[0], ys[0], np.round(g[ys[0], xs[0]], 5).tolist(), np.round(z[ys[0], xs[0]], 5).tolist(),
                np.round(g.reshape(-1, g.shape[2]).mean(0), 5).tolist(), np.round(z.reshape(-1, z.shape[2]).mean(0), 5).tolist()))
            first = first or t['name']
            if not a.all: break
    print('first diverging target: %s' % (first or 'none'))


# ---- inputs: the draws
def joined_log(path, prefixes=('direct: drawlog dispatch', 'direct: drawlog')):
    """the drawlog's lines with their continuations (log_long: 1900-byte pieces, '<prefix>+ ' per thread)"""
    rx = re.compile(r'^\[hos [\d.]+ p\d+ ([^\]]+)\] (direct: drawlog(?: dispatch)?)(\+ | )(.*)$')
    cur, out = {}, []
    with open(path, errors='replace') as f:
        for line in f:
            if 'direct: drawlog' not in line and 'direct: verify exec' not in line: continue
            if 'direct: verify exec' in line:
                out.append(line.split('] ', 1)[1].rstrip('\n'))
                continue
            m = rx.match(line.rstrip('\n'))
            if not m: continue
            th, pre, cont, rest = m.groups()
            if cont == '+ ':
                if th in cur: cur[th] = (cur[th][0], cur[th][1] + rest)
            else:
                if th in cur: out.append(cur[th][0] + ' ' + cur[th][1])
                cur[th] = (pre, rest)
    out += [p + ' ' + r for p, r in cur.values()]
    return out


TEX = re.compile(r'tex\[s(\d) type \d+\] c(\d+)\+(0x[0-9a-f]+)(?:\|c\d+\+0x[0-9a-f]+)?=(0x[0-9a-f]+)\(([^;]*);')


def game_draws(run):
    draws = {}
    for l in joined_log(os.path.join(run, 'log.txt')):
        if not l.startswith('direct: drawlog lr'): continue
        m = re.search(r' ls (\d+) dn (\d+)', l)
        p = re.search(r' prog ([0-9a-f]{16}) codes ([0-9a-f]{16})/([0-9a-f]{16})', l)
        if not m or not p: continue
        d = {'ls': int(m.group(1)), 'dn': int(m.group(2)), 'prog': p.group(1), 'vs': p.group(2), 'fs': p.group(3),
             'what': l.split(': ', 1)[1].split(' key ')[0].split(' ls ')[0], 'rt': re.search(r' rt (\d+) (\d+x\d+)', l).groups(),
             'tex': {}}
        for t in TEX.finditer(l):
            st, bank, off, h, desc = t.groups()
            if int(bank) != 2: continue
            name = re.search(r"entries '([^']+)'", desc)
            img = re.search(r'image #(\d+)', desc)
            d['tex'][(int(st), (int(off, 16) - 0x20) // 8)] = name.group(1) if name else ('#' + img.group(1) if img else desc[:40])
        draws[(d['ls'], d['dn'])] = d
    return draws


def game_blocks(run):
    """(ls, dn) -> {(stage, bank): bytes}: the blockdump's uniform buffers ('U', a list's inline updates, before 'u')"""
    rows = csv.DictReader(open(os.path.join(run, 'blockdump.tsv')), delimiter='\t')
    binf = open(os.path.join(run, 'blockdump.bin'), 'rb')
    out = collections.defaultdict(dict)
    for r in rows:
        if 'ls' not in r or not r['ls']: continue
        k = (int(r['ls']), int(r['dn']))
        out[k].setdefault('pass', int(r['pass'], 16))
        if r['type'] not in ('u', 'U'): continue
        sk = (int(r['stage']), int(r['slot']))   # (slot: the bank, c3..)
        if r['type'] == 'u' and sk in out[k]: continue
        binf.seek(int(r['bin_off']))
        out[k][sk] = binf.read(int(r['bin_len']))
    return out


def zoo_trace(out):
    """the zoo's --trace: per draw or dispatch (record order) its stages' code keys, blocks, handles (named)"""
    names = {}
    for line in open(os.path.join(out, 'trace_names.tsv')):
        i, _, n = line.rstrip('\n').partition('\t')
        names[int(i)] = n.split('/')[-1]
    binf = open(os.path.join(out, 'trace.bin'), 'rb')
    draws = {}
    for r in csv.DictReader(open(os.path.join(out, 'trace.tsv')), delimiter='\t'):
        seq = int(r['seq'])
        d = draws.get(seq)
        if d is None:
            d = draws[seq] = {'seq': seq, 'what': r['what'], 'keys': {}, 'blocks': {}, 'tex': {}}
        st = int(r['stage'])
        if r['type'] == 'k': d['keys'][st] = r['key']
        if r['type'] == 'k' and 'pass' not in d: d['pass'], d['target'] = int(r['pass']), r['target']
        elif r['type'] == 'u' and int(r['len']):
            binf.seek(int(r['off']))
            d['blocks'][(st, int(r['slot']))] = binf.read(int(r['len']))
        elif r['type'] == 't':
            h = int(r['value'], 16)
            d['tex'][(st, int(r['slot']))] = names.get(h & 0xfffff, '') or 'zoo:image %d' % (h & 0xfffff)
    for d in draws.values():
        k = d['keys']
        d['codes'] = (k.get(0) or k.get(7) or k.get(5) or '', k.get(1, ''))
        d['world'] = gworld(d['blocks']) if d['what'] else None   # (a model's draw: its shape block; else matched by order)
        d.setdefault('pass', 0), d.setdefault('target', '')
    return [draws[k] for k in sorted(draws)]


def stage_reads(keys):
    """code key -> {'read': {bank: [(offset, bytes)]} of the immediate reads, 'dyn': {bank: [(lo, hi, bytes, stride)]} of the
    reads at computed offsets (cbufreads: offsets lo..hi, hi -1 for no bound, each lo + k stride, stride 0 for lo only)}"""
    os.makedirs(CACHE, exist_ok=True)
    path = os.path.join(CACHE, 'reads.txt')
    if not os.path.exists(path) or os.path.getmtime(path) < os.path.getmtime(CBUFREADS):
        if not os.path.exists(CBUFREADS): sys.exit('verify: build tools/shaders (tools/shaders/build.sh): no %s' % CBUFREADS)
        with open(path + '.tmp', 'w') as f:
            subprocess.run([CBUFREADS, '--seed', SEED], stdout=f, check=False)
        os.replace(path + '.tmp', path)
    want, out, cur = set(keys), {}, None
    with open(path) as f:
        for line in f:
            w = line.split()
            if w[0] == 'stage':
                cur = {'read': collections.defaultdict(list), 'dyn': collections.defaultdict(list)} if w[2] in want else None
                if cur is not None: out[w[2]] = cur
            elif cur is None: continue
            elif w[0] == 'read': cur['read'][int(w[1])].append((int(w[2], 16), int(w[3])))
            elif w[0] == 'dyn' and w[1] != '?':
                cur['dyn'][int(w[1])].append((int(w[2], 16), int(w[3]), int(w[4]), int(w[5])))
    return out


def same_rows(g, z):
    n = 0
    for sk, zb in z.items():
        gbytes = g.get(sk)
        if gbytes is None or not isinstance(gbytes, bytes): continue
        n += sum(gbytes[o:o + 16] == zb[o:o + 16] for o in range(0, min(len(gbytes), len(zb)), 16))
    return n


def gworld(blocks):
    for st in (1, 0):
        b = blocks.get((st, 4))
        if b and len(b) >= 0x4c:
            return np.array(struct.unpack_from('<12f', b, 0)).reshape(3, 4)[:, 3] + np.array(struct.unpack_from('<3f', b, 0x40))
    return None


F32 = np.float32


def game_instances(run):
    """the game's instanced placements at the dump's present and why the main view did not draw them
    (docs/graphics/shadows.md "Recipe: the per-view instance cull"), from debug.modelwalk's instance lines (I, +0x86, the
    translation, the sphere [I+0x28]) and its cullwalk dumps: the cull view list0_view0.bin, its camera record k = 0
    camera_<[view+0x18]>.bin (C: planes +0x08..+0x44, the view rows +0xa8.., near +0x1c8) and instances.tsv (the
    per-view record [I+8] + 0x40 h[view+0]: +8 the mask, +0x10 v.z). Each instance with +0x86 bit 6 gets a class:
    - 'draw bit': +0x86 bit 0 clear (step 2; the view bit [I+0x70] is not dumped, see 'confirmed' below);
    - 'near': r - v.z < near (step 5); 'side plane': r <= max over the 4 planes of n.v - d (step 6), in float32 in
      the recipe's order;
    - 'in view': it passes those. When the game drew it, its visible-list mask has the main bits; when not, only the
      occluder test (step 7) is left, so the class is 'occluder'.
    'confirmed' is set when the record was written in this frame's cull of this camera (its v.z equals the computed one
    within 2^-16): the instance then reached step 4, so its draw and view bits were set. Returns {I: instance} and
    the self-check counts and the names of every model the walk lists (with or without instance lines); None when the
    run has no cullwalk."""
    cw = os.path.join(run, 'cullwalk')
    if not os.path.exists(os.path.join(cw, 'instances.tsv')) or not os.path.exists(os.path.join(cw, 'list0_view0.bin')): return None, None, None
    view = open(os.path.join(cw, 'list0_view0.bin'), 'rb').read()
    cam = open(os.path.join(cw, 'camera_%x.bin' % struct.unpack_from('<Q', view, 0x18)[0]), 'rb').read()
    vbit = struct.unpack_from('<H', view, 0)[0]
    fl = lambda o, n: np.array(struct.unpack_from('<%df' % n, cam, o), F32)
    planes, rows, near = [fl(8 + 16 * i, 4) for i in range(4)], [fl(0xa8 + 16 * i, 4) for i in range(3)], fl(0x1c8, 1)[0]
    rx_m = re.compile(r'modelwalk: list \d+ head \d+ node \d+ model (0x[0-9a-f]+) (\S+):')
    rx_x = re.compile(r'modelwalk:   model (0x[0-9a-f]+) X (0x[0-9a-f]+) instances')
    rx_i = re.compile(r'modelwalk:     instance \d+ I (0x[0-9a-f]+) \+0x86 (0x[0-9a-f]+) t (\S+) (\S+) (\S+) sphere (\S+) (\S+) (\S+) (\S+)')
    names, cur, inst = {}, None, {}
    with open(os.path.join(run, 'log.txt'), errors='replace') as f:
        for line in f:
            if 'modelwalk:' not in line: continue
            m = rx_m.search(line)
            if m: names[m.group(1)] = m.group(2); continue
            m = rx_x.search(line)
            if m: cur = names.get(m.group(1), '?'); continue
            m = rx_i.search(line)
            if m and cur:
                inst[int(m.group(1), 16)] = {'name': cur, 'h86': int(m.group(2), 16), 't': np.array([float(x) for x in m.group(3, 4, 5)]),
                                             's': np.array([float(x) for x in m.group(6, 7, 8, 9)], F32)}
    rec = {}
    for line in open(os.path.join(cw, 'instances.tsv')):
        c = line.rstrip('\n').split('\t')
        if c[0] != 'instance': continue
        I = int(re.search(r' I (0x[0-9a-f]+)', c[4]).group(1), 16)
        r = re.search(r'\| v%d \+8 (\S+) \+0xc \S+ \+0x10 (\S+) ' % vbit, c[4])
        if r and r.group(1) != '0xffffffff': rec[I] = (int(r.group(1), 16), float(r.group(2)))

    def dot(r, s): return F32(F32(F32(F32(r[0] * s[0]) + F32(r[1] * s[1])) + F32(r[2] * s[2])) + r[3])
    check = collections.Counter()
    for I, d in list(inst.items()):
        if not d['h86'] & 0x40:   # (not displayed this frame: step 2 does not cull it and nothing draws it)
            d['class'], d['confirmed'] = 'not displayed', False
            continue
        s = d['s']
        vx, vy, vz = dot(rows[0], s), dot(rows[1], s), dot(rows[2], s)
        side = max(F32(F32(F32(p[0] * vx) + F32(p[1] * vy)) + F32(p[2] * vz)) - p[3] for p in planes)
        d['class'] = ('draw bit' if not d['h86'] & 1 else 'near' if F32(s[3] - vz) < near else 'side plane' if s[3] <= side else 'in view')
        r = rec.get(I)
        d['confirmed'] = r is not None and abs(r[1] - float(vz)) <= 2.0 ** -16 * max(1.0, abs(float(vz)))
        if d['confirmed']:   # (the self-check: a current record with the main bits (3: k = 0) must pass near and the planes)
            check['current records'] += 1
            if r[0] & 3 and d['class'] != 'in view': check['current records contradicting the computed class'] += 1
            d['visible'] = bool(r[0] & 3)
    return inst, check, set(names.values())


def cull_classes(run, gpass, align, nodraw, a):
    """the draw-set differences by the game's cull class. A zoo draw with no game draw at its world is joined to the
    game's instanced placement whose translation is within 1 cm and whose model is the draw's. In the main view's
    passes (the size of the game pass with the most draws), a placement the occluder removed ('occluder') is not a
    mismatch: hr culls occlusion its own way (conservatively), so drawing more than the game there is correct. Every
    other class and every class in the other passes (the cascades keep their bits when the occluder culls the main
    view, recipe step 8) stay mismatches. A draw with no instance at its world is split by what the walk covers: 'no
    instance at its world' (the model has instance lines, none there: the game did not display that placement), 'walk
    model, no instance lines' (a model with one placement: the walk prints it without instance lines), 'terrain, not
    walked' and 'model not in the walk' (the walk lists the pre-actor cull lists' models only: real actors and
    non-instanced models are not in it). All four stay mismatches."""
    inst, check, walked = game_instances(run)
    instanced = {d['name'] for d in inst.values()} if inst else set()
    if inst is None:
        print('cull classes: the run has no cullwalk (debug.modelwalk): not classified')
        return
    gcount = collections.Counter(d['class'] if d['class'] != 'in view' else 'occluder' if d.get('visible') is False else
                                 'in view, drawn' if d.get('visible') else 'in view, record not current' for d in inst.values())
    print('the game\'s instanced placements in the model walk: %d; main view: %s' % (
        len(inst), ', '.join('%s %d' % kv for kv in sorted(gcount.items()))))
    print('   (self-check: %d records current in this cull; %d contradict the computed class)' % (
        check['current records'], check['current records contradicting the computed class']))
    if check['current records contradicting the computed class']:
        sys.exit('verify: the computed near / side-plane test disagrees with the game\'s visible list: the recipe or the dump is wrong')
    main = max(gpass, key=lambda p: len(gpass[p]))[1]
    pos = collections.defaultdict(list)
    for I, d in inst.items(): pos[tuple(np.round(d['t'], 1))].append(d)
    out = collections.Counter()
    per_model = collections.defaultdict(collections.Counter)
    places = collections.defaultdict(set)   # (the placements, each once: a placement's shapes are several draws)
    for zp, z, label in nodraw:
        model = label.split(':')[0]
        hit = None
        for d in pos.get(tuple(np.round(z['world'], 1)), []) or [d for d in inst.values() if float(np.abs(d['t'] - z['world']).max()) <= 0.01]:
            if d['name'] == model and float(np.abs(d['t'] - z['world']).max()) <= 0.01: hit = d; break
        # (no instance at its world: why the walk cannot say more. The walk lists the models of the pre-actor cull lists
        # only; a model with one placement has no instance lines; terrain and real actors' models are not listed)
        if hit is None: cls = ('no instance at its world' if model in instanced else 'walk model, no instance lines' if model in walked
                               else 'terrain, not walked' if model == 'terrain' else 'model not in the walk')
        elif hit['class'] != 'in view': cls = hit['class']
        else: cls = 'occluder' if (hit.get('confirmed') or not hit.get('visible')) else 'in view, record not current'
        where = 'main' if zp[1] == main else 'other'
        accepted = where == 'main' and cls == 'occluder'
        out[(where, cls, accepted)] += 1
        per_model[(where, cls)][model] += 1
        if hit is not None: places[(where, cls)].add(id(hit))
    print('the zoo draws with no game draw at their world, by the game\'s cull class of the placement there (main view: %s passes):' % main)
    for (where, cls, acc), n in sorted(out.items(), key=lambda kv: (kv[0][0], -kv[1])):
        ex = ', '.join('%s x%d' % mc for mc in per_model[(where, cls)].most_common(a.top if a.draws else 3))
        print('   %-5s %-29s %5d draws %4s placements  %s  %s' % (where, cls, n, len(places[(where, cls)]) or '-',
                                                              'accepted (the game occlusion-culled it)' if acc else 'mismatch', ex if a.draws else ex[:90]))
    print('   mismatches left: %d of %d' % (sum(n for k, n in out.items() if not k[2]), sum(out.values())))


def passes(run, zoo):
    """the game's draws and blocks, the zoo's trace, both sides' passes and the alignment of the zoo's passes to the
    game's: (gd, gb, zd, gpass, zpass, align)"""
    gd = game_draws(run)
    gb = game_blocks(run)
    zd = zoo_trace(zoo)
    # (a game pass: its list and render-target setting (blockdump's pass); a job's draws are its caller's (verify exec))
    caller = {}
    for l in joined_log(os.path.join(run, 'log.txt')):
        m = re.match(r'direct: verify exec ls (\d+) rt (\d+) job ls (\d+)', l)
        if m: caller.setdefault(int(m.group(3)), (int(m.group(1)), int(m.group(2))))
    gpass = collections.defaultdict(list)
    for k in sorted(gd):
        d = gd[k]
        pid = caller.get(k[0]) or (k[0], gb.get(k, {}).get('pass', -1))
        d['pass'] = (pid, d['rt'][1])
        gpass[d['pass']].append(k)
    zpass = collections.defaultdict(list)
    for z in zd:
        if z.get('pass'): zpass[(z['pass'], z['target'])].append(z)
    # (the passes aligned: a zoo pass to the game pass of its size sharing the most draws (code keys and world))
    def sig(codes, w): return (codes, None if w is None else tuple(np.round(w, 1)))
    gsig = {p: collections.Counter(sig((gd[k]['vs'], gd[k]['fs']), gworld(gb.get(k, {}))) for k in ks) for p, ks in gpass.items()}
    # (per size, in order on both sides: the alignment keeping both orders with the most shared draws, so the three
    # cascades, which share most draws, pair in order)
    align = {}
    for size in {zp[1] for zp in zpass}:
        zs_ = sorted(zp for zp in zpass if zp[1] == size)
        gs_ = sorted(gp for gp in gpass if gp[1] == size)
        zc = [collections.Counter(sig(z['codes'], z['world']) for z in zpass[zp]) for zp in zs_]
        gcodes = {gp: collections.Counter(c for c, _ in gsig[gp].elements()) for gp in gs_}
        sc = [[sum((c & gsig[gp]).values()) + sum((collections.Counter(k for k, w in c.elements() if w is None) & gcodes[gp]).values())
               for gp in gs_] for c in zc]
        best = [[0] * (len(gs_) + 1) for _ in range(len(zs_) + 1)]
        for i in range(len(zs_) - 1, -1, -1):
            for j in range(len(gs_) - 1, -1, -1):
                best[i][j] = max(best[i + 1][j], best[i][j + 1], best[i + 1][j + 1] + sc[i][j] if sc[i][j] else 0)
        i = j = 0
        while i < len(zs_) and j < len(gs_):
            if sc[i][j] and best[i][j] == best[i + 1][j + 1] + sc[i][j]: align[zs_[i]] = gs_[j]; i += 1; j += 1
            elif best[i][j] == best[i + 1][j]: i += 1
            else: j += 1
        # (a game pass no zoo pass took joins the aligned game pass of the zoo pass sharing the most of its draws: the
        # zoo draws two of the game's passes of one target in one, e.g. HF's water surfaces and the pass after them)
        took = set(align.values())
        for j, gp in enumerate(gs_):
            if gp in took: continue
            best_i = max(range(len(zs_)), key=lambda i: sc[i][j], default=None)
            if best_i is None or not sc[best_i][j] or zs_[best_i] not in align: continue
            into = align[zs_[best_i]]
            gpass[into] = sorted(gpass[into] + gpass.pop(gp))
            for k in gpass[into]: gd[k]['pass'] = into
    return gd, gb, zd, gpass, zpass, align


def cmd_inputs(a):
    run = run_dir(a.run)
    gd, gb, zd, gpass, zpass, align = passes(run, a.zoo)
    stopgaps = json.load(open(os.path.join(HERE, 'stopgaps.json')))['words']
    print('game: %d draws logged, %d with blocks; zoo: %d draws and dispatches traced' % (len(gd), len(gb), len(zd)))
    reads = stage_reads({c for z in zd for c in z['keys'].values()})
    unmatched = collections.Counter()
    nodraw = []   # (the zoo draws with a world and no game draw there: the cull classes below)
    used = set()
    pairs, matched = [], []
    for zp, zs in sorted(zpass.items()):
        gp = align.get(zp)
        by_codes = collections.defaultdict(list)
        for k in gpass.get(gp, []): by_codes[(gd[k]['vs'], gd[k]['fs'])].append(k)
        miss = unmatched if a.zpass is None or a.zpass == zp[0] else collections.Counter()   # (--pass: its draws only)
        for z in zs:
            label = z['what'] or 'prog %s/%s' % (z['codes'][0][:8], z['codes'][1][:8])
            if gp is None:
                miss[(label, 'no game pass of size %s shares a draw' % zp[1])] += 1
                continue
            cands = [k for k in by_codes.get(z['codes'], []) if k not in used]
            if not cands:
                miss[(label, 'no game draw of its programs in the pass')] += 1
                if z['world'] is not None: nodraw.append((zp, z, label))
                continue
            if z['world'] is not None:
                near = []
                for k in cands:
                    p = gworld(gb.get(k, {}))
                    if p is not None and float(np.abs(p - z['world']).max()) <= 0.01: near.append(k)
                if not near:
                    miss[(label, 'no game draw within 1 cm')] += 1
                    nodraw.append((zp, z, label))
                    continue
                # (a model's shapes share its world: the one binding the most same-named textures, then whose blocks
                # agree most (equal 16-byte rows), so two shapes of one program pair with their own)
                score = lambda k: sum(gd[k]['tex'].get(l) == t for l, t in z['tex'].items() if not t.startswith('zoo:'))
                k = max(near, key=lambda k: (score(k), same_rows(gb.get(k, {}), z['blocks'])))
                if any(not t.startswith('zoo:') for t in z['tex'].values()) and not score(k):
                    miss[(label, 'no game draw at its world binds its textures (another shape)')] += 1
                    continue
            else:
                k = cands[0]   # (no world: the next in the game's order)
            used.add(k)
            matched.append(k)
            if a.zpass is None or a.zpass == zp[0]: pairs.append((z, k, label))
    print('passes: zoo %d, game %d, aligned %d' % (len(zpass), len(gpass), len(align)))
    got = collections.Counter(gd[k]['pass'] for k in matched)
    print('game draws matched: %d of %d (the rest: the zoo has no draw of them in the aligned pass)' % (len(matched), len(gd)))
    if a.draws:
        for zp in sorted(zpass):
            gp = align.get(zp)
            print('   zoo pass %3d %-10s %5d draws -> %s' % (zp[0], zp[1], len(zpass[zp]), 'game list %d rt %d: %d of its %d draws matched' % (
                gp[0][0], gp[0][1], got[gp], len(gpass[gp])) if gp else '-'))
        # (the game's side: its passes' draws no zoo draw took, by pass and program)
        zof = {gp: zp for zp, gp in align.items()}
        seen = set(matched)
        print('the game draws not matched, by game pass (its zoo pass, else none of its size shares a draw):')
        for gp in sorted(gpass, key=lambda p: min(gpass[p])):
            left = [k for k in gpass[gp] if k not in seen]
            if not left: continue
            g0 = gd[gpass[gp][0]]
            progs = collections.Counter('%s/%s' % (gd[k]['vs'][:8], gd[k]['fs'][:8]) for k in left)
            print('   game list %d rt %-3d %-10s %4d of %4d   zoo pass %-4s %s' % (
                gp[0][0], gp[0][1], g0['rt'][1], len(left), len(gpass[gp]),
                zof[gp][0] if gp in zof else '-', ', '.join('%s x%d' % pc for pc in progs.most_common(4))))
    print('matched %d zoo draws to game draws (same code keys; the world position within 1 cm, else the game\'s order); '
          '%d not matched' % (len(pairs), sum(unmatched.values())))
    for (l, why), n in unmatched.most_common(a.top if a.draws else 8):
        print('   not matched: %-50s x%-5d %s' % (l[:50], n, why))
    cull_classes(run, gpass, align, nodraw, a)
    words = collections.defaultdict(lambda: {'draws': 0, 'ex': None, 'models': collections.Counter(), 'maxd': -1.0, 'dyn': False})
    dynwords = collections.defaultdict(lambda: {'draws': 0, 'max': 0, 'differ': set()})   # ((stage, bank) -> the computed-offset words)
    texd = collections.defaultdict(lambda: {'draws': 0, 'models': collections.Counter()})
    missing = collections.Counter()
    noise = 0

    def close(gv, zv):   # (float noise: two normal floats within 2^-16 relative, as the zoo's and game's maths round apart)
        gf, zf = struct.unpack('<f', gv)[0], struct.unpack('<f', zv)[0]
        if gf == 0 and zf == 0: return True   # (+0 and -0)
        if not (np.isfinite(gf) and np.isfinite(zf)) or (abs(gf) < 1.2e-38) != (abs(zf) < 1.2e-38): return False
        if abs(gf) < 1.2e-38: return False   # (denormal bit patterns: integers, compared exactly)
        return abs(gf - zf) <= max(abs(gf), abs(zf)) * 2 ** -16
    isolate = collections.defaultdict(list)   # (zoo seq -> [(stage, bank, offset, the game's 4 bytes)], label)
    labels = {}
    for z, k, label in pairs:
        g = gd[k]
        blocks = gb.get(k, {})
        for st, key in z['keys'].items():
            r = reads.get(key)
            if not r:
                missing['no reads for ' + key] += 1
                continue
            gst = 0 if st in (0, 7) else 1 if st == 1 else st
            for bank in set(r['read']) | set(r['dyn']):
                if bank < 3: continue
                gbytes = blocks.get((gst, bank))
                zb = z['blocks'].get((st, bank))
                if gbytes is None and zb is None: continue
                if gbytes is None:
                    missing['game block c%d of stage %d not dumped' % (bank, gst)] += 1
                    continue
                imm = {o for off, wbytes in r['read'].get(bank, ()) for o in range(off & ~3, off + max(4, wbytes), 4)}
                dyn = set()   # (the words read at computed offsets, within the game's block, and not read at an immediate)
                for lo, hi, wbytes, stride in r['dyn'].get(bank, ()):
                    end = len(gbytes) if hi < 0 else min(hi + 1, len(gbytes))
                    for base in (range(lo, end, stride) if stride else (lo,)):
                        dyn.update(o for o in range(base & ~3, base + max(4, wbytes), 4) if o + 4 <= len(gbytes))
                dyn -= imm
                if dyn:
                    d = dynwords[(st, bank)]
                    d['draws'] += 1
                    d['max'] = max(d['max'], len(dyn))
                for o in sorted(imm) + sorted(dyn):
                    gv = gbytes[o:o + 4] if o + 4 <= len(gbytes) else None
                    zv = zb[o:o + 4] if zb is not None and o + 4 <= len(zb) else None
                    if gv == zv or gv is None: continue
                    if zv is not None and close(gv, zv):
                        noise += 1
                        continue
                    if zv is not None:
                        isolate[z['seq']].append((st, bank, o, gv))
                        labels[z['seq']] = z['what']
                    w = words[(st, bank, o, z['codes'][1] if st == 1 else z['codes'][0])]
                    w['dyn'] = o in dyn
                    if w['dyn']: dynwords[(st, bank)]['differ'].add(o)
                    w['draws'] += 1
                    w['models'][label] += 1
                    gf = struct.unpack('<f', gv)[0]
                    zf = struct.unpack('<f', zv)[0] if zv else None
                    dd = abs(gf - zf) if zf is not None and np.isfinite(gf) and np.isfinite(zf) else float('inf')
                    if dd > w['maxd']: w['maxd'], w['ex'] = dd, (gv, zv)
        for loc in set(g['tex']) | set(z['tex']):
            gt, zt = g['tex'].get(loc), z['tex'].get((0 if loc[0] == 0 and 7 in z['keys'] else loc[0], loc[1]))
            if gt is None or zt is None or gt.startswith('#'): continue   # (a render target: the targets pass checks its texels)
            if gt != zt:
                t = texd[(loc, gt, zt)]
                t['draws'] += 1
                t['models'][label] += 1
    if a.isolate:
        with open(a.isolate, 'w') as f:
            f.write('# verify.py inputs --isolate: seq, stage, bank, offset, the game\'s word (hex bytes), the draw\'s label\n')
            for seq in sorted(isolate):
                for st, bank, o, gv in sorted(set(isolate[seq])):
                    f.write('%d\t%d\t%d\t%#x\t%s\t%s\n' % (seq, st, bank, o, gv.hex(), labels[seq] or '-'))
        print('isolate: %d words in %d draws written to %s' % (sum(len(set(v)) for v in isolate.values()), len(isolate), a.isolate))
    for m, n in missing.most_common(6): print('   (%s: %d)' % (m, n))
    if dynwords:
        print('   the words read only at computed offsets (cbufreads\' ranges; an unbounded index covers the block to its end,')
        print('   so a listed word may be one the draw never reads), per stage and bank: draws, words at most per draw, words that differ')
        for (st, bank), d in sorted(dynwords.items()):
            print('     s%d c%-2d %6d draws %6d words %5d differ' % (st, bank, d['draws'], d['max'], len(d['differ'])))
    print('   (%d word reads differ within float noise, 2^-16 relative: not listed)' % noise)

    def fmt(v):
        if v is None: return '(none)'
        return '%-12.6g %08x' % (struct.unpack('<f', v)[0], struct.unpack('<I', v)[0])

    def stopgap(bank, off, label):
        for s in stopgaps:
            if s.get('bank') == bank and int(s['from'], 16) <= off < int(s['to'], 16) and s.get('what', '') in label: return s['id']
        return ''
    # (runs: a stage's words in one bank, at most 0x10 apart, wrong in the same number of draws; the first word's values)
    runs = []
    for (st, bank, o, key), w in sorted(words.items()):
        r = runs[-1] if runs else None
        if a.words or not r or r['k'] != (st, bank, key) or r['draws'] != w['draws'] or o - r['last'] > 0x10 or r['dyn'] != w['dyn']:
            runs.append({'k': (st, bank, key), 'first': o, 'last': o, 'n': 1, 'draws': w['draws'], 'w': w, 'dyn': w['dyn']})
        else: r['last'], r['n'] = o, r['n'] + 1
    runs.sort(key=lambda r: (-r['draws'], -r['n'], r['k'], r['first']))
    print('\nthe uniform words the zoo gets wrong (each read by its stage, per matched draw): %d words in %d runs' % (len(words), len(runs)))
    print('  %-2s %-4s %-15s %-5s %-16s %6s  %-21s  %-21s %-14s %s' % ('st', 'bank', 'offsets', 'words', 'stage key', 'draws', 'game (first)', 'zoo',
                                                                  'stopgap', 'e.g.'))
    for r in runs[:a.top]:
        (st, bank, key), w = r['k'], r['w']
        ex = ', '.join(m for m, _ in w['models'].most_common(2))
        span = ('*' if r['dyn'] else '+') + '0x%x' % r['first'] + ('..0x%x' % r['last'] if r['n'] > 1 else '')
        print('  %-2d c%-3d %-15s %-5d %-16s %6d  %-21s  %-21s %-14s %s' % (st, bank, span, r['n'], key, w['draws'], fmt(w['ex'][0]), fmt(w['ex'][1]),
                                                                        stopgap(bank, r['first'], ex), ex[:80]))
    print('\nthe textures the zoo binds differently: %d' % len(texd))
    for (loc, gt, zt), t in sorted(texd.items(), key=lambda kv: -kv[1]['draws'])[:a.top]:
        print('  s%d L%-2d draws %5d game %-36s zoo %-36s %s' % (loc[0], loc[1], t['draws'], gt[:36], zt[:36],
                                                               ', '.join(m for m, _ in t['models'].most_common(2))[:60]))


def cmd_drawset(a):
    """the game's draw set per zoo pass, for the zoo's --drawset (sample input: hr's own selection and culls are what
    the zoo draws by default). Each zoo pass aligned to a game pass (as inputs aligns them) gets every draw of that game
    pass: its vertex (or mesh) and fragment code keys, its world position (gworld; '-' when its blocks hold none) and
    how the zoo matches it:
    - 'world': a draw of the zoo's trace in that pass has the same keys and a world within 1 cm: the zoo draws one draw
      of those keys at that world;
    - 'keys': no zoo draw is at its world (an instanced draw, whose c4 is its cell's, not a placement's; the terrain,
      whose draws share one world; or a placement the traced zoo did not draw): the zoo draws every draw of those keys
      in the pass;
    - 'once': no world, and no zoo draw of those keys has one (a fullscreen draw): the zoo draws one draw of those keys;
      without a world but with zoo draws that have one (the terrain, whose game draws carry no c4 world): 'keys'.
    --keys writes every draw with a world as 'keys': the first step, a trace without hr's culls in the listed passes,
    from which the second file is made. The zoo's pass numbers are the trace's: make the file from a trace of the same
    scene and switches"""
    run = run_dir(a.run)
    gd, gb, zd, gpass, zpass, align = passes(run, a.zoo)
    n, how = 0, collections.Counter()
    with open(a.out, 'w') as f:
        f.write('# verify.py drawset: zoo pass, its target, the game draw\'s vs and fs keys, its world x y z (- none), the match; '
                'game %s, zoo %s\n' % (run, a.zoo))
        for zp in sorted(zpass):
            gp = align.get(zp)
            if gp is None: continue
            zw = collections.defaultdict(list)
            for z in zpass[zp]:
                if z['world'] is not None: zw[z['codes']].append(z['world'])
            for k in gpass[gp]:
                w = gworld(gb.get(k, {}))
                codes = (gd[k]['vs'], gd[k]['fs'])
                # (no world on the game's side but the zoo's draws of those keys have one (the terrain: its game draws
                # carry no c4 world, and its 28 draws are not the zoo's chunks one for one): 'keys')
                m = (('keys' if codes in zw else 'once') if w is None else 'keys' if a.keys else
                     'world' if any(float(np.abs(w - x).max()) <= 0.01 for x in zw.get(codes, [])) else 'keys')
                how[m] += 1
                f.write('%d\t%s\t%s\t%s\t%s\t%s\n' % (zp[0], zp[1], codes[0], codes[1],
                                                        '-\t-\t-' if w is None else '\t'.join('%.4f' % v for v in w), m))
                n += 1
            print('zoo pass %3d %-10s %5d zoo draws -> game list %d rt %d: %d draws' % (zp[0], zp[1], len(zpass[zp]), gp[0][0], gp[0][1], len(gpass[gp])))
    print('drawset: %d game draws (%s) for %d of %d zoo passes written to %s' % (
        n, ', '.join('%s %d' % kv for kv in sorted(how.items())), sum(zp in align for zp in zpass), len(zpass), a.out))


# ---- score: the scoreboard (the game's output as the target)
SCORE_SPEC = os.path.join(HERE, 'scoreboard.json')
SCORE_JSON = os.path.join(ROOT, 'docs/graphics/scoreboard.json')
SCORE_MD = os.path.join(ROOT, 'docs/graphics/scoreboard.md')


def score_scene(run, zoo, spec):
    """per target in pass order: (name, row, pct beyond rounding, mean |d|, max |d|) or (name, row, why); crop means"""
    items = game_items(run)
    rows = []
    for t in spec['targets']:
        it = select(items, t.get('game_runs', {}).get(os.path.basename(run.rstrip('/')), t['game']))
        zp = os.path.join(zoo, t['zoo'])
        if not it:
            rows.append({'target': t['name'], 'row': t['row'], 'why': 'no game pass'})
            continue
        if not os.path.exists(zp):
            rows.append({'target': t['name'], 'row': t['row'], 'why': 'no zoo target'})
            continue
        g = game_texels(it)
        zfmt, z = zoo_target(zp, t.get('zoo_level', 0), t.get('zoo_layer', 0))
        if t.get('flip_y'): z = z[::-1]
        if g.shape[:2] != z.shape[:2]:
            rows.append({'target': t['name'], 'row': t['row'], 'why': 'size game %dx%d, zoo %dx%d' % (g.shape[1], g.shape[0], z.shape[1], z.shape[0])})
            continue
        mx, mean, over, mask = compare(g, it['format'], z, zfmt)
        # (the tiers: the pixels beyond rounding whose largest channel |d| also exceeds 1e-3 and 1e-2 of a scale. Depth-like targets (a name
        # with "depth" or "cascade") use the scale 1 in the target's own units (cascades: [0, 1] depth; water depths:
        # metres); the others use the game target's range, max - min over its finite texels and channels)
        ch = min(g.shape[2], z.shape[2])
        d = np.abs(g[:, :, :ch] - z[:, :, :ch]).max(axis=2)
        if 'depth' in t['name'] or 'cascade' in t['name']: scale = 1.0
        else:
            fin = g[:, :, :ch][np.isfinite(g[:, :, :ch])]
            scale = float(fin.max() - fin.min()) if fin.size else 1.0
            scale = scale or 1.0
        rows.append({'target': t['name'], 'row': t['row'], 'pct': round(100.0 * over / mask.size, 3),
                     'pct3': round(100.0 * float((mask & (d > 1e-3 * scale)).mean()), 3),
                     'pct2': round(100.0 * float((mask & (d > 1e-2 * scale)).mean()), 3),
                     'scale': float('%.4g' % scale), 'mean': float('%.4g' % mean), 'max': float('%.4g' % mx)})
    return rows


def score_crops(run, zoo, spec, regions):
    t = next(t for t in spec['targets'] if t['name'] == 'scene')
    it = select(game_items(run), t.get('game_runs', {}).get(os.path.basename(run.rstrip('/')), t['game']))
    zp = os.path.join(zoo, t['zoo'])
    if not it or not os.path.exists(zp): return {}
    g = game_texels(it)
    _, z = zoo_target(zp, t.get('zoo_level', 0), t.get('zoo_layer', 0))
    ch = min(g.shape[2], z.shape[2], 3)
    out = {}
    for n, (x0, y0, x1, y1) in regions.items():
        a, b = g[y0:y1, x0:x1, :ch], z[y0:y1, x0:x1, :ch]
        out[n] = {'mean': round(float(np.abs(a - b).mean()), 4), 'game': np.round(a.mean((0, 1)), 3).tolist(), 'zoo': np.round(b.mean((0, 1)), 3).tolist()}
    return out


def score_md(entries, cfg):
    L = ['# Scoreboard', '',
         'The zoo against the game\'s own output, per scene with an unprobed reference capture. Generated by',
         '`tools/verify/verify.py score --write` from `scoreboard.json`; do not edit by hand. A change is accepted on the',
         'delta of this board: no target worse, or a worsening explained. The zoo\'s goldens are snapshots of its own',
         'output and only a side-effect check. See [zoo.md](zoo.md) "Acceptance".', '',
         'Per target: the pixels beyond both formats\' rounding (the first diverging target is the first with any), and of',
         'those the pixels whose largest channel |d| is also above 1e-3 and 1e-2 of the scale. The scale is the game target\'s range',
         '(max - min), except for depth-like targets (`*depth*`, `cascade*`), where it is 1 in the target\'s units.', '']
    e = entries[-1]
    L += ['Latest entry: commit `%s`%s, %s.' % (e['commit'], ' (with uncommitted changes)' if e.get('dirty') else '', e['date']), '']
    lack = [s for s, c in cfg['scenes'].items() if not c.get('run')]
    if lack: L += ['Scenes without a reference capture (side-effect checks only): ' + ', '.join('`%s`' % s for s in lack) + '.', '']
    for scene, r in e['scenes'].items():
        L += ['## %s' % scene, '', 'Reference run `%s`. First diverging target: %s.' % (r['run'], r['first'] or 'none'), '',
              '| Row | Target | Beyond rounding | Above 1e-3 | Above 1e-2 | Scale | Mean abs. diff. | Max abs. diff. |',
              '|---|---|---|---|---|---|---|---|']
        for t in r['targets']:
            if 'why' in t: L.append('| %s | %s | %s | | | | | |' % (t['row'], t['target'], t['why']))
            else:
                tier = lambda k: '%.3f%%' % t[k] if k in t else ''
                L.append('| %s | %s | %.3f%% | %s | %s | %s | %.4g | %.4g |' % (t['row'], t['target'], t['pct'], tier('pct3'), tier('pct2'),
                                                                        '%.4g' % t['scale'] if 'scale' in t else '', t['mean'], t['max']))
        if r.get('crops'):
            L += ['', 'Scene target regions (`work/zoo/crops/status/crops.py` boxes):', '',
                  '| Region | Mean abs. diff. | Game mean | Zoo mean |', '|---|---|---|---|']
            for n, c in r['crops'].items():
                L.append('| %s | %.4f | %s | %s |' % (n, c['mean'], ', '.join('%.3f' % v for v in c['game']), ', '.join('%.3f' % v for v in c['zoo'])))
        L.append('')
    L += ['## History', '', '| Commit | Date | Scene | First diverging | Targets beyond rounding |', '|---|---|---|---|---|']
    for x in entries:
        for scene, r in x['scenes'].items():
            n = sum(1 for t in r['targets'] if t.get('pct', 0) > 0)
            L.append('| `%s`%s | %s | %s | %s | %d |' % (x['commit'], '+' if x.get('dirty') else '', x['date'], scene, r['first'] or 'none', n))
    return '\n'.join(L) + '\n'


def cmd_score(a):
    import datetime
    cfg = json.load(open(SCORE_SPEC))
    spec = json.load(open(os.path.join(HERE, 'targets.json')))
    commit = subprocess.run(['git', '-C', ROOT, 'rev-parse', '--short', 'HEAD'], capture_output=True, text=True).stdout.strip()
    dirty = bool(subprocess.run(['git', '-C', ROOT, 'status', '--porcelain', '--untracked-files=no', '--', 'hr', 'zoo', 'renderer'],
                                capture_output=True, text=True).stdout.strip())
    scenes = a.scenes or [s for s, c in cfg['scenes'].items() if c.get('run')]
    entry = {'commit': commit, 'dirty': dirty, 'date': datetime.date.today().isoformat(), 'scenes': {}}
    for scene in scenes:
        c = cfg['scenes'][scene]
        if not c.get('run'):
            print('%s: no reference capture (%s)' % (scene, c.get('note', '')))
            continue
        zoo = os.path.join(a.zoo, scene) if a.zoo else os.path.join(ROOT, 'work/zoo/score', commit + ('+' if dirty else ''), scene)
        if not a.zoo:
            if subprocess.run(['pgrep', '-x', 'Ocarina of Time'], capture_output=True).returncode == 0:
                sys.exit('score: a game process runs; not running the zoo')
            os.makedirs(zoo, exist_ok=True)
            with open(zoo + '.log', 'w') as log:
                subprocess.run([os.path.join(ROOT, 'build/zoo/zoo/zoo'), '--scene', scene, '--dump-bloom', '--trace', '--out', zoo], cwd=ROOT, stdout=log,
                               stderr=subprocess.STDOUT)
        run = run_dir(c['run'])
        rows = score_scene(run, zoo, spec)
        first = next((t['target'] for t in rows if t.get('pct', 0) > 0 or ('why' in t and t['why'].startswith('size'))), None)
        entry['scenes'][scene] = {'run': c['run'], 'first': first, 'targets': rows,
                                  'crops': score_crops(run, zoo, spec, c['crops']) if c.get('crops') else {}}
    entries = json.load(open(SCORE_JSON))['entries'] if os.path.exists(SCORE_JSON) else []
    prev = entries[-1] if entries else None
    for scene, r in entry['scenes'].items():
        print('== %s (reference %s): first diverging target %s' % (scene, r['run'], r['first'] or 'none'))
        old = {t['target']: t for t in (prev or {}).get('scenes', {}).get(scene, {}).get('targets', [])}
        oc = (prev or {}).get('scenes', {}).get(scene, {}).get('crops', {})
        for t in r['targets']:
            o = old.get(t['target'])
            fmt = lambda x: x.get('why') or '%.3f%% (%s / %s) mean %.4g' % (x['pct'], '%.3f%%' % x['pct3'] if 'pct3' in x else '-',
                                                                         '%.3f%%' % x['pct2'] if 'pct2' in x else '-', x['mean'])
            now = fmt(t)
            if o is None: print('   #%-3s %-20s %s' % (t['row'], t['target'], now)); continue
            was = fmt(o)
            moved = o.get('why') != t.get('why') or any(o.get(k) != t.get(k) for k in ('pct', 'mean'))
            if moved or a.verbose:
                worse = 'pct' in t and 'pct' in o and (t['pct'] > o['pct'] or t['mean'] > o['mean'])
                print('   #%-3s %-20s %s -> %s%s' % (t['row'], t['target'], was, now, '  WORSE' if worse else ''))
        for n, cr in r['crops'].items():
            if n in oc and (oc[n]['mean'] != cr['mean'] or a.verbose):
                print('   crop %-16s %.4f -> %.4f%s' % (n, oc[n]['mean'], cr['mean'], '  WORSE' if cr['mean'] > oc[n]['mean'] else ''))
            elif n not in oc: print('   crop %-16s %.4f' % (n, cr['mean']))
    if a.write:
        entries.append(entry)
        json.dump({'entries': entries}, open(SCORE_JSON, 'w'), indent=1)
        open(SCORE_MD, 'w').write(score_md(entries, cfg))
        print('recorded: %s, %s' % (os.path.relpath(SCORE_JSON, ROOT), os.path.relpath(SCORE_MD, ROOT)))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    t = sub.add_parser('targets')
    t.add_argument('run'), t.add_argument('zoo')
    t.add_argument('--map', default=os.path.join(HERE, 'targets.json'))
    t.add_argument('--all', action='store_true')
    i = sub.add_parser('inputs')
    i.add_argument('run'), i.add_argument('zoo')
    i.add_argument('--top', type=int, default=30)
    i.add_argument('--draws', action='store_true', help='the pass alignment and every unmatched model, not the first 8')
    i.add_argument('--words', action='store_true', help='each word on its own line, not runs')
    i.add_argument('--pass', dest='zpass', type=int, help='only the draws of this zoo pass (its number in --draws)')
    i.add_argument('--isolate', help="write the game's value of each wrong word for the zoo's --isolate (isolation mode)")
    d = sub.add_parser('drawset')
    d.add_argument('run'), d.add_argument('zoo')
    d.add_argument('--out', required=True, help="the file for the zoo's --drawset")
    d.add_argument('--keys', action='store_true', help="every draw with a world matched by its keys (the first step)")
    sc = sub.add_parser('score')
    sc.add_argument('scenes', nargs='*', help='the scenes of scoreboard.json (default: every one with a reference run)')
    sc.add_argument('--zoo', help='take the zoo outputs from DIR/<scene> instead of running the zoo')
    sc.add_argument('--write', action='store_true', help='record the entry in docs/graphics/scoreboard.json / .md')
    sc.add_argument('--verbose', action='store_true', help='every target, not only the ones that moved')
    a = ap.parse_args()
    {'targets': cmd_targets, 'inputs': cmd_inputs, 'drawset': cmd_drawset, 'score': cmd_score}[a.cmd](a)


if __name__ == '__main__':
    main()
