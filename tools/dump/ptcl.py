"""NintendoWare Vfx3 effect file reader (romfs Effect/*.Nin_Ounce_NVN2.vsetb.byml.zs, the "PtclBin").

    python tools/dump/ptcl.py <file.vsetb.byml.zs> [-v] [--names ids.txt] [--extract DIR]
    python tools/dump/ptcl.py --census <romfs Effect dir>

Layout (docs/graphics/vfx.md has the details and what is inferred):
  outer BYML: Esets [names], Textures [{name, guid}], PtclBin (BYML type 0xA2: u32 size, u32 align, data)
  PtclBin = 'BFFH' binary file: +0x08 u32 size, +0x0c u32 align, +0x10 u32 first section header, +0x18 u32 section
            count, +0x1c u32 type-name offset ("Nintendo.Vfx3.ResourceModel.Core.Vfx3ResData")
  section header 'BFSI' (0x28): +0x04 u32 data offset, +0x08 u32 size, +0x18 name[16] ("Default", "StringPool")
  every pointer is a u64 offset from the PtclBin start; arrays are {u64 ptr, u32 count, u32 stride}
  Vfx3ResData (start of "Default"): +0x00 ptr 'VFX3' tag, +0x18 ptr source path, +0x28 u64 hash,
            +0x30 emitter sets (stride 0x68), +0x60 / +0x70 shader containers (stride 0x40),
            +0x90 static meshes (stride 0x38), +0xa0 (stride 0x28, unknown)
  EmitterSetResData (0x68): +0x00 name, +0x08 emitters (ptr array), +0x18 channels, +0x28 (ptr array, unknown),
            +0x38 modules
  EmitterResData: +0x00 name, +0x08 channels, +0x18 instance_channels (s11), +0x28 particle_channels (s12 record layout),
            +0x38 modules, +0x48 renderers, +0x58 compute variation table, +0x78 u32 CPU channel-storage size,
            +0x7c u32 instance-channel size, +0x80 u32 particle record stride
  module (ModuleBaseResData): +0x00 {ptr, n} type-hash list, +0x10 u64 type hash, +0x18 u32 version,
            u32 type id, +0x20 ptr type name, +0x28 ptr owner name
  channel (ChannelResData, 0x10 + payload): u64 FarmHash64("<owner>/<Module>/<Channel>"), u64 descriptor:
            bits 0-1 ?, 2-6 value type (TYPE_NAMES), 7-26 storage offset, 32-41 kind, 45-60 int16 / table index;
            kinds < 0x33 are constants (CONST_KINDS, decoded), the rest evaluators (not decoded)
  shader container (0x40): +0x00 ptr BNSH, +0x08 u32 size, +0x10 ptr name-string array, +0x20 ptr hash array,
            +0x28 u32 count
"""
import os, struct, sys, collections, json
_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or '.') != _HERE] + [_HERE]
import zs

M64 = 2 ** 64 - 1
K0, K1, K2 = 0xc3a5c85c97cb3127, 0xb492b66fbe98f273, 0x9ae16a3b2f90404f


def _rot(v, s): return v if s == 0 else ((v >> s) | (v << (64 - s))) & M64
def _sm(v): return v ^ (v >> 47)
def _l64(b, o): return struct.unpack_from('<Q', b, o)[0]
def _l32(b, o): return struct.unpack_from('<I', b, o)[0]
def _bswap(x): return int.from_bytes(x.to_bytes(8, 'little'), 'big')


def _h16(u, v, mul=0x9ddfea08eb382d69):
    a = ((u ^ v) * mul) & M64; a ^= a >> 47
    b = ((v ^ a) * mul) & M64; b ^= b >> 47
    return (b * mul) & M64


def _wh(s, o, a, b):
    w, x, y, z = (_l64(s, o + 8 * i) for i in range(4))
    a = (a + w) & M64; b = _rot((b + a + z) & M64, 21); c = a
    a = (a + x + y) & M64; b = (b + _rot(a, 44)) & M64
    return (a + z) & M64, (b + c) & M64


def _h32(s, o, mul, seed0=0, seed1=0):
    a = (_l64(s, o) * K1) & M64; b = _l64(s, o + 8); c = (_l64(s, o + 24) * mul) & M64; d = (_l64(s, o + 16) * K2) & M64
    u = (_rot((a + b) & M64, 43) + _rot(c, 30) + d + seed0) & M64; v = (a + _rot((b + K2) & M64, 18) + c + seed1) & M64
    a = _sm(((u ^ v) * mul) & M64)
    return _sm(((v ^ a) * mul) & M64)


def cityhash64(s):
    """The game's channel-path hash (f_80882590, label `cityhash64`): **FarmHash64 (farmhashxo::Hash64)**, which equals
    CityHash64 v1.1 only up to 32 bytes. 33-64 and 65-96 bytes are farmhashxo's H32 forms (read in the game's code),
    97-256 farmhashna. Names longer than 32 characters never matched with the CityHash form before slice 10."""
    n = len(s)
    if n <= 16:
        if n >= 8:
            mul = (K2 + n * 2) & M64; a = (_l64(s, 0) + K2) & M64; b = _l64(s, n - 8)
            return _h16((_rot(b, 37) * mul + a) & M64, ((_rot(a, 25) + b) * mul) & M64, mul)
        if n >= 4:
            mul = (K2 + n * 2) & M64
            return _h16((n + (_l32(s, 0) << 3)) & M64, _l32(s, n - 4), mul)
        if n:
            y = (s[0] + (s[n >> 1] << 8)) & 0xffffffff; z = (n + (s[n - 1] << 2)) & 0xffffffff
            return (_sm(((y * K2) ^ (z * 0xc949d7c7509e6557)) & M64) * K2) & M64
        return K2
    if n <= 32:
        mul = (K2 + n * 2) & M64; a = (_l64(s, 0) * K1) & M64; b = _l64(s, 8)
        c = (_l64(s, n - 8) * mul) & M64; d = (_l64(s, n - 16) * K2) & M64
        return _h16((_rot((a + b) & M64, 43) + _rot(c, 30) + d) & M64, (a + _rot((b + K2) & M64, 18) + c) & M64, mul)
    if n <= 64:
        mul0 = (K2 - 30) & M64; mul1 = (K2 - 30 + 2 * n) & M64
        return ((((_h32(s, n - 32, mul1) * mul1) & M64) + _h32(s, 0, mul0)) * mul1) & M64
    if n <= 96:
        mul0 = (K2 - 114) & M64; mul1 = (K2 - 114 + 2 * n) & M64
        h0 = _h32(s, 0, mul0); h1 = _h32(s, 32, mul1); h2 = _h32(s, n - 32, mul1, h0, h1)
        return ((h2 * 9 + (h0 >> 17) + (h1 >> 21)) * mul1) & M64
    if n > 256:
        raise ValueError('farmhash uo (> 256 bytes) not implemented')
    # farmhashna::Hash64 for 97..256 bytes (confirmed against >96-byte ParticleRotationEulerAngles channel hashes)
    x = 81; y = (81 * K1 + 113) & M64; z = (_sm((y * K2 + 113) & M64) * K2) & M64
    v = (0, 0); w = (0, 0); x = (x * K2 + _l64(s, 0)) & M64
    end = ((n - 1) // 64) * 64; last = n - 64; o = 0
    while True:
        x = (_rot((x + y + v[0] + _l64(s, o + 8)) & M64, 37) * K1) & M64
        y = (_rot((y + v[1] + _l64(s, o + 48)) & M64, 42) * K1) & M64
        x ^= w[1]; y = (y + v[0] + _l64(s, o + 40)) & M64; z = (_rot((z + w[0]) & M64, 33) * K1) & M64
        v = _wh(s, o, (v[1] * K1) & M64, (x + w[0]) & M64); w = _wh(s, o + 32, (z + w[1]) & M64, (y + _l64(s, o + 16)) & M64)
        z, x = x, z; o += 64
        if o == end: break
    mul = (K1 + ((z & 0xff) << 1)) & M64; o = last
    w = ((w[0] + ((n - 1) & 63)) & M64, w[1]); v = ((v[0] + w[0]) & M64, v[1]); w = ((w[0] + v[0]) & M64, w[1])
    x = (_rot((x + y + v[0] + _l64(s, o + 8)) & M64, 37) * mul) & M64
    y = (_rot((y + v[1] + _l64(s, o + 48)) & M64, 42) * mul) & M64
    x ^= (w[1] * 9) & M64; y = (y + v[0] * 9 + _l64(s, o + 40)) & M64; z = (_rot((z + w[0]) & M64, 33) * mul) & M64
    v = _wh(s, o, (v[1] * mul) & M64, (x + w[0]) & M64); w = _wh(s, o + 32, (z + w[1]) & M64, (y + _l64(s, o + 16)) & M64)
    z, x = x, z
    return _h16((_h16(v[0], w[0], mul) + _sm(y) * K0 + z) & M64, (_h16(v[1], w[1], mul) + x) & M64, mul)


def load_outer(raw):
    """The vsetb BYML: (esets, textures {guid: name}, ptcl bytes). BYML type 0xA2 = u32 size, u32 align, data."""
    d = zs.decompress(raw) if raw[:4] != b'YB\x05\x00' and raw[:2] != b'YB' else raw
    u32 = lambda o: _l32(d, o)
    def strtab(off):
        n = u32(off) >> 8
        return [d[off + u32(off + 4 + 4 * i):d.index(b'\0', off + u32(off + 4 + 4 * i))].decode() for i in range(n)]
    keys, strs = strtab(u32(4)), strtab(u32(8))
    def node(t, v):
        if t == 0xA0: return strs[v]
        if t in (0xA1, 0xA2):
            n = u32(v); s = v + (8 if t == 0xA2 else 4)
            align = u32(v + 4) if t == 0xA2 else 1
            s = (s + align - 1) // align * align if t == 0xA2 else s
            return d[s:s + n]
        if t in (0xC0, 0xC1): return cont(v)
        if t == 0xD5: return _l64(d, v)
        if t in (0xD1, 0xD3): return v
        return None
    def cont(off):
        t, n = d[off], u32(off) >> 8
        if t == 0xC0:
            ty = d[off + 4:off + 4 + n]; vo = off + 4 + ((n + 3) & ~3)
            return [node(ty[i], u32(vo + 4 * i)) for i in range(n)]
        return {keys[u32(off + 4 + 8 * i) & 0xffffff]: node(d[off + 4 + 8 * i + 3], u32(off + 4 + 8 * i + 4)) for i in range(n)}
    r = cont(u32(12))
    tex = {t['guid']: t['name'] for t in r.get('Textures', [])}
    return r.get('Esets', []), tex, r['PtclBin']


# f_812c6650: the constant table that "table" kinds index with descriptor bits 45-60 (image 0x83e7aaf8, 171 floats)
CONST_TABLE = [-0.9, -0.8, -0.75, -0.7, -0.6, -0.5, -0.4, -0.3, -0.25, -0.2, -0.1, -0.09, -0.08, -0.075, -0.07, -0.06,
               -0.05, -0.04, -0.03, -0.025, -0.02, -0.01, -0.0075, -0.005, -0.0025, -0.001, -0.0005, -0.0001, 0.0001,
               0.0002, 0.0003, 0.0004, 0.0005, 0.0006, 0.0007, 0.0008, 0.0009, 0.001, 0.002, 0.0025, 0.003, 0.004,
               0.005, 0.006, 0.007, 0.0075, 0.008, 0.009, 0.01, 0.02, 0.025, 0.03, 0.04, 0.05, 0.06, 0.07, 0.075,
               0.08, 0.09, 0.1, 0.11, 0.12, 0.13, 0.14, 0.15, 0.16, 0.17, 0.18, 0.19, 0.2, 0.21, 0.22, 0.23, 0.24,
               0.25, 0.26, 0.27, 0.28, 0.29, 0.3, 0.31, 0.32, 0.33, 0.34, 0.35, 0.36, 0.37, 0.38, 0.39, 0.4, 0.41,
               0.42, 0.43, 0.44, 0.45, 0.46, 0.47, 0.48, 0.49, 0.5, 0.51, 0.52, 0.53, 0.54, 0.55, 0.56, 0.57, 0.58,
               0.59, 0.6, 0.61, 0.62, 0.63, 0.64, 0.65, 0.66, 0.67, 0.68, 0.69, 0.7, 0.71, 0.72, 0.73, 0.74, 0.75,
               0.76, 0.77, 0.78, 0.79, 0.8, 0.81, 0.82, 0.83, 0.84, 0.85, 0.86, 0.87, 0.88, 0.89, 0.9, 0.91, 0.92,
               0.93, 0.94, 0.95, 0.96, 0.97, 0.98, 0.99, 0.999, 0.9999, 1.01, 1.02, 1.03, 1.04, 1.05, 1.06, 1.07,
               1.08, 1.09, 1.1, 1.2, 1.3, 1.4, 1.5, 1.6, 1.7, 1.8, 1.9, 2.5, 3.6]
assert len(CONST_TABLE) == 171 and CONST_TABLE[99] == 0.5 and CONST_TABLE[170] == 3.6

# Constant kinds (descriptor bits 32-41), from f_81337e80 (vfx_channel_constants_build) and f_812c6030 (Float3):
# the scalar comes from the payload (+0x10 f32), the signed int16 in bits 45-60 ("int"), or CONST_TABLE[bits 45-60]
# ("table"), and is splatted into the components named by the mask. Kinds >= 0x33 are evaluators (curves, random,
# functions) handled by per-kind functions; not decoded.
_M2 = ('x', 'y', 'xy')
_M3 = ('x', 'y', 'z', 'xy', 'yz', 'xz', 'xyz')
_M4I = ('x', 'y', 'z', 'w', 'xyzw')
_M4P = ('w', 'x', 'y', 'z', 'xyzw')      # payload group 0x29..0x2d: the order the code gives (0x29 -> w)
CONST_KINDS = {0x0: ('float', 'payload', 'x'), 0x1: ('float', 'int', 'x'), 0x2: ('float', 'table', 'x'),
               0x3: ('float2', 'inline', 'xy'), 0xd: ('float3', 'inline', 'xyz'), 0x23: ('float4', 'inline', 'xyzw'),
               0x2f: ('int', 'payload_u32', 'x'), 0x30: ('int', 'uint', 'x'), 0x31: ('bool', 'nonzero', 'x'),
               0x32: ('zero24', 'zero', '')}
for _i, _m in enumerate(_M2):
    CONST_KINDS[4 + _i] = ('float2', 'int', _m); CONST_KINDS[7 + _i] = ('float2', 'table', _m)
    CONST_KINDS[10 + _i] = ('float2', 'payload', _m)
for _i, _m in enumerate(_M3):
    CONST_KINDS[14 + _i] = ('float3', 'int', _m); CONST_KINDS[21 + _i] = ('float3', 'table', _m)
    CONST_KINDS[28 + _i] = ('float3', 'payload', _m)
for _i, (_a, _b) in enumerate(zip(_M4I, _M4P)):
    CONST_KINDS[0x24 + _i] = ('float4', 'int', _a); CONST_KINDS[0x29 + _i] = ('float4', 'payload', _b)
# descriptor bits 2-6 (value type); float2/float3 storage is 8/16 bytes (Navi's offsets)
TYPE_NAMES = {0: 'float', 1: 'float2', 2: 'float3', 3: 'float4', 6: 'int', 7: 'bool'}
_NCOMP = {'float': 1, 'float2': 2, 'float3': 3, 'float4': 4}


def const_value(b, p, desc):
    """The value of a constant channel (ChannelResData at p, descriptor desc), or None for an evaluator kind"""
    kind = (desc >> 32) & 0x3ff
    k = CONST_KINDS.get(kind)
    if not k: return None
    ty, src, mask = k
    arg = (desc >> 45) & 0xffff
    if src == 'inline': return list(struct.unpack_from('<%df' % _NCOMP[ty], b, p + 0x10))
    if src == 'payload_u32': return _l32(b, p + 0x10)
    if src == 'uint': return arg
    if src == 'nonzero': return arg != 0
    if src == 'zero': return 0
    v = struct.unpack_from('<f', b, p + 0x10)[0] if src == 'payload' else (
        float(arg - 0x10000 if arg & 0x8000 else arg) if src == 'int' else CONST_TABLE[arg])
    if ty == 'float': return v
    return [v if 'xyzw'[i] in mask else 0.0 for i in range(_NCOMP[ty])]


class Ptcl:
    def __init__(self, b):
        assert b[:4] == b'BFFH', b[:4]
        self.b = b
        self.size, self.align, first, _, nsec = struct.unpack_from('<IIIII', b, 8)
        self.type_name = self.cstr(_l32(b, 0x1c))
        self.sections = {}
        for i in range(nsec):
            h = first + 0x28 * i
            assert b[h:h + 4] == b'BFSI'
            off, size = struct.unpack_from('<II', b, h + 4)
            self.sections[self.cstr(h + 0x18)] = (off, size)
        self.root = self.sections['Default'][0]
        self.sp = self.sections.get('StringPool', (0, 0))

    def cstr(self, o): return self.b[o:self.b.index(b'\0', o)].decode('utf8', 'replace')
    def q(self, o): return _l64(self.b, o)
    def u(self, o): return _l32(self.b, o)
    def is_str(self, p): return self.sp[0] <= p < self.sp[0] + self.sp[1]
    def s(self, o):
        p = self.q(o)
        return self.cstr(p) if p and self.is_str(p) else None

    def arr(self, o):
        p, n, stride = self.q(o), self.u(o + 8), self.u(o + 12)
        return p, n, stride

    def ptrs(self, o):
        p, n, _ = self.arr(o)
        return [self.q(p + 8 * i) for i in range(n)] if p else []

    def inline(self, o):
        p, n, stride = self.arr(o)
        return [p + stride * i for i in range(n)] if p else []

    def channel(self, p):
        h, desc = self.q(p), self.q(p + 8)
        return {'hash': h, 'lo': desc & 3, 'type': (desc >> 2) & 31, 'offset': (desc >> 7) & 0xfffff,
                'kind': (desc >> 32) & 0x3ff, 'arg': desc >> 42, 'at': p, 'value': const_value(self.b, p, desc)}

    def module(self, p):
        return {'type': self.s(p + 0x20), 'type_id': self.u(p + 0x1c), 'version': self.u(p + 0x18),
                'type_hash': self.q(p + 0x10), 'owner': self.s(p + 0x28), 'at': p}

    def strings_in(self, start, end):
        out = []
        for o in range(start, end, 8):
            v = self.q(o)
            if v and self.is_str(v): out.append(self.cstr(v))
        return out

    def emitter(self, p):
        # +0x58/+0x60/+0x68 a one-entry table like the renderer's: name '_0' -> the compute container key (u64)
        cn, cv, cnt = self.q(p + 0x58), self.q(p + 0x60), self.u(p + 0x70)
        compute = [self.q(cv + 8 * i) for i in range(cnt)] if cv and cnt < 8 else []
        e = {'name': self.s(p), 'at': p, 'channels': [self.channel(c) for c in self.ptrs(p + 0x08)],
             'compute': ['%016x' % v for v in compute],
             'list18': len(self.ptrs(p + 0x18)), 'list28': len(self.ptrs(p + 0x28)),
             # +0x18 the emitter-instance channels (the s11 block), +0x28 the particle channels (the record layout)
             'instance_channels': [self.channel(c) for c in self.ptrs(p + 0x18)],
             'particle_channels': [self.channel(c) for c in self.ptrs(p + 0x28)],
             'modules': [self.module(m) for m in self.ptrs(p + 0x38)],
             'renderers': [self.module(r) for r in self.ptrs(p + 0x48)], 'storage': self.u(p + 0x78),
             'u7c': self.u(p + 0x7c), 'u80': self.u(p + 0x80)}
        for r in e['renderers']:
            # the renderer's strings up to the next object: texture guids, sampler names, mesh guid/name (inferred)
            r['strings'] = [s for s in self.strings_in(r['at'] + 0x30, r['at'] + 0x600) if s not in (e['name'],)]
            r['tables'] = self.renderer_tables(r['at'])
        return e

    def renderer_tables(self, a):
        """A Vfx2ParticleRenderer's three name tables at +0x30 / +0x50 / +0x70, each {u64 names, u64 values, u64 hashes,
        u32 n, u32 8}: shader variations (names '_0', '_1'; values u64), textures (names = sampler, values = texture guid
        string), mesh ('ParticleMesh' -> static-mesh guid string). +0x00 {ptr, n} is the renderer's list of 30 sub-module
        type hashes (the hash function is not CityHash64 of a name we know)."""
        out = {}
        for key, o in (('variations', 0x30), ('textures', 0x50), ('mesh', 0x70)):
            names, vals, n, st = self.q(a + o), self.q(a + o + 8), self.u(a + o + 0x18), self.u(a + o + 0x1c)
            if st != 8 or n > 64: return out
            ent = []
            for i in range(n):
                nm = self.cstr(self.q(names + 8 * i)) if self.is_str(self.q(names + 8 * i)) else None
                v = self.q(vals + 8 * i)
                ent.append((nm, self.cstr(v) if v and self.is_str(v) else '%016x' % v))
            out[key] = ent
        return out

    def esets(self):
        out = []
        for p in self.inline(self.root + 0x30):
            out.append({'name': self.s(p), 'at': p, 'emitters': [self.emitter(x) for x in self.ptrs(p + 0x08)],
                        'channels': [self.channel(c) for c in self.ptrs(p + 0x18)],
                        'modules': [self.module(m) for m in self.ptrs(p + 0x38)]})
        return out

    def shader_containers(self):
        out = []
        for slot in (0x60, 0x70):
            for p in self.inline(self.root + slot):
                bn, size, n = self.q(p), self.u(p + 8), self.u(p + 0x28)
                if not bn: continue    # (10 files have an empty +0x60 slot: compute only, no draw program)
                names = [self.cstr(self.q(self.q(p + 0x10) + 8 * i)) for i in range(n)] if self.q(p + 0x10) else []
                hashes = [self.q(self.q(p + 0x20) + 8 * i) for i in range(n)] if self.q(p + 0x20) else []
                # +0x18: u32 per key (the keys are sorted as strings): the BNSH variation index of that key
                index = [self.u(self.q(p + 0x18) + 4 * i) for i in range(n)] if self.q(p + 0x18) else []
                out.append({'slot': slot, 'bnsh': bn, 'size': size, 'keys': list(zip(names, hashes)),
                            'index': index, 'by_name': {nm: index[i] for i, nm in enumerate(names) if index},
                            'name': self.s(p + 0x38)})
        return out

    def variation_index(self, value_hex, slot=0x60):
        """A renderer's variation value (u64, as ptcl prints it in hex) -> the BNSH variation index in the file's draw
        (0x60) or compute (0x70) container: the container's key names are the u64s in decimal, +0x18 their indices"""
        if not hasattr(self, '_sc'): self._sc = self.shader_containers()
        for sc in self._sc:
            if sc['slot'] == slot:
                i = sc['by_name'].get(str(int(value_hex, 16)))
                if i is not None: return i
        return None

    def meshes(self):
        out = []
        for p in self.inline(self.root + 0x90):
            out.append({'at': p, 'strings': self.strings_in(p, p + 0x38) + self.strings_in(self.q(p + 0x08), self.q(p + 0x08) + 0x10)
                        + (self.strings_in(self.q(p + 0x28), self.q(p + 0x28) + 8) if self.q(p + 0x28) else [])})
        return out


def bnsh_summary(b, o):
    import bfsha
    bn = bfsha.Bnsh(b, o)
    stages = collections.Counter()
    for i in range(bn.n_variations):
        pr = bn.variation(i)
        if pr: stages.update(pr['stages'].keys())
    return {'variations': bn.n_variations, 'stages': dict(stages), 'compiler': hex(bn.compiler_version)}


def load_names(path):
    return [l.strip() for l in open(path) if l.strip()] if path else []


def name_channels(eset_or_emitter_name, modules, channels, ids):
    """Resolve channel hashes by trying <owner>/<Module>/<id> for every id in the list (ids may also be full
    "<Module>/<Channel>" paths). The names the modules look up by string are all in the executable: every identifier
    string of it x the emitter's module and renderer types names about 60 channels per emitter (the CPU-read module
    parameters and the record layout; work/handover/tools/vfx_channel_names.py --list makes such a list)."""
    want = {c['hash']: c for c in channels}
    for m in set(x['type'] for x in modules if x['type']) | {''}:
        for i in ids:
            s = '/'.join(x for x in (eset_or_emitter_name, m, i) if x)
            c = want.get(cityhash64(s.encode()))
            if c: c['name'] = s.split('/', 1)[1]


# Variation slots and DrawPass mapping (confirmed via gsys VfxSystemCallback 0x84b3ffb8: f_80559ea0, f_80559f70,
# f_8003bf90, f_8002e240, and f_80105170):
#   '_0' is the emitter's main pass; '_1' is a second pass drawn only for specific original DrawPass values:
#     - DrawPass 21, 26, 28 remap to effective passes 22 (960x540 prepass rt 35), 1 (scene XLU rt 0), 7 (after-DOF
#       full-res rt 50/60, auto-switching to pass 6 before-DOF past dof_dist + NSurface/AfterDofAutoSwitchDist), AND
#       also draw '_1' in the 960x540 half-res particle pass (rt 42/50). Plain DrawPass 1, 7, 22 draw '_0' only.
#     - DrawPass 5 (sky cloud, 960x540 rt 37) also draws '_1' into the 128x128 env cube map (rt 4) unless
#       NSurface/DisableCubeMapDraw is true.
#     - DrawPass 12, 13 (opaque/alphatest scene rt 0) draw '_1' in the depth pass (keeping IsZBufferWriteEnabled) and
#       '_0' in the colour pass (depth write overridden off via f_80105ec0).
PASS_OF_VARIATION = {'_0': 'main pass', '_1': 'second pass'}
DRAW_PASS_NAMES = {1: 'scene_xlu', 3: 'mid_fog_half', 5: 'sky_cloud+cubemap', 6: 'before_dof', 7: 'after_dof',
                   12: 'scene_opa', 13: 'scene_mask', 21: 'fog_prepass+half', 22: 'fog_prepass',
                   26: 'scene_xlu+half', 28: 'after_dof+half'}

# Render state from the renderer's channels, as RendererModuleVfx2ParticleResource's init (f_8128e0c0) builds its
# nn::gfx states (the same code in the HistoricalStripe1/2 and StripeConnection inits). The channels are the emitter's
# own (+0x08 list), hashed as "<emitter>/<renderer type>/<path>" (the renderer's lookup f_812557a0 prefixes its
# ResData +0x20 type name, the emitter's f_8126a6a0 its name; FarmHash64, see cityhash64). render_state() reads them.
#   BlendType -> (src colour, dst colour, colour op, src alpha, dst alpha, alpha op), Vulkan names; any other value
#   leaves the target's factors zero. IsBlendEnabled sets the enable bit.
BLEND_TYPES = {0: ('SRC_ALPHA', 'ONE_MINUS_SRC_ALPHA', 'ADD', 'ONE', 'ONE_MINUS_SRC_ALPHA', 'ADD'),     # normal
               1: ('SRC_ALPHA', 'ONE', 'ADD', 'ONE', 'ONE', 'ADD'),                                     # additive
               2: ('SRC_ALPHA', 'ONE', 'REVERSE_SUBTRACT', 'ONE', 'ONE', 'REVERSE_SUBTRACT'),           # subtractive
               3: ('ZERO', 'SRC_COLOR', 'ADD', 'ZERO', 'SRC_COLOR', 'ADD'),                             # multiply
               4: ('ONE_MINUS_DST_COLOR', 'ONE', 'ADD', 'ONE_MINUS_DST_COLOR', 'ONE', 'ADD'),           # screen
               5: ('ONE', 'ONE_MINUS_SRC_ALPHA', 'ADD', 'ONE', 'ONE_MINUS_SRC_ALPHA', 'ADD')}           # premultiplied
#   ZBufferTestPassType -> compare op (values >= 8: NEVER); IsZBufferTestEnabled / IsZBufferWriteEnabled the enables
Z_TEST_PASS = ['NEVER', 'ALWAYS', 'EQUAL', 'NOT_EQUAL', 'LESS', 'LESS_OR_EQUAL', 'GREATER', 'GREATER_OR_EQUAL']
#   DisplaySurfaceType -> cull mode (0 both faces drawn, 1 front only, 2 back only)
DISPLAY_SURFACE_CULL = {0: 'NONE', 1: 'BACK', 2: 'FRONT'}


RENDER_STATE_PATHS = ('RenderSettings/IsBlendEnabled', 'RenderSettings/BlendType', 'RenderSettings/IsZBufferTestEnabled',
                      'RenderSettings/ZBufferTestPassType', 'RenderSettings/IsZBufferWriteEnabled',
                      'DisplaySurfaceType/DisplaySurfaceType', 'DrawPass/DrawPass',
                      'ParticleRenderingEnabled/IsParticleRenderingEnabled')


def render_state(e, r):
    """A renderer's render-state channels (None when absent: the game keeps its default) and the decoded state"""
    by_hash = {c['hash']: c for c in e['channels']}
    raw = {}
    for path in RENDER_STATE_PATHS:
        c = by_hash.get(cityhash64(f'{e["name"]}/{r["type"]}/{path}'.encode()))
        raw[path.split('/')[1]] = c['value'] if c else None
    bt = raw['BlendType']
    blend = 'off' if raw['IsBlendEnabled'] is False else (
        f'{bt} ' + ('normal', 'additive', 'subtractive', 'multiply', 'screen', 'premultiplied', '?')[min(bt, 6)]
        + ' ' + '/'.join(BLEND_TYPES.get(bt, ('?',))[:2]) if isinstance(bt, int) else '?')
    zt = raw['ZBufferTestPassType']
    depth = ('test ' + (Z_TEST_PASS[zt] if isinstance(zt, int) and zt < 8 else str(zt))
             if raw['IsZBufferTestEnabled'] else 'test off') + (', write' if raw['IsZBufferWriteEnabled'] else ', no write')
    ds = raw['DisplaySurfaceType']
    dp = raw['DrawPass']
    dp_str = f'{dp} ({DRAW_PASS_NAMES[dp]})' if dp in DRAW_PASS_NAMES else str(dp)
    return raw, (f'blend {blend}; depth {depth}; cull {DISPLAY_SURFACE_CULL.get(ds, ds)} (DisplaySurfaceType {ds});'
                 f' DrawPass {dp_str}')


def stage_keys(blob, p, idx, slot=0x60):
    """The renderer's code keys (FNV-1a 64 of the 0xd8 control bytes, then the code; tools/dump/pass_manifest.py) of
    one variation's stages, VS/FS (or the compute stage), as the drawlog prints them. Pure Python: slow."""
    import bfsha, pass_manifest
    sc = [s for s in p.shader_containers() if s['slot'] == slot][0]
    pr = bfsha.Bnsh(blob, sc['bnsh']).variation(idx)
    order = ('compute',) if slot == 0x70 else ('vertex', 'fragment')
    return ['%016x' % pass_manifest.code_key(pr['stages'][s]['ctrl'], pr['stages'][s]['code'])
            for s in order if s in pr['stages']]


def dump(path, verbose=False, ids=(), extract=None, keys=False):
    esets, tex, blob = load_outer(open(path, 'rb').read())
    p = Ptcl(blob)
    print(f'{os.path.basename(path)}: {p.type_name}, {len(blob)} bytes, sections '
          + ', '.join(f'{k} 0x{o:x}+0x{s:x}' for k, (o, s) in p.sections.items()))
    print(f'  textures (by guid, in romfs Tex/): {len(tex)}: ' + ', '.join(tex.values()))
    for sc in p.shader_containers():
        print(f'  shader container +0x{sc["slot"]:x}: BNSH 0x{sc["bnsh"]:x} size 0x{sc["size"]:x} {bnsh_summary(blob, sc["bnsh"])}'
              f' keys {len(sc["keys"])}')
        if extract:
            os.makedirs(extract, exist_ok=True)
            fn = os.path.join(extract, f'{os.path.basename(path).split(".")[0]}_{sc["slot"]:x}_{sc["bnsh"]:x}.bnsh')
            open(fn, 'wb').write(blob[sc['bnsh']:sc['bnsh'] + sc['size']])
    for m in p.meshes():
        print(f'  mesh 0x{m["at"]:x}: {m["strings"]}')
    for es in p.esets():
        print(f'  eset {es["name"]}: {len(es["emitters"])} emitters, {len(es["channels"])} channels, modules '
              + ', '.join(m['type'] or '?' for m in es['modules']))
        if ids: name_channels(es['name'], es['modules'], es['channels'], ids)
        for e in es['emitters']:
            kinds = collections.Counter(c['kind'] for c in e['channels'])
            print(f'    emitter {e["name"]}: {len(e["channels"])} channels (kinds '
                  + ' '.join(f'{k:#x}:{n}' for k, n in sorted(kinds.items())) + f'), storage 0x{e["storage"]:x}'
                  f' {e["u7c"]:#x} {e["u80"]:#x}')
            print('      modules: ' + ', '.join(m['type'] or '?' for m in e['modules']))
            for r in e['renderers']:
                named = [tex.get(int(s), s) if s.isdigit() else s for s in r['strings']]
                print(f'      renderer {r["type"]} (id {r["type_id"]:#x}): {named}')
                for k, ent in r.get('tables', {}).items():
                    print(f'        {k}: ' + ', '.join(f'{n}={tex.get(int(v), v) if v.isdigit() else v}' for n, v in ent))
                if r['type'] in ('Vfx2ParticleRenderer', 'HistoricalStripe1Renderer', 'HistoricalStripe2Renderer'):
                    print('        state: ' + render_state(e, r)[1])
                for n, v in r.get('tables', {}).get('variations', []):
                    idx = p.variation_index(v)
                    line = f'        draw {n} ({PASS_OF_VARIATION.get(n, "?")}): draw variation {idx}'
                    if keys and idx is not None: line += ' codes ' + '/'.join(stage_keys(blob, p, idx))
                    print(line)
            for v in e['compute']:
                idx = p.variation_index(v, 0x70)
                line = f'      compute: variation {idx}'
                if keys and idx is not None: line += ' code ' + '/'.join(stage_keys(blob, p, idx, 0x70))
                print(line)
            if verbose:
                if ids: name_channels(e['name'], e['modules'] + e['renderers'],
                                      e['channels'] + e['instance_channels'] + e['particle_channels'], ids)
                for key in ('instance_channels', 'particle_channels'):
                    print(f'      {key}: ' + ', '.join(f'+0x{c["offset"]:x} {TYPE_NAMES.get(c["type"], c["type"])}'
                                                     + (f' {c["name"]}' if 'name' in c else '') for c in e[key]))
                for c in e['channels']:
                    v = c['value']
                    v = ('(' + ', '.join('%g' % x for x in v) + ')') if isinstance(v, list) else (
                        '%g' % v if isinstance(v, float) else str(v) if v is not None else 'evaluator')
                    print(f'        ch 0x{c["at"]:x} {c["hash"]:016x} {TYPE_NAMES.get(c["type"], c["type"])} off 0x{c["offset"]:x}'
                          f' kind {c["kind"]:#x} = {v} {c.get("name", "")}')


def census(d):
    import glob
    files = sorted(glob.glob(os.path.join(d, '*.vsetb.byml.zs')))
    n = collections.Counter(); mods = collections.Counter(); rend = collections.Counter(); kinds = collections.Counter()
    for f in files:
        try:
            esets, tex, blob = load_outer(open(f, 'rb').read()); p = Ptcl(blob)
            n['files'] += 1; n['textures'] += len(tex)
            for sc in p.shader_containers():
                n['shader_containers'] += 1; n['shader_variations'] += bnsh_summary(blob, sc['bnsh'])['variations']
            n['meshes'] += len(p.meshes())
            for es in p.esets():
                n['esets'] += 1; mods.update(m['type'] for m in es['modules'])
                for e in es['emitters']:
                    n['emitters'] += 1; n['channels'] += len(e['channels'])
                    mods.update(m['type'] for m in e['modules']); rend.update(r['type'] for r in e['renderers'])
                    kinds.update(c['kind'] for c in e['channels'])
        except Exception as ex:
            n['errors'] += 1; print('error', os.path.basename(f), ex, file=sys.stderr)
    print(json.dumps({'counts': n, 'renderers': rend.most_common(), 'kinds': {hex(k): v for k, v in sorted(kinds.items())},
                      'modules': mods.most_common()}, indent=1))


if __name__ == '__main__':
    a = sys.argv[1:]
    if a and a[0] == '--census':
        census(a[1]); sys.exit()
    ids = load_names(a[a.index('--names') + 1]) if '--names' in a else []
    ex = a[a.index('--extract') + 1] if '--extract' in a else None
    dump(a[0], '-v' in a, ids, ex, '--keys' in a)
