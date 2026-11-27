# Loads a state snapshot (games/oot/patches/state_snap.c: <run>/snap/<name>_<n>/) into unicorn for a replay of the
# engine's function from the hooked state.
#
#   import sys; sys.path.insert(0, 'work/handover/tools'); import snap_load
#   s = snap_load.Snapshot('work/oot/runs/ss_hfa2/snap/cull_cpu_shapes_0')
#   uc = s.unicorn()                       # registers set, memory mapped lazily from the files
#   ret = s.run_to_return(uc)              # runs from the hooked pc until it returns (x30 a sentinel); returns x0
#   s.read(addr, n)                        # the snapshot's bytes (not unicorn's: those change as the replay writes)
#   s.ranges_read(gap)                     # the guest ranges the replay read, merged (CLI: snap_load.py <dir> reads)
#
# What it maps:
#   - the image: one buffer at both its original base (0x80000000: the code's adrp-made addresses) and its relocated host
#     address (image_mem: pointers in guest data point there), so both see the same bytes; image.bin
#     (work/re/oot/export/image.bin) overlaid with the snapshot's live image pages (globals as at the hook).
#   - every other page on first access (UC_HOOK_MEM_UNMAPPED), in 64 KiB chunks: the snapshot's own pages, else its base
#     snapshot's (base.txt), else zero when inside one of its regions (regions.txt); an address outside all of them is a
#     fault (the replay stops: unicorn's UC_ERR_*_UNMAPPED).
#   - code pointers: guest data holds host function pointers (code_ptrs.bin maps them to guest addresses). A fetch at
#     one maps its page with a BRK at each known pointer in it (host functions can be closer than a 16-byte stub); the
#     interrupt hook moves pc to the guest address. A host pointer that is no lifted function (an HLE function, an NVN
#     proc: host code) stops the replay naming it (maps.txt gives the host module), unless host_handlers[address] is
#     a Python function(uc) doing its work: it is called, then the replay returns to x30.
# Registers: x0..x30, sp, q0..q31, fpcr, tpidr_el0, tpidrro_el0 (regs.json); NZCV from the context (may be stale; dead
# at a function entry).
import bisect, ctypes, json, mmap, os, re, struct
from unicorn import *
from unicorn.arm64_const import *

PAGE = 0x1000
CHUNK = 0x10000
SENTINEL = 0x1000   # (the return address run_to_return uses: one mapped page with a BRK)
IMAGE_BIN = 'work/re/oot/export/image.bin'


class _Layer:
    """One snapshot directory's own pages: map.txt runs (data at mem.bin offsets, or zero)."""

    def __init__(self, d):
        self.dir = d
        self.starts, self.runs = [], []
        with open(os.path.join(d, 'map.txt')) as f:
            for line in f:
                a, n, o = line.split()
                self.starts.append(int(a, 16))
                self.runs.append((int(a, 16), int(n, 16), None if o == 'z' else int(o, 16)))
        f = open(os.path.join(d, 'mem.bin'), 'rb')
        self.mem = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) if os.path.getsize(f.name) else b''

    def page(self, a):
        """The page at a: bytes, b'' for zero, None when this layer does not have it."""
        i = bisect.bisect_right(self.starts, a) - 1
        if i < 0: return None
        ra, rn, ro = self.runs[i]
        if not (ra <= a < ra + rn): return None
        if ro is None: return b''
        o = ro + (a - ra)
        return self.mem[o:o + PAGE]


def _nvn_pool_field(off, size):
    """An NVN getter of a pool field (renderer/api/rx_nvn.h nvn_pool, in place in guest memory at x0)."""
    def f(snap, uc):
        x0 = uc.reg_read(UC_ARM64_REG_X0)
        if not x0: uc.reg_write(UC_ARM64_REG_X0, 0); return
        try: b = bytes(uc.mem_read(x0 + off, size))
        except UcError: b = snap.read(x0 + off, size)   # (a page the replay has not touched yet)
        uc.reg_write(UC_ARM64_REG_X0, int.from_bytes(b, 'little'))
    return f

def _rd(snap, uc, a, n):
    try: return bytes(uc.mem_read(a, n))
    except UcError: return snap.read(a, n)   # (a page the replay has not touched yet)

def _q(snap, uc, a): return int.from_bytes(_rd(snap, uc, a, 8), 'little')

def _wr(snap, uc, a, b):
    try: uc.mem_write(a, b)
    except UcError:
        snap._fault(uc, UC_MEM_WRITE_UNMAPPED, a, len(b), 0, None); uc.mem_write(a, b)

# nvn_buffer {u32 magic, pool, s64 off, u64 size} and nvn_buffer_builder {dev, pool, s64 off, u64 size} (rx_nvn.h), in
# place in guest memory; host and guest pointers are the same values
def _buf_init(snap, uc):
    o, b = uc.reg_read(UC_ARM64_REG_X0), uc.reg_read(UC_ARM64_REG_X1)
    pool, off, size = _q(snap, uc, b + 8), _q(snap, uc, b + 0x10), _q(snap, uc, b + 0x18)
    ok = pool and int.from_bytes(_rd(snap, uc, pool, 4), 'little') == 0x4c4f4f50 and off < (1 << 63)
    psize = _q(snap, uc, pool + 0x10) if pool else 0
    if not ok or off > psize or size > psize - off: uc.reg_write(UC_ARM64_REG_X0, 0); return
    _wr(snap, uc, o, struct.pack('<IIQQQ', 0x465542, 0, pool, off, size))
    uc.reg_write(UC_ARM64_REG_X0, 1)

def _buf_get(fn):
    def f(snap, uc):
        o = uc.reg_read(UC_ARM64_REG_X0)
        pool, off, size = _q(snap, uc, o + 8), _q(snap, uc, o + 0x10), _q(snap, uc, o + 0x18)
        uc.reg_write(UC_ARM64_REG_X0, fn(snap, uc, pool, off, size) & (1 << 64) - 1)
    return f

def _buf_map(snap, uc, pool, off, size):
    if not pool: raise RuntimeError('nvnBufferMap of a buffer with no pool (the runtime gives scratch memory)')
    cpu = _q(snap, uc, pool + 0x20)
    return cpu + off if cpu else 0

# Host functions replayed by their symbol (the runtime's own implementation, runtime/nvn_native.c): name ->
# function(snapshot, uc) doing the call's work on unicorn's registers / memory; the replay then returns to x30.
HOST_BY_SYMBOL = {
    'n_nvnMemoryPoolGetFlags': _nvn_pool_field(0x4, 4),
    'n_nvnMemoryPoolGetSize': _nvn_pool_field(0x10, 8),
    'n_nvnMemoryPoolGetBufferAddress': _nvn_pool_field(0x18, 8),
    'n_nvnMemoryPoolMap': _nvn_pool_field(0x20, 8),
    'n_nvnMemoryPoolFlushMappedRange': lambda snap, uc: None,        # (GPU-side effects only)
    'n_nvnMemoryPoolInvalidateMappedRange': lambda snap, uc: None,
    'n_nvnBufferBuilderSetDevice': lambda snap, uc: _wr(snap, uc, uc.reg_read(UC_ARM64_REG_X0), struct.pack('<Q', uc.reg_read(UC_ARM64_REG_X1))),
    'n_nvnBufferBuilderSetDefaults': lambda snap, uc: _wr(snap, uc, uc.reg_read(UC_ARM64_REG_X0) + 8, bytes(0x18)),
    'n_nvnBufferBuilderSetStorage': lambda snap, uc: _wr(snap, uc, uc.reg_read(UC_ARM64_REG_X0) + 8, struct.pack('<QQQ',
        uc.reg_read(UC_ARM64_REG_X1), uc.reg_read(UC_ARM64_REG_X2), uc.reg_read(UC_ARM64_REG_X3))),
    'n_nvnBufferInitialize': _buf_init,
    'n_nvnBufferFinalize': lambda snap, uc: _wr(snap, uc, uc.reg_read(UC_ARM64_REG_X0), bytes(0x20)),
    'n_nvnBufferMap': _buf_get(_buf_map),
    'n_nvnBufferGetAddress': _buf_get(lambda snap, uc, pool, off, size: _q(snap, uc, pool + 0x18) + off if pool else 0),
    'n_nvnBufferGetMemoryPool': _buf_get(lambda snap, uc, pool, off, size: pool),
    'n_nvnBufferGetMemoryOffset': _buf_get(lambda snap, uc, pool, off, size: off),
    'n_nvnBufferGetSize': _buf_get(lambda snap, uc, pool, off, size: size),
    'n_nvnBufferFlushMappedRange': lambda snap, uc: None,
    'n_nvnBufferInvalidateMappedRange': lambda snap, uc: None,
}

_syms = {}
def _symbol(path, off):
    """ ' (symbol+delta)' for a file offset of a host ELF (its PT_LOAD to a virtual address, then nm), else ''."""
    if not os.path.isfile(path): return ''
    try:
        if path not in _syms:
            import subprocess
            raw = open(path, 'rb').read(1 << 16)
            phoff, = struct.unpack_from('<Q', raw, 0x20); phentsize, phnum = struct.unpack_from('<HH', raw, 0x36)
            loads = []
            for i in range(phnum):
                t, fl, o, v, pa, fs, ms, al = struct.unpack_from('<IIQQQQQQ', raw, phoff + i * phentsize)
                if t == 1: loads.append((o, v, fs))
            syms = []
            for line in subprocess.run(['nm', path], capture_output=True, text=True).stdout.splitlines():
                f = line.split()
                if len(f) == 3 and f[1] in 'tTwW' and not f[2].startswith('..@'): syms.append((int(f[0], 16), f[2]))
            syms.sort()
            _syms[path] = (loads, syms)
        loads, syms = _syms[path]
        for o, v, fs in loads:
            if o <= off < o + fs:
                va = off - o + v
                i = bisect.bisect_right(syms, (va, '\xff')) - 1
                return ' (%s+%#x)' % (syms[i][1], va - syms[i][0]) if i >= 0 else ''
    except Exception:
        pass
    return ''


class Snapshot:
    def __init__(self, d):
        self.dir = d
        self.regs = json.load(open(os.path.join(d, 'regs.json')))
        self.layers = [_Layer(d)]
        bp = os.path.join(d, 'base.txt')
        if os.path.exists(bp):
            b = open(bp).read().split('\n')[0].strip()
            self.layers.append(_Layer(b if os.path.isabs(b) or os.path.exists(b) else os.path.join(d, '..', os.path.basename(b))))
        self.regions = []
        for name in ('regions.txt', 'regions_host.txt'):   # (regions_host: kind 6, host anonymous memory)
            p = os.path.join(d, name)
            if not os.path.exists(p) and len(self.layers) > 1: p = os.path.join(self.layers[1].dir, name)
            if not os.path.exists(p): continue
            for line in open(p):
                b, n, k = line.split()
                self.regions.append((int(b, 16), int(n, 16), int(k)))
        self.regions.sort()
        self.region_starts = [r[0] for r in self.regions]
        self.gpu_maps = []
        p = os.path.join(d, 'gpu_maps.txt')
        if os.path.exists(p):
            for line in open(p):
                g, c, n = (int(v, 16) for v in line.split())
                self.gpu_maps.append((g, c, n))
        self.code_host, self.code_guest = [], []
        p = os.path.join(d, '..', 'code_ptrs.bin')
        if os.path.exists(p):
            raw = open(p, 'rb').read()
            pairs = sorted(struct.iter_unpack('<QQ', raw))
            self.code_host = [h for h, g in pairs]
            self.code_guest = [g for h, g in pairs]
        h = lambda k: int(self.regs[k], 16)
        self.image_base, self.image_mem, self.image_size = h('image_base'), h('image_mem'), h('image_size')
        self.pc = int(self.regs['pc'], 16)
        self.host_handlers = {}   # (host address -> function(uc): a host call's work; then the replay returns to x30)

    # ---- the snapshot's bytes
    def in_region(self, a):
        i = bisect.bisect_right(self.region_starts, a) - 1
        return i >= 0 and a < self.regions[i][0] + self.regions[i][1]

    def page(self, a):
        """The page at a (aligned): bytes, or None when the snapshot has no memory there."""
        a &= ~(PAGE - 1)
        if self.image_base <= a < self.image_base + self.image_size: a = a - self.image_base + self.image_mem
        for l in self.layers:
            p = l.page(a)
            if p is not None: return p if p else bytes(PAGE)
        return bytes(PAGE) if self.in_region(a) else None

    def read(self, a, n):
        out = bytearray()
        while n:
            p = self.page(a)
            if p is None: raise ValueError('no memory at %#x' % a)
            o = a & (PAGE - 1)
            k = min(n, PAGE - o)
            out += p[o:o + k]
            a += k; n -= k
        return bytes(out)

    def guest_of_code(self, host):
        i = bisect.bisect_left(self.code_host, host)
        return self.code_guest[i] if i < len(self.code_host) and self.code_host[i] == host else None

    def gpu_to_cpu(self, gpu):
        for g, c, n in self.gpu_maps:
            if g <= gpu < g + n: return c + gpu - g
        return None

    # ---- unicorn
    def unicorn(self, image_bin=IMAGE_BIN):
        uc = Uc(UC_ARCH_ARM64, UC_MODE_ARM, UC_CPU_ARM64_MAX)
        self.uc = uc
        size = (self.image_size + PAGE - 1) & ~(PAGE - 1)
        img = bytearray(open(image_bin, 'rb').read()) if os.path.exists(image_bin) else bytearray()
        img += bytes(size - len(img)) if len(img) < size else b''
        for a in range(0, size, PAGE):   # (the live image pages over image.bin)
            p = None
            for l in self.layers:
                p = l.page(self.image_mem + a)
                if p is not None: break
            if p: img[a:a + PAGE] = p
            elif p == b'': img[a:a + PAGE] = bytes(PAGE)
        self._img = (ctypes.c_ubyte * size).from_buffer(img)
        self._img_keep = img
        uc.mem_map_ptr(self.image_base, size, UC_PROT_ALL, ctypes.addressof(self._img))
        if self.image_mem != self.image_base:
            uc.mem_map_ptr(self.image_mem, size, UC_PROT_ALL, ctypes.addressof(self._img))
        self.mapped = set()   # (pages mapped lazily)
        uc.mem_map(SENTINEL, PAGE)
        uc.mem_write(SENTINEL, struct.pack('<I', 0xd4200000))   # brk #0
        uc.hook_add(UC_HOOK_MEM_UNMAPPED, self._fault)
        uc.hook_add(UC_HOOK_INTR, self._intr)
        self.reads = []   # (every guest read: (address, size); ranges_read() merges them)
        self.written = set()   # (bytes the replay wrote: a later read of them is not an input)
        def rd(uc, acc, a, n, v, u):
            if any(b not in self.written for b in range(a, a + n)): self.reads.append((a, n, uc.reg_read(UC_ARM64_REG_PC)))
        uc.hook_add(UC_HOOK_MEM_READ, rd)
        uc.hook_add(UC_HOOK_MEM_WRITE, lambda uc, acc, a, n, v, u: self.written.update(range(a, a + n)))
        self.last_fault = None
        x = [int(v, 16) for v in self.regs['x']]
        for i in range(29): uc.reg_write(UC_ARM64_REG_X0 + i, x[i])
        uc.reg_write(UC_ARM64_REG_X29, x[29]); uc.reg_write(UC_ARM64_REG_X30, x[30])
        uc.reg_write(UC_ARM64_REG_SP, int(self.regs['sp'], 16))
        for i, (lo, hi) in enumerate(self.regs['q']):
            uc.reg_write(UC_ARM64_REG_Q0 + i, int(lo, 16) | int(hi, 16) << 64)
        uc.reg_write(UC_ARM64_REG_FPCR, int(self.regs['fpcr'], 16))
        uc.reg_write(UC_ARM64_REG_TPIDR_EL0, int(self.regs['tpidr_el0'], 16))
        uc.reg_write(UC_ARM64_REG_TPIDRRO_EL0, int(self.regs['tpidrro_el0'], 16))
        n, z, c, v = self.regs['nzcv_from_context']
        uc.reg_write(UC_ARM64_REG_NZCV, n << 31 | z << 30 | c << 29 | v << 28)
        uc.reg_write(UC_ARM64_REG_PC, self.pc)
        return uc

    def _map_page(self, a, data):
        self.uc.mem_map(a, PAGE)
        if data: self.uc.mem_write(a, data)
        self.mapped.add(a)

    def _fault(self, uc, access, address, size, value, user):
        a = address & ~(PAGE - 1)
        self.last_fault = (access, address)
        if access == UC_MEM_FETCH_UNMAPPED:
            if address not in self.host_handlers: self._by_symbol(address)
            i = bisect.bisect_left(self.code_host, a)
            hits = [h for h in self.host_handlers if a <= h < a + PAGE]
            if (i < len(self.code_host) and self.code_host[i] < a + PAGE) or hits:   # (a page of host code pointers)
                if a in self.mapped: return False
                buf = bytearray(PAGE)
                while i < len(self.code_host) and self.code_host[i] < a + PAGE:
                    buf[self.code_host[i] - a:self.code_host[i] - a + 4] = struct.pack('<I', 0xd4200000)   # brk #0
                    i += 1
                for h in hits: buf[h - a:h - a + 4] = struct.pack('<I', 0xd4200000)
                self._map_page(a, bytes(buf))
                return True
            return False
        ok = False
        c0 = address & ~(CHUNK - 1)
        for p in range(c0, c0 + CHUNK, PAGE):   # (the chunk around the access: each page the snapshot has)
            if p in self.mapped: continue
            d = self.page(p)
            if d is None:
                if p == a: return False
                continue
            try:
                self._map_page(p, d if any(d) else None)
            except UcError:
                continue
            ok |= p == a
        return ok or a in self.mapped

    def _by_symbol(self, address):
        """host_handlers[address] from HOST_BY_SYMBOL when the host function there is one it knows"""
        m = re.search(r'\((\w+)\+0x0\)$', self.host_name(address))
        if m and m.group(1) in HOST_BY_SYMBOL:
            fn = HOST_BY_SYMBOL[m.group(1)]
            self.host_handlers[address] = lambda uc, fn=fn: fn(self, uc)

    def _intr(self, uc, intno, user):
        pc = uc.reg_read(UC_ARM64_REG_PC)
        for at in (pc, pc - 4):
            if at == SENTINEL: uc.emu_stop(); return
            g = self.guest_of_code(at)
            if g is not None: uc.reg_write(UC_ARM64_REG_PC, g); return
            if at not in self.host_handlers: self._by_symbol(at)
            if at in self.host_handlers:
                self.host_handlers[at](uc)
                uc.reg_write(UC_ARM64_REG_PC, uc.reg_read(UC_ARM64_REG_X30)); return
        self.stop_reason = 'brk at %#x' % pc
        uc.emu_stop()

    exe_name = 'Ocarina of Time'
    _host_syms = False
    def host_syms(self):
        """(bias, sorted addresses, names) from snap/host_syms.txt (written at the run's first snapshot), or None"""
        if self._host_syms is False:
            self._host_syms = None
            p = os.path.join(os.path.dirname(os.path.abspath(self.dir)), 'host_syms.txt')
            if os.path.exists(p):
                bias, rows = 0, []
                for line in open(p):
                    f = line.split()
                    if len(f) == 2 and f[0] == 'bias': bias = int(f[1], 16)
                    elif len(f) == 3 and f[1] in 'tTwW' and not f[2].startswith('..@'): rows.append((int(f[0], 16), f[2]))
                rows.sort()
                self._host_syms = (bias, [r[0] for r in rows], [r[1] for r in rows])
        return self._host_syms

    def host_name(self, a):
        """The host module and offset of a host address (maps.txt), for naming a host call."""
        p = os.path.join(self.dir, 'maps.txt')
        if not os.path.exists(p):
            for l in self.layers[1:]:
                q = os.path.join(l.dir, 'maps.txt')
                if os.path.exists(q): p = q
        if not os.path.exists(p): return '?'
        for line in open(p):
            f = line.split()
            lo, hi = (int(v, 16) for v in f[0].split('-'))
            if lo <= a < hi:
                path = ' '.join(f[5:]) if len(f) > 5 else '[anon]'
                off = a - lo + int(f[2], 16)
                tab = self.host_syms()
                if tab is not None:   # (the symbols as at the snapshot: valid across rebuilds)
                    bias, addrs, names = tab
                    i = bisect.bisect_right(addrs, a - bias) - 1
                    sym = ' (%s+%#x)' % (names[i], a - bias - addrs[i]) if i >= 0 and path.endswith(self.exe_name) else ''
                    return '%s+%#x%s' % (path, off, sym)
                try:   # (no table (a snapshot before it): the binary on disk, unless rebuilt after the snapshot)
                    if os.path.getmtime(path) > os.path.getmtime(os.path.join(self.dir, 'done.txt')):
                        return '%s+%#x [the binary is newer than the snapshot: no symbol]' % (path, off)
                except OSError:
                    pass
                return '%s+%#x%s' % (path, off, _symbol(path, off))
        return '?'

    def ranges_read(self, gap=0):
        """The guest ranges the replay read before writing them (its inputs) so far, merged (ranges closer than gap bytes joined): [(start, end, where)],
        where = the snapshot region kind (0 image, 1 heap, 2 system, 3 vamm, 4 address region, 5 pool, 6 host anonymous) or 'image@base'
        (the code's own image addresses) or 'stack' (within 1 MiB below the hooked sp)."""
        sp = int(self.regs['sp'], 16)
        out = []
        for a, n, pc in sorted(self.reads):
            if out and a <= out[-1][1] + gap: out[-1][1] = max(out[-1][1], a + n)
            else: out.append([a, a + n, pc])
        res = []
        self.read_pc = {}   # (a merged range's start -> the pc of its first read)
        for a, e, pc in out:
            self.read_pc[a] = pc
            if sp - (1 << 20) <= a < sp + 0x10000: w = 'stack'
            elif self.image_base <= a < self.image_base + self.image_size: w = 'image@base'
            else:
                i = bisect.bisect_right(self.region_starts, a) - 1
                w = self.regions[i][2] if i >= 0 and a < self.regions[i][0] + self.regions[i][1] else '?'
            res.append((a, e, w))
        return res

    def run_to_return(self, uc=None, count=0, timeout=0):
        """Runs from the hooked pc with x30 = SENTINEL until the function returns; returns x0."""
        uc = uc or self.uc
        uc.reg_write(UC_ARM64_REG_X30, SENTINEL)
        self.stop_reason = None
        try:
            uc.emu_start(uc.reg_read(UC_ARM64_REG_PC), SENTINEL, timeout=timeout, count=count)
        except UcError as e:
            pc = uc.reg_read(UC_ARM64_REG_PC)
            f = self.last_fault
            what = ''
            if f and f[0] == UC_MEM_FETCH_UNMAPPED: what = ': host code %s (no lifted function: give host_handlers[%#x])' % (self.host_name(f[1]), f[1])
            elif f: what = ': the access at %#x (%s) is in no range of the snapshot' % (f[1], self.host_name(f[1]))
            raise RuntimeError('replay stopped at pc %#x, lr %#x: %s%s' % (pc, uc.reg_read(UC_ARM64_REG_X30), e, what))
        if self.stop_reason: raise RuntimeError('replay stopped: ' + self.stop_reason)
        if uc.reg_read(UC_ARM64_REG_PC) != SENTINEL: raise RuntimeError('replay ended at pc %#x (count reached?)' % uc.reg_read(UC_ARM64_REG_PC))
        return uc.reg_read(UC_ARM64_REG_X0)


if __name__ == '__main__':
    import sys
    s = Snapshot(sys.argv[1])
    print('%s call %s at present %s: pc %#x, %d layers, %d regions, %d code pointers' %
          (s.regs['name'], s.regs['call'], s.regs['present'], s.pc, len(s.layers), len(s.regions), len(s.code_host)))
    # snap_load.py <dir> run [count] | reads [guest_objects_<present>.bin]: with a guest objects block (hr's 0x22100 as
    # HR_ENGINE_BLOCK_DUMP wrote it, from the same run), each read range outside the stack is marked covered / MISSING
    block = sys.argv[3] if len(sys.argv) > 3 and os.path.isfile(sys.argv[3]) else None
    if len(sys.argv) > 2 and sys.argv[2] in ('run', 'reads'):
        uc = s.unicorn()
        try:
            print('x0 at return: %#x' % s.run_to_return(uc, count=int(sys.argv[3]) if len(sys.argv) > 3 and not block else 50000000))
        except RuntimeError as e:
            print(e)
        if sys.argv[2] == 'reads':   # (the ranges read, merged within 16 bytes)
            r = s.ranges_read(16)
            print('%d ranges read, %d bytes' % (len(r), sum(e - a for a, e, w in r)))
            have = []   # (the block's readable ranges: (start, end, tag))
            if block:
                b = open(block, 'rb').read()
                o = 0
                while o + 16 <= len(b):
                    a, n, tag, ok = struct.unpack_from('<QIHH', b, o)
                    if ok and a < 0xffff << 48: have.append((a, a + n, tag))
                    o += 16 + (n + 7 & ~7)
                have.sort()
                starts = [h[0] for h in have]
            missing = 0
            for a, e, w in r:
                note = ''
                if block and w != 'stack':
                    ha, he = a, e
                    if w == 'image@base': ha, he = a - s.image_base + s.image_mem, e - s.image_base + s.image_mem   # (the block keeps image ranges at their relocated address)
                    cov = set()   # (bytes of [ha, he) some block range holds)
                    i = bisect.bisect_right(starts, ha)
                    for j in range(max(0, i - 4096), min(len(have), bisect.bisect_left(starts, he))):
                        lo, hi = max(have[j][0], ha), min(have[j][1], he)
                        if lo < hi: cov.update(range(lo, hi))
                    if len(cov) == he - ha: note = ' covered'
                    else: note = ' MISSING %d of %d bytes (read at %#x)' % (he - ha - len(cov), he - ha, s.read_pc[a]); missing += 1
                print('%#x %#x %s%s' % (a, e - a, w, note))
            if block: print('%d ranges not in the block' % missing)
