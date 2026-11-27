# Runs the engine's primitive shape builders under unicorn from the image and writes what they produce for host.cpp:
# the PrimitiveShape object's constructor f_80c4b4f0, the box builder f_8090df00 (vertex buffer PS+0x638, index meshes
# PS+0x760 / PS+0x7c8), the unit shapes f_8090bd80 (vertex buffer PS+0x2298 by f_809105a0, index meshes PS+0x23c0 +
# 0x68 k by f_8090cbd0), f_8090cbd0 again for levels 3..5 both modes, the vertex arrays VA+8 and VA+0x5a8 as
# agl_primitive_shapes_init 0x80905430 builds them (f_80905310 / f_80905a80 / f_80905cc0, 0x80905458..0x80905484 and
# 0x80905510..0x8090554c), agl_vertex_pack 0x8090ea70 on random / edge floats, and math_cosf / math_sinf on the 32
# angles f_809105a0 uses. All the image's code (pacibsp / retab / autibsp patched to nop / ret / nop); stubs:
# ubo_object_block_alloc_b 0x80522910 (a block of desc.count * x2 bytes, garbage-filled, its address at [[obj+0x10]+0x100]),
# ubo_block_span 0x8090ba80 ({0, size, 0, obj}), heap_aligned_alloc 0x8005eca0, every NVN proc of the table
# 0x84d67000..0x84d68000 (returns 0; the vertex attribute / stream state calls logged).
# Then random vertex arrays: f_80905310 (count 1..4), 1..10 f_80905a80 calls (slots 0..15 or -1, three vertex buffers
# with random elements / strides or none, element bytes 0..255), f_80905cc0.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/primitive_shapes/emu.py <cases.bin> [n_pack] [n_va] [seed]
# File (little endian): "PSH1"; the box vertex buffer, box meshes x2, the unit vertex buffer, unit meshes 12 (triangles
# levels 0..5, lines 0..5), each as below; vertex arrays x2; the box's 24 agl_vertex_pack arguments (8 floats each);
# 32 x (angle, cos, sin) words; u32 n then n x (8 float words, 16 output bytes); u32 n then n random vertex arrays:
#   u32 buffer count, 3 x (u32 stride, 16 x u32 format, offset, b8, b9), u32 bindings, per binding i32 slot, u32
#   buffer (0 none, 1..3), u32 element, then the vertex array as above (buffer ids 0 none, 1..3).
#   vertex buffer: u32 stride (+0x118), count (+0x11c), size (+0x120), the 16 elements' raw 12 bytes (+0x38), u32
#     length, the buffer's bytes
#   mesh: u32 index type (+8), primitive (+0xc), count (+0x30), index size (+0x34), u32 length, count * size bytes
#   vertex array: u32 buffer count, per buffer u32 (0 none, 1 PS+0x638, 2 PS+0x2298), u32 calls, per call u32 id
#     (1 attrib SetDefaults, 2 SetFormat, 3 SetStreamIndex, 4 stream SetDefaults, 5 SetStride, 6 SetDivisor), u32
#     index (the state's slot), u32 a, u32 b
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80905300, 0x80906000), (0x80906bd0, 0x80906dd0), (0x8090bd80, 0x8090c070), (0x8090ca10, 0x8090cde0),
               (0x8090df00, 0x8090ee20), (0x809105a0, 0x80910e90), (0x80c4b4f0, 0x80c4be70)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
LOW = 0                        # [[g_84cacc98]+0x170] and the like read through null pointers of the NVN path
DATA, DSIZE = 0x10000000, 0x100000
STUBS = 0x30000000
STK, STOP = 0x20000000, 0x20100000
uc.mem_map(LOW, 0x10000)
uc.mem_map(DATA, DSIZE)
uc.mem_map(STUBS, 0x10000)
uc.mem_write(STUBS, struct.pack('<II', 0xaa1f03e0, 0xd65f03c0) * 0x2000)   # mov x0, xzr; ret
uc.mem_map(STK, 0x100000)
uc.mem_map(STOP, 0x1000)
SPT = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(8)]
PFN = 0x84d67000
for k in range(0x200): uc.mem_write(PFN + 8 * k, struct.pack('<Q', STUBS + 8 * k))
LOGGED = {0x84d67b30: 1, 0x84d67b38: 2, 0x84d67b40: 3, 0x84d67b58: 4, 0x84d67b60: 5, 0x84d67b68: 6}
ALLOC_B, SPAN, ALIGNED_ALLOC = 0x80522910, 0x8090ba80, 0x8005eca0

def q(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def wd(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]

class St:
    top = DATA
    log = []
    va = 0
    rng = random.Random(1)
def alloc(n, align=0x40, fill=True):
    St.top = (St.top + align - 1) & ~(align - 1)
    a = St.top
    St.top += n
    assert St.top <= DATA + DSIZE
    if fill: uc.mem_write(a, bytes(St.rng.getrandbits(8) for _ in range(n)))
    return a

def ret(uc, v=None):
    if v is not None: uc.reg_write(XR[0], v)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def on_stub(uc, a, sz, ud):
    pfn = PFN + 8 * ((a - STUBS) // 8)
    k = LOGGED.get(pfn)
    if k:
        x0, x1, x2 = (uc.reg_read(XR[i]) for i in range(3))
        base_a, base_s = St.va + 0x11c, St.va + 0x160
        idx = (x0 - base_a) // 4 if k <= 3 else (x0 - base_s) // 8
        St.log.append((k, idx, x1 & 0xffffffff, x2 & 0xffffffff))   # idx: the state's slot (-1: below the array)
    ret(uc, 0)
uc.hook_add(UC_HOOK_CODE, on_stub, begin=STUBS, end=STUBS + 0xffff)

def on_alloc_b(uc, a, sz, ud):
    obj, desc, x2 = (uc.reg_read(XR[i]) for i in range(3))
    n = q(desc) * x2
    buf = alloc(n + 0x40)
    m = alloc(0x120, fill=False)
    uc.mem_write(m, bytes(0x120))
    uc.mem_write(m + 0x100, struct.pack('<Q', buf))
    uc.mem_write(obj + 0x8, struct.pack('<Q', 0))
    uc.mem_write(obj + 0x10, struct.pack('<Q', m))
    uc.mem_write(obj + 0x30, struct.pack('<Q', n))
    ret(uc, 1)
def on_span(uc, a, sz, ud):
    out, obj = uc.reg_read(XR[0]), uc.reg_read(XR[1])
    uc.mem_write(out, struct.pack('<QIIQQ', 0, q(obj + 0x30) & 0xffffffff, 0, 0, obj))
    ret(uc, out)
def on_aligned_alloc(uc, a, sz, ud):
    ret(uc, alloc(max(uc.reg_read(XR[1]), 8), fill=False))
uc.hook_add(UC_HOOK_CODE, on_alloc_b, begin=ALLOC_B, end=ALLOC_B)
uc.hook_add(UC_HOOK_CODE, on_span, begin=SPAN, end=SPAN)
uc.hook_add(UC_HOOK_CODE, on_aligned_alloc, begin=ALIGNED_ALLOC, end=ALIGNED_ALLOC)

# instruction coverage of the ported ranges
RANGES = [('agl_vertex_pack', 0x8090ea70, 0x8090ee18), ('f_809105a0', 0x809105a0, 0x80910e88),
          ('f_8090cbd0', 0x8090cbd0, 0x8090cde0), ('f_80905a80', 0x80905a80, 0x80905bc8),
          ('f_80905cc0', 0x80905cc0, 0x80905fbc), ('f_80905310', 0x80905310, 0x80905428),
          ('f_8090df00', 0x8090df00, 0x8090ea70)]
seen = set()
def on_block(uc, a, sz, ud):
    for i in range(0, sz, 4): seen.add(a + i)
for _, lo, hi in RANGES: uc.hook_add(UC_HOOK_BLOCK, on_block, begin=lo, end=hi - 1)

PACK_ARGS = []
def on_pack(uc, a, sz, ud):
    if St.record_pack:
        x1, x2, x3 = (uc.reg_read(XR[i]) for i in (1, 2, 3))
        PACK_ARGS.append(bytes(uc.mem_read(x1, 12)) + bytes(uc.mem_read(x2, 12)) + bytes(uc.mem_read(x3, 8)))
St.record_pack = False
uc.hook_add(UC_HOOK_CODE, on_pack, begin=0x8090ea70, end=0x8090ea70)

def call(fn, *args, s0=None):
    for i, v in enumerate(args): uc.reg_write(XR[i], v)
    if s0 is not None: uc.reg_write(UC_ARM64_REG_S0, s0)
    uc.reg_write(UC_ARM64_REG_SP, SPT)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.emu_start(fn, STOP, count=5000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

def vb_out(vb):
    o = struct.pack('<III', wd(vb + 0x118), wd(vb + 0x11c), wd(vb + 0x120)) + bytes(uc.mem_read(vb + 0x38, 0xc0))
    n = wd(vb + 0x120)
    base = q(q(q(vb + 0x110) + 0x10) + 0x100) + q(vb + 0xf8)   # the span's object -> its block
    return o + struct.pack('<I', n) + bytes(uc.mem_read(base, n))
def mesh_out(m):
    t, p, c, s = wd(m + 8), wd(m + 0xc), wd(m + 0x30), wd(m + 0x34)
    base = q(q(q(m + 0x28) + 0x10) + 0x100) + q(m + 0x10)
    n = c * s
    return struct.pack('<IIIII', t, p, c, s, n) + bytes(uc.mem_read(base, n))

def f32b(x): return struct.pack('<f', x)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    n_va = int(sys.argv[3]) if len(sys.argv) > 3 else 3000
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 1
    St.rng = rng = random.Random(seed)
    # the globals the NVN path dereferences: [g_84ca2d60] (the counter object), [g_84cacc98] (the device holder);
    # [g_84c9dff0]'s variable 0: f_80905310 takes heap_aligned_alloc
    zero = alloc(0x1000, fill=False); uc.mem_write(zero, bytes(0x1000))
    uc.mem_write(0x84e9fca8, struct.pack('<Q', zero))
    uc.mem_write(0x84e9f6c8, struct.pack('<Q', zero))
    uc.mem_write(0x84e9f498, struct.pack('<Q', 0))
    PS = alloc(0x4078)
    heap = alloc(0x100)
    call(0x80c4b4f0, PS)                 # the constructor
    St.record_pack = True
    call(0x8090df00, PS, heap)           # the box
    St.record_pack = False
    call(0x8090bd80, PS, heap)           # the unit shapes
    out.write(b'PSH1')
    out.write(vb_out(PS + 0x638))
    out.write(mesh_out(PS + 0x760))
    out.write(mesh_out(PS + 0x7c8))
    out.write(vb_out(PS + 0x2298))
    meshes = {}
    for k in range(3): meshes[(0, k)] = mesh_out(PS + 0x23c0 + 0x68 * k); meshes[(1, k)] = mesh_out(PS + 0x24f8 + 0x68 * k)
    for lines in (0, 1):                 # levels 3..5: f_8090cbd0 on a constructed mesh and a large block
        for k in (3, 4, 5):
            m = alloc(0x68)
            call(0x80c4bd90, m)
            obj = alloc(0x40)
            call(0x80c4bd70, obj)
            d = alloc(0x30, fill=False); uc.mem_write(d, struct.pack('<QQ', 0x500, heap))
            call(ALLOC_B, obj, d, 2)
            sp = alloc(0x20)
            call(SPAN, sp, obj, 0)
            call(0x8090cbd0, m, sp, lines | (rng.getrandbits(31) << 1 if rng.random() < 0.5 else 0), k)
            meshes[(lines, k)] = mesh_out(m)
    for lines in (0, 1):
        for k in range(6): out.write(meshes[(lines, k)])
    # the vertex arrays
    VA = alloc(0x2200)
    for off, vb, slots in ((8, PS + 0x638, (0,)), (0x5a8, PS + 0x2298, (0, 1))):
        a = VA + off
        St.va, St.log = a, []
        call(0x80905310, a, 1, heap)
        for s in slots: call(0x80905a80, a, s, vb, s)
        call(0x80905cc0, a)
        cnt = wd(a + 0x108)
        o = struct.pack('<I', cnt)
        for j in range(cnt):
            p = q(q(a + 0x110) + 8 * j)
            o += struct.pack('<I', {0: 0, PS + 0x638: 1, PS + 0x2298: 2}[p])
        o += struct.pack('<I', len(St.log)) + b''.join(struct.pack('<IiII', *e) for e in St.log)
        out.write(o)
    assert len(PACK_ARGS) == 24
    for b in PACK_ARGS: out.write(b)
    # the engine's cosf / sinf on f_809105a0's angles ((float)u * [0x83e600e4]) * 0.03125
    tp = struct.unpack('<f', bytes(uc.mem_read(0x83e600e4, 4)))[0]
    import numpy as np
    for u in range(32):
        ang = np.float32(np.float32(np.float32(u) * np.float32(tp)) * np.float32(0.03125))
        ab = struct.unpack('<I', ang.tobytes())[0]
        call(0x83c61d60, s0=ab); c = uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff
        call(0x83c61d50, s0=ab); s = uc.reg_read(UC_ARM64_REG_S0) & 0xffffffff
        out.write(struct.pack('<III', ab, c, s))
    # agl_vertex_pack on random / edge floats
    EDGE = [0, 0x80000000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345, 0x7fbfffff,
            0x7fffffff, 0x00000001, 0x807fffff, 0x38000000, 0x38000001, 0x37ffffff, 0x47000000, 0x47000001,
            0x477fe000, 0x477fffff, 0x47800000, 0x3f800000, 0xbf000000, 0x33800000, 0x387fc000, 0xc7000000]
    def fl():
        r = rng.random()
        if r < 0.25: return rng.choice(EDGE)
        if r < 0.5: return rng.getrandbits(32)
        e = rng.randint(0x60, 0x95)
        return rng.getrandbits(1) << 31 | e << 23 | rng.getrandbits(23)
    io, ob = alloc(0x40), alloc(0x10)
    out.write(struct.pack('<I', n))
    for i in range(n):
        v = [fl() for _ in range(8)]
        uc.mem_write(io, struct.pack('<8I', *v))
        uc.mem_write(ob, bytes(rng.getrandbits(8) for _ in range(16)))
        call(0x8090ea70, ob, io, io + 12, io + 24)
        out.write(struct.pack('<8I', *v) + bytes(uc.mem_read(ob, 16)))
    # random vertex arrays
    out.write(struct.pack('<I', n_va))
    VA2 = alloc(0x1e0)
    VBS = [alloc(0x128) for _ in range(3)]
    for i in range(n_va):
        cnt = rng.choice([1, 1, 2, 3, 4])
        o = struct.pack('<I', cnt)
        for vb in VBS:
            stride = rng.choice([0x10, 0x8, 0x20, rng.getrandbits(32)])
            uc.mem_write(vb + 0x118, struct.pack('<I', stride))
            o += struct.pack('<I', stride)
            for k in range(16):
                f, off = rng.getrandbits(32), rng.getrandbits(32)
                b8, b9 = rng.getrandbits(8), rng.choice([0, 1, 1, rng.getrandbits(8)])
                uc.mem_write(vb + 0x38 + 12 * k, struct.pack('<IIBB', f, off, b8, b9))
                o += struct.pack('<IIII', f, off, b8, b9)
        binds = []
        for _ in range(rng.randint(1, 10)):
            slot = rng.choice([-1] + [rng.randint(0, 3)] * 6 + [rng.randint(0, 15)] * 3)
            vbi = rng.choice([0, 1, 1, 2, 2, 3])
            el = rng.choice([0, 1, 2, rng.randint(0, 17), rng.getrandbits(8)])
            binds.append((slot, vbi, el))
        o += struct.pack('<I', len(binds)) + b''.join(struct.pack('<iII', *b) for b in binds)
        uc.mem_write(VA2, bytes(rng.getrandbits(8) for _ in range(0x1e0)))
        St.va, St.log = VA2, []
        call(0x80905310, VA2, cnt, heap)
        for slot, vbi, el in binds: call(0x80905a80, VA2, slot & 0xffffffff, VBS[vbi - 1] if vbi else 0, el)
        call(0x80905cc0, VA2)
        c2 = wd(VA2 + 0x108)
        o += struct.pack('<I', c2)
        ids = {0: 0, VBS[0]: 1, VBS[1]: 2, VBS[2]: 3}
        for j in range(c2): o += struct.pack('<I', ids[q(q(VA2 + 0x110) + 8 * j)])
        o += struct.pack('<I', len(St.log)) + b''.join(struct.pack('<IiII', *e) for e in St.log)
        out.write(o)
    out.close()
    total = sum((hi - lo) // 4 for _, lo, hi in RANGES)
    reached = sum(1 for _, lo, hi in RANGES for a in range(lo, hi, 4) if a in seen)
    print('coverage: %d / %d' % (reached, total), file=sys.stderr)
    un = []
    for name, lo, hi in RANGES:
        miss = [a for a in range(lo, hi, 4) if a not in seen]
        if miss: un.append('%s %d (%s..)' % (name, len(miss), ' '.join('%x' % a for a in miss[:6])))
    print('unreached: ' + '; '.join(un), file=sys.stderr)

main()
