// The host side of hr/port/tests/replay.sh (see host.h): host <snapdir> <outdir>, from the repository root.
// Writes <outdir>/host.bin ({u64 page, 4096 bytes} per page the port wrote) and prints the hook differences.
#include "host.h"

#include <fcntl.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/personality.h>
#include <sys/stat.h>
#include <ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>

namespace replay {

Regs regs;

namespace {

constexpr uint64_t kPage = 0x1000;

struct Range {
    uint64_t a, n;
};
std::vector<Range> g_guest;   // (every guest mapping, sorted, merged: the fault handler's map)
uint64_t g_image_base, g_image_mem, g_image_size;
uint64_t* g_dirty;            // (the written pages, preallocated: the handler does not allocate)
size_t g_dirty_n, g_dirty_cap;
std::map<std::string, std::vector<Call>> g_calls;
std::map<std::string, size_t> g_next;
int g_hook_differ;

[[noreturn]] void die(const char* fmt, uint64_t a = 0, const char* s = "") {
    std::fprintf(stderr, "replay host: ");
    std::fprintf(stderr, fmt, a, s);
    std::fprintf(stderr, "\n");
    std::exit(2);
}

bool guest(uint64_t a) {
    auto it = std::upper_bound(g_guest.begin(), g_guest.end(), a, [](uint64_t v, const Range& r) { return v < r.a; });
    return it != g_guest.begin() && a < (it - 1)->a + (it - 1)->n;
}

void on_fault(int, siginfo_t* si, void* ctx) {
    const uint64_t a = (uint64_t)si->si_addr;
    const bool write = ((ucontext_t*)ctx)->uc_mcontext.gregs[REG_ERR] & 2;
    if (write && guest(a) && g_dirty_n < g_dirty_cap) {
        const uint64_t p = a & ~(kPage - 1);
        if (mprotect((void*)p, kPage, PROT_READ | PROT_WRITE) == 0) {
            g_dirty[g_dirty_n++] = p;
            return;
        }
    }
    char buf[160];
    const int n = std::snprintf(buf, sizeof buf, "replay host: the port %s %#" PRIx64 ", %s the snapshot's memory\n",
                                write ? "wrote" : "read", a, guest(a) ? "in" : "outside");
    (void)!::write(2, buf, (size_t)n);
    _exit(3);
}

std::string slurp(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) die("cannot read %s", 0, p.c_str());
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}
uint64_t json_hex(const std::string& j, const char* key) {
    const size_t k = j.find(std::string("\"") + key + "\"");
    if (k == std::string::npos) die("regs.json has no %s", 0, key);
    const size_t q = j.find('"', j.find(':', k) + 1);
    return std::strtoull(j.c_str() + q + 1, nullptr, 16);
}

struct Run {
    uint64_t a, n;
    int64_t off;   // -1: zero
};
struct Layer {
    std::string dir;
    std::vector<Run> runs;
    int fd = -1;
};
Layer load_layer(const std::string& d) {
    Layer l;
    l.dir = d;
    std::ifstream f(d + "/map.txt");
    if (!f) die("no map.txt in %s", 0, d.c_str());
    std::string a, n, o;
    while (f >> a >> n >> o) l.runs.push_back({std::stoull(a, nullptr, 16), std::stoull(n, nullptr, 16), o == "z" ? -1 : (int64_t)std::stoull(o, nullptr, 16)});
    l.fd = open((d + "/mem.bin").c_str(), O_RDONLY);
    if (l.fd < 0) die("cannot open %s/mem.bin", 0, d.c_str());
    return l;
}

void map_at(uint64_t a, uint64_t n, int fd, int64_t off, int flags) {
    void* p = mmap((void*)a, n, PROT_READ, flags | (fd < 0 ? MAP_ANONYMOUS : 0) | MAP_PRIVATE | MAP_NORESERVE, fd, fd < 0 ? 0 : off);
    if (p != (void*)a) {
        std::fprintf(stderr, "replay host: mapping %#" PRIx64 " +%#" PRIx64 " failed (%s): the host's own mappings overlap the guest's\n", a, n,
                     std::strerror(errno));
        std::exit(2);
    }
}

void map_snapshot(const std::string& dir) {
    const std::string rj = slurp(dir + "/regs.json");
    g_image_base = json_hex(rj, "image_base"), g_image_mem = json_hex(rj, "image_mem");
    g_image_size = (json_hex(rj, "image_size") + kPage - 1) & ~(kPage - 1);
    std::vector<Layer> layers;   // (base first, the snapshot's own last)
    layers.push_back(load_layer(dir));
    std::string base_dir;
    if (std::ifstream bf(dir + "/base.txt"); bf) {
        std::getline(bf, base_dir);
        struct stat st;
        if (base_dir[0] != '/' && stat(base_dir.c_str(), &st) != 0) base_dir = dir + "/../" + base_dir.substr(base_dir.rfind('/') + 1);
        layers.insert(layers.begin(), load_layer(base_dir));
    }
    // the regions (the image apart), merged
    std::vector<Range> rs;
    for (const char* name : {"regions.txt", "regions_host.txt"}) {
        std::string p = dir + "/" + name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0 && !base_dir.empty()) p = base_dir + "/" + name;
        std::ifstream f(p);
        std::string a, n, k;
        while (f >> a >> n >> k) {
            const uint64_t b = std::stoull(a, nullptr, 16), e = b + std::stoull(n, nullptr, 16);
            if (b < g_image_mem + g_image_size && e > g_image_mem) {   // (the image's region: mapped below)
                if (b < g_image_mem) rs.push_back({b, g_image_mem - b});
                if (e > g_image_mem + g_image_size) rs.push_back({g_image_mem + g_image_size, e - g_image_mem - g_image_size});
                continue;
            }
            rs.push_back({b, e - b});
        }
    }
    std::sort(rs.begin(), rs.end(), [](const Range& x, const Range& y) { return x.a < y.a; });
    std::vector<Range> merged;
    for (const Range& r : rs) {
        if (!merged.empty() && r.a <= merged.back().a + merged.back().n)
            merged.back().n = std::max(merged.back().a + merged.back().n, r.a + r.n) - merged.back().a;
        else
            merged.push_back(r);
    }
    for (const Range& r : merged) map_at(r.a, r.n, -1, 0, MAP_FIXED_NOREPLACE);
    g_guest = merged;
    auto inside = [&](uint64_t a, uint64_t n) {
        auto it = std::upper_bound(merged.begin(), merged.end(), a, [](uint64_t v, const Range& r) { return v < r.a; });
        return it != merged.begin() && a + n <= (it - 1)->a + (it - 1)->n;
    };
    // the image: one buffer at both addresses
    const int img = memfd_create("replay_image", 0);
    if (img < 0 || ftruncate(img, (off_t)g_image_size) != 0) die("memfd for the image");
    {
        const std::string ib = slurp("work/re/oot/export/image.bin");
        if (pwrite(img, ib.data(), std::min<uint64_t>(ib.size(), g_image_size), 0) < 0) die("image write");
    }
    std::vector<char> buf;
    const std::vector<char> zero(kPage);
    for (const Layer& l : layers)
        for (const Run& r : l.runs) {
            const uint64_t b = std::max(r.a, g_image_mem), e = std::min(r.a + r.n, g_image_mem + g_image_size);
            if (b >= e) continue;
            for (uint64_t p = b; p < e; p += kPage) {
                if (r.off < 0) {
                    (void)!pwrite(img, zero.data(), kPage, (off_t)(p - g_image_mem));
                } else {
                    buf.resize(kPage);
                    if (pread(l.fd, buf.data(), kPage, (off_t)(r.off + (p - r.a))) != (ssize_t)kPage) die("mem.bin read at %#" PRIx64, p);
                    (void)!pwrite(img, buf.data(), kPage, (off_t)(p - g_image_mem));
                }
            }
        }
    for (uint64_t at : {g_image_mem, g_image_base}) {
        void* p = mmap((void*)at, g_image_size, PROT_READ, MAP_SHARED | MAP_FIXED_NOREPLACE, img, 0);
        if (p != (void*)at) die("mapping the image at %#" PRIx64 " failed: the host's own mappings overlap", at);
        g_guest.push_back({at, g_image_size});
    }
    // the pages: the base's, then the snapshot's own over them
    size_t outside = 0;
    for (const Layer& l : layers)
        for (const Run& r : l.runs) {
            uint64_t a = r.a, n = r.n;
            int64_t off = r.off;
            // (the part outside the image)
            if (a < g_image_mem + g_image_size && a + n > g_image_mem) {
                if (a >= g_image_mem && a + n <= g_image_mem + g_image_size) continue;
                die("a run crosses the image's edge at %#" PRIx64, a);
            }
            if (inside(a, n)) {
                map_at(a, n, off < 0 ? -1 : l.fd, off, MAP_FIXED);
            } else {
                map_at(a, n, off < 0 ? -1 : l.fd, off, MAP_FIXED_NOREPLACE);
                g_guest.push_back({a, n});
                outside++;
            }
        }
    std::sort(g_guest.begin(), g_guest.end(), [](const Range& x, const Range& y) { return x.a < y.a; });
    if (outside) std::fprintf(stderr, "replay host: %zu runs outside the regions (mapped as they are)\n", outside);
}

template <class T> T rd(const std::string& s, size_t& o) {
    if (o + sizeof(T) > s.size()) die("calls.bin is short");
    T v;
    std::memcpy(&v, s.data() + o, sizeof v);
    o += sizeof v;
    return v;
}
std::vector<uint8_t> rd_blob(const std::string& s, size_t& o) {
    const uint32_t n = rd<uint32_t>(s, o);
    if (o + n > s.size()) die("calls.bin is short");
    std::vector<uint8_t> b(s.begin() + o, s.begin() + o + n);
    o += n;
    return b;
}

void load_calls(const std::string& p) {
    const std::string s = slurp(p);
    size_t o = 0;
    const uint32_t n = rd<uint32_t>(s, o);
    for (uint32_t i = 0; i < n; i++) {
        Call c;
        const auto nm = rd_blob(s, o);
        c.name.assign(nm.begin(), nm.end());
        for (auto& v : c.x) v = rd<uint64_t>(s, o);
        for (auto& v : c.d) v = rd<uint64_t>(s, o);
        c.sp = rd<uint64_t>(s, o);
        const uint32_t ni = rd<uint32_t>(s, o);
        for (uint32_t k = 0; k < ni; k++) {
            const int r = (int)rd<uint32_t>(s, o);
            c.ins.emplace_back(r, rd_blob(s, o));
        }
        c.rx[0] = rd<uint64_t>(s, o), c.rx[1] = rd<uint64_t>(s, o);
        for (auto& q : c.rq) q[0] = rd<uint64_t>(s, o), q[1] = rd<uint64_t>(s, o);
        const uint32_t nw = rd<uint32_t>(s, o);
        for (uint32_t k = 0; k < nw; k++) {
            const uint64_t a = rd<uint64_t>(s, o);
            c.writes.emplace_back(a, rd_blob(s, o));
        }
        auto& v = g_calls[c.name];
        c.index = (int)v.size();
        v.push_back(std::move(c));
    }
}

}  // namespace

const Call* next(const char* name) {
    auto& v = g_calls[name];
    size_t& k = g_next[name];
    if (k >= v.size()) {
        std::printf("hook %s #%zu: the port calls it, the engine made %zu calls\n", name, k, v.size());
        g_hook_differ++;
        k++;
        return nullptr;
    }
    return &v[k++];
}
bool mutate(const char* id) {
    const char* m = std::getenv("REPLAY_MUTATE");
    return m && std::strcmp(m, id) == 0;
}
void differ(const Call& c, const char* what) {
    std::printf("hook %s #%d: %s\n", c.name.c_str(), c.index, what);
    g_hook_differ++;
}
void expect(const Call& c, const char* what, uint64_t engine, uint64_t port) {
    if (engine == port) return;
    char b[200];
    std::snprintf(b, sizeof b, "%s: engine %#" PRIx64 " port %#" PRIx64, what, engine, port);
    differ(c, b);
}
void expect_in(const Call& c, int reg, const void* port, size_t n) {
    for (const auto& [r, bytes] : c.ins) {
        if (r != reg) continue;
        if (bytes.size() != n || std::memcmp(bytes.data(), port, n) != 0) {
            size_t i = 0;
            while (i < std::min(n, bytes.size()) && bytes[i] == static_cast<const uint8_t*>(port)[i]) i++;
            char b[200];
            std::snprintf(b, sizeof b, "the %zu bytes at x%d differ from +%#zx (engine %zu bytes)", n, reg, i, bytes.size());
            differ(c, b);
        }
        return;
    }
    char b[80];
    std::snprintf(b, sizeof b, "x%d's bytes were not recorded (functions.py ins)", reg);
    differ(c, b);
}
void apply(const Call& c, std::initializer_list<Alias> aliases) {
    for (const auto& [a, bytes] : c.writes) {
        bool done = false;
        for (const Alias& al : aliases)
            if (a >= al.engine && a + bytes.size() <= al.engine + al.n) {
                std::memcpy(static_cast<uint8_t*>(al.host) + (a - al.engine), bytes.data(), bytes.size());
                done = true;
                break;
            }
        if (done) continue;
        if (a < regs.sp && a + (1u << 20) >= regs.sp) {
            char b[160];
            std::snprintf(b, sizeof b, "the engine's callee wrote its caller's frame at %#" PRIx64 " (+%zu), no alias for it", a, bytes.size());
            differ(c, b);
            continue;
        }
        std::memcpy(reinterpret_cast<void*>(a), bytes.data(), bytes.size());
    }
}

}  // namespace replay

int main(int argc, char** argv) {
    using namespace replay;
    if (argc < 3) {
        std::fprintf(stderr, "usage: host <snapdir> <outdir>\n");
        return 2;
    }
    if (!(personality(0xffffffff) & ADDR_NO_RANDOMIZE)) {   // (the guest's addresses need the host's mappings fixed)
        personality(ADDR_NO_RANDOMIZE);
        execv("/proc/self/exe", argv);
        std::perror("execv");
        return 2;
    }
    const std::string dir = argv[1], out = argv[2];
    {
        const std::string r = slurp(out + "/regs.bin");
        if (r.size() != sizeof regs) die("regs.bin has the wrong size");
        std::memcpy(&regs, r.data(), sizeof regs);
    }
    load_calls(out + "/calls.bin");
    g_dirty_cap = 1u << 22;
    g_dirty = static_cast<uint64_t*>(std::malloc(g_dirty_cap * 8));
    map_snapshot(dir);
    struct sigaction sa = {};
    sa.sa_sigaction = on_fault;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, nullptr);
    sigaction(SIGBUS, &sa, nullptr);

    run();

    for (const auto& [name, v] : g_calls)
        if (g_next[name] < v.size()) {
            std::printf("hook %s: the engine made %zu calls, the port %zu\n", name.c_str(), v.size(), g_next[name]);
            g_hook_differ++;
        }
    FILE* f = std::fopen((out + "/host.bin").c_str(), "wb");
    if (!f) die("cannot write host.bin");
    std::vector<uint64_t> pages(g_dirty, g_dirty + g_dirty_n);
    for (uint64_t& p : pages)
        if (p >= g_image_base && p < g_image_base + g_image_size) p += g_image_mem - g_image_base;
    std::sort(pages.begin(), pages.end());
    pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
    for (uint64_t p : pages) {
        std::fwrite(&p, 8, 1, f);
        std::fwrite(reinterpret_cast<const void*>(p), 1, kPage, f);
    }
    std::fclose(f);
    std::printf("host: %zu pages written, %d hook differences\n", pages.size(), g_hook_differ);
    return 0;
}
