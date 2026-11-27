// The in-process comparator's core (compare.h)
#include "compare.h"

#include <algorithm>
#include <unordered_map>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
#include <tuple>
#include <sstream>

#define XXH_INLINE_ALL
#include "common/xxhash.h"

namespace hr::cmp {
namespace {

// (verify.py FORMATS: per VkFormat the channels, the decoding and the rounding per channel ('rel': a relative ulp,
// 'abs': a step))
enum Kind { U8, U8I, U16, U16I, U32I, F16, F32, R11, D24, A2B10 };
struct Round {
    bool rel;
    double q;
};
struct Format {
    int channels;
    Kind kind;
    Round round[4];
};
constexpr Round kF16{true, 1.0 / 1024}, kR11{true, 1.0 / 64}, kR10{true, 1.0 / 32}, kF32{true, 1.0 / 1048576};
constexpr Round kU8{false, 1.0 / 255}, kU16{false, 1.0 / 65535}, kI{false, 0}, kD24{false, 1.0 / 16777215}, kU10{false, 1.0 / 1023},
    kU2{false, 1.0 / 3};
bool format_of(uint32_t f, Format& out) {
    switch (f) {
    case 9: out = {1, U8, {kU8}}; return true;              // (R8_UNORM)
    case 16: out = {2, U8, {kU8, kU8}}; return true;        // (R8G8_UNORM)
    case 37: case 43: case 44: case 50: out = {4, U8, {kU8, kU8, kU8, kU8}}; return true;   // (RGBA8 / BGRA8, UNORM and SRGB as stored)
    case 64: out = {4, A2B10, {kU10, kU10, kU10, kU2}}; return true;   // (A2B10G10R10_UNORM_PACK32)
    case 13: out = {1, U8I, {kI}}; return true;             // (R8_UINT)
    case 70: case 124: out = {1, U16, {kU16}}; return true; // (R16_UNORM, D16_UNORM)
    case 77: out = {2, U16, {kU16, kU16}}; return true;
    case 91: out = {4, U16, {kU16, kU16, kU16, kU16}}; return true;
    case 74: out = {1, U16I, {kI}}; return true;
    case 81: out = {2, U16I, {kI, kI}}; return true;
    case 98: out = {1, U32I, {kI}}; return true;
    case 76: out = {1, F16, {kF16}}; return true;
    case 83: out = {2, F16, {kF16, kF16}}; return true;
    case 97: out = {4, F16, {kF16, kF16, kF16, kF16}}; return true;
    case 100: case 126: case 130: out = {1, F32, {kF32}}; return true;   // (R32_SFLOAT, D32_SFLOAT, D32_SFLOAT_S8_UINT's depth)
    case 103: out = {2, F32, {kF32, kF32}}; return true;
    case 109: out = {4, F32, {kF32, kF32, kF32, kF32}}; return true;
    case 122: out = {3, R11, {kR11, kR11, kR10}}; return true;   // (B10G11R11_UFLOAT_PACK32)
    case 125: case 129: out = {1, D24, {kD24}}; return true;     // (X8_D24_UNORM_PACK32, D24_UNORM_S8_UINT's depth)
    default: return false;
    }
}
size_t texel_size(const Format& f) {
    switch (f.kind) {
    case U8: case U8I: return f.channels;
    case U16: case U16I: case F16: return 2 * f.channels;
    case U32I: case F32: return 4 * f.channels;
    case R11: case D24: case A2B10: return 4;
    }
    return 0;
}
double half(uint16_t h) {
    const int e = h >> 10 & 31, m = h & 1023;
    const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? (m ? NAN : INFINITY) : std::ldexp(m + 1024, e - 25);
    return h & 0x8000 ? -v : v;
}
double small_float(uint32_t v, int bits) {   // (an unsigned float of 5 exponent bits, verify.py r11)
    const int e = v >> bits & 31;
    const double m = v & ((1u << bits) - 1);
    return e == 0 ? m / (1 << bits) * std::ldexp(1.0, -14) : (1 + m / (1 << bits)) * std::ldexp(1.0, e - 15);
}
void texel(const Format& f, uint32_t format, const uint8_t* p, double out[4]) {
    switch (f.kind) {
    case U8: for (int c = 0; c < f.channels; c++) out[c] = p[c] / 255.0; break;
    case U8I: for (int c = 0; c < f.channels; c++) out[c] = p[c]; break;
    case U16: case U16I:
        for (int c = 0; c < f.channels; c++) {
            uint16_t v;
            std::memcpy(&v, p + 2 * c, 2);
            out[c] = f.kind == U16 ? v / 65535.0 : v;
        }
        break;
    case U32I:
        for (int c = 0; c < f.channels; c++) {
            uint32_t v;
            std::memcpy(&v, p + 4 * c, 4);
            out[c] = v;
        }
        break;
    case F16:
        for (int c = 0; c < f.channels; c++) {
            uint16_t v;
            std::memcpy(&v, p + 2 * c, 2);
            out[c] = half(v);
        }
        break;
    case F32:
        for (int c = 0; c < f.channels; c++) {
            float v;
            std::memcpy(&v, p + 4 * c, 4);
            out[c] = v;
        }
        break;
    case R11: {
        uint32_t v;
        std::memcpy(&v, p, 4);
        out[0] = small_float(v & 0x7ff, 6), out[1] = small_float(v >> 11 & 0x7ff, 6), out[2] = small_float(v >> 22 & 0x3ff, 5);
        break;
    }
    case D24: {
        uint32_t v;
        std::memcpy(&v, p, 4);
        out[0] = (v & 0xffffff) / 16777215.0;
        break;
    }
    case A2B10: {
        uint32_t v;
        std::memcpy(&v, p, 4);
        out[0] = (v & 1023) / 1023.0, out[1] = (v >> 10 & 1023) / 1023.0, out[2] = (v >> 20 & 1023) / 1023.0, out[3] = (v >> 30) / 3.0;
        break;
    }
    }
    if (format == 44 || format == 50) std::swap(out[0], out[2]);   // (BGRA in memory: as RGBA)
}

std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> c;
    size_t at = 0;
    for (;;) {
        const size_t e = line.find(sep, at);
        c.push_back(line.substr(at, e == std::string::npos ? std::string::npos : e - at));
        if (e == std::string::npos) return c;
        at = e + 1;
    }
}

/// The draw's world translation: the shape block c4's 3x4 translation plus its world offset at +0x40, from the c4 of a
/// stage whose program reads c4 (`reads` by the stage's key: 0 the vertex key, 1 the fragment key; without reads, the
/// vertex stage only). A stage that does not read c4 can keep an earlier draw's block bound (the game's fragment
/// program acfb185a reads no c4; its stage 1 c4 is the previous shape's)
/// A game mesh-task draw (DrawMeshTasks: a meshlet shape's, the task / mesh stages 7 / 6): its shape block is the mesh
/// stage's c4; the stage 0 c4 bound beside it is another draw's
const Block* mesh_task_c4(const Draw& d) {
    for (const Block& b : d.blocks)
        if (b.stage == 6 && b.bank == 4 && b.bytes.size() >= 0x4c) return &b;
    return nullptr;
}

bool world_of(const Draw& d, float out[3], const Reads* reads = nullptr) {
    if (const Block* b = mesh_task_c4(d)) {   // (a mesh-task draw: the mesh stage's shape block)
        float m[12], o[3];
        std::memcpy(m, b->bytes.data(), sizeof m), std::memcpy(o, b->bytes.data() + 0x40, sizeof o);
        out[0] = m[3] + o[0], out[1] = m[7] + o[1], out[2] = m[11] + o[2];
        return true;
    }
    auto reads_c4 = [&](int st) {
        if (!reads) return st == 0;
        const auto rk = reads->read.find(d.keys[st == 1 ? 1 : 0]);
        return rk != reads->read.end() && rk->second.count(4) != 0;
    };
    for (int st : {0, 1})
        if (reads_c4(st))
            for (const Block& b : d.blocks)
                // (a c4 longer than gsys_shape's 0x100 bytes is another block at c4: the shadow mask merge binds
                // gsys_environment there, whose words are no world)
                if (b.stage == st && b.bank == 4 && b.bytes.size() >= 0x4c && b.bytes.size() <= 0x100) {
                    float m[12], o[3];
                    std::memcpy(m, b.bytes.data(), sizeof m), std::memcpy(o, b.bytes.data() + 0x40, sizeof o);
                    // (identity rows: a skinned or instanced draw, whose world is in its bones or its instance data; no world)
                    static const float kIdentity[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
                    if (std::memcmp(m, kIdentity, sizeof m) == 0) return false;
                    out[0] = m[3] + o[0], out[1] = m[7] + o[1], out[2] = m[11] + o[2];
                    return true;
                }
    return false;
}

/// The draw's origin for the pixel attribution only: its world (world_of), else for a skinned draw (identity c4 rows, a
/// bone palette at stage 0 c6 whose first 3x4 has unit-length rows) bone 0's translation plus c4 +0x40
bool origin_of(const Draw& d, float out[3], const Reads* reads) {
    if (world_of(d, out, reads)) return true;
    const Block *c4 = nullptr, *c6 = nullptr;
    for (const Block& b : d.blocks)
        if (b.stage == 0 && b.bank == 4 && b.bytes.size() >= 0x4c) c4 = &b;
        else if (b.stage == 0 && b.bank == 6 && b.bytes.size() >= 48) c6 = &b;
    if (!c4 || !c6) return false;
    float m[12], o[3];
    std::memcpy(m, c6->bytes.data(), sizeof m), std::memcpy(o, c4->bytes.data() + 0x40, sizeof o);
    for (int r = 0; r < 3; r++) {
        const float n = m[4 * r] * m[4 * r] + m[4 * r + 1] * m[4 * r + 1] + m[4 * r + 2] * m[4 * r + 2];
        if (!(n > 0.25f && n < 4.0f)) return false;
    }
    out[0] = m[3] + o[0], out[1] = m[7] + o[1], out[2] = m[11] + o[2];
    return true;
}

const Block* block_of(const Draw& d, int stage, uint32_t bank) {
    for (const Block& b : d.blocks)
        if (b.stage == stage && b.bank == bank) return &b;
    return nullptr;
}

std::string keys_text(const Draw& d) {
    char s[64];
    std::snprintf(s, sizeof s, "%016llx/%016llx", (unsigned long long)d.keys[0], (unsigned long long)d.keys[1]);
    return s;
}

}  // namespace

uint64_t hash(const std::vector<uint8_t>& bytes) { return XXH64(bytes.data(), bytes.size(), 0); }

namespace {
struct Out {
    std::string s;
    void u32(uint32_t v) { s.append((const char*)&v, 4); }
    void u64(uint64_t v) { s.append((const char*)&v, 8); }
    void str(const std::string& v) { u32((uint32_t)v.size()), s += v; }
    void bytes(const std::vector<uint8_t>& v) { s.append((const char*)v.data(), v.size()); }
};
struct In {
    const std::string& s;
    size_t at = 0;
    bool ok = true;
    bool take(void* p, size_t n) {
        if (!ok || at + n > s.size()) return ok = false;
        std::memcpy(p, s.data() + at, n), at += n;
        return true;
    }
    uint32_t u32() { uint32_t v = 0; take(&v, 4); return v; }
    uint64_t u64() { uint64_t v = 0; take(&v, 8); return v; }
    std::string str() {
        const uint32_t n = u32();
        if (!ok || at + n > s.size()) return ok = false, std::string();
        std::string v = s.substr(at, n);
        at += n;
        return v;
    }
    std::vector<uint8_t> bytes(uint64_t n) {
        if (!ok || at + n > s.size()) return ok = false, std::vector<uint8_t>();
        std::vector<uint8_t> v(s.begin() + at, s.begin() + at + n);
        at += n;
        return v;
    }
};
bool slurp(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), {});
    return true;
}
}  // namespace

bool write_target(const std::string& path, const Target& t, std::string& error) {
    Out o;
    o.s.append("HRCMP2\0\0", 8);
    o.str(t.name), o.u32(t.image.format), o.u32(t.image.width), o.u32(t.image.height), o.u64(t.image.bytes.size()), o.bytes(t.image.bytes);
    o.u32(t.have_draws), o.u32((uint32_t)t.draws.size());
    for (const Draw& d : t.draws) {
        o.u64(d.keys[0]), o.u64(d.keys[1]), o.str(d.label), o.u32(d.pass), o.u32(d.count), o.u32(d.instances), o.u32((uint32_t)d.blocks.size());
        for (const Block& b : d.blocks) o.u32((uint32_t)b.stage), o.u32(b.bank), o.u32((uint32_t)b.bytes.size()), o.bytes(b.bytes);
    }
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return error = path + ": not writable", false;
    const bool ok = std::fwrite(o.s.data(), 1, o.s.size(), f) == o.s.size();
    return (std::fclose(f) == 0 && ok) || (error = path + ": write failed", false);
}

bool read_target(const std::string& path, Target& t, std::string& error) {
    std::string s;
    if (!slurp(path, s)) return error = path + ": not readable", false;
    const bool v2 = s.size() >= 8 && s.compare(0, 8, std::string("HRCMP2\0\0", 8)) == 0;
    if (!v2 && (s.size() < 8 || s.compare(0, 8, std::string("HRCMP1\0\0", 8)) != 0)) return error = path + ": not HRCMP1 / 2", false;
    In in{s, 8};
    t = Target{};
    t.name = in.str(), t.image.format = in.u32(), t.image.width = in.u32(), t.image.height = in.u32();
    t.image.bytes = in.bytes(in.u64());
    t.have_draws = in.u32() != 0;
    const uint32_t n = in.u32();
    for (uint32_t i = 0; i < n && in.ok; i++) {
        Draw d;
        d.keys[0] = in.u64(), d.keys[1] = in.u64(), d.label = in.str(), d.pass = in.u32();
        if (v2) d.count = in.u32(), d.instances = in.u32();
        const uint32_t nb = in.u32();
        for (uint32_t j = 0; j < nb && in.ok; j++) {
            Block b;
            b.stage = (int)in.u32(), b.bank = in.u32();
            b.bytes = in.bytes(in.u32());
            d.blocks.push_back(std::move(b));
        }
        t.draws.push_back(std::move(d));
    }
    return in.ok || (error = path + ": truncated", false);
}

bool read_hstex(const std::string& path, Image& out, std::string& error) {
    std::string s;
    if (!slurp(path, s)) return error = path + ": not readable", false;
    if (s.size() < 96 || s.compare(0, 6, "HSTEX1") != 0) return error = path + ": not HSTEX1", false;
    uint32_t w[14];
    uint64_t lv[2];
    std::memcpy(w, s.data() + 8, sizeof w), std::memcpy(lv, s.data() + 80, sizeof lv);
    Format f;
    if (!format_of(w[0], f)) return error = path + ": format " + std::to_string(w[0]) + " not known", false;
    const uint64_t n = (uint64_t)w[3] * w[4] * texel_size(f);
    if (lv[0] + n > s.size()) return error = path + ": level 0 past the end", false;
    out.format = w[0], out.width = w[3], out.height = w[4];
    out.bytes.assign(s.begin() + lv[0], s.begin() + lv[0] + n);
    return true;
}

bool load_reads(const std::string& path, const std::vector<uint64_t>& keys, Reads& out, std::string& error) {
    std::ifstream f(path);
    if (!f) return error = path + ": not readable (tools/verify/verify.py makes it from tools/shaders/cbufreads)", false;
    const std::set<uint64_t> want(keys.begin(), keys.end());
    std::map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>>* cur = nullptr;
    for (std::string line; std::getline(f, line);) {
        if (line.compare(0, 6, "stage ") == 0) {
            const auto c = split(line, ' ');
            const uint64_t k = c.size() > 2 ? std::strtoull(c[2].c_str(), nullptr, 16) : 0;
            cur = want.count(k) ? &out.read[k] : nullptr;
        } else if (cur && line.compare(0, 5, "read ") == 0) {
            const auto c = split(line, ' ');
            if (c.size() >= 4)
                (*cur)[(uint32_t)std::stoul(c[1])].push_back({(uint32_t)std::strtoul(c[2].c_str(), nullptr, 16), (uint32_t)std::stoul(c[3])});
        }
    }
    return true;
}

bool parse_trace(const std::string& tsv, const std::string& bin, std::vector<Draw>& out, std::string& error) {
    std::map<uint32_t, Draw> by_seq;
    std::map<uint32_t, std::map<int, uint64_t>> stage_keys;
    std::istringstream in(tsv);
    std::string line;
    std::getline(in, line);   // (the header)
    while (std::getline(in, line)) {
        const auto c = split(line, '\t');
        if (c.size() < 11) return error = "trace: a short row: " + line, false;
        const uint32_t seq = (uint32_t)std::stoul(c[0]);
        Draw& d = by_seq[seq];
        d.seq = seq;
        if (!d.pass) d.pass = (uint32_t)std::stoul(c[1]), d.extent = c[2];
        if (d.label.empty()) d.label = c[3];
        const int stage = std::stoi(c[4]);
        const uint64_t key = std::strtoull(c[5].c_str(), nullptr, 16);
        if (c[6] == "k") stage_keys[seq][stage] = key;
        else if (c[6] == "n") {   // (the draw's counts; a shape's submesh runs: one row each, the indices summed; (0, 0): no run)
            const uint32_t n = (uint32_t)std::stoul(c[9]), inst = (uint32_t)std::stoul(c[7]);
            d.count += n, d.instances = std::max(d.instances, inst), d.runs += n || inst ? 1 : 0, d.counted = true;
        }
        else if (c[6] == "u") {
            const uint64_t off = std::stoull(c[8]), len = std::stoull(c[9]);
            if (!len) continue;
            if (off + len > bin.size()) return error = "trace: a block past the bin's end: " + line, false;
            d.blocks.push_back({stage, (uint32_t)std::stoul(c[7]), std::vector<uint8_t>(bin.begin() + off, bin.begin() + off + len)});
        } else if (c[6] == "t")
            d.textures.push_back({stage, (uint32_t)std::stoul(c[7]), (uint32_t)std::strtoull(c[10].c_str(), nullptr, 16)});
    }
    for (auto& [seq, d] : by_seq) {
        const auto& k = stage_keys[seq];
        for (int st : {0, 7, 5})   // (verify.py: the VS, else the mesh, else the compute key)
            if (k.count(st)) {
                d.keys[0] = k.at(st);
                break;
            }
        if (k.count(1)) d.keys[1] = k.at(1);
        if (d.counted && !d.runs) continue;   // (a shape none of whose submesh runs is visible: nothing drawn)
        out.push_back(std::move(d));
    }
    return true;
}

ImageResult compare_images(const Image& g, const Image& z) {
    ImageResult r;
    Format fg, fz;
    if (!format_of(g.format, fg) || !format_of(z.format, fz)) return r.why = "format " + std::to_string(g.format) + " / " + std::to_string(z.format) + " not known", r;
    if (g.width != z.width || g.height != z.height)
        return r.why = "extent " + std::to_string(g.width) + "x" + std::to_string(g.height) + " / " + std::to_string(z.width) + "x" + std::to_string(z.height), r;
    const size_t n = (size_t)g.width * g.height, sg = texel_size(fg), sz = texel_size(fz);
    if (g.bytes.size() < n * sg || z.bytes.size() < n * sz) return r.why = "fewer bytes than the extent needs", r;
    r.comparable = true, r.total = n;
    r.hash_equal = g.format == z.format && g.bytes.size() == z.bytes.size() && hash(g.bytes) == hash(z.bytes);
    if (r.hash_equal) return r;
    const int ch = std::min(fg.channels, fz.channels);
    double sum = 0;
    for (size_t i = 0; i < n; i++) {
        double a[4] = {}, b[4] = {};
        texel(fg, g.format, g.bytes.data() + i * sg, a), texel(fz, z.format, z.bytes.data() + i * sz, b);
        bool over = false;
        for (int c = 0; c < ch; c++) {
            const double d = std::fabs(a[c] - b[c]);
            double tol = 0;
            for (const Round& q : {fg.round[c], fz.round[c]}) {
                tol += q.rel ? q.q * std::max(std::fabs(a[c]), std::fabs(b[c])) : q.q;
                if (q.rel && q.q > 1.0 / 4096) tol += 1.0 / 16384;   // (the smallest normal half / packed float)
            }
            r.max = std::max(r.max, d), sum += d;
            over |= d > tol;
        }
        if (over) {
            if (!r.beyond)
                for (int c = 0; c < 4; c++) r.x = (int)(i % g.width), r.y = (int)(i / g.width), r.game[c] = (float)a[c], r.ours[c] = (float)b[c];
            r.beyond++;
        }
    }
    r.mean = sum / ((double)n * ch);
    return r;
}

uint32_t aligned_pass(const Target& G, const std::vector<Draw>& our_draws) {
    const std::string extent = std::to_string(G.image.width) + "x" + std::to_string(G.image.height);
    // (per rendering of the extent: the game draws an hr draw of its keys stands for at its world (within 1 cm), then the
    // hr draws sharing a key pair with the pass. The worlds tell apart renderings of the same programs: the cascades)
    std::map<std::pair<uint64_t, uint64_t>, std::vector<const Draw*>> want;
    for (const Draw& d : G.draws) want[{d.keys[0], d.keys[1]}].push_back(&d);
    std::map<uint32_t, std::pair<uint32_t, uint32_t>> score;
    std::map<uint32_t, std::set<const Draw*>> placed;
    for (const Draw& d : our_draws) {
        if (!d.pass || d.extent != extent) continue;
        const auto w = want.find({d.keys[0], d.keys[1]});
        if (w == want.end()) continue;
        score[d.pass].second++;
        float zw[3];
        if (!world_of(d, zw)) continue;
        for (const Draw* g : w->second) {
            float gw[3];
            if (placed[d.pass].count(g) || !world_of(*g, gw)) continue;
            const float dx = gw[0] - zw[0], dy = gw[1] - zw[1], dz = gw[2] - zw[2];
            if (dx * dx + dy * dy + dz * dz <= 0.0001f) {
                placed[d.pass].insert(g), score[d.pass].first++;
                break;
            }
        }
    }
    uint32_t pass = 0;
    std::pair<uint32_t, uint32_t> best{0, 0};
    for (const auto& [p, n] : score)
        if (n > best) pass = p, best = n;
    return pass;
}

namespace {

/// A draw's projected origin: the world translation through the context block's view_proj (c3 +0x30, gsys_context:
/// row-major, clip = M p; NDC y up, row 0 the top)
struct Proj {
    bool have = false;
    float m[16];
};
Proj proj_of(const std::vector<const Draw*>& ds) {
    Proj p;
    for (const Draw* d : ds)
        if (const Block* b = block_of(*d, 0, 3); b && b->bytes.size() >= 0x70) {
            std::memcpy(p.m, b->bytes.data() + 0x30, 64), p.have = true;
            break;
        }
    return p;
}
bool project(const Proj& p, const float w[3], uint32_t W, uint32_t H, float& x, float& y) {
    if (!p.have) return false;
    float c[4];
    for (int r = 0; r < 4; r++) c[r] = p.m[4 * r] * w[0] + p.m[4 * r + 1] * w[1] + p.m[4 * r + 2] * w[2] + p.m[4 * r + 3];
    if (!(c[3] > 0)) return false;
    const float nx = c[0] / c[3], ny = c[1] / c[3];
    if (std::fabs(nx) > 1.2f || std::fabs(ny) > 1.2f) return false;
    x = (nx * 0.5f + 0.5f) * W, y = (0.5f - ny * 0.5f) * H;
    return true;
}
std::string world_text(const Draw& d) {
    float w[3];
    if (!world_of(d, w)) return "-";
    char s[96];
    std::snprintf(s, sizeof s, "%.2f %.2f %.2f", w[0], w[1], w[2]);
    return s;
}
std::string game_text(const Draw& d) {
    return d.label + " keys " + keys_text(d) + " count " + std::to_string(d.count) + " x" + std::to_string(d.instances) + " world " + world_text(d);
}
std::string hr_text(const Draw& d) {
    return d.label + " keys " + keys_text(d) + " count " + std::to_string(d.count) + " x" + std::to_string(d.instances) + " world " + world_text(d);
}

/// One target with draws, in full: the matching, the lists, the words, the image and the ranked differences
struct Analysis {
    bool diverged = false;
    std::string klass, summary;
    std::vector<std::string> detail, full;   // (detail: the log's; full: report.txt's in addition)
};
Analysis analyse(const Target& G, const Target* Z, const std::vector<Draw>& our_draws, const Reads* reads, uint32_t& pass_out) {
    Analysis a;
    char buf[1024];
    const uint32_t pass = aligned_pass(G, our_draws);
    pass_out = pass;
    std::vector<const Draw*> zd;
    for (const Draw& d : our_draws)
        if (pass && d.pass == pass) zd.push_back(&d);
    const size_t ng = G.draws.size(), nz = zd.size();
    // (the matching, in two rounds: keys and world within 1 cm; keys where either side has no world. Among several
    // candidates, the one with the fewest differing read words. Draws of the same keys at other worlds stay unmatched:
    // other objects)
    std::vector<int> match(ng, -1), back(nz, -1);
    std::vector<float> gw(3 * ng), zw(3 * nz);
    std::vector<char> ghw(ng), zhw(nz);
    for (size_t i = 0; i < ng; i++) ghw[i] = world_of(G.draws[i], &gw[3 * i], reads);
    for (size_t j = 0; j < nz; j++) zhw[j] = world_of(*zd[j], &zw[3 * j], reads);
    // (the attribution's origins: the world, else a skinned draw's bone 0)
    std::vector<float> go(3 * ng), zo(3 * nz);
    std::vector<char> gho(ng), zho(nz);
    for (size_t i = 0; i < ng; i++) gho[i] = origin_of(G.draws[i], &go[3 * i], reads);
    for (size_t j = 0; j < nz; j++) zho[j] = origin_of(*zd[j], &zo[3 * j], reads);
    std::map<std::pair<uint64_t, uint64_t>, std::vector<size_t>> by_keys;
    for (size_t j = 0; j < nz; j++) by_keys[{zd[j]->keys[0], zd[j]->keys[1]}].push_back(j);
    auto dist = [&](size_t i, size_t j) {
        const float dx = gw[3 * i] - zw[3 * j], dy = gw[3 * i + 1] - zw[3 * j + 1], dz = gw[3 * i + 2] - zw[3 * j + 2];
        return std::sqrt(dx * dx + dy * dy + dz * dz);
    };
    // (the words a pair differs in: among several candidates, the one with the fewest is taken)
    auto differing = [&](const Draw& g, const Draw& z) {
        if (!reads) return (size_t)0;
        size_t n = 0;
        for (const Block& gb : g.blocks) {
            const auto rk = reads->read.find(gb.stage == 1 ? g.keys[1] : g.keys[0]);
            if (rk == reads->read.end()) continue;
            const auto rb = rk->second.find(gb.bank);
            const Block* zb = block_of(z, gb.stage, gb.bank);
            if (rb == rk->second.end() || !zb) continue;
            for (const auto& [off, len] : rb->second)
                for (uint32_t o = off; o + 4 <= off + len; o += 4)
                    if (o + 4 <= gb.bytes.size() && o + 4 <= zb->bytes.size() && std::memcmp(gb.bytes.data() + o, zb->bytes.data() + o, 4)) n++;
        }
        return n;
    };
    for (int round = 0; round < 2; round++)
        for (size_t i = 0; i < ng; i++) {
            if (match[i] >= 0) continue;
            const auto c = by_keys.find({G.draws[i].keys[0], G.draws[i].keys[1]});
            if (c == by_keys.end()) continue;
            int pick = -1;
            std::pair<int, size_t> pw{2, SIZE_MAX};
            for (size_t j : c->second) {
                if (back[j] >= 0) continue;
                // (round 1, without a world on one side: the index counts must agree where both are known)
                const uint32_t gc = G.draws[i].count, zc = zd[j]->count;
                const bool ok = round == 0 ? ghw[i] && zhw[j] && dist(i, j) <= 0.01f : (!ghw[i] || !zhw[j]) && (!gc || !zc || gc == zc);
                if (!ok) continue;
                // (a candidate with the same index count first: one shape's materials share keys and world, as
                // OuterTree's Branch_A (381) and KokiriBarkBlend_A (282); then the fewest differing words)
                const std::pair<int, size_t> w{gc && zc && gc != zc ? 1 : 0, differing(G.draws[i], *zd[j])};
                if (w < pw) pick = (int)j, pw = w;
                if (w == std::pair<int, size_t>{0, 0}) break;
            }
            if (pick >= 0) match[i] = pick, back[pick] = (int)i;
        }
    // (the draws left: a game draw and an hr draw at the same world (within 1 cm) with other keys are one object drawn by
    // another program (the variant selection); paired by world, the index counts agreeing where both are known, the first
    // hr draw in order. Kept apart from the matched draws: their blocks follow other layouts)
    std::vector<int> reprog(ng, -1), reprog_back(nz, -1);
    for (size_t i = 0; i < ng; i++) {
        if (match[i] >= 0 || !ghw[i]) continue;
        for (size_t j = 0; j < nz; j++) {
            if (back[j] >= 0 || reprog_back[j] >= 0 || !zhw[j] || dist(i, j) > 0.01f) continue;
            const uint32_t gc = G.draws[i].count, zc = zd[j]->count;
            if (gc && zc && gc != zc) continue;
            reprog[i] = (int)j, reprog_back[j] = (int)i;
            break;
        }
    }
    // (the game's mesh-task draws (a meshlet shape: one DrawMeshTasks of (max meshlets per LOD + 31) >> 5 tasks) and
    // hr's decoded index draw of the same shape: other programs, other counts. Paired by world (the mesh stage's c4,
    // within 1 cm), among several hr draws there the one whose c4 differs in the fewest words of the first 0x50 bytes;
    // counted as matched ("meshlet draws"), their blocks compared through hr's VS reads of c4, no index count)
    std::vector<char> meshlet(ng, 0);
    for (size_t i = 0; i < ng; i++) {
        const Block* gb = mesh_task_c4(G.draws[i]);
        if (match[i] >= 0 || reprog[i] >= 0 || !gb) continue;
        int pick = -1;
        size_t best = SIZE_MAX;
        for (size_t j = 0; j < nz; j++) {
            if (back[j] >= 0 || reprog_back[j] >= 0 || !zhw[j] || dist(i, j) > 0.01f) continue;
            const Block* zb = block_of(*zd[j], 0, 4);
            size_t n = 0;
            for (uint32_t o = 0; zb && o + 4 <= 0x50 && o + 4 <= zb->bytes.size() && o + 4 <= gb->bytes.size(); o += 4)
                n += std::memcmp(gb->bytes.data() + o, zb->bytes.data() + o, 4) != 0;
            if (n < best) best = n, pick = (int)j;
        }
        if (pick >= 0) match[i] = pick, back[pick] = (int)i, meshlet[i] = 1;
    }
    const size_t meshlets = (size_t)std::count(meshlet.begin(), meshlet.end(), 1);
    std::vector<size_t> g_only, z_only, moved, reprogs;
    for (size_t i = 0; i < ng; i++)
        if (reprog[i] >= 0) reprogs.push_back(i);
        else if (match[i] < 0) g_only.push_back(i);
        else if (ghw[i] && zhw[match[i]] && dist(i, match[i]) > 0.01f) moved.push_back(i);
    for (size_t j = 0; j < nz; j++)
        if (back[j] < 0 && reprog_back[j] < 0) z_only.push_back(j);
    std::vector<size_t> recount;   // (matched draws whose index counts differ, both known: another LOD or mesh)
    for (size_t i = 0; i < ng; i++)
        if (match[i] >= 0 && !meshlet[i] && G.draws[i].count && zd[match[i]]->count && G.draws[i].count != zd[match[i]]->count) recount.push_back(i);
    // (the order: matched game draws whose hr draw comes before an earlier game draw's)
    size_t inversions = 0;
    int first_inv = -1, hi = -1;
    for (size_t i = 0; i < ng; i++) {
        if (match[i] < 0) continue;
        if (match[i] < hi) {
            inversions++;
            if (first_inv < 0) first_inv = (int)i;
        }
        hi = std::max(hi, match[i]);
    }
    // (the words each stage reads, per matched draw: the first differing word and the count; grouped by stage, bank, offset)
    struct Word { size_t draw; int stage; uint32_t bank, off, ga, za; };
    std::vector<Word> first_word;   // (per draw with a difference)
    std::map<std::tuple<int, uint32_t, uint32_t>, std::vector<size_t>> word_groups;   // (by stage and bank)
    std::map<std::pair<int, uint32_t>, std::set<uint32_t>> group_offs;
    std::map<std::tuple<int, uint32_t, size_t>, uint32_t> group_first;   // (per block and draw: its first differing word)
    uint64_t words = 0, word_diffs = 0;
    if (reads)
        for (size_t i = 0; i < ng; i++) {
            if (match[i] < 0) continue;
            const Draw& g = G.draws[i];
            const Draw& z = *zd[match[i]];
            bool have_first = false;
            for (const Block& gb : g.blocks) {
                // (a meshlet pair: the mesh stage's c4 against hr's stage 0 c4, by hr's VS reads)
                if (meshlet[i] && !(gb.stage == 6 && gb.bank == 4)) continue;
                const uint64_t key = meshlet[i] ? z.keys[0] : gb.stage == 1 ? g.keys[1] : g.keys[0];
                const auto rk = reads->read.find(key);
                if (rk == reads->read.end()) continue;
                const auto rb = rk->second.find(gb.bank);
                const Block* zb = block_of(z, meshlet[i] ? 0 : gb.stage, gb.bank);
                if (rb == rk->second.end() || !zb) continue;
                std::set<uint32_t> seen;
                for (const auto& [off, len] : rb->second)
                    for (uint32_t o = off; o + 4 <= off + len; o += 4) {
                        if (!seen.insert(o).second || o + 4 > gb.bytes.size() || o + 4 > zb->bytes.size()) continue;
                        words++;
                        uint32_t wa, wb;
                        std::memcpy(&wa, gb.bytes.data() + o, 4), std::memcpy(&wb, zb->bytes.data() + o, 4);
                        if (wa == wb) continue;
                        float fa, fb;
                        std::memcpy(&fa, &wa, 4), std::memcpy(&fb, &wb, 4);
                        if (std::isfinite(fa) && std::isfinite(fb) && std::fabs(fa - fb) <= std::ldexp(std::max(std::fabs(fa), std::fabs(fb)), -16)) continue;
                        word_diffs++;
                        auto& grp = word_groups[{gb.stage, gb.bank, 0}];
                        if (grp.empty() || grp.back() != i) grp.push_back(i);
                        group_offs[{gb.stage, gb.bank}].insert(o);
                        group_first.emplace(std::make_tuple(gb.stage, gb.bank, i), o);
                        if (!have_first) first_word.push_back({i, gb.stage, gb.bank, o, wa, wb}), have_first = true;
                    }
            }
        }
    // (the image: the pixels beyond rounding; then each attributed to the nearest projected origin among the draws that
    // can explain it: where the game's depth is nearer (smaller), a game-only draw or a matched draw with a difference;
    // where hr's is nearer, an hr-only draw or such a matched draw. Within 256 px; a draw without a world is not placed)
    ImageResult ir;
    const bool have_image = Z && !Z->image.bytes.empty();
    if (have_image) ir = compare_images(G.image, Z->image);
    std::map<std::string, uint64_t> pixels;   // (per ranked item's key)
    uint64_t unattributed = 0, ua_game = 0;   // (and of them where the game is nearer; their box)
    uint32_t ua_x0 = UINT32_MAX, ua_x1 = 0, ua_y0 = UINT32_MAX, ua_y1 = 0;
    bool by_ids = false;   // (the pixels attributed by hr's draw ids, else by the nearest projected origin)
    std::set<size_t> diff_draws;   // (matched game draws with a difference: moved or words)
    for (size_t i : moved) diff_draws.insert(i);
    for (const Word& w : first_word) diff_draws.insert(w.draw);
    for (size_t i : recount) diff_draws.insert(i);
    const Proj gp = proj_of([&] { std::vector<const Draw*> v; for (const Draw& d : G.draws) v.push_back(&d); return v; }()),
               zp = proj_of(zd);
    // (a depth target: D32F (126) or D16 (124), each pixel decoded as compare_images decodes it, beyond its rounding)
    const auto depth_format = [](uint32_t f) { return f == 126 || f == 124; };
    if (have_image && ir.comparable && ir.beyond && depth_format(G.image.format) && depth_format(Z->image.format)) {
        struct Cand { float x, y; std::string key; };
        std::vector<Cand> nearer_game, nearer_hr;
        float x, y;
        for (size_t i : g_only)
            if (gho[i] && project(gp, &go[3 * i], G.image.width, G.image.height, x, y)) nearer_game.push_back({x, y, "g" + std::to_string(i)});
        for (size_t i : reprogs)   // (another program: either side nearer)
            if (project(gp, &gw[3 * i], G.image.width, G.image.height, x, y)) nearer_game.push_back({x, y, "g" + std::to_string(i)}), nearer_hr.push_back({x, y, "g" + std::to_string(i)});
        for (size_t j : z_only)
            if (zho[j] && project(zp, &zo[3 * j], G.image.width, G.image.height, x, y)) nearer_hr.push_back({x, y, "z" + std::to_string(j)});
        for (size_t i : diff_draws) {
            const size_t j = match[i];
            // (the game's origin; without one, its hr draw's)
            const float* o = gho[i] ? &go[3 * i] : zho[j] ? &zo[3 * j] : nullptr;
            if (o && project(gp, o, G.image.width, G.image.height, x, y)) nearer_game.push_back({x, y, "m" + std::to_string(i)});
            if (zho[j] && project(zp, &zo[3 * j], G.image.width, G.image.height, x, y)) nearer_hr.push_back({x, y, "m" + std::to_string(i)});
        }
        const uint32_t W = G.image.width, H = G.image.height;
        Format fg, fz;
        format_of(G.image.format, fg), format_of(Z->image.format, fz);
        const size_t sg = texel_size(fg), sz = texel_size(fz);
        // (with hr's draw ids (Target::ids): each pixel to the hr draw whose fragment is there. hr nearer: that draw, by
        // its pair's class (hr-only, matched with a difference, else "s": matched with no listed difference); the game
        // nearer: the game drew something nearer over that hr draw ("n"), or that draw's pair with a difference)
        by_ids = Z->ids.size() == (size_t)W * H;
        std::unordered_map<uint32_t, size_t> zj_of;
        if (by_ids)
            for (size_t j = 0; j < nz; j++) zj_of[zd[j]->seq + 1] = j;
        std::vector<char> zonly(nz, 0);
        for (size_t j : z_only) zonly[j] = 1;
        for (uint32_t py = 0; py < H; py++)
            for (uint32_t px = 0; px < W; px++) {
                const size_t k = (size_t)py * W + px;
                double ta[4] = {}, tb[4] = {};
                texel(fg, G.image.format, G.image.bytes.data() + k * sg, ta), texel(fz, Z->image.format, Z->image.bytes.data() + k * sz, tb);
                const double a0 = ta[0], b0 = tb[0];
                double tol = 0;
                for (const Round& q : {fg.round[0], fz.round[0]}) {
                    tol += q.rel ? q.q * std::max(std::fabs(a0), std::fabs(b0)) : q.q;
                    if (q.rel && q.q > 1.0 / 4096) tol += 1.0 / 16384;
                }
                if (std::fabs(a0 - b0) <= tol) continue;
                if (by_ids) {
                    const auto f = zj_of.find(Z->ids[k]);
                    std::string key;
                    if (f == zj_of.end()) key = Z->ids[k] ? "x" : "c";   // (an id of no draw of this rendering; none: hr's clear)
                    else {
                        const size_t j = f->second;
                        const int i = back[j];
                        if (zonly[j]) key = (a0 < b0 ? "n" : "z") + std::to_string(j);
                        else if (i >= 0 && diff_draws.count((size_t)i)) key = "m" + std::to_string(i);
                        else key = (a0 < b0 ? "n" : "s") + std::to_string(j);
                    }
                    pixels[key]++, ua_game += a0 < b0 && (key == "c" || key == "x");
                    if (key == "c" || key == "x") unattributed++, ua_x0 = std::min(ua_x0, px), ua_x1 = std::max(ua_x1, px), ua_y0 = std::min(ua_y0, py), ua_y1 = std::max(ua_y1, py);
                    continue;
                }
                const auto& cs = a0 < b0 ? nearer_game : nearer_hr;
                const Cand* bestc = nullptr;
                float bd = 256.0f * 256.0f;
                for (const Cand& c : cs) {
                    const float dx = c.x - px, dy = c.y - py, d2 = dx * dx + dy * dy;
                    if (d2 < bd) bd = d2, bestc = &c;
                }
                if (bestc) pixels[bestc->key]++;
                else {
                    unattributed++;
                    ua_game += a0 < b0;
                    ua_x0 = std::min(ua_x0, px), ua_x1 = std::max(ua_x1, px), ua_y0 = std::min(ua_y0, py), ua_y1 = std::max(ua_y1, py);
                }
            }
    }
    // (the verdict: the first failing check's class)
    if (!pass && ng) a.diverged = true, a.klass = "draw set";
    else if (!g_only.empty() || !z_only.empty()) a.diverged = true, a.klass = "draw set";
    else if (!reprogs.empty()) a.diverged = true, a.klass = "draw set (program)";
    else if (!moved.empty()) a.diverged = true, a.klass = "draw set (world)";
    else if (!recount.empty()) a.diverged = true, a.klass = "draw set (index count)";
    else if (inversions) a.diverged = true, a.klass = "draw order";
    else if (!first_word.empty()) a.diverged = true, a.klass = "block word";
    else if (have_image && (!ir.comparable || ir.beyond)) a.diverged = true, a.klass = "output";
    std::snprintf(buf, sizeof buf, "hr rendering %u (%zu draws), game %zu draws: %zu matched (%zu with another world), %zu game-only, %zu hr-only, %zu by another program, "
                  "%zu meshlet draws; %zu with another index count; %zu order inversions; %llu read words, %llu differ in %zu draws",
                  pass, nz, ng, ng - g_only.size() - reprogs.size(), moved.size(), g_only.size(), z_only.size(), reprogs.size(), meshlets, recount.size(), inversions, (unsigned long long)words,
                  (unsigned long long)word_diffs, first_word.size());
    a.summary = buf;
    if (have_image) {
        if (!ir.comparable) a.summary += "; image not comparable: " + ir.why;
        else if (ir.hash_equal) a.summary += "; image equal (hash)";
        else {
            std::snprintf(buf, sizeof buf, "; image %llu of %llu px beyond rounding (%.2f%%), max |d| %.4g", (unsigned long long)ir.beyond,
                          (unsigned long long)ir.total, 100.0 * ir.beyond / ir.total, ir.max);
            a.summary += buf;
        }
    } else
        a.summary += "; no hr image";
    if (!a.diverged) return a;
    // (the ranked list, the work queue: each difference by its attributed pixels, then by draws)
    struct Item { uint64_t px; size_t draws; std::string text; };
    std::vector<Item> items;
    // (the full lists: report.txt)
    a.full.push_back("game-only draws (" + std::to_string(g_only.size()) + "):");
    auto nearest_text = [&](size_t i) {   // (the nearest hr-only draw of its keys: another placement of the same object?)
        if (!ghw[i]) return std::string();
        int best = -1;
        float bd = 1e30f;
        for (size_t j : z_only)
            if (zhw[j] && zd[j]->keys[0] == G.draws[i].keys[0] && zd[j]->keys[1] == G.draws[i].keys[1] && dist(i, j) < bd) best = (int)j, bd = dist(i, j);
        if (best < 0) return std::string();
        std::snprintf(buf, sizeof buf, "; nearest hr-only of its keys %.2f away: ", bd);
        return buf + zd[best]->label;
    };
    for (size_t i : g_only)
        a.full.push_back("  " + std::to_string(pixels["g" + std::to_string(i)]) + " px  #" + std::to_string(i) + " " + game_text(G.draws[i]) + nearest_text(i));
    a.full.push_back("hr-only draws (" + std::to_string(z_only.size()) + "):");
    for (size_t j : z_only) a.full.push_back("  " + std::to_string(pixels["z" + std::to_string(j)]) + " px  " + hr_text(*zd[j]));
    a.full.push_back("meshlet draws, the game's mesh tasks paired with hr's decoded draw (" + std::to_string(meshlets) + "):");
    for (size_t i = 0; i < ng; i++)
        if (meshlet[i]) a.full.push_back("  game #" + std::to_string(i) + " " + game_text(G.draws[i]) + " / hr " + hr_text(*zd[match[i]]));
    a.full.push_back("matched draws with another world (" + std::to_string(moved.size()) + "):");
    for (size_t i : moved) {
        std::snprintf(buf, sizeof buf, " (%.2f apart)", dist(i, match[i]));
        a.full.push_back("  " + std::to_string(pixels["m" + std::to_string(i)]) + " px  game #" + std::to_string(i) + " " + game_text(G.draws[i]) +
                         " / hr " + zd[match[i]]->label + " world " + world_text(*zd[match[i]]) + buf);
    }
    a.full.push_back("drawn by another program, paired by world (" + std::to_string(reprogs.size()) + "):");
    for (size_t i : reprogs)
        a.full.push_back("  " + std::to_string(pixels["g" + std::to_string(i)]) + " px  game #" + std::to_string(i) + " " + game_text(G.draws[i]) +
                         " / hr " + hr_text(*zd[reprog[i]]));
    a.full.push_back("matched draws with another index count (" + std::to_string(recount.size()) + "):");
    for (size_t i : recount)
        a.full.push_back("  " + std::to_string(pixels["m" + std::to_string(i)]) + " px  game #" + std::to_string(i) + " " + game_text(G.draws[i]) +
                         " / hr " + hr_text(*zd[match[i]]));
    a.full.push_back("matched draws with differing words (" + std::to_string(first_word.size()) + "), the first word each:");
    for (const Word& w : first_word) {
        float fa, fb;
        std::memcpy(&fa, &w.ga, 4), std::memcpy(&fb, &w.za, 4);
        std::snprintf(buf, sizeof buf, "  %llu px  game #%zu %s / hr %s: stage %d c%u +%#x game %08x (%g) hr %08x (%g)",
                      (unsigned long long)pixels["m" + std::to_string(w.draw)], w.draw, G.draws[w.draw].label.c_str(), zd[match[w.draw]]->label.c_str(),
                      w.stage, w.bank, w.off, w.ga, fa, w.za, fb);
        a.full.push_back(buf);
    }
    // (the work queue's draw-set items: the game-only draws by keys, the hr-only by model, the moved by model)
    {
        std::map<std::string, std::pair<uint64_t, std::vector<size_t>>> gk, zm, mm;
        for (size_t i : g_only) {
            auto& e = gk[keys_text(G.draws[i])];
            e.first += pixels["g" + std::to_string(i)], e.second.push_back(i);
        }
        for (size_t j : z_only) {
            auto& e = zm[zd[j]->label.substr(0, zd[j]->label.find(':'))];
            e.first += pixels["z" + std::to_string(j)], e.second.push_back(j);
        }
        for (size_t i : moved) {
            auto& e = mm[zd[match[i]]->label.substr(0, zd[match[i]]->label.find(':'))];
            e.first += pixels["m" + std::to_string(i)], e.second.push_back(i);
        }
        std::map<std::string, std::pair<uint64_t, std::vector<size_t>>> pm;   // (by model and the two key pairs)
        for (size_t i : reprogs) {
            auto& e = pm[zd[reprog[i]]->label.substr(0, zd[reprog[i]]->label.find(':')) + ": game keys " + keys_text(G.draws[i]) + ", hr keys " +
                         keys_text(*zd[reprog[i]])];
            e.first += pixels["g" + std::to_string(i)], e.second.push_back(i);
        }
        for (const auto& [k, e] : pm)
            items.push_back({e.first, e.second.size(), "program differs: " + std::to_string(e.second.size()) + " draws of " + k + "; first game #" +
                                                          std::to_string(e.second[0]) + " " + game_text(G.draws[e.second[0]]) + " / hr " + zd[reprog[e.second[0]]]->label});
        std::map<std::string, std::pair<uint64_t, std::vector<size_t>>> cm;
        for (size_t i : recount) {
            auto& e = cm[zd[match[i]]->label.substr(0, zd[match[i]]->label.find(':'))];
            e.first += pixels["m" + std::to_string(i)], e.second.push_back(i);
        }
        for (const auto& [k, e] : cm)
            items.push_back({e.first, e.second.size(), "index count differs: " + std::to_string(e.second.size()) + " draws of " + k + "; first game #" +
                                                          std::to_string(e.second[0]) + " " + game_text(G.draws[e.second[0]]) + " / hr " + hr_text(*zd[match[e.second[0]]])});
        for (const auto& [k, e] : gk)
            items.push_back({e.first, e.second.size(), "game-only: " + std::to_string(e.second.size()) + " draws of keys " + k + "; first #" +
                                                          std::to_string(e.second[0]) + " " + game_text(G.draws[e.second[0]])});
        if (by_ids) {   // (by hr's draw ids: the matched draws with no listed difference, and where the game drew nearer, by model)
            std::map<std::string, std::pair<uint64_t, std::vector<size_t>>> sm, nm;
            for (size_t j = 0; j < nz; j++) {
                const std::string model = zd[j]->label.substr(0, zd[j]->label.find(':'));
                if (const auto p = pixels.find("s" + std::to_string(j)); p != pixels.end()) sm[model].first += p->second, sm[model].second.push_back(j);
                if (const auto p = pixels.find("n" + std::to_string(j)); p != pixels.end()) nm[model].first += p->second, nm[model].second.push_back(j);
            }
            for (const auto& [k, e] : sm)
                items.push_back({e.first, e.second.size(), "hr nearer on matched draws with no listed difference (geometry, LOD, sub-pixel): " +
                                                              std::to_string(e.second.size()) + " draws of " + k + "; first " + hr_text(*zd[e.second[0]])});
            for (const auto& [k, e] : nm)
                items.push_back({e.first, e.second.size(), "the game nearer over hr's " + std::to_string(e.second.size()) + " draws of " + k +
                                                              " (the game's surface there unknown); first " + hr_text(*zd[e.second[0]])});
            if (pixels.count("c")) items.push_back({pixels["c"], 0, "hr drew nothing there (its clear depth)"});
            if (pixels.count("x")) items.push_back({pixels["x"], 0, "an hr draw id of no draw of this rendering"});
        }
        for (const auto& [k, e] : zm)
            items.push_back({e.first, e.second.size(), "hr-only: " + std::to_string(e.second.size()) + " draws of " + k + "; first " + hr_text(*zd[e.second[0]])});
        for (const auto& [k, e] : mm) {
            const size_t i = e.second[0];
            std::snprintf(buf, sizeof buf, " (%.2f apart)", dist(i, match[i]));
            items.push_back({e.first, e.second.size(), "world differs: " + std::to_string(e.second.size()) + " draws of " + k + "; first game #" +
                                                          std::to_string(i) + " " + game_text(G.draws[i]) + " / hr world " + world_text(*zd[match[i]]) + buf});
        }
    }
    for (const auto& [k, ds] : word_groups) {
        uint64_t px = 0;
        for (size_t i : ds) px += pixels["m" + std::to_string(i)];
        const Draw& g = G.draws[ds[0]];
        const auto& offs = group_offs[{std::get<0>(k), std::get<1>(k)}];
        const uint32_t o = group_first.at({std::get<0>(k), std::get<1>(k), ds[0]});   // (the first draw's first differing word in this block)
        uint32_t ga = 0, za = 0;
        if (const Block* b = block_of(g, std::get<0>(k), std::get<1>(k)); b && o + 4 <= b->bytes.size()) std::memcpy(&ga, b->bytes.data() + o, 4);
        if (const Block* b = block_of(*zd[match[ds[0]]], std::get<0>(k), std::get<1>(k)); b && o + 4 <= b->bytes.size()) std::memcpy(&za, b->bytes.data() + o, 4);
        float fa, fb;
        std::memcpy(&fa, &ga, 4), std::memcpy(&fb, &za, 4);
        std::string list;
        for (uint32_t x : offs) {
            if (list.size() > 80) { list += " ..."; break; }
            char t[16];
            std::snprintf(t, sizeof t, " +%#x", x);
            list += t;
        }
        std::snprintf(buf, sizeof buf, "words of stage %d c%u differ in %zu draws (%zu offsets:%s); first game #%zu %s (hr %s) +%#x: game %08x (%g) hr %08x (%g)",
                      std::get<0>(k), std::get<1>(k), ds.size(), offs.size(), list.c_str(), ds[0], g.label.c_str(), zd[match[ds[0]]]->label.c_str(), o,
                      ga, fa, za, fb);
        items.push_back({px, ds.size(), buf});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& x, const Item& y) { return x.px != y.px ? x.px > y.px : x.draws > y.draws; });
    if (first_inv >= 0)
        a.detail.push_back("order: game draw #" + std::to_string(first_inv) + " " + G.draws[first_inv].label + " is drawn by hr (" +
                           zd[match[first_inv]]->label + ") before an earlier game draw's hr draw");
    if (by_ids)
        std::snprintf(buf, sizeof buf, "ranked (pixels attributed by hr's draw ids: the hr draw on the final depth there):");
    else if (unattributed)
        std::snprintf(buf, sizeof buf, "ranked (pixels attributed by the nearest projected origin within 256 px; %llu differing px unattributed, %llu "
                      "of them with the game nearer, in x %u..%u y %u..%u):", (unsigned long long)unattributed, (unsigned long long)ua_game, ua_x0, ua_x1,
                      ua_y0, ua_y1);
    else
        std::snprintf(buf, sizeof buf, "ranked (pixels attributed by the nearest projected origin within 256 px):");
    a.detail.push_back(have_image && ir.comparable && ir.beyond ? buf : "ranked (no pixel attribution: by draws):");
    for (size_t k = 0; k < items.size(); k++) {
        std::snprintf(buf, sizeof buf, "  %2zu. %7llu px %4zu draws  ", k + 1, (unsigned long long)items[k].px, items[k].draws);
        (k < 40 ? a.detail : a.full).push_back(buf + items[k].text);
    }
    if (items.size() > 40) a.detail.push_back("  ... " + std::to_string(items.size() - 40) + " more in report.txt");
    return a;
}

}  // namespace

std::vector<Draw> merge_runs(const std::vector<Draw>& in) {
    std::vector<Draw> out;
    for (const Draw& d : in) {
        if (!out.empty()) {
            Draw& p = out.back();
            float a[3], b[3];
            bool same = p.keys[0] == d.keys[0] && p.keys[1] == d.keys[1] && p.instances == d.instances && world_of(p, a) && world_of(d, b) &&
                        a[0] == b[0] && a[1] == b[1] && a[2] == b[2] && p.blocks.size() == d.blocks.size() && !d.blocks.empty();
            for (size_t k = 0; same && k < d.blocks.size(); k++)
                same = p.blocks[k].stage == d.blocks[k].stage && p.blocks[k].bank == d.blocks[k].bank && p.blocks[k].address &&
                       p.blocks[k].address == d.blocks[k].address && p.blocks[k].bytes == d.blocks[k].bytes;
            if (same) {
                p.count += d.count, p.runs += d.runs ? d.runs : 1;
                continue;
            }
        }
        out.push_back(d);
        if (!out.back().runs) out.back().runs = 1;
    }
    return out;
}

Report compare_frame(const std::vector<std::string>& order, const std::map<std::string, Target>& game_in,
                     const std::map<std::string, Target>& ours, const std::vector<Draw>& our_draws_in, const Reads* reads, bool through) {
    // (one shape's submesh runs are one draw each in the game: taken as one (merge_runs), their indices summed; hr's runs
    // are one traced draw already)
    std::map<std::string, Target> merged = game_in;
    for (auto& [n, t] : merged)
        if (t.have_draws) t.draws = merge_runs(t.draws);
    const std::vector<Draw>& our_draws = our_draws_in;
    const std::map<std::string, Target>& game = merged;
    Report rep;
    char buf[1024];
    for (const std::string& name : order) {
        const auto gi = game.find(name), zi = ours.find(name);
        if (gi == game.end()) {
            rep.lines.push_back(name + ": not compared (no game target)");
            continue;
        }
        const Target& G = gi->second;
        if (zi == ours.end() && !G.have_draws) {
            rep.lines.push_back(name + ": not compared (no hr target)");
            continue;
        }
        if (G.have_draws) {
            uint32_t pass = 0;
            const Analysis a = analyse(G, zi == ours.end() ? nullptr : &zi->second, our_draws, reads, pass);
            if (!a.diverged) {
                rep.lines.push_back(name + ": " + a.summary + (zi == ours.end() ? " (no hr image: draws only)" : ""));
                continue;
            }
            if (!rep.diverged) rep.target = name, rep.klass = a.klass, rep.pass = pass;
            rep.diverged = true;
            rep.lines.push_back(name + ": DIVERGES (" + a.klass + "): " + a.summary);
            if (through) {
                rep.full.push_back("== " + name + " (" + a.klass + ")");
                rep.full.insert(rep.full.end(), a.detail.begin(), a.detail.end());
                rep.full.insert(rep.full.end(), a.full.begin(), a.full.end());
                continue;
            }
            for (const std::string& l : a.detail) rep.lines.push_back(l);
            rep.full = a.full;
            break;
        }
        const ImageResult r = compare_images(G.image, zi->second.image);
        if (r.comparable && (r.hash_equal || !r.beyond)) {
            std::snprintf(buf, sizeof buf, "output %s (max |d| %.4g)", r.hash_equal ? "equal (hash)" : "within rounding", r.max);
            rep.lines.push_back(name + ": " + buf);
            continue;
        }
        if (!rep.diverged) rep.target = name, rep.klass = "output";
        rep.diverged = true;
        if (!r.comparable) rep.lines.push_back(name + ": DIVERGES (output): not comparable: " + r.why);
        else {
            std::snprintf(buf, sizeof buf, "%llu of %llu px beyond rounding (%.2f%%), max |d| %.4g, mean %.4g; first at x %d y %d: game [%g %g %g %g] hr [%g %g %g %g]",
                          (unsigned long long)r.beyond, (unsigned long long)r.total, 100.0 * r.beyond / r.total, r.max, r.mean, r.x, r.y,
                          r.game[0], r.game[1], r.game[2], r.game[3], r.ours[0], r.ours[1], r.ours[2], r.ours[3]);
            rep.lines.push_back(name + ": DIVERGES (output): " + buf);
        }
        if (through) continue;
        break;
    }
    return rep;
}

}  // namespace hr::cmp
