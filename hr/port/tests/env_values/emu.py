# Runs the engine's scene_env_value_get 0x803da5b0 (kind 0) and scene_env_value_adjusted 0x803d94b0 (kind 1) under unicorn.
# Logged: the mutex calls, the sources' values, the blend type f_803e7020, f_803e57d0. The math calls are computed here.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_values/emu.py <cases.bin> [n] [seed]
import sys, math
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x803da5b0, 0x803da7cc), (0x803d94b0, 0x803d964c)))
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
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
def value():
    v = fb(emu.rng.choice([0.0, 1.0, emu.rng.uniform(0, 5), emu.rng.uniform(-3, 3), emu.rng.uniform(0, 1e-7)]))
    if emu.rng.random() < 0.04: v = 0x7fc00000
    if emu.same is not None and emu.rng.random() < 0.15: v = emu.same
    emu.same = v
    emu.log(3, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2) & 0xffffffff, v); emu.set_s(0, v)
S_VALUE = emu.stub(value)
def btype():
    t = emu.rng.choice([0, 1, 2, 3, 4, 5, 6, -1, 4, 5, 0]); emu.log(4, emu.x(0) & 0xffffffff, t & 0xffffffff); return t & 0xffffffff
emu.on(0x803e7020, btype)
def v448():
    v = emu.rng.choice([fb(emu.rng.uniform(-3, 3)), 0x7fc00000]); emu.log(5, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2) & 0xffffffff, v); emu.set_s(0, v)
emu.on(0x803e57d0, v448)

def case(rng, out):
    emu.begin(rng); emu.same = None
    vt = emu.vtable(v38=S_VALUE)
    src = [emu.new(struct.pack('<QQ', vt, 0)) for _ in range(3)]
    w = emu.new(emu.rnd(0x700))
    emu.put(w + 0x60 + 0x10, 'QQQ', src[0] if rng.random() < 0.9 else 0, rng.choice([src[1], src[1], 0]), rng.choice([src[2], src[2], 0]))
    emu.put(w + 0x60 + 0x28c, 'f', rng.choice([0.0, 1.0, 0.5, rng.random(), rng.random(), rng.random(), -0.5, 1.5]))
    emu.put(w + 0x6b4, 'f', rng.choice([rng.uniform(-4, 4), rng.uniform(-4, 4), float('nan')]))
    scene = emu.alloc(0x1800); c00 = emu.new(emu.rnd(0x400)); gp = emu.alloc(0x200); g = emu.alloc(0x10)
    for o in (0x32c, 0x34c, 0x378): emu.put(c00 + o, 'f', rng.choice([rng.uniform(-4, 4)] * 5 + [float('nan')]))
    emu.put(scene + 0xc00, 'Q', c00); emu.put(scene + 0xe20, 'Q', rng.choice([0, 2, 2, rng.getrandbits(64)]))
    emu.put(gp + 0x1e8, 'Q', scene); emu.put(g, 'Q', gp); emu.put(0x84c9e740, 'Q', g)
    if rng.random() < 0.5:
        emu.run(out, 0, 0x803da5b0, [w + 0x60, rng.choice([0x56, 0x57, 0x58, 0x55, 0x65, 0x66, 0x67, 0x64, 0x5b, 0x5c] + [rng.randrange(0x82)] * 20), rng.choice([0, 1])], float_result=True)
    else:
        emu.run(out, 1, 0x803d94b0, [w, rng.choice([0xd] * 6 + [1, 2, 0x11, 0x12, 0x13, 0, 3, 0x10, 0x14, 0xe]), scene], float_result=True)
main(case, lambda: emu.report(), 4000)
