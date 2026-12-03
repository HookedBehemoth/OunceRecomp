/* State snapshots at a hook, for checking ports offline: at a target's guest address (a function entry), at the compared
   present, the guest's registers and a copy of its memory, written to <dump dir>/snap/<name>_<n>/ for a replay of the
   engine's function (and the port) from that state (work/handover/tools/snap_load.py loads one into unicorn).

   Armed by debug.snap="name[:count][@P | @>P][,...]" or "all" (each target's default count); a
   target is taken on its first `count` calls of the compared present (dump_present: debug.dump, debug.drawlog, else
   hr.compare), of present P (@P), or from present P on (@>P). Nothing runs otherwise (the hooks return at once).

   The registers: four PATCH_ATs at the same pc hand over x0..x15, x16..x30 + sp, q0..q15, q16..q31 (the lifted code's
   own values at the edge into the instruction); the context (hos_ctx) adds tpidr_el0, tpidrro_el0, fpcr, fpsr and NZCV
   (NZCV from the context: the lifted code keeps the flags in locals, so it may be stale; at a function entry the flags
   are dead). The last of the four to arrive takes the snapshot.

   The memory: a consistent copy by a raw clone(SIGCHLD) of the process at the hook (no atfork handlers run; the child
   makes system calls only): the child reads the guest's memory (hos_mem_ranges: the relocated image, the heap, the
   system region, the VAMM reservation, the address regions) page by page where resident (pagemap: present or swapped), and the CPU
   mappings of the NVN GPU map (nvn_gpu_maps_list) that lie outside those (host-cached pools' mappings) whole, through
   process_vm_readv on itself (an unreadable page is counted, not a fault: a mapping the driver keeps out of a fork is
   not in the child), and writes the pages that are not all zero. The parent's stall is the clone (its page tables);
   afterwards the parent pays a copy per page it first writes while the child lives.

   Files per snapshot: regs.json; regions.txt (base size kind: 0 image, 1 heap, 2 system, 3 vamm, 4 address region,
   5 pool CPU mapping); regions_host.txt (kind 6: the process's anonymous private rw mappings outside those, which
   guest objects can point into, e.g. vtables in a malloc arena; written by the child); gpu_maps.txt (gpu cpu size); map.txt (address length offset: runs of written pages in mem.bin,
   or "z": pages that are zero now); mem.bin; maps.txt (/proc/self/maps: the host modules); done.txt (the child's counts and time, written last). The run's first
   snapshot is its base (hashes.bin: {u64 address, u64 hash} per written page, ascending); every later one stores only
   the pages that differ from the base (base.txt names it; a page in neither is zero; the loader reads the snapshot's
   own pages first, then the base's). The ranges are sorted and made disjoint first. Once per run: snap/code_ptrs.bin (per lifted function
   {u64 host function pointer, u64 guest address}: code pointers in guest memory are host pointers) and snap/host_syms.txt
   (the host binary's symbols and load bias as at the snapshot: the loader names host calls from it, not from the binary
   on disk) */
#define _GNU_SOURCE 1
#include <errno.h>
#include <link.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "hos.h"
#include "os.h"
#include "rx_nvn.h"
#include "settings.h"
#include "patches.h"

extern volatile int64_t hos_present_count;   /* (hos_main.c) */
typedef void (*a64_fn_t)(void);
extern const uint32_t a64_code_fn_count, a64_code_fn_addr[];   /* (gen/a64_table.ll: every function a code pointer can name) */
extern const a64_fn_t a64_code_fn_ptr[];

enum { kSsCullCpuShapes, kSsModelInstanceSetup, kSsTeraViewMaskBuild, kSsWaterVolumeViewListBuild, kSsCullGridOccluder, kSsCullInstancesE79,
       kSsCullInstancesE111, kSsCullModelViews3, kSsCullModelViews19, kSsCullModelViews27, kSsCullModelViews59, kSsTargets };
static const struct { const char *name; uint32_t pc; uint32_t count; } kSs[kSsTargets] = {
    {"cull_cpu_shapes", 0x8009bb80, 1},
    {"model_instance_setup", 0x805134c0, 5},
    {"tera_view_mask_build", 0x8043d720, 1},
    {"water_volume_view_list_build", 0x8034cea0, 1},
    {"cull_grid_occluder", 0x80822260, 1},
    {"cull_instances_e79", 0x812342c0, 1},    /* (cull_instances_view_call's engine entry 79, cull_cpu_occlusion_reader) */
    {"cull_instances_e111", 0x83647b20, 1},   /* (entry 111, cull_instances_view_e111) */
    {"cull_model_views_3", 0x83650800, 1},    /* (cull_model_views_call's entries, table 0x84c30038) */
    {"cull_model_views_19", 0x836571f0, 1},
    {"cull_model_views_27", 0x8365b460, 1},
    {"cull_model_views_59", 0x836698b0, 1},
};
static uint32_t s_ss_count[kSsTargets];   /* (armed: how many calls to take; 0 not armed) */
static uint32_t s_ss_calls[kSsTargets];   /* (calls taken so far) */
static long long s_ss_at[kSsTargets];      /* (the present: -1 the compared one) */
static int s_ss_from[kSsTargets];          /* (1: any present from s_ss_at on) */
static int s_ss_init;

static long long ss_present(void) {
    static long long at = -2;
    if (at == -2) {
        const char *p = setting_str(SET_DBG_DUMP);
        if (!p || !*p) p = setting_str(SET_DBG_DRAWLOG);
        if (!p || !*p) p = setting_str(SET_HR_COMPARE);
        at = p && *p ? atoll(p) : -1;
    }
    return at;
}
static void ss_arm(void) {
    const char *e = setting_str(SET_DBG_SNAP);
    if (e && *e) {
        char buf[512];
        snprintf(buf, sizeof buf, "%s", e);
        for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
            char *at = strchr(t, '@');
            long long pr = -1;
            int from = 0;
            if (at) *at = 0, from = at[1] == '>', pr = atoll(at + 1 + from);
            char *c = strchr(t, ':');
            const uint32_t n = c ? (uint32_t)atoi(c + 1) : 0;
            if (c) *c = 0;
            for (int i = 0; i < kSsTargets; i++)
                if (!strcmp(t, "all") || !strcmp(t, kSs[i].name)) s_ss_count[i] = n ? n : kSs[i].count, s_ss_at[i] = pr, s_ss_from[i] = from;
        }
        for (int i = 0; i < kSsTargets; i++)
            if (s_ss_count[i])
                hos_log("state snap: %s armed: its first %u calls %s present %lld", kSs[i].name, s_ss_count[i], s_ss_from[i] ? "from" : "of",
                        s_ss_at[i] >= 0 ? s_ss_at[i] : ss_present());
    }
    __atomic_store_n(&s_ss_init, 1, __ATOMIC_RELEASE);
}
/* (whether target t's hooks take this call: armed and the compared present) */
static int ss_on(int t) {
    if (!__atomic_load_n(&s_ss_init, __ATOMIC_ACQUIRE)) {
        static os_mutex l = OS_MUTEX_INIT;
        os_mutex_lock(&l);
        if (!s_ss_init) ss_arm();
        os_mutex_unlock(&l);
    }
    if (!s_ss_count[t] || __atomic_load_n(&s_ss_calls[t], __ATOMIC_RELAXED) >= s_ss_count[t]) return 0;
    const long long p = s_ss_at[t] >= 0 ? s_ss_at[t] : ss_present();
    return s_ss_from[t] ? hos_present_count >= p : hos_present_count == p;
}

/* (the four parts of one call, on its thread) */
static _Thread_local struct {
    int target;
    uint32_t mask;
    uint64_t x[32];   /* x0..x30, sp at [31] */
    hos_q q[32];
} s_ss_regs;
static void ss_part(int t, uint32_t bit) {
    if (s_ss_regs.target != t) s_ss_regs.target = t, s_ss_regs.mask = 0;
    s_ss_regs.mask |= bit;
}
static void ss_take(int t);
static void ss_done_part(int t, uint32_t bit) {
    ss_part(t, bit);
    if (s_ss_regs.mask != 0xf) return;
    s_ss_regs.mask = 0, s_ss_regs.target = -1;
    ss_take(t);
}

/* ---- the child: system calls only */
enum { kSsMaxRanges = 16384, kSsChunk = 2u << 20, kSsPage = 0x1000 };
static uint64_t s_ss_ranges[kSsMaxRanges][3];
static int s_ss_nranges;
static uint64_t s_ss_gpu[65536][3];
static size_t s_ss_ngpu;
static uint8_t s_ss_buf[kSsChunk];
static uint64_t s_ss_pm[kSsChunk / kSsPage];
static char s_ss_text[1 << 16];
static size_t s_ss_textn;
static uint64_t s_ss_hbuf[8192];
static size_t s_ss_hn;
static char s_ss_dir[600];
static char s_ss_base[600];   /* (the run's base snapshot's directory; empty: this one is the base) */

static void c_write_all(int fd, const void *p, size_t n) {
    const uint8_t *b = (const uint8_t *)p;
    while (n) {
        const ssize_t w = write(fd, b, n);
        if (w <= 0) { if (w < 0 && errno == EINTR) continue; return; }
        b += w, n -= (size_t)w;
    }
}
static void c_text_flush(int fd) { c_write_all(fd, s_ss_text, s_ss_textn), s_ss_textn = 0; }
static void c_line(int fd, const char *fmt, uint64_t a, uint64_t b, uint64_t c) {
    if (s_ss_textn + 128 > sizeof s_ss_text) c_text_flush(fd);
    s_ss_textn += (size_t)snprintf(s_ss_text + s_ss_textn, 128, fmt, (unsigned long long)a, (unsigned long long)b, (unsigned long long)c);
}
static int c_open(const char *name) {
    char p[700];
    snprintf(p, sizeof p, "%s/%s", s_ss_dir, name);
    return open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
}
static int c_read_self(uint64_t a, void *dst, size_t n) {
    struct iovec l = {dst, n}, r = {(void *)(uintptr_t)a, n};
    return process_vm_readv(getpid(), &l, 1, &r, 1, 0) == (ssize_t)n;
}
static int c_zero(const uint8_t *p) {
    const uint64_t *q = (const uint64_t *)p;
    for (int i = 0; i < kSsPage / 8; i++)
        if (q[i]) return 0;
    return 1;
}
static uint64_t c_hash(const uint8_t *p) {
    const uint64_t *q = (const uint64_t *)p;
    uint64_t h = 0x243f6a8885a308d3ull;
    for (int i = 0; i < kSsPage / 8; i++) h = (h ^ q[i]) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
    return h ^ (h >> 32);
}
/* (map.txt runs: kind 0 data at an offset of mem.bin, kind 1 zero (offset "z": a page the base has that is zero now)) */
static struct { uint64_t a, n, o; int kind; } s_run;
static void c_run(int fp, uint64_t pa, int kind, uint64_t o) {
    if (s_run.n && s_run.kind == kind && s_run.a + s_run.n == pa && (kind || s_run.o + s_run.n == o)) { s_run.n += kSsPage; return; }
    if (s_run.n) c_line(fp, s_run.kind ? "%llx %llx z\n" : "%llx %llx %llx\n", s_run.a, s_run.n, s_run.o);
    s_run.a = pa, s_run.n = kSsPage, s_run.o = o, s_run.kind = kind;
}
static uint64_t s_ss_bias;   /* (the executable's load bias, found in the parent) */
static int ss_bias_cb(struct dl_phdr_info *i, size_t n, void *u) {
    (void)n, (void)u;
    s_ss_bias = i->dlpi_addr;   /* (the first object is the executable) */
    return 1;
}
static void ss_child(int write_code_ptrs) {
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const int fm = c_open("mem.bin"), fp = c_open("map.txt"), fh = s_ss_base[0] ? -1 : c_open("hashes.bin");
    const int fpm = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC);
    {   /* (the process's maps: names the host modules a replay meets; and its anonymous private rw mappings outside the
           guest ranges join them as kind 6: guest objects can point into host memory (vtables in a malloc arena)) */
        const int fi = open("/proc/self/maps", O_RDONLY | O_CLOEXEC), fo = c_open("maps.txt");
        size_t got = 0;
        ssize_t k;
        while (fi >= 0 && got < kSsChunk - 1 && (k = read(fi, s_ss_buf + got, kSsChunk - 1 - got)) > 0) got += (size_t)k;
        if (fi >= 0) close(fi);
        if (fo >= 0) c_write_all(fo, s_ss_buf, got), close(fo);
        s_ss_buf[got] = 0;
        const int fr = c_open("regions_host.txt");
        for (char *l = (char *)s_ss_buf; *l && s_ss_nranges < kSsMaxRanges;) {
            char *e = l;
            while (*e && *e != '\n') e++;
            uint64_t lo = 0, hi = 0, ino = 0;
            char *q = l;
            for (; *q && *q != '-'; q++) lo = lo * 16 + (uint64_t)(*q <= '9' ? *q - '0' : (*q | 0x20) - 'a' + 10);
            for (q++; *q && *q != ' '; q++) hi = hi * 16 + (uint64_t)(*q <= '9' ? *q - '0' : (*q | 0x20) - 'a' + 10);
            const int rwp = q[1] == 'r' && q[2] == 'w' && q[4] == 'p';
            int field = 0;   /* (perms offset dev inode path: the inode is field 3) */
            char *path = e;
            for (char *w = q + 1; w < e; w++)
                if (*w == ' ' && w[1] != ' ') {
                    if (++field == 3) for (char *v = w + 1; *v >= '0' && *v <= '9'; v++) ino = ino * 10 + (uint64_t)(*v - '0');
                    if (field == 4) { path = w + 1; break; }
                }
            const int anon = !ino && (path >= e || *path == '\n' || !strncmp(path, "[heap]", 6));
            if (rwp && anon && hi > lo) {
                for (int r = 0; r < s_ss_nranges && lo < hi; r++) {   /* (clipped to what no guest range covers) */
                    const uint64_t b = s_ss_ranges[r][0], be = b + s_ss_ranges[r][1];
                    if (b <= lo && lo < be) lo = be < hi ? be : hi;
                    else if (lo < b && b < hi && be >= hi) hi = b;
                }
                if (lo < hi) {
                    s_ss_ranges[s_ss_nranges][0] = lo, s_ss_ranges[s_ss_nranges][1] = hi - lo, s_ss_ranges[s_ss_nranges][2] = 6, s_ss_nranges++;
                    if (fr >= 0) c_line(fr, "%llx %llx %llu\n", lo, hi - lo, 6);
                }
            }
            l = *e ? e + 1 : e;
        }
        if (fr >= 0) c_text_flush(fr), close(fr);
        /* (ascending again: a shell sort, no allocation) */
        for (int gap = s_ss_nranges / 2; gap > 0; gap /= 2)
            for (int i = gap; i < s_ss_nranges; i++)
                for (int j = i; j >= gap && s_ss_ranges[j - gap][0] > s_ss_ranges[j][0]; j -= gap)
                    for (int m = 0; m < 3; m++) {
                        const uint64_t t = s_ss_ranges[j][m];
                        s_ss_ranges[j][m] = s_ss_ranges[j - gap][m], s_ss_ranges[j - gap][m] = t;
                    }
        for (int r = 1; r < s_ss_nranges; r++) {   /* (disjoint again) */
            const uint64_t pe = s_ss_ranges[r - 1][0] + s_ss_ranges[r - 1][1], e2 = s_ss_ranges[r][0] + s_ss_ranges[r][1];
            if (s_ss_ranges[r][0] < pe) s_ss_ranges[r][0] = pe < e2 ? pe : e2, s_ss_ranges[r][1] = e2 - s_ss_ranges[r][0];
        }
    }
    /* (the base's page hashes {addr, hash}, ascending: mapped read-only) */
    const uint64_t (*bh)[2] = NULL;
    size_t bn = 0, bc = 0;
    if (s_ss_base[0]) {
        char p[700];
        snprintf(p, sizeof p, "%s/done.txt", s_ss_base);   /* (the base's child done: up to 10 minutes) */
        for (int w = 0; w < 6000 && access(p, F_OK) != 0; w++) {
            const struct timespec ts = {0, 100000000};
            nanosleep(&ts, NULL);
        }
        snprintf(p, sizeof p, "%s/hashes.bin", s_ss_base);
        const int f = open(p, O_RDONLY | O_CLOEXEC);
        struct stat st;
        if (f >= 0 && fstat(f, &st) == 0 && st.st_size >= 16) {
            void *m = mmap(NULL, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, f, 0);
            if (m != MAP_FAILED) bh = (const uint64_t (*)[2])m, bn = (size_t)st.st_size / 16;
        }
        if (f >= 0) close(f);
        const int fb = c_open("base.txt");
        c_write_all(fb, s_ss_base, strlen(s_ss_base)), c_write_all(fb, "\n", 1), close(fb);
    }
    uint64_t off = 0, written = 0, resident = 0, unreadable = 0, zero = 0, same = 0, zeroed = 0;
    for (int r = 0; r < s_ss_nranges; r++) {
        const uint64_t base = s_ss_ranges[r][0] & ~(uint64_t)(kSsPage - 1), end = s_ss_ranges[r][0] + s_ss_ranges[r][1];
        const int whole = s_ss_ranges[r][2] == 5;   /* (a pool's CPU mapping: no residency test, read whole) */
        for (uint64_t a = base; a < end; a += kSsChunk) {
            const uint64_t n = end - a < kSsChunk ? ((end - a + kSsPage - 1) & ~(uint64_t)(kSsPage - 1)) : kSsChunk;
            const uint64_t np = n / kSsPage;
            /* (resident: present or swapped, from pagemap bits 63 / 62) */
            if (whole) for (uint64_t i = 0; i < np; i++) s_ss_pm[i] = 1ull << 63;
            else if (fpm < 0 || pread(fpm, s_ss_pm, np * 8, (off_t)(a / kSsPage * 8)) != (ssize_t)(np * 8)) continue;
            for (uint64_t i = 0; i < np;) {
                if (!(s_ss_pm[i] >> 62)) { i++; continue; }
                uint64_t j = i;
                while (j < np && (s_ss_pm[j] >> 62)) j++;
                const uint64_t ra = a + i * kSsPage, rn = (j - i) * kSsPage;
                resident += rn;
                const int ok_all = c_read_self(ra, s_ss_buf + i * kSsPage, rn);
                for (uint64_t k = i; k < j; k++) {
                    uint8_t *pg = s_ss_buf + k * kSsPage;
                    const uint64_t pa = a + k * kSsPage;
                    if (!ok_all && !c_read_self(pa, pg, kSsPage)) { unreadable += kSsPage; continue; }
                    const int z = c_zero(pg);
                    if (bh) {
                        /* (base pages before this one that are not here now: zero now) */
                        for (; bc < bn && bh[bc][0] < pa; bc++) c_run(fp, bh[bc][0], 1, 0), zeroed += kSsPage;
                        const int in_base = bc < bn && bh[bc][0] == pa;
                        const uint64_t h = z ? 0 : c_hash(pg);
                        if (in_base) bc++;
                        if (z) { zero += kSsPage; if (in_base) c_run(fp, pa, 1, 0), zeroed += kSsPage; continue; }
                        if (in_base && bh[bc - 1][1] == h) { same += kSsPage; continue; }
                    } else if (z) { zero += kSsPage; continue; }
                    if (fh >= 0) {
                        if (s_ss_hn + 2 > sizeof s_ss_hbuf / 8) c_write_all(fh, s_ss_hbuf, s_ss_hn * 8), s_ss_hn = 0;
                        s_ss_hbuf[s_ss_hn++] = pa, s_ss_hbuf[s_ss_hn++] = c_hash(pg);
                    }
                    c_run(fp, pa, 0, off);
                    c_write_all(fm, pg, kSsPage);
                    off += kSsPage, written += kSsPage;
                }
                i = j;
            }
        }
    }
    for (; bh && bc < bn; bc++) c_run(fp, bh[bc][0], 1, 0), zeroed += kSsPage;
    c_run(fp, ~0ull, 2, 0);   /* (flushes the last run) */
    c_text_flush(fp);
    if (fh >= 0) c_write_all(fh, s_ss_hbuf, s_ss_hn * 8), s_ss_hn = 0, close(fh);
    close(fm), close(fp);
    if (fpm >= 0) close(fpm);
    if (write_code_ptrs) {
        char p[700];
        snprintf(p, sizeof p, "%s/../code_ptrs.bin", s_ss_dir);
        const int fc = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        for (uint32_t i = 0; fc >= 0 && i < a64_code_fn_count; i++) {
            const uint64_t e[2] = {(uint64_t)(uintptr_t)a64_code_fn_ptr[i], a64_code_fn_addr[i]};
            if (s_ss_textn + 16 > sizeof s_ss_text) c_text_flush(fc);
            memcpy(s_ss_text + s_ss_textn, e, 16), s_ss_textn += 16;
        }
        if (fc >= 0) c_text_flush(fc), close(fc);
        /* (snap/host_syms.txt: the host binary's symbols as at this snapshot (a rebuild afterwards does not change
           them): "bias <hex>" (the executable's load bias), then `nm -n --defined-only` of the executable as it runs) */
        snprintf(p, sizeof p, "%s/../host_syms.txt", s_ss_dir);
        const int fs = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fs >= 0) {
            c_line(fs, "bias %llx\n", s_ss_bias, 0, 0), c_text_flush(fs);
            char exe[64];   /* (this process's executable, the inode it runs even when rebuilt since) */
            snprintf(exe, sizeof exe, "/proc/%d/exe", (int)getpid());
            const pid_t k = fork();
            if (k == 0) {
                dup2(fs, 1);
                execlp("nm", "nm", "-n", "--defined-only", exe, (char *)0);
                _exit(127);
            }
            if (k > 0) waitpid(k, 0, 0);
            close(fs);
        }
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    const int fd = c_open("done.txt");
    c_line(fd, "written %llu\nresident %llu\nunreadable %llu\n", written, resident, unreadable);
    c_line(fd, "zero %llu\nsame_as_base %llu\nzero_now_in_base %llu\n", zero, same, zeroed);
    c_line(fd, "ms %llu\nranges %llu\nbase pages %llu\n", (uint64_t)((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000), (uint64_t)s_ss_nranges,
           (uint64_t)bn);
    c_text_flush(fd), close(fd);
    syscall(SYS_exit_group, 0);
}

/* ---- the parent */
static int ss_range_cmp(const void *a, const void *b) {
    const uint64_t x = ((const uint64_t *)a)[0], y = ((const uint64_t *)b)[0];
    return x < y ? -1 : x > y;
}
static void ss_mkdirs(const char *p) {
    char b[600];
    snprintf(b, sizeof b, "%s", p);
    for (char *s = b + 1; *s; s++)
        if (*s == '/') *s = 0, mkdir(b, 0755), *s = '/';
    mkdir(b, 0755);
}
static void ss_take(int t) {
    const uint32_t k = __atomic_fetch_add(&s_ss_calls[t], 1, __ATOMIC_ACQ_REL);
    if (k >= s_ss_count[t]) return;
    static os_mutex lock = OS_MUTEX_INIT;   /* (one clone at a time: the child's tables are these statics) */
    static int code_ptrs_written;
    static pid_t kids[64];
    static int nkids;
    os_mutex_lock(&lock);
    for (int i = 0; i < nkids; i++)
        if (kids[i] > 0 && waitpid(kids[i], NULL, WNOHANG) == kids[i]) kids[i] = 0;
    const char *d = setting_str(SET_DBG_DUMPDIR);
    snprintf(s_ss_dir, sizeof s_ss_dir, "%s/snap/%s_%u", d && *d ? d : ".", kSs[t].name, k);
    ss_mkdirs(s_ss_dir);
    /* regs.json */
    {
        char p[700];
        snprintf(p, sizeof p, "%s/regs.json", s_ss_dir);
        FILE *f = fopen(p, "w");
        if (f) {
            Ctx *c = hos_ctx();
            fprintf(f, "{\n  \"name\": \"%s\", \"call\": %u, \"present\": %lld, \"pc\": \"%#x\",\n", kSs[t].name, k, (long long)hos_present_count, kSs[t].pc);
            fprintf(f, "  \"image_base\": \"%#llx\", \"image_mem\": \"%#llx\", \"image_size\": \"%#llx\",\n", (unsigned long long)hos_image_base,
                    (unsigned long long)(uintptr_t)hos_image_mem, (unsigned long long)hos_program_size);
            fprintf(f, "  \"x\": [");
            for (int i = 0; i < 31; i++) fprintf(f, "%s\"%#llx\"", i ? ", " : "", (unsigned long long)s_ss_regs.x[i]);
            fprintf(f, "],\n  \"sp\": \"%#llx\",\n  \"q\": [", (unsigned long long)s_ss_regs.x[31]);
            for (int i = 0; i < 32; i++)
                fprintf(f, "%s[\"%#llx\", \"%#llx\"]", i ? ", " : "", (unsigned long long)s_ss_regs.q[i][0], (unsigned long long)s_ss_regs.q[i][1]);
            fprintf(f, "],\n  \"tpidr_el0\": \"%#llx\", \"tpidrro_el0\": \"%#llx\", \"fpcr\": \"%#llx\", \"fpsr\": \"%#llx\",\n",
                    (unsigned long long)(c ? c->tpidr_el0 : 0), (unsigned long long)(c ? c->tpidrro_el0 : 0), (unsigned long long)(c ? c->fpcr : 0),
                    (unsigned long long)(c ? c->fpsr : 0));
            fprintf(f, "  \"nzcv_from_context\": [%d, %d, %d, %d]\n}\n", c ? c->n : 0, c ? c->z : 0, c ? c->c : 0, c ? c->v : 0);
            fclose(f);
        }
    }
    /* the ranges: guest memory, then the GPU map's CPU mappings outside it */
    s_ss_nranges = hos_mem_ranges(s_ss_ranges, kSsMaxRanges);
    if (s_ss_nranges > kSsMaxRanges) s_ss_nranges = kSsMaxRanges;
    const int nguest = s_ss_nranges;
    s_ss_ngpu = nvn_gpu_maps_list(s_ss_gpu, sizeof s_ss_gpu / sizeof s_ss_gpu[0]);
    if (s_ss_ngpu > sizeof s_ss_gpu / sizeof s_ss_gpu[0]) s_ss_ngpu = sizeof s_ss_gpu / sizeof s_ss_gpu[0];
    for (size_t i = 0; i < s_ss_ngpu && s_ss_nranges < kSsMaxRanges; i++) {
        const uint64_t a = s_ss_gpu[i][1], n = s_ss_gpu[i][2];
        int in = 0;
        for (int r = 0; r < nguest && !in; r++) in = a >= s_ss_ranges[r][0] && a + n <= s_ss_ranges[r][0] + s_ss_ranges[r][1];
        if (!in && a && n) s_ss_ranges[s_ss_nranges][0] = a, s_ss_ranges[s_ss_nranges][1] = n, s_ss_ranges[s_ss_nranges][2] = 5, s_ss_nranges++;
    }
    qsort(s_ss_ranges, (size_t)s_ss_nranges, sizeof s_ss_ranges[0], ss_range_cmp);
    for (int r = 1; r < s_ss_nranges; r++) {   /* (ascending and disjoint: a range's start clipped to the previous end) */
        const uint64_t pe = s_ss_ranges[r - 1][0] + s_ss_ranges[r - 1][1], e = s_ss_ranges[r][0] + s_ss_ranges[r][1];
        if (s_ss_ranges[r][0] < pe) s_ss_ranges[r][0] = pe < e ? pe : e, s_ss_ranges[r][1] = e - s_ss_ranges[r][0];
    }
    {
        char p[700];
        snprintf(p, sizeof p, "%s/regions.txt", s_ss_dir);
        FILE *f = fopen(p, "w");
        for (int r = 0; f && r < s_ss_nranges; r++)
            fprintf(f, "%llx %llx %llu\n", (unsigned long long)s_ss_ranges[r][0], (unsigned long long)s_ss_ranges[r][1], (unsigned long long)s_ss_ranges[r][2]);
        if (f) fclose(f);
        snprintf(p, sizeof p, "%s/gpu_maps.txt", s_ss_dir);
        f = fopen(p, "w");
        for (size_t i = 0; f && i < s_ss_ngpu; i++)
            fprintf(f, "%llx %llx %llx\n", (unsigned long long)s_ss_gpu[i][0], (unsigned long long)s_ss_gpu[i][1], (unsigned long long)s_ss_gpu[i][2]);
        if (f) fclose(f);
    }
    const int cp = !code_ptrs_written;   /* (the run's first snapshot: the base the others store their differences to) */
    code_ptrs_written = 1;
    if (cp) dl_iterate_phdr(ss_bias_cb, 0);
    static char base_dir[600];
    if (cp) snprintf(base_dir, sizeof base_dir, "%s", s_ss_dir), s_ss_base[0] = 0;
    else snprintf(s_ss_base, sizeof s_ss_base, "%s", base_dir);
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const long pid = syscall(SYS_clone, (unsigned long)SIGCHLD, 0, 0, 0, 0);
    if (pid == 0) ss_child(cp);   /* (does not return) */
    clock_gettime(CLOCK_MONOTONIC, &t1);
    if (pid > 0 && nkids < 64) kids[nkids++] = (pid_t)pid;
    os_mutex_unlock(&lock);
    hos_log("state snap: %s call %u at present %lld: %s (pid %ld), the clone stalled this thread %.2f ms; %d ranges, %zu GPU maps",
            kSs[t].name, k, (long long)hos_present_count, s_ss_dir, pid, (double)((t1.tv_sec - t0.tv_sec) * 1000.0 + (t1.tv_nsec - t0.tv_nsec) / 1e6),
            s_ss_nranges, s_ss_ngpu);
}

/* ---- the hooks: four per target, at its entry (each the edge into its first instruction) */
#define SS_X0(t) if (!ss_on(t)) return; ss_part(t, 1); \
    s_ss_regs.x[0] = x0, s_ss_regs.x[1] = x1, s_ss_regs.x[2] = x2, s_ss_regs.x[3] = x3, s_ss_regs.x[4] = x4, s_ss_regs.x[5] = x5, \
    s_ss_regs.x[6] = x6, s_ss_regs.x[7] = x7, s_ss_regs.x[8] = x8, s_ss_regs.x[9] = x9, s_ss_regs.x[10] = x10, s_ss_regs.x[11] = x11, \
    s_ss_regs.x[12] = x12, s_ss_regs.x[13] = x13, s_ss_regs.x[14] = x14, s_ss_regs.x[15] = x15; ss_done_part(t, 1);
#define SS_X16(t) if (!ss_on(t)) return; ss_part(t, 2); \
    s_ss_regs.x[16] = x16, s_ss_regs.x[17] = x17, s_ss_regs.x[18] = x18, s_ss_regs.x[19] = x19, s_ss_regs.x[20] = x20, \
    s_ss_regs.x[21] = x21, s_ss_regs.x[22] = x22, s_ss_regs.x[23] = x23, s_ss_regs.x[24] = x24, s_ss_regs.x[25] = x25, \
    s_ss_regs.x[26] = x26, s_ss_regs.x[27] = x27, s_ss_regs.x[28] = x28, s_ss_regs.x[29] = x29, s_ss_regs.x[30] = x30, \
    s_ss_regs.x[31] = sp; ss_done_part(t, 2);
#define SS_Q0(t) if (!ss_on(t)) return; ss_part(t, 4); \
    s_ss_regs.q[0] = q0, s_ss_regs.q[1] = q1, s_ss_regs.q[2] = q2, s_ss_regs.q[3] = q3, s_ss_regs.q[4] = q4, s_ss_regs.q[5] = q5, \
    s_ss_regs.q[6] = q6, s_ss_regs.q[7] = q7, s_ss_regs.q[8] = q8, s_ss_regs.q[9] = q9, s_ss_regs.q[10] = q10, s_ss_regs.q[11] = q11, \
    s_ss_regs.q[12] = q12, s_ss_regs.q[13] = q13, s_ss_regs.q[14] = q14, s_ss_regs.q[15] = q15; ss_done_part(t, 4);
#define SS_Q16(t) if (!ss_on(t)) return; ss_part(t, 8); \
    s_ss_regs.q[16] = q16, s_ss_regs.q[17] = q17, s_ss_regs.q[18] = q18, s_ss_regs.q[19] = q19, s_ss_regs.q[20] = q20, \
    s_ss_regs.q[21] = q21, s_ss_regs.q[22] = q22, s_ss_regs.q[23] = q23, s_ss_regs.q[24] = q24, s_ss_regs.q[25] = q25, \
    s_ss_regs.q[26] = q26, s_ss_regs.q[27] = q27, s_ss_regs.q[28] = q28, s_ss_regs.q[29] = q29, s_ss_regs.q[30] = q30, \
    s_ss_regs.q[31] = q31; ss_done_part(t, 8);

PATCH_AT(0x8009bb80, word(0xd503237f), before, none, ss_ccs_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullCpuShapes) }
PATCH_AT(0x8009bb80, word(0xd503237f), before, none, ss_ccs_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullCpuShapes) }
PATCH_AT(0x8009bb80, word(0xd503237f), before, none, ss_ccs_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullCpuShapes) }
PATCH_AT(0x8009bb80, word(0xd503237f), before, none, ss_ccs_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullCpuShapes) }

PATCH_AT(0x805134c0, word(0xd503237f), before, none, ss_mis_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsModelInstanceSetup) }
PATCH_AT(0x805134c0, word(0xd503237f), before, none, ss_mis_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsModelInstanceSetup) }
PATCH_AT(0x805134c0, word(0xd503237f), before, none, ss_mis_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsModelInstanceSetup) }
PATCH_AT(0x805134c0, word(0xd503237f), before, none, ss_mis_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsModelInstanceSetup) }

PATCH_AT(0x8043d720, word(0xd503237f), before, none, ss_tvm_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsTeraViewMaskBuild) }
PATCH_AT(0x8043d720, word(0xd503237f), before, none, ss_tvm_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsTeraViewMaskBuild) }
PATCH_AT(0x8043d720, word(0xd503237f), before, none, ss_tvm_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsTeraViewMaskBuild) }
PATCH_AT(0x8043d720, word(0xd503237f), before, none, ss_tvm_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsTeraViewMaskBuild) }

PATCH_AT(0x8034cea0, word(0x394a4008), before, none, ss_wvl_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsWaterVolumeViewListBuild) }
PATCH_AT(0x8034cea0, word(0x394a4008), before, none, ss_wvl_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsWaterVolumeViewListBuild) }
PATCH_AT(0x8034cea0, word(0x394a4008), before, none, ss_wvl_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsWaterVolumeViewListBuild) }
PATCH_AT(0x8034cea0, word(0x394a4008), before, none, ss_wvl_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsWaterVolumeViewListBuild) }

PATCH_AT(0x80822260, word(0xd503237f), before, none, ss_cgo_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullGridOccluder) }
PATCH_AT(0x80822260, word(0xd503237f), before, none, ss_cgo_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullGridOccluder) }
PATCH_AT(0x80822260, word(0xd503237f), before, none, ss_cgo_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullGridOccluder) }
PATCH_AT(0x80822260, word(0xd503237f), before, none, ss_cgo_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullGridOccluder) }

PATCH_AT(0x812342c0, word(0xd503237f), before, none, ss_ci79_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullInstancesE79) }
PATCH_AT(0x812342c0, word(0xd503237f), before, none, ss_ci79_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullInstancesE79) }
PATCH_AT(0x812342c0, word(0xd503237f), before, none, ss_ci79_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullInstancesE79) }
PATCH_AT(0x812342c0, word(0xd503237f), before, none, ss_ci79_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullInstancesE79) }

PATCH_AT(0x83647b20, word(0xd503237f), before, none, ss_ci111_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullInstancesE111) }
PATCH_AT(0x83647b20, word(0xd503237f), before, none, ss_ci111_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullInstancesE111) }
PATCH_AT(0x83647b20, word(0xd503237f), before, none, ss_ci111_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullInstancesE111) }
PATCH_AT(0x83647b20, word(0xd503237f), before, none, ss_ci111_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullInstancesE111) }

PATCH_AT(0x83650800, word(0xd503237f), before, none, ss_cmv3_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullModelViews3) }
PATCH_AT(0x83650800, word(0xd503237f), before, none, ss_cmv3_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullModelViews3) }
PATCH_AT(0x83650800, word(0xd503237f), before, none, ss_cmv3_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullModelViews3) }
PATCH_AT(0x83650800, word(0xd503237f), before, none, ss_cmv3_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullModelViews3) }

PATCH_AT(0x836571f0, word(0xd503237f), before, none, ss_cmv19_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullModelViews19) }
PATCH_AT(0x836571f0, word(0xd503237f), before, none, ss_cmv19_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullModelViews19) }
PATCH_AT(0x836571f0, word(0xd503237f), before, none, ss_cmv19_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullModelViews19) }
PATCH_AT(0x836571f0, word(0xd503237f), before, none, ss_cmv19_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullModelViews19) }

PATCH_AT(0x8365b460, word(0xd503237f), before, none, ss_cmv27_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullModelViews27) }
PATCH_AT(0x8365b460, word(0xd503237f), before, none, ss_cmv27_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullModelViews27) }
PATCH_AT(0x8365b460, word(0xd503237f), before, none, ss_cmv27_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullModelViews27) }
PATCH_AT(0x8365b460, word(0xd503237f), before, none, ss_cmv27_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullModelViews27) }

PATCH_AT(0x836698b0, word(0xd503237f), before, none, ss_cmv59_x0, x0, x1, x2, x3, x4, x5, x6, x7, x8, x9, x10, x11, x12, x13, x14, x15) { SS_X0(kSsCullModelViews59) }
PATCH_AT(0x836698b0, word(0xd503237f), before, none, ss_cmv59_x16, x16, x17, x18, x19, x20, x21, x22, x23, x24, x25, x26, x27, x28, x29, x30, sp) { SS_X16(kSsCullModelViews59) }
PATCH_AT(0x836698b0, word(0xd503237f), before, none, ss_cmv59_q0, q0, q1, q2, q3, q4, q5, q6, q7, q8, q9, q10, q11, q12, q13, q14, q15) { SS_Q0(kSsCullModelViews59) }
PATCH_AT(0x836698b0, word(0xd503237f), before, none, ss_cmv59_q16, q16, q17, q18, q19, q20, q21, q22, q23, q24, q25, q26, q27, q28, q29, q30, q31) { SS_Q16(kSsCullModelViews59) }
