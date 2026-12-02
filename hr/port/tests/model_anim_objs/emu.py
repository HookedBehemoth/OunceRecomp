# Runs nn::g3d's animation objects under unicorn. Skeletal: bind (0x814f46d0, 0x814f4740, 0x814f4ea0, with 0x814f44a0).
# Material: bind (0x814fd300, 0x814fd880, 0x814fdac0, with 0x814fd5a0 and the name search 0x814ff740), calculate 0x814fdf40
# with its curves' loops, apply 0x814fe160 (0x814fe2e0, 0x814fe520). Bone visibility: bind (0x814fca70, 0x814fcd00,
# 0x814fcd20, with 0x814fcae0), clear 0x814fccd0, calculate 0x814fd080, apply 0x814fd220. All with the bind table
# (0x814fba40, 0x814fbbc0). The curves run (0x80382f90, 0x814ee4a0; tests anim_curve_int, anim_curve_float). Stubs that log:
# the model's callbacks. The skeletal start pose runs (0x814f2e00, 0x80753fd0).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_anim_objs/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests'); sys.path.insert(0, 'hr/port/tests/anim_curve_float')
from arena import *
import curves as anim_curves

def fn(a, n): return (a, a + 4 * n)
emu = Emu((fn(0x814f44a0, 135), fn(0x814f46d0, 28), fn(0x814f4740, 29), fn(0x814f4ea0, 54), fn(0x814fba40, 96), fn(0x814fbbc0, 30),
           fn(0x814fca70, 21), fn(0x814fcae0, 120), fn(0x814fcd00, 4), fn(0x814fcd20, 47), fn(0x814fccd0, 9), fn(0x814fd080, 98), fn(0x814fd220, 48),
           fn(0x814fd300, 158), fn(0x814fd5a0, 172), fn(0x814fd880, 134), fn(0x814ff740, 104), fn(0x814fdac0, 281), fn(0x814fdf40, 132),
           fn(0x814fe160, 90), fn(0x814fe2e0, 140), fn(0x814fe520, 99), fn(0x814ecc20, 24), fn(0x814ecbd0, 19), fn(0x814ecb00, 51),
           fn(0x814eca20, 48), fn(0x814ec8e0, 74), fn(0x814ec7a0, 72)),
          code=(fn(0x814ee4a0, 72), (0x80382f90, 0x8038308c), (0x814ed040, 0x814edc10), (0x814ef080, 0x814efd18), fn(0x814efd20, 72),
                (0x814efe40, 0x814f0100), fn(0x814f2e00, 62), fn(0x80753fd0, 75)))
X = emu.x
def text(a):
    b = b''
    while emu.uc.mem_read(a + len(b), 1) != b'\0': b += bytes(emu.uc.mem_read(a + len(b), 1))
    return b
emu.on(0x83c61ee0, lambda: len(text(X(0))))
def cmp(a, b): return 0 if a == b else (1 if a > b else 0xffffffffffffffff)
emu.on(0x83c61f00, lambda: cmp(bytes(emu.uc.mem_read(X(0), X(2))), bytes(emu.uc.mem_read(X(1), X(2)))) if X(2) else 0)
emu.on(0x83c62500, lambda: cmp(text(X(0))[:X(2)], text(X(1))[:X(2)]))
BONE = emu.stub(lambda: emu.log(4, X(0), X(1) & 0xffffffff))
MAT = emu.stub(lambda: emu.log(5, X(0), X(1) & 0xffffffff))
TEX = emu.stub(lambda: emu.log(6, X(0), X(1) & 0xffffffff))

def put(b, at, fmt, *v): struct.pack_into('<' + fmt, b, at, *v)
def bit(k, i): return (k[len(k) - 1 - (i >> 3)] >> (i & 7)) & 1 if i >> 3 < len(k) else 0
def string(k): return emu.new(struct.pack('<H', len(k)) + k + b'\0')
def dic(keys):
    e = [[-1, 0, 0, b'']]
    def descend(k, limit):
        p, c, side = 0, e[0][1], 0
        while e[p][0] < e[c][0] < limit: p, side, c = c, bit(k, e[c][0]), e[c][1 + bit(k, e[c][0])]
        return p, side, c
    for k in keys:
        o = e[descend(k, 1 << 30)[2]][3]; b = 0
        while bit(k, b) == bit(o, b): b += 1
        p, side, c = descend(k, b)
        n = len(e); e.append([b] + ([c, n] if bit(k, b) else [n, c]) + [k]); e[p][1 + side] = n
    d = emu.alloc(8 + 16 * len(e))
    for i, (r, l, h, k) in enumerate(e): emu.put(d + 8 + 16 * i, 'iHHQ', r, l, h, string(k))
    emu.put(d, 'Ii', 0, len(keys)); return d
NAMES = [b'Root', b'Arm_L', b'Arm_R', b'Arm', b'Hand_L', b'a', b'b', b'_a0', b'_n0', b'_s0', b'Mt_Body', b'Mt_Eye', b'Mt_Eye2', b'color', b'L', b'_L', b'xArm_L']
def names(rng, n): return rng.sample(NAMES, n)
def maybe_dic(rng, keys): return dic(keys) if rng.random() < 0.95 else 0
def skeleton(rng, can_null):
    n = rng.choice([1, 2, 5, 9, 14]); keys = names(rng, n)
    s = emu.rnd(0x40); put(s, 8, 'Q', maybe_dic(rng, keys) if can_null else dic(keys)); put(s, 0x38, 'H', n); put(s, 0x10, 'Q', emu.new(emu.rnd(0x58 * n)))
    return emu.new(s), n
def file_bind(rng, n, targets): return emu.new(struct.pack('<%dH' % (n + 1), *[rng.choice([0x7fff, 0xffff] + list(range(targets)) * 2) for _ in range(n + 1)]))
def base(rng, size, count, targets, curves):
    """an object, its table and its curves' places"""
    b = emu.rnd(size)
    cap = rng.choice([0, curves, curves, curves, max(0, curves - 1)])
    frame = rng.choice([0.0, 5.0, 7.25])
    put(b, 0x10, 'f', frame)
    put(b, 0x30, 'QiifI', emu.new(emu.rnd(0x20 * curves + 4)), cap, curves, rng.choice([5.0, float('inf')]), 0)
    put(b, 0x58, 'QBBHHH', emu.new(emu.rnd(4 * max(count, targets) + 4)), rng.randrange(2), 0, max(count, targets), count, rng.getrandbits(16))
    return b
def table(rng, obj, count, targets, always=False):
    """bound as after a bind, some held still"""
    t = emu.u64(obj + 0x58)
    w = [0xffffffff] * max(count, targets, 1)
    used = list(range(targets)); rng.shuffle(used)
    for i in range(count):
        if not used or (rng.random() < 0.15 and not always): continue
        k = used.pop(); w[i] = w[i] & 0x3fff8000 | k; w[k] = w[k] & 0xc0007fff | i << 15
        w[i] |= rng.choice([0, 0, 0, 0x40000000, 0x80000000])
    emu.put(t, '%dI' % len(w), *w)
def curves_of(rng, integers, offsets):
    """curves, each an integer one or not; the span of frames they cover"""
    b, lo, hi = bytearray(), 0, 1
    for integer in integers:
        c, start, end = anim_curves.make(emu, rng, integer, offsets())
        b += c; lo, hi = min(lo, start), max(hi, end)
    spans.append((lo, hi))
    return emu.new(bytes(b) + bytes(4))
spans = []
def calculate(rng, out, kind, func, obj):
    """at a few frames, the curves' places kept"""
    lo, hi = min([s[0] for s in spans] + [0]), max([s[1] for s in spans] + [1])
    emu.put(obj + 0x40, 'f', float('inf'))
    if emu.u32(obj + 0x38) >= emu.u32(obj + 0x3c):
        for i in range(emu.u32(obj + 0x3c)): emu.put(emu.u64(obj + 0x30) + 0x20 * i, 'fffffffI', float('inf'), 0, 0, 0, 0, 0, 0, 0)
    def frame():
        emu.put(obj + 0x10, 'f', f32(rng.choice([rng.uniform(lo, hi), rng.uniform(lo, hi), rng.uniform(2 * lo - hi, 2 * hi - lo), float(rng.randrange(int(lo), int(hi) + 1))])))
    frame()
    if rng.random() < 0.6:       # (kept from an earlier frame)
        import io
        emu.run(io.BytesIO(), kind, func, (obj,)); frame()
    if rng.random() < 0.1: emu.put(obj + 0x10, 'I', emu.u32(obj + 0x40))   # (the frame is calculated already)
    emu.run(out, kind, func, (obj,))

def skeletal(rng, out):
    skel, bones = skeleton(rng, True); n = rng.choice([0, 1, 3, 8])
    anims = bytearray()
    for _ in range(n or 1): b = emu.rnd(0x38); put(b, 0, 'Q', string(rng.choice(NAMES))); put(b, 0x10, 'Q', emu.new(emu.rnd(0x30))); anims += b
    f = emu.rnd(0x60); put(f, 0x20, 'Q', file_bind(rng, n, bones)); f = emu.new(f)
    b = base(rng, 0x90, n, bones, rng.choice([0, 1, 4])); put(b, 0x68, 'QQ', f, emu.new(anims)); put(b, 0x48, 'Q', emu.new(emu.rnd(0x30 * n + 0x30))); obj = emu.new(b); emu.put(obj + 8, 'Q', obj + 0x10)
    res = emu.rnd(0x78); put(res, 0x18, 'Q', skel); res = emu.new(res)
    sk = emu.new(q(skel)); model = emu.rnd(0x80); put(model, 0x20, 'Q', sk); model = emu.new(model)
    k = rng.randrange(3)
    emu.run(out, k, (0x814f46d0, 0x814f4740, 0x814f4ea0)[k], (obj, (res, model, res)[k]))

def material(rng, out):
    mats = rng.choice([0, 1, 2, 4, 6]); keys = names(rng, mats)
    kind = rng.choice([3, 4, 5, 6, 6, 7, 7])
    M = []       # the model's materials: parameters, samplers
    resmats, objs = bytearray(), bytearray()
    for m in range(mats):
        params, samplers = rng.randrange(1, 5), rng.randrange(1, 4)
        pk, sk = names(rng, params), names(rng, samplers)
        recs = bytearray()
        for i in range(params): r = emu.rnd(0x18); put(r, 0x10, 'H', 0x40 * i); recs += r
        t = emu.rnd(0x50); put(t, 0x20, 'QQ', emu.new(recs), maybe_dic(rng, pk)); put(t, 0x4a, 'H', params)
        rm = emu.rnd(0xb0)
        put(rm, 8, 'QQ', string(keys[m] if rng.random() < 0.8 else rng.choice(NAMES)), rng.choice([0] + [emu.new(q(emu.new(t)))] * 9 + [emu.new(q(0))]) if kind < 6 else emu.new(q(emu.new(t))))
        put(rm, 0x38, 'Q', maybe_dic(rng, sk)); put(rm, 0x60, 'Q', emu.new(struct.pack('<%di' % params, *[rng.choice([-1, 0, 16]) for _ in range(params)])))
        rm = bytes(rm); resmats += rm
        o = emu.rnd(0x80)
        put(o, 0x10, 'QQiiiBBH', emu.new(emu.rnd(8)), emu.new(emu.rnd(8)), 1, 1, params, rng.getrandbits(8), 0, 0)
        put(o, 0x48, 'QQQ', emu.new(emu.rnd(0x40 * params)), emu.new(emu.rnd(8 * samplers)), emu.new(emu.rnd(8 * samplers))); put(o, 0x78, 'Q', rng.choice([0, TEX]))
        objs += o; M.append((params, samplers, pk, sk))
    resmats = emu.new(bytes(resmats) + bytes(8))
    for m in range(mats): put(objs, 0x80 * m, 'Q', resmats + 0xb0 * m)
    objs = emu.new(bytes(objs) + bytes(8))
    ptrs = 0
    if rng.random() < 0.5 and mats:      # other materials in place of some of the model's
        order = [objs + 0x80 * i for i in range(mats)]
        others = bytearray()
        if rng.random() < 0.7:
            for i in range(mats):
                if rng.random() < 0.4: order[i] = emu.new(emu.uc.mem_read(objs + 0x80 * i, 0x80))
        else: rng.shuffle(order)
        ptrs = emu.new(q(*order))
    res = emu.rnd(0x78); put(res, 0x38, 'QQ', resmats, maybe_dic(rng, keys)); put(res, 0x6c, 'H', mats); res = emu.new(res)
    model = emu.rnd(0x80); put(model, 0, 'Q', res); put(model, 0x10, 'Q', emu.new(emu.rnd(8))); put(model, 0x1e, 'H', mats); put(model, 0x30, 'QQ', objs, ptrs); put(model, 0x70, 'Q', rng.choice([0, MAT])); model = emu.new(model)
    n = rng.choice([0, 1, 2, 4]); tex = rng.choice([1, 2, 5])
    if kind == 7 and mats == 0: n = 0
    total, sub, entries, results = 0, 0, bytearray(), 0
    plan = []
    for i in range(n):
        params, pats = rng.choice([0, 0, 1, 3, 9]) if kind == 5 else rng.randrange(4), rng.randrange(3) if kind != 5 else rng.choice([0, 1, 3, 9])
        e = emu.rnd(0x40)
        put(e, 0, 'Q', string(rng.choice(keys + [rng.choice(NAMES)])))
        curves, consts = 0, []
        pb, integers = bytearray(), []
        for _ in range(params):
            p = emu.rnd(0x18); fl, it, nc = rng.choice([0, 1, 2, 9]), rng.choice([0, 1, 2, 4]), rng.randrange(3)
            put(p, 0, 'Q', string(rng.choice(NAMES))); put(p, 8, 'HHHHHH', curves, fl, it, len(consts), nc, rng.choice([0xffff, rng.randrange(4)]))
            curves += fl + it; integers += [True] * it + [False] * fl; consts += [(4 * rng.randrange(16), rng.getrandbits(32)) for _ in range(nc)]; pb += p
        param_curves = curves
        tb, pattern_curves = bytearray(), 0
        for _ in range(pats):
            p = emu.rnd(0x10); put(p, 0, 'Q', string(rng.choice(NAMES)))
            if rng.random() < 0.5: put(p, 8, 'HH', curves, 0xffff); curves += 1; pattern_curves += 1; integers.append(True)
            else: put(p, 8, 'HH', 0xffff, len(consts)); consts.append((0, rng.randrange(tex)))
            put(p, 0xc, 'b', rng.choice([-1, rng.randrange(3)])); tb += p
        vis, vc = 0xffff, 0xffff
        if rng.random() < 0.4: vis = curves; curves += 1; integers.append(True)
        if rng.random() < 0.5: vc = len(consts); consts.append((0, rng.choice([0, 1, 0xffffffff])))
        put(e, 8, 'QQ', emu.new(bytes(pb) + bytes(4)), emu.new(bytes(tb) + bytes(4)))
        put(e, 0x18, 'QQ', curves_of(rng, integers, lambda: 4 * rng.randrange(16)), emu.new(b''.join(struct.pack('<II', a, v & 0xffffffff) for a, v in consts) + bytes(8)))
        put(e, 0x28, 'HHHHHHH', results if param_curves and rng.random() < 0.95 else 0xffff, results + param_curves if pattern_curves or rng.random() < 0.5 else 0xffff, results + param_curves + pattern_curves, vis, vc, params, pats)
        if kind == 7: put(e, 0x28, 'HH', results, results + param_curves)
        results += curves; plan.append((params, pats)); sub += params + pats; entries += e
    f = emu.rnd(0x70); put(f, 0x20, 'Q', file_bind(rng, n, mats)); put(f, 0x6c, 'H', tex); f = emu.new(f)
    b = base(rng, 0xa0, n, mats, results)
    put(b, 0x48, 'Q', emu.new(emu.rnd(4 * results + 4))); put(b, 0x68, 'QQ', f, emu.new(bytes(entries) + bytes(8)))
    subs = emu.rnd(2 * sub + 2); put(b, 0x88, 'QQQ', emu.new(subs), emu.new(emu.rnd(8 * tex)), emu.new(emu.rnd(8 * tex)))
    obj = emu.new(b); emu.put(obj + 8, 'Q', obj + 0x10)
    if kind >= 6:
        table(rng, obj, n, mats); at = emu.u64(obj + 0x88)
        words = struct.unpack('<%dI' % max(n, mats, 1), emu.uc.mem_read(emu.u64(obj + 0x58), 4 * max(n, mats, 1)))
        for i, (params, pats) in enumerate(plan):
            target = words[i] & 0x7fff if mats and words[i] & 0x7fff != 0x7fff else 0
            P, S = (M[min(target, mats - 1)][:2] if mats else (4, 3))
            if ptrs: P, S = 1, 1     # (any of the model's materials)
            for _ in range(params): emu.put(at, 'H', rng.choice([0xffff, rng.randrange(P), rng.randrange(P)])); at += 2
            for _ in range(pats): emu.put(at, 'H', rng.choice([0xffff, rng.randrange(S), rng.randrange(S)])); at += 2
        if results:
            r = emu.u64(obj + 0x48)
            for i in range(results):
                if rng.random() < 0.6: emu.put(r + 4 * i, 'i', rng.choice([-1, -5, 0, 1, 4, 5, 100]))
        if rng.random() < 0.3 and tex:   # the model has the texture already
            for m in range(mats):
                o = (emu.u64(ptrs + 8 * m) if ptrs else objs + 0x80 * m)
                emu.put(emu.u64(o + 0x50), 'Q', emu.u64(emu.u64(obj + 0x90)))
                if rng.random() < 0.7: emu.put(emu.u64(o + 0x58), 'Q', emu.u64(emu.u64(obj + 0x98)))
    fns = {3: 0x814fd300, 4: 0x814fd880, 5: 0x814fdac0, 6: 0x814fdf40, 7: 0x814fe160}
    if kind == 6: return calculate(rng, out, kind, fns[kind], obj)
    emu.run(out, kind, fns[kind], (obj, model if kind in (4, 7) else res))

def visibility(rng, out):
    skel, bones = skeleton(rng, False)
    n = rng.choice([0, 1, 3, 31, 32, 33, 40]); curves = rng.choice([0, 1, 4, 7]) if n else 0
    f = emu.rnd(0x60); put(f, 0x20, 'Q', file_bind(rng, n, bones)); put(f, 0x30, 'QQ', emu.new(emu.rnd(0x10)), emu.new(q(*[string(rng.choice(NAMES)) for _ in range(n)], 0))); f = emu.new(f)
    b = base(rng, 0x80, n, bones, curves)
    put(b, 0x48, 'Q', emu.new(emu.rnd(0x10))); put(b, 0x68, 'Q', f); put(b, 0x74, 'iQ', curves, curves_of(rng, [True] * curves, lambda: rng.randrange(n)))
    obj = emu.new(b); emu.put(obj + 8, 'Q', obj + 0x10)
    res = emu.rnd(0x78); put(res, 0x18, 'Q', skel); res = emu.new(res)
    model = emu.rnd(0x80); put(model, 0, 'QQ', res, emu.new(emu.rnd(8))); put(model, 0x68, 'Q', rng.choice([0, BONE])); model = emu.new(model)
    kind = rng.choice([8, 9, 10, 11, 11, 12, 12, 13])
    if kind in (11, 12): table(rng, obj, n, bones)
    if kind == 9: emu.put(obj, 'Q', emu.vtable(v20=0x814fca70))
    fns = {8: 0x814fca70, 9: 0x814fcd00, 10: 0x814fcd20, 11: 0x814fd080, 12: 0x814fd220, 13: 0x814fccd0}
    if kind == 11: return calculate(rng, out, kind, fns[kind], obj)
    emu.run(out, kind, fns[kind], (obj,) if kind == 13 else (obj, model if kind in (9, 12) else res))

def case(rng, out):
    emu.begin(rng); spans.clear()
    rng.choice([skeletal, material, material, material, visibility, visibility])(rng, out)
main(case, emu.report, 6000)
