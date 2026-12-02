# Runs the engine's palette color functions (kinds: host_libs.cpp) under unicorn. Logged: the mutex, the palettes' own
# values (their vtable's slots), the settings' flags 0x803dfcd0, colors 0x803f2130, vectors 0x83434840, numbers
# 0x803e57d0 and blend types 0x83440f80, the curve 0x8064a130, the default parameter. The math calls are computed here.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_palette/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
R = lambda a, n: (a, a + 4 * n)
emu = Emu((R(0x803e2380, 438), R(0x83440280, 125), R(0x803f1e40, 104), R(0x803f1fe0, 82), R(0x834362a0, 122), R(0x83436490, 75), R(0x803ccba0, 115),
           R(0x83434c30, 115), R(0x831fa050, 203), R(0x803da300, 164), R(0x803dfa90, 94), R(0x803e5420, 212)),
          code=((0x803da5b0, 0x803da7cc), (0x803e7020, 0x803e718c), (0x803e2320, 0x803e237c), (0x803e2a60, 0x803e2a6c), (0x82bc4320, 0x82bc43d0),
                (0x803e5770, 0x803e57cc), (0x831cde80, 0x831cdf30)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84ca2938, 0x84ca9a50): emu.uc.mem_write(imgq(g), b'\x01')
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
TRAMP = STUB + 0x800   # calls x6, then stores s0..s3 at x7
emu.uc.mem_write(TRAMP, struct.pack('<7I', 0xaa1e03f4, 0xaa0703f3, 0xd63f00c0, 0x2d000660, 0x2d010e62, 0xaa1403fe, RET))
def m1(f):
    def g():
        try: v = f32(f(bf(emu.s(0))))
        except (ValueError, OverflowError): v = float('nan')
        emu.set_s(0, fb(v))
    return g
def pow2(x): return 2.0 ** x if x < 128 else float('inf')
emu.on(0x83c61db0, m1(math.log)); emu.on(PLT_EXP2F, m1(pow2))
emu.on(0x83c61d60, m1(math.cos)); emu.on(0x83c61d50, m1(math.sin))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
w1 = lambda: emu.x(1) & 0xffffffff
w2 = lambda: emu.x(2) & 0xffffffff
def give(tag, args, values):
    emu.log(tag, *args, *values)
    for i, v in enumerate(values): emu.set_s(i, v)
def number(): return fb(emu.rng.choice([0.0, 1.0, emu.rng.uniform(-4, 4)]))
def color():
    rng = emu.rng
    if emu.keep and rng.random() < 0.1: return emu.keep
    lo, hi = rng.choice([(0.5, 2.0)] * 6 + [(0, 0), (-2.0, -0.5)])
    w = rng.choice([rng.uniform(0.5, 2)] * 6 + [0.0, -1.0, 1e-8])
    emu.keep = [fb(rng.uniform(lo, hi)) for _ in range(3)] + [fb(w)]
    return emu.keep
def vector():
    rng = emu.rng
    return [fb(rng.choice([rng.uniform(0.1, 5), rng.uniform(-5, 5), rng.uniform(0.1, 5), 0.0, 1e-9])) for _ in range(3)]
def flag3():
    v = emu.rng.getrandbits(1); emu.log(3, emu.x(0), w1(), w2(), v); return v
S_FLAG = emu.stub(flag3)
S_VALUE = emu.stub(lambda: give(4, (emu.x(0), w1(), w2()), [number()]))
S_VECTOR = emu.stub(lambda: give(5, (emu.x(0), w1(), w2()), vector()))
S_COLOR = emu.stub(lambda: give(6, (emu.x(0), w1(), w2()), color()))
def has():
    v = int(emu.rng.random() < 0.6); emu.log(7, emu.x(0), w1(), v); return v
emu.on(0x803dfcd0, has)
emu.on(0x803f2130, lambda: give(8, (emu.x(0), w1()), color()))
emu.on(0x83434840, lambda: give(9, (emu.x(0), w1()), vector()))
def btype():
    t = emu.rng.choice([0, 1, 2, 3, 3, 4, 4, 5, 6, -1]) & 0xffffffff; emu.log(10, emu.x(0) & 0xffffffff, t); return t
emu.on(0x83440f80, btype)
emu.on(0x803e57d0, lambda: give(11, (emu.x(0), w1(), w2()), [number()]))
emu.on(0x8064a130, lambda: give(12, (emu.x(0), emu.s(0)), [number()]))
def default():
    emu.log(13, emu.default); return emu.default
emu.on(0x802d4280, default)

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0])); struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def chain(size, fill):
    made = []
    for _ in range(emu.rng.choice([1, 2, 3])):
        b = emu.rnd(size); header(b, made); fill(b); made.append(emu.new(b))
    return made[-1]
def resource(p):
    r = emu.rnd(0x158); struct.pack_into('<Q', r, 0x150, p); return emu.new(r)
KEY = 0x1a17bbc8
def types_array(depth):
    rng, b = emu.rng, emu.rnd(0x428)
    for i in range(0x82): struct.pack_into('<iB', b, 8 + 8 * i, emu.type, rng.choice([0, 0, 1, rng.getrandbits(8)]))
    struct.pack_into('<Q', b, 0x420, emu.new(types_array(depth - 1)) if depth and rng.random() < 0.7 else 0)
    return b
def global_param():
    def fill(b): b[0x3f0:0x818] = types_array(2); b[0x8de] = emu.rng.choice([0, 1, 1])
    return chain(0x8e0, fill)
def param_set():
    """the blend types: the same for every index"""
    rng = emu.rng
    emu.type = rng.choice([0, 1, 2, 3, 3, 4, 4, 5, 6])
    emu.default = global_param() if rng.random() < 0.8 else 0
    keys = sorted(rng.sample([1, 5, 0x10000000, 0x1a17bbc7, 0x1a17bbc9, 0x90000000, 0xffffffff], rng.choice([0, 1, 2, 3, 6])))
    if keys and rng.random() < 0.8: keys[rng.randrange(len(keys))] = KEY; keys.sort()
    items = [emu.new(struct.pack('<IIQ', k, 0, (resource(global_param() if rng.random() < 0.85 else 0) if rng.random() < 0.9 else 0) if k == KEY else 0)) for k in keys]
    s = emu.rnd(0x50)
    struct.pack_into('<Q', s, 0x28, resource(rng.choice([1, 1, 1, 1, 0])) if rng.random() < 0.9 else 0)
    struct.pack_into('<iIQ', s, 0x40, len(keys), 0, emu.new(q(*items)) if items else 0)
    instance = emu.new(s) if rng.random() < 0.95 else 0
    emu.put(0x84e8c7a8, 'Q', instance); emu.put(DATA + 8, 'QQI', instance, emu.default, emu.type)
BLENDS = lambda rng: rng.choice([0.0, 1.0, 0.5, rng.random(), rng.random(), rng.random(), rng.random(), -0.5, 1.5])
def values(a, blend):
    rng, vt = emu.rng, emu.vtable(v30=S_FLAG, v38=S_VALUE, v40=S_VECTOR, v48=S_COLOR)
    src = [emu.new(q(vt, 0)) for _ in range(3)]
    emu.put(a + 0x10, 'QQQ', src[0] if rng.random() < 0.92 else 0, rng.choice([src[1], src[1], 0]), rng.choice([src[2], src[2], 0]))
    emu.put(a + 0x28c, 'f', blend)
def light_case(kind, out):
    rng = emu.rng
    lights = [emu.new(emu.rnd(0x1d8)) for _ in range(4)]
    for a in lights: emu.put(a + 0x178, 'f', rng.uniform(0, 3)); emu.put(a + 0x128, '4f', *[rng.random() for _ in range(4)]); emu.put(a + 0x198, '3f', *[rng.random() for _ in range(3)])
    def curve(b): b[0xc0] = rng.choice([0, 1, 1])
    analyzer = emu.new(emu.rnd(0x3c0))
    emu.put(analyzer + 0x2f8, '4f', rng.uniform(0, 9), rng.uniform(0, 9), rng.choice([0.0, -1.0, 0.5, -0.0]), rng.choice([0.0, -0.75, 0.25, -0.0]))
    emu.put(analyzer + 0x390, 'Q', resource(chain(0xc8, curve)))
    scene, player = emu.new(emu.rnd(0x1800)), emu.alloc(0x2f0)
    emu.put(scene + 0x9a8, '4Q', lights[3], *[p if rng.random() < 0.9 else 0 for p in lights[:3]])
    emu.put(scene + 0xc00, 'Q', analyzer); emu.put(scene + 0xe20, 'Q', rng.getrandbits(64) & ~2 | rng.choice([0, 2, 2, 2, 2]))
    emu.put(player + 0x1e8, 'Q', scene if rng.random() < 0.95 else 0)
    emu.put(0x84e5e258, 'Q', player)
    b = emu.rnd(0x68)
    struct.pack_into('<8f', b, 0, *[rng.random() for _ in range(8)]); struct.pack_into('<8f', b, 0x40, *[rng.random() for _ in range(8)])
    v = emu.new(emu.rnd(0x290)); values(v, rng.choice([0.0, 1.0]))
    index = rng.choice([0, 1, 2, 3, 0xffffffff, 0, 1])
    overrides = emu.rnd(0x268); struct.pack_into('<f', overrides, 0x260, rng.choice([0.0, 1.0, -1.0, 2.0]))   # (no blend: kind 2 has it)
    struct.pack_into('<QQ', b, 0x20, v, emu.new(overrides))
    struct.pack_into('<IB', b, 0x38, index, rng.choice([0, 1]))
    emu.put(DATA + 8, 'QQQQ', player, 0, 0, emu.u64(scene + 0x9b0 + 8 * index) if index < 3 else 0)
    emu.run(out, kind, (0x803dfa90, 0x803e5420)[kind - 6], [emu.new(b)])
def case(rng, out):
    emu.begin(rng); emu.keep = None
    emu.vt = emu.vtable(v0=S_CAST)
    kind = rng.choice([0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 5, 6, 7, 7])
    if kind >= 6: return light_case(kind, out)
    if kind == 4:
        t = rng.choice([rng.uniform(1000, 15000)] * 6 + [500.0, 20000.0, 1000.0, 15000.0, 6500.0, -1.0])
        emu.run(out, 4, TRAMP, [0] * 6 + [0x831fa050, emu.alloc(16)], [fb(t), fb(rng.choice([0.0, rng.uniform(-1, 1), rng.uniform(-1, 1)]))])
        return
    if kind in (2, 3):
        v = emu.rnd(0x268); struct.pack_into('<f', v, 0x260, BLENDS(rng))
        index = rng.choice([0x28, 0x30, 0x3a, 0x5b, 0x66, 0x26, 0x2e, 0x10, 0x70] if kind == 2 else [0x38, 0x44, 0x50, 0x51, 0x38, 0x44, 0x4f, 0x52, 0])
        emu.run(out, kind, TRAMP, [emu.new(v), index, 0, 0, 0, 0, (0x803f1e40, 0x803ccba0)[kind - 2], emu.alloc(16)])
        return
    param_set()
    if kind == 5:
        w = emu.new(emu.rnd(0x700)); values(w + 0x60, rng.choice([0.0, 1.0, -1.0, 2.0]))
        emu.run(out, 5, 0x803da300, [w, emu.new(emu.rnd(0x74)), rng.choice([0, 1])])
        return
    v = emu.new(emu.rnd(0x290)); values(v, BLENDS(rng))
    emu.run(out, kind, TRAMP, [v, rng.choice([0x35, 0x3b, 0x4c, 0x28, 0x81, 0x82, rng.randrange(0x82)]), rng.choice([0, 1]), 0, 0, 0,
                               (0x803e2380, 0x83440280)[kind], emu.alloc(16)])
main(case, emu.report, 6000)
