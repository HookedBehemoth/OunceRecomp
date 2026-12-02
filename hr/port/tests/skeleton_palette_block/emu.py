# Runs the engine's skeleton palette block write ubo_shape_block_write 0x81500200 (nn::g3d::SkeletonObj::CalculateMtxBlock) under unicorn with its real callees (gfx_buffer_map 0x800a8df0, gfx_buffer_flush_cached
# 0x800a9510, f_80021a00) and writes the cases with the engine's results for host_libs.cpp. The NVN procs (map,
# flush) are logging stubs; the map returns the buffer's own 0x400-byte region. pacibsp / autibsp / retab patched over
# the function.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/skeleton_palette_block/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(0x81500200, 0x8150055c, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff):
        struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff:
        struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x20000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
S_MAP, S_INV, S_FLUSH = STUB, STUB + 0x10, STUB + 0x20
uc.mem_write(0x84d674a0, struct.pack('<Q', S_MAP))
uc.mem_write(0x84d674b8, struct.pack('<Q', S_INV))
uc.mem_write(0x84d674b0, struct.pack('<Q', S_FLUSH))
REG, RSZ, NVN0 = D + 0x8000, 0x400, 0x1000
ENTRY = 0x81500200

log = []


def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)]
    if addr == S_MAP:
        log.append((0, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, REG + RSZ * (x[0] - NVN0))
    elif addr == S_INV:
        log.append((1, x[0], x[1], x[2]))
    elif addr == S_FLUSH:
        log.append((2, x[0], x[1], x[2]))
    else:
        return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))


uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x30)


def record(flags, nvn):
    return bytes([0, flags]) + bytes(6) + struct.pack('<Q', nvn) + bytes(0x38)


def fl(rng):
    k = rng.random()
    if k < 0.1:
        return rng.choice([0.0, -0.0, 1.0, -1.0])
    return rng.uniform(-100.0, 100.0)


def run(regs, args):
    log.clear()
    uc.mem_write(REG, regs)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3), args):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(ENTRY, END, count=1000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))


def write_log(out):
    out.write(struct.pack('<I', len(log)))
    for e in log:
        out.write(struct.pack('<IQQQ', *e))


# File: u32 n; per case: the inputs (host_libs.cpp reads them in this order), the 3 regions after, the log.
NC, NBONE, NENT = 3, 8, 9
SKEL, RES, M2B, INV, WORLD, RECS = D, D + 0x100, D + 0x200, D + 0x300, D + 0x800, D + 0x1000


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        block_size = rng.choice([0, 0x1b0, 0x400, rng.randrange(1, 0x400)])
        copy = rng.randrange(NC)
        smooth = rng.randrange(5)
        rigid = rng.randrange(NENT - smooth + 1)
        m2b = [rng.randrange(NBONE) for _ in range(NENT)]
        inv = struct.pack('<%df' % (12 * NENT), *[fl(rng) for _ in range(12 * NENT)])
        world = struct.pack('<%df' % (16 * NBONE), *[fl(rng) for _ in range(16 * NBONE)])
        rec_flags = [rng.choice([0, 2, rng.randrange(256)]) for _ in range(NC)]
        regs = bytes(rng.getrandbits(8) for _ in range(NC * RSZ))
        uc.mem_write(D, bytes(0x8000))
        uc.mem_write(SKEL, struct.pack('<Q', RES) + bytes(0x18) + struct.pack('<Q', WORLD) + bytes(0x10) +
                     struct.pack('<QQ', RECS, block_size))
        uc.mem_write(RES + 0x18, struct.pack('<QQ', M2B, INV))
        uc.mem_write(RES + 0x3a, struct.pack('<HH', smooth, rigid))
        uc.mem_write(M2B, struct.pack('<%dh' % NENT, *m2b))
        uc.mem_write(INV, inv)
        uc.mem_write(WORLD, world)
        for c in range(NC):
            uc.mem_write(RECS + 0x48 * c, record(rec_flags[c], NVN0 + c))
        run(regs, (SKEL, copy | (rng.getrandbits(32) << 32)))
        out.write(struct.pack('<QIHH', block_size, copy, smooth, rigid) + struct.pack('<%dh' % NENT, *m2b))
        out.write(inv + world + bytes(rec_flags) + regs + bytes(uc.mem_read(REG, NC * RSZ)))
        write_log(out)


main()
