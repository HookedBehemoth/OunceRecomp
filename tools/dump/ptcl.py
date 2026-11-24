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
  EmitterResData: +0x00 name, +0x08 channels, +0x18 / +0x28 (ptr arrays, unknown), +0x38 modules, +0x48 renderers,
            +0x78 u32 channel-storage size (inferred)
  module (ModuleBaseResData): +0x00 {ptr, n} type-hash list, +0x10 u64 type hash, +0x18 u32 version,
            u32 type id, +0x20 ptr type name, +0x28 ptr owner name
  channel (ChannelResData, 0x10 + payload): u64 CityHash64("<owner>/<Module>/<Channel>"), u64 descriptor:
            bits 0-1 ?, 2-6 value type, 7-26 storage offset, 32-41 evaluator kind, 42-63 evaluator argument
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


def cityhash64(s):
    """CityHash64 v1.1, the hash the game (f_80882590) applies to "<owner>/<Module>/<Channel>" channel paths"""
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
        mul = (K2 + n * 2) & M64; a = (_l64(s, 0) * K2) & M64; b = _l64(s, 8); c = _l64(s, n - 24)
        d = _l64(s, n - 32); e = (_l64(s, 16) * K2) & M64; f = (_l64(s, 24) * 9) & M64; g = _l64(s, n - 8)
        h = (_l64(s, n - 16) * mul) & M64
        u = (_rot((a + g) & M64, 43) + (_rot(b, 30) + c) * 9) & M64; v = ((((a + g) & M64) ^ d) + f + 1) & M64
        w = (_bswap(((u + v) * mul) & M64) + h) & M64; x = (_rot((e + f) & M64, 42) + c) & M64
        y = ((_bswap(((v + w) * mul) & M64) + g) * mul) & M64; z = (e + f + c) & M64
        a = (_bswap(((x + z) * mul + y) & M64) + b) & M64; b = (_sm(((z + a) * mul + d + h) & M64) * mul) & M64
        return (b + x) & M64
    x = _l64(s, n - 40); y = (_l64(s, n - 16) + _l64(s, n - 56)) & M64
    z = _h16((_l64(s, n - 48) + n) & M64, _l64(s, n - 24))
    v = _wh(s, n - 64, n, z); w = _wh(s, n - 32, (y + K1) & M64, x); x = (x * K1 + _l64(s, 0)) & M64
    ln = (n - 1) & ~63; o = 0
    while True:
        x = (_rot((x + y + v[0] + _l64(s, o + 8)) & M64, 37) * K1) & M64
        y = (_rot((y + v[1] + _l64(s, o + 48)) & M64, 42) * K1) & M64
        x ^= w[1]; y = (y + v[0] + _l64(s, o + 40)) & M64; z = (_rot((z + w[0]) & M64, 33) * K1) & M64
        v = _wh(s, o, (v[1] * K1) & M64, (x + w[0]) & M64); w = _wh(s, o + 32, (z + w[1]) & M64, (y + _l64(s, o + 16)) & M64)
        z, x = x, z; o += 64; ln -= 64
        if not ln: break
    return _h16((_h16(v[0], w[0]) + _sm(y) * K1 + z) & M64, (_h16(v[1], w[1]) + x) & M64)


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


# evaluator kinds seen in the descriptor bits 32-41 (meaning inferred, see vfx.md)
KIND_NOTES = {0x1: 'const?', 0x2: 'curve/random?', 0xd: 'inline const', 0xf: 'expr?', 0x14: 'default?'}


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
                'kind': (desc >> 32) & 0x3ff, 'arg': desc >> 42, 'at': p}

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
        e = {'name': self.s(p), 'at': p, 'channels': [self.channel(c) for c in self.ptrs(p + 0x08)],
             'list18': len(self.ptrs(p + 0x18)), 'list28': len(self.ptrs(p + 0x28)),
             'modules': [self.module(m) for m in self.ptrs(p + 0x38)],
             'renderers': [self.module(r) for r in self.ptrs(p + 0x48)], 'storage': self.u(p + 0x78),
             'u7c': self.u(p + 0x7c), 'u80': self.u(p + 0x80)}
        for r in e['renderers']:
            # the renderer's strings up to the next object: texture guids, sampler names, mesh guid/name (inferred)
            r['strings'] = [s for s in self.strings_in(r['at'] + 0x30, r['at'] + 0x600) if s not in (e['name'],)]
        return e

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
                out.append({'slot': slot, 'bnsh': bn, 'size': size, 'keys': list(zip(names, hashes)),
                            'name': self.s(p + 0x38)})
        return out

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
    """Resolve channel hashes by trying <owner>/<Module>/<id> for every id in the list"""
    want = {c['hash']: c for c in channels}
    for m in set(x['type'] for x in modules if x['type']) | {''}:
        for i in ids:
            s = '/'.join(x for x in (eset_or_emitter_name, m, i) if x)
            c = want.get(cityhash64(s.encode()))
            if c: c['name'] = s.split('/', 1)[1]


def dump(path, verbose=False, ids=(), extract=None):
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
            if verbose:
                if ids: name_channels(e['name'], e['modules'], e['channels'], ids)
                for c in e['channels']:
                    print(f'        ch 0x{c["at"]:x} {c["hash"]:016x} type {c["type"]} off 0x{c["offset"]:x} kind {c["kind"]:#x}'
                          f' arg {c["arg"]:#x} {c.get("name", "")}')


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
    dump(a[0], '-v' in a, ids, ex)
