# A view's start in the calc jobs (the part 0x80099aac..0x8009a34c of the calc runner 0x800998a0; the model view 0x807cd670
# and the shadow module's part 0x800ac7a0 from the image) under unicorn. The run enters the part with the runner's registers
# and leaves where the runner counts the view as done. Logged calls: the view's frame start, its camera views, the depth
# buffer's read back, camera and frame start, the occluder's build, the middle frustum, the listener.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_begin_calc/emu.py <cases.bin> [n] [seed]
import struct, sys
sys.path.insert(0, 'hr/port/tests')
from arena import *

PART, LEAVE, SETUP, SHADOW = 0x80099aac, 0x8009a34c, 0x807cd670, 0x800ac7a0
emu = Emu(((PART, LEAVE), (0x8009b1d4, 0x8009b1f4), (0x8009b5fc, 0x8009b62c), (SETUP, 0x807cdc4c), (SHADOW, 0x800ac970)),
          ((0x80365b70, 0x80365d00), (0x8025b910, 0x8025bb80), (0x8035d5a0, 0x8035d780)))
uc = emu.uc
S0 = UC_ARM64_REG_S0
def enter():
    L, index = emu.x(0), emu.x(1)
    sp = STK + 0x70000
    for r, v in ((UC_ARM64_REG_X22, L), (UC_ARM64_REG_X8, index), (UC_ARM64_REG_W9, emu.u32(L + 0x130)),
                 (UC_ARM64_REG_X10, emu.u64(L + 0x138)), (UC_ARM64_REG_X27, 1), (UC_ARM64_REG_X25, 0),
                 (UC_ARM64_REG_S8, fb(1.0)), (UC_ARM64_REG_S9, fb(.5)), (UC_ARM64_REG_SP, sp), (UC_ARM64_REG_X29, sp + 0x1000)):
        uc.reg_write(r, v)
    uc.mem_write(sp + 0x10, q(L + 0x3b14))
    uc.reg_write(UC_ARM64_REG_PC, PART)
START = STUB + 0x800
uc.mem_write(START, struct.pack('<2I', NOP, NOP))
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: enter(), begin=START, end=START)
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: u.reg_write(UC_ARM64_REG_PC, STOP), begin=LEAVE, end=LEAVE)
def words(a, n): return struct.unpack('<%dI' % n, uc.mem_read(a, 4 * n))
emu.on(0x803637c0, lambda: emu.log(1, emu.x(0), emu.x(1) & 1, emu.x(3) & 0xff))
emu.on(0x8035a240, lambda: emu.log(2, emu.x(0), emu.x(1) & 1))
emu.on(0x80365f00, lambda: emu.log(3, emu.x(0), emu.u32(emu.x(0) + 8)))
emu.on(0x804e61f0, lambda: emu.log(4, emu.x(0), emu.x(1), emu.s(0)))
emu.on(0x80822260, lambda: emu.log(5, emu.x(0), emu.x(1)))
emu.on(0x80099050, lambda: emu.log(6, emu.x(0), emu.x(1), emu.x(2)))
def middle():
    emu.log(7, emu.x(0), emu.x(1), emu.x(2)); emu.put(emu.x(0) + 0x1c8, 'f', 3.5)
emu.on(0x8356ca10, middle)
LISTEN = emu.stub(lambda: emu.log(8, emu.x(0), emu.x(1) & 0xffffffff, emu.x(2), emu.x(3)))
uc.mem_write(0x84cb4fb0, q(0))   # (the blocks' virtual table has no +0x40: the engine compares it with its own)
G_BLOCK, G_CAM, G_PROJ = 0x84ca2d60, 0x84cb5840, 0x84cb5848

# The arena's head, for the host: the default block, camera and projection
HEAD = DATA + 0x10
def f3(rng): return rng.randint(-800, 800) / 8
def view34(rng):
    r = rng.choice(([1, 0, 0, 0, 1, 0, 0, 0, 1], [0, 1, 0, 0, 0, 1, 1, 0, 0], [-1, 0, 0, 0, 1, 0, 0, 0, -1], [2, 0, 0, 0, .5, 0, 0, 0, 1]))
    return [v for k in range(3) for v in (*r[3 * k:3 * k + 3], f3(rng))]
def camera(rng):
    b = bytearray(0x60); struct.pack_into('<12f', b, 8, *view34(rng)); return emu.new(b)
def projection(rng):
    b = bytearray(0xe0); m = [rng.randint(-16, 16) / 8 for _ in range(16)]
    m[10] = rng.choice((-1.0625, -1.25, -.5, .25)); m[11] = rng.choice((-.5, -.25, -2))
    struct.pack_into('<16f', b, 0xc, *m); return emu.new(b)
def case(rng, out):
    emu.begin(rng)
    emu.align = 0x100; emu.put(DATA, 'I', 0x100)
    pick = lambda *v: rng.choice(v)
    # the defaults
    dblock, dcam, dproj = emu.alloc(0x20), camera(rng), projection(rng)
    emu.put(HEAD, 'QQQ', dblock, dcam, dproj)
    gs = bytearray(0x9a8); struct.pack_into('<Q', gs, 0x9a0, dblock)
    for g, v in ((G_BLOCK, emu.new(q(emu.new(gs)))), (G_CAM, dcam), (G_PROJ, dproj)): uc.mem_write(g, q(v))
    nview, ncfg = rng.randint(1, 2), rng.randint(1, 2)
    slots = [rng.choice((0, 1, 1, 2, rng.randint(0, 40))) for _ in range(nview)]
    # the pipeline
    L = emu.alloc(0x3d00); emu.put(L, 'I', 0)
    L = L
    p = bytearray(0x3d00)
    struct.pack_into('<IxxxxQ', p, 0x130, nview, 0)
    for o in (0x3b14, 0x3b18, 0x3b24, 0x3b44, 0x3c50, 0x3588): struct.pack_into('<I', p, o, rng.getrandbits(32))
    if rng.random() < .5: p[0x3b16] |= 1
    p[0x3b39], p[0x3b3a] = rng.getrandbits(8), rng.getrandbits(1)
    opts = bytearray(0x700); opts[0x680], opts[0x6c0] = rng.getrandbits(1), rng.getrandbits(1)
    struct.pack_into('<Q', p, 0x168, emu.new(opts))
    nturn = rng.randint(1, 3); turns = bytearray(0x278 * nturn)
    for k in range(nturn): turns[0x278 * k + 0x270] = rng.randint(0, 2)
    struct.pack_into('<IxxxxQ', p, 0x1b80, nturn, emu.new(turns))
    # the pass config: its entries' depth buffers
    cfg = emu.alloc(0x53d8 * ncfg, 0x100)
    dbx = []
    for k in range(ncfg):
        e = bytearray(0x53d8)
        struct.pack_into('<II', e, 0x1c8, rng.getrandbits(32), rng.getrandbits(32))
        e[0x1c0 + 0x13] = rng.getrandbits(1)
        for i in range(2): 
            b = emu.block(0x100); struct.pack_into('<Q', b, 0x18, emu.alloc(0x3a00))
            e[0x1c0 + 0x2bb0 + 0x90 * i:0x1c0 + 0x2bb0 + 0x90 * i + 0x88] = b
        x0, y0 = rng.randint(0, 64), rng.randint(0, 64)
        struct.pack_into('<4f', e, 0x3a10, x0, y0, x0 + pick(16, 64, 640, 1280), y0 + pick(16, 64, 360, 720))
        uc.mem_write(cfg + 0x53d8 * k, bytes(e))
    struct.pack_into('<Q', p, 0x1b70, emu.new(struct.pack('<QIIQ', 0, ncfg, 0, cfg)))
    # the environment objects' blocks and views, the probes
    for o in (0x3b48, 0x3b50): struct.pack_into('<Q', p, o, rng.choice((0, emu.alloc(0x20), emu.alloc(0x20))))
    nenv = rng.randint(1, 3); struct.pack_into('<IxxxxQ', p, 0x35a0, nenv, emu.alloc(0xc0 * nenv))
    if rng.random() < .6:
        nc = rng.randint(0, 2); pr = bytearray(0x1300)
        struct.pack_into('<IxxxxQ', pr, 0x12a8, nc, emu.alloc(0x600 * nc + 16)); struct.pack_into('<Q', p, 0x30f0, emu.new(pr))
    # the model views
    nset = rng.randint(1, 3); sets = emu.rnd(0x830 * nset)
    for k in range(nset): struct.pack_into('<i', sets, 0x830 * k + 0x700, rng.choice((0, 1, -1, 4)))
    struct.pack_into('<I', p, 0x3208, rng.randint(0, 3)); struct.pack_into('<IxxxxQ', p, 0x3278, nset, emu.new(sets))
    z = bytearray(0x600); z[0x580] = rng.choice((1, 1, 0, 2)); struct.pack_into('<Q', p, 0x1b60, emu.new(z))
    z = bytearray(0x600); z[0x560] = rng.choice((1, 1, 0, 2)); struct.pack_into('<Q', p, 0x2f08, emu.new(z))
    for o in (0x30f8, 0x3b70): struct.pack_into('<Q', p, o, rng.choice((0, 0x1234500)))
    # the shadow module
    s = 0xae0
    par = bytearray(0x1c00)
    for o in (0x4e0, 0xa40, 0x520): par[o] = pick(1, 1, 1, 1, 1, 0, 2)
    par[0x19f8] = pick(0, 0, 0, 0, 1, 2)
    for o, v in ((0x1a18, pick(1280, 640, 1920)), (0x1a38, pick(720, 360)), (0x1b58, pick(1024, 2048, 100, 16)), (0x1b78, pick(1024, 2048, 100, 16))):
        struct.pack_into('<i', par, o, v)
    struct.pack_into('<Q', p, s + 8, emu.new(par))
    struct.pack_into('<H', p, s + 0x234, rng.getrandbits(16) & ~(0x2000 if rng.random() < .6 else 0))
    nsh = rng.randint(1, 2); struct.pack_into('<IxxxxQ', p, s + 0x278, nsh, emu.alloc(0x15d0 * nsh))
    struct.pack_into('<II', p, s + 0x360, pick(0xffffffff, 0xffffffff, rng.getrandbits(32)), pick(0xffffffff, rng.getrandbits(32)))
    p[s + 0x370] = rng.getrandbits(8) | pick(0, 1)
    near = lambda: rng.choice((slots[0], slots[-1], slots[0], 0xff, 5)) & 0xff
    p[s + 0x371], p[s + 0x372] = near(), near()
    fr = bytearray(0x270); struct.pack_into('<f', fr, 0x1c8, f3(rng))
    for o in (0x378, 0x380): struct.pack_into('<Q', p, s + o, rng.choice((0, emu.new(fr))))
    struct.pack_into('<f', p, s + 0x374, f3(rng))
    p[s + 0xe2c] = rng.getrandbits(2)
    # the views
    views = emu.alloc(0x5548 * nview, 16)
    struct.pack_into('<Q', p, 0x138, views)
    for k, slot in enumerate(slots):
        v = bytearray(0x5548)
        v[8] = slot
        ncam = rng.randint(1, 6); cams = bytearray(0x480 * 6)
        for c in range(6):
            b = 0x480 * c
            struct.pack_into('<3f', cams, b + 0x60 + 0x1c8, f3(rng), f3(rng), f3(rng))
            struct.pack_into('<H', cams, b + 0x468, rng.getrandbits(16))
            struct.pack_into('<QQ', cams, b + 0x2d0, rng.getrandbits(30), 0); struct.pack_into('<Q', cams, b + 0x2e0, rng.getrandbits(30))
        struct.pack_into('<IxxxxQ', v, 0x10, ncam, emu.new(cams))
        # the camera holder
        h = bytearray(0x8f0)
        struct.pack_into('<QQ', h, 0x78, rng.choice((0, camera(rng))), rng.choice((0, projection(rng))))
        struct.pack_into('<H', h, 0x8a, pick(0, 1, 2, 3, 0x20, 0x22, 0x23, rng.getrandbits(16)))
        at = bytearray(0x180); struct.pack_into('<12f', at, 0x10, *view34(rng)); struct.pack_into('<Q', at, 0x160, projection(rng))
        struct.pack_into('<Q', h, 0x1f0, rng.choice((0, emu.new(at), emu.new(at))))
        struct.pack_into('<Q', v, 0x5f0, emu.new(h))
        # the occluder: current's far distance, grid size, cells
        nx, ny = rng.choice((0, 1, 4, 16, 9)), rng.choice((0, 1, 3, 9))
        struct.pack_into('<I', v, 0x608, rng.choice((1, 1, 1, 0x21, 0, rng.getrandbits(32))))
        struct.pack_into('<f', v, 0xa54, f3(rng)); struct.pack_into('<ii', v, 0xbc8, nx, ny)
        cells = b''.join(struct.pack('<fI', f3(rng), rng.getrandbits(32)) for _ in range(nx * ny + 1))
        struct.pack_into('<Q', v, 0xc70, emu.new(cells))
        struct.pack_into('<ff', v, 0x54d0, f3(rng), f3(rng))
        struct.pack_into('<H', v, 0x54dc, rng.getrandbits(16) | (1 if rng.random() < .9 else 0))
        uc.mem_write(views + 0x5548 * k, bytes(v))
    if rng.random() < .7:
        lis = emu.new(q(emu.vtable(v48=LISTEN), 0)); struct.pack_into('<Q', p, 0x3b60, lis)
    uc.mem_write(L, bytes(p))
    emu.run(out, 0, START, (L, rng.choice((0, 0, 1, 2)) if nview > 1 else rng.randint(0, 2)))

main(case, emu.report, 2000)
