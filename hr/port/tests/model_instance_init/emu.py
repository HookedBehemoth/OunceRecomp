# Runs the engine's instance_array_init 0x80827830 (with the block defaults f_80827cd0 / f_80827e60, ubo_object_pool_alloc
# 0x805215b0, ubo_object_set_buffer 0x80521840, the query block's f_805224d0 and model_world_matrix_set_full) and the
# model unit's view parameter notice f_80517430 under unicorn and writes the cases with the engine's results for
# host_libs.cpp. Stubs: the heaps, ubo_object_block_alloc (hands out memory of a pool), the NVN calls (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_instance_init/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x100000 - 0x0); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
STOP = STUB + 0x800
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(29)]
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
pw = lambda a, v: struct.pack_into('<Q', img, a - B, v)
arg = lambda i: uc.reg_read(X[i])
s0 = lambda: uc.reg_read(UC_ARM64_REG_S0)
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
f32 = lambda x: struct.unpack('<f', struct.pack('<f', x))[0]
bits = lambda x: struct.unpack('<I', struct.pack('<f', x))[0]
calls = []
reached = set()
HOOKS = {}
def hook(uc, a, sz, ud):
    r = HOOKS[a]()
    if r is not None: uc.reg_write(X[0], r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
def ready(spans):
    uc.mem_write(B, bytes(img)); uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
    for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
    for lo, hi in spans: uc.hook_add(UC_HOOK_CODE, lambda uc, a, sz, ud: reached.add(a), begin=lo, end=hi - 1)
def coverage(spans):
    total = [x for lo, hi in spans for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)


SPANS = [(0x80827830, 0x80827c94), (0x80827cd0, 0x80827e54), (0x80827e60, 0x8082816c), (0x805215b0, 0x805217c4), (0x80521840, 0x80521a70),
         (0x805224d0, 0x80522808), (0x80517430, 0x805174b8), (0x8353e530, 0x8353e57c)]
CTX, ALLOC, AVT, GHEAP, SCENE, SHAPE, LAYOUT, MEMB, PARAMS, POOL, HEAPPOOL, UNIT, UVT, RECS = [OBJ + 0x1000 * i for i in range(1, 15)]
INST, MEM, SMALL, DATA = OBJ + 0x10000, OBJ + 0x12000, OBJ + 0x18000, OBJ + 0x20000
DSIZE = 0x40000
K_ALLOC, K_GALLOC, K_COUNT, K_NVN = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x40
st = {}
def small(size, align):
    p = st['small']; st['small'] += (size + 0x1f) & ~0xf
    assert st['small'] <= DATA
    uc.mem_write(p, b'\xcd' * size)
    return p
def h_alloc():
    calls.append((1, arg(1), arg(2), 0))
    assert arg(0) == ALLOC
    return MEM
def h_galloc():
    calls.append((2, arg(1), arg(2), 0))
    return small(arg(1), arg(2))
def h_block():
    d = arg(1)
    desc = struct.unpack('<QQIIQQQ', rd(d, 0x30))
    name = rd(desc[5], 32).split(b'\0')[0]
    calls.append((3, desc[0], desc[2] << 32 | desc[3], (arg(2) & 0xffffffff) | (0x100 if name == b'agl::UniformBlock' else 0x200 if name == b'agl::cull::OcclusionQuery' else 0)))
    assert desc[1] == GHEAP and desc[4] == 0 and desc[6] & 1 == 0
    p = st['data']; st['data'] += (desc[0] * arg(2) + 0xff) & ~0xff
    w(arg(0) + 8, 'QQ', p, POOL)
    return 1
def nvn(k):
    def f():
        if k == 0: return st['poolflags']
        if k == 1: calls.append((4, arg(1), arg(2), 0)); return 0
        if k == 2: st['range'] = (arg(2), arg(3) & 0xffffffff); return 0
        if k == 3: calls.append((5, st['range'][0], st['range'][1], 0)); return 0
        if k == 4: return 0x123400
        return 0
    return f
NVN = [STUB + 0x100 + 0x10 * i for i in range(6)]
for i, a in enumerate(NVN): HOOKS[a] = nvn(i)
HOOKS.update({K_ALLOC: h_alloc, K_GALLOC: h_galloc, 0x80522050: h_block, K_COUNT: lambda: st['shapes'],
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1],
              0x83c62360: lambda: (uc.mem_write(arg(0), bytes([arg(1) & 255]) * arg(2)), arg(0))[1] if arg(2) else arg(0)})
ready(SPANS)
def slot(g, v): w(q(g), 'Q', v)
w(q(0x84c9dff0), 'Q', OBJ + 0xf000); slot(0x84ca9cc0, SCENE); slot(0x84cb5a08, SHAPE)
w(0x84e9f498, 'Q', OBJ + 0xf000)
for a in (0x84d673b8,): w(a, 'Q', NVN[0])
w(0x84d67390, 'Q', NVN[1])
for a, k in ((0x84d67450, 5), (0x84d67458, 5), (0x84d67460, 2), (0x84d67488, 3), (0x84d67498, 5), (0x84d674a8, 4)): w(a, 'Q', NVN[k])
slot(0x84cacc98, OBJ + 0xf400); slot(0x84ca2d60, OBJ + 0xe000)
w(ALLOC, 'Q', AVT); w(AVT + 0x30, 'Q', K_ALLOC); w(GHEAP, 'Q', AVT + 0x100); w(AVT + 0x130, 'Q', K_GALLOC)
w(CTX + 8, 'QQ', ALLOC, GHEAP); w(UNIT, 'Q', UVT); w(UVT + 0x1e8, 'Q', K_COUNT)
w(HEAPPOOL + 0x18, 'Q', DATA); w(POOL + 0x100, 'Q', DATA); w(POOL + 0x10c, 'I', 77); w(POOL + 0x110, 'Q', HEAPPOOL)
w(SHAPE + 0xa0, 'Q', LAYOUT); w(LAYOUT, 'Q', MEMB)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])




def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 10000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        if rng.random() < 0.15:
            ring, shapes, view = rng.getrandbits(16), rng.randrange(0, 5), pick([0, 0, 1, 0xffffffff])
            st['shapes'] = shapes
            recs = bytes(rng.getrandbits(8) for _ in range(0x40))
            w(UNIT + 0x14, 'H', ring); w(UNIT + 0x160, 'Q', RECS); uc.mem_write(RECS, recs)
            run(0x80517430, UNIT, 3, 5, view)
            out.write(struct.pack('<BHBI', 1, ring, shapes, view) + bytes(recs[16 * k + 8] for k in range(4)))
            out.write(rd(UNIT + 0x14, 2) + bytes(rd(RECS + 16 * k + 8, 1)[0] for k in range(4)))
            continue
        count, views, copies, own = pick([0, 1, 1, 2, 3, 4]), rng.randrange(0, 4), rng.randrange(1, 4), pick([0, 0, 1, 1, 2])
        std430, cached, serial = rng.getrandbits(1), pick([0, 2, 4, 6]), rng.getrandbits(32)
        st.update(small=SMALL, data=DATA, poolflags=cached)
        # the members in random order, apart
        types = [rng.randrange(0, 20) for _ in range(15)]
        order, offs, at = list(range(15)), [0] * 15, 0
        rng.shuffle(order)
        for m in order: offs[m] = at; at += 0x80 if m == 14 else 0x30
        # (the strides up to 16 words would overlap: a row stride of 4 words is the largest taken)
        size = at + rng.randrange(0, 8) * 16
        for m in range(15): w(MEMB + 12 * m, 'IIHBB', 1, offs[m], 4, types[m], 0)
        w(SHAPE + 0xd0, 'I', size); w(SHAPE + 0xdb, 'B', rng.getrandbits(8) & ~8 | std430 << 3)
        w(PARAMS, 'iIBBB', views, copies, rng.getrandbits(8), own, rng.getrandbits(8)); w(SCENE + 0x9c, 'I', serial)
        uc.mem_write(DATA, b'\xee' * DSIZE); uc.mem_write(MEM, b'\xcd' * 0x6000)
        fl, rings = [], []
        for i in range(4):
            a = INST + 0x98 * i
            uc.mem_write(a, b'\0' * 0x98)
            m = [f32(rng.uniform(-50, 50)) for _ in range(12)]; s = [f32(rng.uniform(0.1, 4)) for _ in range(3)]
            fl.append(m + s); rings.append((rng.getrandbits(16) & 0xfffc, (rng.getrandbits(16) & ~0x200 & ~0x400 & ~0x80) | pick([0, 0, 0x80])))
            w(a + 0x30, '12f', *m); w(a + 0x60, '3f', *s); w(a + 0x86, 'HH', rings[i][1], rings[i][0])
        # (the copy a ring state names is below the copy count)
        out.write(struct.pack('<BBBBBBBII', 0, count, views, copies, own, std430, cached, serial, size))
        out.write(bytes(types) + struct.pack('<15I', *offs))
        for i in range(4): out.write(struct.pack('<15fHH', *fl[i], *rings[i]))
        uc.reg_write(UC_ARM64_REG_S0, 0)
        run(0x80827830, INST, count, PARAMS, CTX)
        out.write(struct.pack('<I', len(calls)))
        for c in calls: out.write(struct.pack('<IQQI', *c))
        out.write(rd(SCENE + 0x9c, 4))
        # the uniform block
        out.write(rd(MEM + 8, 6) + rd(MEM + 0x18, 8) + rd(MEM + 0x20, 12) + rd(MEM + 0x40, 12) + rd(MEM + 0x80, 8))
        for i in range(count):
            a = INST + 0x98 * i
            out.write(rd(a + 0x30, 0x3c) + rd(a + 0x78, 8) + rd(a + 0x84, 6))
            out.write(struct.pack('<iii', *[(q(a + o) - MEM) if q(a + o) else -1 for o in (8, 0x28, 0x90)]))
            p = q(a + 8)
            for v in range(views):
                out.write(struct.pack('<i', q(p + 0x40 * v) - MEM) + rd(p + 0x40 * v + 8, 0xf) + rd(p + 0x40 * v + 0x18, 0x28))
            o = q(a + 0x90)
            if own == 1:
                flags = q(o + 0x20)
                out.write(rd(o + 8, 7) + rd(o + 0x10, 4) + rd(o + 0x18, 4) + rd(flags, 3) + rd(o + 0x30, 12) + rd(o + 0x80, 16))
            else: out.write(rd(o, 16))
        out.write(struct.pack('<I', st['data'] - DATA) + rd(DATA, st['data'] - DATA))
    coverage(SPANS)

main()
