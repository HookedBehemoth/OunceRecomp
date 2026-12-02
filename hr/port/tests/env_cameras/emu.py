# Runs the engine's f_80493d90 under unicorn, with the projection's matrix update (sead_persp_proj_inline_a 0x8025b910 and
# the classes' functions) from the image and tanf computed here. The cast's result is the case's (at +0x10 of the arena).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/env_cameras/emu.py <cases.bin> [n] [seed]
import sys, math, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80493d90, 0x80494014),), code=((0x8025b910, 0x8025bd00), (0x834a5a00, 0x834a7000)))
emu.on(PLT_TANF, lambda: emu.set_s(0, fb(f32(math.tan(bf(emu.s(0)))))))
S_CAST = emu.stub(lambda: emu.u64(DATA + 0x10))
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
emu.uc.mem_write(imgq(0x84c9fea8), b'\x01')
G_MODE = imgq(0x84ca5858)
NEAR, FAR, FOVY, ASP, OFF = (imgq(a) for a in (0x84cb4c58, 0x84cb4c60, 0x84cb4c68, 0x84cb4c70, 0x84cb4c78))
M_PERSP, ROT = imgq(0x84cb4c80), imgq(0x84cb4c50)

def camera(rng):
    q4 = [rng.gauss(0, 1) for _ in range(4)]; n = math.sqrt(sum(v * v for v in q4)); w, x, y, z = (v / n for v in q4)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    return struct.pack('<12f', *(v for r in rot for v in r + [rng.uniform(-300, 300)]))

def case(rng, out):
    emu.begin(rng)
    vt = emu.vtable(v0=S_CAST, v20=NEAR, v28=FAR, v30=FOVY, v38=ASP, v40=OFF, v58=M_PERSP, v60=ROT)
    p = bytearray(0xc0)
    struct.pack_into('<Q', p, 0, vt)
    p[8] = rng.choice([0, 1, 1]); p[9] = rng.choice([0, 1]); p[0xa] = rng.choice([0, 0, 1]); p[0xb] = rng.choice([0, 1, 2])
    struct.pack_into('<32f', p, 0xc, *(rng.uniform(-2, 2) for _ in range(32)))
    struct.pack_into('<iff', p, 0x8c, rng.randrange(6), rng.choice([1.0, 0.5]), rng.choice([0.0, 1.0]))
    fov = rng.uniform(0.3, 2.0); o = rng.choice([0.0, rng.uniform(-0.2, 0.2)])
    struct.pack_into('<9f', p, 0x98, rng.uniform(0.05, 5), rng.uniform(50, 2000), fov, math.sin(fov / 2), math.cos(fov / 2), math.tan(fov / 2), rng.uniform(0.5, 2.5), o, o * 0.5)
    proj = emu.new(p)
    emu.put(DATA + 0x10, 'Q', proj if rng.random() < 0.9 else 0)
    cams = []
    for _ in range(2): cams.append(emu.new(bytes(8) + camera(rng)))
    att = emu.new(bytes(0x10) + camera(rng) + bytes(0x128))
    hold = []
    for _ in range(2):
        h = emu.rnd(0x8f0)
        struct.pack_into('<QQ', h, 0x78, rng.choice([cams[0], cams[0], 0]), proj if rng.random() < 0.9 else 0)
        struct.pack_into('<H', h, 0x8a, rng.choice([0, 1, 2, 3, 0x20, 0x22, 0x23, rng.getrandbits(16)]))
        struct.pack_into('<Q', h, 0x1f0, rng.choice([att, att, 0])); hold.append(emu.new(h))
    recs = emu.alloc(2 * 0x5548)
    for i in range(2): emu.put(recs + 0x5548 * i + 0x5f0, 'Q', hold[i] if rng.random() < 0.93 else 0)
    ms = emu.alloc(0x3c90)
    emu.put(ms + 0x130, 'IIQ', rng.choice([1, 2]), 0, recs); emu.put(ms + 0x3b40, 'f', rng.random())
    b = emu.alloc(0xd0e0)
    emu.put(b + 0x28, 'Q', ms); emu.put(b + 0xd0d0, 'IIQ', rng.choice([1, 2]), 0, emu.new(emu.rnd(0x110)))
    view = emu.alloc(0x5600)
    emu.put(view + 8, 'B', rng.choice([0, 1, 2])); emu.put(view + 0x18, 'Q', emu.alloc(0x480))
    emu.put(0x84cb5840, 'Q', cams[1]); emu.put(DATA + 0x18, 'Q', cams[1])
    mode = rng.choice([0, 1]); emu.put(G_MODE, 'I', mode); emu.put(DATA + 0x20, 'I', mode)
    emu.run(out, 0, 0x80493d90, [b, view, rng.choice([proj, proj, proj, 0]) if rng.random() < 0.3 else proj, rng.choice([proj, 0]) if rng.random() < 0.1 else proj])
main(case, emu.report, 1500)
