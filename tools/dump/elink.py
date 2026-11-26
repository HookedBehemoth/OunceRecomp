# ELink2 (romfs ELink2/elink2.Product.110.belnk.zs, magic XLNK, version 0x24): per user (an actor name, e.g.
# EftLoc_Hyrule_Fog_DeathMountain_00), its asset call tables and the effect (eset) names their asset params give.
# Layout read from the file (docs/graphics/vfx-sim.md "The ELink"); C for the bytes, I for the field names:
#   header: +0x48 u32 user count; +0x60 the users' CRC32 name hashes (sorted u32), then (8-aligned) u64 offsets
#   user (at its offset): +0x08 u32 call-table count, +0x0c u32 asset count; the call tables (0x30 bytes each) start
#     at the first entry whose key is a name-table string (+0x40 / +0x48 / +0x4c in the users seen)
#   call table (0x30): +0x00 u64 key name (name table offset), +0x08 u16 asset id (0xffff: a container), u16 flag,
#     +0x10 s32 parent index, +0x14 u32 guid, +0x18 u32 key hash, +0x20 u64 param position, +0x28 u64 condition (-1)
#   asset param set: at param position + ASSET_PARAM_BASE: u32 mask words then u32 values; a value with high byte 1 is
#     a name-table string (bits 0-23)
#   condition table: header +0x50 (u64); name table: header +0x58 (u64)
# Usage: python3 -I elink.py <belnk.zs> <user> ...    (zs-compressed or raw; each asset's params decoded)
import struct, sys, zlib, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import zs

ASSET_PARAM_BASE = 0x4640   # I: found on six users (the eset string sits 0x4c past position + 0x4640 for each)


class ELink:
    def __init__(self, raw):
        d = raw if raw[:4] == b'XLNK' else zs.decompress(raw)
        assert d[:4] == b'XLNK', 'not XLNK'
        self.d = d
        self.n_users = struct.unpack_from('<I', d, 0x48)[0]
        self.names = struct.unpack_from('<Q', d, 0x58)[0]
        self.conditions = struct.unpack_from('<Q', d, 0x50)[0]
        self.hashes = struct.unpack_from(f'<{self.n_users}I', d, 0x60)
        self.offs_at = (0x60 + 4 * self.n_users + 7) & ~7

    def name(self, rel):
        o = self.names + rel
        if not (self.names <= o < len(self.d)): return None
        return self.d[o:self.d.index(b'\0', o)].decode('utf8', 'replace')

    def user(self, user):
        h = zlib.crc32(user.encode())
        if h not in self.hashes: return None
        i = self.hashes.index(h)
        o = struct.unpack_from('<Q', self.d, self.offs_at + 8 * i)[0]
        end = struct.unpack_from('<Q', self.d, self.offs_at + 8 * (i + 1))[0] if i + 1 < self.n_users else len(self.d)
        n_call, n_asset = struct.unpack_from('<2I', self.d, o + 8)
        # the call tables end at the user's last bytes (a trailing u32 list after them in containers' users)
        start = None
        for t in range(o + 0x10, end - 0x30 * n_call + 1, 4):
            if all(self._is_call(t + 0x30 * k) for k in range(n_call)):
                start = t
                break
        calls = []
        for k in range(n_call if start is not None else 0):
            c = start + 0x30 * k
            key, aid, flag, dur, parent, guid, khash, _, ppos, cond = struct.unpack_from('<QHHiiIIIQq', self.d, c)
            ent = {'key': self.name(key), 'asset_id': aid, 'flag': flag, 'parent': parent, 'param': ppos, 'cond': cond}
            if aid != 0xffff: ent['strings'] = self.param_strings(ppos)
            calls.append(ent)
        return {'offset': o, 'calls': n_call, 'assets': n_asset, 'tables': calls}

    def _is_call(self, c):
        key, aid, flag, dur, parent = struct.unpack_from('<QHHii', self.d, c)
        if not (key < 0x100000 and self.name(key) not in (None, '') and -1 <= parent < 64 and flag < 0x100): return False
        if aid == 0xffff: return True
        ppos = struct.unpack_from('<Q', self.d, c + 0x20)[0]   # (an asset's param set starts with its own key)
        st = self.param_strings(ppos)
        return bool(st) and st[0] == self.name(key)

    def params(self, pos):
        """the asset param set at pos (docs/graphics/vfx-sim.md "The eset's matrix", Asset params): [(name, type, value)];
        value: the direct value (float for type 1), the name-table string, or 'ref<k>:<index>' for a reference"""
        defs = getattr(self, '_defs', None)
        if defs is None:
            cstr = lambda o: self.d[o:self.d.index(b'\0', o)].decode('utf8', 'replace')
            defs = self._defs = [(cstr(0x4300 + n), t) for n, t, _ in struct.iter_unpack('<QQQ', self.d[0x3be0:0x3be0 + 76 * 0x18])]
        o = pos + ASSET_PARAM_BASE
        mask = struct.unpack_from('<Q', self.d, o)[0]
        o += 8
        out = []
        for b in range(64):
            if not mask >> b & 1: continue
            w = struct.unpack_from('<I', self.d, o)[0]
            o += 4
            nm, ty = defs[4 + b] if 4 + b < len(defs) else ('?', -1)
            hb, v = w >> 24, w & 0xffffff
            if hb == 0:
                raw4 = struct.unpack_from('<I', self.d, 0x5ee34 + 4 * v)[0]
                val = struct.unpack('<f', struct.pack('<I', raw4))[0] if ty == 1 else raw4
            elif hb == 1: val = self.name(v)
            else: val = 'ref%d:%#x' % (hb, v)
            out.append((nm, ty, val))
        return out

    def param_strings(self, pos):
        o = pos + ASSET_PARAM_BASE
        out = []
        for j in range(o, min(o + 0x40, len(self.d) - 4), 4):
            w = struct.unpack_from('<I', self.d, j)[0]
            if w >> 24 == 1:
                s = self.name(w & 0xffffff)
                if s: out.append(s)
        return out


if __name__ == '__main__':
    e = ELink(open(sys.argv[1], 'rb').read())
    for u in sys.argv[2:]:
        r = e.user(u)
        print(u, 'not a user' if r is None else '')
        if r:
            for t in r['tables']:
                print('  ', t)
                if t['asset_id'] != 0xffff:
                    print('      params:', ', '.join('%s=%s' % (n, v) for n, _, v in e.params(t['param'])))
