# Runs the engine's box functions f_83566170 / f_83566350 (with f_835665b0) and the shadow body's plane clip f_835671e0
# (with f_835673d0, f_834a87f0, f_835676d0, f_83567910, f_835679d0) under unicorn and writes each case with the
# engine's results for host.cpp, which runs hr/port/shadow/shadow_body_clip.cpp on the same bytes (mapped at the same
# addresses) and compares bitwise. pacibsp / autibsp patched to nop, retab to ret; libc_memset 0x83c62360 is done by the
# hook (bytes zeroed, then ret).
# Cases: a record with random light view / projection, corner indices 0..7 and a box (ordered, any order, specials);
# a body whose current list holds a box's six faces (quads, sometimes perturbed or random polygons), random list
# capacities (up to 18 polygons of up to 12 vertices), 2-vertex segment polygons (capacity 16 or fewer), current 0 / 1 /
# 2 / 3, a random epsilon, and a plane through the box (or random, or with specials). Every run zeroes the registers
# and the stack, flushes the translation-block cache and must stop at the return address (assert).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shadow_body_clip/emu.py <cases.bin> [n] [seed]
# File: u32 n; per case: u32 blob count, per blob (u32 address, u32 length, bytes); u32 output count, u32 outputs
# (the two boxes' 12 words, then the data region's words after the clip).
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
FIT, PLAIN, CLIP = 0x83566170, 0x83566350, 0x835671e0
MEMSET = 0x83c62360
COVER = [(0x83566170, 83), (0x83566350, 119), (0x835665b0, 42), (0x835671e0, 121), (0x835673d0, 190),
         (0x834a87f0, 34), (0x835676d0, 143), (0x83567910, 48), (0x835679d0, 35)]

DATA, DSIZE = 0x10000000, 0x20000
REC, BOX, OUT1, OUT2, PLANE, BODY = 0x10000000, 0x10000700, 0x10000740, 0x10000760, 0x10000780, 0x10000800
STORE = 0x10001000
STK, END = 0x400000, 0x500000

img0 = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, n in COVER:
    for a_ in range(lo, lo + 4 * n, 4):
        w_ = struct.unpack_from('<I', img0, a_ - B)[0]
        if w_ in (0xd503237f, 0xd503233f, 0xd50323ff, 0xd50323bf): struct.pack_into('<I', img0, a_ - B, 0xd503201f)
        elif w_ in (0xd65f0fff, 0xd65f0bff): struct.pack_into('<I', img0, a_ - B, 0xd65f03c0)
struct.pack_into('<I', img0, MEMSET - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img0) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img0))
uc.mem_map(DATA, DSIZE)
uc.mem_map(STK, 0x10000)
uc.mem_map(END, 0x1000)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)

def memset_hook(uc, addr, size, ud):
    x0, x1, x2 = (uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2))
    if x2: uc.mem_write(x0, bytes([x1 & 0xff]) * x2)
uc.hook_add(UC_HOOK_CODE, memset_hook, begin=MEMSET, end=MEMSET)

COV = set()
for lo, n in COVER: COV.update(range(lo, lo + 4 * n, 4))
hits = set()
def block(uc, addr, size, ud):
    for a in range(addr, addr + size, 4):
        if a in COV: hits.add(a)
uc.hook_add(UC_HOOK_BLOCK, block)

SP = [0.05]
def fb(x): return struct.unpack('<I', struct.pack('<f', x))[0]
def fspecial(rng):
    return rng.choice([0x00000000, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000,
                       0x7fc00000 | rng.getrandbits(22), 0x7f800000 | (1 + rng.getrandbits(22)),
                       rng.getrandbits(23), 0x7f7fffff, fb(rng.uniform(-3e38, 3e38)), rng.getrandbits(32)])
def rf(rng, lo=-10.0, hi=10.0): return fspecial(rng) if rng.random() < SP[0] else fb(rng.uniform(lo, hi))
def floats(rng, n, lo=-10.0, hi=10.0): return struct.pack('<%dI' % n, *[rf(rng, lo, hi) for _ in range(n)])

def make(rng):
    SP[0] = 0.4 if rng.random() < 0.2 else 0.03
    blobs = []
    rec = bytearray(rng.getrandbits(8) for _ in range(0x628))
    for k in range(6): struct.pack_into('<i', rec, 0x138 + 4 * k if k < 3 else 0x148 + 4 * (k - 3), rng.randrange(8))
    rec[0x158:0x188] = floats(rng, 12, -2, 2)
    rec[0x188:0x1c8] = floats(rng, 16, -2, 2)
    blobs.append((REC, rec))
    if rng.random() < 0.2: bx = floats(rng, 6)
    else:
        lo = [rng.uniform(-5, 5) for _ in range(3)]
        bx = struct.pack('<6f', *(lo + [x + rng.uniform(0, 4) for x in lo]))
    blobs.append((BOX, bx))
    # the body
    top = [STORE]
    def alloc(n):
        a = top[0]; top[0] += (n + 15) & ~15; return a
    store = bytearray(DSIZE - (STORE - DATA))
    def w(a, fmt, *v): struct.pack_into(fmt, store, a - STORE, *v)
    def poly(cap, verts):
        p = alloc(0x18); vs = alloc(12 * max(cap, 1))
        w(p, '<IIQiI', cap, 0, vs, len(verts), 0)
        for i, v in enumerate(verts[:cap]): w(vs + 12 * i, '<3f', *v)
        return p
    def plist(cap, n, polys):
        items = alloc(8 * max(cap, 1))
        for i, p in enumerate(polys): w(items + 8 * i, '<Q', p)
        return struct.pack('<IIQiI', cap, 0, items, n, 0)
    lo = [rng.uniform(-3, 0) for _ in range(3)]; hi = [rng.uniform(0.1, 3) for _ in range(3)]
    c = [(lo[0] if i in (0, 3, 4, 7) else hi[0], lo[1] if i < 4 else hi[1], lo[2] if i in (0, 1, 4, 5) else hi[2]) for i in range(8)]
    faces = [(0, 1, 2, 3), (4, 7, 6, 5), (0, 4, 5, 1), (1, 5, 6, 2), (2, 6, 7, 3), (3, 7, 4, 0)]
    current = rng.choice([0, 1, 0, 1, 2, 3])
    vcap = rng.choice([12, 12, 8, 4, 3])
    pcap = rng.choice([18, 18, 16, 8, 6])
    many = rng.random() < 0.08    # (more than 16 faces cut: the segments' limit)
    if many: pcap = 18
    lists = []
    for l in range(2):
        cur = (current if current < 2 else 0) == l
        polys = []
        for i in range(pcap):
            if cur and many:
                verts = [c[k] for k in faces[i % 6]]
            elif cur and i < 6:
                if rng.random() < 0.1: verts = [tuple(rng.uniform(-3, 3) for _ in range(3)) for _ in range(rng.randrange(0, 6))]
                else:
                    verts = [c[k] for k in faces[i]]
                    if rng.random() < 0.1: verts = [tuple(x + rng.uniform(-1e-3, 1e-3) for x in v) for v in verts]
            else: verts = [tuple(rng.uniform(-3, 3) for _ in range(3)) for _ in range(rng.randrange(0, 3))]
            polys.append(poly(vcap, verts))
        n = (18 if many else 6 if rng.random() < 0.9 else rng.randrange(0, 8)) if cur else rng.choice([0, 0, rng.randrange(0, 20)])
        lists.append(plist(pcap, n, polys))
    scap = rng.choice([16, 16, 16, 8, 2])
    segs = plist(scap, rng.randrange(0, 4), [poly(rng.choice([2, 2, 2, 1, 3]), []) for _ in range(scap)])
    body = bytearray(0xb4)
    body[0:0x18] = segs
    body[0x18:0x30] = lists[0]; body[0x30:0x48] = lists[1]
    struct.pack_into('<I', body, 0x48, current)
    struct.pack_into('<I', body, 0xb0, rng.choice([fb(1e-4), fb(1e-3), fb(1e-6), fb(0.0), fb(0.5), rf(rng, 0, 1e-2)]))
    blobs.append((BODY, body))
    blobs.append((STORE, store[:top[0] - STORE]))
    k = rng.random()
    if k < 0.15: pl = floats(rng, 4)
    else:
        n_ = [rng.uniform(-1, 1) for _ in range(3)]
        s = sum(x * x for x in n_) ** 0.5 or 1
        n_ = [x / s for x in n_]
        if k < 0.25: n_ = [1.0, 0.0, 0.0]
        p = [rng.uniform(lo[i], hi[i]) for i in range(3)]
        d = sum(n_[i] * p[i] for i in range(3)) if k < 0.85 else rng.uniform(-6, 6)
        if k > 0.95: d = n_[0] * lo[0] + n_[1] * lo[1] + n_[2] * lo[2]
        pl = struct.pack('<4f', *(n_ + [d]))
    blobs.append((PLANE, pl))
    return blobs

def call(fn, x0, x1, x2, limit=2000000):
    uc.mem_write(STK, bytes(0x10000))
    for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, 0)
    for i in range(32): uc.reg_write(UC_ARM64_REG_Q0 + i, 0)
    uc.reg_write(UC_ARM64_REG_NZCV, 0)
    for r_, v in ((UC_ARM64_REG_X0, x0), (UC_ARM64_REG_X1, x1), (UC_ARM64_REG_X2, x2), (UC_ARM64_REG_SP, STK + 0x8000),
                  (UC_ARM64_REG_X29, 0), (UC_ARM64_REG_X30, END)):
        uc.reg_write(r_, v)
    uc.ctl_flush_tb()
    uc.emu_start(fn, END, count=limit)
    assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))

def run(blobs):
    uc.mem_write(DATA, bytes(DSIZE))
    for addr, b in blobs: uc.mem_write(addr, bytes(b))
    call(FIT, REC, OUT1, BOX)
    call(PLAIN, REC, OUT2, BOX)
    call(CLIP, BODY, PLANE, 0)
    out = list(struct.unpack('<12I', uc.mem_read(OUT1, 48)))
    out += list(struct.unpack('<%dI' % ((DSIZE - (BODY - DATA)) // 4), uc.mem_read(BODY, DSIZE - (BODY - DATA))))
    return out

def enc(blobs, outs):
    o = struct.pack('<I', len(blobs))
    for addr, b in blobs: o += struct.pack('<II', addr, len(b)) + bytes(b)
    o += struct.pack('<I%dI' % len(outs), len(outs), *outs)
    return o

def main():
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    with open(sys.argv[1], 'wb') as out:
        out.write(struct.pack('<I', n))
        for i in range(n):
            c = make(rng)
            out.write(enc(c, run(c)))
    miss = sorted(COV - hits)
    print('coverage: %d / %d' % (len(COV & hits), len(COV)), file=sys.stderr)
    print('unreached: ' + (' '.join('%x' % a for a in miss) or 'none'), file=sys.stderr)

main()
