# Runs the range job's release f_8093dc50 under unicorn and writes the cases for host_libs.cpp. The owner's two
# destructors and the pool's virtual +0x38 are logged stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_range_job/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: 0x80 bytes before, 0x80 after, u32 logs, per log u32 (1 destroy, 2 delete, 3 pool's free).
# The memory: +0 the job, +0x20 the owner, +0x40 the pool.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *
B, D, STK, STUB, FN = 0x80000000, 0x10000000, 0x20000000, 0x30000000, 0x8093dc50
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN + 0x6c, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff), uc.mem_write(B, bytes(img))
for a in (D, STK, STUB): uc.mem_map(a, 0x10000)
DESTROY, DELETE, FREE, END, VT = STUB, STUB + 4, STUB + 8, STUB + 0x800, D + 0x200
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
log = []
def hook(uc, a, size, ud):
    log.append({DESTROY: 1, DELETE: 2, FREE: 3}[a])
    assert uc.reg_read(UC_ARM64_REG_X0) == (D + 0x40 if a == FREE else D + 0x20)
    assert a != FREE or uc.reg_read(UC_ARM64_REG_X1) == D + 0x20
uc.hook_add(UC_HOOK_CODE, hook, begin=DESTROY, end=FREE)
n, rng = int(sys.argv[2]), random.Random(int(sys.argv[3]))
out = open(sys.argv[1], 'wb'); out.write(struct.pack('<I', n))
for _ in range(n):
    m = bytearray(rng.getrandbits(8) for _ in range(0x80))
    struct.pack_into('<Q', m, 0x18, rng.choice((0, D + 0x20, D + 0x20)))
    struct.pack_into('<Q', m, 0x20, VT), struct.pack_into('<Q', m, 0x38, rng.choice((0, D + 0x40))), struct.pack_into('<Q', m, 0x40, VT + 0x100)
    uc.mem_write(D, bytes(m)), uc.mem_write(VT, struct.pack('<QQ', DESTROY, DELETE)), uc.mem_write(VT + 0x138, struct.pack('<Q', FREE))
    log.clear()
    uc.reg_write(UC_ARM64_REG_X0, D), uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000), uc.reg_write(UC_ARM64_REG_X30, END)
    uc.emu_start(FN, END)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    out.write(bytes(m) + bytes(uc.mem_read(D, 0x80)) + struct.pack('<I', len(log)) + struct.pack('<%dI' % len(log), *log))
