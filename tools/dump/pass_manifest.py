"""The pass manifest: per render pass, the programs drawn and what each expects bound (uniform blocks, storage buffers,
samplers), from the shader archives' own reflection joined with one frame's draw log.

    work/venv/bin/python -I tools/dump/pass_manifest.py reflect <romfs> [--out work/graphics/manifest]
                                                                [--seed <oot.seed> --census <stages.jsonl>]
    work/venv/bin/python -I tools/dump/pass_manifest.py join <run dir> [--out work/graphics/manifest]

reflect: every shading model of romfs/Shader/*.bfsha.zs, the ApplicationPackage SARC's .bfsha and
  Layout2Shader/MergeShader: its blocks (name, type, size, member names and offsets), samplers, storage buffers,
  attributes, and per program its stages' code keys (the renderer's: FNV-1a 64 of the 0xd8 control bytes, then of the
  code area the control section sizes) and its per-stage locations of each resource. Each stage binary is scanned for
  constant buffer reads (LDC, ULDC and the ALU instructions' c[bank][offset] operands): per bank the end of the
  constant-offset reads and whether any read is indexed. Writes <out>/reflect/<archive>__<model>.json and
  <out>/reflect/index.json (code keys -> programs).
  The code keys come from the shader census (tools/shadercensus: the seed's stages are keyed by sha1, its stages.jsonl
  by the same index with the FNV key); stages the census lacks are hashed here (slow, pure Python).
join: <run dir> is a run with debug.drawlog=<present> and debug.pstats=<present> (the same present): pstats.csv gives
  every command of the frame with its list, pass and target and GPU time, log.txt the draw log (the uniform buffers,
  storage buffers and texture words each program read). Groups the commands by (list kind, list lr, pass, target),
  orders the groups by GPU time, labels them with the engine-frame.md pass table where the target's shape says which
  (INFERRED), and writes <out>/manifest.json: per pass the programs, per program its stages' slots (c3..c18) with the
  archive block's name, size and members, the bytes the code reads at constant offsets, and flags where the code reads
  past the block's declared size. Prints a Markdown summary.

Slot convention (checked by the join against the draw log): an archive program's uniform-block location L is the
stage's constant buffer c(3 + L); a storage-buffer location is the index into the driver bank's (c0) storage table.
"""
import argparse
import collections
import csv
import glob
import hashlib
import json
import os
import re
import struct
import sys

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _HERE] + [_HERE]
import bfsha  # noqa: E402

try:
    import numpy as np
except ImportError:   # (the scanner needs numpy: work/venv has it)
    np = None

ROOT = os.path.dirname(os.path.dirname(_HERE))
DEF_OUT = os.path.join(ROOT, 'work', 'graphics', 'manifest')
DEF_SEED = os.path.join(ROOT, 'work', 'shadercensus', 'm0', 'oot.seed')
DEF_CENSUS = os.path.join(ROOT, 'work', 'shadercensus', 'm0', 'census_oot', 'stages.jsonl')
NVN_STAGE = {0: 'vs', 1: 'fs', 2: 'gs', 3: 'tcs', 4: 'tes', 5: 'cs', 6: 'task', 7: 'mesh'}
STAGE_NAME = {0: 'vertex', 1: 'fragment', 2: 'geometry', 3: 'tess_control', 4: 'tess_eval', 5: 'compute', 6: 'task',
              7: 'mesh'}
STAGE_NVN = {v: k for k, v in STAGE_NAME.items()}
WIDTH = {0: 1, 1: 1, 2: 2, 3: 2, 4: 4, 5: 8, 6: 16, 7: 16}

# Who fills each runtime slot today (work/assets/native/uniform-buffers.md sections 1.1-1.3; engine-frame.md). Keyed
# by the archive block name where the archive names it, else by slot.
WRITERS = {
    'gsys_context': 'camera/view block 13,568 B a view (2 copies); bound by f_8008fc00 (c3 VS/FS/mesh/task); written by '
                    'f_806dc520 (+0xf58 memcpy), f_80364ee0 (model-scene job), f_80354ac0, f_80425950; finalised after '
                    'the draws record',
    'gsys_shape': 'shape block 256 B (3x4 world matrix + extras) from the model pools; bound by f_806002e0 (c4), or the '
                  'instanced / occlusion-gated block by f_800715e0 / f_800955a0; written by f_80bd1d00, f_814f2c80, '
                  'f_800a8ae0, f_8051c740, f_81500200, f_800acfa0 (mostly after the bind)',
    'gsys_material': 'material block (bfres material shader params over the archive defaults, 352-976 B) from the model '
                     'pools; bound by f_806002e0 (c5 VS 0x80600930 / FS 0x80600988); mostly constant',
    'gsys_environment': 'environment block 16,960 B a view (lights, fog, sky, time); bound by f_8008fc00 (c6 VS/FS/mesh); '
                        'filled by f_808a3050+0x750 from the binder on first bind a frame',
    'gsys_scene_material': 'small per-view block 240 B; bound by f_8008fc00 (c7 FS 0x80090acc); written by f_814f2c80, '
                           'f_80680730+0x380, f_80075d40',
    'gsys_skeleton': 'skeleton palette (280 x 3x4 = 13,440 B) from the model pools; bound by f_806002e0 (VS c6/c7 '
                     '0x8060112c); written after the bind (animation)',
    'gsys_user0': 'terrain/deformable: model env block 5,024 B; bound by f_80435bc0 (c6-c8)',
    'gsys_user1': 'deformable per-instance block (150-320 B); bound by f_80435bc0 (c7-c9)',
}
SLOT_WRITERS = {
    3: 'c3 in non-archive programs: the 2D/layout inline-updated 64 KB block (f_802609b4, f_802a1978, f_8026a694) or '
       'compute dispatch constants from the 16 MB ring (f_8029f590; f_801102e0 writes)',
    12: 'sky (f_80102024 "SkyInscatter": binds c7/c12/c15)', 15: 'sky (f_80102024)',
    13: 'vfx3 emitter block 528 B (f_8002d440 via f_81256ae8/b08)', 14: 'vfx3 resource block 464 B (f_8002d138)',
}


def u32(b, o): return struct.unpack_from('<I', b, o)[0]


def fnv1a(data, h=0xcbf29ce484222325):
    for x in data: h = ((h ^ x) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h


def stage_bytes(ctl, code):
    """What the renderer keys a stage by: the 0xd8 control bytes and the code area to the control section's end"""
    end = u32(ctl, 0x44)
    return ctl[:0xd8], code[:end] if end <= len(code) else code


def code_key(ctl, code):
    c, a = stage_bytes(ctl, code)
    return fnv1a(a, fnv1a(c))


def sha_key(ctl, code):
    c, a = stage_bytes(ctl, code)
    return int.from_bytes(hashlib.sha1(c + a).digest()[:8], 'little')


def cbuf_usage(ctl, code):
    """Constant buffer reads of one stage binary: {bank: [end of constant-offset reads, indexed reads, reads]}.
    LDC (0xb82: c[bank][Ra + off], Ra = RZ: constant), ULDC (0xab9 constant, 0xabb indexed by URa at 24), and the ALU
    forms RegCbuf (3) / CbufReg (5) of operations 0x00-0x7f and 0x100-0x10f (bank at 54, offset at 38, 4 bytes);
    after third_party/eden/shader_recompiler/frontend/ampere (decode.h, translate/memory.cpp)."""
    ln, st = u32(ctl, 0x38), struct.unpack_from('<H', ctl, 0x56)[0]
    hdr = 0 if st == 5 else 0x80
    n = (min(ln, len(code)) - hdr) // 16
    out = {}
    if n <= 0: return out
    a = np.frombuffer(code, dtype='<u8', count=2 * n, offset=hdr).reshape(-1, 2)
    lo, hi = a[:, 0], a[:, 1]
    op = lo & np.uint64(0xfff)
    form = (op >> np.uint64(9)) & np.uint64(7)
    op9 = op & np.uint64(0x1ff)
    bank = ((lo >> np.uint64(54)) & np.uint64(0x1f)).astype(np.int64)
    off = ((lo >> np.uint64(38)) & np.uint64(0xffff)).astype(np.int64)
    width = np.array([WIDTH[i] for i in range(8)])[((hi >> np.uint64(9)) & np.uint64(7)).astype(np.int64)]
    ldc = op == 0xb82
    ldc_ix = ldc & (((lo >> np.uint64(24)) & np.uint64(0xff)) != 0xff)
    uldc = op == 0xab9
    uldc_ix = (op == 0xabb) & (((lo >> np.uint64(24)) & np.uint64(0x3f)) != 0x3f)
    uldc_c = (op == 0xabb) & ~uldc_ix
    alu = ((form == 3) | (form == 5)) & ((op9 < 0x80) | ((op9 >= 0x100) & (op9 < 0x110))) & \
        (((hi >> np.uint64(27)) & np.uint64(1)) == 0)
    const = (ldc & ~ldc_ix) | uldc | uldc_c
    ends = np.where(const, off + width, np.where(alu, off + 4, 0))
    reads = const | alu
    indexed = ldc_ix | uldc_ix
    for bk in np.unique(bank[reads | indexed]):
        m = bank == bk
        r, ix = reads & m, indexed & m
        out[int(bk)] = [int(ends[r].max()) if r.any() else 0, int(ix.sum()), int(r.sum())]
    return out


class Census:
    """The shader census's stage list: sha1 key (the seed's) -> index -> FNV key (stages.jsonl); and the seed's bytes"""
    def __init__(self, seed, census):
        self.sha_to_fnv, self.fnv_at = {}, {}
        self.seed = seed if seed and os.path.exists(seed) else None
        if not self.seed or not census or not os.path.exists(census): return
        fnv = {}
        rx = re.compile(r'\{"index":(\d+),"nvn_stage":(\d+),"key":"([0-9a-f]+)"')
        for line in open(census):
            m = rx.match(line)
            if m: fnv[int(m.group(1))] = int(m.group(3), 16)
        with open(self.seed, 'rb') as f:
            head = f.read(16)
            assert head[:8] == b'HKSEED01', head[:8]
            _np, ns = struct.unpack_from('<II', head, 8)
            for i in range(ns):
                key, stage, cl, cd = struct.unpack('<QIII', f.read(20))
                if i in fnv:
                    self.sha_to_fnv[key] = fnv[i]
                    self.fnv_at[fnv[i]] = (f.tell(), cl, cd, stage)
                f.seek(cl + cd, 1)

    def stage(self, fnv):
        """(nvn stage, control, code) of a stage by its FNV key, from the seed; None if absent"""
        at = self.fnv_at.get(fnv)
        if not at: return None
        with open(self.seed, 'rb') as f:
            f.seek(at[0])
            ctl = f.read(at[1])
            return at[3], ctl, f.read(at[2])


def archives(romfs):
    out = []
    for p in sorted(glob.glob(os.path.join(romfs, 'Shader', '*.bfsha.zs'))):
        out.append((os.path.basename(p).split('.')[0], p))
    pk = glob.glob(os.path.join(romfs, 'Shader', 'ApplicationPackage*.sarc.zs'))
    if pk:
        import sarc, zs
        d = sarc.unpack(zs.decompress(open(pk[0], 'rb').read()))
        for k in sorted(d):
            if k.endswith('.bfsha'): out.append(('Package' + k.split('.')[0], pk[0] + '::' + k))
    for p in sorted(glob.glob(os.path.join(romfs, 'Layout2Shader', '*.bfsha.zs'))):
        out.append((os.path.basename(p).split('.')[0], p))
    return out


def cmd_reflect(a):
    if np is None: sys.exit('numpy is needed (work/venv/bin/python)')
    census = Census(a.seed, a.census)
    print('census: %d stage keys' % len(census.sha_to_fnv))
    rdir = os.path.join(a.out, 'reflect')
    os.makedirs(rdir, exist_ok=True)
    index = collections.defaultdict(list)   # (fnv key of a stage) -> [archive, model, [program indices]]
    hashed = 0
    for arc_name, path in archives(a.romfs):
        arc = bfsha.load(path)
        for m in arc.models:
            stages = {}   # fnv hex -> {stage, cbuf}
            by_ctl = {}
            programs = []
            refl = m.reflection()
            for i, p in enumerate(m.programs):
                bp = m.bnsh.variation(p['variation_index'])
                keys = {}
                for sname, st in (bp or {}).get('stages', {}).items():
                    ck = (st['ctrl_off'], st['code_off'])
                    if ck not in by_ctl:
                        k = census.sha_to_fnv.get(sha_key(st['ctrl'], st['code']))
                        if k is None:
                            k = code_key(st['ctrl'], st['code'])
                            hashed += 1
                        kh = '%016x' % k
                        by_ctl[ck] = kh
                        if kh not in stages:
                            stages[kh] = {'stage': sname, 'nvn_stage': struct.unpack_from('<H', st['ctrl'], 0x56)[0],
                                          'cbuf': cbuf_usage(st['ctrl'], st['code'])}
                    keys[sname] = by_ctl[ck]
                programs.append({'i': i, 'variation': p['variation_index'], 'stages': keys,
                                 'blocks': p['blocks'], 'samplers': p['samplers'], 'storage': p['storage'],
                                 'images': p['images'], 'attr_bits': p['attr_bits']})
            doc = {'archive': arc_name, 'path': os.path.relpath(path, a.romfs), 'model': m.name, 'columns': m.columns,
                   'counts': {'programs': m.n_programs, 'static_options': m.n_static, 'dynamic_options': m.n_dynamic},
                   'bnsh_reflection': 'absent (each variation\'s reflection record: 0x40 zero bytes, no stage tables)',
                   **refl, 'programs': programs, 'stages': stages}
            fn = '%s__%s.json' % (arc_name, m.name)
            with open(os.path.join(rdir, fn), 'w') as f:
                json.dump(doc, f, separators=(',', ':'))
            for pr in programs:
                for kh in set(pr['stages'].values()):
                    e = index[kh]
                    if not e or e[-1][0] != fn: e.append([fn, []])
                    e[-1][1].append(pr['i'])
            nmem = sum(len(b['members']) for b in refl['blocks'])
            print('%-28s %-32s programs %6d stages %5d blocks %2d (with members %d, %d members) samplers %2d storage %2d'
                  % (arc_name, m.name, len(programs), len(stages), len(refl['blocks']),
                     sum(1 for b in refl['blocks'] if b['members']), nmem, len(refl['samplers']),
                     len(refl['storage_buffers'])), flush=True)
    with open(os.path.join(rdir, 'index.json'), 'w') as f:
        json.dump(index, f, separators=(',', ':'))
    print('stages hashed here (not in the census): %d' % hashed)


# ---- join ----------------------------------------------------------------------------------------------------------

def drawlog_records(log):
    """The draw log's records, long lines put back together (log_long's 'direct: drawlog+ ' pieces, per thread)"""
    cur, out = {}, []
    rx = re.compile(r'^\[hos [\d.]+ p\d+ ([^\]]+)\] direct: (drawlog(?: dispatch)?)(\+ )?(.*)$')
    for line in open(log, errors='replace'):
        if 'direct: drawlog' not in line: continue
        m = rx.match(line.rstrip('\n'))
        if not m: continue
        th, kind, cont, rest = m.groups()
        if cont:
            if th in cur: cur[th][1].append(rest)
            continue
        if not (rest.startswith(' lr ') or rest.startswith('lr ')): continue
        rec = [kind, [rest]]
        cur[th] = rec
        out.append(rec)
    return [(k, ''.join(p)) for k, p in out]


RX_DRAW = re.compile(r'lr (0x[0-9a-f]+) kind (\d+) rt (\d+) (\d+)x(\d+) c0 (-?\d+): ([a-z +]+?) prog ([0-9a-f]{16}) '
                     r'codes ([0-9a-f]{16})/([0-9a-f]{16})')
RX_UBO = re.compile(r' u(\d+)\.(\d+)(?:=([0-9a-f]+))?')
RX_SSBO = re.compile(r' s(\d+)\.(\d+)=(0x[0-9a-f]+)\+(0x[0-9a-f]+)')
RX_TEX = re.compile(r' tex\[s(\d+) type (\d+)\] (?:computed|c(\d+)\+(0x[0-9a-f]+))')


def parse_draw(text):
    m = RX_DRAW.search(text)
    if not m: return None
    head = text[:text.find(' [')] if ' [' in text else text
    return {'lr': m.group(1), 'kind': int(m.group(2)), 'prog': m.group(8), 'codes': (m.group(9), m.group(10)),
            'ubos': [(int(s), int(i)) for s, i, _ in RX_UBO.findall(head[m.end():])],
            'ssbos': [(int(s), int(i), int(z, 16)) for s, i, _a, z in RX_SSBO.findall(text)],
            'tex': [(int(s), int(b), int(o, 16)) for s, _t, b, o in RX_TEX.findall(text) if b]}


def label_all(order, W, H):
    """The engine-frame.md pass of each group (INFERRED from its target's shape, format and GPU order; that table was
    taken at 1536x864, so sizes are compared relative to the frame). Groups no rule fits keep ''. Sets g['label']."""
    full, half, quarter = (W, H), (W // 2, H // 2), (W // 4, H // 4)
    seen = set()
    t_lin = None
    for g in order:
        kind, w, h, fmt, disp = g['kind'], g['w'], g['h'], g['format'], g['dispatch']
        if (w, h) == full and fmt == 100 and kind == 3 and t_lin is None: t_lin = g['t0']
    for g in order:
        kind, w, h, fmt, n, disp = g['kind'], g['w'], g['h'], g['format'], g['targets'], g['dispatch']
        late = t_lin is not None and g['t0'] >= t_lin
        s = ''
        if kind == 4: s = '35 final composite (gate tail)'
        elif g['lr'] == '0x8006d258': s = '34 UI layers #103/#107'
        elif disp: s = 'compute (%s list)' % {2: 'job', 3: 'layer', 5: 'async compute'}.get(kind, 'kind %d' % kind)
        elif kind == 2:
            if w == h and fmt < 0 and w >= 1024: s = '14 sun shadow cascades (jobs)'
            elif (w, h) == full: s = '26/30 transparent and scene layers (jobs)' if late else '8/10 opaque (jobs)'
            elif not w: s = 'jobs with no target recorded (task/mesh draws; their pass is 0 in pstats)'
            elif w == h and w <= 256: s = '4b cube-map capture (jobs)'
        elif (w, h) == (256, 144): s = '1 occlusion-test depth'
        elif (w, h) == (1, 1) and fmt < 0: s = '3 (layer #240: 1x1 depth)'
        elif (w, h) == (256, 256) and fmt == 97: s = '2 GPU culling graphics side / sky LUT'
        elif w == h and w <= 128 and fmt == 122: s = '4 env cubemap prefilter'
        elif not late:
            pass
        elif (w, h) == full and fmt == 100: s = '11 linear depth'
        elif (w, h) == half and fmt == 100: s = '12 HalfNld(Max)'
        elif (w, h) == quarter and fmt in (100, 76, 83, 109): s = '13 quarter-res merge / closest surface'
        elif w == h and fmt < 0 and 900 <= w <= 1400: s = '15 local light shadow'
        elif fmt == 13: s = '23 fluid volume depth'
        elif '18' not in seen and (w, h) == full and fmt == 37: s = '15 local light shadow (colour target)'
        elif '18' not in seen and (w, h) == full and fmt == 122 and '15' in seen: s = '18 deferred lighting / composite'
        elif '21' not in seen and (w, h) == quarter and fmt == 37: s = '19 fog pre-pass depth'
        elif '18' in seen and '21' not in seen and ((w, h) == full or ((w, h) == quarter and fmt == 122)):
            s = '20 skin shading / blur'
        elif '21' not in seen and (w, h) == half and fmt < 0: s = '21 FogPrePass::HalfDepth'
        elif '23' not in seen and (w, h) == half and fmt in (97, -1): s = '22/24 ReducePrePass, FogPrePass After/BeforeWater'
        elif '23' in seen and '32' not in seen and fmt == 122 and w <= quarter[0] and n == 2: s = '32 bloom detect/blur chain'
        elif '32' in seen and fmt == 122 and w < quarter[0]: s = '32 bloom detect/blur chain'
        elif '32' in seen and (w, h) == full and fmt == 122: s = '33 copy colour / AA'
        elif '23' in seen and (w, h) == half and fmt == 122: s = '29/31 half-res colour, DOF'
        elif '23' in seen and '29' not in seen and (w, h) == full and fmt == 122: s = '27/28 composite-side draws'
        elif '29' in seen and (w, h) == full and fmt == 122: s = '30 scene layers (list draws)'
        g['label'] = s
        if s[:2].strip().isdigit(): seen.add(s.split()[0].split('/')[0])


def cmd_join(a):
    run = a.run
    rows = list(csv.DictReader(open(os.path.join(run, 'pstats.csv'))))
    rdir = os.path.join(a.out, 'reflect')
    index = json.load(open(os.path.join(rdir, 'index.json')))
    models = {}

    def model(fn):
        if fn not in models: models[fn] = json.load(open(os.path.join(rdir, fn)))
        return models[fn]

    census = Census(a.seed, a.census)
    scanned = {}

    def stage_cbuf(key):
        """cbuf usage of a stage by its code key: the archive's scan, else the census seed's bytes scanned"""
        if key in scanned: return scanned[key]
        r = None
        for fn, _ in index.get(key, [])[:1]:
            st = model(fn)['stages'].get(key)
            if st: r = {int(k): v for k, v in st['cbuf'].items()}
        if r is None:
            s = census.stage(int(key, 16))
            if s: r = cbuf_usage(s[1], s[2])
        scanned[key] = r
        return r

    def find_program(vs, fs):
        """(model file, program) whose stages are exactly these code keys"""
        for fn, progs in index.get(vs, []):
            cand = set(progs)
            if fs != '0' * 16:
                fsp = dict(index.get(fs, []))
                cand &= set(fsp.get(fn, []))
            if cand:
                md = model(fn)
                # (a depth-only draw: prefer a program without a fragment stage)
                for i in sorted(cand, key=lambda i: fs == '0' * 16 and 'fragment' in md['programs'][i]['stages']):
                    p = md['programs'][i]
                    if vs in p['stages'].values() and (fs == '0' * 16 or fs in p['stages'].values()):
                        return fn, p
        return None, None

    # the draw log: per program key, the slots bound and texture words (first seen)
    draws = collections.defaultdict(list)
    for kind, text in drawlog_records(os.path.join(run, 'log.txt')):
        if kind != 'drawlog': continue
        d = parse_draw(text)
        if d: draws[d['prog']].append(d)

    W = max(int(r['w']) for r in rows if r['kind'] == '4') if any(r['kind'] == '4' for r in rows) else 1920
    H = max(int(r['h']) for r in rows if r['kind'] == '4') if any(r['kind'] == '4' for r in rows) else 1080
    groups = collections.OrderedDict()
    for r in rows:
        disp = r['what'].startswith('dispatch')
        k = (r['kind'], r['lr'], r['pass'], r['w'], r['h'], r['format'], r['targets'], disp)
        g = groups.get(k)
        if not g:
            g = groups[k] = {'kind': int(r['kind']), 'lr': r['lr'], 'pass': r['pass'], 'w': int(r['w']), 'h': int(r['h']),
                             'format': int(r['format']), 'targets': int(r['targets']), 'dispatch': disp, 'commands': 0,
                             't0': float('inf'), 'programs': collections.Counter(), 'codes': {}}
        g['commands'] += 1
        t = float(r['t_begin_ns'])
        if t > 0: g['t0'] = min(g['t0'], t)
        g['programs'][r['key']] += 1
        g['codes'][r['key']] = (r['code0'], r['code1'], r['code2'])
    order = sorted(groups.values(), key=lambda g: g['t0'])
    label_all(order, W, H)

    prog_out = {}
    check = collections.Counter()
    short = []

    def describe_program(key, codes):
        if key in prog_out: return prog_out[key]
        vs, fs = codes[0], codes[1]
        fn, p = find_program(vs, fs)
        md = model(fn) if fn else None
        stages = {}
        for name, ck in (('first', vs), ('fs', fs), ('third', codes[2])):
            if ck == '0' * 16: continue
            stages[name] = {'code': ck, 'cbuf': stage_cbuf(ck)}
            at = census.fnv_at.get(int(ck, 16))
            if at: stages[name]['name'] = STAGE_NAME.get(at[3], name)
        out = {'program': key, 'codes': [c for c in codes if c != '0' * 16], 'archive': None, 'slots': [],
               'storage': [], 'samplers': []}
        dl = draws.get(key, [])
        bound = sorted({u for d in dl for u in d['ubos']})
        out['drawlog_ubos'] = ['%s c%d' % (NVN_STAGE.get(s, s), i) for s, i in bound]
        out['drawn'] = len(dl)
        bound_by = collections.defaultdict(set)   # NVN stage -> slots the draw log shows bound
        for s, i in bound: bound_by[s].add(i)
        if md:
            out['archive'] = {'file': fn, 'archive': md['archive'], 'model': md['model'], 'program': p['i']}
            cols = md['columns']   # (the location tables' columns: the model's stages in NVN order)
            for bi, locs in enumerate(p['blocks']):
                blk = md['blocks'][bi]
                for sn, loc in zip(cols, locs):
                    if loc < 0 or sn not in p['stages']: continue
                    slot = 3 + loc
                    use = (stage_cbuf(p['stages'][sn]) or {}).get(slot)
                    e = {'stage': sn, 'slot': 'c%d' % slot, 'block': blk['name'], 'type': blk['type_name'],
                         'size': blk['size'], 'members': len(blk['members']),
                         'read_end': use[0] if use else 0, 'indexed': bool(use and use[1]),
                         'writer': WRITERS.get(blk['name'], '')}
                    if use and blk['size'] and use[0] > blk['size']:
                        e['flag'] = 'reads %d B at constant offsets, block declares %d' % (use[0], blk['size'])
                        short.append((key, e))
                    out['slots'].append(e)
                    # the convention check: a slot the code reads is one the draw log shows bound
                    if dl and use:
                        check['read and bound' if slot in bound_by[STAGE_NVN[sn]] else 'read, not in the draw log'] += 1
            tex_by = collections.defaultdict(set)   # NVN stage -> c2 offsets of the texture words the draw log read
            for d in dl:
                for s, bk, o in d['tex']:
                    if bk == 2: tex_by[s].add(o)
            for kind, field, name in (('storage', 'storage', 'storage_buffers'), ('samplers', 'samplers', 'samplers')):
                for si, locs in enumerate(p[field]):
                    for sn, loc in zip(cols, locs):
                        if loc < 0 or sn not in p['stages']: continue
                        e = {'stage': sn, 'location': loc, 'name': md[name][si]['name']}
                        if kind == 'samplers':
                            # (the texture handle word: c2 + 0x20 + 8 x location, checked below against the draw log)
                            e['handle'] = 'c2+%#x' % (0x20 + 8 * loc)
                        out[kind].append(e)
            if dl:
                want = {(STAGE_NVN[e['stage']], 0x20 + 8 * e['location']) for e in out['samplers']}
                for s, offs in tex_by.items():
                    for o in offs:
                        check['texture word at a declared sampler' if (s, o) in want else
                              'texture word at no declared sampler'] += 1
                # storage buffers: the draw log's s<stage>.<index> is the archive's location; its bound sizes
                sizes = collections.defaultdict(set)
                for d in dl:
                    for s, i, z in d['ssbos']: sizes[(s, i)].add(z)
                for e in out['storage']:
                    z = sizes.pop((STAGE_NVN[e['stage']], e['location']), None)
                    if z: e['bound_sizes'] = sorted(z)
                    check['storage buffer read and bound' if z else 'storage buffer declared, not read'] += 1
                for (s, i), z in sizes.items():
                    check['storage buffer read, not declared'] += 1
                    out['storage'].append({'stage': STAGE_NAME.get(s, s), 'location': i, 'name': None,
                                           'bound_sizes': sorted(z)})
            # slots the code reads that no archive block names
            named = {(e['stage'], e['slot']) for e in out['slots']}
            for sn, ck in p['stages'].items():
                for bank, use in sorted((stage_cbuf(ck) or {}).items()):
                    if bank >= 3 and (sn, 'c%d' % bank) not in named:
                        out['slots'].append({'stage': sn, 'slot': 'c%d' % bank, 'block': None, 'read_end': use[0],
                                             'indexed': bool(use[1]), 'writer': SLOT_WRITERS.get(bank, '')})
                        check['read, no archive block'] += 1
        else:
            for sn, st in stages.items():
                for bank, use in sorted((st['cbuf'] or {}).items()):
                    if bank >= 3:
                        out['slots'].append({'stage': st.get('name', sn), 'slot': 'c%d' % bank, 'block': None,
                                             'read_end': use[0], 'indexed': bool(use[1]),
                                             'writer': SLOT_WRITERS.get(bank, '')})
            if not any(st['cbuf'] is not None for st in stages.values()):
                out['unscanned'] = True
        if dl:
            out['drawlog_ssbos'] = sorted({'%s s%d (%#x B)' % (NVN_STAGE.get(s, s), i, z) for s, i, z in
                                           (x for d in dl for x in d['ssbos'])})
            out['drawlog_tex'] = sorted({'%s c%d+%#x' % (NVN_STAGE.get(s, s), b, o) for s, b, o in
                                         (x for d in dl for x in d['tex'])})
        prog_out[key] = out
        return out

    passes = []
    for g in order:
        progs = []
        for key, n in g['programs'].most_common():
            d = describe_program(key, g['codes'][key])
            progs.append({'program': key, 'commands': n})
        passes.append({k: g[k] for k in ('label', 'kind', 'lr', 'pass', 'w', 'h', 'format', 'targets', 'dispatch',
                                         'commands')} | {'programs': progs})
    doc = {'run': os.path.relpath(run, ROOT), 'frame': [W, H], 'passes': passes, 'programs': prog_out,
           'slot_check': dict(check),
           'reads_past_declared_size': [{'program': k, **e} for k, e in short]}
    os.makedirs(a.out, exist_ok=True)
    with open(os.path.join(a.out, 'manifest.json'), 'w') as f:
        json.dump(doc, f, indent=1)
    summary(doc)


def summary(doc):
    progs = doc['programs']
    arch = sum(1 for p in progs.values() if p['archive'])
    print('frame %dx%d: %d groups, %d programs (%d from an archive, %d not), draws logged for %d' % (
        doc['frame'][0], doc['frame'][1], len(doc['passes']), len(progs), arch, len(progs) - arch,
        sum(1 for p in progs.values() if p.get('drawn'))))
    print('slot convention c(3+location) against the draw log:', doc['slot_check'])
    by = collections.OrderedDict()
    for ps in doc['passes']:
        lab = ps['label'] or '(unlabelled) kind %d lr %s pass %s %dx%d fmt %d' % (
            ps['kind'], ps['lr'], ps['pass'], ps['w'], ps['h'], ps['format'])
        e = by.setdefault(lab, {'commands': 0, 'programs': set(), 'groups': 0})
        e['commands'] += ps['commands']
        e['groups'] += 1
        e['programs'] |= {p['program'] for p in ps['programs']}
    print('\n| pass | groups | commands | programs | archive programs | blocks (slot: name size) |')
    print('|---|---|---|---|---|---|')
    for lab, e in by.items():
        blocks = collections.Counter()
        for k in e['programs']:
            for s in progs[k]['slots']:
                blocks['%s %s %s' % (s['slot'], s['block'] or '?', s.get('size', ''))] += 1
        print('| %s | %d | %d | %d | %d | %s |' % (lab, e['groups'], e['commands'], len(e['programs']),
                                                  sum(1 for k in e['programs'] if progs[k]['archive']),
                                                  ', '.join(sorted(b.strip() for b in blocks))))
    print('\nreads past the declared block size:', len(doc['reads_past_declared_size']))
    for e in doc['reads_past_declared_size'][:40]:
        print('  %s %s %s %s: %s' % (e['program'], e['stage'], e['slot'], e['block'], e['flag']))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    sub = ap.add_subparsers(dest='cmd', required=True)
    r = sub.add_parser('reflect')
    r.add_argument('romfs')
    j = sub.add_parser('join')
    j.add_argument('run')
    for p in (r, j):
        p.add_argument('--out', default=DEF_OUT)
        p.add_argument('--seed', default=DEF_SEED)
        p.add_argument('--census', default=DEF_CENSUS)
    a = ap.parse_args()
    (cmd_reflect if a.cmd == 'reflect' else cmd_join)(a)


if __name__ == '__main__':
    main()
