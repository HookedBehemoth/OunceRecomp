# Runs the engine's light time table step f_8050ed00 (op 0), the environment block's reset test f_80ba7590 with f_80ba76a0
# (op 1), the probe point's scene test inside model_probe_point_update (op 2, 0x8050e114..0x8050e124 with its block) and
# water_volume_register_model 0x808a5120 (op 3) under unicorn. Stubs: the casts, the mutexes, the item's reset and
# parameters (logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_component_calls/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x8050ed00, 0x8050ee60), (0x80ba7590, 0x80ba7664), (0x80ba76a0, 0x80ba7730), (0x808a5120, 0x808a5260), (0x8050e790, 0x8050e7c8)]
COMP, LIST, ENTP, UNITS, PAR, NODES, VT, VOLS, ACTOR, RES, ITEM, FREE = [OBJ + 0x1000 * i for i in range(1, 13)]
G = OBJ + 0x20000
K_CAST, K_RESET = STUB, STUB + 0x10
st = {}
def h_lock(k): return lambda: calls.append(k)
HOOKS.update({K_CAST: lambda: arg(0) if st['cast'] else 0, K_RESET: lambda: (calls.append(3), None)[1], 0x808a53e0: h_lock(4)})
def bl(a):
    i = struct.unpack_from('<I', img, a - B)[0]; o = i & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
bls = [(a, bl(a)) for a in range(0x808a5120, 0x808a5260, 4) if struct.unpack_from('<I', img, a - B)[0] >> 26 == 0x25]
lock, unlock = bl(0x808a5160 - 4) if False else bls[0][1], bls[-1][1]
for a, t in bls:
    if t == bls[0][1]: HOOKS[t] = h_lock(1)
    elif t != 0x808a53e0: HOOKS[t] = h_lock(2)
ready(SPANS)
w(q(0x84ca6278), 'B', 1)
w(VT, 'Q', K_CAST); w(VT + 0x100 + 0x10, 'Q', K_RESET)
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
        out.write(bytes([op]))
        if op == 0:
            ratio, f120, f128, key, h, cnt = pick([0.0, 1.0, 0.5]), rng.getrandbits(32), rng.getrandbits(32), rng.getrandbits(1), rng.getrandbits(32), rng.randrange(0, 4)
            w(COMP + 0xa0, 'f', ratio); w(COMP + 0x120, 'I', f120); w(COMP + 0x128, 'I', f128)
            w(G, 'QQQ', COMP, G + 0x40, G + 0x48); w(G + 0x40, 'B', key); w(G + 0x48, 'I', h)
            w(LIST + 0x20, 'i', cnt); w(LIST + 0x28, 'Q', ENTP)
            infos, nn = [pick([0, 8, 1 << 14, 1 << 15, 1 << 17, 1 << 18, rng.getrandbits(32)]) for _ in range(3)], [rng.randrange(0, 4) for _ in range(3)]
            for i in range(3):
                E, U = ENTP + 0x100 + 0x100 * i, UNITS + 0x400 * i
                w(ENTP + 8 * i, 'Q', E); w(E, 'Q', U); w(U + 0x78, 'Q', U + 0x200); w(U + 0x218, 'Q', U + 0x300); w(U + 0x388, 'I', infos[i])
                off = pick([0x10, 0x20, 0x40]); w(E + 0x34, 'i', off)
                prev = E + 0x20
                for j in range(nn[i]):
                    N = NODES + 0x400 * i + 0x100 * j
                    w(prev + 8, 'Q', N + off); w(N + 0xb8, 'I', 7); prev = N + off
                w(prev + 8, 'Q', E + 0x20)
            out.write(struct.pack('<fIIBIB', ratio, f120, f128, key, h, cnt) + struct.pack('<3I3B', *infos, *nn))
            run(0x8050ed00, G, LIST)
            out.write(rd(COMP + 0xa0, 4) + rd(COMP + 0x120, 4) + rd(COMP + 0x128, 4))
            for i in range(3):
                for j in range(nn[i]): out.write(rd(NODES + 0x400 * i + 0x100 * j + 0xb8, 4))
        elif op == 1:
            st['cast'] = rng.random() < 0.9
            link = pick([0, 1, 2, 3, 4, 4, 4, 4])
            w(G + 0x20, 'Q', G + 0x100); w(G + 0x250, 'Q', NODES)
            out.write(bytes([st['cast'], link]))
            for i in range(3):
                N = NODES + 0x200 * i
                v = [rng.getrandbits(8) for _ in range(4)]
                for a, x in zip((0x8c, 0x8d, 0x95, 0x96), v): w(N + a, 'B', x)
                w(N, 'Q', VT)
                w(N + 0x10, 'Q', 0 if link == 0 or i == 2 else 1); w(N + 0x18, 'Q', 0 if link == 1 else N + 0x100); w(N + 0x20, 'I', 3)
                w(N + 0x100, 'QII', 0 if link == 3 else NODES + 0x200 * min(i + 1, 2), 0, 4 if link == 2 else 3)
                out.write(bytes(v))
            out.write(bytes([run(0x80ba7590, G) & 0xff]))
        elif op == 2:
            has, cnt, cur, null, val = rng.random() < 0.9, rng.randrange(-1, 4), pick([0, 1, 2, 3, 0xffffffff]), rng.random() < 0.2, pick([0, 1, 1, 2])
            w(G + 0xeb8, 'Q', G + 0x2000 if has else 0); w(G + 0xeb0, 'i', cnt); w(G + 0xf18, 'I', cur)
            for i in range(4): w(G + 0x2000 + 8 * i, 'Q', 0 if null else G + 0x3000)
            w(G + 0x3254, 'I', val)
            out.write(struct.pack('<BiIBi', has, cnt, cur, null, val))
            uc.reg_write(X[9], G); uc.reg_write(UC_ARM64_REG_SP, SP)
            end = set()
            # ends at its jumps: 0x8050ecd0 is false, 0x8050e124 has w9
            uc.emu_start(0x8050e790, 0x8050e124, count=12) if False else None
            pc = 0x8050e790
            for _s in range(16):
                uc.emu_start(pc, 0, count=1); pc = uc.reg_read(UC_ARM64_REG_PC)
                if pc in (0x8050ecd0, 0x8050e124): break
            out.write(bytes([uc.reg_read(X[9]) & 1 if pc == 0x8050e124 else 0]))
        else:
            resource, row = rng.random() < 0.9, rng.random() < 0.9
            mode = rng.randrange(0, 4)
            free, act, cap, null = rng.randrange(0, 3), rng.randrange(0, 3), rng.randrange(0, 4), rng.random() < 0.15
            if not resource: free = 0   # (the resource is read unchecked once there is an item)
            b6f, b79 = pick([0, 1, 1, 2]), pick([0, 0, 2, 1])
            unk88 = rng.getrandbits(64)
            w(ACTOR + 0x3d8, 'Q', RES if resource else 0); w(RES + 0x58, 'Q', RES + 0x200); w(RES + 0x200, 'Q', RES + 0x300 if row else 0); w(RES + 0x88, 'Q', unk88)
            w(RES + 0x36f, 'B', b6f); w(RES + 0x379, 'B', b79)
            uc.mem_write(ITEM, b'\xcd' * 0xe0); w(ITEM, 'Q', VT + 0x100)
            uc.mem_write(FREE, bytes(0x80))
            w(VOLS + 0x48, 'i', free); w(VOLS + 0x50, 'Q', FREE)
            for i in range(3): w(FREE + 8 * i, 'Q', 0 if null else ITEM)
            w(VOLS + 0x58, 'ii', act, cap); w(VOLS + 0x60, 'Q', FREE + 0x40)
            out.write(struct.pack('<BBBiiiBBBQ', resource, row, mode, free, act, cap, null, b6f, b79, unk88))
            run(0x808a5120, VOLS, ACTOR, mode)
            out.write(rd(VOLS + 0x48, 4) + rd(VOLS + 0x58, 4) + bytes(1 if q(FREE + 0x40 + 8 * i) else 0 for i in range(4)))
            out.write(bytes([len(calls)]) + bytes(calls))
            out.write(bytes([q(ITEM + 0x18) == ACTOR, q(ITEM + 0xb8) == 0]) + rd(ITEM + 0x68, 8) + rd(ITEM + 0x80, 4) + rd(ITEM + 0xd8, 2))
    coverage(SPANS)

main()
