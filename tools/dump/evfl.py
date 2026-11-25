"""Minimal BFEVFL (event flow, version 4) reader: a file's first flowchart, its actors, entry points and events, with
the byte offsets a same-size patch needs. Layout read from OoT's files (Event/EventFlow/*.bfevfl.zs); only what the
tools use is decoded.

    import evfl; f = evfl.load(zs.decompress(open(path, 'rb').read())); print(evfl.to_text(f))
    usage: python -I tools/dump/evfl.py <file.bfevfl[.zs]>

Offsets are into the decompressed file; pointers are file offsets (the file is stored unrelocated).
  flowchart (pointer array at file +0x28): 'EVFL', counts at +0x10 (actors, actions, queries, events, entry points),
      name +0x20, actors +0x28, events +0x30, entry point dictionary +0x38, entry points +0x40
  actor (0x38 bytes): name +0x00, actions +0x18 / queries +0x20 (arrays of string pointers), counts +0x30, +0x32
  event (0x30 bytes): name +0x00, type +0x08 (0 action, 1 switch, 2 fork, 3 join, 4 subflow);
      action: next +0x0a, actor +0x0c, action +0x0e, parameters +0x10; switch: cases +0x0a, actor +0x0c, query +0x0e
  entry point (0x20 bytes): main event +0x1c
  container (parameters): type u8, count u16 +0x02, dictionary +0x08, item pointers +0x10; an item's value at +0x10
      (item types 2 int, 3 bool, 4 float, 5 string, 7/8/9 int/bool/float arrays, 10 string array)
"""
import struct, sys


class Flow:
    pass


def load(d):
    U16 = lambda p: struct.unpack_from('<H', d, p)[0]
    U64 = lambda p: struct.unpack_from('<Q', d, p)[0]

    def S(p):
        return d[p + 2:p + 2 + U16(p)].decode('utf8', 'replace') if p else ''

    def dic(p):
        n = struct.unpack_from('<i', d, p + 4)[0]
        return [S(U64(p + 8 + 16 * (i + 1) + 8)) for i in range(n)]

    def container(p):
        """{name: (type, value, value offset)}"""
        out = {}
        if not p:
            return out
        names = dic(U64(p + 8))
        for i in range(U16(p + 2)):
            q = U64(p + 0x10 + 8 * i)
            t, n, v = d[q], U16(q + 2), q + 0x10
            val = {2: lambda: struct.unpack_from('<i', d, v)[0], 3: lambda: bool(struct.unpack_from('<I', d, v)[0]),
                   4: lambda: struct.unpack_from('<f', d, v)[0], 5: lambda: S(U64(v)),
                   7: lambda: list(struct.unpack_from('<%di' % n, d, v)),
                   8: lambda: [bool(x) for x in struct.unpack_from('<%dI' % n, d, v)],
                   9: lambda: list(struct.unpack_from('<%df' % n, d, v)),
                   10: lambda: [S(U64(v + 8 * k)) for k in range(n)]}.get(t, lambda: None)()
            out[names[i] if i < len(names) else str(i)] = (t, val, v)
        return out

    if d[:6] != b'BFEVFL':
        raise ValueError('not a BFEVFL file')
    f = Flow()
    fc = U64(U64(0x28))
    if d[fc:fc + 4] != b'EVFL':
        raise ValueError('no EVFL flowchart')
    nact, _, _, nev, nent = struct.unpack_from('<5H', d, fc + 0x10)
    f.name = S(U64(fc + 0x20))
    f.actors = []
    for i in range(nact):
        a = U64(fc + 0x28) + 0x38 * i
        f.actors.append({'name': S(U64(a)),
                         'actions': [S(U64(U64(a + 0x18) + 8 * k)) for k in range(U16(a + 0x30))],
                         'queries': [S(U64(U64(a + 0x20) + 8 * k)) for k in range(U16(a + 0x32))]})
    f.entries = {}
    for i, name in enumerate(dic(U64(fc + 0x38))):
        p = U64(fc + 0x40) + 0x20 * i
        f.entries[name] = {'main': U16(p + 0x1c), 'main_off': p + 0x1c}
    f.events = []
    for i in range(nev):
        p = U64(fc + 0x30) + 0x30 * i
        e = {'index': i, 'name': S(U64(p)), 'type': d[p + 8], 'off': p, 'next': None}
        if e['type'] in (0, 1):
            actor = f.actors[U16(p + 0xc)]
            what = actor['actions' if e['type'] == 0 else 'queries']
            k = U16(p + 0xe)
            e['call'] = '%s.%s' % (actor['name'], what[k] if k < len(what) else k)
            e['params'] = container(U64(p + 0x10))
            if e['type'] == 0:
                e['next'], e['next_off'] = U16(p + 0xa), p + 0xa
        elif e['type'] == 4:
            e['call'] = 'subflow %s/%s' % (S(U64(p + 0x18)), S(U64(p + 0x20)))
            e['next'], e['next_off'] = U16(p + 0xa), p + 0xa
        f.events.append(e)
    return f


def to_text(f):
    lines = ['flowchart %s' % f.name]
    for n, e in f.entries.items():
        lines.append('entry %s -> %d' % (n, e['main']))
    for e in f.events:
        params = {k: v[1] for k, v in e.get('params', {}).items()}
        nxt = '' if e['next'] is None else ' -> %s' % ('end' if e['next'] == 0xffff else e['next'])
        lines.append('%d %s type %d %s%s %s' % (e['index'], e['name'], e['type'], e.get('call', ''), nxt, params or ''))
    return '\n'.join(lines)


if __name__ == '__main__':
    import os
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import zs
    print(to_text(load(zs.decompress(open(sys.argv[1], 'rb').read()))))
