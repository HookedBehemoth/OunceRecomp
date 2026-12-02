# Runs the engine's animation texture bind f_83ad1c90 under unicorn and writes the cases with the engine's results for
# host_libs.cpp. Stubs: the name resolver, texres_request, the handle's find and release, memcpy (all but it logged).
# Usage (repository root): work/venv/bin/python -I hr/port/tests/anim_texture_bind/emu.py <cases.bin> [n] [seed]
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


SPANS = [(0x83ad1c90, 0x83ad1e98)]
MGR, VT, ANIM, NAMES, STRS, FILE, VIEWS, SLOTS, TD, PATH = [OBJ + 0x1000 * i for i in range(10)]
K_RES, K_EN = STUB, STUB + 0x10
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0' and len(r) < 0x200: r += c; a += 1
    return r
def log(k, *parts): calls.append(bytes([k]) + b''.join(parts))
def text(a): s = cstr(a); return struct.pack('<H', len(s)) + s
def resolve():
    log(2, text(q(arg(2))), text(q(arg(3))))
    assert arg(4) == FILE
    b = q(arg(1)); uc.mem_write(b, st['resolved'] + b'\0')
def request():
    r = arg(1)
    pre = q(r)
    log(3, bytes([0 if pre == PATH else 1]), text(q(r + 8)), rd(r + 0x10, 9), rd(r + 0x20, 16))
    st['req'] += 1
    return TD if st['has'] or st['req'] > 1 else 0
HOOKS.update({K_RES: resolve, K_EN: lambda: st['enabled'], 0x805c5ca0: request, 
              0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
# the name locks (f_8079b260 / f_8079cbd0 run): their pools are below the stack
def lock_pools():
    for i in range(4): w(STK + 0x68 * i, 'Q', STK + 0x68 * (i + 1) if i < 3 else 0); w(STK + 0x400 + 0x120 * i, 'Q', STK + 0x400 + 0x120 * (i + 1) if i < 3 else 0)
    w(MGR + 0x120, '4Q', 0, 0, 0, 0); w(MGR + 0x140, 'QQQII', 0, STK, STK, 0, 4)
    w(MGR + 0x160, 'QQII', MGR + 0x160, MGR + 0x160, 0, 0x110); w(MGR + 0x178, 'QQI', STK + 0x400, STK + 0x400, 4)
def mutex(m): return text(q(m + 0x28)) if m != MGR + 0x120 else b'map'
HOOKS.update({0x83c62460: lambda: log(4, mutex(arg(0))), 0x83c62470: lambda: log(5, mutex(arg(0))),
              0x83c62480: lambda: log(7, bytes([arg(1), arg(2)])), 0x83c62490: lambda: log(8, mutex(arg(0)))})
ready(SPANS)
w(MGR + 0x10, 'QI', PATH, 0x40); w(MGR + 0x1b8, 'Q', VT); w(VT, 'QQ', K_RES, K_EN); w(FILE + 0x20, 'Q', STRS); w(ANIM + 0x30, 'QQ', VIEWS, NAMES); w(ANIM + 0x50, 'Q', SLOTS)
def put(a, s): uc.mem_write(a, struct.pack('<H', len(s)) + s + b'\0')
def rand(rng): return bytes(rng.randrange(97, 123) for _ in range(rng.choice([0, 1, 5, 30, 124, 125, 126, 140])))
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
    out.write(struct.pack('<I', n))
    for _ in range(n):
        calls.clear()
        lock_pools()
        name, fname, res = rand(rng), rand(rng), rand(rng)[:125]
        st.update(enabled=rng.getrandbits(1), has=rng.random() < 0.8, resolved=res, req=0)
        idx, a28, sec, a40, own = rng.randrange(0, 4), rng.getrandbits(64), rng.getrandbits(8), rng.getrandbits(64), rng.getrandbits(64)
        put(STRS, fname); put(STRS + 0x400, name); w(NAMES + 8 * idx, 'Q', STRS + 0x400)
        w(VIEWS, '4Q', 1, 1, 1, 1); w(SLOTS, '4Q', 2, 2, 2, 2)
        td = (rng.getrandbits(64), rng.getrandbits(64)); w(TD + 0x88, 'QQ', *td)
        uc.mem_write(PATH, b'\xff' * 0x40)
        out.write(struct.pack('<BBBQBQQQQ', st['enabled'], st['has'], idx, a28, sec, a40, own, *td))
        for s in (name, fname, res): out.write(struct.pack('<H', len(s)) + s)
        r = run(0x83ad1c90, MGR, ANIM, idx, FILE, a28, sec, a40, own) & 0xff
        blob = b''.join(calls)
        out.write(struct.pack('<BBI', r, rd(PATH + 0x3f, 1)[0], len(blob)) + blob + rd(VIEWS, 32) + rd(SLOTS, 32))
    coverage(SPANS)

main()
