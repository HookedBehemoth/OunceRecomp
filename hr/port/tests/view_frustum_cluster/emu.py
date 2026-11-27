# Runs view_frustum_cluster_dispatch 0x80295f30 under unicorn on random / edge inputs and writes the cases with the
# engine's call log for host.cpp. The function's callees run as the image's code (ubo_object_bind 0x80296c30,
# ubo_object_bind_uniform 0x8029f590, uniform_block_bind 0x8353e5d0, the storage bind f_834bc160, the alignment getters
# 0x8002a580 / 0x80365940), with pacibsp / retab / autibsp patched to nop / ret / nop. Logging stubs: the NVN procs
# BindUniformBuffer, BindStorageBuffer, DispatchCompute, Barrier (through their proc slots), shader_program_bind
# 0x802a1760, the bounding object's vfunc +0x58 and a virtual bind (+0x50) of a third object class. [[g_84ca2dd8]] is 0
# (the binds' inline command-word path, which the port leaves to its hook, is not taken).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/view_frustum_cluster/emu.py <cases.bin> [n] [seed]
# File: u32 n, then per case: u32 chunk count, chunks (u64 address, u32 length, bytes) of the data region DATA (zero
# elsewhere), u64 params[4] (a0, ctx, P0, the occlusion holder or 0), u32 log length, log. Log entry: u32 id, u32 value
# count, u64 values.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80295f30, 0x80297a60), (0x8029f590, 0x8029ff00), (0x8353e5d0, 0x8353e6d0), (0x834bc160, 0x834bc1a0),
               (0x8002a580, 0x8002a590), (0x80365940, 0x80365950)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
DATA, DSIZE = 0x10000000, 0x80000           # host.cpp reads the same addresses
STUBS = 0x30000000
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x10000)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SP = STK + 0x80000
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
def stub(k): return STUBS + 16 * k

# log ids (host.cpp's): 1 BindUniformBuffer (cmd, stage, slot, address, size), 2 BindStorageBuffer (the same),
# 3 DispatchCompute (cmd, x, y, z), 4 Barrier (cmd, bits), 5 shader_program_bind (program), 6 vfunc +0x58 (object,
# ctx, the u64 at x2), 7 the virtual bind (object, cmd, stage, slot, address, size)
FORMS = {1: 'xwwxx', 2: 'xwwxx', 3: 'xwww', 4: 'xw', 5: 'x', 7: 'xxwwxx'}
for k, slot in ((1, 0x84cadb38), (2, 0x84cadb40), (3, 0x84cad910), (4, 0x84cadaa8)):
    uc.mem_write(img64(slot), struct.pack('<Q', stub(k)))
uc.mem_write(0x84d67c78, struct.pack('<Q', stub(1)))   # the adrp + add proc words ubo_object_bind compares against
uc.mem_write(0x84d67ca0, struct.pack('<Q', stub(2)))
G_INLINE = img64(0x84ca2dd8)                            # [g_84ca2dd8]: the inline-commands flag word
G_SYS = img64(0x84caa4a8)                               # [g_84caa4a8]: holds the graphics system object
SPB = 0x802a1760                                        # shader_program_bind
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(8)]

class Case:
    log = []

def on_code(uc, a, sz, ud):
    if a == SPB: k = 5
    else: k = (a - STUBS) // 16
    if k == 6:
        x2 = uc.reg_read(XR[2])
        vals = [uc.reg_read(XR[0]), uc.reg_read(XR[1]), struct.unpack('<Q', uc.mem_read(x2, 8))[0]]
    else:
        vals = [uc.reg_read(XR[i]) & (0xffffffff if f == 'w' else (1 << 64) - 1) for i, f in enumerate(FORMS[k])]
    Case.log.append((k, vals))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, on_code, begin=STUBS, end=STUBS + 0xffff)
uc.hook_add(UC_HOOK_CODE, on_code, begin=SPB, end=SPB)

class Mem:
    def __init__(self): self.chunks, self.top = [], DATA
    def alloc(self, n, align=16):
        self.top = (self.top + align - 1) & ~(align - 1)
        a = self.top
        self.top += n
        assert self.top <= DATA + DSIZE
        return a
    def put(self, a, b):
        b = bytes(b)
        uc.mem_write(a, b)
        self.chunks.append((a, b))
    def new(self, b, align=16):
        a = self.alloc(len(b), align)
        self.put(a, b)
        return a

def rbytes(rng, n): return bytearray(rng.getrandbits(8) for _ in range(n))

def location(rng):
    r = rng.random()
    if r < 0.1: return 0xffffffff
    mode = rng.choice([0xff, 0xfe, 0xfb, 0xfd, 0xfc, 0xff, 0xfe, rng.getrandbits(8)])
    def sl(): return rng.choice([0xff, rng.randint(0, 15), rng.randint(0, 15), rng.getrandbits(8)])
    return sl() | sl() << 8 | sl() << 16 | mode << 24

def vtables(m, rng):
    """The object classes: agl::UniformBlock's slots, ShaderStorageBlock's, and one with a virtual bind (+0x50 a stub)"""
    out = []
    for align, bind in ((0x8002a580, 0x8353e5d0), (0x80365940, 0x834bc160), (0x8002a580, stub(7))):
        v = bytearray(0x60)
        struct.pack_into('<QQQ', v, 0x28, align, 0, 0)
        struct.pack_into('<Q', v, 0x50, bind)
        struct.pack_into('<Q', v, 0x58, stub(6))
        out.append(m.new(v))
    return out

def uobj(rng, vt, a=None, m=None):
    o = rbytes(rng, 0x90)
    struct.pack_into('<Q', o, 0, rng.choice(vt))
    struct.pack_into('<I', o, 0x40, rng.choice([0x40, 0x100, 0x980000, 0x14000, 0x1000, rng.getrandbits(32), rng.getrandbits(12)]))
    struct.pack_into('<H', o, 0x48, rng.choice([1, 1, 2, rng.getrandbits(16)]))
    o[0x4a] = rng.choice([0x12, 0x02, 0x23, rng.getrandbits(8)])
    struct.pack_into('<Q', o, 0x80, rng.choice([rng.getrandbits(40), rng.getrandbits(64)]))
    struct.pack_into('<I', o, 0x88, rng.choice([0x100, 0x40, 0x10, rng.getrandbits(8) + 1]))
    return o

def program(m, rng, a=None):
    """An agl program object's fields the function reads (0x170 bytes): +8 the set, +0x14 the lock word 0, +0x50 the
    uniform location word's address, +0x58 the location count, +0x60 the words (16 bytes apart)"""
    p = rbytes(rng, 0x170)
    struct.pack_into('<I', p, 0x14, 0)
    n = rng.choice([0, 1, 2, 3, 4, 5, 6, rng.randint(0, 8), 0xffffffff])
    words = bytearray()
    for i in range(8): words += struct.pack('<IIII', location(rng), *[rng.getrandbits(32) for _ in range(3)])
    struct.pack_into('<Q', p, 0x50, m.new(struct.pack('<I', location(rng))))
    struct.pack_into('<I', p, 0x58, n)
    struct.pack_into('<Q', p, 0x60, m.new(words))
    return p

def make(rng, m):
    vt = vtables(m, rng)
    # the cluster program set: count, then the programs
    count = rng.choice([0, 1, 2, 2, 3, 3, rng.getrandbits(32)])
    arr = m.alloc(0x170 * 2)
    for i in range(2): m.put(arr + 0x170 * i, program(m, rng))
    s = rbytes(rng, 0x28)
    struct.pack_into('<I', s, 0x18, count)
    struct.pack_into('<Q', s, 0x20, arr)
    sa = m.new(s)
    p0 = program(m, rng)
    struct.pack_into('<Q', p0, 8, sa)
    p0a = m.new(p0)
    y = bytearray(0x18); struct.pack_into('<Q', y, 0x10, p0a); ya = m.new(y)
    x = bytearray(0x10); struct.pack_into('<Q', x, 8, ya); xa = m.new(x)
    t = bytearray(0x7d0); struct.pack_into('<Q', t, 0x7c8, xa); ta = m.new(t)
    g = bytearray(0x18); struct.pack_into('<Q', g, 0x10, ta); ga = m.new(g)
    uc.mem_write(G_SYS, struct.pack('<Q', ga))
    # the occlusion holder
    occ = 0
    if rng.random() < 0.6:
        cur = rng.choice([0, 1, 2, rng.getrandbits(8)])
        occ = m.alloc(0x2bb0 + 0x90 * (cur + 1))
        h = rbytes(rng, 0x20); h[0x13] = cur
        m.put(occ, h)
        m.put(occ + 0x2bb0 + 0x90 * cur, uobj(rng, vt))
    # the cluster object
    a = rbytes(rng, 0x600)
    flags = rng.getrandbits(32)
    if rng.random() < 0.85: flags = (flags & ~9) | 1
    if rng.random() < 0.5: flags &= ~0x800000
    struct.pack_into('<I', a, 0, flags)
    for off in (0x10, 0x14, 0x18):
        struct.pack_into('<I', a, off, rng.choice([32, 18, 84, 1, 0, rng.getrandbits(8), rng.getrandbits(32)]))
    bnd = m.new(uobj(rng, vt)) if rng.random() < 0.95 else 0
    idx = m.new(uobj(rng, vt)) if rng.random() < 0.95 else 0
    struct.pack_into('<QQ', a, 0x420, bnd, idx)
    for off in (0x430, 0x4b8, 0x548): a[off:off + 0x90] = uobj(rng, vt)
    struct.pack_into('<Q', a, 0x578, rng.choice([0, 0, 1, rng.getrandbits(64)]))
    struct.pack_into('<Q', a, 0x5e8, occ)
    aa = m.new(a)
    cmd = m.new(rbytes(rng, 0x20))
    ctx = bytearray(rng.getrandbits(8) for _ in range(0xe0)); struct.pack_into('<Q', ctx, 0xd8, cmd)
    return aa, m.new(ctx), p0a, occ

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    uc.mem_write(G_INLINE, bytes(4))
    zero = bytes(DSIZE)
    out.write(struct.pack('<I', n))
    for i in range(n):
        uc.mem_write(DATA, zero)
        m = Mem()
        Case.log = []
        aa, ctx, p0a, occ = make(rng, m)
        for r in range(8): uc.reg_write(XR[r], rng.getrandbits(64))
        uc.reg_write(XR[0], aa); uc.reg_write(XR[1], ctx)
        uc.reg_write(UC_ARM64_REG_SP, SP)
        uc.reg_write(UC_ARM64_REG_X30, STOP)
        uc.emu_start(0x80295f30, STOP, count=200000)
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<I', len(m.chunks)))
        for a, b in m.chunks: out.write(struct.pack('<QI', a, len(b))); out.write(b)
        out.write(struct.pack('<4Q', aa, ctx, p0a, occ))
        lg = b''
        for k, vals in Case.log: lg += struct.pack('<II', k, len(vals)) + b''.join(struct.pack('<Q', v) for v in vals)
        out.write(struct.pack('<I', len(lg)) + lg)
    out.close()

main()
