# Runs the engine's model_instance_setup 0x805134c0 whole (with its callees f_80519aa0, model_variant_flag_set,
# model_view_param_set's copies, model_cascade_mask_build, model_lod_table_write, f_80513080 and
# model_shape_pass_bits_build) and unit_info_create f_8051a590 under unicorn on random model units and writes the cases
# with the engine's results and calls for host_libs.cpp. Stubs that log: model_unit_actor_info_flags 0x80511b90, the
# material options 0x80512b40 / 0x80516980, f_805203f0, the by-name parameter setter, and the unit's vfuncs for the
# materials' count, the parameters, the box and the view parameter's change.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/model_instance_setup/emu.py <cases.bin> [n] [seed]
import random, struct, sys, zlib
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
img = bytearray(open(IMG, 'rb').read())
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
size = max(len(img), 0x05000000)
uc.mem_map(B, (size + 0xffff) & ~0xffff)
OBJ, STK, STUB = 0x100000, 0x400000, 0x500000
uc.mem_map(OBJ, 0x80000); uc.mem_map(STK, 0x10000); uc.mem_map(STUB, 0x1000)
SP = STK + 0x8000
X = [UC_ARM64_REG_X0 + i for i in range(8)]
w = lambda a, fmt, *v: uc.mem_write(a, struct.pack('<' + fmt, *v))
rd = lambda a, n: bytes(uc.mem_read(a, n))
q = lambda a: struct.unpack('<Q', rd(a, 8))[0]
arg = lambda i: uc.reg_read(X[i])
s32 = lambda v: struct.unpack('<i', struct.pack('<I', v & 0xffffffff))[0]
fbits = lambda: uc.reg_read(UC_ARM64_REG_S0)
pw = lambda a, fmt, *v: struct.pack_into('<' + fmt, img, a - B, *v)
M, V, S = 4, 3, 5

# ---- the names the engine's static inits fill: placed here, their pointers in the image
BOOLS = [(0x84caa018, 'o_water_volume'), (0x84caa028, 'o_water_volume_surface'), (0x84caa038, 'o_indirect_after_opa'),
         (0x84caa128, 'o_far_material'), (0x84caa188, 'o_enable_softedge_blend_official'), (0x84caa108, 'o_enable_vertex_deformation'),
         (0x84caa148, 'o_enable_vertex_deformation_dir_offset_shadow_only'), (0x84caa0d8, 'o_enable_bake_texture'),
         (0x84ca9ff8, 'o_inner_material'), (0x84caa008, 'o_inner_material_probe')]
STRS = [(0x84caa098, 'o_material_attribute'), (0x84caa118, 'o_vertex_deformation_type'), (0x84caa078, 'o_special_material_behave'),
        (0x84caa088, 'o_water_type')]
INFOS = [(0x84ca9f58, 'r_cube_map_force'), (0x84ca9fd8, 'r_indirect_water_copy_full'), (0x84ca9fe8, 'r_indirect_xlu_copy_full'),
         (0x84ca9fb8, 'r_polygon_offset_force'), (0x84ca9fc8, 'r_nbake_cast_ao')]
PARAMS = [(0x84caa2e8, 'p_force_indoor'), (0x84caa2f8, 'p_force_outdoor'), (0x84caa308, 'p_bake_develop'), (0x84caa1a8, 'p_shadow_alpha')]
SHADINGS = [(0x84ca9eb8, 'Model'), (0x84ca9ec8, 'TerrainGround')]
NOBJ = OBJ + 0x60000
NAME_AT = {}
for i, (slot, text) in enumerate(BOOLS + STRS + INFOS + PARAMS + SHADINGS):
    pw(slot, 'Q', NOBJ + 0x20 * i)
    t = NOBJ + 0x1000 + 0x80 * i
    NAME_AT[t] = text
    w(NOBJ + 0x20 * i, 'QII', t, len(text), zlib.crc32(text.encode()) & 0xffffffff); w(t, '%ds' % (len(text) + 1), text.encode())
G = NOBJ + 0x800                     # the globals' targets
for i, slot in enumerate((0x84ca3480, 0x84ca3058)): pw(slot, 'Q', G + 8 * i); w(G + 8 * i, 'B', 1)
pw(0x84ca3478, 'Q', G + 0x20); pw(0x84ca3050, 'Q', G + 0x28); pw(0x84c9e740, 'Q', G + 0x30)
pw(0x84c9dff0, 'Q', G + 0x40); w(G + 0x40, 'Q', G + 0x48)
uc.mem_write(B, bytes(img))
uc.mem_write(STUB, struct.pack('<I', 0xd65f03c0) * 0x400)
EMPTY = NOBJ + 0x4000
reached = set()
SPANS = [(0x805134c0, 0x8051685c), (0x8051a590, 0x8051a774)]
def cover(uc, a, sz, ud): reached.add(a)
for lo, hi in SPANS: uc.hook_add(UC_HOOK_CODE, cover, begin=lo, end=hi - 1)

class Node:
    def __init__(s, key, bit, parent):
        s.key, s.bit, s.parent, s.child, s.index = key, bit, parent or s, [s, s], 0
def num(key): return int.from_bytes(key, 'big')
def bitof(key, b): return (num(key) >> (b & 0xffffffff)) & 1 if b >= 0 else 0
def mismatch(a, b):
    x = num(a) ^ num(b)
    return (x & -x).bit_length() - 1
def build(keys):
    root = Node(b'', -1, None)
    nodes = [root]
    def search(key):
        if root.child[0] is root: return root
        node = root.child[0]
        while True:
            prev, node = node, node.child[bitof(key, node.bit)]
            if node.bit <= prev.bit: return prev
    for key in keys:
        cur = search(key)
        bit = mismatch(cur.key, key)
        while bit < cur.parent.bit: cur = cur.parent
        if bit < cur.bit:
            new = Node(key, bit, cur.parent)
            new.child[bitof(key, bit) ^ 1] = cur
            cur.parent.child[bitof(key, cur.parent.bit)] = new
            cur.parent = new
        elif bit > cur.bit:
            new = Node(key, bit, cur)
            new.child[bitof(key, bit) ^ 1] = cur if bitof(cur.key, bit) == bitof(key, bit) ^ 1 else root
            cur.child[bitof(key, cur.bit)] = new
        else:
            v = num(key)
            bit = (v & -v).bit_length() - 1
            if cur.child[bitof(key, bit)] is not root: bit = mismatch(cur.child[bitof(key, bit)].key, key)
            new = Node(key, bit, cur)
            new.child[bitof(key, bit) ^ 1] = cur.child[bitof(key, bit)]
            cur.child[bitof(key, bit)] = new
        new.index = len(nodes)
        nodes.append(new)
    for key in keys:   # (every key is found)
        prev, node = root, root.child[0]
        while prev.bit < node.bit: prev, node = node, node.child[bitof(key, node.bit)]
        if node.key != key: return None
    return nodes

U, VT, IVT, HOLD, INFO, RECS, MGRV = OBJ, OBJ + 0x400, OBJ + 0x800, OBJ + 0x900, OBJ + 0xa00, OBJ + 0xb00, OBJ + 0xc00
ENV, QUAL, C80, MFILE, MINFO, RESF, NAMEP = OBJ + 0x2000, OBJ + 0x3000, OBJ + 0x3200, OBJ + 0x3300, OBJ + 0x3400, OBJ + 0x3800, OBJ + 0x3900
SET, ENT, VIEWS, CACHE, BLOCKS = OBJ + 0x4000, OBJ + 0x4100, OBJ + 0x4200, OBJ + 0x4400, OBJ + 0x5000
SHENT, FSHP, LODS, SR, ITEMP, ITEMS, SPH, FVTX = (OBJ + 0x6000, OBJ + 0x6400, OBJ + 0x6800, OBJ + 0x8000, OBJ + 0xc000, OBJ + 0xc100,
                                            OBJ + 0xd000, OBJ + 0xd100)
MOBJ, MPTR, SHAD, RES, RI, RIO, DIC, DKEY, RVAL, RCNT, ROFF, RSTR = [OBJ + 0x10000 + 0x2000 * i for i in range(12)]
SNAMES = OBJ + 0x30000
TEXTS = OBJ + 0x38000
st = {}
def log(kind, a=0, b=0, c=0): st['log'].append((kind, a, b, c))
K_CAST, K_MATS, K_BOX, K_INDEX, K_BOOL, K_FLOAT, K_CHANGED, K_C80, K_ALLOC = [STUB + 0x10 * i for i in range(9)]
STOP = STUB + 0x800
def text_at(a):
    s = b''
    while True:
        c = rd(a + len(s), 1)
        if c == b'\0': return s.decode()
        s += c
def h_bool():
    m = (arg(0) - RES) // 0x400
    return st['bools'][m][[t for _, t in BOOLS].index(NAME_AT[q(arg(1))])]
def h_str():
    m = (arg(0) - RES) // 0x400
    t = st['strs'][m][[t for _, t in STRS].index(NAME_AT[q(arg(1))])]
    return TEXTS + 8 * t if t < 16 else 0
def h_index():
    return st['index'][s32(arg(1))][[t for _, t in PARAMS].index(NAME_AT[q(arg(2))])] & 0xffffffff
def h_box(): w(arg(1), '6f', *st['box'])
def h_changed():
    v = arg(2)
    log(3, s32(arg(1)), v - MGRV if MGRV <= v < MGRV + 0x400 else v, s32(arg(3)))
def h_alloc():
    log(8, arg(1), arg(2), 0 if st['null'] and arg(1) != 0x98 else 1)
    r = 0 if st['null'] and arg(1) != 0x98 else OBJ + 0x70000 + (0x200 if arg(1) == 0x98 else 0)
    if r: uc.mem_write(r, bytes([0xa5]) * arg(1))
    return r
HOOKS = {K_CAST: lambda: 0 if arg(1) == G + 0x20 and not st['skip'] else arg(0), K_MATS: lambda: st['mats'] & 0xffffffff, K_BOX: h_box,
         K_INDEX: h_index, K_BOOL: lambda: log(1, s32(arg(1)), s32(arg(2)), arg(3) & 0xff),
         K_FLOAT: lambda: log(2, s32(arg(1)), s32(arg(2)), fbits()), K_CHANGED: h_changed, K_C80: lambda: st['c80'], K_ALLOC: h_alloc,
         0x80511b90: lambda: log(6), 0x80512b40: h_bool, 0x80516980: h_str,
         0x805203f0: lambda: log(4, s32(arg(2)), arg(3) & 0xffffffff, fbits()), 0x809856a0: lambda: log(5, 0, 0, fbits())}
MEMCMP = 0x83c61f00
def h_memcmp():
    a, b = rd(arg(0), arg(2)), rd(arg(1), arg(2))
    return 0 if a == b else (1 if a > b else 0xffffffff)
HOOKS[MEMCMP] = h_memcmp
def hook(uc, a, sz, ud):
    f = HOOKS.get(a)
    if f is None: return
    r = f()
    if r is not None: uc.reg_write(UC_ARM64_REG_X0, r & 0xffffffffffffffff)
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))
for a in HOOKS: uc.hook_add(UC_HOOK_CODE, hook, begin=a, end=a)
for off, fn in ((0, K_CAST), (0xc8, K_MATS), (0xe0, K_INDEX), (0x108, K_BOOL), (0x128, K_FLOAT), (0x190, 0x80d12740), (0x1e8, 0x80517330),
                (0x1f0, 0x80517340), (0x1f8, 0x835ba2e0), (0x228, 0x80516f00), (0x230, 0x835b9f70), (0x238, 0x835ba090),
                (0x2e0, K_CHANGED), (0x2f0, K_BOX)): w(VT + off, 'Q', fn)
w(IVT + 0x30, 'Q', 0x801e9390); w(IVT + 0x40, 'Q', 0x83607630)
w(ENV - 0, 'Q', 0); w(G + 0x30, 'Q', G + 0x50 - 0x50 + 0x200); w(G + 0x200 + 0x1e8, 'Q', ENV)
w(C80, 'Q', C80 + 0x10); w(C80 + 0x10 + 0x28, 'Q', K_C80)
w(G + 0x900, 'Q', G + 0x910); w(G + 0x910 + 0x30, 'Q', K_ALLOC)
STRINGS = ['0', '1', '2', '3', '4', '5', '7', 'x', '', '10', '22']
for i, t in enumerate(STRINGS): w(TEXTS + 8 * i, '%ds' % (len(t) + 1), t.encode())
RTEXTS = ['1', '0', 'true', 'false', '10', '']
MODELS = [(0xa6fb0c13, 'Land_TempleOfTime_Inside_A_01'), (0xf2f11612, 'Land_Gerudo_FortressRoom_A_01'), (0x806d7462, 'Obj_Gerudo_SwitchShutter_A_05'),
          (0x94bfdacc, 'Land_ShadowTemple_Room_A_14'), (0x12345678, 'Obj_Other')]
SHAPES = [(0x5ce913bb, 'Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickRockWall_A_01'),
          (0x7857cb7b, 'Wall__Mt_CmnTex_Map_GerudoFortressRoom_Interior_BrickPlasterWall_A_01'),
          (0xf37de166, 'block_100__Mt_Rock_ShadowTemple_Wall_A_Blend_Moss'), (0x41f16e66, 'block_11__Mt_Rock_ShadowTemple_Wall_A'),
          (0x186048c4, 'polySurface747__Mt_Wood_ShadowTemple_Trim_A_Moss'), (0x11111111, 'Other__Mt_Other')]
for i, (_, t) in enumerate(MODELS + SHAPES): w(SNAMES + 0x80 * i, '%ds' % (len(t) + 1), t.encode())

COPIES = SNAMES + 0x2000
for i, (_, t) in enumerate(SHADINGS): w(COPIES + 0x20 * i, '%ds' % (len(t) + 1), t.encode())

def call(pc, *args):
    for i, v in enumerate(args): uc.reg_write(X[i], v)
    uc.reg_write(UC_ARM64_REG_SP, SP); uc.reg_write(UC_ARM64_REG_X29, 0); uc.reg_write(UC_ARM64_REG_X30, STOP)
    try: uc.emu_start(pc, STOP, count=2000000)
    except UcError as e:
        print(e, 'at', hex(uc.reg_read(UC_ARM64_REG_PC)), 'lr', hex(uc.reg_read(UC_ARM64_REG_X30)), file=sys.stderr)
        raise
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))

def main():
    out = open(sys.argv[1], 'wb')
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 5000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    out.write(struct.pack('<I', n))
    pick = rng.choice
    f = lambda lo, hi: struct.unpack('<f', struct.pack('<f', rng.uniform(lo, hi)))[0]
    grid = lambda: pick([0.05, 0.5, 1.0, 2.0, 25.0, 50.0, f(0, 60)])
    for _ in range(n):
        mats, views, shapes = rng.randrange(0 if rng.random() < 0.1 else 1, M + 1), rng.randrange(1, V + 1), rng.randrange(0, S + 1)
        st.update(log=[], mats=mats, skip=rng.random() < 0.03, c80=pick([0, 0x1000, 0x2000]), null=False)
        # ---- the unit
        uc.mem_write(U, bytes(0x400))
        qf, state, lod = rng.getrandbits(16), rng.getrandbits(16), rng.randrange(0, 7)
        vis, uf = pick([0, 1, 5]), rng.getrandbits(16)
        w(U, 'Q', VT); w(U + 0x10, 'HHHBB', qf, state, 0, 0, lod); w(U + 0x24, 'H', vis)
        w(U + 0x38, 'QQ', SET, BLOCKS); w(U + 0x60, 'Q', U + 0x68); w(U + 0x78, 'Q', HOLD)
        w(U + 0xd8, 'Q', MFILE); w(U + 0xf0, 'B', views); w(U + 0xf4, 'HH', shapes, mats)
        ptrs = rng.random() < 0.3
        w(U + 0x100, 'QQQ', SHENT, MOBJ, MPTR if ptrs else 0); w(U + 0x158, 'Q', ITEMP); w(U + 0x2fc, 'H', uf)
        w(HOLD + 0x18, 'Q', INFO)
        model = rng.randrange(len(MODELS)) if rng.random() < 0.5 else len(MODELS) - 1
        w(MFILE + 0x60, 'Q', MINFO); w(MINFO + 0x10, 'Q', RESF); w(RESF + 0x58, 'Q', 0)
        w(MINFO + 0x3d0, 'Q', SNAMES + 0x80 * model); w(MINFO + 0x3dc, 'I', MODELS[model][0])
        # ---- the info
        info = bytearray(rng.getrandbits(8) for _ in range(0x98))
        fl = rng.getrandbits(32)
        fl = fl & rng.getrandbits(32) if rng.random() < 0.7 else fl
        nrec = pick([M, M, 1, 2])
        struct.pack_into('<I', info, 0x10, nrec); struct.pack_into('<Q', info, 0x18, RECS)
        struct.pack_into('<ff', info, 0x20, pick([-1.0, f(0, 800)]), f(0, 80)); struct.pack_into('<f', info, 0x34, 1.5)
        info[0x87] = pick([0, 0, 1, 2, 3]); struct.pack_into('<I', info, 0x88, fl); struct.pack_into('<i', info, 0x94, pick([0, 1, 2]))
        struct.pack_into('<QQ', info, 0, 0, 0); struct.pack_into('<ff', info, 0x40, 1.0, 1.0)
        info[0x3d:0x40] = bytes(3); info[0x14:0x18] = bytes(4)
        uc.mem_write(INFO, bytes(info))
        for k in range(M): w(RECS + 0xc * k, 'fIHH', 1.0, 0, rng.getrandbits(16), 0)
        # ---- the manager and the settings
        uc.mem_write(MGRV, bytes(0x400))
        lods = [500.0, 0.1, 0.1, 0.02, 2000.0, 20.0, 0.6] if rng.random() < 0.5 else [f(1, 600), f(0, 1), f(0, 1), f(0, 1), f(100, 3000), f(0, 40), f(0, 2)]
        byenv, far, tri, bake = pick([0, 1]), grid(), pick([0, 1, 3, 10]), pick([0, 1, 1, 2])
        w(MGRV + 0x168, '7f', *lods); w(MGRV + 0x184, 'B', byenv); w(MGRV + 0x188, 'f', far); w(MGRV + 0x190, 'IB', tri, bake)
        e20, e30 = rng.getrandbits(32), rng.getrandbits(32) & pick([0, 0xffffffff])
        w(ENV + 0xb30, 'Q', QUAL); w(ENV + 0xc80, 'Q', C80); w(ENV + 0xe20, 'I', e20); w(ENV + 0xe30, 'I', e30)
        q20, qfl, q8a = pick([0, 1, 2]), rng.getrandbits(32), pick([0, 0, 1])
        thr = [(grid(), pick([0.02, 0.5, f(0, 2)])) for _ in range(4)]
        w(QUAL + 0x20, 'BxxxI', q20, qfl); w(QUAL + 0x8a, 'B', q8a)
        for c in range(4): w(QUAL + 0x28 + 0x14 * c, 'ff', *thr[c])
        lo = [f(-10, 10) for _ in range(3)]
        st['box'] = lo + [lo[i] + grid() for i in range(3)]
        w(G + 0x300, '6f', *st['box']); st['box'] = struct.unpack('<6f', rd(G + 0x300, 24))
        # ---- the material set, the LOD blocks
        setf = rng.getrandbits(8)
        w(SET, 'QQQIHHBBBBIHHIBB', CACHE, ENT, VIEWS, rng.getrandbits(32), mats, 0, views, setf, 0, 0, rng.getrandbits(32), 0, rng.getrandbits(16),
          rng.getrandbits(32), rng.getrandbits(4), 0)
        for k in range(M):
            s = rng.getrandbits(32) & rng.getrandbits(32)
            w(ENT + 0x14 * k, 'IIIHHBBBB', s, rng.getrandbits(32) & pick([0xffffffff, ~0x3ffc0]), rng.getrandbits(32), 0, rng.getrandbits(16) & pick([0xffff, 0]),
              rng.getrandbits(8), 0, rng.getrandbits(4), 0)
        for k in range(M * V): w(VIEWS + 0xc * k, 'IBBHI', rng.getrandbits(32), rng.getrandbits(8), rng.getrandbits(8), 0, rng.getrandbits(32))
        for v in range(V):
            uc.mem_write(CACHE + 0x78 * v, bytes(0x78))
            uc.mem_write(BLOCKS + 0x100 * v, bytes(0x100))
            w(BLOCKS + 0x100 * v, 'fff', f(1, 9), 2.0, 3.0)
            w(BLOCKS + 0x100 * v + 0xb8, '8Q', *[pick([0, 0x1000, 0x2000, 0x77]) for _ in range(8)]); w(BLOCKS + 0x100 * v + 0xf8, 'H', rng.getrandbits(16))
        # ---- the materials
        st['bools'] = [[int(rng.random() < 0.25) for _ in BOOLS] for _ in range(M)]
        st['strs'] = [[pick([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 99]) for _ in STRS] for _ in range(M)]
        st['index'] = [[pick([-1, 0, 1, 2]) for _ in PARAMS] for _ in range(M)]
        head = struct.pack('<iiiHHBHHBB', mats, views, shapes, qf, state, lod, vis, uf, ptrs, st['skip'])
        out.write(head + struct.pack('<QB', st['c80'], model) + bytes(info) + rd(RECS, 0xc * M))
        out.write(struct.pack('<7fBfIB', *lods, byenv, far, tri, bake) + struct.pack('<IIBIB8f6f', e20, e30, q20, qfl, q8a, *[x for t in thr for x in t], *st['box']))
        out.write(rd(SET + 0x18, 0x20) + rd(ENT, 0x14 * M) + rd(VIEWS, 0xc * M * V) + rd(BLOCKS, 0x100 * V))
        for m in range(M):
            at = MOBJ + 0x80 * (M - 1 - m if ptrs else m)
            w(MPTR + 8 * m, 'Q', at); w(at, 'Q', SHAD + 0x100 * m); w(SHAD + 0x100 * m + 0x88, 'Q', RES + 0x400 * m)
            shading = pick([0, 0, 0, 0, 1, 2])
            r = RES + 0x400 * m
            uc.mem_write(r, bytes(0x400))
            w(r + 0xc, 'h', -1); w(r + 0x18, 'Q', RI + 0x100 * m)
            t = shading
            copied = rng.random() < 0.5     # (a copy of the name: the text comparison runs)
            name = SNAMES if t == 2 else COPIES + 0x20 * t if copied else NOBJ + 0x1000 + 0x80 * (len(BOOLS + STRS + INFOS + PARAMS) + t)
            w(r + 0xc0, 'QII', name, 0, zlib.crc32(['Model', 'TerrainGround', MODELS[0][1]][t].encode()) & 0xffffffff)
            rb = [pick([0, 3, rng.getrandbits(8)]), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8), rng.getrandbits(8)]
            w(r + 0x15b, 'BBB', rb[0], 0, rb[1]); w(r + 0x160, 'BB', rb[2], rb[3]); w(r + 0x208, 'BB', rb[4], rb[5])
            # the render infos
            kind = pick([0, 1, 1, 1, 1, 1, 1, 2, 3])     # 1: a dictionary; 0, 2, 3: none at the three levels
            nodes = None
            while nodes is None:
                keys = [t.encode() for _, t in INFOS if rng.random() < 0.6] + [b'r_other'] * pick([0, 1])
                rng.shuffle(keys); nodes = build(keys)
            d = DIC + 0x100 * m
            w(RI + 0x100 * m + 0x10, 'Q', 0 if kind == 0 else RIO + 0x100 * m); w(RIO + 0x100 * m, 'Q', 0 if kind == 2 else RIO + 0x100 * m + 0x40)
            w(RIO + 0x100 * m + 0x40 + 0x18, 'Q', 0 if kind == 3 else d)
            w(RI + 0x100 * m + 0x40, 'QQQ', RVAL + 0x100 * m, RCNT + 0x100 * m, ROFF + 0x100 * m)
            w(d, 'II', 0, len(keys))
            for i, nd in enumerate(nodes):
                w(d + 8 + 0x10 * i, 'iHHQ', nd.bit, nd.child[0].index, nd.child[1].index, DKEY + 0x400 * m + 0x40 * i)
                w(DKEY + 0x400 * m + 0x40 * i, 'H%ds' % len(nd.key), len(nd.key), nd.key)
            vals = []
            for i in range(len(keys)):
                t = rng.randrange(len(RTEXTS))
                cnt = pick([0, 1, 2]) if keys[i] != b'r_nbake_cast_ao' else 1   # (that look-up does not test the count)
                vals.append((t, cnt))
                w(RSTR + 0x20 * (8 * m + i), 'H%ds' % (len(RTEXTS[t]) + 1), len(RTEXTS[t]), RTEXTS[t].encode())
                w(RVAL + 0x100 * m + 8 * (len(keys) - 1 - i), 'Q', RSTR + 0x20 * (8 * m + i))
                w(RCNT + 0x100 * m + 2 * i, 'H', cnt); w(ROFF + 0x100 * m + 2 * i, 'H', 8 * (len(keys) - 1 - i))
            out.write(struct.pack('<B', shading) + bytes(rb) + bytes(st['bools'][m]) + bytes(st['strs'][m]) + bytes(x & 0xff for x in st['index'][m]))
            out.write(struct.pack('<BB', kind, len(keys)))
            for (t, cnt), key in zip(vals, keys): out.write(struct.pack('<BBB', [x.encode() for _, x in INFOS].index(key) if key != b'r_other' else 5, t, cnt))
            for nd in nodes: out.write(struct.pack('<iHHB', nd.bit, nd.child[0].index, nd.child[1].index, 0))
        # ---- the shapes
        for k in range(S):
            present = rng.random() < 0.9 or (model in (0, 1, 3) and True)
            mat, skin, lc, name = rng.randrange(M), pick([0, 0, 1]), pick([0, 1, 2, 3]), rng.randrange(len(SHAPES))
            sub, idx, vskin = pick([0, 1, 2, 5]), pick([0, 3, 9, 10, 30, 100]), pick([0, 1, 2, 4, 5])
            fs, sr, it = FSHP + 0x80 * k, SR + 0x800 * k, ITEMS + 0x100 * k
            w(SHENT + 0x70 * k, 'Q', fs); w(SHENT + 0x70 * k + 0x38, 'Q', SPH + 0x20 * k)
            sp = [f(-20, 20), f(-20, 20), f(-20, 20), 0.0, grid()]
            w(SPH + 0x20 * k, '5f', *sp)
            w(fs + 0x10, 'QQ', FVTX + 0x80 * k, LODS + 0x100 * k); w(fs + 0x48, 'Q', sr); w(fs + 0x5a, 'BB', skin, lc); w(FVTX + 0x80 * k + 0x54, 'B', vskin)
            w(LODS + 0x100 * k + 0x2c, 'I', idx); w(LODS + 0x100 * k + 0x34, 'H', sub)
            w(sr + 8, 'Q', fs); w(sr + 0x680, 'Q', SNAMES + 0x80 * (len(MODELS) + name)); w(sr + 0x68c, 'I', SHAPES[name][0])
            uc.mem_write(it, bytes(0x100))
            path, kindf = rng.getrandbits(32), rng.getrandbits(16)
            w(it, 'QQ', IVT, U); w(it + 0x14, 'HHHH', rng.getrandbits(16), rng.getrandbits(16), k, mat); w(it + 0x22, 'H', kindf); w(it + 0x54, 'I', path)
            w(it + 0x68, 'QQ', sr, RES + 0x400 * mat)
            w(ITEMP + 8 * k, 'Q', it if present else 0)
            out.write(struct.pack('<BHBBBHIBIH5f', present, mat, skin, lc, name, sub, idx, vskin, path, kindf, *sp) + rd(it + 0x14, 4))
        call(0x805134c0, MGRV, U)
        out.write(struct.pack('<I', len(st['log'])))
        for l in st['log']: out.write(struct.pack('<Bqqq', *l))
        out.write(rd(U + 0x10, 4) + rd(U + 0x80, 8) + rd(U + 0x2dc, 4) + rd(U + 0x2fc, 2) + rd(INFO + 0x20, 0x78) + rd(RECS, 0xc * M))
        out.write(rd(SET + 0x18, 0x20) + rd(ENT, 0x14 * M) + rd(VIEWS, 0xc * M * V))
        for v in range(V):
            b = bytearray(rd(BLOCKS + 0x100 * v, 0x100))
            for s in range(8):
                x = struct.unpack_from('<Q', b, 0xb8 + 8 * s)[0]
                if MGRV <= x < MGRV + 0x400: struct.pack_into('<Q', b, 0xb8 + 8 * s, 0xabc00000 + x - MGRV)
            out.write(bytes(b) + rd(CACHE + 0x78 * v + 0x74, 1))
        for k in range(S): out.write(rd(ITEMS + 0x100 * k + 0x14, 4) + rd(ITEMS + 0x100 * k + 0x22, 2) + rd(ITEMS + 0x100 * k + 0x54, 4))
        # ---- unit_info_create
        st['log'] = []; st['null'] = rng.random() < 0.2; st['mats'] = mats - pick([0, 0, 1])
        call(0x8051a590, U, G + 0x900)
        out.write(struct.pack('<iI', st['mats'], len(st['log'])))
        for l in st['log']: out.write(struct.pack('<Bqqq', *l))
        i = q(HOLD + 0x18); p = q(i + 0x18); cnt = struct.unpack('<I', rd(i + 0x10, 4))[0]
        assert q(i) == 0x84babf30
        out.write(struct.pack('<IB', cnt, p != 0) + rd(i + 0x20, 0x78) + (rd(p, 0xc * cnt) if p else b''))
    out.close()
    total = [x for lo, hi in SPANS for x in range(lo, hi, 4) if struct.unpack_from('<I', img, x - B)[0] not in (0, 0xd503201f)]
    missed = [hex(x) for x in total if x not in reached]
    print(f'coverage: {len(total) - len(missed)} / {len(total)}', file=sys.stderr)
    if missed: print('unreached: ' + ' '.join(missed), file=sys.stderr)

main()
