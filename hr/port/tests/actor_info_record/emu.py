# Runs actor_info_fill and f_80972f70 (with f_80972e70, f_805d43d0) under unicorn on random ActorInfo values and writes the
# cases with the engine's results for host_libs.cpp. Stubs: f_805d4140 (takes the path), f_805d4680 (the index),
# f_800367b0 (the values), f_83afa980 (logged), the heap's allocation, memcpy.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/actor_info_record/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x805d3de0, 0x805d4134), (0x805d43d0, 0x805d4604), (0x80972f70, 0x809731a4), (0x80972e70, 0x80972f68)]
REC, VAL, STRS, BND, ARR, HEAP, A1, GL, ALLOC = [OBJ + 0x2000 * i for i in range(9)]
K_ALLOC = STUB
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def alloc():
    calls.append(b'A' + struct.pack('<II', arg(1), arg(2)))
    st['n'] += 1
    return 0 if st['fail'] and st['n'] == 2 else ALLOC + (0x100 if st['n'] == 2 else 0)
HOOKS.update({0x805d4140: lambda: (st.__setitem__('path', cstr(arg(1))), w(q(arg(0)), 'B', 0))[1], 0x805d4680: lambda: st['index'],
              0x800367b0: lambda: VAL if st['row'] else 0, 0x83afa980: lambda: calls.append(b'P'), K_ALLOC: alloc,
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
ready(SPANS)
w(HEAP, 'Q', HEAP + 0x100); w(HEAP + 0x130, 'Q', K_ALLOC)
w(q(0x84ca0d18), 'Q', GL); w(GL + 0x40, 'QQ', GL + 0x200, 0); w(q(0x84c9dff0), 'Q', GL)
w(0x84c9dad0 if False else q(0x84c9dad0), 'B', 0)
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])



def cstr_at(p): return b'' if p == 0 else cstr(p)
def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 6000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    word = lambda lo, hi: bytes(rng.randrange(97, 123) for _ in range(rng.randrange(lo, hi)))
    for _ in range(n):
        calls.clear()
        name = word(0, 64)
        path = pick([b'', word(1, 30), word(1, 9) + b'/' + word(0, 90), b'a/b.c/' + word(1, 20) + b'.x.y', word(1, 90) + b'.z', b'.q', b'x/.q', b'x/'])
        names = [pick([b'', word(1, 12), word(1, 12)]) for _ in range(3)]
        mode, row = pick([0, 0, 0, 1, 2]), rng.random() < 0.85
        st['index'], st['row'] = pick([-1, 5, 700]), row
        nums = (rng.getrandbits(32), pick([0, 1, 2, 2**32 - 1]))
        f3 = [rng.uniform(-9, 9) for _ in range(3)]
        b4 = pick([0.0, 1.0, -0.0])
        bools = [pick([0, 1, 1, 2, 3]) for _ in range(7)]
        oldbc = rng.getrandbits(32)
        uc.mem_write(REC, b'\xcd' * 0xd8); uc.mem_write(REC + 0x14, name + b'\0'); w(REC + 0xbc, 'I', oldbc)
        for i, s in enumerate([path] + names): uc.mem_write(STRS + 0x100 * i, s + b'\0')
        uc.mem_write(VAL, b'\0' * 0x100)
        w(VAL + 8, 'Q', STRS); w(VAL + 0x50, 'Q', STRS + 0x100); w(VAL + 0x60, 'QQ', STRS + 0x200, STRS + 0x300)
        w(VAL + 0x84, 'I', nums[0]); w(VAL + 0x90, 'I', nums[1]); w(VAL + 0x98, 'fff', *f3); w(VAL + 0xb4, 'f', b4); uc.mem_write(VAL + 0xe0, bytes(bools))
        arrays = []
        for i in range(4):
            big, ty, cnt, off = rng.getrandbits(1), pick([0xc0, 0xc0, 0xc8, 0xc1]), pick([0, 1, 3, 0x10002 if i else 5]), pick([4, 8])
            A = ARR + 0x100 * i
            data = (b'BY' if big else b'YB') + b'\4\0' + b'\0' * 4 + b'\0' * 4
            uc.mem_write(A, data)
            uc.mem_write(A + off, bytes([ty]) + cnt.to_bytes(3, 'big' if big else 'little'))
            w(VAL + 0x10 + 0x10 * i, 'QIB', A, off, ty); arrays.append(rd(A, 16) + struct.pack('<BB', off, ty))
        out.write(struct.pack('<BBi', mode, row, st['index']) + struct.pack('<IIffffI', *nums, *f3, b4, oldbc) + bytes(bools) + b''.join(arrays))
        for s in [name, path] + names: out.write(bytes([len(s)]) + s)
        run(0x805d3de0, REC, mode)
        out.write(bytes([len(st['path'])]) + st['path'] + struct.pack('<B', len(calls)))
        filled = row and not mode & 1
        base = rd(REC + 0x54, 0x40).split(b'\0')[0]
        if filled: out.write(bytes([len(base)]) + base + rd(REC + 0x94, 9) + rd(REC + 0xb0, 0x10))
        if not mode & 1: out.write(b''.join(bytes([len(cstr(q(REC + o)))]) + cstr(q(REC + o)) for o in (0xa0, 0xa8)))
        out.write(rd(REC + 0xc0, 4) + rd(REC + 0xd0, 4))
        # the bounds, with their own name and values
        calls.clear()
        done, hasn, st['fail'], st['n'], own = rng.random() < 0.1, rng.random() < 0.9, rng.random() < 0.15, 0, rng.random() < 0.9
        w(REC + 0xa0, 'Q', STRS + 0x3f00 - 0x3f00 + (0x400 if hasn else 0x500)); uc.mem_write(STRS + 0x400, b'k\0'); uc.mem_write(STRS + 0x500, b'\0')
        w(REC + 0xc8, 'Q', VAL if own else 0)
        uc.mem_write(BND, b'\0' * 0x40); w(BND + 0x3c, 'I', (0x100 if done else 0) | 0x41)
        uc.mem_write(ALLOC, b'\0' * 0x1000)
        run(0x80972f70, BND, HEAP, REC)
        log_ = b''.join(calls)
        out.write(struct.pack('<BBBB', done, hasn, st['fail'], own) + struct.pack('<BBIB', q(BND) == REC, q(BND + 8) == ALLOC, struct.unpack('<I', rd(BND + 0x3c, 4))[0], len(log_)) + log_)
        blk = rd(ALLOC, 0x38) + struct.pack('<B', q(ALLOC + 0x38) == ALLOC + 0x100) + rd(ALLOC + 0x40, 0x10)
        out.write(blk + rd(ALLOC + 0x100, 0xc8))
    coverage(SPANS)

main()
