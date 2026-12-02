# Runs the engine's pass_local_shadow 0x80255be0 (whole, 5961 instructions) under unicorn with every call site in it
# skipped and logged (bl and blr: the arguments read, x0 set to the stub's value; libc_memcpy done, the vfx emitter
# queries answered from the case; pages the code reads past the objects given are mapped zeroed on demand), on random
# managers (the gates, the pass list views and their flags, the light list with lights that do not draw, the post
# pass flag), pass views (the target info's size words), call flags, device rotations, graphics flags and vfx states,
# and writes each case with the calls grouped into the pass's steps (the setup spans, the light loop, the vfx draw,
# the post pass and the releases each one step) and the pass list views' words after it, for host_libs.cpp.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/local_shadow_entry/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_END = 0x80255be0, 0x8025b904
MEMCPY, HAS_EMITTERS = 0x83c62370, 0x8027be40
G_ROTATION, G_GRAPHICS, G_VFX = 0x84cb4c38, 0x84ca2d60, 0x84ca2bc8
SETUP = (0x80255cc4, 0x802564a4)          # the targets and the frame buffer (0x8025617c: f_802b6720 with the size)
FRAME_SIZE = 0x8025617c
VFX_GATE = (0x802591b8, 0x802591c8, 0x802591d8)
VFX_DRAW = (0x802594dc, 0x802594fc, 0x802596b8, 0x80259858)
POST = (0x8025b124, 0x8025b138, 0x8025b15c, 0x8025b170)
RELEASE = (0x80259244, 0x80259288, 0x802592e0, 0x80259320, 0x80259380, 0x802593c0, 0x80259420, 0x80259460, 0x802596f8)
SIMPLE = {0x80255cc0: 'M', 0x8025905c: 'C', 0x80259080: 'V', 0x8025909c: 'R', 0x80259170: 'P', 0x80259184: 'G',
          0x802591f0: 'O', 0x8025922c: 'Z', 0x80259468: 'U', 0x80255c90: 'T'}

img = bytearray(open(IMG, 'rb').read())
def iw(a): return struct.unpack_from('<I', img, a - B)[0]
SITES = {}
for a in range(FN, FN_END, 4):
    w = iw(a)
    if w == 0xd503237f: struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
    elif (w & 0xfc000000) == 0x94000000:
        off = w & 0x3ffffff
        if off & 0x2000000: off -= 0x4000000
        SITES[a] = ('bl', a + 4 * off)
    elif (w & 0xfffffc1f) == 0xd63f0000:
        SITES[a] = ('blr', (w >> 5) & 31)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
mapped = set()
def on_unmapped(uc, access, addr, size, value, ud):
    p = addr & ~0xfff
    if len(mapped) > 4000 or p >= 0x1000000000000: return False
    uc.mem_map(p, 0x1000); mapped.add(p)
    return True
uc.hook_add(UC_HOOK_MEM_READ_UNMAPPED | UC_HOOK_MEM_WRITE_UNMAPPED | UC_HOOK_MEM_FETCH_UNMAPPED, on_unmapped)

STK, RET = 0x7000000, 0x7100000
M, HOLD, A2, A3, REND, VIEWS, LIGHTS, SLOTS, LIST, TINFO, MISC = (0x1000000, 0x1100000, 0x1200000, 0x1300000, 0x1400000,
                                                                  0x1500000, 0x1600000, 0x1700000, 0x1710000,
                                                                  0x1720000, 0x1730000)
OBJS = (M, HOLD, A2, A3, REND, VIEWS, LIGHTS, SLOTS, LIST, TINFO, MISC)
for base in OBJS: uc.mem_map(base, 0x10000)
uc.mem_map(STK, 0x40000); uc.mem_map(RET, 0x1000)
VIEW_STRIDE, LIGHT_STRIDE = 0x1000, 0x1000

st = {}
def ev(*e):
    st['events'].append(e)
def hook(uc, a, sz, ud):
    kind, t = SITES[a]
    if kind == 'blr': t = uc.reg_read(UC_ARM64_REG_X0 + t) if t < 29 else 0
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(8)]
    r = 0
    if t == MEMCPY and x[2] < 0x10000: uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
    if t == HAS_EMITTERS:
        r = st['emitters'][st['gate_calls']]; st['gate_calls'] += 1
    if a in SIMPLE:
        k = SIMPLE[a]
        if k == 'T': ev('T', (x[0] - VIEWS) // VIEW_STRIDE, x[1])
        elif k in 'MU': ev(k, x[0] - M)
        elif k in 'CV': ev(k, *[v & 0xffffffff for v in x[1:5]])
        elif k == 'R': ev('R', uc.reg_read(UC_ARM64_REG_S0), uc.reg_read(UC_ARM64_REG_S1))
        elif k in 'PG': ev(k)
        elif k == 'O': ev('O', x[1] == HOLD)
        elif k == 'Z': ev('Z', x[0], x[1] & 0xffffffff)
    elif SETUP[0] <= a < SETUP[1]:
        if a == FRAME_SIZE: ev('F', uc.reg_read(UC_ARM64_REG_S0), uc.reg_read(UC_ARM64_REG_S1))
        elif not st['events'] or st['events'][-1][0] not in 'SF' : ev('S')
    elif a in VFX_GATE or a in RELEASE: pass
    elif a in VFX_DRAW:
        if st['events'][-1][0] != 'X': ev('X')
    elif a in POST:
        if st['events'][-1][0] != 'Q': ev('Q')
    else:
        ev('L', a)                                                   # a light's draw (none expected here)
    uc.reg_write(UC_ARM64_REG_X0, r)
    uc.reg_write(UC_ARM64_REG_PC, a + 4)
for a in SITES: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def w64(a, v): uc.mem_write(a, struct.pack('<Q', v & 0xffffffffffffffff))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def w16(a, v): uc.mem_write(a, struct.pack('<H', v & 0xffff))
def w8(a, v): uc.mem_write(a, bytes([v & 0xff]))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        for p in mapped: uc.mem_write(p, bytes(0x1000))
        for base in OBJS: uc.mem_write(base, bytes(0x10000))
        uc.mem_write(STK, bytes(0x40000))
        present = rng.random() < 0.9
        state = 1 if rng.random() < 0.85 else rng.choice([0, 2, 0xff])
        variant = rng.choice([0, 0, 1, 2])
        mflags = rng.getrandbits(32) & ~(1 << 17)
        if rng.random() < 0.1: mflags |= 1 << 17
        call_flags = rng.getrandbits(32)
        views = rng.choice([0, 1, 2, 3, 4])
        vflags = [rng.getrandbits(8) for _ in range(views)]
        vwords = [rng.getrandbits(64) for _ in range(views)]
        v318 = [rng.getrandbits(8) for _ in range(views)]
        pass_word = rng.getrandbits(64)
        lights = rng.choice([0, 1, 2, 3])
        width, height = rng.choice([0, 1, 2, rng.randrange(1, 4096)]), rng.choice([0, 1, 2, rng.randrange(1, 4096)])
        kind = rng.choice([1, 3, 4, rng.getrandbits(16)])
        rotation = rng.choice([0, 0, 1, 2, 3, 4, 5])   # (past 5: local_shadow_sources' end cases)
        gflags = rng.getrandbits(32)
        vfx_byte = rng.getrandbits(8)
        emitters = [rng.getrandbits(1), rng.getrandbits(1)]
        cmd = rng.getrandbits(64)
        # the objects
        if present: w64(A3 + 0xd08, REND)
        w8(REND + 0x248, state); w32(REND + 0x268, variant)
        w32(M + 0xc0c, mflags)
        w32(M + 0xb10, views); w64(M + 0xb18, MISC)
        for i in range(views):
            v = VIEWS + VIEW_STRIDE * i
            w64(MISC + 0x10 * i, v)
            w8(v + 0xa, vflags[i]); w64(v + 0xe8, vwords[i]); w8(v + 0x318, v318[i])
        w32(M + 0xaa8, lights); w64(M + 0xab0, LIST)
        for i in range(lights):
            w64(LIST + 8 * i, SLOTS + 0x20 * i); w64(SLOTS + 0x20 * i + 0x10, LIGHTS + LIGHT_STRIDE * i)
            w32(SLOTS + 0x20 * i + 8, i)
            w32(LIGHTS + LIGHT_STRIDE * i + 0x5f8, rng.getrandbits(32) & ~4)   # no depth draw
        w64(A2 + 0xe8, pass_word); w64(A2 + 0x48, TINFO)
        w16(TINFO + 0x40, width); w16(TINFO + 0x42, height); w16(TINFO + 0x4a, kind)
        w64(G_ROTATION, MISC + 0x800); w32(MISC + 0x800, rotation)
        w64(G_GRAPHICS, MISC + 0x900); w64(MISC + 0x900, MISC + 0xa00); w32(MISC + 0xa00 + 0x9cc, gflags)
        w64(G_VFX, MISC + 0x1000); w64(MISC + 0x1000, MISC + 0x2000); w8(MISC + 0x2000 + 0x13ed, vfx_byte)
        w64(HOLD + 0xd8, cmd)
        st.update(events=[], emitters=emitters, gate_calls=0)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x30000)
        for r_, v in ((UC_ARM64_REG_X0, M), (UC_ARM64_REG_X1, HOLD), (UC_ARM64_REG_X2, A2), (UC_ARM64_REG_X3, A3),
                      (UC_ARM64_REG_X4, 0), (UC_ARM64_REG_X5, 0), (UC_ARM64_REG_X6, call_flags), (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, v)
        uc.ctl_flush_tb()
        uc.emu_start(FN, RET, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        pending = 1 if (vfx_byte >> 6 & 1) and (emitters[0] & 1 or (st['gate_calls'] > 1 and emitters[1] & 1)) else 0
        out.write(struct.pack('<BBiIIQIHHHIIBQ', present, state, variant, mflags, call_flags, pass_word, views, width,
                              height, kind, rotation, gflags, pending, cmd))
        for i in range(views): out.write(struct.pack('<BQB', vflags[i], vwords[i], v318[i]))
        out.write(struct.pack('<I', lights))
        for i in range(views):
            v = VIEWS + VIEW_STRIDE * i
            out.write(struct.pack('<QB', struct.unpack('<Q', uc.mem_read(v + 0xe8, 8))[0], uc.mem_read(v + 0x318, 1)[0]))
        out.write(struct.pack('<I', len(st['events'])))
        for e in st['events']:
            vals = [ord(e[0])] + [int(v) & 0xffffffffffffffff for v in e[1:]]
            out.write(struct.pack('<I', len(vals)) + struct.pack('<%dQ' % len(vals), *vals))

main()
