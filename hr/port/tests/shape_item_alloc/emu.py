# Runs the engine's shape item allocations under unicorn and writes the cases with the engine's results for
# host_libs.cpp: the view lists f_8051d980, the run buffer f_8051b6d0, the occlusion query's constructor 0x83607c20, init
# 0x83607ce0 (with f_83608670) and destructor 0x83607c50, the draw item count f_83628800. The allocators, the free and
# material_option_bool are stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/shape_item_alloc/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x40000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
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

SPANS = [(0x8051d980, 0x8051da74), (0x8051b6d0, 0x8051b7dc), (0x83607c20, 0x83607c4c), (0x83607c50, 0x83607cac), (0x83607ce0, 0x83607de8),
         (0x83608670, 0x836086dc), (0x83604140, 0x83604158), (0x83628800, 0x83628858)]
U, VT, IT, SHP, LODS, SUBS, QUERY, ALLOC, MEM, ISET = [OBJ + 0x1000 * i for i in (0, 1, 2, 3, 4, 5, 6, 7, 8, 12)]
st = {}
K_ALLOC, K_VIEWS, K_SHAPES = [STUB + 0x10 * i for i in range(3)]
def give(size, align):
    calls.append((1, size, align))
    p = MEM + 0x1000 * (len(calls) - 1)
    return 0 if st['null'] >> (len(calls) - 1) & 1 else p
def h_memset():
    uc.mem_write(arg(0), bytes([arg(1) & 0xff]) * arg(2)); return arg(0)
def bl_target(a):
    i = struct.unpack_from('<I', img, a - B)[0]
    o = i & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
memset = bl_target(next(a for a in range(0x8051b7b8, 0x8051b7dc, 4) if struct.unpack_from('<I', img, a - B)[0] >> 26 in (5, 0x25)))
HOOKS.update({K_ALLOC: lambda: give(arg(1), arg(2)), 0x8005ea70: lambda: give(arg(1), arg(2)), K_VIEWS: lambda: st['views'], K_SHAPES: lambda: st['shapes'],
              memset: h_memset, 0x805034e0: lambda: calls.append((2, (arg(0) - MEM) // 0x1000, 0)), 0x80512b40: lambda: (calls.append((3, 0, 0)), st['opt'])[1]})
ready(SPANS)
w(q(0x84c9dff0), 'Q', OBJ + 0x3f000)
w(ALLOC, 'Q', ALLOC + 0x100); w(ALLOC + 0x130, 'Q', K_ALLOC)
w(U, 'Q', VT); w(VT + 0x1e8, 'Q', K_SHAPES); w(VT + 0x228, 'Q', K_VIEWS); w(U + 0x100, 'Q', SHP); w(IT + 8, 'Q', U)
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
        op = rng.randrange(0, 4)
        st.update(views=rng.randrange(0, 5), shapes=rng.randrange(0, 5), null=pick([0, 0, 1, 2, 3]) if op == 2 else 0, opt=rng.getrandbits(1))
        if op == 2 and rng.random() < 0.1: st['views'] = 0xffffffff
        uc.mem_write(MEM, bytes(rng.getrandbits(8) for _ in range(0x400)) * 4 + bytes(rng.getrandbits(8) for _ in range(0x400)) * 4)
        out.write(struct.pack('<BiiB', op, struct.unpack('<i', struct.pack('<I', st['views']))[0], st['shapes'], st['null']))
        k0 = rng.randrange(0, 4)
        out.write(struct.pack('<B', k0))
        for k in range(4):
            lods, flag = rng.randrange(0 if not (op == 2 and k == k0) else 0, 5), rng.getrandbits(8)
            F = SHP + 0x800 + 0x80 * k
            w(SHP + 0x70 * k, 'Q', F); w(F + 4, 'B', flag); w(F + 0x18, 'Q', LODS + 0x200 * k); w(F + 0x5b, 'B', lods)
            out.write(struct.pack('<BB', lods, flag))
            for l in range(5):
                first, fmt, subs = rng.getrandbits(32), rng.randrange(0, 5), rng.randrange(0, 12)
                a = LODS + 0x200 * k + 0x38 * l
                w(a + 0x18, 'Q', SUBS + 0x100 * k + 8 * l); w(SUBS + 0x100 * k + 8 * l, 'I', first); w(a + 0x28, 'I', fmt); w(a + 0x34, 'H', subs)
                out.write(struct.pack('<IIH', first, fmt, subs))
        r = b''
        if op == 0:
            run(0x8051d980, IT, ALLOC); p = q(IT + 0x78)
            r = struct.pack('<B', p == MEM) + b''.join(rd(p + 0x18 * v, 0x12) for v in range(st['views']))
        elif op == 1:
            p = run(0x8051b6d0, U, ALLOC)
            r = struct.pack('<B', p == MEM) + rd(MEM, 0x200)
        elif op == 2:
            w(IT + 0x18, 'H', k0); w(IT + 0x70, 'Q', 0x1234)
            uc.mem_write(QUERY, bytes(rng.getrandbits(8) for _ in range(0x38)))
            run(0x83607c20, QUERY)
            # without memory and with LODs the engine writes through null (not taken)
            lods = rd(SHP + 0x800 + 0x80 * k0 + 0x5b, 1)[0]
            first = 1 if 0 < st['views'] < 5 else 0
            if lods and st['null'] >> first & 1: st['null'] &= ~(1 << first)
            run(0x83607ce0, QUERY, ALLOC, IT, st['views'])
            nv, pv, nl, pl = struct.unpack('<I', rd(QUERY + 8, 4))[0], q(QUERY + 0x10), struct.unpack('<I', rd(QUERY + 0x18, 4))[0], q(QUERY + 0x20)
            r = struct.pack('<BIIBB', st['null'], nv, nl, 0xff if not pv else (pv - MEM) // 0x1000, 0xff if not pl else (pl - MEM) // 0x1000) + rd(QUERY + 0x28, 12)
            r += b''.join(rd(pv + 0x20 * v, 0x1c) for v in range(nv)) + rd(pl, 8 * nl)
            run(0x83607c50, QUERY)
        else:
            base, inst, cnt = rng.getrandbits(32), rng.random() < 0.5, rng.getrandbits(16)
            h = rng.random() < 0.5
            w(U + 0x1c, 'iI', struct.unpack('<i', struct.pack('<I', base))[0], 9); w(U + 0x48, 'Q', ISET if inst else 0); w(ISET + 0x22, 'H', cnt)
            w(VT + 0x1e8, 'Q', q(0x84ca30f8) if h else K_SHAPES); w(U + 0xf4, 'H', st['shapes'])
            run(0x83628800, U)
            w(VT + 0x1e8, 'Q', K_SHAPES)
            r = struct.pack('<IBH', base, inst, cnt) + rd(U + 0x20, 4)
        out.write(r + struct.pack('<I', len(calls)) + b''.join(struct.pack('<III', a, b & 0xffffffff, c & 0xffffffff) for a, b, c in calls))
    out.close()
    coverage(SPANS)

main()
