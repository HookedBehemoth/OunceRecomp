# The game data's expressions under unicorn: 0x800b2720 with its lookups 0x804ca710, 0x8376b730, 0x80857070, 0x83766540,
# 0x8059a4e0, 0x8377b980 and 0x8376e8e0 from the image, on random tables and steps. Only the arrays' GetCount is a stub.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/game_expression/emu.py <cases.bin> [n] [seed]
import sys, struct
sys.path.insert(0, 'hr/port/tests')
from arena import *

EVAL = 0x800b2720
emu = Emu(((EVAL, 0x800b34d0), (0x804ca710, 0x804ca88c), (0x8376b730, 0x8376b8bc), (0x80857070, 0x808571d8), (0x83766540, 0x837666d0),
           (0x8059a4e0, 0x8059a64c), (0x8377b980, 0x8377bb10), (0x8376e8e0, 0x8376ea7c)))
S_COUNT = emu.stub(lambda: emu.u32(emu.x(0) + 0x30))
NEXT = {1: 2, 9: 2, 11: 2, 12: 2, 13: 2, 14: 2, 15: 16, 17: 16, 18: 16, 19: 16, 20: 16, 21: 16, 22: 23, 24: 23, 25: 23, 26: 23, 27: 23, 28: 23}

def case(rng, out):
    emu.begin(rng)
    vt = emu.vtable(v20=S_COUNT)
    values = [rng.getrandbits(32) for _ in range(5)] + [0, 1, 0xffffffff]
    hashes = [rng.randint(1, 60) for _ in range(6)]
    gd = emu.alloc(0xc70, 16); emu.uc.mem_write(gd, bytes(emu.rnd(0xc70)))
    def names(at, hs, n):
        if rng.random() < .04: emu.put(gd + at, 'QII', 0, 0, rng.choice((0, 4))); return []
        hs = list(dict.fromkeys(hs)); cap = rng.choice((len(hs) + 1, len(hs) + 2, max(len(hs), 1)))
        t = [(0, 0)] * cap
        for h in hs:
            i = h % cap
            while t[i][0]: i = (i + 1) % cap
            t[i] = (h, rng.randint(0, n))
        if rng.random() < .02: cap = 0
        emu.put(gd + at, 'QII', emu.new(b''.join(struct.pack('<II', *e) for e in t)), 0, cap)
        return hs if cap else []
    def order():
        o = rng.sample(values, rng.randint(0, 4))
        return struct.pack('<iIQ', len(o), 0, emu.new(struct.pack('<%dI' % len(o), *o) or bytes(4)))
    found = {}
    def table(at, stride, kind):
        n = rng.randint(1, 4); b = b''
        for _ in range(n):
            e = emu.rnd(stride)
            if kind == 'bool': e[0x16] = rng.getrandbits(1)
            elif kind in ('num', 'enum'): struct.pack_into('<I', e, 0x1c, rng.choice(values))
            else:
                m = rng.choice((1, 20, 40, 64)) if kind == 'bits' else rng.randint(1, 5)
                struct.pack_into('<QQ', e, 0, vt, 0)
                struct.pack_into('<IIQi', e, 0x20, m, 0, emu.new(struct.pack('<%dI' % m, *(rng.choice(values) for _ in range(m)))), m if rng.random() < .8 else rng.choice((-1, 0)))
            if kind == 'enum': e[0x28:0x38] = order()
            if kind == 'enums': e[0x40:0x50] = order()
            b += bytes(e)
        emu.put(gd + at, 'IIQ', n, 0, emu.new(b))
        found[at] = names(at + 0x10, rng.sample(hashes, rng.randint(0, 4)), n)
    for at, stride, kind in ((0x10, 0x18, 'bool'), (0x70, 0x40, 'bits'), (0xd0, 0x28, 'num'), (0x130, 0x40, 'nums'), (0x250, 0x38, 'enum'),
                             (0x2b0, 0x50, 'enums'), (0x790, 0x28, 'num'), (0x7f0, 0x40, 'nums')): table(at, stride, kind)
    exprs, subs = b'', rng.randint(1, 4)
    for k in range(subs):
        steps, depth = [], 0
        for _ in range(rng.choice((0, 1, 2, 3, 5, 9)) if rng.random() < .96 else 38):
            op = rng.choice((0, 0, 1, 8, 9, 10, *range(11, 29), 3, 4, 5, 6, 7, 29)) if rng.random() < .9 else rng.randint(0, 40)
            if op in (3, 4) and depth < 2 and rng.random() < .85: op = 0
            if op == 5 and depth < 1 and rng.random() < .85: op = 0
            # (the name of another expression: a later one, so it ends)
            h = (0 if k + 1 == subs else 1000 + rng.randint(k + 1, subs - 1)) if op == 10 else rng.choice(hashes + [0] * (rng.random() < .1))
            idx = rng.choice((0, 0, 1, 2, 33, 37, -1))
            if op in (13, 14) and h not in found[0x2b0]: idx = 0   # (the engine crashes without the array)
            steps.append((idx, h, op)); depth += 1 if op not in (3, 4, 5, 2, 16, 23) else (-1 if op in (3, 4) else 0)
            if op in NEXT and rng.random() < .93: steps.append((0, rng.choice(values), NEXT[op]))
        if rng.random() < .7:
            while depth > 1: steps.append((0, 0, rng.choice((3, 4)))); depth -= 1
        if rng.random() < .04 and found[0x10]:   # (more values than the stack takes)
            steps = [(0, rng.choice(found[0x10]), 0) for _ in range(rng.randint(31, 35))] + [(0, 0, rng.choice((3, 4))) for _ in range(rng.choice((30, 31, 31, 32)))]
        exprs += struct.pack('<QiIQ', rng.getrandbits(64), len(steps), 0, emu.new(b''.join(struct.pack('<iII', *s) for s in steps) or bytes(12)))
    emu.put(gd + 0xc38, 'IIQ', subs, 0, emu.new(exprs))
    cap = subs + 1; t = [(0, 0)] * cap
    for k in range(subs):
        i = (1000 + k) % cap
        while t[i][0]: i = (i + 1) % cap
        t[i] = (1000 + k, k)
    emu.put(gd + 0xc48, 'QII', emu.new(b''.join(struct.pack('<II', *e) for e in t)) if rng.random() < .97 else 0, 0, cap)
    res = emu.alloc(16); emu.put(res, 'I', 0x55)
    emu.run(out, 0, EVAL, (gd, res, rng.choice((1000,) * 12 + (0, 77))))

main(case, emu.report, 5000)
