# Runs program_uniform_locations_resolve 0x80655ea0 and program_storage_locations_resolve 0x80656420 under unicorn on
# agl program objects the engine itself builds from real archives, and writes the cases for host.cpp (Sharcb::location).
# Per archive: the file is mapped and f_80b66400 runs whole (shader_sharcb_load 0x80b65f00 with sharcb_stage_relocate
# 0x80b66220, shader_program_variations_build 0x80b66980: the program objects, their variation objects, the kind byte
# +0x21 and the stage slots +0x88 / +0x98 / +0xa8); each program object a case uses then runs shader_program_create
# 0x806569a0 (the gate +0x168; f_80656260 run). pacibsp / autibsp / retab patched to nop / nop / ret. Python stubs:
# heap_aligned_alloc (a bump heap), libc_strlen / strcmp / memcpy, the format call f_807199d0 (nothing),
# f_80654d70 (the lock's pending work: nothing), f_80e5a5c0 (0) and f_809667e0 (the lock's sleep: clears the lock word,
# as the owner would); the NVN procs MemoryPoolGetBufferAddress (non-zero: the pool exists), BufferGetAddress,
# ProgramInitialize and ProgramSetShaders (true). [g_84c9dff0] / [g_84e9f498] 0 (heap_aligned_alloc), [g_84ea1d90]+0x10
# 0 (no f_8353b580). The last archive is agl_technique with synthetic kind words (geometry, stage 6, compute and
# mixed kinds) on the programs whose stage indices stay inside the archive, so every stage and mode is reached; then
# agl_common the same way.
# Cases: a random program / variation, uniform or storage, a name (the variation's block names, with "[n]", cut, other
# programs' names, '[' cases, long names, junk), a word state (fresh, each mode byte with random bytes, random) and a
# lock word [prog+0x10] (0, 0x80000000, pending bits, pending and owned). First the fixed cases the report names.
# Usage (repository root): work/venv/bin/python -I hr/port/tests/program_locations/emu.py <cases.bin> [n] [seed]
# File: u32 archive count; per archive {u32 path length, path, u32 patch count, patches {u32 file offset, u32 kinds}};
# u32 case count; per case {u32 archive, u32 program, u32 variation, u32 flags (1 storage, 2 fixed), u32 word in,
# u32 word out, u32 name length, name}. Prints "coverage: R / T" over both resolvers and f_80656260.
import random, struct, sys
from unicorn import *
from unicorn.arm64_const import *

IMG = 'work/re/oot/export/image.bin'
B = 0x80000000
ARCHIVES = [('work/re-scratch/p2/agl/agl_common.sharcb', False), ('work/re-scratch/p2/agl/agl_technique.sharcb', False),
            ('work/zoo/sharc/app/AglShader.sharcb', False), ('work/re-scratch/p2/agl/agl_technique.sharcb', True),
            ('work/re-scratch/p2/agl/agl_common.sharcb', True)]
FIXED = [(0, 'depth_buffer_ex_draw_occlusion', -1, False, 'AglDepthBufferExView'),   # (-1: every variation)
         (0, 'depth_buffer_ex_draw_occlusion', -1, True, 'AglDepthBufferExWork'),
         (0, 'depth_buffer_ex_draw_occlusion', -1, True, 'AglOcclusionDepthData'),
         (1, 'occlusion_query', 2, False, 'View'), (1, 'occlusion_query', 2, False, 'AABB'),
         (1, 'occlusion_query', 2, False, 'Sphere'), (1, 'occlusion_query', 2, False, 'Cylinder')]
for v in range(3):
    FIXED.append((0, 'view_frustum_cluster', v, False, 'AglViewFrustumClusterUBO'))
    for s in ('AglViewFrustumClusterDataSSBO', 'AglEnvObjBoundingDataSSBO', 'AglEnvObjIndexSSBO', 'AglTempSSBO',
              'AglOcclusionDepthData'):
        FIXED.append((0, 'view_frustum_cluster', v, True, s))

UNIFORM, STORAGE, LOOKUP = 0x80655ea0, 0x80656420, 0x80656260
RANGES = ((UNIFORM, UNIFORM + 4 * 237), (LOOKUP, LOOKUP + 4 * 111), (STORAGE, STORAGE + 4 * 349))
img = bytearray(open(IMG, 'rb').read())
for lo, hi in ((0x80b65f00, 0x80b66e90), (0x80655ea0, 0x80656e30)):
    for a in range(lo, hi, 4):
        w = struct.unpack_from('<I', img, a - B)[0]
        if w in (0xd503237f, 0xd50323ff): struct.pack_into('<I', img, a - B, 0xd503201f)   # pacibsp / autibsp
        if w == 0xd65f0fff: struct.pack_into('<I', img, a - B, 0xd65f03c0)                  # retab -> ret
uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
uc.mem_map(B, (len(img) + 0xfff) & ~0xfff)
uc.mem_write(B, bytes(img))
FILE, FSIZE = 0x40000000, 0x1000000
HEAP, HSIZE = 0x50000000, 0x4000000
SCR = 0x60000000
STUBS, GOBJ = 0x30000000, 0x31000000
STK, STOP = 0x20000000, 0x20100000
for a, n in ((FILE, FSIZE), (HEAP, HSIZE), (SCR, 0x10000), (STUBS, 0x10000), (GOBJ, 0x10000), (STK, 0x100000),
             (STOP, 0x1000)):
    uc.mem_map(a, n)
uc.mem_write(STUBS, struct.pack('<I', 0xd65f03c0) * 0x4000)
SP = STK + 0x80000
XR = [getattr(sys.modules['unicorn.arm64_const'], 'UC_ARM64_REG_X%d' % i) for i in range(9)]
def img64(a): return struct.unpack_from('<Q', img, a - B)[0]
def q(a): return struct.unpack('<Q', uc.mem_read(a, 8))[0]
def w(a): return struct.unpack('<I', uc.mem_read(a, 4))[0]
def stub(k): return STUBS + 16 * k

# the NVN procs: 1 MemoryPoolGetBufferAddress, 2 BufferGetAddress, 3 ProgramInitialize, 4 ProgramSetShaders,
# 5 ProgramFinalize (not expected)
for k, got in ((1, 0x84cae010), (2, 0x84ca9c40), (4, 0x84cadfc0), (5, 0x84cadfb0)):
    uc.mem_write(img64(got), struct.pack('<Q', stub(k)))
uc.mem_write(0x84d672f8, struct.pack('<Q', stub(3)))
uc.mem_write(img64(0x84cacc98), struct.pack('<Q', GOBJ))   # the graphics object (+0x170 the device: 0)
uc.mem_write(img64(0x84c9dff0), bytes(8))                  # no heap object: heap_aligned_alloc
uc.mem_write(0x84e9f498, bytes(8))
uc.mem_write(0x84ea1d90, struct.pack('<Q', GOBJ))          # (+0x10 0: no f_8353b580)

def ret(v=None):
    if v is not None: uc.reg_write(XR[0], v & ((1 << 64) - 1))
    uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30))

def cstr(a):
    out = bytearray()
    while True:
        c = bytes(uc.mem_read(a + len(out), 64))
        i = c.find(0)
        if i >= 0: return bytes(out + c[:i])
        out += c

class St:
    heap = HEAP
    prog = 0
    cov = set()
    covering = False

def h_alloc():
    al, n = uc.reg_read(XR[0]), uc.reg_read(XR[1])
    St.heap = (St.heap + max(al, 16) - 1) & ~(max(al, 16) - 1)
    a = St.heap
    St.heap += n
    assert St.heap <= HEAP + HSIZE
    ret(a)
def h_strlen(): ret(len(cstr(uc.reg_read(XR[0]))))
def h_strcmp():
    a, b = cstr(uc.reg_read(XR[0])), cstr(uc.reg_read(XR[1]))
    for x, y in zip(a + b'\0', b + b'\0'):
        if x != y: return ret(x - y)
    ret(0)
def h_memcpy():
    d, s, n = uc.reg_read(XR[0]), uc.reg_read(XR[1]), uc.reg_read(XR[2])
    if n: uc.mem_write(d, bytes(uc.mem_read(s, n)))
    ret(d)
def h_nothing(): ret()
def h_zero(): ret(0)
def h_sleep():
    uc.mem_write(St.prog + 0x10, bytes(4))
    ret()
def h_fail(): raise RuntimeError('unexpected call at %x' % uc.reg_read(UC_ARM64_REG_PC))
HOOKS = {0x8005eca0: h_alloc, 0x85747d40: h_strlen, 0x8575d380: h_strcmp, 0x8572f020: h_memcpy,
         0x807199d0: h_nothing, 0x80654d70: h_nothing, 0x80e5a5c0: h_zero, 0x809667e0: h_sleep,
         0x851095f0: h_fail, 0x8353b580: h_fail, 0x8353a610: h_fail,
         stub(1): lambda: ret(1), stub(2): lambda: ret(0x700000000), stub(3): h_nothing, stub(4): lambda: ret(1),
         stub(5): h_fail}
def on_hook(uc_, a, sz, ud): HOOKS[a]()
for a in HOOKS: uc.hook_add(UC_HOOK_CODE, on_hook, begin=a, end=a)
def on_cov(uc_, a, sz, ud):
    if St.covering: St.cov.add(a)
for lo, hi in RANGES: uc.hook_add(UC_HOOK_CODE, on_cov, begin=lo, end=hi - 1)

def call(pc, *args):
    for i, v in enumerate(args): uc.reg_write(XR[i], v)
    uc.reg_write(UC_ARM64_REG_SP, SP)
    uc.reg_write(UC_ARM64_REG_X30, STOP)
    uc.emu_start(pc, STOP, count=2000000000)
    assert uc.reg_read(UC_ARM64_REG_PC) == STOP, hex(uc.reg_read(UC_ARM64_REG_PC))
    return uc.reg_read(XR[0])

def parse(d):
    """The programs {name, kinds, first, kinds offset, variation count} and the stage records' block names"""
    base = struct.unpack_from('<I', d, 0x14)[0]
    table, count = struct.unpack_from('<II', d, base + 0x150)
    names_base = 0x150 if struct.unpack_from('<I', d, 0xc)[0] & 4 else None
    recs, at = [], base + 0x158
    for i in range(count):
        step = struct.unpack_from('<I', d, at)[0]
        nm = ([], [])
        for li, (co, lo) in enumerate(((0x24, 0x28), (0x30, 0x34))):
            n, off = struct.unpack_from('<IQ', d, at + co)
            if not off: continue
            for k in range(min(n, 256)):
                e = at + 0x10 + off + 16 * k
                p = (names_base if names_base is not None else at + 0x10) + struct.unpack_from('<Q', d, e)[0]
                if p < len(d): nm[li].append(d[p:d.index(b'\0', p)].decode('latin-1'))
        recs.append(nm)
        at += step
    pt = base + 0x150 + table
    progs, p = [], pt + 8
    for i in range(struct.unpack_from('<I', d, pt + 4)[0]):
        size, nl, kinds, first = struct.unpack_from('<IIII', d, p)
        name = d[p + 16:p + 16 + nl].split(b'\0')[0].decode()
        o = p + 16 + nl
        ob, oc = struct.unpack_from('<II', d, o)
        o += 8
        prod = 1
        for k in range(oc):
            b_, _, nv, _ = struct.unpack_from('<IIII', d, o)
            prod = (prod * nv) & 0xffffffff
            o += b_
        progs.append(dict(name=name, kinds=kinds, first=first, at=p + 8, nvar=max(prod, 1)))
        p += size
    return progs, recs, count

def stage_indices(kinds, first, var):
    """f_80b66400's stage indices (only to keep synthetic kinds inside the archive)"""
    out = []
    for s in range(7):
        if kinds & 0x48: r = 0
        elif kinds & 0x10: r = 0 if s == 1 else s - 3
        elif kinds & 0x20: r = int(s != 1)
        elif kinds & 1: r = s
        else: r = 0
        if not kinds >> s & 1: continue
        wd = 2 if kinds & 0x20 else 1
        if kinds & 1: wd = 2
        if kinds & 0x14: wd = 3
        if kinds & 8: wd = 1
        out.append((first + r + wd * var) & 0xffffffff)
    return out

SYNTH = [0x1, 0x2, 0x4, 0x5, 0x6, 0x7, 0x8, 0x9, 0xa, 0xc, 0x10, 0x12, 0x14, 0x20, 0x22, 0x30, 0x32, 0x40, 0x41,
         0x42, 0x48, 0x60, 0x62, 0x70, 0x7f, 0x3, 0x23, 0x13, 0x11, 0x0]

def junk(rng, n): return ''.join(chr(rng.randint(0x21, 0x7e)) for _ in range(n))

def pick_name(rng, own, pool):
    r = rng.random()
    nm = rng.choice(own) if own and rng.random() < 0.85 else rng.choice(pool)
    if r < 0.45: return nm
    if r < 0.55: return nm + '[%d]' % rng.randint(0, 99)
    if r < 0.6: return nm + '[' + junk(rng, rng.randint(0, 4))
    if r < 0.65: return nm[:rng.randint(0, len(nm))] + '[0]'
    if r < 0.7: return nm + 'x' * rng.randint(0, 0x48) + '[1]'
    if r < 0.73: return nm[:rng.randint(0, len(nm))]
    if r < 0.76: return rng.choice(['', '[', '[0]', '[]', 'a[', '[[', '][', '\x7f'])
    if r < 0.8: return junk(rng, rng.randint(1, 0x50))
    if r < 0.84: return (nm + 'y' * 0x50)[:rng.randint(0x3c, 0x45)] + '[' + str(rng.randint(0, 9)) + ']'
    if r < 0.88: return nm + nm
    return rng.choice(pool)

def word_state(rng):
    r = rng.random()
    if r < 0.3: return 0xffffffff
    if r < 0.9:
        def by(): return rng.choice([0xff, 0xff, rng.randint(0, 15), rng.getrandbits(8)])
        return by() | by() << 8 | by() << 16 | rng.choice([0xff, 0xfe, 0xfd, 0xfc, 0xfb, rng.getrandbits(8)]) << 24
    return rng.getrandbits(32)

def lock_state(rng):
    r = rng.random()
    if r < 0.85: return 0
    if r < 0.9: return 0x80000000
    if r < 0.95: return rng.randint(1, 0x7fffffff)
    return 0x80000000 | rng.randint(1, 0x7fffffff)

def main():
    out_path = sys.argv[1]
    n = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
    rng = random.Random(int(sys.argv[3]) if len(sys.argv) > 3 else 1)
    head, body, cases = bytearray(), bytearray(), 0
    head += struct.pack('<I', len(ARCHIVES))
    per = n // len(ARCHIVES)
    for ai, (path, synth) in enumerate(ARCHIVES):
        d = bytearray(open(path, 'rb').read())
        assert len(d) <= FSIZE and struct.unpack_from('<I', d, 0xc)[0] & 3 == 1
        progs, recs, count = parse(d)
        patches = []
        if synth:
            for p in progs:
                for _ in range(8):
                    k = rng.choice(SYNTH) if rng.random() < 0.9 else rng.getrandbits(7)
                    if all(i < count for v in range(p['nvar']) for i in stage_indices(k, p['first'], v)):
                        struct.pack_into('<I', d, p['at'], k)
                        patches.append((p['at'], k))
                        p['kinds'] = k
                        break
        head += struct.pack('<I', len(path)) + path.encode() + struct.pack('<I', len(patches))
        for a, k in patches: head += struct.pack('<II', a, k)
        uc.mem_write(FILE, bytes(FSIZE))
        uc.mem_write(FILE, bytes(d))
        uc.mem_write(HEAP, bytes(HSIZE))
        St.heap = HEAP
        arch = St.heap
        St.heap += 0x100
        call(0x80b66400, arch, FILE, 0, 0, 0)
        nprog, parr = w(arch + 0x30), q(arch + 0x38)
        assert nprog == len(progs), (nprog, len(progs))
        created = set()
        pool = sorted({x for nm in recs for li in nm for x in li}) or ['x']
        def obj(pi, v):
            P = parr + 0x170 * pi
            if v == 0: return P
            H = q(P + 8)
            assert v - 1 < w(H + 0x18)
            return q(H + 0x20) + 0x170 * (v - 1)
        def run(pi, v, storage, name, word, lock):
            o = obj(pi, v)
            if o not in created:
                St.prog = o
                call(0x806569a0, o)
                created.add(o)
            nb = name.encode('latin-1') + b'\0'
            uc.mem_write(SCR + 0x100, nb)
            uc.mem_write(SCR, struct.pack('<IIQ', word, 0, SCR + 0x100))
            uc.mem_write(o + 0x10, struct.pack('<I', lock))
            St.prog = o
            St.covering = True
            call(STORAGE if storage else UNIFORM, SCR, o)
            St.covering = False
            return w(SCR)
        def emit(pi, v, flags, word, out, name):
            nonlocal body, cases
            nb = name.encode('latin-1')
            body += struct.pack('<IIIIIII', ai, pi, v, flags, word, out, len(nb)) + nb
            cases += 1
        for fa, fp, fv, fs, fn in FIXED:
            if fa != ai: continue
            pi = next(i for i, p in enumerate(progs) if p['name'] == fp)
            for v in (range(progs[pi]['nvar']) if fv < 0 else (fv,)):
                emit(pi, v, int(fs) | 2, 0xffffffff, run(pi, v, fs, fn, 0xffffffff, 0), fn)
        for c in range(per if ai + 1 < len(ARCHIVES) else n - per * (len(ARCHIVES) - 1)):
            pi = rng.randrange(len(progs))
            p = progs[pi]
            v = rng.randrange(p['nvar']) if rng.random() < 0.7 else rng.randrange(min(p['nvar'], 4))
            storage = rng.random() < 0.5
            li = int(storage) if rng.random() < 0.8 else rng.randrange(2)   # (mostly the names of the list looked in)
            own = sorted({x for i in range(p['first'], min(p['first'] + 3 * p['nvar'] + 3, count)) for x in recs[i][li]})
            name, word, lock = pick_name(rng, own, pool), word_state(rng), lock_state(rng)
            emit(pi, v, int(storage), word, run(pi, v, storage, name, word, lock), name)
    with open(out_path, 'wb') as f:
        f.write(head + struct.pack('<I', cases) + body)
    total = sum((hi - lo) // 4 for lo, hi in RANGES)
    print('coverage: %d / %d' % (len(St.cov), total), file=sys.stderr)
    miss = sorted(a for lo, hi in RANGES for a in range(lo, hi, 4) if a not in St.cov)
    runs, s = [], None
    for a in miss:
        if s is None or a != e + 4: 
            if s is not None: runs.append((s, e))
            s = a
        e = a
    if s is not None: runs.append((s, e))
    print('unreached: ' + ' '.join('%x' % a if a == b else '%x..%x' % (a, b) for a, b in runs), file=sys.stderr)

main()
