# Runs the engine's ubo_material_copy_write 0x8009b7b0 under unicorn with its real callees (ubo_param_dirty_spread
# 0x814f1400, gfx_buffer_map 0x800a8df0, ubo_param_dirty_write 0x814f2c80 with ubo_param_copy_plain 0x814ebae0,
# gfx_buffer_flush_cached 0x800a9510, f_80021a00) and writes the cases with the engine's results for host.cpp.
# pfn_nvnBufferMap / pfn_nvnBufferFlushMappedRange are logging stubs (the map returns the buffer's own 0x400-byte
# region); the records past the count are written too (the masks' bits past it reach them); libc_memset / libc_memcpy are done in Python; pacibsp / autibsp / retab patched. Every parameter record has
# converter 0 (the plain copy); the converters are not run.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/material_copy_write/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: the inputs (see host.cpp's Case), then the engine's results: the dirty state's words
# (shared[4], copies[32], flags, copy_dirty), the four buffers' 0x400 bytes, u32 n_log, n_log · (u32 kind, u64 a,
# u64 b, u64 c).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x8009b7b0, 0x8009b8a0), (0x814f1400, 0x814f14b4), (0x814ebae0, 0x814ebbc0),
               (0x814f2c80, 0x814f2df4)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp -> nop
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)   # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x10000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
PFN_MAP, PFN_FLUSH = 0x84d674a0, 0x84d674b0
S_MAP, S_FLUSH = STUB, STUB + 0x10
uc.mem_write(PFN_MAP, struct.pack('<Q', S_MAP))
uc.mem_write(PFN_FLUSH, struct.pack('<Q', S_FLUSH))
PLT_MEMSET, PLT_MEMCPY = 0x83c62360, 0x83c62370

MAT, M, PX, X, SMASK, SHARED, COPIES, BUFS, VALS, DST, REC, OFFS = (
    D, D + 0x100, D + 0x200, D + 0x300, D + 0x400, D + 0x500, D + 0x600, D + 0x700, D + 0x1000, D + 0x2000,
    D + 0x3000, D + 0x3800)
NVN0 = 0x5000
NP_MAX, NB, DSZ = 64, 4, 0x400

log = []

def ret_to_lr(uc):
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)]
    if addr == PLT_MEMSET:
        uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
        ret_to_lr(uc)
    elif addr == PLT_MEMCPY:
        uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
        ret_to_lr(uc)
    elif addr == S_MAP:
        k = x[0] - NVN0
        assert 0 <= k < NB, hex(x[0])
        log.append((0, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, DST + DSZ * k)
        ret_to_lr(uc)
    elif addr == S_FLUSH:
        log.append((1, x[0], x[1], x[2]))
        ret_to_lr(uc)
uc.hook_add(UC_HOOK_CODE, hook, begin=PLT_MEMSET, end=PLT_MEMCPY)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x20)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        log.clear()
        copy = rng.choice([0, 1, 2, rng.randrange(0, 4)])
        block_size = rng.choice([0, 0x100, 0x400, rng.getrandbits(32)])
        copy_count = rng.choice([0, 1, 2, 3, 3, 4])
        words = rng.choice([0, 1, 2, 2, 3])
        unk18 = rng.choice([0, 1, 1, rng.randrange(-2, 3)])
        flags = rng.choice([0, 1, 1, rng.getrandbits(8)])
        copy_dirty = rng.choice([0, 1 << copy, 0xff, rng.getrandbits(8)])
        always = rng.choice([0, 0, 1, rng.getrandbits(16)])
        nparams = rng.choice([0, 1, rng.randrange(1, 33), rng.randrange(1, NP_MAX + 1)])
        table_null = rng.random() < 0.05
        x_null = rng.random() < 0.05

        def mask():
            return rng.choice([0, rng.getrandbits(32), rng.getrandbits(32) & rng.getrandbits(32), 0xffffffff])
        shared = [mask() for _ in range(4)]
        copies = [mask() for _ in range(32)]
        smask = [rng.choice([0, 0, mask()]) for _ in range(2)]
        params = [(rng.randrange(0, (DSZ - 0x40) // 4) * 4, rng.randrange(0, (DSZ - 0x40) // 4) * 4,
                   rng.choice([rng.randrange(0, 0x10), rng.randrange(0x10, 0x1c), rng.randrange(0, 0x20)]))
                  for _ in range(NP_MAX)]   # (all 64: a mask bit past the count reads its record too)
        vals = bytes(rng.getrandbits(8) for _ in range(DSZ))
        bflags = [rng.choice([0, 2, rng.getrandbits(8)]) for _ in range(NB)]
        dst0 = bytes(rng.getrandbits(8) for _ in range(NB * DSZ))

        uc.mem_write(D, bytes(0x4000))
        mat = bytearray(0x80)
        struct.pack_into('<Q', mat, 0, M)
        struct.pack_into('<QQiiiBB', mat, 0x10, SHARED, COPIES, copy_count, words, unk18, flags, copy_dirty)
        struct.pack_into('<QQ', mat, 0x40, BUFS, VALS)
        struct.pack_into('<QQ', mat, 0x60, block_size, 0x1234)
        uc.mem_write(MAT, bytes(mat))
        m = bytearray(0xb0)
        struct.pack_into('<Q', m, 0x10, 0 if table_null else PX)
        struct.pack_into('<Q', m, 0x60, OFFS)
        struct.pack_into('<Q', m, 0x80, SMASK)
        struct.pack_into('<H', m, 0xa4, always)
        uc.mem_write(M, bytes(m))
        uc.mem_write(PX, struct.pack('<Q', 0 if x_null else X))
        x = bytearray(0x50)
        struct.pack_into('<Q', x, 0x20, REC)
        struct.pack_into('<H', x, 0x4a, nparams)
        uc.mem_write(X, bytes(x))
        for i, (bo, vo, t) in enumerate(params):
            uc.mem_write(REC + 0x18 * i, struct.pack('<QQHBB4x', 0, 0, vo, t, 0))
            uc.mem_write(OFFS + 4 * i, struct.pack('<i', bo))
        uc.mem_write(SMASK, struct.pack('<2I', *smask))
        uc.mem_write(SHARED, struct.pack('<4I', *shared))
        uc.mem_write(COPIES, struct.pack('<32I', *copies))
        for k in range(NB):
            uc.mem_write(BUFS + 0x48 * k, bytes([0, bflags[k]]) + bytes(6) + struct.pack('<Q', NVN0 + k))
        uc.mem_write(VALS, vals)
        uc.mem_write(DST, dst0)

        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, MAT)
        uc.reg_write(UC_ARM64_REG_X1, copy | (rng.getrandbits(32) << 32))   # w1: the upper half not read
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try:
            uc.emu_start(0x8009b7b0, END, count=200000)
        except UcError:
            print(hex(uc.reg_read(UC_ARM64_REG_PC)), [hex(uc.reg_read(r)) for r in (UC_ARM64_REG_X30, UC_ARM64_REG_X8, UC_ARM64_REG_X22, UC_ARM64_REG_SP)], file=sys.stderr)
            raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

        out.write(struct.pack('<IQiiiBBHIBB', copy, block_size, copy_count, words, unk18, flags, copy_dirty, always,
                              nparams, table_null, x_null))
        out.write(struct.pack('<4I', *shared) + struct.pack('<32I', *copies) + struct.pack('<2I', *smask))
        for bo, vo, t in params:
            out.write(struct.pack('<iHB', bo, vo, t))
        out.write(vals + bytes(bflags) + dst0)
        r_shared = bytes(uc.mem_read(SHARED, 16))
        r_copies = bytes(uc.mem_read(COPIES, 128))
        r_fl = bytes(uc.mem_read(MAT + 0x2c, 2))
        out.write(r_shared + r_copies + r_fl + bytes(uc.mem_read(DST, NB * DSZ)))
        out.write(struct.pack('<I', len(log)))
        for e in log:
            out.write(struct.pack('<IQQQ', *e))

main()
