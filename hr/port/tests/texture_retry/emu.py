# Runs texres_request_retry_dummy under unicorn on random requests, name trees and load queues and writes the cases with the
# engine's results for host_libs.cpp. Stubs: texres_request, texdata_make_alias, f_811552e0, the path's format, the os calls
# (all logged but the format).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/texture_retry/emu.py <cases.bin> [n] [seed]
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


import zlib
SPANS = [(0x831ded30, 0x831df1e4)]
OWN, MGR, QUEUE, BLOCKS, NAME, NODES, REQ, FREQ = [OBJ + 0x4000 * i for i in range(8)]
TEXMGR = OBJ + 0x3f000
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def log(k, *parts): calls.append(bytes([k]) + b''.join(parts))
def text(a): s = cstr(a); return struct.pack('<H', len(s)) + s
def request():
    k = arg(1); assert arg(0) == TEXMGR and arg(2) == 0
    log(1, text(q(k)), text(q(k + 8)), rd(k + 0x10, 8), rd(k + 0x18, 1), rd(k + 0x20, 16))
    t, s = st['answers'].pop(0); uc.reg_write(UC_ARM64_REG_X1, s); return t
def alias():
    assert arg(0) == MGR and arg(3) == 0 and arg(4) == 0
    log(2, rd(arg(1), 4), text(q(arg(1) + 8)), rd(arg(2), 4), text(q(arg(2) + 8))); return 0x777
def note(): log(3, text(q(arg(0))))
def fmt0(): w(arg(0), 'QI', arg(0) + 0xc, 0x100)
def fmt(): uc.mem_write(q(arg(0)), b'Tex/' + cstr(arg(2)) + b'.bntx\0'[:])
HOOKS.update({0x805c5ca0: request, 0x807974f0: alias, 0x811552e0: note, 0x807199d0: fmt0, 0x80062b70: fmt,
              0x83c61f90: lambda: (log(4), st['held'])[1], 0x83c61f40: lambda: log(5), 0x83c61f50: lambda: log(6),
              0x83c62460: lambda: (log(7), 0)[1], 0x83c62470: lambda: log(8),
              0x83c61ca0: lambda: 1, 0x83c61cb0: lambda: None, 0x83c62ec0: lambda: FREQV,
              0x83c623e0: lambda: (log(9, struct.pack('<Q', arg(0))), arg(0))[1], 0x83c62de0: lambda: log(10, struct.pack('<Q', arg(0)))})
FREQV = 19200001
ready(SPANS)
w(0x84ea17e8, 'Q', MGR)
w(OWN + 0x210, 'Q', TEXMGR); w(MGR + 0x40, 'Q', QUEUE)
crc = lambda s: zlib.crc32(s) & 0xffffffff if s else 0
def run(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=500000)
    except UcError:
        print('at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr); raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP
    return uc.reg_read(X[0])



def build(nodes):
    root = [0]
    for i, (h, s) in enumerate(nodes):
        N = NODES + 0x80 * i; w(N, 'QQ', 0, 0)
        if not root[0]: root[0] = N; continue
        cur = root[0]
        while True:
            c = (cur - NODES) // 0x80
            side = 0 if (h, s) < nodes[c] else 8
            nx = q(cur + side)
            if not nx: w(cur + side, 'Q', N); break
            cur = nx
    return root[0]

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 4000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        word = lambda: bytes(rng.randrange(97, 123) for _ in range(rng.randrange(0, 30)))
        name = pick([b'MaterialAlb', b'MaterialCmb', b'MaterialAlbX', b'Material', word(), word()])
        h = crc(name)
        # nodes: the name itself at times, others with the same hash, others
        pool = {(h, name)} if rng.getrandbits(1) else set()
        for _ in range(rng.randrange(0, 7)):
            t = word() or b'z'
            pool.add((h if rng.random() < 0.6 else pick([crc(t), h ^ 1, h + 1 & 0xffffffff, h - 1 & 0xffffffff]), t if t != name else t + b'q'))
        pool = list(pool); rng.shuffle(pool)
        root = build(pool)
        w(MGR, 'Q', root)
        out_nodes = b''
        for i, (hh, s) in enumerate(pool):
            N = NODES + 0x80 * i; has = rng.random() < 0.85
            uc.mem_write(NODES + 0x1000 + 0x40 * i, s + b'\0')
            w(N + 0x18, 'IIQQ', hh, 0, NODES + 0x1000 + 0x40 * i, 0x100000 * (i + 1) if has else 0)
            l, r = q(N), q(N + 8)
            ix = lambda a: 255 if not a else (a - NODES) // 0x80
            out_nodes += struct.pack('<IBBBH', hh, has, ix(l), ix(r), len(s)) + s
        blocks = [(pick([0xd15ab1ed, 0xd15ab1ed, 0, 0xd15ab1ee]), rng.randrange(1, 4)) for _ in range(rng.randrange(1, 8))]
        closed = rng.random() < 0.2
        if closed: blocks[-1] = (blocks[-1][0], 0)
        a = BLOCKS
        for s_, z in blocks: w(a, 'Ii', s_, z); a += 8 * z
        w(QUEUE + 0x1ed0, 'Q', BLOCKS); w(QUEUE + 0x1ee0, 'Q', 0 if closed else a)
        st['held'] = rng.getrandbits(1)
        answers = []
        for _ in range(5):
            answers.append((0x555, pick([0, 1, 2])) if rng.random() < 0.15 else (0, pick([0, 1, 1, 1, 2, 2, 2, 2])))
        st['answers'] = list(answers)
        second, a28, a40, owner, flags = pick([0, 1, 1, 2]), rng.getrandbits(64), rng.getrandbits(64), pick([0, 0x1234]), pick([0, 1, 6])
        uc.mem_write(NAME, name + b'\0'); uc.mem_write(NAME + 0x100, b'pre\0')
        w(REQ, 'QQQB7xQQ', NAME + 0x100, NAME, a28, second, a40, owner); w(OWN + 0x294, 'I', flags)
        # (each case starts with the frequency not read yet)
        w(0x84e415f8, 'Q', 0)
        w(q(0x84ca2d20), 'Q', FREQV)
        run(0x831ded30, OWN, REQ)
        log_ = b''.join(calls)
        rt, rs = uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1) & 0xffffffff
        if rt not in (0, 0x555, 0x777): rt = 0x1000 + (rt - 0x58) // 0x100000 - 1; assert rt < 0x1010
        out.write(struct.pack('<BBBQQQIB', len(pool), 255 if not root else (root - NODES) // 0x80, second, a28, a40, owner, flags, st['held']) + struct.pack('<H', len(name)) + name + out_nodes)
        out.write(struct.pack('<BB', len(blocks), closed) + b''.join(struct.pack('<Ii', *b) for b in blocks))
        out.write(b''.join(struct.pack('<HI', *x) for x in answers))
        out.write(struct.pack('<III', rt, rs, struct.unpack('<I', rd(OWN + 0x294, 4))[0]) + struct.pack('<I', len(log_)) + log_)
    coverage(SPANS)

main()
