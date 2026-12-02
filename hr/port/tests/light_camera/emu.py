# Runs the engine's light_local_shadow_box (0x8049def4..0x8049dfdc) and light_local_shadow_camera
# (0x8049e160..0x8049ef5c, stopping at 0x8049ef60) under unicorn on random / edge inputs; writes the cases with the
# engine's results for host.cpp. Usage (repository root): work/venv/bin/python -I hr/port/tests/light_camera/emu.py
# <cases.bin> [n_box] [n_camera] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
DATA, STK, STUB = 0x100000, 0x400000, 0x300000
for a in (DATA, STK, STUB):
    uc.mem_map(a, 0x10000)
L = DATA + 0x1000            # the light (0x900 bytes)
VTC, VTP, ZERO = DATA, DATA + 0x100, DATA + 0x8000
SP = STK + 0x4000
GMODE = 0x84e9f6c0           # [g_84ca5858]: the global depth mode word
LSIZE = 0x900

def w64(a, v): uc.mem_write(a, struct.pack('<Q', v))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
LOOKAT, ORTHO, ROT = img64(0x84cb4c28), img64(0x84cb4c90), img64(0x84cb4c50)
NEAR, FAR = img64(0x84ca9d00), img64(0x84ca9d08)
# getNear / getFar stubs of a non-default class: near_z + 1, far_z - 1 (host.cpp's hooks do the same)
NEAR_STUB, FAR_STUB = STUB, STUB + 0x20
uc.mem_write(NEAR_STUB, struct.pack('<4I', 0xbd409800, 0x1e2e1001, 0x1e212800, 0xd65f03c0))
uc.mem_write(FAR_STUB, struct.pack('<4I', 0xbd409c00, 0x1e3e1001, 0x1e212800, 0xd65f03c0))

SPECIAL = [0x7fc00000, 0xffc00000, 0x7f800001, 0x7fa00000, 0x7f800000, 0xff800000, 0, 0x80000000, 1, 0x80000001,
           0x007fffff, 0x00800000, 0x7f7fffff, 0xff7fffff, 0x3f800000, 0xbf800000, 0x29cccccd, 0x3c23d70a,
           0x1f13cd3b, 0x5f800000, 0x60000000]
def fbits(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def rf(rng, scale=100.0, special=0.08):
    r = rng.random()
    if r < special: return rng.choice(SPECIAL)
    if r < special + 0.04: return rng.getrandbits(32)
    if r < special + 0.10: return fbits(rng.choice([-1, 1]) * 2.0 ** rng.uniform(-40, 60))
    if r < special + 0.14: return fbits(float(rng.randint(-4, 4)))
    return fbits(rng.uniform(-scale, scale))
def put(buf, off, bits): struct.pack_into('<I', buf, off, bits & 0xffffffff)

def main():
    out = open(sys.argv[1], 'wb')
    n_box = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    n_cam = int(sys.argv[3]) if len(sys.argv) > 3 else 20000
    rng = random.Random(int(sys.argv[4]) if len(sys.argv) > 4 else 1)
    uc.mem_write(ZERO, bytes(0x1000))
    stopped = []
    def hook(uc, a, sz, ud):
        if a in (0x8049dfe0, 0x8049dec4, 0x8049ef60):
            stopped.append(a); uc.emu_stop()
    uc.hook_add(UC_HOOK_CODE, hook)
    out.write(struct.pack('<II', n_box, n_cam))
    # ---- the box ----
    for i in range(n_box):
        buf = bytearray(rng.getrandbits(8) for _ in range(LSIZE))
        for k in range(3):
            lo, hi = rf(rng), rf(rng)
            if rng.random() < 0.3:   # most cases in order
                a, b = struct.unpack('<2f', struct.pack('<2I', lo, hi))
                if a == a and b == b and a > b: lo, hi = hi, lo
            if rng.random() < 0.05: hi = lo
            put(buf, 0x650 + 4 * k, lo); put(buf, 0x65c + 4 * k, hi)
            put(buf, 0x6c4 + 4 * k, rf(rng, 10))
        fl = rng.getrandbits(32)
        if rng.random() < 0.6: fl = (fl | 1) & ~((1 << 4) | (1 << 9))
        put(buf, 0x5f8, fl)
        stopped.clear()
        uc.mem_write(L, bytes(buf))
        uc.reg_write(UC_ARM64_REG_X27, L); uc.reg_write(UC_ARM64_REG_W28, 2)
        uc.reg_write(UC_ARM64_REG_S10, 0x3f000000)
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.ctl_flush_tb()
        uc.emu_start(0x8049def4, 0x8049dfe4, count=1000)
        assert len(stopped) == 1 and stopped[0] in (0x8049dfe0, 0x8049dec4), stopped
        assert uc.reg_read(UC_ARM64_REG_PC) == stopped[0], (i, hex(uc.reg_read(UC_ARM64_REG_PC)))
        res = 1 if stopped[0] == 0x8049dfe0 else 0
        out.write(bytes(buf)); out.write(struct.pack('<I', res)); out.write(bytes(uc.mem_read(L, LSIZE)))
    # ---- the camera ----
    for i in range(n_cam):
        buf = bytearray(rng.getrandbits(8) for _ in range(LSIZE))
        sc = rng.choice([1.0, 10.0, 1000.0, 1e6])
        for k in range(3):
            lo, hi = rf(rng, sc, 0.03), rf(rng, sc, 0.03)
            a, b = struct.unpack('<2f', struct.pack('<2I', lo, hi))
            if a == a and b == b and a > b: lo, hi = hi, lo
            put(buf, 0x668 + 4 * k, lo); put(buf, 0x674 + 4 * k, hi)
        r = rng.random()
        if r < 0.15: d = [0, 0, 0]                                  # eye == at: V kept
        elif r < 0.2: d = [fbits(0.0), fbits(rng.choice([-1.0, 1.0]) * rng.uniform(0.5, 3)), fbits(0.0)]  # up fallback
        elif r < 0.25: d = [fbits(rng.uniform(-1e-3, 1e-3)), fbits(rng.uniform(-1, 1)), fbits(rng.uniform(-1e-3, 1e-3))]
        elif r < 0.3: d = [fbits(rng.uniform(-1e-12, 1e-12)) for _ in range(3)]
        else: d = [rf(rng, 2.0, 0.05) for _ in range(3)]
        for k in range(3): put(buf, 0x2a4 + 4 * k, d[k])
        put(buf, 0x7b8, rf(rng, 50, 0.05))                          # L+0x2a0 = L+0x7b8 at 0x8049e170
        if rng.random() < 0.3:                                      # a singular V kept from before
            for k in range(12): put(buf, 0x110 + 4 * k, 0 if rng.random() < 0.5 else rf(rng))
            zr = rng.randrange(3)                                   # one zero row: det = 0 for sure
            for k in range(4): put(buf, 0x110 + 16 * zr + 4 * k, rng.choice([0, 0x80000000]))
        else:
            for k in range(12): put(buf, 0x110 + 4 * k, rf(rng, 2.0, 0.02))
        buf[0x1a2] = rng.getrandbits(1)                             # the depth swap (a bool)
        buf[0x1a3] = rng.choice([0, 1, 2, 2, 3, 0xff])
        put(buf, 0x224, rng.choice([0, 1, 2, 3, 4, 5, 6, -1, 0x7fffffff]))
        put(buf, 0x228, rf(rng, 2.0, 0.05)); put(buf, 0x22c, rf(rng, 2.0, 0.05))
        hook_nf = rng.random() < 0.15
        w64(VTC + 0x20, LOOKAT)
        w64(VTP + 0x20, NEAR_STUB if hook_nf and rng.random() < 0.7 else NEAR)
        w64(VTP + 0x28, FAR_STUB if hook_nf and rng.random() < 0.7 else FAR)
        w64(VTP + 0x58, ORTHO); w64(VTP + 0x60, ROT)
        struct.pack_into('<Q', buf, 0x108, VTC); struct.pack_into('<Q', buf, 0x198, VTP)
        gmode = rng.choice([0, 1, 2, 3])
        w32(GMODE, gmode)
        if rng.random() < 0.3:                                      # signed zeros and ties in the cube scan
            prev = [rng.choice([0, 0x80000000] * 4 + [fbits(1.0), fbits(-2.0)]) for _ in range(12)]
        else:
            prev = [rf(rng, 10, 0.1) for _ in range(12)]
        stk = bytearray(0x100)
        struct.pack_into('<4f', stk, 0x30, 0.0, 0.0, 1.0, 0.0)
        for row, off in ((0, 0xc0), (1, 0xb0), (2, 0xa0)):
            struct.pack_into('<4I', stk, off, *prev[4 * row:4 * row + 4])
        uc.mem_write(SP, bytes(stk))
        uc.mem_write(L, bytes(buf))
        for reg, v in ((UC_ARM64_REG_X27, L), (UC_ARM64_REG_X26, GMODE), (UC_ARM64_REG_X20, ZERO),
                       (UC_ARM64_REG_W19, 0xff7fffff), (UC_ARM64_REG_W24, 0x7f7fffff), (UC_ARM64_REG_W21, 0x29cccccd),
                       (UC_ARM64_REG_W28, 2), (UC_ARM64_REG_SP, SP)):
            uc.reg_write(reg, v)
        stopped.clear()
        uc.ctl_flush_tb()
        uc.emu_start(0x8049e160, 0x8049ef64, count=100000)
        assert stopped == [0x8049ef60], (i, stopped, hex(uc.reg_read(UC_ARM64_REG_PC)))
        assert uc.reg_read(UC_ARM64_REG_PC) == 0x8049ef60, (i, hex(uc.reg_read(UC_ARM64_REG_PC)))
        nf = (uc.mem_read(VTP + 0x20, 8), uc.mem_read(VTP + 0x28, 8))
        meta = struct.pack('<iQQ', gmode, struct.unpack('<Q', nf[0])[0], struct.unpack('<Q', nf[1])[0])
        out.write(bytes(buf)); out.write(meta); out.write(struct.pack('<12I', *prev))
        out.write(bytes(uc.mem_read(L, LSIZE)))
    out.close()

main()
