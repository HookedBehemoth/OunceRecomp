# Runs the engine's gfx_bind_colour_write_mask 0x80105fa0 under unicorn on random masks and writes each case with the
# graphics calls for host_libs.cpp (libs' gsys::SetVfxColorWriteMask). Stubs that log: nvnChannelMaskStateSetChannelMask
# and nvnCommandBufferBindChannelMaskState. The image's PAC instructions are patched to nop / ret.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/vfx_color_mask/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 mask, u32 native (the command buffer's low word), u32 calls, per call u32[6] (0 set: target,
# r, g, b, a; 1 bind: native, whether it is the state that was set).
import random, struct, sys
import numpy as np
from unicorn import *
from unicorn.arm64_const import *

B, DATA, STUB, STK, END, FUNC, COUNT = 0x80000000, 0x10000000, 0x20000000, 0x400000, 0x500000, 0x80105fa0, 84
img = np.frombuffer(open('work/re/oot/export/image.bin', 'rb').read(), dtype='<u4').copy()
img[(img == 0xd503237f) | (img == 0xd50323ff)] = 0xd503201f
img[img == 0xd65f0fff] = 0xd65f03c0
img = bytearray(img.tobytes())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
for a, n in ((DATA, 0x1000), (STUB, 0x1000), (STK, 0x10000), (END, 0x1000)): uc.mem_map(a, n)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
X = [UC_ARM64_REG_X0 + i for i in range(8)]
for pointer, k in ((0x84cad1b8, 0), (0x84cad1c0, 1)):
    uc.mem_write(struct.unpack_from('<Q', img, pointer - B)[0], struct.pack('<Q', STUB + 16 * k))
log, state = [], [0]
def on_stub(u, addr, size, ud):
    x = [u.reg_read(r) for r in X]
    if addr == STUB:
        state[0] = x[0]
        log.append([0] + [v & 0xffffffff for v in x[1:6]])
    else: log.append([1, x[0] & 0xffffffff, int(x[1] == state[0]), 0, 0, 0])
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUB, end=STUB + 0x100)
hits = set()
uc.hook_add(UC_HOOK_CODE, lambda u, a, s, d: hits.add(a), begin=FUNC, end=FUNC + 4 * COUNT - 1)
n = int(sys.argv[2]) if len(sys.argv) > 2 else 500
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        mask, native = rng.choice([0, 0xf, 0xffffffff, 1 << rng.randrange(32), rng.getrandbits(32)]), rng.randrange(1, 1 << 31)
        uc.mem_write(DATA, rng.randbytes(0x100)); uc.mem_write(DATA + 0xd0, struct.pack('<Q', native))
        log.clear()
        uc.reg_write(X[0], DATA); uc.reg_write(X[1], mask)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.emu_start(FUNC, END, count=10000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END
        out.write(struct.pack('<III', mask, native, len(log)))
        for e in log: out.write(struct.pack('<6I', *e))
want = {FUNC + 4 * i for i in range(COUNT) if img[FUNC - B + 4 * i:FUNC - B + 4 * i + 4] not in (bytes(4), struct.pack('<I', 0xd503201f))}
print('coverage: %d / %d' % (len(want & hits), len(want)), file=sys.stderr)
