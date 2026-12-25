// host's page watch under concurrent writers, the way the renderer uses it: writer threads store into a watched range while
// a scanner repeatedly takes the written runs and copies those pages into a mirror. Once the writers stop, one last look
// must leave the mirror byte-identical to the source: a page left writable with its bit clear, or a bit taken but not
// reported, loses writes. Also: a look whose runs fill up leaves the rest for the next one; the kernel writing into a
// watched range (File::ReadAt's pread: under mprotect that is an EFAULT, not a fault) arrives and is reported, also while a
// scanner keeps protecting the pages again; a look over two watched ranges, an unwatched gap and an unmapped hole reports
// the written watched pages only; 12,000 ranges watched at once; unwatch and watch again racing writers and a scanner.
//
// With the argument "mprotect" the fallback runs (UseFallbackPageWatch); without it, userfaultfd and PAGEMAP_SCAN where the
// kernel allows them. With a second argument (the fallback's writable pages) faults open blocks of 64: a report may then
// cover more pages than were written, never fewer, so the exact checks become superset checks.
#include <pthread.h>
#include <sys/mman.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "host/host_File.h"
#include "host/host_PageWatch.h"

namespace {

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
enum { PAGES = 512, WRITERS = 6, ROUNDS = 400000 };
uint8_t *src, *mirror;
std::atomic<int> stop_scan{0};
int coarse;     // (a budget given: block opening, reports are supersets)
int fallback;   // (the mprotect fallback forced)

uint64_t xorshift(uint64_t *x) {
    *x ^= *x << 13, *x ^= *x >> 7, *x ^= *x << 17;
    return *x;
}

// every written run of [base, base + bytes) taken and copied from base into copy, until a scan leaves runs unfilled
void take_into(uint8_t *base, uint8_t *copy, size_t bytes, host::PageRun* runs, size_t max) {
    for (;;) {
        const int64_t n = host::TakeWrittenPages(base, bytes, {runs, static_cast<size_t>(max)});
        CHECK(n >= 0);
        for (int64_t i = 0; i < n; i++) {
            CHECK(runs[i].begin < runs[i].end && runs[i].end <= bytes && !(runs[i].begin & 4095) && !(runs[i].end & 4095));
            CHECK(i == 0 || runs[i - 1].end < runs[i].begin);
            memcpy(copy + runs[i].begin, base + runs[i].begin, runs[i].end - runs[i].begin);
        }
        if ((size_t)n < max) return;
    }
}
void take(host::PageRun* runs, size_t max) { take_into(src, mirror, PAGES * 4096, runs, max); }

// the pages of [base, base + pages) reported written, one byte each in out (0/1), until a scan leaves runs unfilled
void reported(uint8_t *base, size_t pages, uint8_t *out) {
    static host::PageRun runs[4096];
    memset(out, 0, pages);
    for (;;) {
        const int64_t n = host::TakeWrittenPages(base, pages * 4096, {runs, static_cast<size_t>(4096)});
        CHECK(n >= 0);
        for (int64_t i = 0; i < n; i++) {
            CHECK(runs[i].begin < runs[i].end && runs[i].end <= pages * 4096 && !(runs[i].begin & 4095) && !(runs[i].end & 4095));
            for (uint64_t p = runs[i].begin >> 12; p < runs[i].end >> 12; p++) out[p] = 1;
        }
        if (n < 4096) return;
    }
}

void *writer(void *arg) {
    uint64_t x = 0x9e3779b97f4a7c15ull * ((uintptr_t)arg + 1);
    for (int i = 0; i < ROUNDS; i++) {
        xorshift(&x);
        volatile uint64_t *w = (volatile uint64_t *)(src + (x % (PAGES * 4096 / 8)) * 8);
        *w = x;
    }
    return nullptr;
}

void *scanner(void *arg) {
    (void)arg;
    static host::PageRun runs[64];
    while (!stop_scan.load(std::memory_order_acquire)) take(runs, 3);   // (small max: exercises filled runs)
    return nullptr;
}

void test_concurrent(void) {
    src = static_cast<uint8_t*>(mmap(nullptr, PAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    mirror = static_cast<uint8_t*>(calloc(PAGES, 4096));
    CHECK(src != MAP_FAILED && mirror);
    CHECK(host::WatchPages(src, PAGES * 4096) == host::Error::None);

    // filled runs: every other page written, one run per call; all of them come back, none twice per write
    for (int p = 0; p < PAGES; p += 2) src[p * 4096] = 1;
    host::PageRun one[1];
    int seen = 0;
    for (int64_t n; (n = host::TakeWrittenPages(src, PAGES * 4096, {one, static_cast<size_t>(1)})) > 0;) {
        CHECK(n == 1 && !(one[0].begin & 4095) && one[0].end > one[0].begin);
        if (!coarse) CHECK(one[0].end - one[0].begin == 4096 && !((one[0].begin >> 12) & 1));
        memcpy(mirror + one[0].begin, src + one[0].begin, one[0].end - one[0].begin);
        seen++;
    }
    if (!coarse) CHECK(seen == PAGES / 2);
    CHECK(!memcmp(src, mirror, PAGES * 4096));

    stop_scan.store(0, std::memory_order_release);
    pthread_t w[WRITERS], s;
    CHECK(!pthread_create(&s, nullptr, scanner, nullptr));
    for (int i = 0; i < WRITERS; i++) CHECK(!pthread_create(&w[i], nullptr, writer, reinterpret_cast<void*>(static_cast<uintptr_t>(i))));
    for (int i = 0; i < WRITERS; i++) pthread_join(w[i], nullptr);
    stop_scan.store(1, std::memory_order_release);
    pthread_join(s, nullptr);
    static host::PageRun runs[PAGES];
    take(runs, PAGES);
    size_t bad = 0;
    for (size_t i = 0; i < PAGES * 4096u; i++) bad += src[i] != mirror[i];
    if (bad) fprintf(stderr, "%zu bytes lost\n", bad);
    CHECK(!bad);
    CHECK(host::UnwatchPages(src, PAGES * 4096) == host::Error::None);
    munmap(src, PAGES * 4096);
    free(mirror);
}

// ---- the kernel writing into a watched range: os_file_read_at (pread) ----
enum { KPAGES = 64, FILE_BYTES = 256 << 10 };
uint8_t *kdst, *kmirror;
std::atomic<int> kstop{0};
void *kscanner(void *arg) {
    (void)arg;
    static host::PageRun runs[8];
    while (!kstop.load(std::memory_order_acquire)) take_into(kdst, kmirror, KPAGES * 4096, runs, 8);
    return nullptr;
}
void test_kernel_write(void) {
    char path[] = "/tmp/os_mem_watch_XXXXXX";
    const int fd = mkstemp(path);
    CHECK(fd >= 0);
    uint8_t *data = static_cast<uint8_t*>(malloc(FILE_BYTES));
    CHECK(data);
    uint64_t x = 12345;
    for (size_t i = 0; i < FILE_BYTES; i++) data[i] = (uint8_t)xorshift(&x);
    CHECK(write(fd, data, FILE_BYTES) == FILE_BYTES);
    close(fd);
    host::Result<host::File> f = host::File::Open(path, host::OpenMode::Read);
    CHECK(f);
    unlink(path);

    kdst = static_cast<uint8_t*>(mmap(nullptr, KPAGES * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    kmirror = static_cast<uint8_t*>(calloc(KPAGES, 4096));
    CHECK(kdst != MAP_FAILED && kmirror);
    memset(kdst, 0xee, KPAGES * 4096);
    memset(kmirror, 0xee, KPAGES * 4096);
    CHECK(host::WatchPages(kdst, KPAGES * 4096) == host::Error::None);

    // one read into pages 1..6 (unaligned both ends): all of it arrives, exactly those pages reported
    CHECK(f->ReadAt({reinterpret_cast<std::byte*>(kdst + 4096 + 100), static_cast<size_t>(5 * 4096)}, 7) == 5 * 4096);
    CHECK(!memcmp(kdst + 4096 + 100, data + 7, 5 * 4096));
    uint8_t got[KPAGES];
    reported(kdst, KPAGES, got);
    for (int p = 0; p < KPAGES; p++) CHECK(got[p] == (p >= 1 && p <= 6));
    memcpy(kmirror, kdst, KPAGES * 4096);

    // reads racing a scanner that keeps protecting the pages again (EFAULT mid-read under mprotect)
    pthread_t s;
    kstop.store(0, std::memory_order_release);
    CHECK(!pthread_create(&s, nullptr, kscanner, nullptr));
    for (int i = 0; i < 3000; i++) {
        const size_t len = 1 + xorshift(&x) % (16 * 4096);
        const size_t at = xorshift(&x) % (FILE_BYTES - len);
        const size_t to = xorshift(&x) % (KPAGES * 4096 - len);
        CHECK(f->ReadAt({reinterpret_cast<std::byte*>(kdst + to), static_cast<size_t>(len)}, at) == (int64_t)len);
        CHECK(!memcmp(kdst + to, data + at, len));
    }
    kstop.store(1, std::memory_order_release);
    pthread_join(s, nullptr);
    static host::PageRun runs[KPAGES];
    take_into(kdst, kmirror, KPAGES * 4096, runs, KPAGES);
    CHECK(!memcmp(kdst, kmirror, KPAGES * 4096));

    CHECK(host::UnwatchPages(kdst, KPAGES * 4096) == host::Error::None);
    munmap(kdst, KPAGES * 4096);
    free(kmirror);
    free(data);
}

// ---- one scan over two watched ranges, an unwatched gap and an unmapped hole ----
void test_gap(void) {
    enum { N = 16 };
    uint8_t *m = static_cast<uint8_t*>(mmap(nullptr, N * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    CHECK(m != MAP_FAILED);
    CHECK(!munmap(m + 10 * 4096, 2 * 4096));   // (pages 10, 11: a hole)
    CHECK(host::WatchPages(m, 3 * 4096) == host::Error::None);
    CHECK(host::WatchPages(m + 5 * 4096, 3 * 4096) == host::Error::None);
    CHECK(host::WatchPages(m + 12 * 4096, 2 * 4096) == host::Error::None);
    CHECK(host::WatchPages(m + 6 * 4096, 4096) == host::Error::Invalid || !fallback);   // (overlap refused)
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
    reported(m, N, got);   // (taken: nothing left)
    for (int p = 0; p < N; p++) CHECK(!got[p]);
    // a scan starting inside a watched range and ending inside another
    m[2 * 4096] = 1, m[5 * 4096] = 1, m[7 * 4096] = 1;
    host::PageRun runs[8];
    const int64_t n = host::TakeWrittenPages(m + 2 * 4096, 4 * 4096, {runs, static_cast<size_t>(8)});   // (pages 2..5)
    CHECK(n >= 1);
    int saw2 = 0, saw5 = 0;
    for (int64_t i = 0; i < n; i++) {
        CHECK(runs[i].end <= 4 * 4096);
        for (uint64_t o = runs[i].begin; o < runs[i].end; o += 4096) {
            CHECK(o == 0 || o == 3 * 4096);   // (pages 2 and 5: 3 and 4 are not watched)
            saw2 |= o == 0, saw5 |= o == 3 * 4096;
        }
    }
    CHECK(saw2 && saw5);
    reported(m, N, got);
    CHECK(got[7] && !got[2] && !got[5]);   // (page 7 was outside that scan: still there)
    CHECK(host::UnwatchPages(m, 3 * 4096) == host::Error::None);
    CHECK(host::UnwatchPages(m + 5 * 4096, 3 * 4096) == host::Error::None);
    CHECK(host::UnwatchPages(m + 12 * 4096, 2 * 4096) == host::Error::None);
    munmap(m, 10 * 4096);
    munmap(m + 12 * 4096, 4 * 4096);
}

// ---- 12,000 ranges at once, written from several threads ----
enum { MANY = 12000, MANY_THREADS = 4 };
uint8_t *many;
void *many_writer(void *arg) {
    const int t = (int)(uintptr_t)arg;
    for (int i = t; i < MANY; i += MANY_THREADS)
        if (i % 7 == 0 || i % 11 == 0) many[(size_t)i * 2 * 4096 + (size_t)(i % 4096)] = (uint8_t)(i | 1);
    for (int i = t; i < MANY; i += MANY_THREADS) many[((size_t)i * 2 + 1) * 4096] = 1;   // (the gaps: not watched)
    return nullptr;
}
void test_many(void) {
    const size_t pages = (size_t)MANY * 2;
    many = static_cast<uint8_t*>(mmap(nullptr, pages * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0));
    CHECK(many != MAP_FAILED);
    for (int i = 0; i < MANY; i++) CHECK(host::WatchPages(many + (size_t)i * 2 * 4096, 4096) == host::Error::None);
    pthread_t w[MANY_THREADS];
    for (int i = 0; i < MANY_THREADS; i++) CHECK(!pthread_create(&w[i], nullptr, many_writer, reinterpret_cast<void*>(static_cast<uintptr_t>(i))));
    for (int i = 0; i < MANY_THREADS; i++) pthread_join(w[i], nullptr);
    uint8_t *got = static_cast<uint8_t*>(malloc(pages));
    CHECK(got);
    reported(many, pages, got);
    for (size_t p = 0; p < pages; p++) {
        const size_t i = p / 2;
        if (p & 1) CHECK(!got[p]);
        else if (i % 7 == 0 || i % 11 == 0) CHECK(got[p]);
        else if (!coarse) CHECK(!got[p]);
    }
    for (int i = 0; i < MANY; i++) CHECK(host::UnwatchPages(many + (size_t)i * 2 * 4096, 4096) == host::Error::None);
    free(got);
    munmap(many, pages * 4096);
}

// ---- unwatch and watch again racing writers (on those ranges and on others) and a scanner ----
enum { RR = 64, RR_PAGES = 4, RR_WRITERS = 4, RR_CHURNS = 300 };
uint8_t *rr, *rr_mirror;
std::atomic<int> rr_stop{0}, rr_scan_stop{0};
size_t rr_off(int r) { return (size_t)r * (RR_PAGES + 1) * 4096; }   // (a page of gap after each)
void *rr_writer(void *arg) {
    uint64_t x = 0x1234567ull * ((uintptr_t)arg + 3);
    while (!rr_stop.load(std::memory_order_acquire)) {
        const int r = (int)(xorshift(&x) % RR);
        volatile uint64_t *w = (volatile uint64_t *)(rr + rr_off(r) + (xorshift(&x) % (RR_PAGES * 4096 / 8)) * 8);
        *w = x;
    }
    return nullptr;
}
void *rr_scanner(void *arg) {
    (void)arg;
    static host::PageRun runs[16];
    while (!rr_scan_stop.load(std::memory_order_acquire)) take_into(rr, rr_mirror, rr_off(RR), runs, 16);
    return nullptr;
}
void test_unwatch_race(void) {
    rr = static_cast<uint8_t*>(mmap(nullptr, rr_off(RR), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
    rr_mirror = static_cast<uint8_t*>(calloc(1, rr_off(RR)));
    CHECK(rr != MAP_FAILED && rr_mirror);
    for (int r = 0; r < RR; r++) CHECK(host::WatchPages(rr + rr_off(r), RR_PAGES * 4096) == host::Error::None);
    pthread_t w[RR_WRITERS], s;
    CHECK(!pthread_create(&s, nullptr, rr_scanner, nullptr));
    for (int i = 0; i < RR_WRITERS; i++) CHECK(!pthread_create(&w[i], nullptr, rr_writer, reinterpret_cast<void*>(static_cast<uintptr_t>(i))));
    for (int k = 0; k < RR_CHURNS; k++)   // (the odd ranges come and go; the even ones stay watched throughout)
        for (int r = 1; r < RR; r += 2) {
            CHECK(host::UnwatchPages(rr + rr_off(r), RR_PAGES * 4096) == host::Error::None);
            CHECK(host::WatchPages(rr + rr_off(r), RR_PAGES * 4096) == host::Error::None);
        }
    rr_stop.store(1, std::memory_order_release);
    for (int i = 0; i < RR_WRITERS; i++) pthread_join(w[i], nullptr);
    rr_scan_stop.store(1, std::memory_order_release);
    pthread_join(s, nullptr);
    static host::PageRun runs[RR * RR_PAGES];
    take_into(rr, rr_mirror, rr_off(RR), runs, RR * RR_PAGES);
    for (int r = 0; r < RR; r += 2)
        CHECK(!memcmp(rr + rr_off(r), rr_mirror + rr_off(r), RR_PAGES * 4096));
    for (int r = 0; r < RR; r++) CHECK(host::UnwatchPages(rr + rr_off(r), RR_PAGES * 4096) == host::Error::None);
    munmap(rr, rr_off(RR));
    free(rr_mirror);
}

}  // namespace

int main(int argc, char **argv) {
    fallback = argc > 1 && !strcmp(argv[1], "mprotect");
    coarse = fallback && argc > 2;
    if (fallback) CHECK(host::UseFallbackPageWatch(coarse ? (size_t)strtoull(argv[2], nullptr, 10) : 0) == host::Error::None);
    test_concurrent();
    test_kernel_write();
    test_gap();
    test_many();
    test_unwatch_race();
    puts("ok");
    return 0;
}
