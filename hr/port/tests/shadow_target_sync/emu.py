# Runs the engine's f_807319e0 (shadow_target_sync, whole; PAC patched, libc_memcpy as the image's code) under unicorn
# and writes each case with the engine's results for host.cpp, which runs hr/port/shadow/shadow_target_sync.cpp on the
# same bytes (mapped at the same addresses) and compares bitwise. os_lock_mutex / os_unlock_mutex, desc_register_view
# (returns a random id) and f_809e8270 are patched to ret and logged. [g_84ca2d50] / [g_84ca2d60] (0x84ea1ba8 /
# 0x84e9fca8) are pointed at the case's G and M. uc.ctl_flush_tb() before every run; the stop pc asserted.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_target_sync/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 w1, the region 0x10000000..+0x5000; u32 events (u32 len, words); the region after.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, FN, FN_END = 0x80000000, 0x807319e0, 0x80731c3c
LOCK, UNLOCK, REG, REFRESH = 0x83c62460, 0x83c62470, 0x834bf750, 0x809e8270
T, G, S, M, SLOTS, ITEMS, DATA, SIZE = 0x10000000, 0x10001000, 0x10001100, 0x10002000, 0x10003000, 0x10004000, 0x10000000, 0x5000
STK, END = 0x400000, 0x500000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for a in range(FN, FN_END, 4):
    w = struct.unpack_from('<I', img, a - B)[0]
    if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
    elif w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
for a in (LOCK, UNLOCK, REG, REFRESH): struct.pack_into('<I', img, a - B, 0xd65f03c0)
struct.pack_into('<Q', img, 0x84ea1ba8 - B, G); struct.pack_into('<Q', img, 0x84e9fca8 - B, M)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
st = {}
def hook(uc, addr, size, ud):
    r = lambda x: uc.reg_read(x)
    if addr == LOCK: assert r(UC_ARM64_REG_X0) == M + 0x9d0; st['ev'].append((1,))
    elif addr == UNLOCK: assert r(UC_ARM64_REG_X0) == M + 0x9d0; st['ev'].append((2,))
    elif addr == REG:
        assert r(UC_ARM64_REG_X0) == M and r(UC_ARM64_REG_X4) == 0x83d07e0a
        idv = st['rng'].getrandbits(32)
        st['ev'].append((3, idv, r(UC_ARM64_REG_X2) - T, r(UC_ARM64_REG_X3) & 0xffffffff, r(UC_ARM64_REG_X5) & 0xffffffff)
                        + struct.unpack('<8I', uc.mem_read(r(UC_ARM64_REG_X1), 32)))
        uc.reg_write(UC_ARM64_REG_X0, idv)
    elif addr == REFRESH: st['ev'].append((4, r(UC_ARM64_REG_X0) - T, r(UC_ARM64_REG_X1) & 0xffffffff))
for a in (LOCK, UNLOCK, REG, REFRESH): uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
COV = set(range(FN, FN_END, 4)); hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block, begin=FN, end=FN_END - 1)

def make(rng):
    d = bytearray(rng.getrandbits(8) for _ in range(SIZE))
    base = rng.choice([0, 3, 100])
    cnt = rng.choice([0, 1, 4, 8])
    def vid(): return rng.choice([-1, -1, base, base + 1, base + 3, base + 7, base + 9, rng.getrandbits(31)]) & 0xffffffff
    d[0xd0] = rng.getrandbits(8)
    struct.pack_into('<I', d, 0x250, vid())
    struct.pack_into('<Q', d, G - T + 0xe8, S)
    struct.pack_into('<I', d, S - T + 0x68, vid())
    struct.pack_into('<IQ', d, M - T + 0x9f0, cnt, 0); struct.pack_into('<Q', d, M - T + 0x9f8, SLOTS)
    for k in range(2):
        c = rng.choice([0, 1, 3, 7, 8]); struct.pack_into('<iiQ', d, M - T + 0xa00 + 16 * k, c, rng.choice([0, c, c + 1, 8]), ITEMS + 0x40 * k)
    d[M - T + 0xa60] = rng.choice([0, 1, 2, 0xff]); struct.pack_into('<H', d, M - T + 0xa62, base)
    for k in range(8): struct.pack_into('<i', d, SLOTS - T + 0x28 * k, rng.choice([0, 1, 1, 2, 5, -1]))
    return rng.choice([1, 1, 2, 3, 0]), bytes(d)

def run(c, rng):
    w1, d = c
    uc.mem_write(DATA, d); uc.mem_write(STK, bytes(0x10000))
    st.update(ev=[], rng=rng)
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, T), (UC_ARM64_REG_X1, w1), (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(FN, END, count=20000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
    return st['ev'], bytes(uc.mem_read(DATA, SIZE))

n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
with open(sys.argv[1], 'wb') as out:
    out.write(struct.pack('<I', n))
    for i in range(n):
        c = make(rng)
        ev, after = run(c, rng)
        out.write(struct.pack('<I', c[0]) + c[1] + struct.pack('<I', len(ev)))
        for e in ev: out.write(struct.pack('<I%dI' % len(e), len(e), *e))
        out.write(after)
print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
print('unreached: ' + (' '.join('%x' % a for a in sorted(COV - hits)) or 'none'), file=sys.stderr)
