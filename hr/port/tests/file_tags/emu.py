# Runs the engine's tag test f_83bc2a30 (with f_805d5850, f_80e91760) under unicorn on random sorted tag lists, as pointers
# or in BYML files of each kind, and writes the cases with the engine's results for host_libs.cpp. No stubs.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/file_tags/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x100000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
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



SPANS = [(0x83bc2a30, 0x83bc3118), (0x805d5850, 0x805d5af4), (0x80e91760, 0x80e9188c)]
MOD, TAGS, NAME, PTRS, TXT, BITS, FILE = OBJ, OBJ + 0x100, OBJ + 0x200, OBJ + 0x1000, OBJ + 0x2000, OBJ + 0x8000, OBJ + 0x10000
ready(SPANS)
w(q(0x84c9dad0), 'B', 0)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])
def byml(strings, big, kind, off_types, tab5, notab):
    e = '>' if big else '<'
    u24 = lambda v: v.to_bytes(3, 'big' if big else 'little')
    uniq = sorted(set(strings)) or [b'']
    blob, offs, base = b'', [], 4 + 4 * len(uniq) + 4
    for s in uniq: offs.append(len(blob)); blob += s + b'\0'
    if tab5: # offsets from a 64-bit base found through word 1
        tabl = bytes([0xc5]) + u24(len(uniq))
        # word 1 (entry 0) is the place of the base: entries are shifted so entry 0 is unused
        body = struct.pack(e + 'I', 0)
        words = [0] + offs
        pos_base = 4 + 4 * (len(words))
        pos_base = (pos_base + 7) // 8 * 8
        start = pos_base + 8
        words[0] = pos_base
        t = tabl + struct.pack(e + f'{len(words)}I', *words)
        t = t.ljust(pos_base, b'\0') + struct.pack('<Q', start) + blob
        index = {s: i + 1 for i, s in enumerate(uniq)}
    else:
        t = bytes([0xc2]) + u24(len(uniq)) + struct.pack(e + f'{len(offs)}I', *[o + 4 + 4 * len(offs) for o in offs]) + blob
        index = {s: i for i, s in enumerate(uniq)}
    t = t.ljust((len(t) + 7) // 8 * 8, b'\0')
    n = len(strings)
    vals = [index[s] for s in strings]
    types = [0xd1 if i in off_types else 0xa0 for i in range(n)]
    if kind == 0xc0: node = bytes([0xc0]) + u24(n) + bytes(types) + b'\0' * (-n % 4) + struct.pack(e + f'{n}I', *vals)
    elif kind == 0xc8: node = bytes([0xc8]) + u24(n) + bytes([0xa0, 0, 0, 0]) + struct.pack(e + f'{n}I', *vals)
    elif kind & 0xe0 == 0x20:
        # a hash array: entries of a key and a value, the types, the order
        keyw = 4 * (kind & 0xf) + 4
        order = list(range(n))
        if kind & 0x10: order = order[::-1]
        ent, ty = [b''] * n, [0] * n
        for i in range(n): ent[order[i]] = bytes([0xee]) * keyw + struct.pack(e + 'I', vals[i]); ty[order[i]] = types[i]
        node = bytes([kind]) + u24(n) + b''.join(ent) + bytes(ty)
        node += b'\0' * (-len(node) % 4)
        if kind & 0x10: node += bytes(order) if n < 0x100 else struct.pack(e + f'{n}H', *order)
    else:
        order = list(range(n))
        if kind == 0xc4: order = order[::-1]   # file order -> entry
        ent = [None] * n
        for i in range(n): ent[order[i]] = u24(0) + bytes([types[i]]) + struct.pack(e + 'I', vals[i])
        node = bytes([kind]) + u24(n) + b''.join(ent) + (bytes(order) if n < 0x100 else struct.pack(e + f'{n}H', *order) if kind == 0xc4 else b'')
    f = (b'BY' if big else b'YB') + struct.pack(e + 'H', 7) + struct.pack(e + 'III', 0, 0 if notab else 24, 0) + b'\0' * 8
    return f + t + node, 24 + len(t)


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    text = lambda s: struct.pack('<H', len(s)) + s
    word = lambda: bytes(rng.randrange(97, 100) for _ in range(rng.randrange(1, 7)))
    for c in range(n):
        want = pick([0, 1, 2, 3, 9, 20, 40])
        if c % 100 == 0: want = 300
        tags = set(bytes([pick([97, 98, 200, 255])]) + word() for _ in range(want))
        if want == 300: tags = set(b't%03d' % i for i in range(300))
        tags = sorted(tags)
        aslist, kind, big = rng.random() < 0.25, pick([0xc0, 0xc8, 0xc1, 0xc4, 0x20, 0x21, 0x23, 0x30, 0x31, 0x32, 0xd1]), rng.getrandbits(1)
        bad = {rng.randrange(len(tags))} if tags and rng.random() < 0.1 else set()
        data, node = byml(tags, big, kind if kind != 0xd1 else 0xc0, bad, rng.random() < 0.3, rng.random() < 0.05)
        assert len(data) < 0x8000 and len(b''.join(tags)) + len(tags) < 0x5000
        uc.mem_write(FILE, data)
        a = TXT
        for i, t in enumerate(tags): uc.mem_write(a, t + b'\0'); w(PTRS + 8 * i, 'Q', a); a += len(t) + 1
        bits = bytes(rng.getrandbits(8) for _ in range(0x400))
        uc.mem_write(BITS, bits)
        w(MOD + 0x40, 'Q', TAGS); w(TAGS + 0x50, 'QIB', FILE, node, kind); w(TAGS + 0x60, 'IIQQ', len(tags) if aslist else 0, 0, PTRS if aslist else 0, BITS)
        tag = pick([pick(tags), pick(tags), word(), b'']) if tags else pick([b'', word()])
        index = pick([0, 1, 2, 5, 20, -1, -7])
        uc.mem_write(NAME + 0x20, tag + b'\0'); w(NAME, 'Q', NAME + 0x20); w(NAME + 0x10, 'i', index)
        r = run(0x83bc2a30, MOD, NAME + 0x10, NAME) & 0xff
        out.write(struct.pack('<BBIHi', aslist, kind, node, len(tags), index) + text(tag) + b''.join(text(t) for t in tags) + text(data) + bits + bytes([r]))
    coverage(SPANS)

main()
