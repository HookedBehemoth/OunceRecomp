# Writes the cases for host_libs.cpp (what is tested and what is stubbed: its head comment).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/scene_frame_jobs/emu.py <cases.bin> [n] [seed]
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import math, struct
from arena import Emu, bf, f32, fb, main

JOBS = 0x831f25a0
e = Emu([(JOBS, 0x831f2ba8), (0x831f6180, 0x831f6208), (0x831f9f40, 0x831f9fac), (0x803533a0, 0x803533fc), (0x80353400, 0x8035345c),
         (0x80353460, 0x8035355c), (0x80353670, 0x80353804)], [(0x8034d790, 0x8034d860), (0x831c8a10, 0x831c8ac0)])
W = (1 << 32) - 1
T_LOCK, T_UNLOCK, T_BE8, T_ACTORS, T_WATER, T_FREE, T_PROBE, T_UNIT, T_DOF, T_FIND, T_SET, T_WHITE, T_BEGIN, T_SSAO, T_LIGHTS, T_SHADING, T_VISIBILITY, T_CAST = range(1, 19)
def on(a, tag, n): e.on(a, lambda: e.log(tag, *[e.x(i) & m for i, m in enumerate(n)]))
L = (1 << 64) - 1
on(0x83c62460, T_LOCK, (L,)); on(0x83c62470, T_UNLOCK, (L,))
on(0x8002b300, T_BE8, (L,)); on(0x80356530, T_ACTORS, (L,)); on(0x80357ec0, T_WATER, (L, L)); on(0x831e4400, T_FREE, (L, L))
e.on(0x80354390, lambda: e.log(T_PROBE, e.x(0), *[e.u32(e.x(1) + 4 * i) for i in range(3)]))
on(0x8034d860, T_UNIT, (L,)); on(0x80351da0, T_DOF, (L,)); on(0x80355d20, T_WHITE, (L,)); on(0x80364ac0, T_BEGIN, (L, L, L))
on(0x80350840, T_SSAO, (L,)); on(0x803521d0, T_LIGHTS, (L, W, L)); on(0x80354060, T_VISIBILITY, (L,))
e.on(0x80357060, lambda: e.log(T_SHADING, e.x(0), e.x(1) & W, e.u32(e.x(0) + 0x37c)))
e.on(0x831f7cf0, lambda: None)   # (writes a text nobody reads)
e.on(0x8034f440, lambda: None)   # (dead)
e.on(0x83c61d80, lambda: e.set_s(0, fb(f32(math.fmod(bf(e.s(0)), bf(e.s(1)))))))
def find():
    name = bytes(e.uc.mem_read(e.u64(e.x(2)), 27))
    assert name == b'p_dynamic_resolution_ratio\0'
    e.log(T_FIND, e.x(0), e.x(1) & W, e.found); return e.found
s_find, s_set = e.stub(find), e.stub(lambda: e.log(T_SET, e.x(0), e.x(1) & W, e.x(2) & W, e.s(0)))
def cast(): e.log(T_CAST, e.x(0), e.cast_ok); return e.x(0) if e.cast_ok else 0
s_cast = e.stub(cast)

def queue(rng): return e.new(e.rnd(0x100))
def parameters(rng, depth=0):
    p = e.rnd(0x1f8)
    struct.pack_into('<4ff', p, 0x188, *(rng.uniform(-4, 4) for _ in range(5)))
    p[0x1e2], p[0x1e3] = rng.choice([0, 1, 2, 3]), rng.choice([0, 1, 2, 3])
    link = 0
    if depth < 2 and rng.random() < .7:
        generation = rng.getrandbits(32)
        link = e.new(struct.pack('<QII', rng.choice([0, 1, 1, 1]) * parameters(rng, depth + 1), 0, generation))
        struct.pack_into('<I', p, 0x20, rng.choice([generation, generation, generation, 5]))
    struct.pack_into('<QQ', p, 0x10, rng.choice([0, 1, 1]), link)
    struct.pack_into('<Q', p, 0, e.vtable(v0=s_cast))
    return e.new(p)

def case(rng, out):
    e.begin(rng)
    e.found, e.cast_ok = rng.choice([-1 & W, 0, 3]), rng.choice([0, 1, 1])
    new = lambda n: e.new(e.rnd(n))
    scene = new(0x1600)
    num = rng.choice([1, 2, 3]); views = rng.choice([0, 1, 2, 4])
    pipeline = new(0x3b88)
    e.put(pipeline + 0x130, 'i', rng.choice([views, views, -1])); view = new(0x5548 * max(views, 1)); e.put(pipeline + 0x138, 'Q', view)
    for v in range(max(views, 1)):
        holder = new(0x100); e.put(holder + 0x88, 'H', rng.choice([0, 1, 2, 3])); e.put(view + 0x5548 * v + 0x5f0, 'Q', rng.choice([0, holder, holder]))
    e.put(pipeline + 0x3b14, 'B', rng.choice([0, 1, 0xff])); e.put(pipeline + 0x3b18, 'B', rng.choice([0, 0x20, 0xdf]))
    e.put(pipeline + 0x3b40, 'f', rng.choice([0.0, 1e-5, 1.0, 2.0, -1.0, rng.uniform(0, 3)]))
    config = e.rnd(0x50); entry = bytearray(0x53d8)
    top = rng.choice([0.0, 16.0]); struct.pack_into('<4f', entry, 0x3a10, 0, top, 100, top + rng.choice([900.0, 720.0, 1080.0, rng.uniform(10, 3000)]))
    struct.pack_into('<Q', config, 0x10, e.new(entry)); e.put(pipeline + 0x1b70, 'Q', e.new(config))
    capacity = rng.choice([0, 1, 4]); e.put(pipeline + 0x32b0, 'iiQ', rng.choice([0, 0, capacity]), capacity, new(0x40))
    # the probes' units, in a ring of nodes
    probes = new(0x1300); pool = probes + 0x848
    count = rng.choice([0, 1, 2, 3, 3, 4, 5, 6, 7]); units = [new(0x2d80) for _ in range(count)]
    ring = [pool + 0x228] + [a + 0x40 for a in units]
    for i, a in enumerate(ring): e.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])
    e.put(pool + 0x238, 'Ii', count, 0x40)
    for a in units:
        e.put(a + 0x2d78, 'I', rng.getrandbits(32))
        for at in (0x180, 0x188, 0x190, 0x198, 0x2d70): e.put(a + at, 'Q', rng.choice([0, 0, a] if at > 0x188 else [0, a, a]))
    linked = [a + 0x50 for a in units if rng.random() < .3]
    ring = [pool + 0x240] + linked
    for i, a in enumerate(ring): e.put(a, 'QQ', ring[i - 1], ring[(i + 1) % len(ring)])
    e.put(pool + 0x250, 'ii', len(linked), 0x50)
    e.put(pipeline + 0x30f0, 'Q', probes)
    for o in (0xbe8, 0xba0, 0xba8, 0xc60, 0xcc0, 0xcc8, 0xb38, 0xc08, 0xa50, 0x9a8): e.put(scene + o, 'Q', e.alloc(0x40))
    e.put(scene + 0xc28, 'Q', rng.choice([0, e.alloc(0x40)]))
    e.put(scene + 0xb08, 'Q', e.new(e.rnd(0x18) + struct.pack('<Q', queue(rng))))
    cascades = e.rnd(0x7408 * num); e.put(scene + 0xb28, 'Q', e.new(struct.pack('<QQIIQ', 0, 0, num, 0, e.new(cascades))))
    textures = b''.join(e.rnd(0x10) + struct.pack('<QQ', new(0x308), 0) for _ in range(num))
    e.put(scene + 0xbd8, 'Q', e.new(struct.pack('<QIIQ', 0, num, 0, e.new(textures))))
    records = b''.join(struct.pack('<f', rng.uniform(-5, 5)) + bytes(e.rnd(0x24)) for _ in range(num))
    e.put(scene + 0xb78, 'Q', e.new(struct.pack('<QIIQ', 0, num, 0, e.new(records))))
    e.put(scene + 0xecc, 'f', rng.uniform(-5, 5))
    probe = new(0x50); e.put(scene + 0xbf0, 'Q', probe)
    holder = new(0x100); e.put(holder + 0x88, 'H', rng.choice([0, 1, 2, 3, 3, 3, 0xffff]))
    e.put(scene + 0x990, 'Q', e.new(struct.pack('<Q', rng.choice([0, holder, holder])) + bytes(0x20)))
    e.put(scene + 0xe20, 'Q', rng.getrandbits(64) & ~(rng.getrandbits(1) << 18))
    light = e.rnd(0x1b0)
    for o in range(0x128, 0x138, 4): struct.pack_into('<f', light, o, rng.uniform(-3, 3))
    for o in (0x150, 0x154, 0x158, 0x15c, 0x178): struct.pack_into('<f', light, o, rng.uniform(-3, 3))
    e.put(scene + 0xa20, 'Q', rng.choice([0] + [e.new(light)] * 5))
    e.uc.mem_write(scene + 0xa28, bytes(light[0x128:0x138])); e.uc.mem_write(scene + 0xa38, bytes(light[0x150:0x160])); e.uc.mem_write(scene + 0xa48, bytes(light[0x178:0x17c]))
    if rng.random() < .7:
        for _ in range(rng.choice([1, 1, 2])): e.put(scene + rng.choice(range(0xa28, 0xa4c, 4)), 'f', 9.0)
    if rng.random() < .1: e.put(scene + 0xa28, 'f', float('nan'))
    blocks = e.rnd(0x68); struct.pack_into('<Q', blocks, 0x58, queue(rng)); blocks[0x48] = rng.choice([0, 1, 2, 3])
    e.put(scene + 0xc18, 'Q', e.new(blocks))
    e.put(scene + 0xbf8, 'Q', e.new(struct.pack('<I', rng.choice([0, 0, 1, 6, 7])) + e.rnd(12)))
    stars = new(0x7f0); e.put(stars + 0x3b0, 'f', rng.choice([.5, 1.0, rng.uniform(.01, 4)])); e.put(stars + 0x540, 'f', rng.uniform(0, 3)); e.put(stars + 0x7e8, 'B', rng.choice([0, 1, 2, 3]))
    e.put(scene + 0xc38, 'Q', stars)
    e.put(scene + 0xd28, 'Q', e.new(bytes(0x150) + struct.pack('<Q', parameters(rng))))
    e.put(scene + 0x978, 'Q', e.new(struct.pack('<Q', e.new(bytes(0xe0) + struct.pack('<Q', s_find) + bytes(0x40) + struct.pack('<Q', s_set)))))
    white = new(0xd0); e.put(scene + 0xc68, 'Q', white); e.put(scene + 0xb98, 'Q', new(0x40))
    e.put(scene + 0xc00, 'Q', new(0x3c0))
    # the shadow boxes
    boxes = e.rnd(0xf0); used = rng.choice([0, 1, 4, 9, 9, 40, 40]); time = rng.uniform(.5, 4)
    made, expired = [], rng.random() < .3   # (all of them: more than are given back in a frame)
    for _ in range(used):
        b = e.rnd(0x70); struct.pack_into('<I', b, 0x10, rng.choice([1, 2]) if expired else rng.choice([0, 1, 1, 2, 2, 3]))
        struct.pack_into('<2f', b, 0x60, 9.0 if expired else rng.choice([0.0, 0.0, 1e-5, 1.0, time, rng.uniform(0, 6)]), rng.choice([0.0, .25, 1.0, rng.random()])); made.append(e.new(b))
    struct.pack_into('<I', boxes, 0xc8, used); struct.pack_into('<Q', boxes, 0xd0, e.new(struct.pack('<%dQ' % used, *made) or bytes(8)))
    struct.pack_into('<iiQf', boxes, 0xd8, 5, rng.choice([0, 2, 8, 64]), e.new(bytes(0x200)), time); boxes[0x30] &= ~0x40
    e.put(scene + 0xb60, 'Q', e.new(boxes))
    # the engine's globals
    graphics = new(0x2f0); e.put(graphics + 0x1e8, 'Q', scene if rng.random() < .5 else e.new(bytes(0xbf0) + struct.pack('<Q', new(0x50))))
    for o in (0xbf0,): pass
    timer = new(0x40); e.put(timer + 0x18, 'f', rng.uniform(0, 2))
    last = new(0x1f0); system = new(0x50)
    e.put(0x84e5e258, 'Q', graphics); e.put(0x84eb4b20, 'Q', timer)
    e.put(0x84ca7c50, 'Q', e.new(struct.pack('<Q', last))); e.put(0x84ca2d50, 'Q', e.new(struct.pack('<Q', system)))
    guard = e.new(struct.pack('<QQ', 1, 0)); e.put(0x84ca99e8, 'Q', guard); e.put(0x84ca99e0, 'Q', guard + 8)
    variant = rng.choice([0] * 12 + [1, 1, 2]); stage = rng.choice([0] * 9 + [1, 2, 2, 3])
    job = rng.randrange(-1, 0x10)
    if variant == 1 or stage: job = rng.choice([0, 1, 1, 2, 2, 3, 4])
    elif rng.random() < .5: job = rng.choice([2, 2, 3, 3, 3, 6, 4])
    event = e.new(struct.pack('<QIIiI', pipeline, stage, variant, job, 0))
    e.run(out, 0, JOBS, (scene, event, graphics, timer, last + 0x1e5, system, e.cast_ok))

main(case, e.report, 4000)
