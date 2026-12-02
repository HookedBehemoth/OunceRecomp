# Runs water_volume_item_params (with byml_try_get_int, f_805cc140, f_805d01b0) under unicorn on random controller parameters
# and BYML dictionaries and writes the cases with the engine's results for host_libs.cpp. The default parameters
# are built by the engine (f_83ae19b0) in every case. Stubs: strcmp, the guard.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/water_item_params/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x808a53e0, 0x808a57dc), (0x805cc140, 0x805cc2cc), (0x805d01b0, 0x805d0348), (0x83ae19b0, 0x83ae1ebc)]
ITEM, ACTOR, RES, INFO, SW, MODEL, MRES, PARAMS, SRC, BYML, MEM = [OBJ + 0x2000 * i for i in range(11)]
def strcmp():
    def s(a):
        r = b''
        while (c := rd(a, 1)) != b'\0': r += c; a += 1
        return r
    x, y = s(arg(0)), s(arg(1)); return 0 if x == y else (1 if x > y else 0xffffffff)
HOOKS.update({0x83c61ed0: strcmp, 0x83c61ec0: strcmp, 0x83c61f20: strcmp})
def bl(a):
    i = struct.unpack_from('<I', img, a - B)[0]; o = i & 0x3ffffff
    return a + 4 * (o - (1 << 26) if o >> 25 else o)
for f_ in (0x805cc140, 0x805d01b0, 0x805ce4c0):
    for a in range(f_, f_ + 0x190, 4):
        if struct.unpack_from('<I', img, a - B)[0] >> 26 == 0x25 and bl(a) >= 0x83c00000: HOOKS[bl(a)] = strcmp
HOOKS.update({0x83c61ca0: lambda: 1, 0x83c61cb0: lambda: None})
ready(SPANS)
DEF = 0x84eb2260
KEYS = [(0xa8, 'i', [0x97ec0313]), (0x120, 'f', [0x3f97d6c6]), (0x198, 'B', [0x342d0969, 0x14fe5870])]
NAMES = [b'CausticsRatio', b'IsFollowMainVolumeHeight', b'IsMainVolume', b'WaterFogType', b'Zz', b'Aa']
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])



def byml(entries, big):
    e = '>' if big else '<'
    names = sorted(NAMES)
    tab = b''; offs = []
    base = 4 + 4 * (len(names) + 1)
    for s in names: offs.append(base + len(tab)); tab += s + b'\0'
    offs.append(base + len(tab))
    hdr = lambda t, c: bytes([t]) + (c.to_bytes(3, 'big') if big else c.to_bytes(3, 'little'))
    keys = hdr(0xc2, len(names)) + struct.pack(e + f'{len(offs)}I', *offs) + tab
    keys += b'\0' * (-len(keys) % 4)
    node = hdr(0xc1, len(entries))
    for nm, t, v in sorted(entries): i = names.index(nm); node += (i.to_bytes(3, 'big') if big else i.to_bytes(3, 'little')) + bytes([t]) + struct.pack(e + 'I', v)
    return (b'BY' if big else b'YB') + struct.pack(e + 'H', 4) + struct.pack(e + 'III', 16, 0, 16 + len(keys)) + keys + node, 16 + len(keys)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        actor, hassw, pstate = rng.getrandbits(1), rng.random() < 0.8, pick([0, 1, 2, 3, 3, 3, 3])
        sw = [pick([0, 0, 0, 1, 2, 3]) for _ in range(4)]
        flags = rng.getrandbits(16)
        uc.mem_write(SW + 0x7c, bytes(sw))
        w(INFO, 'Q', SW if hassw else 0); w(RES + 0x58, 'Q', INFO)
        blob = struct.pack('<BBBBBBBH', actor, hassw, pstate, *sw, flags)
        # pstate: 0 no model, 1 model without resource, 2 default parameters, 3 its own
        P = PARAMS
        w(0x84eb2bf8, 'Q', 0); uc.mem_write(DEF, b'\xcd' * 0x998)
        w(ACTOR + 0x3d8, 'Q', RES); w(ACTOR + 0x270, 'Q', 0 if pstate == 0 else MODEL)
        w(MODEL, 'Q', 0 if pstate == 1 else MRES); w(MRES + 0x10, 'Q', pick([0, 2**64 - 1]) if pstate == 2 else PARAMS)
        m = MEM
        for off, fm, keys in KEYS:
            cap, cnt = pick([0, 1, 2, 3, 5]), rng.randrange(0, 4)
            vals = [(rng.randrange(-5, 99) if fm == 'i' else f32(rng.uniform(-3, 3)) if fm == 'f' else rng.randrange(4)) for _ in range(4)]
            hasv, hass = rng.random() < 0.9, rng.random() < 0.9
            slots = [(pick(keys + [0, 0x123, 0x97ec0314]), pick([-1, 0, 0, 1, 2, 3])) for _ in range(cap)]
            for i, v in enumerate(vals): w(m + i * struct.calcsize(fm), fm, v)
            for i, x in enumerate(slots): w(m + 0x100 + 8 * i, 'Ii', *x)
            w(P + off, 'I', cnt); w(P + off + 8, 'Q', m if hasv else 0); w(P + off + 0x30, 'Q', m + 0x100 if hass else 0); w(P + off + 0x3c, 'I', cap)
            blob += struct.pack('<BBBB', cap, cnt, hasv, hass) + b''.join(struct.pack('<Ii', *x) for x in slots) + struct.pack(f'<4{fm}', *vals)
            m += 0x400
        entries = []
        for nm in NAMES:
            if rng.random() < 0.6: entries.append((nm, {b'WaterFogType': 0xd1, b'CausticsRatio': 0xd2}.get(nm, 0xd0) if rng.random() < 0.85 else pick([0xd0, 0xd1, 0xd2, 0xd3]), bits(rng.uniform(-3, 3)) if nm == b'CausticsRatio' else pick([0, 1, 2, 77])))
        big = rng.getrandbits(1)
        data, node = byml(entries, big)
        ty = pick([0xc1, 0xc1, 0xc1, 0xc4, 0xc0])
        uc.mem_write(BYML, data); w(SRC + 0x58, 'Q', INFO); w(SRC + 0xb0, 'QIB', BYML, node, ty)
        blob += struct.pack('<HIB', len(data), node, ty) + data
        uc.mem_write(ITEM, b'\xcd' * 0xe0)
        w(ITEM + 0x10, 'QQ', SRC, ACTOR if actor else 0); w(ITEM + 0xd8, 'H', flags)
        run(0x808a53e0, ITEM)
        out.write(blob + rd(ITEM + 0x74, 8) + rd(ITEM + 0xd8, 2))
    coverage(SPANS)

main()
