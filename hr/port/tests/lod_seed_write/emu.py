# Runs the engine's shape_block_lod_seed_write 0x800a9540 (the LOD / seed rows of the shape uniform blocks) under
# unicorn with its real callees (byml_iter_size 0x80cc1f90, byml_try_get_int 0x805ce4c0, gfx_buffer_map 0x800a8df0,
# gfx_buffer_flush_cached 0x800a9510, f_80021a00) and writes the cases with the engine's results for host_libs.cpp.
# Stubs: libc_strcmp 0x83c61ef0 (in Python, C semantics), os_get_tls_value 0x83c61cf0 (a constant thread value), the
# NVN buffer map / flush procs (logging; the map returns the buffer's own 0x200-byte region), the unit's shape count
# vfunc (+0x1e8, when not the image's model_shape_item_count: returns the case's count). pacibsp / autibsp / retab
# patched over the function and its callees.
# Inputs: lists of 0..3 entries; per entry an instance (hash, sphere radius, scale, dirty word, ring state and index),
# its placement (bounds record absent, all zero or random; row 5 words; a BYML dictionary of the GameModelController_*
# floats and the WaterFogType int, keys present or absent, or a non-dictionary iterator) and its controller, which
# resolves the model unit or not (the gates of 0x800a967c..0x800a9778: the controller's object, its ready byte, the
# resource state 0xe vs 7, the ready bit 16 of +0x3c). The unit (shared by the entries that resolve it): the instance
# set or not (instance rows vs the unit's shapes), the info's water fog flag, the shape count (default or the vfunc's,
# negative included), its ring state, four shapes with copy counts 0..3, per-view slots and view strides.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/lod_seed_write/emu.py <cases.bin> [n] [seed]
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

B = 0x80000000
img = bytearray(open('work/re/oot/export/image.bin', 'rb').read())
for lo, hi in ((0x800a9540, 0x800ac070), (0x80cc1f90, 0x80cc2100), (0x805ce4c0, 0x805ce640), (0x800a8df0, 0x800a8f00),
               (0x800a9510, 0x800a9540), (0x80021a00, 0x80021a10)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff):
            struct.pack_into('<I', img, a - B, 0xd503201f)
        elif w == 0xd65f0fff:
            struct.pack_into('<I', img, a - B, 0xd65f03c0)
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
D, STK, STUB = 0x10000000, 0x20000000, 0x30000000
END = STUB + 0x800
uc.mem_map(D, 0x100000)
uc.mem_map(STK, 0x10000)
uc.mem_map(STUB, 0x1000)
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
uc.reg_write(UC_ARM64_REG_CPACR_EL1, 3 << 20)
S_MAP, S_INV, S_FLUSH, S_COUNT = STUB, STUB + 0x10, STUB + 0x20, STUB + 0x30
STRCMP, TLS = 0x83c61ef0, 0x83c61cf0
uc.mem_write(0x84d674a0, struct.pack('<Q', S_MAP))
uc.mem_write(0x84d674b8, struct.pack('<Q', S_INV))
uc.mem_write(0x84d674b0, struct.pack('<Q', S_FLUSH))
ENTRY = 0x800a9540
DEFAULT_COUNT = 0x80517330     # [g_84ca30f8]: model_shape_item_count
RING_DEFAULT = 0x8002a580      # [g_84cb56e0]: the ring buffer's default block alignment function
THREAD_GLOBAL, TLS_GLOBAL, MEMBER_GLOBAL = 0x84ea2fe0, 0x84e9f668, 0x84ea25f0
TLS_VALUE = 0x5000

# Memory
LIST, ENTRIES, MT, TABLE, THREAD, TLSOBJ = D, D + 0x100, D + 0x200, D + 0x300, D + 0x400, D + 0x500
RBVT, UVT = D + 0x600, D + 0x800
UNIT, UINFO_HOLDER, UINFO, ITEMS, UDIRTY = D + 0xa00, D + 0xd00, D + 0xe00, D + 0x1000, D + 0x1200
SLOTS = D + 0x2000             # 4 items x 16 slot records of 0x48
PER_ENTRY = D + 0x4000         # 0x1000 each: instance, ring buffer, placement, bounds, controller, BYML
IRING = D + 0x10000            # the instances' ring blocks: 0x2000 each
UREG = IRING + 3 * 0x2000      # the unit slots' mapped regions: 0x200 each, 64 (right after the ring blocks)
NE, NI, NS, RSZ, IRSZ = 3, 4, 16, 0x200, 0x2000
NVN0 = 0x1000

log = []


def cstr(a):
    s = bytearray()
    while True:
        c = uc.mem_read(a + len(s), 1)[0]
        if c == 0:
            return bytes(s)
        s.append(c)


count_value = [0]


def hook(uc, addr, size, ud):
    x = [uc.reg_read(r) for r in (UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2)]
    if addr == S_MAP:
        log.append((0, x[0], 0, 0))
        uc.reg_write(UC_ARM64_REG_X0, UREG + RSZ * (x[0] - NVN0))
    elif addr == S_INV:
        log.append((1, x[0], x[1], x[2]))
    elif addr == S_FLUSH:
        log.append((2, x[0], x[1], x[2]))
    elif addr == S_COUNT:
        uc.reg_write(UC_ARM64_REG_X0, count_value[0] & 0xffffffffffffffff)
    elif addr == TLS:
        uc.reg_write(UC_ARM64_REG_X0, TLS_VALUE)
    elif addr == STRCMP:
        a, b = cstr(x[0]), cstr(x[1])
        r = 0
        for i in range(max(len(a), len(b)) + 1):
            ca = a[i] if i < len(a) else 0
            cb = b[i] if i < len(b) else 0
            if ca != cb:
                r = ca - cb
                break
        uc.reg_write(UC_ARM64_REG_X0, r & 0xffffffffffffffff)
    else:
        return
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))


uc.hook_add(UC_HOOK_CODE, hook, begin=STUB, end=STUB + 0x40)
uc.hook_add(UC_HOOK_CODE, hook, begin=TLS, end=TLS)
uc.hook_add(UC_HOOK_CODE, hook, begin=STRCMP, end=STRCMP)

KEYS = ['GameModelController_GeneralInstanceParam0', 'GameModelController_GeneralInstanceParam1',
        'GameModelController_GeneralInstanceParam2', 'GameModelController_GeneralInstanceParam3',
        'GameModelController_LodStartDistCoef', 'GameModelController_LodMaxLevelDistScale', 'WaterFogType']
OTHER = ['A', 'GameModelController', 'GameModelController_Lod', 'Water', 'WaterFogType2', 'zz']


NWORDS = (NE * IRSZ + NI * NS * RSZ) // 4


def pattern(salt):
    """The blocks' contents before the run: the instance ring blocks, then the unit slots' regions (host_libs.cpp
    builds the same words)."""
    return struct.pack('<%dI' % NWORDS, *[(i * 0x9e3779b1 + salt) & 0xffffffff for i in range(NWORDS)])


def fl(rng):
    k = rng.random()
    if k < 0.15:
        return rng.choice([0.0, -0.0, 1.0, -1.0, 0.5])
    return rng.uniform(-100.0, 100.0)


def f32(v):
    return struct.unpack('<f', struct.pack('<f', v))[0]


def build_byml(rng, base):
    """A little-endian BYML at base: header, key table, one dictionary. Returns (bytes, node, type, values)."""
    values = {}
    f = bytearray(0x800)
    f[0:2] = b'YB'
    present = [k for k in KEYS if rng.random() < 0.6] + [k for k in OTHER if rng.random() < 0.3]
    keys = sorted(set(present), key=lambda s: s.encode())
    kt = 0x40
    struct.pack_into('<I', f, kt, len(keys) << 8 | 0xc2)
    pos = 0x200
    offs = []
    for k in keys:
        offs.append(pos)
        b = k.encode() + b'\0'
        f[kt + pos: kt + pos + len(b)] = b
        pos += len(b)
    offs.append(pos)
    for i, o in enumerate(offs):
        struct.pack_into('<I', f, kt + 4 + 4 * i, o)
    struct.pack_into('<I', f, 4, kt)
    node = 0x100
    struct.pack_into('<I', f, node, len(keys) << 8 | 0xc1)
    for i, k in enumerate(keys):
        if k == 'WaterFogType':
            t = rng.choice([0xd1, 0xd1, 0xd2])
            v = rng.choice([0, 1, 2, 7, -3, rng.randrange(-100, 100)]) & 0xffffffff
        else:
            t = rng.choice([0xd2, 0xd2, 0xd2, 0xd1])
            v = struct.unpack('<I', struct.pack('<f', fl(rng)))[0] if t == 0xd2 else rng.getrandbits(32)
        struct.pack_into('<II', f, node + 4 + 8 * i, t << 24 | i, v)
        values[k] = (t, v)
    typ = rng.choice([0xc1] * 8 + [0xc0, 0x00, 0xd1])
    return bytes(f), node, typ, values


def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 3000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    paths = {'instance': 0, 'unit': 0, 'no unit': 0, 'fog': 0}
    for _ in range(n):
        uc.mem_write(D, bytes(0x30000))
        salt = rng.getrandbits(32)
        before = pattern(salt)
        uc.mem_write(IRING, before)
        # the member table: entry i at +0xc i, its offset at +4 (entries 2: the seed, 14: the rows)
        off2 = rng.randrange(0, 0x1fc, 4)
        off14 = rng.randrange(0, 0x180, 4)
        uc.mem_write(MEMBER_GLOBAL, struct.pack('<Q', MT))
        uc.mem_write(MT + 0xa0, struct.pack('<Q', MT + 0x80))
        uc.mem_write(MT + 0x80, struct.pack('<Q', TABLE))
        uc.mem_write(TABLE + 0x1c, struct.pack('<I', off2))
        uc.mem_write(TABLE + 0xac, struct.pack('<I', off14))
        # the thread range the controller gate checks
        uc.mem_write(THREAD_GLOBAL, struct.pack('<Q', THREAD))
        uc.mem_write(THREAD + 0x98, struct.pack('<QQ', TLS_VALUE - 0x100, TLS_VALUE + 0x100))
        uc.mem_write(TLS_GLOBAL, struct.pack('<Q', TLSOBJ))
        uc.mem_write(RBVT + 0x28, struct.pack('<Q', RING_DEFAULT))
        # the unit
        default_count = rng.random() < 0.7
        count = rng.choice([0, 1, 2, 3, 4, 4, -1])
        count_value[0] = count
        shape_count = rng.randrange(0, NI + 1)
        uring = rng.getrandbits(16)
        instance_set = rng.random() < 0.4
        info_flags = rng.getrandbits(32)
        uc.mem_write(UVT + 0x1e8, struct.pack('<Q', DEFAULT_COUNT if default_count else S_COUNT))
        uc.mem_write(UNIT, struct.pack('<Q', UVT))
        uc.mem_write(UNIT + 0x14, struct.pack('<H', uring))
        uc.mem_write(UNIT + 0x48, struct.pack('<Q', 1 if instance_set else 0))
        uc.mem_write(UNIT + 0x78, struct.pack('<Q', UINFO_HOLDER))
        uc.mem_write(UINFO_HOLDER + 0x18, struct.pack('<Q', UINFO))
        uc.mem_write(UINFO + 0x88, struct.pack('<I', info_flags))
        info_before = struct.pack('<ff', fl(rng), fl(rng))
        uc.mem_write(UINFO + 0x40, info_before)
        uc.mem_write(UNIT + 0xf4, struct.pack('<H', shape_count))
        uc.mem_write(UNIT + 0x100, struct.pack('<Q', ITEMS))
        uc.mem_write(UNIT + 0x160, struct.pack('<Q', UDIRTY))
        items = []
        for s in range(NI):
            cc, pv, vs = rng.randrange(4), rng.choice([0, 1, rng.randrange(256)]), rng.randrange(4)
            sflags = [rng.choice([0, 2, rng.randrange(256)]) for _ in range(NS)]
            items.append((cc, pv, vs, sflags))
            uc.mem_write(ITEMS + 0x70 * s + 0x0c, bytes([cc, pv, 0, vs]))
            uc.mem_write(ITEMS + 0x70 * s + 0x20, struct.pack('<Q', SLOTS + 0x48 * NS * s))
            for k in range(NS):
                uc.mem_write(SLOTS + 0x48 * (NS * s + k), bytes([0, sflags[k]]) + bytes(6) +
                             struct.pack('<Q', NVN0 + NS * s + k))
        udirty = [rng.getrandbits(64) for _ in range(NI)]
        for s in range(NI):
            uc.mem_write(UDIRTY + 0x10 * s, struct.pack('<Q', udirty[s]))
        # the entries
        ne = rng.choice([0, 1, 1, 2, 3])
        uc.mem_write(LIST, struct.pack('<iIQ', ne, 0, ENTRIES))
        ents = []
        for e in range(ne):
            base = PER_ENTRY + 0x1000 * e
            INST, RB, PL, XB, BND, CTL, CTL0, CR, COBJ, BY = (base, base + 0xa0, base + 0x100, base + 0x200,
                                                            base + 0x280, base + 0x380, base + 0x3c0, base + 0x400,
                                                            base + 0x480, base + 0x800)
            word18 = rng.getrandbits(32)
            uc.mem_write(ENTRIES + 0x20 * e + 8, struct.pack('<Q', INST))
            uc.mem_write(ENTRIES + 0x20 * e + 0x18, struct.pack('<I', word18))
            ihash = rng.getrandbits(32)
            radius = fl(rng)
            scale = [fl(rng) for _ in range(3)]
            if rng.random() < 0.2:
                scale[rng.randrange(3)] = scale[rng.randrange(3)]
            idirty = rng.getrandbits(64)
            iring = rng.getrandbits(16)
            iindex = rng.randrange(4)
            iflags = rng.getrandbits(16)
            block = rng.choice([0x100, 0x180, 0x200, 0x1c0])
            uc.mem_write(INST + 0x10, struct.pack('<QQ', RB, PL))
            uc.mem_write(INST + 0x28, struct.pack('<Q', INST + 0x40))
            uc.mem_write(INST + 0x4c, struct.pack('<f', radius))
            uc.mem_write(INST + 0x60, struct.pack('<3f', *scale))
            uc.mem_write(INST + 0x78, struct.pack('<Q', idirty))
            uc.mem_write(INST + 0x84, struct.pack('<HHH', iindex, iflags, iring))
            uc.mem_write(RB, struct.pack('<Q', RBVT))
            uc.mem_write(RB + 0x18, struct.pack('<Q', IRING + IRSZ * e))
            uc.mem_write(RB + 0x40, struct.pack('<I', block))
            pflags = rng.getrandbits(32)
            row5 = [rng.getrandbits(32) for _ in range(3)]
            uc.mem_write(PL + 8, struct.pack('<I', ihash))
            uc.mem_write(PL + 0x14, struct.pack('<I3I', pflags, *row5))
            k = rng.random()
            has_bounds = k >= 0.2
            bounds = [0.0] * 6 if k < 0.4 else [fl(rng) for _ in range(6)]
            if k >= 0.4 and rng.random() < 0.3:
                bounds[rng.randrange(6)] = 0.0
            uc.mem_write(PL + 0x58, struct.pack('<Q', XB))
            uc.mem_write(XB + 0xc8, struct.pack('<Q', BND if has_bounds else 0))
            uc.mem_write(BND + 0xbc, struct.pack('<6f', *bounds))
            f, node, typ, values = build_byml(rng, BY)
            uc.mem_write(BY, f)
            uc.mem_write(PL + 0xb0, struct.pack('<QII', BY, node, typ))
            # the controller: which gate holds (0 resolves the unit)
            gate = rng.choice([0, 0, 0, 0, 1, 2, 3, 4, 5])
            uc.mem_write(PL + 0x68, struct.pack('<Q', CTL))
            uc.mem_write(CTL, struct.pack('<QQ', 0 if gate == 1 else CTL0, CR))
            uc.mem_write(CTL0 + 0xa0, struct.pack('<Q', CTL0 + 0x30))
            uc.mem_write(CTL0 + 0x30, bytes([0 if gate == 2 else 1]))
            uc.mem_write(CTL + 0x3c, struct.pack('<I', (0 if gate == 3 else 0x10000) | rng.getrandbits(16)))
            uc.mem_write(CR, struct.pack('<QB', UNIT, 0x0a))
            uc.mem_write(CR + 0x10, struct.pack('<QIIQ', COBJ, 0, 0, 0))
            uc.mem_write(COBJ + 0x10, struct.pack('<I', 7 if gate == 4 else 8 if gate == 5 else 0xe))
            uc.mem_write(COBJ + 0xdb, bytes([0]))
            # what the BYML lookups give: a float key of type float, else 1.0; WaterFogType an int, else 0
            def fval(key):
                t, v = values.get(key, (0, 0))
                return v if typ in (0xc1,) and t == 0xd2 else 0x3f800000
            gip = [fval(KEYS[i]) for i in range(4)]
            start, maxscale = fval(KEYS[4]), fval(KEYS[5])
            t, v = values.get('WaterFogType', (0, 0))
            fog = v if typ == 0xc1 and t == 0xd1 else 0
            ents.append(dict(word18=word18, ihash=ihash, radius=radius, scale=scale, idirty=idirty, iring=iring,
                             iindex=iindex, iflags=iflags, block=block, pflags=pflags, row5=row5,
                             has_bounds=has_bounds, bounds=bounds, gip=gip, start=start, maxscale=maxscale, fog=fog,
                             unit=gate == 0, INST=INST, PL=PL))
            if gate != 0:
                paths['no unit'] += 1
            elif instance_set:
                paths['instance'] += 1
            else:
                paths['unit'] += 1
            if gate == 0 and info_flags >> 18 & 1 and 'WaterFogType' in values:
                paths['fog'] += 1
        log.clear()
        uc.reg_write(UC_ARM64_REG_SP, STK + 0x8000)
        uc.reg_write(UC_ARM64_REG_X0, LIST)
        uc.reg_write(UC_ARM64_REG_X30, END)
        uc.ctl_flush_tb()
        uc.emu_start(ENTRY, END, count=2000000)
        assert uc.reg_read(UC_ARM64_REG_PC) == END, hex(uc.reg_read(UC_ARM64_REG_PC))
        # File, per case: the inputs in host_libs.cpp's order, then the results
        out.write(struct.pack('<II', off2, off14))
        out.write(struct.pack('<BiHHBI', default_count, count, shape_count, uring, instance_set, info_flags))
        out.write(info_before)
        for cc, pv, vs, sflags in items:
            out.write(bytes([cc, pv, vs]) + bytes(sflags))
        out.write(struct.pack('<4Q', *udirty))
        out.write(struct.pack('<i', ne))
        for en in ents:
            out.write(struct.pack('<IIf3fQHHHI', en['word18'], en['ihash'], en['radius'], *en['scale'], en['idirty'],
                                  en['iindex'], en['iflags'], en['iring'], en['block']))
            out.write(struct.pack('<I3IB6f4IIIIB', en['pflags'], *en['row5'], en['has_bounds'], *en['bounds'],
                                  *en['gip'], en['start'], en['maxscale'], en['fog'], en['unit']))
        out.write(struct.pack('<I', salt))
        # results: the block words that changed (index, value), then the objects' words
        after = struct.unpack('<%dI' % NWORDS, bytes(uc.mem_read(IRING, NWORDS * 4)))
        old = struct.unpack('<%dI' % NWORDS, before)
        changed = [(i, w) for i, (w, o) in enumerate(zip(after, old)) if w != o]
        out.write(struct.pack('<I', len(changed)))
        for i, w in changed:
            out.write(struct.pack('<II', i, w))
        out.write(bytes(uc.mem_read(UNIT + 0x14, 2)) + bytes(uc.mem_read(UINFO + 0x40, 8)))
        for s in range(NI):
            out.write(bytes(uc.mem_read(UDIRTY + 0x10 * s, 8)))
        for en in ents:
            out.write(bytes(uc.mem_read(en['INST'] + 0x78, 8)) + bytes(uc.mem_read(en['INST'] + 0x86, 2)) +
                      bytes(uc.mem_read(en['PL'] + 0x14, 4)))
        out.write(struct.pack('<I', len(log)))
        for e in log:
            out.write(struct.pack('<IQQQ', *e))
    print('paths: ' + ', '.join('%s %d' % kv for kv in paths.items()), file=sys.stderr)


main()
