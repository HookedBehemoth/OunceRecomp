# Runs two functions of the bake streaming under unicorn: kind 0 the dropping of the files 0x80b59d10, kind 1 a new
# stage's set-up 0x80845540, with the parameters' getters and the switch list's 0x83b11c10 from the image.
# Stubbed (logged): the release filter, hash and seed, the mutex, the frees, the probes' functions, the config's load and
# cancel, the bake lights' request; the formatting is done here. The set-up's size warning is left out.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/bake_stage/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80b59d10, 0x80b59e58), (0x80b59c30, 0x80b59c68), (0x80845540, 0x80845d74), (0x803fb960, 0x803fbc80), (0x83b11c10, 0x83b11c58)),
          code=((0x8083fa70, 0x8083fb30), (0x8083f760, 0x8083f7c0), (0x8083b5f0, 0x8083b650), (0x83297800, 0x832978c0), (0x832975d0, 0x832976b0), (0x80a783a0, 0x80a78420)))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
for g in (0x84c9e840, 0x84c9e858): emu.uc.mem_write(imgq(g), b'\x01')
G_QUEUE, G_PROBES, G_BAKE, G_PLAYER = (imgq(a) for a in (0x84ca0448, 0x84ca0fa8, 0x84ca75f0, 0x84c9e740))
T_FILTER, T_SEED, T_HASH, T_LOCK, T_UNLOCK, T_FREE, T_DELETE, T_END, T_CANCEL, T_LOAD, T_SCENE, T_LIGHTS = range(1, 13)
def raw(a): return bytes(emu.uc.mem_read(a, 0x200)).split(b'\0')[0]
def text(a): return struct.unpack('<9Q', (raw(a) + bytes(72))[:72])
def logged(tag, n, result=None):
    def f():
        r = result() if result else 0
        emu.log(tag, *(emu.x(i) for i in range(n)), r); return r
    return f
bit = lambda: emu.rng.choice([0, 1, 1])
S_CAST = emu.stub(lambda: emu.u64(emu.x(0) + 8))
S_FILTER = emu.stub(logged(T_FILTER, 2, bit)); S_SEED = emu.stub(logged(T_SEED, 1, lambda: emu.rng.getrandbits(40)))
emu.on(0x80689bf0, logged(T_HASH, 2, lambda: emu.rng.choice([0, emu.rng.getrandbits(64)])))
emu.on(0x83c62460, logged(T_LOCK, 1)); emu.on(0x83c62470, logged(T_UNLOCK, 1))
emu.on(0x805034e0, logged(T_FREE, 1)); S_DELETE = emu.stub(logged(T_DELETE, 1)); emu.on(0x80b59e60, logged(T_END, 1, bit))
emu.on(0x8071e280, logged(T_CANCEL, 1)); emu.on(0x80cb1480, lambda: None)
def empty():
    a = emu.x(0); emu.put(a, 'Qi', a + 0xc, 0x80); emu.uc.mem_write(a + 0xc, bytes(0x80))
emu.on(0x80a0a100, empty)
def fmt():
    buf, size = emu.u64(emu.x(0)), emu.u32(emu.x(0) + 8)
    s = raw(emu.x(1)).replace(b'%%', b'\1').replace(b'%s', raw(emu.x(2))).replace(b'\1', b'%')
    emu.uc.mem_write(buf, s[:size - 1] + b'\0'); return min(len(s), size - 1)
emu.on(0x80062b70, fmt)
def load():
    r = emu.x(1); emu.log(T_LOAD, emu.x(0), emu.u32(r) & 0xffff, *text(emu.u64(r + 8)), *text(emu.u64(r + 0x10)))
emu.on(0x801b4870, load)
def scene():
    r = emu.x(1); emu.log(T_SCENE, emu.x(0), *text(emu.u64(r)), *struct.unpack('<11I', bytes(emu.uc.mem_read(r + 8, 0x2c))), emu.u32(r + 0x34) & 0xffff, emu.u64(r + 0x38))
emu.on(0x80fd2c00, scene)
emu.on(0x82d03180, lambda: emu.log(T_LIGHTS, emu.x(0), *text(emu.u64(emu.x(1)))))

def header(b, parents):
    rng = emu.rng
    struct.pack_into('<QQ', b, 0, emu.vt, rng.choice([1] * 6 + [0])); struct.pack_into('<QQ', b, 0x10, 0, 0)
    if not parents or rng.random() < 0.1: return
    gen = rng.getrandbits(32)
    obj = emu.new(q(emu.vt, rng.choice(parents + parents + [0])))
    blk = emu.new(struct.pack('<QII', rng.choice([obj, obj, obj, 0]), 0, gen if rng.random() < 0.9 else gen ^ 1))
    struct.pack_into('<QQI', b, 0x10, rng.choice([1, 1, 1, 0]), blk, gen)
def chain(n, make, own):
    made = []
    for _ in range(n):
        b = make(); header(b, made)
        for o in own: b[o] = (b[o] & 0xfe) | emu.rng.choice([0, 1, 1])
        made.append(emu.new(b))
    return made[-1]
def resource(obj, refs):
    rng, b = emu.rng, emu.rnd(0x180)
    name = b'Game/Name' + bytes(7); struct.pack_into('<Qi', b, 0x38, emu.new(name), len(name))
    struct.pack_into('<QQI', b, 0x150, obj, rng.choice([0, 0x10500000, 0x10500001]), 0)
    struct.pack_into('<I', b, 0x164, refs if obj else refs + 4); return emu.new(b)
def queue():
    rng, b = emu.rng, emu.rnd(0x80)
    struct.pack_into('<Q', b, 0x18, emu.new(q(emu.vtable(v20=S_FILTER))))
    struct.pack_into('<i', b, 0x60, 4); struct.pack_into('<Q', b, 0x68, emu.new(bytes(32)))
    struct.pack_into('<ii', b, 0x70, *rng.choice([(0, 0), (3, 1), (4, 0), (5, 1)])); return emu.new(b)
def string(b, o, text):
    """a FixedSafeString<256> at o of the object (its buffer made apart; what a buffer holds past the text is 0)"""
    struct.pack_into('<Qi', b, o, emu.new(text + bytes(256 - len(text))), 256)

NAMES = [b'HyruleField_Adult', b'HyruleField_Child', b'Game/Banc/Kokiri.game.bgyml', b'Game\\Banc/a.b/Deku', b'Game/HyruleField_Adult.x', b'.x', b'', b'a/', b'/x.y.z', b'a\\b.c']
def stage():
    b, rng = emu.rnd(0x3d8), emu.rng
    struct.pack_into('<6i', b, 0x70, *(rng.choice([-125, 250, 1000, 33]) for _ in range(6)))
    struct.pack_into('<Q', b, 0x90, emu.new(rng.choice(NAMES) + bytes(8)))
    struct.pack_into('<i', b, 0x29c, rng.choice([0, 1, 2, 3, -1])); struct.pack_into('<i', b, 0x2e8, rng.choice([0, 1, 2, 2, 3, -1]))
    b[0x34f] = rng.choice([0, 1, 1, 2]); return b
def named(obj, refs):
    a = resource(obj, refs); name = emu.rng.choice(NAMES); pad = emu.rng.choice([0, 0, 3])
    emu.put(a + 0x38, 'Qi', emu.new(name + bytes(8)), len(name) + 1 + pad); return a
def case(rng, out):
    emu.begin(rng)
    emu.vt = emu.vtable(v0=S_CAST, v60=S_SEED)
    stages = chain(rng.choice([1, 2, 3]), stage, (0x88, 0x89, 0x38e, 0x38f, 0x390, 0x394))
    m = emu.rnd(0x400)
    for o, size in ((0x20, 256), (0x140, 256), (0x2d8, 256)): struct.pack_into('<Qi', m, o, emu.new(b'old' + bytes(size - 3)), size)
    old = lambda: named(rng.choice([stages, stages, 0]), rng.choice([1, 2, 5]))
    struct.pack_into('<QQ', m, 0x130, rng.choice([named(stages, 2)] * 8 + [named(0, 3), 0]), rng.choice([0, old()]))
    struct.pack_into('<iiQQQ', m, 0x250, rng.choice([0, 0, 1, 2, -1]), 0, 0, 0, rng.choice([0, old()]))
    n = rng.choice([0, 1, 4, 16]); slots = bytearray()
    for _ in range(max(n, 1)):
        s = emu.rnd(0x158); s[0], s[1] = rng.choice([0, 0, 1, 2]), rng.choice([0, 1]); slots += s
    struct.pack_into('<iIQ', m, 0x270, n, 0, emu.new(bytes(rng.choice([0, 1, 1, 2]) for _ in range(max(n, 1)))))
    struct.pack_into('<iIQ', m, 0x290, rng.choice([n, n, max(n - 1, 0)]), 0, emu.new(slots))
    state = emu.rnd(0x40); struct.pack_into('<Q', state, 0, emu.vtable(v8=S_DELETE)); struct.pack_into('<Q', state, 0x18, rng.choice([0, emu.new(bytes(16))])); state = emu.new(state)
    struct.pack_into('<QQ', m, 0x3e8, 0, rng.choice([0, state, state])); m[0x3f8] = rng.choice([0, 1, 7])
    probes = emu.rnd(0xb0); struct.pack_into('<QQ', probes, 0x98, rng.choice([0, emu.new(emu.rnd(0x10))]), emu.new(bytes(0x170)))
    lights = emu.rnd(0x30); struct.pack_into('<i', lights, 0x28, rng.choice([0, 1, 2, 3]))
    scene = bytearray(0xc78); struct.pack_into('<Q', scene, 0xc70, emu.new(lights))
    player = bytearray(0x1f0); struct.pack_into('<Q', player, 0x1e8, rng.choice([0] + [emu.new(scene)] * 4))
    def item():
        b = emu.rnd(0xa8); b[0xa4] = rng.choice([0, 0, 0, 0, 2, 1, 3]); return emu.new(b)
    items = [item() for _ in range(rng.randrange(4))]
    sw = emu.rnd(0x50); struct.pack_into('<iiQQ', sw, 0x28, len(items), len(items), emu.new(q(*items)) if items else 0, item())
    bake = emu.rnd(0x1f8); bake[0x118] = rng.choice([0, 0, 0xf7, 8, 255]); struct.pack_into('<Q', bake, 0x1f0, rng.choice([0] + [emu.new(sw)] * 4))
    g = (queue(), emu.new(probes), emu.new(bake), emu.new(player))
    for a, v in zip((G_QUEUE, G_PROBES, G_BAKE, G_PLAYER), g): emu.put(a, 'Q', v)
    emu.uc.mem_write(DATA + 8, q(*g, state))
    kind = rng.choice([0, 1, 1])
    emu.run(out, kind, (0x80b59d10, 0x80845540)[kind], [emu.new(m)])
main(case, emu.report, 3000)
