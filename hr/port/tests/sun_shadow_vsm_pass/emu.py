# Runs the engine's f_835688b0 (the sun shadow's VSM pass, whole) under unicorn on random targets T, depth arrays,
# program sets (variation counts 0..6, slot words -1 or not, the +0x14 sync word 0 / small / 0x80000000), viewport
# modes (0..7, -1), sizes (including 0 and negative) and layer counts, and writes each case with the engine's call log
# for host_libs.cpp. pacibsp / retab patched to nop / ret; every callee patched to ret and logged in Python (libc_memset /
# libc_memcpy done there); the target view's vfunc +0x10 (0x8026fc30) and the NVN procs (nvnBufferGetAddress,
# nvnCommandBufferDrawElements through their pfn words) logged the same way; [g_84ca2dd8]'s word 0 (the DrawElements
# form); the view's apply stub clears its dirty word so the port's dirty bits show. uc.ctl_flush_tb() before each run; each run must stop at the return address.
# Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/sun_shadow_vsm_pass/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
FN, FN_RETAB = 0x835688b0, 0x83568cfc
LAYERS, ENSURE, VIEW, ALLOC, FREE = 0x806546a0, 0x8353fd20, 0x809e8270, 0x8005ed00, 0x802737a0
STATE_DEF, STATE_BLEND, VPORT = 0x802a2bf0, 0x802a2fc0, 0x802a46e0
GEO1, GEO2 = 0x809f1180, 0x809f0a20
BIND, LOADP, UNIF, COMMIT, TEXB = 0x802a1760, 0x80654d70, 0x809f0b30, 0x809f1170, 0x802a67c0
SETFB, ENDFB, BARRIER, FINISH = 0x809ebaf0, 0x802801f0, 0x809ebc00, 0x83567f70
MEMSET, MEMCPY = 0x83c62360, 0x83c62370
QUIET = (0x80ec8de0, 0x8093c780, 0x8093d1f0, 0x8093c520, 0x8093c5d0, 0x80654690)
TV_APPLY = 0x8026fc30
SYNC_SITES = (0x835695ac, 0x835695d4, 0x835695fc, 0x83569624, 0x8356964c)   # B46 B49 B52 B55 B58

img = bytearray(open(IMG, 'rb').read())
struct.pack_into('<I', img, FN - B, 0xd503201f)
struct.pack_into('<I', img, FN_RETAB - B, 0xd65f03c0)
CALLEES = (LAYERS, ENSURE, VIEW, ALLOC, FREE, STATE_DEF, STATE_BLEND, VPORT, GEO1, GEO2, BIND, LOADP, UNIF, COMMIT,
           TEXB, SETFB, ENDFB, BARRIER, FINISH, MEMSET, MEMCPY, TV_APPLY) + QUIET
for a in CALLEES: struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ, STK, RET, STUB = 0x100000, 0x400000, 0x500000, 0x510000
uc.mem_map(OBJ, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(RET, 0x1000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_GETADDR, S_DRAW = STUB, STUB + 0x10
T, HOLDER, CMD, DEPTH, VSM, TEMP = OBJ, OBJ + 0x1000, OBJ + 0x1200, OBJ + 0x1400, OBJ + 0x1600, OBJ + 0x1800
SHH, ARR, PROG125, PSET, PROGS, SLOTS, QUAD, GEO = (OBJ + 0x2000, OBJ + 0x2100, OBJ + 0x2600, OBJ + 0x2800,
                                                  OBJ + 0x3000, OBJ + 0x5000, OBJ + 0x6000, OBJ + 0x7000)
TAG = {DEPTH: 1, VSM: 2, TEMP: 3}
NPROG = 7                                   # base + 6 variations
SP = STK + 0x8000
FSP, FB = SP - 0x4d0, SP - 0xf0            # the function's sp after its frame; the framebuffer object x29-0x90

def u32(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]
def u64(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def w64(a, v): uc.mem_write(a, struct.pack('<Q', v))
def w32(a, v): uc.mem_write(a, struct.pack('<I', v & 0xffffffff))
def cstr(a): return bytes(uc.mem_read(a, 16)).split(b'\0')[0]

def prog_id(a):
    if (a - PROGS) % 0x170 == 0 and 0 <= (a - PROGS) // 0x170 < NPROG: return (a - PROGS) // 0x170
    return 0xff

st = {}
def log(*e): st['log'].append(e)

def desc(a):
    name = {b'vsm': 1, b'vsm_temp': 2}.get(cstr(u64(a)), 0)
    return (name,) + struct.unpack('<IIiiiIQIII', uc.mem_read(a + 8, 0x2c))

def hook(uc, a, sz, ud):
    x = [uc.reg_read(UC_ARM64_REG_X0 + i) for i in range(5)]
    r = None
    if a == LAYERS: assert x[0] == DEPTH; log('L'); r = st['needed'] & 0xffffffff
    elif a == ENSURE:
        assert x[0] == T + 0x2e0 and x[1] == HOLDER
        log('E', x[2] & 0xff, *desc(x[3])); w64(T + 0x2e0, VSM)
    elif a == VIEW: assert x[0] == T + 0x2e8; log('V', TAG.get(x[1], 0))
    elif a == ALLOC:
        assert x[0] == st['dta'] and x[1] == HOLDER
        log('A', x[3] & 0xffffffff, *desc(x[2])); r = st['temp']
    elif a == FREE: assert x[0] == st['dta']; log('Q', TAG.get(x[1], 0) if x[1] else 0)
    elif a == STATE_BLEND:
        assert x[1] == HOLDER
        assert struct.unpack('<H', uc.mem_read(x[0], 2))[0] == 0 and u32(x[0] + 4) & 1 == 0 and u32(x[0] + 0x1c) & 0xf == 3
        log('S')
    elif a == VPORT:
        assert x[0] == FSP + 0x38 and x[1] == HOLDER and x[2] == FB
        log('P', *struct.unpack('<4IIII', uc.mem_read(x[0] + 8, 0x1c)), *struct.unpack('<6I', uc.mem_read(x[2] + 8, 0x18)))
    elif a == GEO1: assert x[0] == GEO + 0x12c8 and x[1] == HOLDER; log('G1')
    elif a == GEO2: assert x[0] == GEO + 0x12c8 and x[1] == HOLDER; log('G2')
    elif a == BIND: assert x[1] == HOLDER; log('B', prog_id(x[0]))
    elif a in SYNC_SITES: log('Y', prog_id(uc.reg_read(UC_ARM64_REG_X23)))
    elif a == UNIF:
        assert x[1] == HOLDER
        p = st['cur']
        slot = (x[0] - (SLOTS + 0x40 * p)) // 16
        n = x[2] & 0xffffffff
        log('U', p, slot, n, *struct.unpack('<%dI' % n, uc.mem_read(x[3], 4 * n)))
    elif a == COMMIT: assert x[1] == HOLDER; log('C', prog_id(x[0]))
    elif a == TEXB:
        assert x[1] == HOLDER and x[2] == 0
        log('T', prog_id(x[0]), TAG.get(u64(x[3]), 0), *uc.mem_read(x[3] + 0xdc, 3))
    elif a == TV_APPLY:
        log('R', TAG.get(u64(x[0] + 8), 0), u32(x[0] + 0xd8), struct.unpack('<H', uc.mem_read(x[0] + 0xdc, 2))[0],
            uc.mem_read(x[0] + 0xde, 1)[0])
        w32(x[0] + 0xd8, 0)                                              # applied: the dirty bits consumed
    elif a == SETFB:
        assert x[1] == HOLDER and x[3] & 0xffffffff == 1 and x[2] == FSP + 0x38 and x[0] == FB
        assert u64(x[0] + 0x20) == FSP + 0x2d8 and u64(x[0] + 0x60) == 0
        log('F', *struct.unpack('<6I', uc.mem_read(x[0] + 8, 0x18)), *struct.unpack('<4IIII', uc.mem_read(x[2] + 8, 0x1c)))
    elif a == S_GETADDR: assert x[0] == QUAD + 0x4e0; r = 0x1234567890
    elif a == S_DRAW:
        assert x[0] == CMD and uc.mem_read(CMD + 0x10, 1)[0] == 1
        log('D', x[1] & 0xffffffff, x[2] & 0xffffffff, x[3] & 0xffffffff, x[4])
        uc.mem_write(CMD + 0x10, b'\0')
    elif a == ENDFB: assert x[0] == FB and x[1] == HOLDER; log('X')
    elif a == BARRIER: assert x[1] == HOLDER; log('Z', TAG.get(x[0], 0), u64(x[2]))
    elif a == FINISH: assert x[0] == T; log('W')
    elif a == MEMSET: uc.mem_write(x[0], bytes([x[1] & 0xff]) * x[2])
    elif a == MEMCPY: uc.mem_write(x[0], bytes(uc.mem_read(x[1], x[2])))
    if a == BIND: st['cur'] = prog_id(x[0])
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r)
for a in CALLEES + SYNC_SITES + (S_GETADDR, S_DRAW):
    uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 2000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    dta = u64(0x84ea1b80)
    for _ in range(n):
        uc.ctl_flush_tb()
        uc.mem_write(OBJ, bytes(0x8000)); uc.mem_write(STK, bytes(0x10000))
        # the globals
        w64(0x84ea1dc0, SHH); w64(SHH + 0x10, ARR); w64(ARR + 0x3e8, PROG125); w64(PROG125 + 8, PSET)
        count = rng.choice([5, 5, 5, rng.randrange(0, 7)])
        w64(PSET + 0x10, PROGS); w32(PSET + 0x18, count); w64(PSET + 0x20, PROGS + 0x170)
        progs = []
        for p in range(NPROG):
            a = PROGS + 0x170 * p
            sync = rng.choice([0, 0, 0, 0, 1, 7, 0x80000000])
            ucount = rng.choice([2, 2, 2, 1, 0, 3])
            locs = [rng.choice([rng.randrange(0, 16), rng.randrange(0, 16), -1]) for _ in range(4)]
            w32(a + 0x14, sync); w32(a + 0x38, ucount); w64(a + 0x40, SLOTS + 0x40 * p)
            for s, l in enumerate(locs): w32(SLOTS + 0x40 * p + 16 * s, l)
            progs.append((sync, ucount, locs))
        mode = rng.choice([0, 0, 0, 1, 2, 3, 4, 5, 6, 7, 0xffffffff])
        w32(0x84e9f6b8, mode)
        w32(0x85ff20a8, 0)
        w64(0x84ea1bc8, GEO)
        quad = rng.choice([6, 6, 4, 0])
        w64(0x84ea1b98, QUAD); w32(QUAD + 0x4d8, quad); w32(QUAD + 0x4b4, 5); w32(QUAD + 0x4b0, 2)
        w64(0x84d674a8, S_GETADDR); w64(0x84d67d50, S_DRAW)
        w64(HOLDER + 0xd8, CMD)
        for o in (DEPTH, VSM, TEMP):
            uc.mem_write(o, bytes(rng.getrandbits(8) for _ in range(0xc0)))
            w64(o, o)                                                    # +0: the tag the views copy
        dlayers = rng.choice([0, 1, 2, 3, 4, rng.randrange(0, 0x10000)]) if rng.random() < 0.1 else rng.choice([0, 1, 2, 3, 4])
        dtype = rng.choice([4, 4, 1, 3, 6])
        uc.mem_write(DEPTH + 0x44, struct.pack('<H', dlayers)); uc.mem_write(DEPTH + 0x4a, struct.pack('<H', dtype))
        needed = rng.choice([0, 1, 2, 3, 4, -1, -5])
        if dlayers > 6: needed = rng.choice([0, 1])
        nlayers = max(needed, dlayers)
        if nlayers > 6: dlayers = 4; nlayers = max(needed, 4); uc.mem_write(DEPTH + 0x44, struct.pack('<H', dlayers))
        w = rng.choice([rng.randrange(1, 4096), rng.randrange(1, 4096), 0, -rng.randrange(1, 100)])
        h = rng.choice([rng.randrange(1, 4096), rng.randrange(1, 4096), 0, -rng.randrange(1, 100)])
        uc.mem_write(T, bytes(rng.getrandbits(8) for _ in range(0x760)))
        w64(T + 0x1e0, DEPTH); w32(T + 0x70, w); w32(T + 0x90, h)
        b110 = rng.choice([0, 1, rng.getrandbits(8)])
        uc.mem_write(T + 0x110, bytes([b110]))
        b750 = rng.getrandbits(8)
        uc.mem_write(T + 0x750, bytes([b750]))
        temp = rng.choice([TEMP, TEMP, TEMP, 0]) if nlayers <= 0 else TEMP     # the layers read the temporary
        st.update(log=[], needed=needed, temp=temp, dta=dta, cur=0xff)
        for r_, val in ((UC_ARM64_REG_X0, T), (UC_ARM64_REG_X1, HOLDER), (UC_ARM64_REG_SP, SP),
                        (UC_ARM64_REG_X30, RET)):
            uc.reg_write(r_, val)
        try: uc.emu_start(FN, RET, count=2000000)
        except UcError: print(hex(uc.reg_read(UC_ARM64_REG_PC)), [hex(uc.reg_read(UC_ARM64_REG_X0 + i)) for i in range(29)], st['log'][-3:]); raise
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        out.write(struct.pack('<IiHHiiBBIQI', count, needed, dlayers, dtype, w, h, b110, b750, mode,
                              temp and 3, quad))
        for sync, ucount, locs in progs: out.write(struct.pack('<II4i', sync, ucount, *locs))
        out.write(struct.pack('<QBQ', u64(T + 0x1d8) - T, uc.mem_read(T + 0x750, 1)[0], u64(T + 0x2e0)))
        out.write(struct.pack('<I', len(st['log'])))
        for e in st['log']:
            vals = [ord(e[0][0]) | (int(e[0][1:]) << 8 if len(e[0]) > 1 else 0)] + [v & 0xffffffffffffffff for v in e[1:]]
            out.write(struct.pack('<I', len(vals)) + struct.pack('<%dQ' % len(vals), *vals))

main()
