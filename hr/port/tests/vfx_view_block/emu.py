# Runs the engine's f_8048fee0 (kind 0) and f_8048f840 (kind 1) under unicorn, with their getters and the $parent walks from
# the image. Stubbed: the casts (the result is [object+8]), a flag object's ready count ([object+0x38]), an array's own
# GetItem / GetCount where the case takes a class of its own, the release filter, the name hash and its seed, the thread
# slots and the core's number (all logged). A wait on the ring fails the run: there is one thread. The stack is filled
# with kUnset, so the words the engine leaves unset are known.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_view_block/emu.py <cases.bin> [n] [seed]
import math, struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8048fee0, 0x80490ba8), (0x8048f840, 0x8048fed8)),
          code=((0x8048d940, 0x8048d9a0), (0x8048e900, 0x8048ea60), (0x8048ea00, 0x8048ea58), (0x8048f330, 0x8048f3e8),
                (0x8048f3f0, 0x8048f4d8), (0x80839480, 0x80839530), (0x80722c50, 0x80722d98), (0x811fc010, 0x811fc0f0),
                (0x82bf1860, 0x82bf1910), (0x831c8970, 0x831c8a70), (0x80839a90, 0x80839b40), (0x831db490, 0x831db540)))
UNSET = struct.pack('<I', 0xa5a5a5a5) * 0x400
T_ITEM, T_COUNT, T_FILTER, T_SEED, T_HASH = 1, 2, 3, 4, 5
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
S_READY = emu.stub(lambda: emu.u32(emu.x(0) + 0x38))
def item():
    r = emu.u64(emu.x(0) + 0x18) + 12 * (emu.x(1) & 1); emu.log(T_ITEM, emu.x(0), emu.x(1) & 0xffffffff, r); return r
S_ITEM = emu.stub(item)
def count():
    r = emu.u32(emu.x(0) + 0x24); emu.log(T_COUNT, emu.x(0), r); return r
S_COUNT = emu.stub(count)
def filt():
    r = emu.rng.choice([0, 1]); emu.log(T_FILTER, emu.x(0), emu.x(1), r); return r
S_FILTER = emu.stub(filt)
def seed():
    r = emu.rng.getrandbits(40); emu.log(T_SEED, emu.x(0), r); return r
S_SEED = emu.stub(seed)
def hsh():
    r = emu.rng.choice([0, emu.rng.getrandbits(64)]); emu.log(T_HASH, emu.x(0), emu.x(1), r); return r
emu.on(0x80689bf0, hsh)
for gd in (0x84df44c8, 0x84e5e1b8, 0x84e41660): emu.uc.mem_write(gd, b'\x01')
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84c9e840, 0x84ca2d70): emu.uc.mem_write(imgq(g), b'\x01')
G_FLAGS, G_878, G_STAGE, G_QUEUE = (imgq(a) for a in (0x84c9e180, 0x84c9e878, 0x84c9e8a0, 0x84ca0448))
PLAIN = {8: (0x834b03d0, 0x834b03c0), 12: (0x834afa30, 0x834afa20), 16: (0x834aff20, 0x834aff10)}

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0]))
    struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def array(depth):
    rng = emu.rng
    b = emu.rnd(0x28)
    kind = rng.choice([8, 12, 12, 12, 16, 0])
    it, ct = PLAIN.get(kind, (S_ITEM, S_COUNT))
    if rng.random() < 0.1: ct = S_COUNT
    struct.pack_into('<Q', b, 0, emu.vtable(v78=it, v80=ct))
    struct.pack_into('<Q', b, 0x10, emu.new(array(depth - 1)) if depth and rng.random() < 0.5 else 0)
    n = rng.choice([0, 1, 2, 3])
    struct.pack_into('<Q', b, 0x18, emu.new(b''.join(struct.pack('<f', f32(rng.uniform(-100, 100))) for _ in range(24))))
    struct.pack_into('<i', b, 0x24, n)
    return b
def node(parents):
    rng = emu.rng
    b = emu.rnd(0x90)
    header(b, parents)
    struct.pack_into('<Q', b, 0x38, emu.new(rng.choice([b'\0', b'field\0', b'field\0', b'field\0'])))
    b[0x40:0x68] = array(2)
    struct.pack_into('<7f', b, 0x68, *(f32(rng.uniform(-500, 500)) for _ in range(7)))
    for o in range(0x84, 0x89): b[o] = rng.choice([0, 1, 1])
    return emu.new(b)
def table(objects):
    rng = emu.rng
    n = rng.choice([0, 1, 5, 8])
    slots = bytearray(8 * max(n, 1))
    for i in range(n): struct.pack_into('<II', slots, 8 * i, rng.choice([0, 0xaae0bd8b, 0xaae0bd8b, rng.getrandbits(32) | 1, rng.getrandbits(32) | 1]), rng.randrange(6))
    return (emu.new(slots) if rng.random() < 0.9 else 0), n
def flags():
    rng = emu.rng
    b = emu.rnd(0x100)
    s, n = table(False); struct.pack_into('<QII', b, 0x20, s, 0, n)
    struct.pack_into('<IIQ', b, 0x10, rng.choice([1, 4]), 0, emu.new(emu.rnd(0x18 * 6)))
    s, n = table(True); struct.pack_into('<QII', b, 0x80, s, 0, n)
    objs = bytearray()
    for _ in range(6):
        o = emu.rnd(0x40); struct.pack_into('<Q', o, 0, emu.vtable(v20=S_READY))
        struct.pack_into('<Q', o, 0x28, emu.new(struct.pack('<I', rng.choice([0, 1, 2, 3])))); struct.pack_into('<i', o, 0x38, rng.choice([0, 1, 2, -1])); objs += o
    struct.pack_into('<IIQ', b, 0x70, rng.choice([1, 4]), 0, emu.new(objs))
    return emu.new(b)
T_TLS, T_CORE = 6, 7
def tls():
    r = emu.tls.get(emu.x(0) & 0xffffffff, 0); emu.log(T_TLS, emu.x(0) & 0xffffffff, r); return r
emu.on(0x83c61cf0, tls)
def core():
    r = emu.rng.randrange(8); emu.log(T_CORE, r); return r
emu.on(0x83c61f60, core)
emu.on(0x83c61e50, lambda: None)
def waited(): raise RuntimeError('a wait')
emu.on(0x8012f790, waited)
G_GSYS, G_TIMER, G_THREADS, G_REGISTRY, G_CORESLOT, G_VFX = 0x84e41668, *(imgq(a) for a in (0x84c9e890, 0x84c9dc40, 0x84cb4890, 0x84ca78d0, 0x84ca2bc8))
STAGES = [b'HyruleField_Adult', b'HyruleField_Child', b'KakarikoVillage', b'Dungeon', b'', b'HyruleField', b'DungeonB', b'Kokiri']

def stage(params):
    rng = emu.rng
    made = []
    for _ in range(rng.choice([1, 2, 3])):
        b = emu.rnd(0x3d8); header(b, made)
        struct.pack_into('<Q', b, 0x100, emu.new(rng.choice(STAGES) + bytes(8)))
        struct.pack_into('<Q', b, 0x168, rng.choice(params))
        b[0x371] = rng.choice([0, 1, 1]); b[0x3c5] = rng.choice([0, 1, 1])
        made.append(emu.new(b))
    cast = made[-1] if rng.random() < 0.9 else 0
    emu.put(made[-1] + 8, 'Q', cast)   # (the cast's result; not 0 also says it has a parent)
    r = emu.rnd(0x168)
    struct.pack_into('<Qi', r, 0x38, emu.new(b'stage/name\0\0\0\0\0\0'), 12)
    struct.pack_into('<Q', r, 0x150, made[-1] if rng.random() < 0.9 else 0)
    struct.pack_into('<I', r, 0x164, rng.choice([0, 1, 5]))
    o = emu.rnd(0x40); struct.pack_into('<Q', o, 0x38, emu.new(r) if rng.random() < 0.9 else 0)
    return emu.new(o)
def queue():
    rng = emu.rng
    b = emu.rnd(0x80)
    f = emu.new(q(emu.vtable(v20=S_FILTER)))
    struct.pack_into('<Q', b, 0x18, f)
    struct.pack_into('<i', b, 0x60, 4); struct.pack_into('<Q', b, 0x68, emu.new(bytes(32)))
    struct.pack_into('<ii', b, 0x70, *rng.choice([(0, 0), (3, 1), (4, 0), (5, 1)]))
    return emu.new(b)

def floats(n, r): return struct.pack('<%df' % n, *(f32(emu.rng.uniform(-r, r)) for _ in range(n)))
def rotation(rng):
    v = [rng.gauss(0, 1) for _ in range(4)]; n = math.sqrt(sum(a * a for a in v)); w, x, y, z = (a / n for a in v)
    return [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
            [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
def timer():
    rng, b = emu.rng, emu.rnd(0x1c8)
    for o in (0, *range(0x20, 0x140, 0x30)): struct.pack_into('<f', b, o, rng.choice([0.5, 1.0, 2.0, 3.0]))
    struct.pack_into('<I', b, 0x1c4, rng.choice([0, 1, 1, 1]))
    jobs = emu.rnd(0x70); ids = [0x100 + i for i in range(6)]
    struct.pack_into('<6I', jobs, 0x20, *ids); struct.pack_into('<I', jobs, 0x68, 0x200)
    system = emu.rnd(0x458); struct.pack_into('<Q', system, 0x80, emu.new(jobs) if rng.random() < 0.9 else 0); struct.pack_into('<I', system, 0x450, 0x300)
    registry = emu.rnd(0x50); struct.pack_into('<I', registry, 0x48, 11)
    thread = emu.rnd(0xd8)
    struct.pack_into('<I', thread, 0xa8, rng.choice([*ids, 0x200, 0x300, 0x300, 0x400])); struct.pack_into('<I', thread, 0xd0, rng.choice([0x10] * 8 + [0x11, 0]))
    emu.tls = {11: emu.new(thread) if rng.random() < 0.9 else 0, 12: rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8])}
    return [emu.new(b), emu.new(system), emu.new(registry)], rng.choice([12, 12, 13])
def gsys(blocks, count):
    rng, b = emu.rng, bytearray(emu.rng.randbytes(0xf310))
    b[0x310:0x31c] = floats(3, 100); b[0x31c:0x39c] = floats(32, 10)
    for o, n in ((0x3a8, 3), (0x3d8, 6), (0x46c, 2), (0x478, 3), (0x4e4, 1), (0xeea4, 16)): b[o:o + 4 * n] = floats(n, 100)
    struct.pack_into('<IIQ', b, 0xf2c0, count, 0, blocks)
    cap = rng.choice([0, 1, 2, 4, 8, 8, 16]); slots = max(cap, 1)
    read = rng.choice([0, 5, 0xfffffffe, rng.randrange(1 << 40)])
    used = rng.randrange(slots + 1) if cap else 0   # (without a capacity a slot is never free again)
    s = bytearray(emu.rng.randbytes(16 * slots))
    for i in range(slots):
        point = emu.new(floats(3, 200) + floats(1, 5))
        if rng.random() < 0.1: point = 0 if i < used else point
        struct.pack_into('<QQ', s, 16 * ((read + i) & (slots - 1)), point if i < used else 0, read + i + (1 if i < used else 0))
    struct.pack_into('<iIQQQ', b, 0xf2e8, cap, 0, emu.new(s), read, read + used)
    return emu.new(b)
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST, v60=S_SEED)
    emu.st = None
    emu.uc.mem_write(STK + 0x80000 - 0x1000, UNSET)
    made = []
    for _ in range(rng.choice([1, 2, 3])): made.append(node(made))
    g = [flags(), emu.new(emu.rnd(0x128)), stage(made), queue()]
    emu.put(g[1] + 0x120, 'I', rng.choice([0, 0, 0x200, 0x100]))
    for a, v in zip((G_FLAGS, G_878, G_STAGE, G_QUEUE), g): emu.put(a, 'Q', v)
    frame, slot = timer()
    for a, v in zip((G_TIMER, G_THREADS, G_REGISTRY), frame): emu.put(a, 'Q', v)
    emu.put(G_CORESLOT, 'I', slot)
    vfx = bytearray(emu.rng.randbytes(0x1a88)); vfx[0x1a68:0x1a88] = floats(8, 10); vfx = emu.new(vfx); emu.put(G_VFX, 'Q', vfx)
    count = rng.choice([0, 1, 2, 3])
    blocks = emu.new(b''.join(bytes(emu.block(0x1d0)) for _ in range(max(count, 1))))
    state = gsys(blocks, count); emu.put(G_GSYS, 'Q', state)
    emu.uc.mem_write(DATA + 8, q(*g, *frame, slot, vfx, *(made + [0] * (3 - len(made)))))
    if rng.random() < 0.35:
        o = emu.new(emu.rnd(0x20))
        emu.run(out, 1, 0x8048f840, [o, o + 16, made[-1]], [fb(rng.uniform(-110, 110))]); return
    light = emu.new(floats(20, 10)) if rng.random() < 0.8 else 0
    camera = bytearray(emu.rng.randbytes(0x480)); rot = rotation(rng)
    position = struct.unpack('<3f', emu.uc.mem_read(state + 0x310, 12))
    far = rng.choice([0.05, 0.4, 0.4, 1, 30])
    move = [p + rng.uniform(-far, far) for p in position]
    camera[0:0x30] = floats(12, 5)
    world = [v for r, m in zip(rot, move) for v in r + [m]] if rng.random() < 0.9 else [v for m in move for v in (0.0, 0.0, 0.0, m)]
    camera[0x30:0x60] = struct.pack('<12f', *world)
    camera[0x1a8:0x1e8] = floats(16, 3)
    view = bytearray(emu.rnd(0x20)); struct.pack_into('<Q', view, 0x18, emu.new(camera))
    emu.run(out, 0, 0x8048fee0, [state, rng.choice([0, 1, 2, 5]), light, emu.new(view)])
main(case, emu.report, 1500)
