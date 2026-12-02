# The scenario grid shared by emu.py (the game's code) and port.cpp (the port, via scen.txt).
import itertools

# The 64 per-instance draws by key (instance_draws/emu.py): gate | list << 1 | selects >> 5 << 2; 0: inline in the loops
TABLE = [
    0, 0, 0x836a8e40, 0x836a9000, 0x836a91b0, 0x836a9360, 0x836a9520, 0x836a97d0,
    0x836a9a90, 0x836a9c40, 0x836a9e00, 0x836aa0b0, 0x836aa370, 0x836aa520, 0x836aa6e0, 0x836aa990,
    0x836aac50, 0x836aae40, 0x836ab040, 0x836ab450, 0x836ab840, 0x836abc80, 0x836ac0d0, 0x836ac720,
    0x836acd80, 0x836ad0e0, 0x836ad450, 0x836ad8d0, 0x836add60, 0x836ae0c0, 0x836ae430, 0x836ae8b0,
    0x836aed40, 0x836aef40, 0x80523890, 0x836af150, 0x836af560, 0x836af9b0, 0x836afe10, 0x836b0470,
    0x836b0b40, 0x836b0eb0, 0x836b1230, 0x836b16c0, 0x836b1b50, 0x836b1ec0, 0x836b2240, 0x836b26e0,
    0x836b2b70, 0x836b2e90, 0x836b31c0, 0x836b3720, 0x836b3c60, 0x836b41f0, 0x836b4790, 0x836b4f30,
    0x836b56e0, 0x836b5b70, 0x836b6010, 0x836b65b0, 0x836b6b60, 0x836b6ff0, 0x836b7490, 0x836b7a30,
]

def bits(key):
    return dict(gate=key & 1, lst=key & 2, pq=key & 4, s20=key & 8, s40=key & 16, s80=key & 32)

def index_of(s):
    return (s['per_view'] * s['view'] + s['shape']) & 0xffffffff

def scenarios(key):
    b = bits(key)
    out = []
    has_q = b['s20'] or b['s40'] or b['s80']
    has_c = b['pq'] and not b['s20']
    for lod, view, per_view, fc in itertools.product((1, 2), (1, 34), (4, 0xffffffff), (200, 10, 7)):
        for q in ((0, 1) if has_q else (0,)):
            for c in ((0, 1) if has_c else (0,)):
                for near in ((0, 1 << (view & 31)) if c else (0,)):
                    s = dict(lod=lod, lod_count=2, view=view, per_view=per_view, flag_count=fc, shape=2, q=q, c=c,
                             near=near, gidx=7, slots=5)
                    idx = index_of(s)
                    idx_s = idx - (1 << 32) if idx >= 1 << 31 else idx
                    for c0, c8 in (('null', -1), ('null', idx_s), ('Q', idx_s), ('Q', 0), ('C', 0), ('C', idx_s),
                                   ('O', 3)):
                        t = dict(s, c0=c0, c8=c8)
                        t['id'] = 'lod%d v%d pv%x fc%d q%d c%d n%x %s/%d' % (lod, view, per_view, fc, q, c, near, c0, c8)
                        out.append(t)
    return out

def args_of(key, s, blocks):
    b = bits(key)
    a = []
    if b['gate']: a.append(s['gidx'])
    if b['pq'] and not b['s20']: a.append(blocks['C'] if s['c'] else 0)
    if b['s20'] or b['s40'] or b['s80']: a.append(blocks['Q'] if s['q'] else 0)
    if b['s80']: a.append(s['slots'])
    a.append(s['lod'] & 0xffffffff)
    return a

if __name__ == '__main__':
    # scen.txt for port.cpp: key and the fields
    for key in range(3, 64):
        for s in scenarios(key):
            print(key, s['lod'], s['lod_count'], s['view'], s['per_view'], s['flag_count'], s['shape'], s['q'], s['c'],
                  s['near'], s['gidx'], s['slots'], s['c0'], s['c8'], s['id'].replace(' ', '_'))
