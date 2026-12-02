#!/usr/bin/env python3
"""Builds the hosts of differential tests: build.py <out dir> <test | test@libs>...   (run.sh and check.sh call it)

One ninja call in build/port-tests (see meson.build) builds all the hosts named, at most TEST_JOBS (default: half the
processors) compiles at once; the hosts that were built are copied to <out dir> under the names given, so that a later
build never changes a host that is running. Exit status: 0 all built, 1 some not (they are not in <out dir>), 2 error.

One build at a time in a checkout (a lock, never held while waiting for an emulation slot). Before ninja:
- the tables are turned into build/port-tests.rows (written only when it changes, which makes Meson configure again):
    group   <name> <flags>                    one set of compile flags; the name starts with libs for the libs variant
    source  <group> <path>                    a file compiled in this group
    test    <name> <flags> <group:path>...    a host and its objects, in the order of the row
  Rows whose files are missing are left out, so that they fail alone;
- a source put back with an old time (cp -p, mv) is touched: ninja only sees files newer than its outputs;
- a changed compiler or linker starts the build directory anew.
"""
import fcntl, glob, hashlib, json, os, re, shutil, subprocess, sys, time

ROOT = os.path.realpath(os.path.join(os.path.dirname(__file__), '../../..'))
TESTS = 'hr/port/tests'
BUILD = 'build/port-tests'
ROWS = BUILD + '.rows'
STAMPS = BUILD + '.stamps'


def read(path):
    try:
        with open(path) as f: return f.read()
    except FileNotFoundError:
        return None


def make_rows():
    """The rows file's text, and why each row left out is missing: {test: reason}"""
    groups, sources, tests, missing = {}, {}, {}, {}

    no_pch = [l for l in read(f'{TESTS}/tests_nopch.txt').splitlines() if not l.startswith('#')]

    def unit(kind, flags, path):
        host = '_host' if path.endswith('/host_libs.cpp') else ''
        group = kind + host + ('_nopch' if path in no_pch else '') + ('-' + hashlib.sha256(flags.encode()).hexdigest()[:8] if flags else '')
        groups[group] = flags
        sources[group, path] = None
        return f'{group}:{path}'

    for table, variant, kind, host in (('tests.tsv', '', 'port', 'host.cpp'),
                                       ('tests_libs.tsv', '@libs', 'libs', 'host_libs.cpp')):
        for line in read(f'{TESTS}/{table}').splitlines():
            col = line.split('\t')
            if line.startswith('#') or len(col) < 4 or col[0] + variant in tests: continue
            name = col[0] + variant
            paths, flags = [f'{TESTS}/{col[0]}/{host}'], []
            for word in col[3].split():
                if word == '-': continue
                if word.startswith('-') or not word.endswith('.cpp'): flags.append(word)
                else: paths += sorted(glob.glob(word)) or [word]
            absent = [p for p in paths if not os.path.isfile(p)]
            if absent:
                missing[name] = 'no ' + ', '.join(absent)
                continue
            flags = ' '.join(flags)
            tests[name] = (flags, ' '.join(dict.fromkeys(unit(kind, flags, p) for p in paths)))
    lines = [f'group\t{g}\t{f}' for g, f in groups.items()]
    lines += [f'source\t{g}\t{p}' for g, p in sources]
    lines += [f'test\t{n}\t{f}\t{o}' for n, (f, o) in tests.items()]
    return '\n'.join(lines) + '\n', missing


def touch_restored():
    """Touches the sources that changed since the last build but carry a time from before it"""
    old = json.loads(read(STAMPS) or '{}')
    files, last = old.get('files', {}), old.get('time', 0)
    for top in ('hr', 'libs'):
        for at, _, names in os.walk(top):
            for n in names:
                if n.endswith(('.py', '.tsv', '.md')): continue
                path = os.path.join(at, n)
                st = os.stat(path)
                stamp = [st.st_mtime_ns, st.st_size]
                if path in files and files[path] != stamp and st.st_mtime_ns <= last:
                    os.utime(path)
                    stamp[0] = os.stat(path).st_mtime_ns
                files[path] = stamp
    write_stamps(files)
    return files


def write_stamps(files):
    with open(STAMPS + '.new', 'w') as f: json.dump({'time': time.time_ns(), 'files': files}, f)
    os.replace(STAMPS + '.new', STAMPS)


def toolchain():
    def ask(*a): return subprocess.run(a, capture_output=True, text=True).stdout.strip()
    tools = [shutil.which('g++'), ask('g++', '-print-prog-name=cc1plus'), shutil.which('as'), shutil.which('ld.lld')]
    stats = [(p, os.stat(p).st_size, os.stat(p).st_mtime_ns) for p in tools if p and os.path.exists(p)]
    return repr((stats, ask('meson', '--version'), read(TESTS + '/gcc.ini')))


def main():
    if len(sys.argv) < 3: sys.exit('usage: build.py <out dir> <test | test@libs>...')
    out, wanted = os.path.abspath(sys.argv[1]), list(dict.fromkeys(sys.argv[2:]))
    os.chdir(ROOT)
    os.makedirs('build', exist_ok=True)
    env = {k: v for k, v in os.environ.items()
           if k not in ('CXX', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'CXX_LD', 'NINJA_STATUS')}
    lock = os.open(BUILD + '.lock', os.O_RDWR | os.O_CREAT, 0o666)
    fcntl.flock(lock, fcntl.LOCK_EX)

    def call(*a, **k):   # (the child keeps the lock if this process is killed)
        return subprocess.run(a, env=env, pass_fds=(lock,), **k)

    tools = toolchain()
    if read(BUILD + '.toolchain') != tools or not os.path.exists(BUILD + '/build.ninja'):
        if os.path.exists(BUILD): shutil.rmtree(BUILD)
        with open(BUILD + '.toolchain', 'w') as f: f.write(tools)
    rows, missing = make_rows()
    if read(ROWS) != rows:
        with open(ROWS, 'w') as f: f.write(rows)
    files = touch_restored()
    if not os.path.exists(BUILD):
        r = call('meson', 'setup', BUILD, TESTS, '--native-file', TESTS + '/gcc.ini',
                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if r.returncode != 0:
            print(r.stdout[-2000:], file=sys.stderr)
            return 2
    for t in wanted:
        if f'test\t{t}\t' not in rows: print(f'build.py: {t}: {missing.get(t, "no row")}', file=sys.stderr)
    targets = [t for t in wanted if f'test\t{t}\t' in rows]
    failed = set(wanted) - set(targets)
    if targets:
        jobs = os.environ.get('TEST_JOBS') or str(max(1, (os.cpu_count() or 2) // 2))
        ninja = ('ninja', '-C', BUILD, '-k', '0')
        r = call(*ninja, 'build.ninja', capture_output=True, text=True)
        if r.returncode != 0:
            print('build.py: meson failed:', r.stdout[-2000:], r.stderr[-500:], file=sys.stderr)
            return 2
        r = call(*ninja, '-j', jobs, '--quiet', *targets, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        write_stamps(files)   # (the time of the build's end)
        text = '\n'.join(l for l in r.stdout.splitlines() if l != 'ninja: no work to do.')
        if r.returncode != 0:
            # (the links still to be done are the hosts that failed; none listed: all of them)
            rest = call(*ninja, '-n', *targets, capture_output=True, text=True)
            left = set(re.findall(r"Linking target '?([^'\s]+)", rest.stdout))
            failed |= left & set(targets) or set(targets)
        if text: print(text, file=sys.stderr)
        os.makedirs(out, exist_ok=True)
        for t in targets:
            if t not in failed: shutil.copy2(f'{BUILD}/{t}', f'{out}/{t}')
    return 1 if failed else 0


sys.exit(main())
