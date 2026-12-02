# Runs the engine's f_803e57d0 with its blend 0x803e5af0 and the flags' getters (kind 0), and f_803e7020 with its getter
# (kind 1), under unicorn. Stubbed: the casts (the result is [object+8]). Logged: a settings' value 0x83431d30, the blend
# type 0x83440f80, the default parameter 0x802d4280. The math calls are computed here.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_settings/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x803e57d0, 0x803e5ae8), (0x803e5af0, 0x803e5cc8), (0x803e7020, 0x803e718c), (0x834315d0, 0x83431620), (0x83431620, 0x83431670),
           (0x83431670, 0x834316c0), (0x83431760, 0x834318f0), (0x83431990, 0x83431a44)),
          code=((0x834353a0, 0x83435490), (0x83435490, 0x83435760), (0x83435940, 0x83435ee0), (0x834360c0, 0x834362a0), (0x803e2320, 0x803e237c),
                (0x82bc4320, 0x82bc43d0), (0x803e2a60, 0x803e2a6c)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84cace08, 0x84ca2938): emu.uc.mem_write(imgq(g), b'\x01')
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
def m1(f):
    def g():
        try: v = f32(f(bf(emu.s(0))))
        except (ValueError, OverflowError): v = float('nan')
        emu.set_s(0, fb(v))
    return g
def powf():
    try: v = f32(math.pow(bf(emu.s(0)), bf(emu.s(1))))
    except (ValueError, OverflowError): v = float('nan')
    emu.set_s(0, fb(v))
emu.on(0x83c61db0, m1(math.log)); emu.on(PLT_EXP2F, m1(lambda x: 2.0 ** x)); emu.on(0x83c61d10, powf)
def value():
    v = fb(emu.rng.choice([0.0, 1.0, emu.rng.uniform(0, 5), emu.rng.uniform(-3, 3), emu.rng.uniform(0, 1e-7)]))
    emu.log(1, emu.x(0), emu.x(1) & 0xffffffff, v); emu.set_s(0, v)
emu.on(0x83431d30, value)
def btype():
    t = emu.rng.choice([0, 1, 2, 3, 4, 5, 6, -1, 4, 5, 0]) & 0xffffffff; emu.log(2, emu.x(0) & 0xffffffff, t); return t
emu.on(0x83440f80, btype)
def default():
    emu.log(3, emu.default); return emu.default
emu.on(0x802d4280, default)

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]))
    struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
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
def settings():
    rng = emu.rng
    b = emu.rnd(0x130)
    r = rng.random()
    result = emu.new(emu.rnd(0x188)) if r < 0.4 else 0
    res = resource(chain(0x250, lambda b: None) if rng.random() < 0.85 else 0) if rng.random() < 0.8 else 0
    struct.pack_into('<QQ', b, 0, result, res); return b
KEY = 0x1a17bbc8
def types_array(depth):
    rng = emu.rng
    b = emu.rnd(0x428)
    for i in range(0x82): struct.pack_into('<iB', b, 8 + 8 * i, rng.randrange(-1, 7), rng.choice([0, 0, 1, rng.getrandbits(8)]))
    struct.pack_into('<Q', b, 0x420, emu.new(types_array(depth - 1)) if depth and rng.random() < 0.7 else 0)
    return b
def global_param():
    def fill(b): b[0x3f0:0x818] = types_array(2); b[0x8de] = emu.rng.choice([0, 1, 1])
    return chain(0x8e0, fill)
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST)
    if rng.random() < 0.7:
        v = settings() + settings() + struct.pack('<f', rng.choice([0.0, 1.0, 0.5, rng.random(), rng.random(), rng.random(), -0.5, 1.5, float('nan')])) + bytes(8)
        emu.put(DATA + 8, 'QQ', 0, 0)
        emu.run(out, 0, 0x803e57d0, [emu.new(v), rng.choice([0x26 + rng.randrange(0x40), 0x27, 0x2f, 0x36, 0x36, 0x3c, 0x41, 0x46, 0x48, 0x4b, 0x56, 0x5e, 0x60, 0x23]), 0], float_result=True)
        return
    emu.default = global_param() if rng.random() < 0.8 else 0
    n = rng.choice([0, 1, 2, 3, 5, 8, 8])
    keys = sorted(rng.sample([1, 5, 0x10000000, 0x1a17bbc7, 0x1a17bbc9, 0x20000000, 0x90000000, 0xffffffff, 0x80000000], n))
    if n and rng.random() < 0.7: keys[rng.randrange(n)] = KEY; keys.sort()
    items = [emu.new(struct.pack('<IIQ', k, 0, (resource(global_param() if rng.random() < 0.85 else 0) if rng.random() < 0.9 else 0) if k == KEY else 0)) for k in keys]
    s = emu.rnd(0x50)
    struct.pack_into('<Q', s, 0x28, resource(rng.choice([1, 1, 1, 1, 0])) if rng.random() < 0.9 else 0)
    struct.pack_into('<iIQ', s, 0x40, n, 0, emu.new(q(*items)) if items else 0)
    instance = emu.new(s) if rng.random() < 0.95 else 0
    emu.put(0x84e8c7a8, 'Q', instance); emu.put(DATA + 8, 'QQ', instance, emu.default)
    emu.run(out, 1, 0x803e7020, [rng.choice([rng.randrange(0x82)] * 8 + [0x81, 0x82, 0x1000])])
main(case, emu.report, 4000)
