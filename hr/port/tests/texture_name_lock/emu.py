# Runs the engine's texture name locks under unicorn on random sequences of takes (f_8079b260) and releases (f_8079cbd0,
# with f_8079c620, f_8079a690 and the CRC-keyed tree's walks), and writes after each step the tree, the pools, the list
# of names and the mutex calls for host_libs.cpp. Stubs: the mutex calls (logged), memcpy. The full pools are left out:
# the engine then writes through null.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_name_lock/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (max(len(img), 0x05000000) + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x80000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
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

SPANS = [(0x8079cbd0, 0x8079d510), (0x8079b260, 0x8079bb50), (0x8079c620, 0x8079cb2c), (0x8079a690, 0x8079aa04)]
MGR, KEY, GUARD, NODES, NAMES, STRS = OBJ, OBJ + 0x400, OBJ + 0x500, OBJ + 0x2000, OBJ + 0x8000, OBJ + 0x20000
CAP, NN = 40, 64
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def log(k, m): calls.append(bytes([k]) + (b'\xff' if m == MGR + 0x120 else bytes([(m - 0x28 - NODES) // 0x68])))
HOOKS.update({0x83c62460: lambda: log(1, arg(0)), 0x83c62470: lambda: log(2, arg(0)), 0x83c62480: lambda: log(3 if (arg(1), arg(2)) == (1, 0) else 9, arg(0)),
              0x83c62490: lambda: log(4, arg(0)),
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
ready(SPANS)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(X[8], GUARD)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
d = lambda a: struct.unpack('<I', rd(a, 4))[0]
def tree(n, parent):
    if not n: return b'\xff'
    c = q(n + 0x10); assert c & ~1 == parent
    nm = q(n + 0x58)
    return bytes([(n - NODES) // 0x68, c & 1, (nm - NAMES) // 0x120, d(n + 0x60)]) + struct.pack('<II', d(n + 0x18), d(n + 0x48)) + \
        bytes([q(n + 0x20) == q(nm), q(n + 0x50) == q(nm), d(nm + 8) == 0x100]) + cstr(q(nm)) + b'\0' + tree(q(n), n) + tree(q(n + 8), n)
def free(a, base, size):
    r = b''
    while a: r += bytes([(a - base) // size]); a = q(a)
    return r + b'\xff'
def state():
    names, a, prev = b'', q(MGR + 0x168), MGR + 0x160
    while a != MGR + 0x160:
        assert q(a) == prev; names += bytes([(a - 0x110 - NAMES) // 0x120]); prev = a; a = q(a + 8)
    assert q(MGR + 0x160) == prev
    return tree(q(MGR + 0x140), 0) + free(q(MGR + 0x148), NODES, 0x68) + free(q(MGR + 0x178), NAMES, 0x120) + names + b'\xff' + \
        struct.pack('<III', d(MGR + 0x158), d(MGR + 0x170), q(GUARD) == 0)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 400
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        uc.mem_write(OBJ, bytes(0x20000))
        for i in range(CAP):
            w(NODES + 0x68 * i, 'Q', NODES + 0x68 * (i + 1) if i + 1 < CAP else 0)
            w(NAMES + 0x120 * i, 'Q', NAMES + 0x120 * (i + 1) if i + 1 < CAP else 0)
        w(MGR + 0x148, 'QQII', NODES, NODES, 0, CAP)
        w(MGR + 0x160, 'QQII', MGR + 0x160, MGR + 0x160, 0, 0x110); w(MGR + 0x178, 'QQI', NAMES, NAMES, CAP)
        # names: some share a hash, some a beginning, some are longer than the buffer, some not ASCII
        nn = pick([4, 12, 38, 38])
        hashes = [rng.getrandbits(32) for _ in range(pick([1, 4, 60]))] + [0, 0xffffffff]
        names, seen = [], set()
        while len(names) < nn:
            s = bytes(rng.randrange(1, 256) for _ in range(pick([0, 1, 2, 3, 5, 8, 20])))
            if names and rng.random() < 0.4: s = pick(names)[1][:rng.randrange(0, 8)] + s
            if rng.random() < 0.05: s += b'x' * pick([253, 254, 255, 256, 300])
            s = s[:310]
            h = pick(hashes)
            if (h, s[:255]) in seen: continue
            seen.add((h, s[:255])); names.append((h, s))
        # a name is found by the text that is kept
        for i, (h, s) in enumerate(names): uc.mem_write(STRS + 0x200 * i, s + b'\0')
        out.write(struct.pack('<B', nn) + b''.join(struct.pack('<IH', h, len(s)) + s for h, s in names))
        held, steps = [], rng.randrange(20, 160)
        out.write(struct.pack('<H', steps))
        grow = True
        for _ in range(steps):
            if len(held) > nn * 2: grow = False
            if len(held) < 3: grow = True
            take = not held or rng.random() < (0.75 if grow else 0.2)
            calls.clear()
            if take:
                i = rng.randrange(nn)
                # a name too long is a name of its own at each take
                if len(names[i][1]) > 255 and i in [h[0] for h in held]: i = next(k for k in range(nn) if len(names[k][1]) < 256)
                w(KEY, 'IIQ', names[i][0], 0, STRS + 0x200 * i)
                w(GUARD, 'QQ', 1, 1)
                run(0x8079b260, MGR, KEY); assert q(GUARD + 8) == MGR
                held.append((i, q(GUARD))); out.write(struct.pack('<BB', 1, i))
            else:
                k = rng.randrange(len(held)); i, lock = held.pop(k)
                w(GUARD, 'QQ', lock, MGR)
                run(0x8079cbd0, GUARD)
                out.write(struct.pack('<BB', 0, k))
                if rng.random() < 0.1: run(0x8079cbd0, GUARD)   # (nothing held)
            blob = b''.join(calls) + b'\xff\xff' + state()
            out.write(struct.pack('<I', len(blob)) + blob)
    coverage(SPANS)

main()
