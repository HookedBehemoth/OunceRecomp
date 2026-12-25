/* libs/src/host/os_guest_linux.c's dirty-page watch (os_mem_watch / os_mem_written) under concurrent writers, the way
   vk_memory.cpp uses it: writer threads store into a watched range while a scanner repeatedly takes the written runs and
   copies those pages into a mirror. Once the writers stop, one last scan must leave the mirror byte-identical to the
   source: a page left writable with its dirty bit clear, or a dirty bit taken but not reported, loses writes.
   Also: a scan whose runs fill up leaves the rest dirty for the next scan (nothing taken unreported); the kernel writing
   into a watched range (os_file_read_at's pread: under mprotect that is an EFAULT, not a fault) arrives and is reported,
   also while a scanner keeps protecting the pages again; a scan spanning two watched ranges, an unwatched gap and an
   unmapped hole reports the written watched pages only; 12,000 ranges watched at once; unwatch and watch again racing
   writers (on those ranges and on others) and a scanner.
   Run with the argument "mprotect" for the fallback (os_mem_watch_test_fallback); without it, userfaultfd + PAGEMAP_SCAN
   when available. With a second argument (the fallback's writable-page budget), faults open 64-page blocks: reports may
   cover more pages than were written (never fewer), so exact checks become superset checks. */
#define _GNU_SOURCE
#include "os_guest.h"
#include "os.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
enum { PAGES = 512, WRITERS = 6, ROUNDS = 400000 };
static uint8_t *src, *mirror;
static volatile int stop_scan;
static int coarse;     /* (a budget given: block opening, reports are supersets) */
static int fallback;   /* (the mprotect fallback forced) */

static uint64_t xorshift(uint64_t *x) {
    *x ^= *x << 13, *x ^= *x >> 7, *x ^= *x << 17;
    return *x;
}

/* every written run of [base, base + bytes) taken and copied from base into copy, until a scan leaves runs unfilled */
static void take_into(uint8_t *base, uint8_t *copy, size_t bytes, uint64_t (*runs)[2], size_t max) {
    for (;;) {
        const long n = os_mem_written(base, bytes, runs, max);
        CHECK(n >= 0);
        for (long i = 0; i < n; i++) {
            CHECK(runs[i][0] < runs[i][1] && runs[i][1] <= bytes && !(runs[i][0] & 4095) && !(runs[i][1] & 4095));
            CHECK(i == 0 || runs[i - 1][1] < runs[i][0]);
            memcpy(copy + runs[i][0], base + runs[i][0], runs[i][1] - runs[i][0]);
        }
        if ((size_t)n < max) return;
    }
}
static void take(uint64_t (*runs)[2], size_t max) { take_into(src, mirror, PAGES * 4096, runs, max); }

/* the pages of [base, base + pages) reported written, one byte each in out (0/1), until a scan leaves runs unfilled */
static void reported(uint8_t *base, size_t pages, uint8_t *out) {
    static uint64_t runs[4096][2];
    memset(out, 0, pages);
    for (;;) {
        const long n = os_mem_written(base, pages * 4096, runs, 4096);
        CHECK(n >= 0);
        for (long i = 0; i < n; i++) {
            CHECK(runs[i][0] < runs[i][1] && runs[i][1] <= pages * 4096 && !(runs[i][0] & 4095) && !(runs[i][1] & 4095));
            for (uint64_t p = runs[i][0] >> 12; p < runs[i][1] >> 12; p++) out[p] = 1;
        }
        if (n < 4096) return;
    }
}

static void *writer(void *arg) {
    uint64_t x = 0x9e3779b97f4a7c15ull * ((uintptr_t)arg + 1);
    for (int i = 0; i < ROUNDS; i++) {
        xorshift(&x);
        volatile uint64_t *w = (volatile uint64_t *)(src + (x % (PAGES * 4096 / 8)) * 8);
        *w = x;
    }
    return NULL;
}

static void *scanner(void *arg) {
    (void)arg;
    static uint64_t runs[64][2];
    while (!__atomic_load_n(&stop_scan, __ATOMIC_ACQUIRE)) take(runs, 3);   /* (small max: exercises filled runs) */
    return NULL;
}

static void test_concurrent(void) {
    src = mmap(NULL, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    mirror = calloc(PAGES, 4096);
    CHECK(src != MAP_FAILED && mirror);
    CHECK(os_mem_watch(src, PAGES * 4096) == OS_OK);

    /* filled runs: every other page written, one run per call; all of them come back, none twice per write */
    for (int p = 0; p < PAGES; p += 2) src[p * 4096] = 1;
    uint64_t one[1][2];
    int seen = 0;
    for (long n; (n = os_mem_written(src, PAGES * 4096, one, 1)) > 0;) {
        CHECK(n == 1 && !(one[0][0] & 4095) && one[0][1] > one[0][0]);
        if (!coarse) CHECK(one[0][1] - one[0][0] == 4096 && !((one[0][0] >> 12) & 1));
        memcpy(mirror + one[0][0], src + one[0][0], one[0][1] - one[0][0]);
        seen++;
    }
    if (!coarse) CHECK(seen == PAGES / 2);
    CHECK(!memcmp(src, mirror, PAGES * 4096));

    __atomic_store_n(&stop_scan, 0, __ATOMIC_RELEASE);
    pthread_t w[WRITERS], s;
    CHECK(!pthread_create(&s, NULL, scanner, NULL));
    for (int i = 0; i < WRITERS; i++) CHECK(!pthread_create(&w[i], NULL, writer, (void *)(uintptr_t)i));
    for (int i = 0; i < WRITERS; i++) pthread_join(w[i], NULL);
    __atomic_store_n(&stop_scan, 1, __ATOMIC_RELEASE);
    pthread_join(s, NULL);
    static uint64_t runs[PAGES][2];
    take(runs, PAGES);
    size_t bad = 0;
    for (size_t i = 0; i < PAGES * 4096u; i++) bad += src[i] != mirror[i];
    if (bad) fprintf(stderr, "%zu bytes lost\n", bad);
    CHECK(!bad);
    CHECK(os_mem_unwatch(src, PAGES * 4096) == OS_OK);
    munmap(src, PAGES * 4096);
    free(mirror);
}

/* ---- the kernel writing into a watched range: os_file_read_at (pread) ---- */
enum { KPAGES = 64, FILE_BYTES = 256 << 10 };
static uint8_t *kdst, *kmirror;
static volatile int kstop;
static void *kscanner(void *arg) {
    (void)arg;
    static uint64_t runs[8][2];
    while (!__atomic_load_n(&kstop, __ATOMIC_ACQUIRE)) take_into(kdst, kmirror, KPAGES * 4096, runs, 8);
    return NULL;
}
static void test_kernel_write(void) {
    char path[] = "/tmp/os_mem_watch_XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    uint8_t *data = malloc(FILE_BYTES);
    CHECK(data);
    uint64_t x = 12345;
    for (size_t i = 0; i < FILE_BYTES; i++) data[i] = (uint8_t)xorshift(&x);
    CHECK(write(fd, data, FILE_BYTES) == FILE_BYTES);
    close(fd);
    int err = 0;
    os_file *f = os_file_open(path, OS_READ, &err);
    CHECK(f && !err);
    unlink(path);

    kdst = mmap(NULL, KPAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    kmirror = calloc(KPAGES, 4096);
    CHECK(kdst != MAP_FAILED && kmirror);
    memset(kdst, 0xee, KPAGES * 4096);
    memset(kmirror, 0xee, KPAGES * 4096);
    CHECK(os_mem_watch(kdst, KPAGES * 4096) == OS_OK);

    /* one read into pages 1..6 (unaligned both ends): all of it arrives, exactly those pages reported */
    CHECK(os_file_read_at(f, kdst + 4096 + 100, 5 * 4096, 7) == 5 * 4096);
    CHECK(!memcmp(kdst + 4096 + 100, data + 7, 5 * 4096));
    uint8_t got[KPAGES];
    reported(kdst, KPAGES, got);
    for (int p = 0; p < KPAGES; p++) CHECK(got[p] == (p >= 1 && p <= 6));
    memcpy(kmirror, kdst, KPAGES * 4096);

    /* reads racing a scanner that keeps protecting the pages again (EFAULT mid-read under mprotect) */
    pthread_t s;
    __atomic_store_n(&kstop, 0, __ATOMIC_RELEASE);
    CHECK(!pthread_create(&s, NULL, kscanner, NULL));
    for (int i = 0; i < 3000; i++) {
        const size_t len = 1 + xorshift(&x) % (16 * 4096);
        const size_t at = xorshift(&x) % (FILE_BYTES - len);
        const size_t to = xorshift(&x) % (KPAGES * 4096 - len);
        CHECK(os_file_read_at(f, kdst + to, len, at) == (int64_t)len);
        CHECK(!memcmp(kdst + to, data + at, len));
    }
    __atomic_store_n(&kstop, 1, __ATOMIC_RELEASE);
    pthread_join(s, NULL);
    static uint64_t runs[KPAGES][2];
    take_into(kdst, kmirror, KPAGES * 4096, runs, KPAGES);
    CHECK(!memcmp(kdst, kmirror, KPAGES * 4096));

    CHECK(os_mem_unwatch(kdst, KPAGES * 4096) == OS_OK);
    os_file_close(f);
    munmap(kdst, KPAGES * 4096);
    free(kmirror);
    free(data);
}

/* ---- one scan over two watched ranges, an unwatched gap and an unmapped hole ---- */
static void test_gap(void) {
    enum { N = 16 };
    uint8_t *m = mmap(NULL, N * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(m != MAP_FAILED);
    CHECK(!munmap(m + 10 * 4096, 2 * 4096));   /* (pages 10, 11: a hole) */
    CHECK(os_mem_watch(m, 3 * 4096) == OS_OK);
    CHECK(os_mem_watch(m + 5 * 4096, 3 * 4096) == OS_OK);
    CHECK(os_mem_watch(m + 12 * 4096, 2 * 4096) == OS_OK);
    CHECK(os_mem_watch(m + 6 * 4096, 4096) == OS_EINVAL || !fallback);   /* (overlap refused) */
    const uint8_t watched[N] = {1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 0, 1, 1, 0, 0};
    const uint8_t written[N] = {0, 1, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1, 1, 1, 0};
    for (int p = 0; p < N; p++) if (written[p]) m[p * 4096 + 17] = (uint8_t)p;
    uint8_t got[N];
    reported(m, N, got);
    for (int p = 0; p < N; p++) {
        if (watched[p] && written[p]) CHECK(got[p]);
        if (!watched[p]) CHECK(!got[p]);
        if (!coarse && watched[p] && !written[p]) CHECK(!got[p]);
    }
    reported(m, N, got);   /* (taken: nothing left) */
    for (int p = 0; p < N; p++) CHECK(!got[p]);
    /* a scan starting inside a watched range and ending inside another */
    m[2 * 4096] = 1, m[5 * 4096] = 1, m[7 * 4096] = 1;
    uint64_t runs[8][2];
    const long n = os_mem_written(m + 2 * 4096, 4 * 4096, runs, 8);   /* (pages 2..5) */
    CHECK(n >= 1);
    int saw2 = 0, saw5 = 0;
    for (long i = 0; i < n; i++) {
        CHECK(runs[i][1] <= 4 * 4096);
        for (uint64_t o = runs[i][0]; o < runs[i][1]; o += 4096) {
            CHECK(o == 0 || o == 3 * 4096);   /* (pages 2 and 5: 3 and 4 are not watched) */
            saw2 |= o == 0, saw5 |= o == 3 * 4096;
        }
    }
    CHECK(saw2 && saw5);
    reported(m, N, got);
    CHECK(got[7] && !got[2] && !got[5]);   /* (page 7 was outside that scan: still there) */
    CHECK(os_mem_unwatch(m, 3 * 4096) == OS_OK);
    CHECK(os_mem_unwatch(m + 5 * 4096, 3 * 4096) == OS_OK);
    CHECK(os_mem_unwatch(m + 12 * 4096, 2 * 4096) == OS_OK);
    munmap(m, 10 * 4096);
    munmap(m + 12 * 4096, 4 * 4096);
}

/* ---- 12,000 ranges at once, written from several threads ---- */
enum { MANY = 12000, MANY_THREADS = 4 };
static uint8_t *many;
static void *many_writer(void *arg) {
    const int t = (int)(uintptr_t)arg;
    for (int i = t; i < MANY; i += MANY_THREADS)
        if (i % 7 == 0 || i % 11 == 0) many[(size_t)i * 2 * 4096 + (size_t)(i % 4096)] = (uint8_t)(i | 1);
    for (int i = t; i < MANY; i += MANY_THREADS) many[((size_t)i * 2 + 1) * 4096] = 1;   /* (the gaps: not watched) */
    return NULL;
}
static void test_many(void) {
    const size_t pages = (size_t)MANY * 2;
    many = mmap(NULL, pages * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    CHECK(many != MAP_FAILED);
    for (int i = 0; i < MANY; i++) CHECK(os_mem_watch(many + (size_t)i * 2 * 4096, 4096) == OS_OK);
    pthread_t w[MANY_THREADS];
    for (int i = 0; i < MANY_THREADS; i++) CHECK(!pthread_create(&w[i], NULL, many_writer, (void *)(uintptr_t)i));
    for (int i = 0; i < MANY_THREADS; i++) pthread_join(w[i], NULL);
    uint8_t *got = malloc(pages);
    CHECK(got);
    reported(many, pages, got);
    for (size_t p = 0; p < pages; p++) {
        const size_t i = p / 2;
        if (p & 1) CHECK(!got[p]);
        else if (i % 7 == 0 || i % 11 == 0) CHECK(got[p]);
        else if (!coarse) CHECK(!got[p]);
    }
    for (int i = 0; i < MANY; i++) CHECK(os_mem_unwatch(many + (size_t)i * 2 * 4096, 4096) == OS_OK);
    free(got);
    munmap(many, pages * 4096);
}

/* ---- unwatch and watch again racing writers (on those ranges and on others) and a scanner ---- */
enum { RR = 64, RR_PAGES = 4, RR_WRITERS = 4, RR_CHURNS = 300 };
static uint8_t *rr, *rr_mirror;
static volatile int rr_stop, rr_scan_stop;
static size_t rr_off(int r) { return (size_t)r * (RR_PAGES + 1) * 4096; }   /* (a page of gap after each) */
static void *rr_writer(void *arg) {
    uint64_t x = 0x1234567ull * ((uintptr_t)arg + 3);
    while (!__atomic_load_n(&rr_stop, __ATOMIC_ACQUIRE)) {
        const int r = (int)(xorshift(&x) % RR);
        volatile uint64_t *w = (volatile uint64_t *)(rr + rr_off(r) + (xorshift(&x) % (RR_PAGES * 4096 / 8)) * 8);
        *w = x;
    }
    return NULL;
}
static void *rr_scanner(void *arg) {
    (void)arg;
    static uint64_t runs[16][2];
    while (!__atomic_load_n(&rr_scan_stop, __ATOMIC_ACQUIRE)) take_into(rr, rr_mirror, rr_off(RR), runs, 16);
    return NULL;
}
static void test_unwatch_race(void) {
    rr = mmap(NULL, rr_off(RR), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    rr_mirror = calloc(1, rr_off(RR));
    CHECK(rr != MAP_FAILED && rr_mirror);
    for (int r = 0; r < RR; r++) CHECK(os_mem_watch(rr + rr_off(r), RR_PAGES * 4096) == OS_OK);
    pthread_t w[RR_WRITERS], s;
    CHECK(!pthread_create(&s, NULL, rr_scanner, NULL));
    for (int i = 0; i < RR_WRITERS; i++) CHECK(!pthread_create(&w[i], NULL, rr_writer, (void *)(uintptr_t)i));
    for (int k = 0; k < RR_CHURNS; k++)   /* (the odd ranges come and go; the even ones stay watched throughout) */
        for (int r = 1; r < RR; r += 2) {
            CHECK(os_mem_unwatch(rr + rr_off(r), RR_PAGES * 4096) == OS_OK);
            CHECK(os_mem_watch(rr + rr_off(r), RR_PAGES * 4096) == OS_OK);
        }
    __atomic_store_n(&rr_stop, 1, __ATOMIC_RELEASE);
    for (int i = 0; i < RR_WRITERS; i++) pthread_join(w[i], NULL);
    __atomic_store_n(&rr_scan_stop, 1, __ATOMIC_RELEASE);
    pthread_join(s, NULL);
    static uint64_t runs[RR * RR_PAGES][2];
    take_into(rr, rr_mirror, rr_off(RR), runs, RR * RR_PAGES);
    for (int r = 0; r < RR; r += 2)
        CHECK(!memcmp(rr + rr_off(r), rr_mirror + rr_off(r), RR_PAGES * 4096));
    for (int r = 0; r < RR; r++) CHECK(os_mem_unwatch(rr + rr_off(r), RR_PAGES * 4096) == OS_OK);
    munmap(rr, rr_off(RR));
    free(rr_mirror);
}

int main(int argc, char **argv) {
    fallback = argc > 1 && !strcmp(argv[1], "mprotect");
    coarse = fallback && argc > 2;
    if (fallback) CHECK(os_mem_watch_test_fallback(coarse ? (size_t)strtoull(argv[2], NULL, 10) : 0) == OS_OK);
    test_concurrent();
    test_kernel_write();
    test_gap();
    test_many();
    test_unwatch_race();
    puts("ok");
    return 0;
}
