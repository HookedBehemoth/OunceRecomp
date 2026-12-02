# Runs the engine's model_probe_point_update 0x8050d9f0 whole under unicorn (with murmur3_32) on random actors, model
# lists, children, environment blocks and controller parameters, and writes the cases with the engine's results and
# calls for host_libs.cpp. Every other callee is a stub that logs its arguments.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_component_update/emu.py <cases.bin> [n] [seed]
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

SPANS = [(0x8050d9f0, 0x8050ecf4)]
C, A, AM, MOD, CH, CHE, ENVB, NODES, RES, PAR, CFG, MGR, LISTS, HOLD, UNITS, INFOS, SLOTS, VALS, STRS, TAB, G, VTS, REC = [OBJ + 0x1000 * i for i in range(23)]
NLIST, NUNIT = 3, 2
st = {}
LIST_OF = lambda a: (a - LISTS) // 0x300
UNIT_OF = lambda a: (a - UNITS) // 0x400
log = lambda k, a=0, b=0, c=0, d=0: calls.append((k, a, b & 0xffffffff, c & 0xffffffff, d & 0xffffffff))
K_CAST, K_LIST, K_ALLOC, K_SET, K_NODE = [STUB + 0x10 * i for i in range(5)]
def light():
    present, h = rd(q(arg(0) + 8), 1)[0], struct.unpack('<I', rd(q(arg(0) + 16), 4))[0]
    log(1, LIST_OF(arg(1)), present, h if present else 0)
HOOKS.update({
    0x8050ed00: light,
    0x808a5120: lambda: log(2, arg(2)),
    0x8050fb60: lambda: log(3, UNIT_OF(arg(1)), (arg(0) - REC) // 0x10),
    0x831e6570: lambda: log(4, LIST_OF(arg(1)), (arg(0) - REC) // 0x10),
    0x80ba7590: lambda: st['reset'],
    0x80946670: lambda: log(5, (arg(0) - 0x300 - UNITS) // 0x400, arg(1), arg(2), arg(3)),
    0x831f0050: lambda: log(6, LIST_OF(arg(1)), arg(2) & 0xff),
    0x800a8ae0: lambda: log(7, UNIT_OF(arg(0)), arg(1), *struct.unpack('<II', rd(arg(2), 8))) or log(8, 0, 0, *struct.unpack('<II', rd(arg(2) + 8, 8))),
    0x835afb50: lambda: log(9, LIST_OF(arg(0))),
    0x807e5bb0: lambda: w(arg(1), '4f', *st['point']) or log(10, LIST_OF(arg(0))),
    0x80511d50: lambda: log(11, LIST_OF(arg(1)), arg(2) - arg(1)),
    0x8050ee60: lambda: log(12, LIST_OF(arg(1)), s0(), *struct.unpack('<II', rd(arg(2), 8))),
    0x800a8e20: lambda: log(13, LIST_OF(arg(1)), bits(struct.unpack('<6f', rd(arg(2), 24))[0]), bits(struct.unpack('<6f', rd(arg(2), 24))[5])),
    0x809856a0: lambda: log(14, UNIT_OF(arg(0)), s0(), q(arg(1)) if arg(1) else 0),
    0x80516d50: lambda: log(15, UNIT_OF(arg(1))),
    K_CAST: lambda: arg(0) if st['cast'][UNIT_OF(arg(0))] else 0,
    K_LIST: lambda: q(arg(0) + 0x18),
    K_ALLOC: lambda: st['slot'],
    K_SET: lambda: log(16, arg(1), *struct.unpack('<III', rd(arg(2), 12))),
    K_NODE: lambda: arg(0) if st['nodecast'] else 0})
for slot, at in ((0x84c9e740, G), (0x84ca3058, G + 0x10), (0x84ca6278, G + 0x20), (0x84c9e090, G + 0x30), (0x84caa1e8, G + 0x60),
                 (0x84ca3050, G + 0x70), (0x84ca6270, G + 0x78)): pw(slot, at)
ready(SPANS)
DEFLIST = struct.unpack_from('<Q', img, 0x84cd9d58 - B)[0]
w(G, 'Q', G + 0x100); w(G + 0x100 + 0x1e0, 'QQ', MGR, CFG); w(G + 0x10, 'B', 1); w(G + 0x20, 'B', 1); w(G + 0x60, 'Q', 0x5357); w(G + 0x30, 'Q', G + 0x800)
w(0x84eb2bf8, 'B', 1)
w(VTS, 'Q', K_CAST)
w(VTS + 0x100 + 0x10, 'QQ', K_ALLOC, K_SET); w(VTS + 0x200, 'Q', K_NODE)
w(CFG + 0xc60, 'Q', 0); w(CFG + 0xc80, 'Q', G + 0x700); w(G + 0x700, 'Q', VTS + 0x100)
KEYF = [0x41135ccd, 0x54d26c4f, 0xda0c3444, 0x61ce2a57, 0x383b8778, 0xbddffe56]
KEYB, KEYS = 0xfffb1039, 0xe345550c
NAMES = ['Default', 'a', 'Interior_LightTable', 'abcd', 'Cave01']
for i, t in enumerate(NAMES): w(STRS + 0x40 * i, '%ds' % (len(t) + 1), t.encode())

def table(rng, keys, at, extra):
    """an index: 16 slots of {key, index}"""
    cap = rng.choice([0, 1, 2, 3, 5, 8, 13, 16])
    slots = [(0, 0)] * cap
    want = [k for k in keys if rng.random() < 0.7] + [rng.getrandbits(32) | 1 for _ in range(rng.choice([0, 0, 2, 16]))]
    rng.shuffle(want)
    for k in want:
        for j in range(cap):
            i = (k % cap + j) % cap
            if slots[i][0] == 0: slots[i] = (k, rng.choice([0, 1, 2, 3, -1, 9])); break
    null = rng.random() < 0.05
    for i, (k, v) in enumerate(slots): w(SLOTS + at + 8 * i, 'Ii', k, v)
    return cap, null, slots

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        for a in (C, A, AM, MOD, CH, ENVB, NODES, RES, PAR, LISTS, UNITS, INFOS): uc.mem_write(a, bytes(0x1000))
        # the component, the actor
        has_am, has_mod, has_res, has_env, nch = rng.random() < 0.95, rng.random() < 0.9, rng.random() < 0.85, rng.random() < 0.6, pick([-1, 0, 1, 2])
        null_entries, has_list = rng.random() < 0.1, rng.random() < 0.9
        deflt = rng.random() < 0.1
        slot = pick([-1, -1, -1, 5])
        if not has_am: slot = 5   # (the point step reads the model unchecked)
        fl128, fl120 = rng.getrandbits(32), rng.getrandbits(32)
        if rng.random() < 0.5: fl128 &= ~0x1180000
        from_model, from_global = pick([0, 0, 1]), pick([0, 0, 1])
        geo = [f32(rng.uniform(-50, 50)) for _ in range(18)]
        has_point, points = rng.random() < 0.5, [f32(rng.uniform(-50, 50)) for _ in range(4)]
        st.update(reset=pick([0, 1, 2, 3]), slot=pick([0, 7, 200]), point=[f32(rng.uniform(-9, 9)) for _ in range(4)], cast=[rng.random() < 0.8 for _ in range(6)])
        w(C + 0x18, 'Q', A); w(C + 0xf0, 'i', slot); w(C + 0x120, 'I', fl120); w(C + 0x128, 'I', fl128)
        w(A + 0x270, 'Q', AM if has_am else 0); w(A + 0x31c, '12f', *geo[:12]); w(A + 0x3b8, '6f', *geo[12:])
        w(AM, 'QQ', RES if has_res else 0, MOD if has_mod else 0); w(AM + 0x1d0, 'Q', CH if nch >= 0 else 0); w(AM + 0x2d0, 'Q', ENVB if has_env else 0); w(AM + 0x3b0, 'Q', from_model)
        w(MOD, 'Q', VTS + 0x300); w(VTS + 0x300 + 0xf8, 'Q', pick([DEFLIST, K_LIST])); w(MOD + 0x18, 'Q', LISTS if has_list else 0)
        w(CH + 0x20, 'i', max(nch, 0)); w(CH + 0x28, 'Q', 0 if null_entries else CHE)
        for j in range(2): w(CHE + 0x28 * j, 'Q', LISTS + 0x300 * (1 + j))
        counts = [pick([0, 1, 2, 2]) for _ in range(NLIST)]
        unit = []
        for l in range(NLIST):
            L = LISTS + 0x300 * l
            w(L + 0x20, 'i', counts[l]); w(L + 0x28, 'Q', L + 0x100); w(L + 0x70, 'Q', L + 0x200 if has_point else 0); w(L + 0x200, '4f', *points)
            for i in range(NUNIT):
                u = l * NUNIT + i
                U = UNITS + 0x400 * u
                w(L + 0x100 + 8 * i, 'Q', HOLD + 8 * u); w(HOLD + 8 * u, 'Q', U)
                info, bit, qfl = pick([0, 1, 2, 2, 2]), rng.getrandbits(16), rng.getrandbits(32)
                w(U, 'Q', VTS); w(U + 0x38, 'Q', U + 0x300); w(U + 0x300 + 0x2a, 'H', bit)
                w(U + 0x78, 'Q', U + 0x200 if info else 0); w(U + 0x200 + 0x18, 'Q', INFOS + 0x100 * u if info == 2 else 0)
                w(INFOS + 0x100 * u + 0x88, 'I', qfl)
                unit.append((info, bit, qfl))
        # the environment block
        rec, tb, tcount, recnull = pick([-1, 0, 1, 2, 7]), pick([0, 1]), pick([1, 2, 3]), rng.random() < 0.2
        own, values = [rng.getrandbits(8) for _ in range(3)], [rng.randrange(-5, 5) for _ in range(3)]
        link, st['nodecast'] = pick([0, 1, 2, 3, 4, 4, 4, 4]), rng.random() < 0.8
        w(ENVB + 0x20, 'Q', ENVB + 0x100); w(ENVB + 0x100 + 0x150, 'Q', NODES); w(ENVB + 0x28, 'ii', rec, tb)
        for k, off in enumerate((0xba8, 0xcc0)):
            w(CFG + off, 'Q', TAB + 0x100 * k - 0xa00); w(TAB + 0x100 * k - 0xa00 + 0xa88, 'I', tcount); w(TAB + 0x100 * k - 0xa00 + 0xa90, 'Q', TAB + 0x400 + 0x200 * k)
            for i in range(3): w(TAB + 0x400 + 0x200 * k + 0x20 * i + 0x10, 'Q', 0 if recnull else REC + 0x10 * (3 * k + i))
        for i in range(3):
            N = NODES + 0x200 * i
            w(N, 'Q', VTS + 0x200); w(N + 0x78, 'i', values[i]); w(N + 0x94, 'B', own[i])
            last = i == 2
            # link: 0 no parent, 1 no link, 2 stale, 3 dead, 4 the next node
            w(N + 0x10, 'Q', 0 if link == 0 or last else 1); w(N + 0x18, 'Q', 0 if link == 1 else N + 0x100); w(N + 0x20, 'I', 3)
            w(N + 0x100, 'QII', 0 if link == 3 else NODES + 0x200 * min(i + 1, 2), 0, 4 if link == 2 else 3)
        # the controller parameters
        P = 0x84eb2260 if deflt else PAR
        uc.mem_write(P, bytes(0x220))
        w(RES + 0x10, 'Q', pick([0, 0xffffffffffffffff]) if deflt else PAR)
        fc, fn, fs = table(rng, KEYF, 0, 0)
        bc, bn, bs = table(rng, [KEYB], 0x200, 0)
        sc, sn, ss = table(rng, [KEYS], 0x400, 0)
        cnts = [pick([0, 2, 4, 4]) for _ in range(3)]
        dnull = rng.random() < 0.05
        fv = [f32(rng.uniform(-5, 5)) for _ in range(4)]; bv = [pick([0, 1, 7]) for _ in range(4)]; sv = [rng.randrange(len(NAMES)) for _ in range(4)]
        w(VALS, '4f', *fv); w(VALS + 0x100, '4B', *bv); w(VALS + 0x200, '4Q', *[STRS + 0x40 * x for x in sv])
        w(P + 0x10, 'iIQ', cnts[2], 0, 0 if dnull else VALS + 0x200); w(P + 0x60, 'QII', 0 if sn else SLOTS + 0x400, 0, sc)
        w(P + 0x120, 'iIQ', cnts[0], 0, 0 if dnull else VALS); w(P + 0x150, 'QII', 0 if fn else SLOTS, 0, fc)
        w(P + 0x198, 'iIQ', cnts[1], 0, 0 if dnull else VALS + 0x100); w(P + 0x1c8, 'QII', 0 if bn else SLOTS + 0x200, 0, bc)
        # the global: X = [[g_84c9e090]+0x68]
        gx = pick([0, 1, 2, 3, 4, 5, 5, 5]) if not from_global else 6
        w(G + 0x800 + 0x68, 'Q', 0 if gx == 0 else G + 0x900 - 0xeb0)
        w(G + 0x900, 'iI', 0 if gx == 1 else 2, 0); w(G + 0x908, 'Q', 0 if gx == 2 else G + 0xa00); w(G + 0x900 + 0x68, 'i', 9 if gx == 3 else 1)
        w(G + 0xa00, 'QQ', 0, 0 if gx == 4 else G + 0xa20); w(G + 0xa20 + 0x254, 'i', 1 if gx == 6 else 0)
        out.write(struct.pack('<9biIIB', has_am, has_mod, has_res, has_env, nch, null_entries, has_list, slot == -1, has_point, slot, fl128, fl120, from_model))
        out.write(struct.pack('<B18f4f4fIi6B', gx == 6, *geo, *points, *st['point'], st['reset'], st['slot'], *st['cast']))
        out.write(struct.pack('<3i', *counts) + b''.join(struct.pack('<BHI', *u) for u in unit))
        out.write(struct.pack('<iiIB3B3iBB', rec, tb, tcount, recnull, *own, *values, link, st['nodecast']))
        for cap, null, slots in ((fc, fn, fs), (bc, bn, bs), (sc, sn, ss)): out.write(struct.pack('<iB', cap, null) + b''.join(struct.pack('<Ii', *x) for x in slots))
        out.write(struct.pack('<3iB4f4B4B', *cnts, dnull, *fv, *bv, *sv))
        uc.reg_write(X[0], C); uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
        try: uc.emu_start(0x8050d9f0, STOP, count=200000)
        except UcError:
            print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == STOP
        out.write(rd(C + 0xa4, 4) + rd(C + 0xe8, 1) + rd(C + 0xf0, 4) + rd(C + 0x120, 4) + rd(C + 0x128, 4))
        for u in range(6): out.write(rd(INFOS + 0x100 * u + 0x40, 8) + rd(INFOS + 0x100 * u + 0x88, 4) + rd(INFOS + 0x100 * u + 0x94, 4))
        out.write(struct.pack('<I', len(calls)) + b''.join(struct.pack('<BIIII', *c) for c in calls))
    out.close()
    coverage(SPANS)

main()
