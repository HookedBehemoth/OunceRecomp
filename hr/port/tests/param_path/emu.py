# Runs the engine's path resolver f_803fbc80 (with f_803fb960, f_8071b8f0) under unicorn on random references and buffer
# sizes and writes the cases with the engine's results for host_libs.cpp. Stubs: the physics path f_8071fa60 (logged), the
# formats, memcpy. Usage (repository root): work/venv/bin/python -I hr/port/tests/param_path/emu.py <cases.bin> [n] [seed]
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



SPANS = [(0x803fbc80, 0x803fc5bc), (0x803fb960, 0x803fbc7c), (0x8071b8f0, 0x8071ba70)]
OUT, REF, BUF, TXT = OBJ, OBJ + 0x100, OBJ + 0x1000, OBJ + 0x2000
st = {}
def cstr(a):
    r = b''
    while (c := rd(a, 1)) != b'\0': r += c; a += 1
    return r
def text(s): return struct.pack('<H', len(s)) + s
def cut(b, size, s): uc.mem_write(b, s[:size - 1] + b'\0'); return len(s)
def fmt():
    o = arg(0); cut(q(o), struct.unpack('<i', rd(o + 8, 4))[0], cstr(arg(1)).replace(b'%s', cstr(arg(2))))
def vsn():
    # (the one format that comes here has one text, the first saved register)
    va = arg(3); gr, off = q(va + 8), struct.unpack('<i', rd(va + 24, 4))[0]
    return cut(arg(0), arg(1) & 0xffffffff, cstr(arg(2)).replace(b'%s', cstr(q(gr + off))))
def physics():
    calls.append(text(cstr(q(arg(1)))) + struct.pack('<I', arg(2) & 0xffffffff))
    if st['physics']: cut(q(arg(0)), struct.unpack('<i', rd(arg(0) + 8, 4))[0], b'physics')
    return st['physics']
HOOKS.update({0x80062b70: fmt, 0x83c62c30: vsn, 0x8071fa60: physics, 0x83c62370: lambda: (uc.mem_write(arg(0), rd(arg(1), arg(2))), arg(0))[1]})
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

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 8000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    pick = rng.choice
    out.write(struct.pack('<I', n))
    word = lambda: bytes(rng.choice(b'abcL') for _ in range(pick([0, 1, 2, 5, 8, 30])))
    def damage(s):
        # a letter changed, at times
        if s and rng.random() < 0.12: i = rng.randrange(len(s)); s = s[:i] + pick([b'x', b'.', b'/', b'']) + s[i + 1:]
        return s
    for _ in range(n):
        calls.clear()
        folder = pick([b'', b'', b'Logic/', b'Logic', b'Banc/Scene/', b'Banc/', b'AI/', word() + b'/', word() + b'/' + word() + b'/', word() + b'\\', word() + b'/a\\b', word() + b'.' + word() + b'/'])
        base = word() + pick([b'', b'', b'.' + word()])
        end = pick([b'.gyml', b'.phlik', b'.logic.root.ain', b'logic.root.ain', b'logic.module.ain', b'.logic.module.ain', b'.ain', b'.as', b'.json', b'.json', b'', b'.', b'.' + word()])
        ref = pick([b'', b'', b'?', b'Work/', b'/Work/', b'/Work', b'W', b'/', b'?Work/']) + damage(folder) + base + damage(end)
        if rng.random() < 0.03: ref = pick([b'', b'Work/', b'/Work/', b'.', b'?', b'Banc/Scene/.json', b'logic.root.ain', b'Logiclogic.root.ain', b'.gyml', b'Work/.ain'])
        size = pick([0x100, 0x100, 0x100, 1, 2, 5, 6, 7, 12, 20, 24])
        st['physics'] = rng.random() < 0.08
        uc.mem_write(BUF, b'old' + bytes(0x200)); uc.mem_write(BUF, b'old'[:size - 1] + b'\0')
        uc.mem_write(TXT, ref + b'\0'); w(OUT, 'QI', BUF, size); w(REF, 'Q', TXT)
        run(0x803fbc80, OUT, REF)
        log = b''.join(calls)
        out.write(struct.pack('<HB', size, st['physics']) + text(ref) + text(log) + text(cstr(BUF)))
    coverage(SPANS)

main()
