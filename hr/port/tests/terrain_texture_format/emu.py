# Runs the engine's reads of the texture format table g_83f47b44 under unicorn and writes the cases for host.cpp:
#   - the ten one-byte accessors whole (f_8353e280 +8, f_8353e2b0 +w1 sxtw, f_8353e2e0 +0xa, f_8353e310 +0xb,
#     f_8353e340 +0xd, f_8353e370 +0xe, f_8353e3a0 +0x12, f_8353e3f0 +0x10, f_8353e420 +0x11, f_8353e480 +0x13) for
#     formats 0x00..0x5e (f_8353e2b0 with w1 = 0..20);
#   - the row address alone for any 32-bit format: f_8353e2b0 0x8353e2b0..0x8353e2c8 (stopped before its load), and the
#     inline copies of tera_ground_node_test 0x807fb4f4..0x807fb504 (x9 a u16) and tera_normalmap_draw 0x809f1ec0..
#     0x809f1ed0 (x8 a byte).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/terrain_texture_format/emu.py <cases.bin> [n] [seed]
# File: u32 n_bytes; per case u32 fn index, u32 format, i32 w1, u8 result; u32 n_addr; per case u32 site, u32 format,
# u64 the engine's row address.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
TABLE = 0x83f47b44
END = 0x30000000
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(END, 0x1000)
uc.mem_write(END, struct.pack('<I', 0xd65f03c0) * 0x400)

ACC = [0x8353e280, 0x8353e2b0, 0x8353e2e0, 0x8353e310, 0x8353e340, 0x8353e370, 0x8353e3a0, 0x8353e3f0, 0x8353e420,
       0x8353e480]
# the address sites: (start, stop, input register, output register)
SITES = [(0x8353e2b0, 0x8353e2cc, UC_ARM64_REG_X0, UC_ARM64_REG_X8),
         (0x807fb4f4, 0x807fb508, UC_ARM64_REG_X9, UC_ARM64_REG_X9),
         (0x809f1ec0, 0x809f1ed4, UC_ARM64_REG_X8, UC_ARM64_REG_X8)]
RANGE = set()
for a in ACC:
    RANGE.update(range(a, a + 0x24, 4))
for s, e, _, _ in SITES[1:]:
    RANGE.update(range(s, e, 4))
hits = set()

def code(uc, addr, size, ud):
    if addr in RANGE: hits.add(addr)

uc.hook_add(UC_HOOK_CODE, code, begin=0x807fb000, end=0x8353e4a0)

def junk(rng):
    for r in range(UC_ARM64_REG_X0, UC_ARM64_REG_X28 + 1):
        uc.reg_write(r, rng.getrandbits(64))

def run(pc, stop, regs, rng):
    junk(rng)
    for r, v in regs:
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(pc, stop)
    assert uc.reg_read(UC_ARM64_REG_PC) == stop, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    byte_cases = []
    for f in range(95):
        for i, a in enumerate(ACC):
            ws = range(21) if i == 1 else [0]
            for w in ws:
                # the upper halves of x0 / x1 are junk: the accessors read w0 (uxtw) and w1 (sxtw) only
                run(a, END, [(UC_ARM64_REG_X0, (rng.getrandbits(32) << 32) | f),
                             (UC_ARM64_REG_X1, (rng.getrandbits(32) << 32) | w)], rng)
                byte_cases.append((i, f, w, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff))
    out.write(struct.pack('<I', len(byte_cases)))
    for i, f, w, r in byte_cases:
        assert r < 0x100
        out.write(struct.pack('<IIiB', i, f, w, r))
    addr_cases = []
    edges = [0, 1, 0x5e, 0x5f, 0xff, 0xffff, 0x10000, 0x0c30c30c, 0x0c30c30d, 0x7fffffff, 0x80000000, 0xffffffff]
    for c in range(n):
        site = c % 3
        f = edges[c // 3] if c // 3 < len(edges) else rng.getrandbits(rng.choice((8, 16, 32)))
        if site == 1: f &= 0xffff           # ldrh
        if site == 2: f &= 0xff             # ldrb
        s, e, rin, rout = SITES[site]
        # x0's upper half junk for the accessor; the inline copies take a zero-extended load
        v = ((rng.getrandbits(32) << 32) | f) if site == 0 else f
        run(s, e, [(rin, v)], rng)
        addr_cases.append((site, f, uc.reg_read(rout)))
    out.write(struct.pack('<I', len(addr_cases)))
    for site, f, a in addr_cases:
        out.write(struct.pack('<IIQ', site, f, a))
    miss = sorted(RANGE - hits)
    print('coverage: %d / %d' % (len(RANGE & hits), len(RANGE)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
