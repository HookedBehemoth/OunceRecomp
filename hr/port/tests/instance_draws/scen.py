# The scenario grid shared by emu.py (the game's code) and port.cpp (the port, via scen.txt).
import itertools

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
