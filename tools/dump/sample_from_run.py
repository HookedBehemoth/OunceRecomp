"""Describe a captured game run as a zoo sample: the map, the start, the clock, and the camera and sun the game used at
the dumped present. Game-derived output stays local; the description holds numbers and names only.

usage: work/venv/bin/python -I tools/dump/sample_from_run.py <run> [--out games/oot/zoo/samples/<name>.toml]

<run> is a folder of work/oot/runs (or its name) made by
    ounce run oot --headless --name <run> --set fs.overlay=<chiseled boot> --set debug.blockdump=P [debug.drawlog=P
    debug.texdump=P]
with an overlay from tools/dump/make_chisel_overlay.py --route newgame --banc <map> [--start <name>] [--hour H].
The run's log gives the overlay and P. The overlay gives the map (FormalSequence FirstBancParam), the start (Opening
ChangeBanc OverrideTraverseStartPosName) and the clock (OpeningEvent's EventTrigger_SetTime, when --hour patched it).
The blocks give the camera: the main view's camera block is the 0x3500-byte block bound by the most draws
(docs/graphics/blocks-camera.md), the environment the 0x4240-byte one (blocks-environment.md). The frame is
shots/vk_<P>.png (the presented frame at 1280x720); it is copied to <run>/frame.png.

A run with debug.seed (games/oot/patches/determinism.c) also gives its capture-timed inputs: the seed, each eset and
emitter creation (present, seed), each fluid's first update and its update count at P, and the images the frame-start
dump (debug.texdumpprog) copied. With --out they go to <out stem>.timed.tsv, which [capture] timed_inputs names.

The description is TOML: top-level `base`, `start`, `keep`, `hour` as in an actor zoo (games/oot/zoo/*.toml), then
[capture], [camera] and [environment] tables. Matrices are row-major, a row per 4 floats (blocks-camera.md m0).
"""
import argparse, collections, csv, math, os, re, shutil, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
import ainb, evfl, zs, byml, byml_write as B

CAMERA_SIZE, ENV_SIZE = 0x3500, 0x4240


def guestlog_u32(log, suffix):
    """the first u32 of a debug.guestlog item whose expression ends with suffix (`guestlog: <expr> = <address>: <hex
    bytes> | ...`, runtime/texwatch.c), else None"""
    pat = re.compile(r'guestlog: (\S+) = 0x[0-9a-f]+:((?: [0-9a-f]{2}){4})')
    with open(log, errors='replace') as f:
        for line in f:
            if 'guestlog: ' not in line:
                continue
            m = pat.search(line)
            if m and m.group(1).lower().endswith(suffix):
                return struct.unpack('<I', bytes.fromhex(m.group(2).replace(' ', '')))[0]
    return None


def guestlog_bytes(log, expr):
    """the bytes of the debug.guestlog item whose expression is expr, else None"""
    pat = re.compile(r'guestlog: (\S+) = 0x[0-9a-f]+:((?: [0-9a-f]{2})+)')
    with open(log, errors='replace') as f:
        for line in f:
            if 'guestlog: ' not in line:
                continue
            m = pat.search(line)
            if m and m.group(1).lower() == expr:
                return bytes.fromhex(m.group(2).replace(' ', ''))
    return None


def judge_points(log):
    """the display judge's seven reference points (pre-actor.md "The reference points"), from the guestlog items
    [[84eb1888]]+10:64, +50:64 and +90:44 (J+0x10..+0xbb): point k is the copy 2k + bit k of J+0xb8; None for an unset
    point (x 0x7fc00000); None when the run did not log them"""
    parts = [guestlog_bytes(log, '[[84eb1888]]+%x:%d' % (o, n)) for o, n in ((0x10, 64), (0x50, 64), (0x90, 44))]
    if any(p is None for p in parts) or [len(p) for p in parts] != [64, 64, 44]:
        return None
    j = b''.join(parts)   # (J+0x10..)
    bits = struct.unpack_from('<I', j, 0xb8 - 0x10)[0]
    out = []
    for k in range(7):
        o = 0xc * (2 * k + ((bits >> k) & 1))
        if struct.unpack_from('<I', j, o)[0] == 0x7fc00000:
            out.append(None)
        else:
            out.append(list(struct.unpack_from('<3f', j, o)))
    return out


def log_setting(log, key):
    """a `settings: <key> = <value>` line of the run's log (read line by line: logs with a drawlog are large)"""
    pat = re.compile(r'settings: %s = (.*) \(' % re.escape(key))
    with open(log, errors='replace') as f:
        for n, line in enumerate(f):
            m = pat.search(line)
            if m:
                return m.group(1)
            if n > 400:   # (the settings are at the top)
                break
    return None


def ainb_input(path, name):
    if not os.path.exists(path):
        return None
    g = ainb.load(open(path, 'rb').read())
    for n in g['nodes']:
        for ps in n.get('inputs', {}).values():
            for p in ps:
                if p['name'] == name and not p.get('src'):
                    return p['default']
    return None


def overlay_desc(overlay, romfs):
    banc = ainb_input(f'{overlay}/Sequence/FormalSequence.root.ainb', 'FirstBancParam')
    banc = banc.split('/')[-1].split('.')[0] if banc else 'KokiriForest_Child'   # (a new game's own first map)
    start = ainb_input(f'{overlay}/Sequence/Opening.module.ainb', 'OverrideTraverseStartPosName') or ''
    hour = None
    ev = f'{overlay}/Event/EventFlow/OpeningEvent.bfevfl.zs'
    if os.path.exists(ev):
        f = evfl.load(zs.decompress(open(ev, 'rb').read()))
        st = [e for e in f.events if e.get('call', '').endswith('.EventTrigger_SetTime')]
        if st and f.entries.get('Opening_Introduction', {}).get('main') == st[0]['index']:
            hour = '%d:%02d' % (st[0]['params']['TimeHour'][1], st[0]['params']['TimeMin'][1])
    return banc, start, hour


def map_info(romfs, banc):
    """the GameBancParam's world names: EnvSetName, and the WorldParam chain's palette time tables"""
    out = {}
    p = f'{romfs}/Banc/GameBancParam/{banc}.game__banc__GameBancParam.bgyml'
    if not os.path.exists(p):
        return out
    g = B.load(open(p, 'rb').read())
    main = g['Banc']['Main']
    out['banc_folder'], out['banc_file'] = main.split('/')[-2], main.split('/')[-1].split('.')[0]
    out['env_set'] = g.get('EnvSetName', '')
    w = f'{romfs}/WorldMgr/WorldParam/{banc}.game__wm__WorldParam.bgyml'
    chain, merged = [], {}
    while w and os.path.exists(w):
        d = B.load(open(w, 'rb').read())
        chain.append(os.path.basename(w).split('.')[0])
        for k, v in d.items():
            merged.setdefault(k, v)
        par = d.get('$parent')
        w = f"{romfs}/WorldMgr/WorldParam/{par.split('/')[-1].split('.')[0]}.game__wm__WorldParam.bgyml" if par else None
    if chain:
        out['world_param'] = chain
        for k in ('BasePalette_Bluesky', 'BasePalette_Cloudy', 'IsSolarMotion', 'IsExistSunMoon', 'MainLightAzimuth',
                  'MainLightElevation'):
            if k in merged:
                out[k] = merged[k].split('/')[-1].split('.')[0] if isinstance(merged[k], str) else merged[k]
        if 'ConditionEnvTimePalette' in merged:
            out['ConditionEnvTimePalette'] = [{k: v.split('/')[-1].split('.')[0] for k, v in c.items()}
                                              for c in merged['ConditionEnvTimePalette']]
    return out


def blocks(run, size):
    """the block of `size` bound by the most draws: (bytes, number of bindings, distinct addresses)"""
    rows = list(csv.DictReader(open(f'{run}/blockdump.tsv'), delimiter='\t'))
    rows = [r for r in rows if r['type'] == 'u' and int(r['size'], 16) == size]
    if not rows:
        return None, 0, 0
    count = collections.Counter(r['addr'] for r in rows)
    addr, n = count.most_common(1)[0]
    r = next(r for r in rows if r['addr'] == addr)
    with open(f'{run}/blockdump.bin', 'rb') as f:
        f.seek(int(r['bin_off']))
        return f.read(int(r['bin_len'])), n, len(count)


def world_offset_modes(run, romfs, folder, file):
    """per banc actor, how the game split its shapes' world translation (blocks-camera.md, the shape block's world
    offset): 'cell' (c4 +0x40 = 10 trunc(T / 10), the rows the remainder), 'full' (+0x40 = T, the rows' translation 0:
    f_80828170's path), 'zero' (+0x40 = 0). A draw is the actor's when its c4 world translation (rows + offset) is the
    actor's Translate (within 0.01); shapes on a moved bone match no actor and are not counted. {(name, banc Hash):
    Counter}; and per banc actor a Counter of the draws' c4 +0x34 words (the per-model random, blocks-camera.md)"""
    actors = []
    for kind in ('_Static', '_Dynamic'):
        p = f'{romfs}/Banc/{folder}/{file}{kind}.bcett.byml.zs'
        if os.path.exists(p):
            for a in byml.load(zs.decompress(open(p, 'rb').read())).get('Actors', []):
                if 'Gyaml' in a:
                    actors.append(((a['Gyaml'], a.get('Hash', 0)), [float(x) for x in a.get('Translate', [0, 0, 0])]))
    cells = collections.defaultdict(list)
    for key, t in actors:
        cells[tuple(round(x) for x in t)].append((key, t))
    out = collections.defaultdict(collections.Counter)
    f34 = collections.defaultdict(collections.Counter)
    seen = set()
    rows = csv.DictReader(open(f'{run}/blockdump.tsv'), delimiter='\t')
    with open(f'{run}/blockdump.bin', 'rb') as f:
        for r in rows:
            if r['type'] != 'u' or r['stage'] != '0' or r['slot'] != '4' or int(r['size'], 16) != 0x100 or r['addr'] in seen:
                continue
            seen.add(r['addr'])
            f.seek(int(r['bin_off']))
            b = f.read(int(r['bin_len']))
            m = struct.unpack_from('<12f', b, 0)
            rt, o = (m[3], m[7], m[11]), struct.unpack_from('<3f', b, 0x40)
            w = [x + y for x, y in zip(rt, o)]
            hit = [(n, t) for c in [tuple(round(x) + d for x, d in zip(w, (dx, dy, dz))) for dx in (-1, 0, 1)
                                    for dy in (-1, 0, 1) for dz in (-1, 0, 1)]
                   for n, t in cells.get(c, []) if max(abs(x - y) for x, y in zip(t, w)) < 0.01]
            if len({n for n, _ in hit}) != 1:
                continue
            name, t = hit[0]
            f34[name][struct.unpack_from('<f', b, 0x34)[0]] += 1
            if all(x == 0 for x in o):
                mode = 'zero'
            elif all(abs(x - 10 * math.trunc(y / 10)) < 1e-3 for x, y in zip(o, t)):
                mode = 'cell'   # (also a full one whose T is on the 10-unit grid: the two are the same words)
            elif all(x == 0 for x in rt):
                mode = 'full'
            else:
                mode = 'other'
            out[name][mode] += 1
    return out, f34


SCENE_CONTEXT_PROG = '27ee9883e2a20323'   # (the froxel chain's 882, whose u2 is the volume fog's SceneContext)


def scene_context(run):
    """the volume fog's SceneContext as 882 bound it (u slot 2, 0x3a00 bytes), else None"""
    rows = list(csv.DictReader(open(f'{run}/blockdump.tsv'), delimiter='\t'))
    for r in rows:
        if r.get('prog') == SCENE_CONTEXT_PROG and r['type'] == 'u' and r.get('slot') == '2':
            with open(f'{run}/blockdump.bin', 'rb') as f:
                f.seek(int(r['bin_off']))
                return f.read(int(r['bin_len']))
    return None


def vfx_wind(run):
    """the first emitter draw's c14 (NnVfx3EmitterInstanceNativeChannel: VS u slot 14, 0x1d0 bytes), else None"""
    rows = list(csv.DictReader(open(f'{run}/blockdump.tsv'), delimiter='\t'))
    for r in rows:
        if r['stage'] == '0' and r['type'] == 'u' and r.get('slot') == '14' and int(r['size'], 16) == 0x1d0:
            with open(f'{run}/blockdump.bin', 'rb') as f:
                f.seek(int(r['bin_off']))
                return f.read(int(r['bin_len']))
    return None


def fl(b, off, n):
    return list(struct.unpack_from('<%df' % n, b, off))


def fmt(v):
    return repr(float(v)) if not isinstance(v, (list, tuple)) else '[' + ', '.join(fmt(x) for x in v) + ']'


def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def env_words(env):
    """[env_words]: the environment block's run-time words without a traced writer (blocks-environment.md "Recipe: env
    0x2d0..0x7a8, field by field"). The caustics clock is recovered from env 0x4b4 = CausticsDir.y x t / CausticsFrameCycle
    with ModelSceneEnvParam Default's Dir.y 1 and FrameCycle 180"""
    return ['', '[env_words]   # env words the game hands over: run-time state, or writers not traced',
            'caustics_clock = %s   # scene+0xd80: the sum of the frame steps (history); 0x4b4 x 180 in float' % fmt(f32(f32(fl(env, 0x4b4, 1)[0]) * f32(180))),
            'table_2d0 = %s   # 0x2d0..0x34f: the stride-32 table (STOPGAP(env-2d0-table))' % fmt(fl(env, 0x2d0, 32)),
            'wm_a08 = %s   # 0x720..0x76f: W+0xa08, 0x50 bytes (STOPGAP(wm-env-words))' % fmt(fl(env, 0x720, 20)),
            'wm_b7c = %s   # 0x780..0x78c: W+0xb7c.. (STOPGAP(wm-env-words))' % fmt(fl(env, 0x780, 4)),
            'wm_9e0 = %s   # 0x790..0x7ac: W+0x9e0, +0x9f0, +0x9f4, +0x9e4; W+0x9e8, +0x9f8, +0x9fc, +0x9ec (STOPGAP(wm-env-words))'
            % fmt(fl(env, 0x790, 8)),
            'shadow_strength = %s   # 0x4cc: min([scene+0xdc4], [scene+0xdc8]) (STOPGAP(shadow-strength))' % fmt(fl(env, 0x4cc, 1)[0])]


def shadow_table(run, romfs, present):
    """[shadow]: whether the game drew the sun's dynamic depth shadow (the cascades) at the present, read from its mask
    merge's variation (STOPGAP(depth-shadow-gate)); [] when the run has no merge draw or the option is ambiguous"""
    o = mask_merge_options(run, romfs, present)
    if not o or o.get('DYNAMIC_DEPTH_SHADOW_TYPE') is None:
        return []
    on = o['DYNAMIC_DEPTH_SHADOW_TYPE'] != '0'
    return ['', '[shadow]   # the sun shadow\'s run-time gate',
            'dynamic_depth_shadow = %s   # the mask merge\'s DYNAMIC_DEPTH_SHADOW_TYPE %s: the cascades %s (STOPGAP(depth-shadow-gate))'
            % ('true' if on else 'false', o['DYNAMIC_DEPTH_SHADOW_TYPE'], 'drawn' if on else 'not drawn')]


def mask_merge_options(run, romfs, present):
    """the option values of the shadow mask's merge program as the run drew it at the present: the drawlog's FS code key
    looked up among AglShader shadow_pre_pass_merge's variations (shadows.md STOPGAP(depth-shadow-gate)); an option
    whose value differs between the variations that share the key (identical code) is None. None when the present has
    no such draw"""
    import sarc, sharcb
    pack = sarc.unpack(open(f'{romfs}/Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs', 'rb').read())
    s = sharcb.Sharcb(pack['AglShader.sharcb'])
    prog = next(p for p in s.programs if p['name'] == 'shadow_pre_pass_merge')
    keys = {}
    for i in range(prog['first'], prog['last']):
        st = s.stages[i]
        if st['kind'] == 'fragment':
            o = s.variation_options(prog, (i - prog['first']) // prog['width'])
            if st['key'] in keys:
                o = {k: v if keys[st['key']].get(k) == v else None for k, v in o.items()}
            keys[st['key']] = o
    pat = re.compile(r' p%d .*direct: drawlog lr .* codes [0-9a-f]{16}/([0-9a-f]{16})' % present)
    for line in open(f'{run}/log.txt', errors='replace'):
        m = pat.search(line)
        if m and m.group(1) in keys:
            return keys[m.group(1)]
    return None


def tstr(s):
    return '"%s"' % str(s).replace('\\', '\\\\').replace('"', '\\"')


def timed_inputs(log, present):
    """the debug.seed run's lines: (seed, rows of (kind, name, present, value)); seed None when the run had none"""
    seed, rows, fluids = None, [], {}
    pat_seed = re.compile(r'determinism: debug\.seed (0x[0-9a-f]+):')
    pat_eset = re.compile(r'determinism: eset (\S+) created at present (\d+) \(eset 0x[0-9a-f]+, seed (0x[0-9a-f]+)\)')
    pat_emit = re.compile(r'determinism: emitter (\S+) created at present (\d+) \(seed (0x[0-9a-f]+)\)')
    pat_first = re.compile(r'determinism: fluid (0x[0-9a-f]+) first updated at present (\d+)')
    pat_count = re.compile(r'determinism: fluid (0x[0-9a-f]+): (\d+) updates at present (\d+)')
    pat_disp = re.compile(r'direct: texdump: dispatch ([0-9a-f]{16}) at present (\d+) samples (0x[0-9a-f]+) \(id (\d+): .*?image #(\d+)')
    with open(log, errors='replace') as f:
        for line in f:
            if 'determinism:' not in line and 'texdump: dispatch' not in line:
                continue
            m = pat_seed.search(line)
            if m:
                seed = m.group(1)
                continue
            m = pat_eset.search(line) or pat_emit.search(line)
            if m:
                rows.append(('eset' if 'determinism: eset' in line else 'emitter', m.group(1), int(m.group(2)), m.group(3)))
                continue
            m = pat_first.search(line)
            if m:
                fluids.setdefault(m.group(1), 'fluid%d' % len(fluids))
                rows.append(('fluid_first_update', fluids[m.group(1)], int(m.group(2)), ''))
                continue
            m = pat_count.search(line)
            if m and int(m.group(3)) == present:
                rows.append(('fluid_updates', fluids.get(m.group(1), m.group(1)), present, m.group(2)))
                continue
            m = pat_disp.search(line)
            if m:
                rows.append(('frame_start_image', m.group(1), int(m.group(2)), 'img%s.bin (texture id %s)' % (m.group(5), m.group(4))))
    return seed, rows


def model_lod(run):
    """The lodwalk lines (games/oot/patches/diag_trace.c walk_lod) of a run's log: the owner's words and, per model,
    T+0, T+8 and its Q words, as the zoo's [model_lod] takes them; None without them"""
    log = f'{run}/log.txt'
    if not os.path.exists(log):
        return None
    rows, scene, name, exact_scene = {}, None, None, None
    num = lambda t: float(t)
    for line in open(log, errors='replace'):
        if 'lodwalk' not in line:
            continue
        if m := re.search(r'lodwalk: model \S+ (\S+) node', line):
            name = m.group(1)
        elif (m := re.search(r'lodwalk T = \[m\+0x40\] at \S+: (\S+) (\S+) (\S+)', line)) and name:
            rows.setdefault(name, {})['t'] = [num(m.group(1)), num(m.group(3))]
        elif (m := re.search(r'lodwalk:   bits T\+0 (\w+) T\+8 (\w+) S\+0xd84 (\w+) (\w+) (\w+) (\w+) Q\+0x40 (\w+) (\w+) (\w+)', line)) and name:
            f = [struct.unpack('<f', struct.pack('<I', int(x, 16)))[0] for x in m.groups()]
            rows.setdefault(name, {})['bits'] = f   # (exact: replace the 6-digit values below)
            exact_scene = f[2:6]
        elif m := re.search(r'owner as S: w\+0xe20 (\S+) w\+0xe30 (\S+) b\+0xe36 (\S+) f\+0xd84 (\S+) \+0xd88 (\S+) \+0xd8c (\S+) \+0xd90 (\S+)', line):
            g = m.groups()
            scene = [int(g[0], 0), int(g[1], 0), int(g[2], 0)] + [num(x) for x in g[3:]] + [1.0]
        elif (m := re.search(r'\+0x38 (\S+) \+0x3c (\S+) \+0x40 (\S+) \+0x44 (\S+) \+0x48 (\S+); \+0x84 (\S+) \+0x88 (\S+) '
                             r'\+0x87 (\S+) \+0x8b (\S+)', line)) and name:
            g = m.groups()
            b84 = int(g[5], 0) & 0xff
            rows.setdefault(name, {})['q'] = [int(g[0], 0), int(g[1], 0), num(g[2]), num(g[3]), num(g[4]),
                                              b84 - 256 if b84 >= 128 else b84, int(g[7], 0), int(g[6], 0) >> 22 & 1,
                                              int(g[8], 0) & 1, int(g[6], 0) >> 5 & 1]
    for v in rows.values():
        if 'bits' in v and 't' in v and 'q' in v:
            f = v['bits']
            v['q'][2:5] = f[6:9]
    if scene and exact_scene:
        scene[3:7] = exact_scene
    raw = rows
    rows = {k: v['q'] for k, v in rows.items() if 't' in v and 'q' in v}   # (T itself is ours: hr computes it from files)
    exact = all('bits' in v for v in raw.values() if 't' in v and 'q' in v)
    return {'run': run, 'scene': scene, 'rows': rows, 'exact': exact} if rows and scene else None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('run')
    ap.add_argument('--out', help='the description (default: print it)')
    ap.add_argument('--romfs', help="the romfs folder (default: the config's oot dump + /romfs)")
    ap.add_argument('--lod-run', help='the run whose debug.modelwalk lodwalk lines give [model_lod] (default: the run)')
    a = ap.parse_args()
    run = a.run if os.path.isdir(a.run) else os.path.join(ROOT, 'work', 'oot', 'runs', a.run)
    run = os.path.abspath(run)
    if a.romfs:
        romfs = a.romfs
    else:
        sys.path.insert(0, os.path.dirname(HERE))
        import ounce_config
        romfs = os.path.join(ounce_config.dump('oot'), 'romfs')
    log = f'{run}/log.txt'
    overlay = log_setting(log, 'fs.overlay')
    present = log_setting(log, 'debug.blockdump')
    if not overlay or not present:
        sys.exit(f'{log}: no fs.overlay or debug.blockdump setting')
    present = int(present)
    banc, start, hour = overlay_desc(overlay, romfs)
    info = map_info(romfs, banc)

    cam, ncam, naddr = blocks(run, CAMERA_SIZE)
    if cam is None:
        sys.exit(f'{run}: no camera block (0x{CAMERA_SIZE:x}) in blockdump.tsv')
    view = fl(cam, 0x00, 12)
    view_proj = fl(cam, 0x30, 16)
    proj = fl(cam, 0x70, 16)
    inv_view = fl(cam, 0xb0, 12)
    m1 = fl(cam, 0xe0, 16)
    near, far, aspect, t, fovy = m1[0], m1[1], m1[6], m1[13], m1[14]
    size = struct.unpack_from('<2f', cam, 0x120)
    frame_counter = struct.unpack_from('<I', cam, 0x428)[0]
    eye = [inv_view[3], inv_view[7], inv_view[11]]
    right = [inv_view[0], inv_view[4], inv_view[8]]
    up = [inv_view[1], inv_view[5], inv_view[9]]
    forward = [-inv_view[2], -inv_view[6], -inv_view[10]]
    yaw = math.degrees(math.atan2(forward[0], forward[2]))
    pitch = math.degrees(math.asin(max(-1.0, min(1.0, forward[1]))))

    env, nenv, _ = blocks(run, ENV_SIZE)
    sun = fl(env, 0x170, 3) if env is not None else None

    shot = f'{run}/shots/vk_{present:06d}.png'
    frame = None
    if os.path.exists(shot):
        shutil.copyfile(shot, f'{run}/frame.png')
        frame = 'frame.png'
    tex = os.path.isdir(f'{run}/texdump')
    drawlog = log_setting(log, 'debug.drawlog')

    name = os.path.basename(run)
    seed, timed = timed_inputs(log, present)
    flags = ''.join(' --set %s=%s' % (k, v) for k in ('input.fixed_step', 'debug.seed', 'debug.texdumpprog')
                    for v in [log_setting(log, k)] if v)
    L = ['# A zoo sample: the game\'s view of %s, for the zoo to render and compare.' % banc,
         '# Made by tools/dump/sample_from_run.py from work/oot/runs/%s (game-derived files stay there).' % name,
         '# Capture: make_chisel_overlay.py work/overlay/%s --route newgame --banc %s%s%s' % (
             os.path.basename(overlay.rstrip('/')), banc, ' --start ' + start if start else '', ' --hour ' + hour if hour else ''),
         '#          ounce run oot --headless --exclusive --seconds 40 --name %s --set fs.overlay=$PWD/work/overlay/%s'
         % (name, os.path.basename(overlay.rstrip('/'))),
         '#          --set debug.blockdump=%d --set debug.drawlog=%d --set debug.texdump=%d%s' % (present, present, present, flags),
         'base = %s' % tstr(banc),
         'start = %s' % tstr(start),
         'keep = ["*"]']
    if hour:
        L.append('hour = %s   # the clock set as the map loaded (%s); the game\'s clock runs on to the present' % (
            hour.split(':')[0], hour))
    L += ['', '[capture]',
          'run = %s' % tstr(name),
          'present = %d   # the dumped present: blockdump, drawlog%s at it' % (present, ', texdump' if tex else ''),
          'frame = %s   # the presented frame at that present, 1280x720 (the game renders 1920x1080)' % tstr(frame or ''),
          'render_size = [%d, %d]' % (size[0], size[1]),
          'frame_counter = %d   # camera block m15' % frame_counter,
          'camera_bindings = %d   # draws that bound the main camera block (of %d distinct 0x3500 blocks)' % (ncam, naddr)]
    timed_path = None
    if seed and a.out:
        timed_path = os.path.splitext(os.path.abspath(a.out))[0] + '.timed.tsv'
        L.append('seed = %s   # debug.seed: the boot tick, the fluid\'s phase generator, the Vfx3 seeds (MurmurHash3_x86_32 of the names)'
                 % tstr(seed))
        L.append('timed_inputs = %s   # the run\'s creations, fluid update counts and frame-start images (determinism.c)'
                 % tstr(os.path.basename(timed_path)))
    if 'banc_folder' in info:
        L.append('banc_files = %s   # romfs Banc/<folder>/<file>_Static / _Dynamic' % tstr(
            '%s/%s' % (info['banc_folder'], info['banc_file'])))
    if info.get('env_set'):
        L.append('env_set = %s' % tstr(info['env_set']))
    if info.get('world_param'):
        L.append('world_param = [%s]   # the WorldParam chain, own first' % ', '.join(tstr(x) for x in info['world_param']))
    for k in ('BasePalette_Bluesky', 'BasePalette_Cloudy'):
        if k in info:
            L.append('%s = %s' % (k.lower(), tstr(info[k])))
    if 'ConditionEnvTimePalette' in info:
        for c in info['ConditionEnvTimePalette']:
            L.append('# ConditionEnvTimePalette: %s' % ', '.join('%s=%s' % kv for kv in c.items()))
    L += ['', '[camera]   # the main view\'s camera block (gsys_context, c3)',
          'eye = %s' % fmt(eye),
          'forward = %s' % fmt(forward),
          'up = %s' % fmt(up),
          'right = %s' % fmt(right),
          'yaw_deg = %s   # atan2(forward.x, forward.z)' % fmt(yaw),
          'pitch_deg = %s' % fmt(pitch),
          'fovy_deg = %s' % fmt(math.degrees(fovy)),
          'near = %s' % fmt(near),
          'far = %s' % fmt(far),
          'aspect = %s' % fmt(aspect),
          'view = %s   # 3x4, world to view (m0 +0x00)' % fmt(view),
          'inv_view = %s   # 3x4, view to world (m0 +0xb0)' % fmt(inv_view),
          'proj = %s   # 4x4 (m0 +0x70)' % fmt(proj),
          'view_proj = %s   # 4x4 (m0 +0x30)' % fmt(view_proj)]
    L.append('clocks = %s   # c3 m3 (0x140): the four clock phases t_i / P_i (P 600, 3600, 216000, 120), accumulated frame steps (history)'
             % fmt(fl(cam, 0x140, 4)))
    s1 = fl(cam, 0x3a0, 1)[0]
    if s1 > 0:   # (the quality entry +0 as sun_shadow_split_update read it: s1 = focus + 6 at m0 +0x3a0, so focus = s1 - 6,
        # exact in float; history state (shadows.md "Recipe: the focus distance"), a captured state input; 0: no sun shadow)
        L.append('shadow_focus = %s   # c3 +0x3a0 - 6: the sun shadow\'s smoothed focus distance' % fmt(s1 - 6))
    if env is not None:   # (the point the camera follows, above the player: the sun shadow's focus, STOPGAP(shadow-focus))
        L.append('look_at = %s   # env m9 (0x230): the camera\'s look-at point' % fmt(fl(env, 0x230, 3)))
    if sun:
        L += ['', '[environment]   # the environment block (gsys_environment, c6)',
              'sun_travel = %s   # env m5 (0x170): the main light\'s direction of travel' % fmt(sun)]
        ev = fl(env, 0x380, 4)
        if ev[0] > 0 and ev[1] > 0:
            L.append('exposure_value = %s   # -log2(env 0x380): the palette\'s ExposureValue (scene_env_value_get 0x803da5b0, value 0)'
                     % fmt(-math.log2(ev[0])))
            L.append("exposure_value_adapted = %s   # env 0x38c: EV' after the scene's adaptation" % fmt(ev[3]))
        L.append('scene_e20_bits = %s   # env 0x40c / 0x408: [scene+0xe20] bits 40 / 41 (STOPGAP(scene-e20-bits): setters untraced)'
                 % fmt(fl(env, 0x40c, 1) + fl(env, 0x408, 1)))
        # (the world clock in seconds, [env+0xd48]+0x28 (palette-chain.md "Recipe: the time-of-day sun"): a guestlog of it
        # when the run has one (an item ending in +d48]+28), else the overlay's set time: the clock does not move between
        # the set and the present in the HF capture (its sun reproduces at t = 43200 only))
        clock = guestlog_u32(log, '+d48]+28')
        if clock is not None:
            L.append('clock = %d   # [env+0xd48]+0x28 (guestlog): the world clock, seconds' % clock)
        elif hour:
            hh, mm = (int(x) for x in hour.split(':'))
            L.append('clock = %d   # the overlay\'s set time %s in seconds: [env+0xd48]+0x28, the world clock (not guestlogged)'
                     % (hh * 3600 + mm * 60, hour))
        if 'MainLightAzimuth' in info:
            A, E = math.radians(info['MainLightAzimuth']), math.radians(info['MainLightElevation'])
            v = [math.sin(A) * math.cos(E), math.sin(E), math.cos(A) * math.cos(E)]
            n = math.sqrt(sum(x * x for x in v))
            fixed = [-x / n for x in v]
            same = max(abs(x - y) for x, y in zip(fixed, sun)) < 1e-5
            L.append('sun_fixed = %s   # the WorldParam\'s fixed light (palette.h main_light_travel): %s' % (
                'true' if same else 'false', 'the captured m5 is it' if same else 'not it: the time-of-day sun'))
    # (the projection shadow A's run-time state (shadows.md "Recipe: the projection shadows"): item 0's bias
    # translations +0x2c4 / +0x2d4 = BiasTrans + 0.5 + scroll + swing, BiasTrans being the wind scroll T (history), and
    # its weight m6.x = sat(Density) x sat(+0x5c4) (STOPGAP(proj-a-weight)). The translations come from c3 m5 matrix 0
    # with the view undone: world row r = tau_r x (-d) + terms along r and d x r, so tau_r = -(world row r) . d with d =
    # normalize(ViewPos - ViewAt) of item 0's projector, shadowTex_Projector (agl/ProjectorParam/cloud_proj) in every
    # env set)
    cp = byml.load(open(f'{romfs}/agl/ProjectorParam/cloud_proj.agl__ProjectorParam.bgyml', 'rb').read())
    d = [cp['ViewPos'][k] - cp['ViewAt'][k] for k in 'XYZ']
    dl = math.sqrt(sum(x * x for x in d))
    d = [x / dl for x in d]
    m5 = fl(cam, 0x230, 12)
    tau = []
    for r in range(2):
        row = m5[4 * r:4 * r + 3]
        world = [sum(row[k] * view[4 * k + j] for k in range(3)) for j in range(3)]
        tau.append(-sum(world[j] * d[j] for j in range(3)))
    L += ['', '[projection]   # the projection shadow A (gsys_projection0, c3 m5 / m6): run-time state',
          'item0_bias_w = %s   # item 0 +0x2c4 / +0x2d4: BiasTrans (the wind scroll T, history) + 0.5 + scroll + swing' % fmt(tau),
          'weight0 = %s   # c3 m6.x: sat(Density) x sat(item 0 +0x5c4) (STOPGAP(proj-a-weight))' % fmt(fl(cam, 0x290, 1)[0])]
    if env is not None:   # (env 0x23c..0x2ac: blocks-environment.md "Recipe: the player and wind words"; the position is look_at)
        L += ['', '[player_wind]   # env 0x23c..0x2ac, scene_env_procedural_update 0x80494700 (scene = [G+0x1e8])',
              'player_param = %s   # 0x23c: G+0x2a8, a PlayerGameParam word (STOPGAP(player-param-word))' % fmt(fl(env, 0x23c, 1)[0]),
              'b68 = %s   # 0x240..0x25c: [scene+0xb68]+0x2860 (STOPGAP(env-b68-words))' % fmt(fl(env, 0x240, 8)),
              'wind_speed = %s   # 0x260: scene+0xdf8, eased per update (history)' % fmt(fl(env, 0x260, 1)[0]),
              'wind_direction = %s   # 0x264: scene+0xdec (STOPGAP(wind-direction))' % fmt(fl(env, 0x264, 3)),
              'eb4 = %s   # 0x2a0 (0x2a4 = it / 24): scene+0xeb4 (STOPGAP(env-eb4))' % fmt(fl(env, 0x2a0, 1)[0]),
              'wind_clock = %s   # 0x2a8: scene+0xeb8, the sum of speed x step / 120 (history)' % fmt(fl(env, 0x2a8, 1)[0]),
              'g2ac = %s   # 0x2ac: G+0x2ac (STOPGAP(player-g2ac))' % fmt(fl(env, 0x2ac, 1)[0])]
    if env is not None:
        L += env_words(env)
    L += shadow_table(run, romfs, present)
    lod_run = a.lod_run if not a.lod_run or os.path.isdir(a.lod_run) else os.path.join(ROOT, 'work', 'oot', 'runs', a.lod_run)
    lod = model_lod(os.path.abspath(lod_run) if lod_run else run)
    if lod:   # (hr::ModelLod, STOPGAP(lod-table): the instance LOD choice's inputs that are not ours, as the walk logged them)
        L += ['', '[model_lod]   # the instance LOD choice (foliage.md, the spruce crowns): the walk\'s %s (%s)' % (os.path.basename(lod['run']), 'exact bits' if lod['exact'] else '6 digits'),
              'scene = %s   # the owner S: e20, e30, e36, d84, d88, d8c, d90; ModelLodParam MaxLevelDistScale (not walked: 1)'
              % fmt(lod['scene'])]
        # (the Q words without a found writer; +0x40 / +0x44 / +0x48, bits 22 and 24 and the kind 3 are ours, from files)
        L += ['%s = %s   # Q+0x38, +0x3c, b+0x84, +0x87, +0x88 bit 5' % (k, fmt([v[0], v[1], v[5], v[6], v[9]]))
              for k, v in sorted(lod['rows'].items())]
    scx = scene_context(run)
    if scx is not None:   # (the volume fog's run-time state, STOPGAP(fog-state): volume_fog_update 0x80491580 writes these words)
        u = lambda o: struct.unpack_from('<I', scx, o)[0]
        L += ['', '[volume_fog]   # the froxel chain\'s SceneContext (882 u2, 0x3a00): run-time state a still cannot derive',
              'clock = %s   # +0x188: fog+0xc88, the sum of the frame times' % fmt(fl(scx, 0x188, 1)[0]),
              'frame = %d   # +0x1c4: fog+0xc8c, the fog\'s frame counter' % u(0x1c4),
              'wind = %s   # +0x1f0: fog+0x1198, the sum of dt x wind speed x wind direction' % fmt(fl(scx, 0x1f0, 3)),
              'z_power = %s   # +0x18c: fog+0x11a8, the dynamic slice power (or the WorldParam ConstantZPow)'
              % fmt(fl(scx, 0x18c, 1)[0]),
              'z_power_last = %s   # +0x1ac: fog+0x11ac, the previous frame\'s' % fmt(fl(scx, 0x1ac, 1)[0]),
              'height_map_layer = %d   # +0x1ec / 4: the multi-layer height map\'s entry (the player\'s height picks it)'
              % int(fl(scx, 0x1ec, 1)[0] / 4)]
    wind = vfx_wind(run)
    if wind is not None:   # (STOPGAP(vfx-wind): c14 +0x1c0 = [sys+0xea0], from the world manager's wind; not modelled)
        L += ['', '[vfx]   # the Vfx3 system\'s run-time state a still cannot derive',
              'wind = %s   # c14 +0x1c0: [sys+0xea0], the wind f_832c4c40 sets (0x832c7234), the same in every emitter draw'
              % fmt(fl(wind, 0x1c0, 3))]
    points = judge_points(log)
    if points is not None:   # (the pre-actor display judge's reference points: history state, a captured state input)
        L += ['', '[placement]   # the display judge J = [[0x84eb1888]] (pre-actor.md "The reference points"): the points the',
              '# last \'trav\' update judged with, P_k = J+0x10 + 0xc (2k + bit k of J+0xb8); unset ones (x NaN) left out']
        for k, p in enumerate(points):
            if p is not None:
                L.append('point%d = %s' % (k, fmt(p)))
    if 'banc_folder' in info:   # (STOPGAP(world-offset-full), STOPGAP(no-actor-info-row): the zoo takes these per actor)
        inst, _ = world_offset_modes(run, romfs, info['banc_folder'], info['banc_file'])
        if inst:
            L += ['', '[world_offset]   # the split of the draws\' c4 world translation (blocks-camera.md): cell, full or zero',
                  '# (sample_from_run.py world_offset_modes: draws matched to the banc actor at their world translation; per',
                  '# actor when its instances agree, else per instance h<banc Hash>)']
            names = collections.defaultdict(dict)
            for (n, h), c in inst.items():
                names[n][h] = c
            for n in sorted(names):
                per = {h: next(iter(c)) for h, c in names[n].items() if len(c) == 1}
                if len(set(per.values())) == 1 and len(per) == len(names[n]):
                    L.append('%s = %s   # %d instances' % (n, tstr(next(iter(per.values()))), len(per)))
                    continue
                for h in sorted(names[n]):
                    c = names[n][h]
                    if len(c) == 1:
                        L.append('h%016x = %s   # %s' % (h, tstr(next(iter(c))), n))
                    else:
                        L.append('# h%016x (%s): mixed, %s' % (h, n, ', '.join('%s %d' % kv for kv in sorted(c.items()))))
    text = '\n'.join(L) + '\n'
    if a.out:
        os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
        open(a.out, 'w').write(text)
        print(a.out)
        if timed_path:
            with open(timed_path, 'w') as f:
                f.write('# capture-timed inputs of run %s (debug.seed %s): kind, name, present, value\n' % (name, seed))
                f.write('kind\tname\tpresent\tvalue\n')
                for r in timed:
                    f.write('%s\t%s\t%d\t%s\n' % r)
            print(timed_path)
    else:
        sys.stdout.write(text)


if __name__ == '__main__':
    main()
