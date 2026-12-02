# Runs the engine's f_80499c70 with f_831f94e0 under unicorn; the projections' functions from the image. Logged: the mutex
# calls, the cluster's frame begin, view_camera_set (with its matrix and the projection's words) and ubo_view_pool_write.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/small_views/emu.py <cases.bin> [n] [seed]
import sys, math
sys.path.insert(0, 'hr/port/tests')
from arena import *
emu = Emu(((0x80499c70, 0x80499dd0), (0x831f94e0, 0x831f96e0), (0x835c39f0, 0x835c3b14), (0x809ebf10, 0x809ebf28)),
          code=((0x8025b910, 0x8025bd00), (0x834a5a00, 0x834a7000), (0x80ec4ac0, 0x80ec4b38), (0x80ec5480, 0x80ec5554), (0x80359c80, 0x80359da0)))
def m1(f): return lambda: emu.set_s(0, fb(f32(f(bf(emu.s(0))))))
emu.on(PLT_TANF, m1(math.tan))
emu.on(0x83c61d50, m1(math.sin)); emu.on(0x83c61d60, m1(math.cos))
emu.on(0x83c62460, lambda: emu.log(1, emu.x(0))); emu.on(0x83c62470, lambda: emu.log(2, emu.x(0)))
emu.on(0x83b17090, lambda: (emu.log(3, emu.x(0), emu.x(1) & 0xffffffff), emu.u64(DATA + 0x10))[1])
emu.on(0x80365cf0, lambda: emu.log(4, emu.x(0), emu.x(1)))
emu.on(0x8035a410, lambda: emu.log(5, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2), emu.x(3), emu.x(4), emu.x(5)))
def pool():
    emu.log(6, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2), emu.x(3), emu.x(4), emu.x(5) & 0xffffffff, emu.x(6) & 0xffffffff)
emu.on(0x80354ac0, pool)
emu.on(PLT_MEMCPY, lambda: emu.uc.mem_write(emu.x(0), bytes(emu.uc.mem_read(emu.x(1), emu.x(2)))) if emu.x(2) else None)
# the camera's update of its matrix: the direct matrix copied; the plane's point
S_UPDATE = emu.stub(lambda: emu.uc.mem_write(emu.x(1), bytes(emu.uc.mem_read(emu.x(0) + 0x38, 0x30))))
def point():
    emu.log(7, emu.x(0)); emu.uc.mem_write(emu.x(1), bytes(emu.uc.mem_read(emu.x(0) + 8, 12)))
S_POINT = emu.stub(point)
S_ALIGN = emu.stub(lambda: 256)
imgq = lambda a: struct.unpack_from('<Q', emu.img, a - B)[0]
G_MODE = imgq(0x84ca5858)

def matrix(rng):
    q4 = [rng.gauss(0, 1) for _ in range(4)]; n = math.sqrt(sum(v * v for v in q4)); w, x, y, z = (v / n for v in q4)
    rot = [[1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)], [2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)],
           [2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)]]
    return struct.pack('<12f', *(v for r in rot for v in r + [rng.uniform(-300, 300)]))

def case(rng, out):
    emu.begin(rng)
    mode = rng.choice([0, 1]); emu.put(G_MODE, 'I', mode); emu.put(DATA + 0x18, 'I', mode)
    main_camera = emu.new(bytes(8) + matrix(rng) + bytes(0x40))
    named = emu.new(struct.pack('<QQ', 0, main_camera))
    emu.put(DATA + 0x10, 'Q', named if rng.random() < 0.85 else 0)
    mgr = emu.alloc(0x40); g = emu.new(struct.pack('<Q', mgr)); emu.put(0x84c9e888, 'Q', g)
    emu.put(DATA + 0x20, 'Q', mgr)
    emu.put(DATA + 0x28, 'Q', imgq(0x84ca23c0))
    vt_cam = emu.vtable(v20=S_UPDATE); vt_plane = emu.vtable(v0=S_POINT); vt_block = emu.vtable(v28=rng.choice([S_ALIGN, 0x8002a580]))
    blocks = []
    layout = emu.new(struct.pack('<Q', emu.new(struct.pack('<8I', *([0] * 7), 0x40))))
    count = rng.choice([1, 2, 3, 12, 14]); n_views = 14
    views = emu.new(emu.rnd(0x480 * n_views))
    for i in range(n_views):
        v = views + 0x480 * i
        emu.put(v + 0x3e0, 'QQQQ', vt_block, 0, layout, emu.new(emu.rnd(0x80)))
    for _ in range(rng.choice([0, 1, 1, 2, 3])):
        src = emu.rnd(0x300)
        struct.pack_into('<HH', src, 0x48, rng.choice([0, 1, 256, 640]), rng.choice([0, 1, 2, 128, 480]))
        struct.pack_into('<H', src, 0x52, rng.choice([2, 3, 1]))
        struct.pack_into('<fff', src, 0x1a0, rng.uniform(0.05, 2), rng.uniform(50, 2000), rng.uniform(0.3, 2))
        src[0x1c8:0x1f8] = matrix(rng)
        struct.pack_into('<H', src, 0x250, rng.choice([0, 0x80, 0x180, 0x100, 0x180, rng.getrandbits(16)]))
        plane = emu.new(struct.pack('<Qfff', vt_plane, rng.uniform(-50, 50), rng.uniform(-50, 50), rng.uniform(-50, 50)))
        struct.pack_into('<Q', src, 0x2f8, rng.choice([plane, plane, 0]))
        src = emu.new(src)
        b = emu.rnd(0x780)
        struct.pack_into('<i', b, 0, rng.choice([0, 1, 2, 3])); struct.pack_into('<Q', b, 8, vt_cam)
        b[0x10:0x40] = matrix(rng); b[0x40:0x70] = matrix(rng)
        b[0x78] = 1; b[0x770:0x774] = bytes(4)
        struct.pack_into('<Q', b, 0x168, src)
        blocks.append(emu.new(b))
    owner = emu.new(emu.rnd(0x90))
    emu.put(owner + 0x18, 'iiQ', len(blocks), 0, emu.new(q(*blocks)) if blocks else 0)
    view = emu.alloc(0x200); emu.put(view + 0x10, 'IIQ', count, 0, views)
    emu.run(out, 0, 0x80499c70, [owner, view, mgr + 8, mgr + 16])
main(case, emu.report, 1500)
