# Runs the engine's vfx_compute_program_bind 0x81269c40 (with f_8124dd90, f_812adc60 and the bind helpers from the
# image) under unicorn and writes each case with the engine's events for host_libs.cpp (libs'
# EmitterOwner::BindComputeProgram). Stubs that log: the NVN calls (bind program, bind uniform buffer, get texture
# handle, bind texture), the buffer map / flush / release functions, the system callbacks' +0x158.
# The engine copies 8 bytes past the view block (whatever the caller's stack holds); the cases have zero there.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_compute_program/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the region before, u32 result, u32 events (u32 len, u64 values), the region after.
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, SIZE, STUB, STK, END = 0x80000000, 0x10000000, 0x4000, 0x20000000, 0x400000, 0x500000
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img = bytearray(img.tobytes())
MAP, RELEASE, FLUSH = 0x80105e80, 0x812bcce0, 0x812bcd00
for a in (MAP, RELEASE, FLUSH): struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUB, 0x1000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
def stub(k): return STUB + 16 * k
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
# proc pointers: g_84cad9c8 BindProgram and g_84cadb50 BindTexture hold the pointer's address; g_84d66f50 the handle proc
uc.mem_write(img64(0x84cad9c8), struct.pack('<Q', stub(0)))
uc.mem_write(img64(0x84cadb38), struct.pack('<Q', stub(1)))
uc.mem_write(img64(0x84cadb50), struct.pack('<Q', stub(3)))
uc.mem_write(0x84d66f50, struct.pack('<Q', stub(2)))
OWN, INFO, VIEW, SYS, REC, SHP, SHA, RING, CUR, CMD, OBJ, VT, LIST, MEM = (0x0, 0x200, 0x300, 0x600, 0x1400, 0x1800,
    0x1840, 0x1900, 0x19c0, 0x1a00, 0x1b00, 0x1c00, 0x1e00, 0x2000)
R, ev = uc.reg_read, []
X = [UC_ARM64_REG_X0 + i for i in range(5)]
def on_stub(u, a, size, ud):
    k, x = (a - STUB) // 16, [R(r) for r in X]
    if k == 0: ev.append((0, x[0], x[1], x[2] & 0xffffffff))
    elif k == 1: ev.append((1, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3], x[4]))
    elif k == 2:
        ev.append((2, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff)); uc.reg_write(X[0], 0x123456789a0 + len(ev))
    elif k == 3: ev.append((3, x[0], x[1] & 0xffffffff, x[2] & 0xffffffff, x[3]))
    else: ev.append((4, *x))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x50)
def on_map(u, a, size, ud):
    s = struct.unpack('<q', struct.pack('<Q', R(X[1])))[0] & 0xffffffff
    s = s - (1 << 32) if s >> 31 else s
    stride = struct.unpack('<Q', bytes(uc.mem_read(R(X[0]) + 8, 8)))[0]
    uc.reg_write(X[0], DATA + MEM + stride * s)
uc.hook_add(UC_HOOK_CODE, on_map, begin=MAP, end=MAP)
FUNCS = ((0x81269c40, 75), (0x8124dd90, 79), (0x812adc60, 32))
hits = set()
def block(u, a, size, ud): hits.update(range(a, a + size, 4))
for a, c in FUNCS: uc.hook_add(UC_HOOK_BLOCK, block, begin=a, end=a + 4 * c - 1)

def make(rng):
    d = bytearray(rng.randbytes(SIZE))
    def q(o, v): struct.pack_into('<Q', d, o, v & (2**64 - 1))
    def w(o, v): struct.pack_into('<I', d, o, v & 0xffffffff)
    def P(o, v): q(o, DATA + v)
    for i in range(8): d[OWN + 0x180 + i] = rng.choice([0, 1, 2, 3, 3, 0xff, 0x80])
    P(OWN + 0x80, SHP); w(OWN + 0x88, rng.choice([4, 4, 4, 2, 0, 0xffffffff])); P(OWN + 0x188, REC)
    q(OWN + 0x1a0, rng.choice([1, 0x10, 0x100]))
    for i in range(4):
        q(SHP + 8 * i, 0 if rng.random() < 0.15 else DATA + SHA + 0x10 * i)
        d[REC + 0x58 * i + 8] = rng.choice([0xff, 0, 1, 5]); d[REC + 0x58 * i + 0x3c] = rng.choice([0xff, 0, 3, 0x80])
    w(INFO + 0x4c, rng.randrange(8))
    q(INFO + 0x10, rng.choice([2**64 - 1, rng.getrandbits(32), rng.getrandbits(32)]))
    q(INFO + 0x20, rng.choice([2**64 - 1, rng.getrandbits(32), rng.getrandbits(32)]))
    q(INFO + 0x30, 0 if rng.random() < 0.15 else DATA + VIEW); P(INFO + 0x38, SYS)
    q(VIEW + 0x208, 0)
    q(INFO + 0x58, rng.choice([struct.unpack_from('<Q', d, VIEW + 0x200)[0], rng.getrandbits(64)]))
    w(INFO + 0x60, rng.choice([-1, 0, 1, 5])); P(INFO + 0x68, RING); P(INFO + 0x70, CUR); w(INFO + 0x78, rng.choice([0, 1]))
    q(CUR, rng.choice([0, rng.randrange(0x400), 0x1f0, 0x3f0])); q(RING + 8, 0x800)
    q(RING + 0x68, rng.choice([0x800, 0x800, 0x210, 0x400])); q(RING + 0x88, 0x800)
    w(SYS + 0xd38, rng.choice([0, 1, 2])); P(SYS + 0xd30, LIST)
    for i in range(2): P(LIST + 8 * i, OBJ + 0x10 * i); P(OBJ + 0x10 * i, VT)
    q(VT + 0x158, stub(4))
    P(CMD + 8, CMD + 0x80)
    return bytes(d)

n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        d = make(rng)
        uc.mem_write(DATA, d); uc.mem_write(STK, bytes(0x10000)); ev.clear()
        for k in range(29): uc.reg_write(UC_ARM64_REG_X0 + k, 0)
        for r, v in zip(X, (DATA + OWN, DATA + CMD, DATA + 0x3f00, DATA + INFO)): uc.reg_write(r, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(0x81269c40, END, count=100000)
        assert R(UC_ARM64_REG_PC) == END
        out.write(d + struct.pack('<II', R(X[0]) & 1, len(ev)))
        for e in ev: out.write(struct.pack('<I%dQ' % len(e), len(e), *[v & (2**64 - 1) for v in e]))
        out.write(bytes(uc.mem_read(DATA, SIZE)))
NOP = struct.pack('<I', 0xd503201f)
want = {a + 4 * i for a, c in FUNCS for i in range(c) if img[a - B + 4 * i:a - B + 4 * i + 4] not in (NOP, bytes(4))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
print('unreached: ' + ' '.join('%x' % a for a in sorted(want - hits)), file=sys.stderr)
