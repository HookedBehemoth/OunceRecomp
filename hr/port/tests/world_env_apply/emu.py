# Runs the engine's scene_env_wm_apply 0x803da7d0 under unicorn, a section at a time (kind: the section): from the
# section's start, with the registers it needs, to the first section end; the last kind is the whole function. The palette's getters read tables of the case
# (nothing logged); the calls that change something are logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/world_env_apply/emu.py <cases.bin> [n] [seed]
import sys, math
sys.path.insert(0, 'hr/port/tests')
from arena import *
SECTIONS = [(0x803da81c, 0x803dad1c), (0x803dad1c, 0x803db144), (0x803db144, 0x803dba00), (0x803dba00, 0x803dbfc4), (0x803dbfc4, 0x803dc858), (0x803dc858, 0x803dcd3c),
    (0x803dcd3c, 0x803dce7c), (0x803dce7c, 0x803dd1ac), (0x803da7d0, 0)]
ENDS = [hi for lo, hi in SECTIONS]
emu = Emu(((0x803da7d0, 0x803df848),), code=((0x803da5b0, 0x803da7cc), (0x803c8810, 0x803c88b0), (0x831fa480, 0x831fa48c), (0x811f3e10, 0x811f3e90), (0x803dfc10, 0x803dfccc), (0x803e7020, 0x803e7400), (0x803d2180, 0x803d22a0), (0x803dfa30, 0x803dfa90), (0x82bc4320, 0x82bc4400), (0x83445180, 0x83445230), (0x80f2a6e0, 0x80f2a798), (0x803e2a60, 0x803e2a70)))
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
emu.on(0x83c61db0, m1(math.log)); emu.on(PLT_EXP2F, m1(lambda x: 2.0 ** x)); emu.on(0x83c61d10, powf); emu.on(0x83c61d50, m1(math.sin))
def mutex(tag):   # the world's own and the parameters'; the palette getters' is not logged
    return lambda: emu.log(tag, emu.x(0)) if emu.x(0) in (emu.w + 8, emu.scene + 0xcf8) else None
emu.on(0x83c62460, mutex(11)); emu.on(0x83c62470, mutex(12))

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

def fill():
    emu.log(7, emu.x(0), emu.x(2) & 1, emu.u32(emu.x(1)), *emu.fill)
    uc.mem_write(emu.x(1) + 8, struct.pack('<27I', *emu.fill))
emu.on(0x803da300, fill)
emu.on(0x802d4280, lambda: emu.default_param)
def camera():
    emu.log(8, emu.x(0)); return emu.camera
emu.on(0x8035a0f0, camera)
emu.on(0x803d3db0, lambda: emu.u32(emu.t_override + 16 * (emu.x(1) & 0xff)))
emu.on(0x83440280, floats(lambda: emu.t_color, 3))
emu.on(0x803c8690, lambda: emu.log(9, emu.x(0), emu.s(0), emu.s(1)))
def views():
    n = emu.rng.choice([0, 1, 2, 3]); emu.log(10, emu.x(0), n); return n
S_VIEWS = emu.stub(views)
emu.on(0x803ccd70, floats(lambda: emu.t_override, 2))
def settings():
    s = bytearray(uc.mem_read(emu.x(1), 0x38)); s[0x37] = 0
    emu.log(13, emu.x(0), emu.x(2) & 0xffffffff, emu.x(3) & 0xffffffff, *struct.unpack('<14I', s))
emu.on(0x80de2540, settings)
def acquire():
    out, actor = uc.reg_read(UC_ARM64_REG_X8), emu.rng.choice([0, 0x5000, 0x5000])
    uc.mem_write(out, q(actor, 1)); emu.log(14, emu.x(0), actor)
emu.on(0x83444880, acquire)
emu.on(0x8002c660, lambda: emu.log(15, emu.u64(emu.x(0))))
def model():
    m = emu.rng.choice([0, 0x6000]); emu.log(16, emu.x(0), m); return m
emu.on(0x804d8220, model)
def handle(a): return (uc.mem_read(a, 1)[0], struct.unpack('<h', uc.mem_read(a + 2, 2))[0] & 0xffff, emu.u32(a + 4))
def parts():
    emu.log(17, emu.x(0), emu.x(1), emu.x(3) & 0xffffffff, *handle(emu.x(2)), *handle(emu.x(2) + 8))
    uc.mem_write(emu.x(2), struct.pack('<BBhIBBhI', 1, 0, 2, 3, 4, 0, 5, 6))
emu.on(0x8045fd50, parts)
emu.on(0x80fcaa00, lambda: emu.log(18, emu.x(1), *handle(emu.x(0)), *handle(emu.x(0) + 8)))
def find():
    i = emu.rng.choice([7, 7, 0xffffffff]); emu.log(19, emu.x(0), emu.x(1) & 0xff, uc.mem_read(emu.u64(emu.x(2)), 21) == b'p_dynamic_cloud_ratio', i); return i
S_FIND = emu.stub(find)
S_SET = emu.stub(lambda: emu.log(20, emu.x(0), emu.x(1) & 0xff, emu.x(2) & 0xffffffff, emu.s(0)))
S_FAR = emu.stub(lambda: emu.set_s(0, emu.u32(emu.x(0) + 0x40)))
S_OBJECT = emu.stub(lambda: emu.u64(emu.x(0) + 8))
for guard in (0x84e07d28, 0x84e04da8, 0x84e40da8, 0x84e5ec18): uc.mem_write(guard, b'\1')   # the types' ids are made
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))

NAN = 0x7fc00000
def number(rng): return fb(rng.choice([0.0, 1.0, rng.uniform(0, 2), rng.uniform(-3, 3), rng.uniform(0, 1), rng.uniform(0, 100), rng.uniform(0, 0.002)]))
def numbers(rng, size): return b''.join(struct.pack('<I', number(rng)) for _ in range(size // 4))

def chain(rng, size, fill):
    made, vt = [], emu.vtable(v0=S_CAST)
    for _ in range(rng.choice([1, 2, 3])):
        b = bytearray(numbers(rng, size)); fill(b)
        gen, parent = rng.getrandbits(32), made[-1] if made else 0
        target = emu.new(q(vt, rng.choice([parent] * 6 + [0])))
        link = emu.new(struct.pack('<QII', rng.choice([target] * 6 + [0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
        struct.pack_into('<QQQQI', b, 0, vt, 0, rng.choice([1] * 6 + [0]), rng.choice([link] * 8 + [0]) if parent else 0, gen)
        made.append(emu.new(b))
    return made[-1]

def more_setup(rng, w, scene, main, override, pointer):
    emu.put(w + 0x860, 'i', rng.choice([1, 1, 3, 3, 0, 2, 4, -1]))
    stars = pointer(0xc38, 0x7f0)
    if rng.random() < 0.5: emu.put(stars + 0x7e0, 'I', emu.u32(stars + 0x2b0))
    n = rng.choice([0, 1, 2, 3]); shadows = emu.alloc(0x20); emu.put(scene + 0xb38, 'Q', shadows if rng.random() < 0.95 else 0)
    emu.put(shadows + 8, 'i', n); emu.put(shadows + 0x10, 'Q', emu.new(emu.rnd(0x2e0 * n) or bytes(16)))
    emu.uc.mem_write(w + 0xb9c, bytes(emu.rnd(0x1c))); emu.put(w + 0xb9c, 'ff', rng.random(), rng.random())
    emu.uc.mem_write(w + 0xbdc, bytes(emu.rnd(0x38))); emu.put(w + 0xc10, 'B', rng.choice([1, 1, 1, 0, 2]))
    emu.uc.mem_write(w + 0xc54, bytes(emu.rnd(0x24)))
    emu.put(w + 0xc78, 'I', rng.choice([0, 1, 2, 3, 4, 5, 6, 33, 0xffffffff]) if emu.gsys else rng.choice([0, 1, 0xffffffff]))
    emu.put(w + 0xc7c, 'B', rng.choice([1, 1, 1, 0, 2]))
    emu.put(w + 0x850, 'B', rng.choice([1, 1, 0, 3])); emu.put(w + 0xa68, 'B', rng.choice([1, 1, 0, 3]))
    bf0 = pointer(0xbf0, 0x80); emu.uc.mem_write(bf0 + 0x38, bytes(emu.rnd(0x10)))
    pointer(0xc68, 0xd0)
    params = emu.alloc(0x10); vt = emu.alloc(0x130); emu.put(vt + 0xe0, 'Q', S_FIND); emu.put(vt + 0x128, 'Q', S_SET); emu.put(params, 'Q', vt)
    emu.put(scene + 0x978, 'Q', params); emu.put(scene + 0xe64, 'B', rng.randrange(128))
    for o in (0xcac, 0xcb0, 0xcb4, 0xcb8, 0xc98): emu.put(w + o, 'I', rng.choice([NAN, number(rng), fb(1.0), 0, 0]))
    if rng.random() < 0.4:   # what is applied already
        source = emu.u64(w + 0x78) or emu.u64(w + 0x70)
        emu.put(w + 0x60 + 0x28c, 'f', 1.0)
        if source:
            v = lambda i: emu.u32(emu.u64(source + 16) + 4 * i)
            emu.put(w + 0xcac, 'III', v(0x5e), rng.choice([0, 0, 0, fb(1.0)]), fb(min(2 * bf(v(0x65)), 1.0))); emu.put(w + 0xcb8, 'I', v(0x60))
    vt = emu.alloc(0x240); emu.put(vt + 0x228, 'Q', S_VIEWS); emu.put(main, 'Q', vt); emu.put(main + 0x19c0, 'Q', emu.new(numbers(rng, 0x5d0)))
    emu.put(pointer(0xba8, 0xc70) + 0xc0c, 'I', rng.getrandbits(32))
    pointer(0xa18, 0x170)
    if emu.u64(scene + 0xa18) == 0: emu.put(w + 0x28, 'B', rng.getrandbits(8) & 0xbf)
    emu.put(scene + 0xe34, 'I', rng.getrandbits(32)); emu.put(scene + 0x1178, 'B', rng.choice([0, 0, 0xf3, 4, 8, 0xff]))
    n = rng.choice([1, 2, 3]); emu.put(scene + 0x988, 'I', n); emu.put(scene + 0x990, 'Q', emu.new(bytes(0x8d0 * n)))
    emu.put(override, 'B', rng.choice([0, 0, 0xfb, 4])); emu.put(w + 0xcf8, 'I', emu.u32(w + 0xcf8) & ~rng.choice([0, 8, 8]))
    for o in (0x1120, 0x1124, 0x112c): emu.put(override + o, 'I', rng.choice([NAN, NAN, number(rng)]))
    emu.put(w + 0xaec, 'f', rng.choice([0.0, rng.random(), 1.0])); emu.put(w + 0xaf0, 'f', rng.choice([0.0, 1.0, rng.uniform(-1, 3)]))
    for o in (0xb70, 0xb74, 0xb78):
        if rng.random() < 0.05: emu.put(w + o, 'I', NAN)
    for o in (0xcbc, 0xcc0, 0xcc4, 0xcc8, 0xccc): emu.put(w + o, 'I', rng.choice([NAN, number(rng), fb(1.0), 0]))
    if rng.random() < 0.3: emu.put(w + 0xcc4, 'I', emu.u32(w + 0xb74)); emu.put(w + 0xaec, 'f', 0.0); emu.put(w + 0xcf8, 'I', 0)
    if rng.random() < 0.2: emu.put(w + 0xcf8, 'I', 8); emu.put(w + 0xcc0, 'ff', 0.0, rng.choice([0.0, 1.0]))
    if rng.random() < 0.2: emu.put(w + 0xcbc, 'I', emu.u32(w + 0xb70)); emu.put(w + 0xaec, 'f', 0.0)

def case(rng, out):
    emu.begin(rng)
    kind = rng.randrange(len(SECTIONS) + 1) % len(SECTIONS)
    emu.gsys = emu.alloc(0xf2f0) if kind in (4, 6, 8) and rng.random() < (0.5 if kind == 6 else 0.2) else 0
    if emu.gsys: emu.put(emu.gsys + 0x30c, 'I', rng.choice([0, 1, 1, 2]))
    emu.fill = [number(rng) for _ in range(27)]
    emu.t_color, emu.t_override = emu.new(numbers(rng, 16 * 0x90 * 4)), emu.new(numbers(rng, 16 * 0x90))
    p = rng.choice([0.0, 0.2, 0.5, 0.8, 1.0])
    emu.t_has = emu.new(b''.join(struct.pack('<I', (rng.random() < p) | (rng.random() < p) << 1) for _ in range(0x90)))
    sources = []
    vt = emu.vtable(v30=S_FLAG, v38=S_VALUE)
    for _ in range(3):
        flags = emu.new(b''.join(struct.pack('<I', rng.getrandbits(32)) for _ in range(0x90 * 4)))
        for o in (0x10, 0x18, 0x19):
            if rng.random() < 0.6: emu.put(flags + 4 * o, 'I', 1)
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
    emu.put(w + 0xcf8, 'I', rng.getrandbits(32) & ~(rng.choice([0, 0x10]))); emu.put(w + 0xd00, 'I', rng.randrange(4))
    if rng.random() < 0.3:   # what is already applied
        emu.put(w + 0x6bc, 'ff', 1.0, 1.0); emu.put(w + 0xcf8, 'I', 1 << 6); emu.put(w + 0xc9c, 'I', emu.u32(w + 0xd34))
        emu.put(w + 0x60 + 0x28c, 'f', 1.0)
        source = emu.u64(w + 0x78) or emu.u64(w + 0x70)
        if source: emu.put(w + 0xca0, 'I', emu.u32(emu.u64(source + 16) + 4 * 0xb))
    if rng.random() < 0.1: emu.put(w + 0xd34, 'I', NAN); emu.put(w + 0xcf8, 'I', 1 << 6)
    scene = emu.scene = emu.new(numbers(rng, 0x1700))
    if rng.random() < 0.3: emu.put(scene + 0xee4, 'fff', 6500.0 if rng.random() < 0.8 else 1.0, rng.choice([0.0, 0.0, 1.0]), rng.choice([1.0, 1.0, 2.0]))
    if rng.random() < 0.2: emu.uc.mem_write(scene + 0xee4, bytes(uc.mem_read(emu.t_override + 16 * 0x3c, 4)) + bytes(uc.mem_read(emu.t_override + 16 * 0x3d, 4)) + bytes(uc.mem_read(emu.t_override + 16 * 0x3e, 4)))
    emu.put(scene + 0xe20, 'Q', rng.choice([2, 2, 2, 2, 3, 2, 0xffff, 0]))
    def pointer(o, size, chance=0.9):
        p = emu.new(numbers(rng, size)); emu.put(scene + o, 'Q', p if rng.random() < chance else 0); return p
    pointer(0x9a8, 0x1c0), pointer(0x9e8, 0x1e0), pointer(0x9f0, 0x1a0), pointer(0xc00, 0x3c0, 1), pointer(0xca8, 0x260, 1)
    fog = pointer(0xc50, 0x1300, 1)
    emu.put(fog + 0x24, 'I', rng.getrandbits(32)); emu.put(fog + 0x1274, 'I', rng.getrandbits(32))
    def noise(b):
        for o in range(0x7c, 0x85): b[o] = rng.choice([0, 0, 1])
    noises = [chain(rng, 0x90, noise) for _ in range(2)]
    def world(b):
        for o in range(0x198, 0x1a8): b[o] = rng.choice([0, 0, 1])
        b[0x170], b[0x171] = rng.randrange(2), rng.choice([0, 1, 1, 2])
        struct.pack_into('<Q', b, 0x98, rng.choice(noises))
    resource = emu.alloc(0x160); emu.put(resource + 0x150, 'Q', chain(rng, 0x1b0, world)); emu.put(w + 0x30, 'Q', resource)
    sky = pointer(0xc98, 0xc40)
    pointer(0xb50, 0x40, 0.7)
    override = emu.new(numbers(rng, 0x1140))
    for o in (0x10d8, 0x10dc): emu.put(override + o, 'I', rng.choice([NAN, number(rng)]))
    if rng.random() < 0.05: emu.put(w + 0xb2c, 'fff', 0.0, rng.choice([0.0, -1.0]), 0.0); emu.put(w + 0x8a4, 'f', 0.0)
    if rng.random() < 0.05: emu.put(w + 0xb2c, 'fff', 1e25, -3e24, 2e24)
    emu.put(w + 0x29, 'B', rng.choice([8, 8, 8, 0, 0xf7]))
    emu.put(w + 0x888, 'I', rng.choice([NAN, number(rng), number(rng), number(rng)]))
    emu.put(w + 0x864, 'i', rng.randrange(-100000, 300000))
    emu.put(w + 0xcd0, 'ii', rng.randrange(-90000, 90000), rng.choice([0, rng.randrange(-4000, 4000)]))
    # the global parameters
    def wm(b):
        for o in (0x8d1, 0x8d2, 0x8de, 0x8e4, 0x8e6, 0x8e8, 0x8e9, 0x8ea, 0x8eb): b[o] = rng.choice([0, 0, 1])
        struct.pack_into('<ii', b, 0x880, rng.randrange(-100, 1000), rng.choice([0, 30, 600, 1200, rng.randrange(1, 1400)]))
        for i in range(0x82): struct.pack_into('<II', b, 0x3f8 + 8 * i, rng.choice([0, 2, 4, 5, 5, 1, 3]), rng.choice([1, 1, 0]))
        struct.pack_into('<4f', b, 0x8b8, rng.choice([1.0, 0.5, 6.0]), rng.choice([18.0, rng.uniform(-5, 30)]), rng.choice([1.0, 5.0]), rng.choice([4.0, rng.uniform(-5, 30)]))
        struct.pack_into('<Q', b, 0x3f0 + 0x420, 0)
    emu.default_param = chain(rng, 0x900, wm)
    static = chain(rng, 0x900, wm); uc.mem_write(0x84e9e1b8, bytes(uc.mem_read(static, 0x900)))
    res = emu.alloc(0x160); emu.put(res + 0x150, 'Q', rng.choice([chain(rng, 0x900, wm)] * 8 + [0]))
    keys = sorted({rng.getrandbits(32) for _ in range(rng.choice([0, 1, 2, 5]))} | ({0x1a17bbc8} if rng.random() < 0.9 else set()))
    items = [emu.new(struct.pack('<IIQ', k, 0, rng.choice([res] * 9 + [0]))) for k in keys]
    sets = emu.alloc(0x60); emu.put(sets + 0x28, 'Q', rng.choice([res] * 9 + [0])); emu.put(sets + 0x40, 'i', len(items)); emu.put(sets + 0x48, 'Q', emu.new(q(*items, 0)))
    if rng.random() < 0.1: sets = 0
    emu.put(0x84e8c7a8, 'Q', sets); emu.put(0x84ea1d18, 'Q', emu.new(struct.pack('<h', 5)))   # the sky object's id
    gsys = emu.gsys
    # the sky object
    post = emu.new(numbers(rng, 0x5b0))
    flare = emu.new(numbers(rng, 0x700))
    node, transform, model = emu.new(emu.rnd(0x280)), emu.new(numbers(rng, 0x130)), emu.new(emu.rnd(0xbe0))
    emu.put(flare + 0x40, 'Q', node); emu.put(flare + 0x60, 'B', rng.randrange(2)); emu.put(flare + 0x118, 'Q', transform); emu.put(flare + 0x638, 'Q', model)
    ovt = emu.vtable(v58=S_OBJECT)
    objects = [emu.new(q(ovt, rng.choice([flare] * 6 + [0]))) if rng.random() < 0.95 else 0 for _ in range(4)]
    entries = emu.new(b''.join(struct.pack('<HH', rng.randrange(4), rng.choice([1, 1, 1, 0])) for _ in range(8)))
    table = emu.alloc(0x40); emu.put(table + 0x18, 'I', rng.choice([8, 8, 5, 6])); emu.put(table + 0x20, 'Q', entries); emu.put(table + 0x30, 'Q', emu.new(q(*objects)))
    reg = emu.alloc(0x560); count = rng.choice([0, 1, 4, 4, 0x80, 0x82])
    ids = [rng.choice([1, 2, 5, 7, 9, -1]) for _ in range(0x80)]
    emu.put(reg + 0x340, 'Q', table); emu.put(reg + 0x348, 'i', count); emu.put(reg + 0x354, '128i', *ids)
    proj = emu.new(numbers(rng, 0x50)); emu.put(proj, 'Q', emu.vtable(v28=S_FAR))
    emu.camera = emu.new(q(0, 0, proj)) if rng.random() < 0.9 else 0
    cameras = emu.alloc(0x20); emu.put(0x84eb19e0, 'Q', cameras)
    main = emu.alloc(0x1b80); more_setup(rng, w, scene, main, override, pointer); emu.put(main + 0x1a48, 'Q', rng.choice([post, post, post, 0])); emu.put(main + 0x1af0, 'Q', rng.choice([reg, reg, reg, 0]))
    cell = emu.new(q(main if rng.random() < 0.8 else 0)); root = emu.alloc(0x60); emu.put(root + 0x58, 'Q', cell)
    player = emu.alloc(0x300); emu.put(player + 0x2e5, 'B', rng.choice([0, 0, 1])); emu.put(player + 0x1e8, 'Q', scene if rng.random() < 0.95 else 0)
    manager = emu.new(emu.rnd(0x500)); rain = emu.alloc(16)
    g_player, g_root, g_manager = emu.new(q(player)), emu.new(q(root)), emu.new(q(manager))
    emu.gsys_cell = emu.new(q(emu.gsys))
    emu.put(0x84c9e740, 'Q', g_player); emu.put(0x84c9e880, 'Q', g_root); emu.put(0x84c9e898, 'Q', g_manager); emu.put(0x84ca9e00, 'Q', rain); emu.put(0x84c9e870, 'Q', emu.gsys_cell)
    more = emu.new(q(gsys, cameras, sets, static, emu.default_param, emu.camera, node + 0x270, model + 0xbd0, flare, player))
    if kind in (2, 3): emu.put(player + 0x1e8, 'Q', scene)
    start = SECTIONS[kind][0]
    emu.ends = [e for e in ENDS if e != start] if kind != 8 else []
    if kind == 8 and rng.random() < 0.9: emu.put(w + 0x28, 'B', emu.u32(w + 0x28) & 0xff | 2)
    for r, v in ((UC_ARM64_REG_X19, w), (UC_ARM64_REG_X26, g_player), (UC_ARM64_REG_X28, g_root), (UC_ARM64_REG_X22, w + 0x448 if kind < 2 else scene), (UC_ARM64_REG_X20, override), (UC_ARM64_REG_X25, 0x84e07d28)): uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_X27, emu.gsys_cell); uc.reg_write(UC_ARM64_REG_X8, player); uc.reg_write(UC_ARM64_REG_X29, STK + 0x80210)
    emu.run(out, kind, start, [w, override if kind == 8 else player, root, manager, rain, emu.t_color, override, more])
main(case, emu.report, 1500)
