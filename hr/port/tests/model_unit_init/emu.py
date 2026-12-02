# Runs model_unit_init 0x8051c740 under unicorn, whole, on a small model file, with the model object's making, the shape
# block's defaults (0x800a89a0, 0x800acfa0), the units' default getters, the record heap's test and
# model_unit_spheres_prepare's condition. Stubs that log: see the list below (a buffer's mapping is its handle). The
# block memory's step (0x8051c4e0) is a stub that says there is none and gives every buffer a handle, which is logged.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_unit_init/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

emu = Emu(((0x8051c740, 0x8051c740 + 887 * 4), (0x800a89a0, 0x800a89a0 + 73 * 4), (0x800acfa0, 0x800acfa0 + 195 * 4)),
          code=((0x8051bd80, 0x8051c164), (0x8051e0a0, 0x8051e668), (0x814ff8f0, 0x814ff968), (0x814ff970, 0x814ffa5c),
                (0x814e6fe0, 0x814e7494), (0x814ea360, 0x814ea504), (0x80450a40, 0x80450a40 + 85 * 4), (0x814e74a0, 0x814e7730),
                (0x814e7740, 0x814e7740 + 73 * 4), (0x811fb5a0, 0x811fb5a0 + 163 * 4), (0x814f13b0, 0x814f13b0 + 19 * 4),
                (0x80c4c3b0, 0x80c4c3c8), (0x811c43c0, 0x811c43c0 + 271 * 4), (0x8353e530, 0x8353e530 + 19 * 4),
                (0x80517330, 0x80517350), (0x80516f00, 0x80516f10), (0x835ae660, 0x835ae660 + 40), (0x80021a00, 0x80021a04),
                (0x800ac970, 0x800ac970 + 231 * 4)))
X = emu.x
m32 = 0xffffffff
def ask(tag, n, values):
    def f():
        v = emu.rng.choice(values); emu.log(tag, *[X(i) & m32 for i in range(1, n + 1)], v); return v
    return emu.stub(f)
def allocate():
    assert X(1) <= 0x10000, hex(X(1))
    emu.log(1, X(0), X(1), X(2), emu.mem); return emu.mem
ALLOC = emu.stub(allocate)
def made():     # a root bone, as a callback could have set it
    root = emu.rng.choice([0, 1, 2, 4, 5, 6, 0xfffe, 0xffff]); s = emu.u64(X(0) + 0xf8)
    emu.put(s + 0x4a, 'H', root); emu.put(s + 0x50, 'Q', 7)
    emu.log(2, X(0), root)
MADE = emu.stub(made)
def blocks():
    obj, writes = X(0), []
    def w(a, v): emu.put(a, 'Q', v); writes.extend((a, v))
    def buffer(a, size): w(a, emu.rng.choice([0, 0x200])); w(a + 8, emu.rng.choice(emu.handles))
    shapes, mats = struct.unpack('<HH', emu.uc.mem_read(obj + 0x1c, 4))
    for k in range(shapes):
        s = emu.u64(obj + 0x28) + 0x70 * k
        views, per, _, copies = emu.uc.mem_read(s + 0xc, 4)
        for i in range(copies * (views if per else 1)): buffer(emu.u64(s + 0x20) + 0x48 * i, 0x100)
    for m in range(mats):
        s = emu.u64(obj + 0x30) + 0x80 * m
        size = emu.rng.choice([0, 0x10, 0x43, 0x100])
        w(s + 0x60, size)
        for i in range(emu.uc.mem_read(s + 9, 1)[0] if size else 0): buffer(emu.u64(s + 0x40) + 0x48 * i, size)
    emu.log(3, obj, len(writes) // 2, *writes)
    return 0
emu.on(0x8051c4e0, blocks)
def buffer_map():
    h = emu.u64(X(0) + 8); emu.log(4, h); return h
emu.on(0x800a8df0, buffer_map)
def flush():
    if emu.u64(X(0)) & 0x200: emu.log(5, emu.u64(X(0) + 8), X(1), X(2))
emu.on(0x800a9510, flush)
INSTANCING = emu.stub(lambda: emu.log(6, X(0), X(1), X(2)))
def create():
    k = X(1) & m32
    v = emu.rng.choice([0] + [emu.items[k]] * 3)
    emu.log(7, X(0), k, X(2), v); return v
CREATE = emu.stub(create)
def submeshes():
    v = emu.rng.choice([0, 1, 2, 5]) if emu.queries_ok else emu.rng.choice([0, 1]); emu.log(8, X(0), X(1) & m32, v); return v
SUBMESHES = emu.stub(submeshes)
LIMIT = emu.stub(lambda: emu.log(9, X(0), X(1) & m32))
def build():
    h = emu.u64(X(1)); emu.log(10, X(0), emu.u64(h + 8), emu.u64(h + 0x10), emu.u64(h + 0x18), emu.u64(X(1) + 8))
emu.on(0x80516f10, build)
OWN = emu.stub(lambda: (lambda v: (emu.log(11, X(0), X(1), v), v)[1])(emu.rng.choice([0, 1, 2, 3])))
emu.on(0x8051d560, lambda: emu.log(12, X(0), X(1), emu.u32(X(2)), emu.u64(X(2) + 8), X(3)))
emu.on(0x809bde10, lambda: emu.log(13, X(0), X(1), emu.s(0)))
def new_anims():
    emu.log(14, X(0), X(1), X(2), emu.controller); return emu.controller
emu.on(0x8005ebe0, new_anims)
emu.on(0x835b16b0, lambda: None)
emu.on(0x809bd550, lambda: emu.log(15, X(0), X(1), X(2), X(3)))
WORLD = emu.stub(lambda: emu.log(16, X(0), *struct.unpack('<12I', emu.uc.mem_read(X(1), 48)), *struct.unpack('<3I', emu.uc.mem_read(X(2), 12))))
SPHERES = emu.stub(lambda: emu.log(17, X(0)))
LISTENER = emu.stub(lambda: emu.log(18, X(0), X(1), X(2)))
emu.on(0x83c62460, lambda: emu.log(19, X(0)))
emu.on(0x83c62470, lambda: emu.log(20, X(0)))

def put(b, at, fmt, *v): struct.pack_into('<' + fmt, b, at, *v)
def skeleton(rng):
    n = rng.choice([1, 2, 5])
    s = emu.rnd(0x40)
    put(s, 4, 'I', rng.getrandbits(32) & ~0x3000)
    bones = bytearray()
    for _ in range(n):
        b = emu.rnd(0x58); put(b, 0x30, '10f', *[rng.uniform(-3, 3) for _ in range(10)]); bones += b
    put(s, 0x10, 'Q', emu.new(bones)); put(s, 0x38, 'H', n)
    return emu.new(s), n
def shape(rng, bones):
    lods = rng.choice([0, 1, 2, 3])
    meshes = bytearray()
    for _ in range(lods or 1):
        m = emu.rnd(0x38); put(m, 0x34, 'H', rng.randrange(5)); meshes += m
    v = emu.rnd(0x58); put(v, 8, 'Q', 0); put(v, 0x4c, 'BB', 0, rng.randrange(3))
    res = emu.rnd(0x6b0); res[0x69c] = rng.randrange(16)
    s = emu.rnd(0x60)
    s[4] &= ~0x0c   # (bits 2 and 3: the camera faces it)
    put(s, 0x10, 'QQ', emu.new(v), emu.new(meshes)); put(s, 0x40, 'QQ', emu.new(emu.rnd(0x20)), emu.new(res))
    put(s, 0x54, 'H', rng.randrange(bones)); put(s, 0x5a, 'BBB', rng.choice([0, 1, 4]), lods, rng.choice([0, 3]))
    return s
def view(rng):
    if rng.random() < 0.2: return 0
    v = emu.rnd(0x48); t = 0
    if rng.random() < 0.85:
        t = emu.textures + 0xe0 * rng.randrange(6) if rng.random() < 0.8 else emu.alloc(0x70)
        text = bytes(rng.randrange(1, 127) for _ in range(rng.choice([0, 1, 7, 20])))
        emu.put(t + 0x60, 'Q', emu.new(struct.pack('<H', len(text)) + text + b'\0'))
    put(v, 0x40, 'Q', t); return emu.new(v)
def material(rng):
    tex, params = rng.choice([0, 1, 3]), rng.choice([0, 1, 33])
    t = emu.rnd(0x50); put(t, 0x4a, 'HH', params, rng.choice([0, 1, 8]))
    source = emu.rnd(0x48); put(source, 0, 'QQ', 0, rng.choice(emu.handles))
    r = emu.rnd(0x220); put(r, 0x1a8, 'Q', emu.new(source))
    m = emu.rnd(0xb0)
    put(m, 0x10, 'QQ', emu.new(q(emu.new(t))), emu.new(q(*[view(rng) for _ in range(tex)], 0)))
    put(m, 0x58, 'Q', emu.new(emu.rnd(0x10))); put(m, 0x88, 'Q', emu.new(r)); put(m, 0x98, 'Q', emu.new(emu.rnd(8 * tex + 8)))
    m[0xa3] = tex; m[0xa2] = rng.randrange(tex + 1)
    return m

def case(rng, out):
    emu.begin(rng)
    emu.handles = [emu.new(emu.rnd(0x200)) for _ in range(4)]
    emu.textures = emu.alloc(0xe0 * 6)
    skel, bones = skeleton(rng)
    shapes, mats, views = rng.choice([0, 1, 2, 3]), rng.choice([0, 1, 2, 3]), rng.choice([0, 1, 1, 2, 4])
    sb, mb = bytearray(), bytearray()
    for _ in range(shapes): sb += shape(rng, bones)
    for _ in range(mats): mb += material(rng)
    settings = emu.new(emu.rnd(0x2b0))
    units = emu.alloc(0x300)      # another unit, so that the list has one
    f = emu.rnd(0x430)
    put(f, 8, 'Q', settings); put(f, 0x3c8, 'I', rng.choice([0, 1, 2]))
    file = emu.new(f)
    link = rng.choice([0x2c8, 0x2e0])
    emu.put(file + 0x418, 'QQIi', rng.choice([file + 0x418, units]), units, rng.randrange(4), link)
    res = emu.rnd(0x78)
    put(res, 0x18, 'Q', skel); put(res, 0x28, 'Q', emu.new(sb)); put(res, 0x38, 'Q', emu.new(mb)); put(res, 0x60, 'Q', file); put(res, 0x6a, 'HH', shapes, mats)
    res = emu.new(res)
    ivt = emu.vtable(v30=SUBMESHES)
    emu.items = []
    for _ in range(shapes):
        it = emu.rnd(0x88); put(it, 0, 'QQ', ivt, 0); put(it, 0x80, 'Q', rng.choice([0, 0, 8])); emu.items.append(emu.new(it))
    table = bytearray(0x400)
    for at, a in {0x20: INSTANCING, 0x1e8: 0x80517330, 0x228: 0x80516f00, 0x250: LIMIT, 0x288: MADE, 0x298: WORLD, 0x2e8: SPHERES, 0x318: CREATE}.items():
        put(table, at, 'Q', a)
    matset = emu.rnd(0x38); put(matset, 8, 'Q', emu.new(emu.rnd(0x14 * mats + 4)))
    lists = rng.random() < 0.3
    emu.queries_ok = not lists
    unit = emu.rnd(0x300)
    unit[0x17] = rng.randrange(1, 17)
    put(unit, 0, 'Q', emu.new(table)); put(unit, 0x38, 'QQ', emu.new(matset), emu.new(emu.rnd(0x100 * views + 4)))
    put(unit, 0x140, 'QQ', 0, 0)
    flags = rng.getrandbits(16)
    put(unit, 0x2fc, 'H', flags & ~0x400 if lists else flags)
    unit = emu.new(unit)
    if rng.random() < 0.6: emu.put(unit + 0x60, 'Q', unit + 0x68)
    emu.controller = emu.alloc(0x48)
    anim = rng.choice([0, 0, emu.alloc(0x48)])
    record = emu.rnd(0x28)
    put(record, 0, 'Qii', res, views, rng.choice([-1, 1, 2, 3])); put(record, 0x10, 'Q', anim)
    record[0x18], record[0x1a], record[0x1b] = rng.choice([0, 1, 1, 2]), rng.choice([1, 2]) if lists else 0, rng.choice([0, 1, 2])
    put(record, 0x20, 'Q', rng.choice([0, emu.alloc(8)]))
    record = emu.new(record)
    heap = emu.new(q(emu.vtable(v30=ALLOC)))
    ctx = emu.new(q(0, heap, emu.alloc(8)))
    scene = emu.rnd(0x1c0)
    put(scene, 0x50, 'Q', rng.choice([0, emu.new(q(emu.vtable(v90=LISTENER)))]))
    scene = emu.new(scene)
    emu.put(0x84ea2780, 'Q', scene); emu.put(0x84e9fca8, 'Q', emu.alloc(0x4c0))
    own = rng.random() < 0.3
    records = emu.rnd(0x88)
    put(records, 0, 'Q', emu.vtable(va0=OWN if own else 0x80517d30)); put(records, 0x28, 'QQ', emu.textures, 0xe0 * 6); put(records, 0x80, 'I', rng.choice([0, 1, 2]))
    mgr = rng.choice([0, emu.new(b'\0' * 0x38 + q(emu.new(records)))])
    emu.put(0x84ea17e8, 'Q', mgr)
    # the shape block: its layout's 15 members
    members, at = bytearray(), 0
    for i in range(15):
        size = [0x40, 4, 4, 4, 4, 12, 4, 12, 4, 4, 0, 0, 0, 0, 0x80][i]
        members += struct.pack('<IIHBB', 1, at, 0, 0, 0); at += size
    for i, t in enumerate([rng.randrange(14) for _ in range(15)]): members[12 * i + 10] = t
    b = emu.rnd(0xa0)
    b = bytearray(0x90) + emu.block(0x180)
    struct.pack_into('<Q', b, 0x90 + 0x10, emu.new(q(emu.new(members)))); b[0xdb] = rng.choice([0, 8, 0x30])
    shape_block = emu.new(b)
    emu.put(emu.u64(0x84cb5a08), 'Q', shape_block)
    emu.mem = emu.new(emu.rnd(0x10000), 0x40)
    emu.put(DATA + 0x40, 'QQQB', mgr, shape_block + 0x90, scene, own)
    emu.run(out, 0, 0x8051c740, (unit, record, ctx))
main(case, emu.report, 1500)
