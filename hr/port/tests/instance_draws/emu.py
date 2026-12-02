# Emulates the 61 per-instance draws (unicorn) over a scenario grid; prints one event log line per (key, scenario).
# Usage: venv/bin/python -I emu.py > emu.out ; scenarios from scen.py
#        venv/bin/python -I emu.py <out> [seed] (run.sh's form, the libs variant: the lines into <out>; no seed)
import os, struct, re, sys
from unicorn import *
from unicorn.arm64_const import *
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scen import scenarios, args_of

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = open(IMG, 'rb').read()
src = open('hr/port/render/instance_drawers.h').read()
tab = [int(x, 16) for x in re.findall(r'^\s+(0x[0-9a-f]+|0),\s+//\s*\d+:', src, re.M)]

uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
size = (len(img) + 0xfff) & ~0xfff
uc.mem_map(B, size)
uc.mem_write(B, img)
DATA = 0x100000
uc.mem_map(DATA, 0x100000)
STK = 0x400000
uc.mem_map(STK, 0x100000)
STUB = 0x300000
uc.mem_map(STUB, 0x1000)
END = 0x310000
uc.mem_map(END, 0x1000)

SI, M, VT, SH, LISTS, JOB, JOB2, CTX, Q, C, O, FLAGS, GW = (DATA + o for o in (
    0x0000, 0x1000, 0x2000, 0x3000, 0x4000, 0x6000, 0x6800, 0x7000, 0x8000, 0x9000, 0xa000, 0xb000, 0xc000))
OQ = DATA + 0xd000
CMDJ, CMDK = DATA + 0xe000, DATA + 0xf000
BASE = {Q + 0x50: 0x1000000000, C + 0x50: 0x2000000000, O + 0x50: 0x3000000000}

stubs = {}
def stub(name):
    a = STUB + 4 * len(stubs)
    uc.mem_write(a, struct.pack('<I', 0xd65f03c0))  # ret
    stubs[a] = name
    return a
def w64(a, v): uc.mem_write(a, struct.pack('<Q', v & 0xffffffffffffffff))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def w16(a, v): uc.mem_write(a, struct.pack('<H', v))
def w8(a, v): uc.mem_write(a, bytes([v & 0xff]))
def r64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def r32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]

# pfn variables
for slot, name in ((0x84cadad0, 'Reset'), (0x84cadad8, 'Report'), (0x84cadab0, 'CallCommands'),
                   (0x84cae868, 'Enable'), (0x84cae870, 'EnableCond')):
    w64(struct.unpack_from('<Q', img, slot - B)[0], stub(name))
w64(0x84d674a8, stub('GetAddress'))
w64(0x85ff20a8, 0)  # [g_84ca2dd8] = the word at 0x85ff20a8 = 0: every NVN op by its pfn
BPV = stub('BPV')
GATE_FN, SLOD_FN = 0x83607fc0, 0x8359f530

def name(v):
    return {0: 'null', Q: 'Q', C: 'C', O: 'O', CMDJ: 'J', CMDK: 'K', JOB: 'JOB', SH: 'SH', OQ: 'OQ', M: 'M'}.get(v, hex(v))
def addr(v):
    for b, n in ((0x1000000000, 'Q'), (0x2000000000, 'C'), (0x3000000000, 'O')):
        if b <= v < b + 0x1000000000: return '%s+%x' % (n, v - b)
    return hex(v)

log = []
def state():
    fl = uc.mem_read(FLAGS, 256)
    return '[c0=%s c8=%d u28=%x fl=%s]' % (name(r64(CTX + 0xc0)), struct.unpack('<i', uc.mem_read(CTX + 0xc8, 4))[0],
                                          r32(Q + 0x28), ','.join(str(i) for i in range(256) if fl[i]))
cur = {}
def hook_code(uc, a, sz, ud):
    R = lambda r: uc.reg_read(r)
    if a in stubs:
        n = stubs[a]
        x0, x1, x2 = R(UC_ARM64_REG_X0), R(UC_ARM64_REG_X1), R(UC_ARM64_REG_X2)
        if n == 'BPV':
            log.append('BPV(%s)' % name(x0)); uc.reg_write(UC_ARM64_REG_X0, cur['per_view'])
        elif n == 'GetAddress':
            log.append('GetAddress(%s)' % name(x0 - 0x50)); uc.reg_write(UC_ARM64_REG_X0, BASE[x0])
        elif n in ('Reset',):
            log.append('Reset(%s,%d)%s' % (name(x0), x1 & 0xffffffff, state()))
        elif n == 'Report':
            log.append('Report(%s,%d,%s)%s' % (name(x0), x1 & 0xffffffff, addr(x2), state()))
        elif n == 'Enable':
            log.append('Enable(%s,%d)%s' % (name(x0), x1 & 0xffffffff, state()))
        elif n == 'EnableCond':
            log.append('EnableCond(%s,%d,%s)%s' % (name(x0), x1 & 0xffffffff, addr(x2), state()))
        elif n == 'CallCommands':
            assert (x2 - LISTS - 0x50) % 0x270 == 0
            log.append('CallList(%s,%d,L%d)%s' % (name(x0), x1 & 0xffffffff, (x2 - LISTS - 0x50) // 0x270, state()))
    elif a == GATE_FN:
        log.append('Gate(%s,%s,%d,%d)%s' % (name(R(UC_ARM64_REG_X0)), name(R(UC_ARM64_REG_X1)), R(UC_ARM64_REG_X2) & 0xff,
                                            R(UC_ARM64_REG_X3) & 0xffffffff, state()))
        uc.reg_write(UC_ARM64_REG_X0, 0x5a5a)
        uc.reg_write(UC_ARM64_REG_PC, R(UC_ARM64_REG_X30))
    elif a == SLOD_FN:
        log.append('ShapeLod(%s,%s,%d,%d)%s' % (name(R(UC_ARM64_REG_X0)), name(R(UC_ARM64_REG_X1)),
                                               struct.unpack('<i', struct.pack('<I', R(UC_ARM64_REG_X2) & 0xffffffff))[0],
                                               R(UC_ARM64_REG_X3) & 0xffffffff, state()))
        uc.reg_write(UC_ARM64_REG_PC, R(UC_ARM64_REG_X30))
uc.hook_add(UC_HOOK_CODE, hook_code, begin=STUB, end=STUB + 0xfff)
uc.hook_add(UC_HOOK_CODE, hook_code, begin=GATE_FN, end=GATE_FN)
uc.hook_add(UC_HOOK_CODE, hook_code, begin=SLOD_FN, end=SLOD_FN)

def setup(s):
    uc.mem_write(DATA, b'\0' * 0xe000)
    uc.mem_write(CMDJ, b'\0' * 0x100); uc.mem_write(CMDK, b'\0' * 0x100)
    w64(SI + 8, M); w16(SI + 0x18, s['shape']); w64(SI + 0x68, SH); w64(SI + 0x80, OQ)
    w64(M, VT); w64(VT + 0x1e8, BPV)
    w64(SH + 0x638, LISTS); w8(SH + 0x69c, s['lod_count'])
    for l in range(3):
        w64(LISTS + 0x270 * l + 0x50, 0x1230 + l); w32(LISTS + 0x270 * l + 0x268, 100 + l)
    w64(JOB + 0xd8, CMDJ); w64(JOB2 + 0xd8, CMDK)
    w64(CTX + 0x28, JOB2); w8(CTX + 0x38, s['view']); w32(CTX + 0x4c, 0x77); w32(CTX + 0x50, 1000)
    w64(CTX + 0xc0, {'null': 0, 'Q': Q, 'C': C, 'O': O}[s['c0']]); w32(CTX + 0xc8, s['c8'])
    for blk, spr, row in ((Q, 3, 2), (C, 5, 3), (O, 7, 1)):
        w16(blk + 0xc, spr); w8(blk + 0xf, row); w32(blk + 0x18, s['flag_count']); w64(blk + 0x20, FLAGS)
        w32(blk + 0x28, 0x11)
    w16(C + 0x12, s['near'])

out = open(sys.argv[1], 'w') if len(sys.argv) > 1 else sys.stdout
for key in range(3, 64):
    for s in scenarios(key):
        cur = s
        setup(s)
        log = []
        a = args_of(key, s, {'Q': Q, 'C': C, 'null': 0})
        regs = [SI, JOB, CTX] + a
        for i, v in enumerate(regs): uc.reg_write(UC_ARM64_REG_X0 + i, v)
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x80000); uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        try: uc.emu_start(tab[key], END, count=100000)
        except UcError as e: print("ERR", key, s["id"], hex(uc.reg_read(UC_ARM64_REG_PC)), [hex(uc.reg_read(UC_ARM64_REG_X0+i)) for i in range(29)], log); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == END, (key, s['id'], hex(uc.reg_read(UC_ARM64_REG_PC)))
        log.append('END tris=%d %s' % (struct.unpack('<i', uc.mem_read(CTX + 0x50, 4))[0], state()))
        print('%d %s | %s' % (key, s['id'], ' '.join(log)), file=out)
