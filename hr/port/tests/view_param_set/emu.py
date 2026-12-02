# Runs the engine's model_view_param_set 0x80c55150..0x80c55394 under unicorn on random units and writes the cases with
# the engine's results for host_libs.cpp: 0..4 views, 0..5 shape items (null ones; items of another unit), slots 0..7,
# values equal to the stored one, 0 or random; the three inlined getters the defaults or stubs (the same results); the
# tail call +0x2e0 a stub logging its arguments. Usage (repository root):
#   work/venv/bin/python -I hr/port/tests/view_param_set/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B, LO, HI = 0x80000000, 0x80c55150, 0x80c55398
img = bytearray(open(IMG, 'rb').read())
for a in range(LO, HI, 4):
    if struct.unpack_from('<I', img, a - B)[0] in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)
DEF = [struct.unpack_from('<Q', img, g - B)[0] for g in (0x84ca30f8, 0x84ca3100, 0x84ca3018)]
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x10000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
S_COUNT, S_GET, S_VIEWS, S_TAIL, RET = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30, STUB + 0x800
NU, NI, NV = 2, 5, 4
def unit(k): return OBJ + 0x400 * k
def vt(k): return OBJ + 0x1000 + 0x400 * k
def tab(k): return OBJ + 0x2000 + 0x400 * k
def item(k): return OBJ + 0x3000 + 0x100 * k
ARR = OBJ + 0x3800
st, reached = {}, set()
def hook(uc, a, sz, ud):
    if LO <= a < HI: reached.add(a); return
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2, UC_ARM64_REG_X3)]
    r = x[0]
    if a == S_COUNT: r = st['items']
    elif a == S_GET: r = struct.unpack('<Q', uc.mem_read(ARR + 8 * (x[1] & 0xffffffff), 8))[0]
    elif a == S_VIEWS: r = st['views'][(x[0] - OBJ) // 0x400]
    elif a == S_TAIL: st['tail'].append((x[1] & 0xffffffff, x[2], x[3] & 0xffffffff))
    elif a == RET: return
    uc.reg_write(UC_ARM64_REG_X0, r)
    # (a stub may clobber every caller-saved register)
    for q in range(1, 18): uc.reg_write(UC_ARM64_REG_X0 + q, 0xdead0000 + q)
uc.hook_add(UC_HOOK_CODE, hook, begin=LO, end=HI)
uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x100)

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    for _ in range(n):
        items = rng.randrange(0, NI + 1)
        views = [rng.randrange(0, NV + 1) for _ in range(NU)]
        st.update(items=items, views=views, tail=[])
        tables = [bytearray(rng.getrandbits(8) for _ in range(0x400)) for _ in range(NU)]
        slot, view = rng.randrange(8), rng.randrange(NV)
        stored = struct.unpack_from('<Q', tables[0], 0x100 * view + 0xb8 + 8 * slot)[0]
        if rng.random() < 0.2: stored = 0; struct.pack_into('<Q', tables[0], 0x100 * view + 0xb8 + 8 * slot, 0)
        value = rng.choice([stored, 0, rng.getrandbits(64), rng.getrandbits(64)])
        owners = [rng.choice([-1, 0, 0, 0, 1]) for _ in range(NI)]
        masks = [rng.getrandbits(32) for _ in range(NI)]
        uc.mem_write(OBJ, bytes(0x4000))
        for k in range(NU):
            fns = [DEF[j] if rng.random() < 0.6 else s for j, s in enumerate((S_COUNT, S_GET, S_VIEWS))]
            uc.mem_write(vt(k) + 0x1e8, struct.pack('<QQ', fns[0], fns[1])); uc.mem_write(vt(k) + 0x228, struct.pack('<Q', fns[2]))
            uc.mem_write(vt(k) + 0x2e0, struct.pack('<Q', S_TAIL))
            uc.mem_write(unit(k), struct.pack('<Q', vt(k))); uc.mem_write(unit(k) + 0x40, struct.pack('<Q', tab(k)))
            uc.mem_write(unit(k) + 0xf0, struct.pack('<BBBBH', views[k], 0, 0, 0, items)); uc.mem_write(unit(k) + 0x158, struct.pack('<Q', ARR))
            uc.mem_write(tab(k), bytes(tables[k]))
        for k in range(NI):
            uc.mem_write(ARR + 8 * k, struct.pack('<Q', item(k) if owners[k] >= 0 else 0))
            uc.mem_write(item(k) + 8, struct.pack('<Q', unit(max(owners[k], 0)))); uc.mem_write(item(k) + 0x14, struct.pack('<I', masks[k]))
        for r, v in ((UC_ARM64_REG_X0, unit(0)), (UC_ARM64_REG_X1, slot), (UC_ARM64_REG_X2, value), (UC_ARM64_REG_X3, view),
                     (UC_ARM64_REG_SP, STK + 0x8000), (UC_ARM64_REG_X30, RET)): uc.reg_write(r, v)
        uc.ctl_flush_tb()
        uc.emu_start(LO, RET, count=100000)
        assert uc.reg_read(UC_ARM64_REG_PC) == RET, hex(uc.reg_read(UC_ARM64_REG_PC))
        assert len(st['tail']) <= 1
        t = st['tail'][0] if st['tail'] else (0, 0, 0)
        out.write(struct.pack('<iiiiiQ', items, views[0], views[1], slot, view, value) + bytes(tables[0]) + bytes(tables[1]))
        out.write(struct.pack('<%di%dI' % (NI, NI), *owners, *masks))
        out.write(bytes(uc.mem_read(tab(0), 0x400)) + bytes(uc.mem_read(tab(1), 0x400)))
        for k in range(NI): out.write(uc.mem_read(item(k) + 0x14, 4))
        out.write(struct.pack('<IIQI', len(st['tail']), *t))
    out.close()
    missed = [hex(x) for x in range(LO, HI, 4) if x not in reached]
    print(f'coverage: {(HI - LO) // 4 - len(missed)} / {(HI - LO) // 4}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
