# Runs the engine's cull_view_setup 0x807cd670 under unicorn and writes the cases for host.cpp.
# (the list is the pipeline's own, at +0x31f8). The region is zero but for the words the function reads (random, edge values, the 1 / 0 / other bytes its compares
# test) and the view slots (random bytes); the emulator asserts that nothing outside the list's counter and the slots
# changed. Usage (repository root): work/venv/bin/python -I hr/port/tests/cull_view_setup/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 n_writes, n_writes · (u32 offset, u32 size, bytes) (the region before, from zero), then
# the engine's result (u32), list counter (u32) and the four slots after (4 · 0x830 bytes).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
D, REGION = 0x10000000, 0x14000
STK, END = 0x20000000, 0x20008000
LIST, L, VD, VIEWS, SET, O680, O580, O560, VR = 0x41f8, 0x1000, 0x6000, 0xc000, 0x10000, 0x12000, 0x12800, 0x13000, 0x13800
NSLOT = 4
img = open('work/re/oot/export/image.bin', 'rb').read()
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, img)
uc.mem_map(D, REGION)
uc.mem_map(STK, 0x10000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
seen = set()
uc.hook_add(UC_HOOK_CODE, lambda uc, a, s, u: seen.add(a), begin=0x807cd670, end=0x807cdc48)

def byte(rng):
    return rng.choice((0, 1, 1, 1, 2, rng.getrandbits(8)))

def f32(rng):
    r = rng.random()
    if r < 0.6: return struct.unpack('<I', struct.pack('<f', rng.uniform(-1e4, 1e4)))[0]
    return rng.choice((0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0x7fa00001, 0xffc12345, 1, rng.getrandbits(32)))

def case(rng):
    w = []
    def put(off, fmt, *v):
        w.append((off, struct.pack('<' + fmt, *v)))
    cnt = rng.choice((NSLOT, rng.randint(0, NSLOT), 0x80000005))
    ctr = rng.choice((rng.randint(0, NSLOT + 2), 0xffffffff, 0x80000001 if cnt > NSLOT else 0))
    if cnt > NSLOT and ctr >= NSLOT and ctr < cnt:   # a slot past the array: keep it in the four
        ctr = rng.randint(0, NSLOT - 1)
    put(LIST + 0x10, 'I', ctr)
    put(LIST + 0x80, 'I', cnt)
    put(LIST + 0x88, 'Q', D + VIEWS)
    w.append((VIEWS, rng.getrandbits(8 * 0x830 * NSLOT).to_bytes(0x830 * NSLOT, 'little')))
    for s in range(NSLOT):   # V+0x700: the bit-3 test's word (signed >= 1)
        put(VIEWS + 0x830 * s + 0x700, 'i', rng.choice((0, 1, 2, -1, -0x80000000, 0x7fffffff, rng.getrandbits(31))))
    put(L + 0x168, 'Q', D + O680)
    w.append((O680 + 0x680, bytes([byte(rng)])))
    put(L + 0xae8, 'Q', D + SET)
    for o in (0x4e0, 0x520, 0xa40, 0x19f8):
        w.append((SET + o, bytes([byte(rng)])))
    put(L + 0xd14, 'H', rng.getrandbits(16))
    vi = rng.choice((rng.randint(0, 31), rng.getrandbits(8)))
    put(L + 0xe40, 'I', rng.choice((rng.getrandbits(32), 1 << (vi & 31), 0, 0xffffffff)))
    put(L + 0xe44, 'I', rng.choice((rng.getrandbits(32), 1 << (vi & 31), 0, 0xffffffff)))
    w.append((L + 0x190c, bytes([rng.choice((0, 1, 2, 3, 4, rng.getrandbits(8)))])))
    put(L + 0x1b60, 'Q', D + O580)
    w.append((O580 + 0x580, bytes([byte(rng)])))
    put(L + 0x2f08, 'Q', D + O560)
    w.append((O560 + 0x560, bytes([byte(rng)])))
    put(L + 0x30f8, 'Q', rng.choice((0, 0, rng.getrandbits(64))))
    w.append((L + 0x3b39, bytes([rng.getrandbits(8)])))
    put(L + 0x3b44, 'I', f32(rng))
    put(L + 0x3b70, 'Q', rng.choice((0, 0, rng.getrandbits(64), 1)))
    w.append((VD + 8, bytes([vi])))
    put(VD + 0x18, 'Q', D + VR)
    put(VD + 0x54d0, 'I', f32(rng))
    put(VD + 0x54d4, 'I', f32(rng))
    put(VD + 0x54dc, 'H', rng.getrandbits(16))
    put(VR + 0x22c, 'I', f32(rng))
    put(VR + 0x2d0, 'Q', rng.getrandbits(64))
    mem = bytearray(REGION)
    for o, b in w:
        mem[o:o + len(b)] = b
    uc.mem_write(D, bytes(mem))
    for r, v in zip((UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2), (D + LIST, D + L, D + VD)):
        uc.reg_write(r, v)
    uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
    uc.reg_write(UC_ARM64_REG_X30, END)
    uc.ctl_flush_tb()
    uc.emu_start(0x807cd670, END, count=10000)
    assert uc.reg_read(UC_ARM64_REG_PC) == END
    after = bytes(uc.mem_read(D, REGION))
    changed = [i for i in range(REGION) if after[i] != mem[i]]
    assert all(LIST + 0x10 <= i < LIST + 0x14 or VIEWS <= i < VIEWS + 0x830 * NSLOT for i in changed), hex(changed[0])
    return w, after, uc.reg_read(UC_ARM64_REG_X0) & 0xffffffff

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out = open(sys.argv[1], 'wb')
    out.write(struct.pack('<I', n))
    for _ in range(n):
        w, after, index = case(rng)
        out.write(struct.pack('<I', len(w)))
        for o, b in w:
            out.write(struct.pack('<II', o, len(b)) + b)
        out.write(struct.pack('<I', index) + after[LIST + 0x10:LIST + 0x14] + after[VIEWS:VIEWS + 0x830 * NSLOT])
    miss = [a for a in range(0x807cd670, 0x807cdc4c, 4) if a not in seen]
    print('not reached: %d %s' % (len(miss), ' '.join('%x' % a for a in miss[:20])), file=sys.stderr)

main()
