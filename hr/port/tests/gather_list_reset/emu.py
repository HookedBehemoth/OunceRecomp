# Runs two spans of actor_records_read_a 0x82c1d750 under unicorn and writes the cases with the engine's results for
# host_libs.cpp: the flip 0x82c1d794..0x82c1d7ac (x0 = x19 = the list; then the block select 0x82c1d7ac..0x82c1d7c4: the
# block address x20) and the count reset 0x82c1dc7c..0x82c1dedc (x19 = the list, x24 = 0x90 as set at 0x82c1d7b4 /
# 0x82c1dc60). The blocks' vfunc +0x28 is a stub (a random return). Cases: ring counts 0..3 and huge, cur 0 / 1 /
# random (above the ring), [L+0x14] 0..3 and random, byte [L] 0 / 1 / 2 / random, random member offsets (overlapping
# too) in a 0x1840 data block per ring entry pre-filled with random bytes.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/gather_list_reset/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = open(IMG, 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
DAT, STK, STUB = 0x1000000, 0x400000, 0x10000
uc.mem_map(DAT, 0x100000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
DSZ, NB = 0x1840, 4
L, BLK, VT, MEM, DATA = DAT, DAT + 0x1000, DAT + 0x2000, DAT + 0x3000, DAT + 0x10000
rng = None
stop = 0

def hook(uc, addr, size, _):
    if addr == STUB:
        uc.reg_write(UC_ARM64_REG_X0, rng.choice([0x40, 0x100, 1]))
        uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
    elif addr == stop:
        uc.emu_stop()
uc.hook_add(UC_HOOK_CODE, hook)

def run(start, end, regs):
    global stop
    stop = end
    uc.ctl_flush_tb()   # (unicorn's translation-block cache has let runs go past their stop)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    for r, v in regs.items(): uc.reg_write(r, v)
    try:
        uc.emu_start(start, 0, count=100000)
    except UcError:
        print(hex(uc.reg_read(UC_ARM64_REG_PC)), [hex(uc.reg_read(r)) for r in (UC_ARM64_REG_X8, UC_ARM64_REG_X20, UC_ARM64_REG_X21, UC_ARM64_REG_X30)], file=sys.stderr)
        raise
    assert uc.reg_read(UC_ARM64_REG_PC) == end, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    global rng
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    uc.mem_write(VT + 0x28, struct.pack('<Q', STUB))
    for _ in range(n):
        nring = rng.choice([1, 2, 2, 3, NB])
        rc = rng.choice([0, 1, 2, 3, rng.getrandbits(32)])
        cur = rng.choice([0, 1, 1, rng.randrange(0, 6), rng.getrandbits(32)])
        flag = rng.choice([0, 1, 1, 2, rng.getrandbits(8)])
        ring_n = rng.choice([nring, nring, rng.randrange(0, nring + 1)])
        mems = [[rng.randrange(0, (DSZ - 4) // 4) * 4 if rng.random() < 0.9 else rng.randrange(0, DSZ - 4)
                 for _ in range(14)] for _ in range(nring)]
        init = [bytes(rng.getrandbits(8) for _ in range(DSZ)) for _ in range(nring)]
        lw = bytearray(0x30)
        lw[0] = flag
        struct.pack_into('<IIIIIQ', lw, 0x14, rc, cur, 0, ring_n, 0, BLK)   # +0x14 count, +0x18 cur, +0x20 ring_n, +0x28 ring
        uc.mem_write(L, bytes(lw))
        for k in range(nring):
            b = BLK + k * 0x90
            uc.mem_write(b, struct.pack('<QQQQ', VT, 0, MEM + k * 0x100, DATA + k * 0x2000) + bytes(0x70))
            uc.mem_write(MEM + k * 0x100, struct.pack('<Q', MEM + k * 0x100 + 0x10))
            uc.mem_write(MEM + k * 0x100 + 0x10, b''.join(struct.pack('<IIHBB', rng.getrandbits(32), o, 0, rng.getrandbits(8), 0) for o in mems[k]))
            uc.mem_write(DATA + k * 0x2000, init[k])
        # the flip and the select
        run(0x82c1d794, 0x82c1d7c4, {UC_ARM64_REG_X0: L, UC_ARM64_REG_X19: L})
        cur_after = struct.unpack('<I', uc.mem_read(L + 0x18, 4))[0]
        sel = (uc.reg_read(UC_ARM64_REG_X20) - BLK) // 0x90
        # the reset
        run(0x82c1dc7c, 0x82c1dedc, {UC_ARM64_REG_X19: L, UC_ARM64_REG_X24: 0x90})
        res = [bytes(uc.mem_read(DATA + k * 0x2000, DSZ)) for k in range(nring)]
        out.write(struct.pack('<IIIIII', nring, rc, cur, flag, ring_n, 0))
        for k in range(nring): out.write(b''.join(struct.pack('<I', o) for o in mems[k]))
        for k in range(nring): out.write(init[k])
        out.write(struct.pack('<II', cur_after, sel))
        for k in range(nring): out.write(res[k])

main()
