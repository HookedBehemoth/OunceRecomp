# Runs the engine's vfx_manager_init (0x8087c1d0, the effect manager's constructor) and f_836d35d0 (its first bind function)
# under unicorn on random memory, and writes each case with the engine's results for host_libs.cpp (libs' gsys_VfxManager).
# Stubs: GetSystemTick (gives the case's numbers in turn), nn::os::InitializeMutex (marks the mutex's first word), memset.
# The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_manager_init/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: 8 u64 ticks, the config (0x48 bytes), the manager before and after (0x1b48 bytes each), the camera
# block before and after (0xf8 bytes each).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, STK, END, SIZE, CONFIG, CAMERA = 0x80000000, 0x10000000, 0x400000, 0x500000, 0x1b48, 0x1c00, 0x1d00
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
TICK, MEMSET = 0x83c61fd0, 0x83c62360
def target(a):
    d = int(img[(a - B) // 4]) & 0x3ffffff
    return a + ((d - (1 << 26) if d >> 25 else d) << 2)
MUTEX = target(0x80d33658)
for a in (TICK, MEMSET, MUTEX): img[(a - B) // 4] = 0xd65f03c0
img = bytearray(img.tobytes())
struct.pack_into('<Q', img, 0x84ca2db0 - B, DATA + CONFIG)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, 0x2000), (STK, 0x20000), (END, 0x1000)): uc.mem_map(a, n)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
R = uc.reg_read
def on(u, addr, size, ud):
    x0, x1, x2 = R(UC_ARM64_REG_X0), R(UC_ARM64_REG_X1), R(UC_ARM64_REG_X2)
    if addr == TICK: uc.reg_write(UC_ARM64_REG_X0, st['ticks'][st['k']]); st['k'] += 1
    elif addr == MEMSET: uc.mem_write(x0, bytes([x1 & 255]) * x2)
    else:
        assert x0 == DATA + 0x1a48 and x1 & 0xff == 1 and x2 == 0
        uc.mem_write(x0, b'MUTX')
for a in (TICK, MEMSET, MUTEX): uc.hook_add(UC_HOOK_CODE, on, begin=a, end=a)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(UC_ARM64_REG_X0 + i, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x18000); uc.reg_write(UC_ARM64_REG_X30, END); uc.ctl_flush_tb()
    uc.emu_start(pc, END, count=20000)
    assert R(UC_ARM64_REG_PC) == END
n = int(sys.argv[2]) if len(sys.argv) > 2 else 200
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for _ in range(n):
        st['ticks'], st['k'] = [rng.getrandbits(64) for _ in range(8)], 0
        d, c, cam = rng.randbytes(SIZE), rng.randbytes(0x48), rng.randbytes(0xf8)
        uc.mem_write(DATA, d); uc.mem_write(DATA + CONFIG, c); uc.mem_write(DATA + CAMERA, cam)
        run(0x8087c1d0, DATA); assert st['k'] == 8
        run(0x836d35d0, 0, DATA + CAMERA)
        out.write(struct.pack('<8Q', *st['ticks']) + c + d + bytes(uc.mem_read(DATA, SIZE)) + cam + bytes(uc.mem_read(DATA + CAMERA, 0xf8)))
