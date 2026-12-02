# The precomputed culling's file parsers under unicorn on random files. Kinds: 0 pcc_bcul_parse 0x82be0e10, 1
# pcc_bbox_parse 0x80bfedf0. The stream classes' functions run from the image. Stubs: the heap's allocation (its vfunc +0x30
# and f_8005ea70: the case's memory, or null), the free f_805034e0.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/precomputed_files/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 kind, file size, allocations that succeed, result, the region's 0x2000 bytes before, after; u32
# log length, entries of 2 u64 (1 allocate / 2 free, size / address).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B, D, SIZE, STK, END = 0x80000000, 0x10000000, 0x2000, 0x20000000, 0x30000000
FN, SPANS = [0x82be0e10, 0x80bfedf0], [(0x82be0e10, 0x82be1b80), (0x80bfedf0, 0x80bff1dc)]
OBJ, HEAP, VT, DATA, MEM = 0x0, 0x100, 0x200, 0x400, (0x1000, 0x1800)
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
PAC = {0xd503237f: 0xd503201f, 0xd503233f: 0xd503201f, 0xd50323ff: 0xd503201f, 0xd50323bf: 0xd503201f,
       0xd65f0fff: 0xd65f03c0, 0xd65f0bff: 0xd65f03c0}
for lo, hi in SPANS + [(0x801080a0, 0x80108230), (0x834a0000, 0x834a1100), (0x8349b2f0, 0x8349b310), (0x8349fd00, 0x8349fe10),
                       (0x80bfed90, 0x80bfedf0), (0x80bff1e0, 0x80bff250), (0x80ee8af0, 0x80ee8c10)]:
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in PAC: struct.pack_into('<I', img, a - B, PAC[w])
ALLOC, FREE, VALLOC = 0x8005ea70, 0x805034e0, END + 0x100
EXCLUDED = [int(l, 16) for l in open('hr/port/tests/precomputed_files/never_hidden.txt').read().split()]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xffffff) & ~0xfff)
uc.mem_write(B, bytes(img))
for base, size in ((D, SIZE), (STK, 0x10000), (END, 0x1000)): uc.mem_map(base, size)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
HM = struct.unpack_from('<Q', img, 0x84c9dff0 - B)[0]
uc.mem_write(HM, struct.pack('<Q', D + HEAP))
st = {}
def on_stub(uc, a, sz, ud):
    if a == FREE: st['log'].append((2, uc.reg_read(UC_ARM64_REG_X0)))
    else:
        st['log'].append((1, uc.reg_read(UC_ARM64_REG_X1)))
        uc.reg_write(UC_ARM64_REG_X0, D + MEM[st['n'] & 1] if st['n'] < st['ok'] else 0)
        st['n'] += 1
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in (ALLOC, FREE, VALLOC): uc.hook_add(UC_HOOK_CODE, on_stub, begin=a, end=a)
hits = set()
for lo, hi in SPANS: uc.hook_add(UC_HOOK_BLOCK, lambda uc, a, sz, ud: hits.update(range(a, a + sz, 4)), begin=lo, end=hi - 1)

def make(rng, kind):
    d = bytearray(rng.randbytes(SIZE))
    struct.pack_into('<QQ', d, HEAP, D + VT, D + HEAP); struct.pack_into('<Q', d, VT + 0x30, VALLOC)
    version = 2 if rng.random() < .93 else rng.randint(0, 3)
    if kind == 0:
        n = rng.choice((0, 1, 3, 20, 60))
        hashes = [rng.choice((rng.getrandbits(64), rng.getrandbits(64), rng.getrandbits(64), rng.choice(EXCLUDED),
                              (rng.choice(EXCLUDED) + rng.choice((-1, 1))) % 2**64, rng.getrandbits(6), rng.randint(0x3e, 0x42))) for _ in range(n)]
        if rng.random() < .8: hashes = list(dict.fromkeys(hashes))
        count = len(hashes) if rng.random() < .8 else rng.choice((0, 1, max(len(hashes) // 3, 1), 0x80000000, 0x40000000))
        data = struct.pack('<IQII', version, rng.getrandbits(64), rng.getrandbits(32), count) + b''.join(struct.pack('<Q', h) for h in hashes)
    else:
        n = rng.choice((0, 1, 2, 5, 12))
        boxes = [struct.pack('<Q9f', 0x939c55348b5b2455 if rng.random() < .2 else rng.getrandbits(64), *(rng.uniform(-100, 100) for _ in range(9))) for _ in range(n)]
        count = n if rng.random() < .75 else rng.choice((0, 1, n + 1, 0xffffffff, n // 2))
        data = struct.pack('<II', version, count) + b''.join(boxes)
    if rng.random() < .12: data = data[:rng.randint(0 if kind else 1, len(data))]
    if kind == 0 and rng.random() < .03: data = b''
    d[DATA:DATA + len(data)] = data
    return bytes(d), len(data)

out, n, seed = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 2000, int(sys.argv[3]) if len(sys.argv) > 3 else 1
rng = random.Random(seed)
with open(out, 'wb') as fo:
    fo.write(struct.pack('<I', n))
    for c in range(n):
        kind = c % 2
        d, size = make(rng, kind)
        st.update(log=[], n=0, ok=rng.choice((2, 2, 2, 2, 2, 2, 0, 1)))
        uc.mem_write(D, d)
        for r, v in ((UC_ARM64_REG_X0, D + OBJ), (UC_ARM64_REG_X1, D + DATA), (UC_ARM64_REG_X2, size), (UC_ARM64_REG_X3, D + HEAP),
                     (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X29, STK + 0x8800), (UC_ARM64_REG_X30, END)): uc.reg_write(r, v)
        uc.emu_start(FN[kind], END, count=1000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        fo.write(struct.pack('<4I', kind, size, st['ok'], uc.reg_read(UC_ARM64_REG_X0) & 1) + d + bytes(uc.mem_read(D, SIZE)))
        fo.write(struct.pack('<I', len(st['log'])) + b''.join(struct.pack('<2Q', *e) for e in st['log']))
cover = {a for lo, hi in SPANS for a in range(lo, hi, 4)}
print('coverage: %d / %d' % (len(hits & cover), len(cover)), file=sys.stderr)
miss = sorted(cover - hits)
if miss: print('unreached:', ' '.join(hex(a) for a in miss[:60]), file=sys.stderr)
