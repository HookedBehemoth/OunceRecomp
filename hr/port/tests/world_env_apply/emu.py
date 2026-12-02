# Runs the engine's scene_env_wm_apply 0x803da7d0 under unicorn, a section at a time (kind: the section): from the
# section's start, with the registers it needs, to the first section end. The palette's getters read tables of the case
# (nothing logged); the calls that change something are logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/world_env_apply/emu.py <cases.bin> [n] [seed]
import sys, math
sys.path.insert(0, 'hr/port/tests')
from arena import *
SECTIONS = [(0x803da81c, 0x803dad1c), (0x803dad1c, 0x803db144)]
ENDS = [hi for lo, hi in SECTIONS] + [0x803dbfc4]
emu = Emu(((0x803da7d0, 0x803df848),), code=((0x803da5b0, 0x803da7cc), (0x803c8810, 0x803c88b0), (0x831fa480, 0x831fa48c)))
uc = emu.uc
emu.ends = ()
def stop(u, a, size, d):
    if a in emu.ends: u.reg_write(UC_ARM64_REG_PC, STOP)
for a in set(ENDS): uc.hook_add(UC_HOOK_CODE, stop, begin=a, end=a)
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
emu.on(0x83c62460, lambda: None); emu.on(0x83c62470, lambda: None)

# the tables: 0x90 indices of 4 kinds
def index(): return (emu.x(2) & 3) * 0x90 + (emu.x(1) & 0xff)
def floats(table, n):
    def g():
        for i in range(n): emu.set_s(i, emu.u32(table() + 16 * index() + 4 * i))
    return g
S_FLAG = emu.stub(lambda: emu.u32(emu.u64(emu.x(0) + 8) + 4 * index()) & 1)
S_VALUE = emu.stub(lambda: emu.set_s(0, emu.u32(emu.u64(emu.x(0) + 16) + 4 * index())))
emu.on(0x803e2380, floats(lambda: emu.t_color, 4))
emu.on(0x803f1e40, floats(lambda: emu.t_override, 4))
emu.on(0x803ccba0, floats(lambda: emu.t_override, 3))
def value448():
    emu.set_s(0, emu.u32(emu.t_override + 16 * (emu.x(1) & 0xff)))
emu.on(0x803e57d0, value448)
emu.on(0x803dfcd0, lambda: emu.u32(emu.t_has + 4 * (emu.x(1) & 0xff)) >> (0 if emu.x(0) == emu.w + 0x448 else 1) & 1)
emu.on(0x803e7020, lambda: emu.u32(emu.t_type + 4 * (emu.x(0) & 0xff)))
def kelvin():
    out = [fb(emu.rng.uniform(0, 2)) for _ in range(4)]
    emu.log(1, emu.s(0), emu.s(1), *out)
    for i in range(4): emu.set_s(i, out[i])
emu.on(0x831fa050, kelvin)
emu.on(0x803e16a0, lambda: emu.log(2, emu.x(0), emu.s(0), emu.s(1), emu.s(2), emu.x(1) & 1))
emu.on(0x803dfa90, lambda: emu.log(3, emu.x(0)))
emu.on(0x803e5420, lambda: emu.log(4, emu.x(0)))
emu.on(0x803d8b70, lambda: emu.log(5, emu.x(0), emu.s(0)))
emu.on(0x803d8a60, lambda: emu.log(6, emu.x(0), emu.s(0)))

NAN = 0x7fc00000
def number(rng): return fb(rng.choice([0.0, 1.0, rng.uniform(0, 2), rng.uniform(-3, 3), rng.uniform(0, 1), rng.uniform(0, 100), rng.uniform(0, 0.002)]))
def numbers(rng, size): return b''.join(struct.pack('<I', number(rng)) for _ in range(size // 4))

def case(rng, out):
    emu.begin(rng)
    emu.t_color, emu.t_override = emu.new(numbers(rng, 16 * 0x90 * 4)), emu.new(numbers(rng, 16 * 0x90))
    p = rng.choice([0.0, 0.2, 0.5, 0.8, 1.0])
    emu.t_has = emu.new(b''.join(struct.pack('<I', (rng.random() < p) | (rng.random() < p) << 1) for _ in range(0x90)))
    emu.t_type = emu.new(b''.join(struct.pack('<I', rng.choice([0, 2, 4, 5, 5, 1, 3])) for _ in range(0x90)))
    sources = []
    vt = emu.vtable(v30=S_FLAG, v38=S_VALUE)
    for _ in range(3):
        flags = emu.new(b''.join(struct.pack('<I', rng.getrandbits(32)) for _ in range(0x90 * 4)))
        vals = emu.new(b''.join(struct.pack('<I', NAN if rng.random() < 0.04 else number(rng)) for _ in range(0x90 * 4)))
        sources.append(emu.new(struct.pack('<QQQ', vt, flags, vals)))
    w = emu.w = emu.new(numbers(rng, 0xd60))
    emu.put(w + 0x28, 'B', rng.getrandbits(8))
    emu.put(w + 0x60 + 0x10, 'QQQ', sources[0] if rng.random() < 0.9 else 0, rng.choice([sources[1], 0]), rng.choice([sources[2], 0]))
    emu.put(w + 0x60 + 0x28c, 'f', rng.choice([0.0, 1.0, 1.0, 0.5, rng.random()]))
    for o in (0x448, 0x578):     # the override settings
        res = emu.alloc(0x160); emu.put(res + 0x150, 'Q', rng.choice([0, 0x123456780]))
        emu.put(w + o, 'QQ', rng.choice([0, 0, 0, 0x1000]), rng.choice([0, 0, res, res]))
    for o in (0xaf4, 0xaf8, 0xc80): emu.put(w + o, 'f', rng.choice([0.0, 0.0, rng.random(), rng.random(), 1.0, 1.5, -0.5]))
    for o in (0xc9c, 0xca0): emu.put(w + o, 'I', rng.choice([NAN, NAN, number(rng)]))
    emu.put(w + 0xcf8, 'I', rng.getrandbits(32)); emu.put(w + 0xd00, 'I', rng.randrange(4))
    if rng.random() < 0.3:   # what is already applied
        emu.put(w + 0x6bc, 'ff', 1.0, 1.0); emu.put(w + 0xcf8, 'I', 1 << 6); emu.put(w + 0xc9c, 'I', emu.u32(w + 0xd34))
        emu.put(w + 0x60 + 0x28c, 'f', 1.0)
        source = emu.u64(w + 0x78) or emu.u64(w + 0x70)
        if source: emu.put(w + 0xca0, 'I', emu.u32(emu.u64(source + 16) + 4 * 0xb))
    if rng.random() < 0.1: emu.put(w + 0xd34, 'I', NAN); emu.put(w + 0xcf8, 'I', 1 << 6)
    scene = emu.new(numbers(rng, 0x1700))
    if rng.random() < 0.3: emu.put(scene + 0xee4, 'fff', 6500.0 if rng.random() < 0.8 else 1.0, rng.choice([0.0, 0.0, 1.0]), rng.choice([1.0, 1.0, 2.0]))
    if rng.random() < 0.2: emu.uc.mem_write(scene + 0xee4, bytes(uc.mem_read(emu.t_override + 16 * 0x3c, 4)) + bytes(uc.mem_read(emu.t_override + 16 * 0x3d, 4)) + bytes(uc.mem_read(emu.t_override + 16 * 0x3e, 4)))
    emu.put(scene + 0xe20, 'Q', rng.choice([2, 2, 2, 2, 3, 2, 0xffff, 0]))
    def pointer(o, size, chance=0.9):
        p = emu.new(numbers(rng, size)); emu.put(scene + o, 'Q', p if rng.random() < chance else 0); return p
    pointer(0x9a8, 0x1c0), pointer(0x9e8, 0x1e0), pointer(0x9f0, 0x1a0), pointer(0xc00, 0x3c0, 1), pointer(0xca8, 0x260, 1)
    main = emu.alloc(0x40); cell = emu.new(q(main if rng.random() < 0.8 else 0)); root = emu.alloc(0x60); emu.put(root + 0x58, 'Q', cell)
    player = emu.alloc(0x300); emu.put(player + 0x1e8, 'Q', scene if rng.random() < 0.95 else 0)
    manager = emu.new(emu.rnd(0x500)); rain = emu.alloc(16)
    g_player, g_root, g_manager = emu.new(q(player)), emu.new(q(root)), emu.new(q(manager))
    emu.put(0x84c9e740, 'Q', g_player); emu.put(0x84c9e880, 'Q', g_root); emu.put(0x84c9e898, 'Q', g_manager); emu.put(0x84ca9e00, 'Q', rain)
    kind = rng.randrange(len(SECTIONS))
    start = SECTIONS[kind][0]
    emu.ends = [e for e in ENDS if e != start]
    for r, v in ((UC_ARM64_REG_X19, w), (UC_ARM64_REG_X26, g_player), (UC_ARM64_REG_X28, g_root), (UC_ARM64_REG_X22, w + 0x448)): uc.reg_write(r, v)
    emu.run(out, kind, start, [w, player, root, manager, rain, emu.t_color, emu.t_override, emu.t_has, emu.t_type][:8])
main(case, emu.report, 1500)
