# Runs the engine's scene_env_height_map_params 0x8048ea60 (kind 0) and scene_env_height_map_params_b 0x8048f4e0 (kind 1)
# under unicorn, with their getters and the $parent walks from the image. Stubbed: the casts (the result is [object+8]),
# a flag object's ready count ([object+0x38]), an array's own GetItem / GetCount where the case takes a class of its own
# (logged), the release filter, the name hash and its seed (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/height_map/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x8048ea60, 0x8048f328), (0x8048f330, 0x8048f3e8), (0x8048ea00, 0x8048ea58), (0x8048f4e0, 0x8048f840)),
          code=((0x8048e900, 0x8048ea60), (0x8048f3f0, 0x8048f4d8), (0x80839480, 0x80839530), (0x80722c50, 0x80722d98),
                (0x811fc010, 0x811fc0f0), (0x82bf1860, 0x82bf1910), (0x831c8970, 0x831c8a70), (0x80839a90, 0x80839b40),
                (0x831db490, 0x831db540)))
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
def stage():
    rng = emu.rng
    made = []
    for _ in range(rng.choice([1, 2])):
        b = emu.rnd(0x3c8); header(b, made)
        struct.pack_into('<I', b, 0x2c4, rng.choice([4, 7, 7, 15, 0])); b[0x3b9] = rng.choice([0, 1])
        made.append(emu.new(b))
    cast = made[-1] if rng.random() < 0.9 else 0
    emu.put(made[-1] + 8, 'Q', cast)   # (the cast's result; not 0 also says it has a parent)
    r = emu.rnd(0x168)
    struct.pack_into('<Qi', r, 0x38, emu.new(b'stage/name\0\0\0\0\0\0'), 12)
    struct.pack_into('<Q', r, 0x150, made[-1] if rng.random() < 0.9 else 0)
    struct.pack_into('<I', r, 0x164, rng.choice([0, 1, 5]))
    o = emu.rnd(0x40); struct.pack_into('<Q', o, 0x38, emu.new(r) if rng.random() < 0.85 else 0)
    return emu.new(o)
def queue():
    rng = emu.rng
    b = emu.rnd(0x80)
    f = emu.new(q(emu.vtable(v20=S_FILTER)))
    struct.pack_into('<Q', b, 0x18, f)
    struct.pack_into('<i', b, 0x60, 4); struct.pack_into('<Q', b, 0x68, emu.new(bytes(32)))
    struct.pack_into('<ii', b, 0x70, *rng.choice([(0, 0), (3, 1), (4, 0), (5, 1)]))
    return emu.new(b)

def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST, v60=S_SEED)
    emu.st = None
    made = []
    for _ in range(rng.choice([1, 2, 3])): made.append(node(made))
    g = [flags(), emu.new(emu.rnd(0x128)), stage(), queue()]
    emu.put(g[1] + 0x120, 'I', rng.choice([0, 0x200, 0x100]))
    for a, v in zip((G_FLAGS, G_878, G_STAGE, G_QUEUE), g): emu.put(a, 'Q', v)
    emu.uc.mem_write(DATA + 8, q(*g))
    o = emu.alloc(0x20)
    emu.uc.mem_write(o, bytes(emu.rnd(0x20)))
    y = fb(rng.uniform(-110, 110))
    if rng.random() < 0.7: emu.run(out, 0, 0x8048ea60, [o, o + 16, made[-1], rng.choice([0, 1, 0x100, 0x101])], [y])
    else: emu.run(out, 1, 0x8048f4e0, [o, o + 16, made[-1]], [y])
main(case, emu.report, 3000)
