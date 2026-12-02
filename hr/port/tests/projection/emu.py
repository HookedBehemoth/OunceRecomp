# Runs sead_persp_proj_inline_a 0x8025b910 (the projection's lazy update, returning P+0xc) and f_8025d0c0 0x8025d0c0
# (an explicit-matrix projection from a 4x4 and a row flip) under unicorn on random / edge inputs; host_libs.cpp
# runs libs' sead::Projection on the same inputs and compares P's 0xf8 bytes, the return and the virtual calls.
# The image's code: both functions (pacibsp / autibsp / retab patched). The virtual update_matrix / rotate_matrix are
# logging stubs that write a pattern to P's matrix / device matrix. Coverage of both functions to stderr.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/projection/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 kind (0 update, 1 from_matrix), u8 P[0xf8] before, u8 m[0x40], i32 flip,
# i32 global mode, u32 rotation, u32 z scale, u32 z offset, u8 P[0xf8] after, u64 return (- P, or ~0), u32 log count,
# log (u32 id, u64 fn, i32 rotation), u64 the vtable's +0x58, u64 its +0x60.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
def patch(lo, hi):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
E0, E0E, E1, E1E = 0x8025b910, 0x8025bcc0, 0x8025d0c0, 0x8025d260
patch(E0, E0E); patch(E1, E1E)
DATA, STUBS, STK, STOP = 0x10000000, 0x30000000, 0x20000000, 0x20100000
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff); uc.mem_write(B, bytes(img))
uc.mem_map(DATA, 0x10000); uc.mem_map(STUBS, 0x1000); uc.mem_map(STK, 0x100000); uc.mem_map(STOP, 0x1000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x400)
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(31)]
P, VT, M = DATA, DATA + 0x200, DATA + 0x400
G_MODE = img64(0x84ca5858)
UPD, ROT = STUBS + 0x10, STUBS + 0x20
PAT_M = bytes((i * 29 + 3) & 0xff for i in range(0x40))
PAT_D = bytes((i * 53 + 7) & 0xff for i in range(0x40))
log = []
def on_stub(uc, a, sz, ud):
    x0 = uc.reg_read(XR[0])
    if a == UPD:
        assert uc.reg_read(XR[1]) == x0 + 0xc
        log.append((1, UPD, 0)); uc.mem_write(x0 + 0xc, PAT_M)
    else:
        assert uc.reg_read(XR[1]) == x0 + 0x4c and uc.reg_read(XR[2]) == x0 + 0xc
        log.append((2, ROT, uc.reg_read(XR[3]) & 0xffffffff)); uc.mem_write(x0 + 0x4c, PAT_D)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_stub, begin=UPD, end=UPD); uc.hook_add(UC_HOOK_CODE, on_stub, begin=ROT, end=ROT)
seen = set()
def on_block(uc, a, size, ud):
    for x in range(a, a + size, 4): seen.add(x)
uc.hook_add(UC_HOOK_BLOCK, on_block, begin=E0, end=E0E - 1); uc.hook_add(UC_HOOK_BLOCK, on_block, begin=E1, end=E1E - 1)

calm = [False]
def fword(rng):
    r = rng.random() if not calm[0] else 1.0
    if r < 0.05: return rng.choice([0x7fc00000, 0xffc00001, 0x7f800001, 0x7f800000, 0xff800000, 0, 0x80000000])
    if r < 0.1: return rng.getrandbits(32)
    return struct.unpack('<I', struct.pack('<f', rng.choice([rng.uniform(-10, 10), rng.uniform(0.01, 3000), rng.uniform(-1, 1), 1.0, 0.0])))[0]
def floats(rng, n): return b''.join(struct.pack('<I', fword(rng)) for _ in range(n))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for i in range(n):
        kind = rng.choice([0, 0, 1])
        calm[0] = rng.random() < 0.6   # (no special floats)
        p = bytearray(floats(rng, 0xf8 // 4))
        p[0:8] = struct.pack('<Q', VT)
        p[8] = rng.choice([0, 1, 1, 2, rng.getrandbits(8)]); p[9] = rng.choice([0, 1, 1, rng.getrandbits(8)])
        p[0xa] = rng.choice([0, 1, rng.getrandbits(8)]); p[0xb] = rng.choice([0, 1, 2, 2, 0xff, rng.getrandbits(8)])
        struct.pack_into('<i', p, 0x8c, rng.choice([0, 1, 2, 3, 4, 5, 6, -1, rng.getrandbits(31)]))
        p[0xf0:0xf8] = bytes(rng.getrandbits(8) for _ in range(8))
        vt = bytearray(0x68)
        struct.pack_into('<Q', vt, 0x58, rng.choice([0x834a6000, 0x834a5cc0, 0x834a6400, UPD]))
        struct.pack_into('<Q', vt, 0x60, rng.choice([0x834a5a20, 0x834a5a20, ROT]))
        m = floats(rng, 16)
        flip = rng.choice([0, 1, 2, 3, 4, 5, 6, -1, rng.getrandbits(31)])
        mode = rng.choice([0, 1, 2, 3, -1, rng.getrandbits(31)])
        g = [rng.getrandbits(32), fword(rng), fword(rng)]
        uc.mem_write(P, bytes(p)); uc.mem_write(VT, bytes(vt)); uc.mem_write(M, m)
        uc.mem_write(G_MODE, struct.pack('<i', mode))
        uc.mem_write(0x84e9f6b8, struct.pack('<I', g[0])); uc.mem_write(0x84d61fcc, struct.pack('<I', g[1])); uc.mem_write(0x84e9f6bc, struct.pack('<I', g[2]))
        del log[:]
        uc.reg_write(XR[0], P); uc.reg_write(XR[1], M); uc.reg_write(XR[2], flip & 0xffffffff)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(E1 if kind else E0, STOP, count=100000)
        after = bytes(uc.mem_read(P, 0xf8))
        ret = (uc.reg_read(XR[0]) - P) if kind == 0 else 0xffffffffffffffff
        out.write(struct.pack('<I', kind) + bytes(p) + m + struct.pack('<iiIII', flip if flip < 0x80000000 else flip - (1 << 32), mode if mode < 0x80000000 else mode - (1 << 32), *g) + after + struct.pack('<QI', ret & 0xffffffffffffffff, len(log)))
        for k, fn, r in log: out.write(struct.pack('<IQi', k, fn, r if r < 0x80000000 else r - (1 << 32)))
        out.write(vt[0x58:0x68])
    out.close()
    allx = list(range(E0, E0E, 4)) + list(range(E1, E1E, 4))
    miss = [a for a in allx if a not in seen]
    print('coverage: %d / %d' % (len(allx) - len(miss), len(allx)), file=sys.stderr)
    print('unreached: ' + ' '.join('%x' % a for a in miss[:64]), file=sys.stderr)

main()
