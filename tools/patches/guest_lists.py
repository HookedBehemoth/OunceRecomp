#!/usr/bin/env python3
"""Removes guest(...) from every PATCH_FUNC / PATCH_FUNC_SYM, and an sp operand that only served it (also from a
PATCH_AT with guest(...), whose list stays, and from its PATCH_AT_SITE rows). An sp that the body reads stays.
guest_lists.py <checkout> [file...]   (no file: games/*/patches/*.c). A second run changes nothing."""
import re, sys, glob
def close(s, i):
    c, e = 0, {'(': ')', '{': '}'}[s[i]]
    o = s[i]
    while True:
        if s[i] in '"\'' :
            q = s[i]; i += 1
            while s[i] != q: i += 2 if s[i] == '\\' else 1
        elif s.startswith('/*', i): i = s.index('*/', i + 2) + 1
        elif s.startswith('//', i): i = s.index('\n', i)
        elif s[i] == o: c += 1
        elif s[i] == e:
            c -= 1
            if not c: return i
        i += 1
def split(h):   # [(start, end)] of the operands at the top level of h
    out, d, a = [], 0, 0
    for i, ch in enumerate(h):
        if ch in '(': d += 1
        elif ch == ')': d -= 1
        elif ch == ',' and not d: out.append((a, i)); a = i + 1
    return out + [(a, len(h))]
def without(h, gone):   # h without the operands numbered in gone (each goes with the comma before it)
    parts = split(h)
    for k in sorted(gone, reverse=True):
        a, b = parts[k]
        nl = re.match(r'\s*', h[a:b])[0]
        nxt = h[b:]
        h = h[:a - 1] + (nxt if '\n' not in nl or re.match(r',\s*\n', nxt) else ',' + nl + nxt[1:].lstrip(' ') if nxt.startswith(',') else nxt)
    return h
root = sys.argv[1]
files = sys.argv[2:] or sorted(glob.glob(root + '/games/*/patches/*.c'))
for f in files:
    s = open(f).read(); old = s
    drop_site = set(); n = [0, 0]
    ms = list(re.finditer(r'^PATCH_(FUNC|FUNC_SYM|AT)\(', s, re.M))
    for m in reversed(ms):
        e = close(s, m.end() - 1); h = s[m.end():e]
        p = [h[a:b].strip() for a, b in split(h)]
        g = [i for i, x in enumerate(p) if x.startswith('guest(')]
        if not g and (m[1] == "AT" or "sp" not in p): continue
        k = re.match(r'\s*\{', s[e + 1:])
        body = s[e + 1:close(s, e + k.end()) + 1] if k else ''
        sp = [] if re.search(r'\bsp\b', re.sub(r'/\*.*?\*/', '', body, flags=re.S)) else [i for i, x in enumerate(p) if x == 'sp']
        if m[1] == 'AT':
            if sp: drop_site.add(p[4]); n[1] += 1
            gone = sp
        else: gone = g + sp; n[0] += 1
        s = s[:m.end()] + without(h, gone) + s[e:]
    for m in reversed(list(re.finditer(r'^PATCH_AT_SITE\(', s, re.M))):
        e = close(s, m.end() - 1); h = s[m.end():e]
        p = [h[a:b].strip() for a, b in split(h)]
        if len(p) > 4 and p[4] in drop_site:
            sp = [i for i, x in enumerate(p) if x == 'sp']
            s = s[:m.end()] + without(h, sp) + s[e:]
    if s != old:
        open(f, 'w').write(s); print('%s: %d PATCH_FUNC lists, %d PATCH_AT sp' % (f[len(root):], *n))
