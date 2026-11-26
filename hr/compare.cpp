// The in-process comparator's core (compare.h)
#include "compare.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>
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

/// The draw's world translation (verify.py gworld): the shape block c4's 3x4 translation plus its world offset at +0x40
bool world_of(const Draw& d, float out[3]) {
    for (int st : {1, 0})
        for (const Block& b : d.blocks)
            if (b.stage == st && b.bank == 4 && b.bytes.size() >= 0x4c) {
                float m[12], o[3];
                std::memcpy(m, b.bytes.data(), sizeof m), std::memcpy(o, b.bytes.data() + 0x40, sizeof o);
                out[0] = m[3] + o[0], out[1] = m[7] + o[1], out[2] = m[11] + o[2];
                return true;
            }
    return false;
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
    o.s.append("HRCMP1\0\0", 8);
    o.str(t.name), o.u32(t.image.format), o.u32(t.image.width), o.u32(t.image.height), o.u64(t.image.bytes.size()), o.bytes(t.image.bytes);
    o.u32(t.have_draws), o.u32((uint32_t)t.draws.size());
    for (const Draw& d : t.draws) {
        o.u64(d.keys[0]), o.u64(d.keys[1]), o.str(d.label), o.u32(d.pass), o.u32((uint32_t)d.blocks.size());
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
    if (s.size() < 8 || s.compare(0, 8, std::string("HRCMP1\0\0", 8)) != 0) return error = path + ": not HRCMP1", false;
    In in{s, 8};
    t = Target{};
    t.name = in.str(), t.image.format = in.u32(), t.image.width = in.u32(), t.image.height = in.u32();
    t.image.bytes = in.bytes(in.u64());
    t.have_draws = in.u32() != 0;
    const uint32_t n = in.u32();
    for (uint32_t i = 0; i < n && in.ok; i++) {
        Draw d;
        d.keys[0] = in.u64(), d.keys[1] = in.u64(), d.label = in.str(), d.pass = in.u32();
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
        if (!d.pass) d.pass = (uint32_t)std::stoul(c[1]), d.extent = c[2];
        if (d.label.empty()) d.label = c[3];
        const int stage = std::stoi(c[4]);
        const uint64_t key = std::strtoull(c[5].c_str(), nullptr, 16);
        if (c[6] == "k") stage_keys[seq][stage] = key;
        else if (c[6] == "u") {
            const uint64_t off = std::stoull(c[8]), len = std::stoull(c[9]);
            if (!len) continue;
            if (off + len > bin.size()) return error = "trace: a block past the bin's end: " + line, false;
            d.blocks.push_back({stage, (uint32_t)std::stoul(c[7]), std::vector<uint8_t>(bin.begin() + off, bin.begin() + off + len)});
        }
    }
    for (auto& [seq, d] : by_seq) {
        const auto& k = stage_keys[seq];
        for (int st : {0, 7, 5})   // (verify.py: the VS, else the mesh, else the compute key)
            if (k.count(st)) {
                d.keys[0] = k.at(st);
                break;
            }
        if (k.count(1)) d.keys[1] = k.at(1);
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

Report compare_frame(const std::vector<std::string>& order, const std::map<std::string, Target>& game,
                     const std::map<std::string, Target>& ours, const std::vector<Draw>& our_draws, const Reads* reads) {
    Report rep;
    char buf[1024];
    auto fire = [&](const std::string& name, const std::string& klass, const std::string& detail) {
        rep.diverged = true, rep.target = name, rep.klass = klass;
        rep.lines.push_back(name + ": DIVERGES (" + klass + "): " + detail);
    };
    for (const std::string& name : order) {
        const auto gi = game.find(name), zi = ours.find(name);
        if (gi == game.end() || zi == ours.end()) {
            rep.lines.push_back(name + ": not compared (" + (gi == game.end() ? "no game target" : "no hr target") + ")");
            continue;
        }
        const Target& G = gi->second;
        std::string head;
        if (G.have_draws) {
            // (hr's pass for the target: the rendering whose draws share most of the game pass's key pairs)
            std::map<uint32_t, uint32_t> score;
            std::multiset<std::pair<uint64_t, uint64_t>> want;
            for (const Draw& d : G.draws) want.insert({d.keys[0], d.keys[1]});
            const std::string extent = std::to_string(G.image.width) + "x" + std::to_string(G.image.height);
            for (const Draw& d : our_draws)
                if (d.pass && d.extent == extent && want.count({d.keys[0], d.keys[1]})) score[d.pass]++;
            uint32_t pass = 0, best = 0;
            for (const auto& [p, s] : score)
                if (s > best) pass = p, best = s;
            rep.pass = pass;
            std::vector<const Draw*> zd;
            for (const Draw& d : our_draws)
                if (d.pass == pass && pass) zd.push_back(&d);
            if (!pass && !G.draws.empty()) {
                fire(name, "draw set", "no hr rendering of " + extent + " has any of the game pass.s " + std::to_string(G.draws.size()) + " draws. keys (its first: " + G.draws[0].label + " keys " + keys_text(G.draws[0]) + ")");
                break;
            }
            // (each game draw in order: an unused hr draw of its keys within 1 cm of its world, else the first unused of its keys)
            std::vector<int> match(G.draws.size(), -1);
            std::vector<bool> used(zd.size(), false);
            int missing = -1;
            for (size_t i = 0; i < G.draws.size(); i++) {
                const Draw& g = G.draws[i];
                float gw[3];
                const bool hw = world_of(g, gw);
                int first = -1, near = -1;
                for (size_t j = 0; j < zd.size(); j++) {
                    if (used[j] || zd[j]->keys[0] != g.keys[0] || zd[j]->keys[1] != g.keys[1]) continue;
                    if (first < 0) first = (int)j;
                    float zw[3];
                    if (hw && world_of(*zd[j], zw) && std::fabs(zw[0] - gw[0]) <= 0.01f && std::fabs(zw[1] - gw[1]) <= 0.01f &&
                        std::fabs(zw[2] - gw[2]) <= 0.01f) {
                        near = (int)j;
                        break;
                    }
                }
                const int j = near >= 0 ? near : first;
                if (j < 0) {
                    if (missing < 0) missing = (int)i;
                    continue;
                }
                used[j] = true, match[i] = j;
            }
            int extra = -1;
            for (size_t j = 0; j < zd.size(); j++)
                if (!used[j]) {
                    extra = (int)j;
                    break;
                }
            if (missing >= 0 || extra >= 0) {
                size_t nm = 0, ne = 0;
                for (int m : match) nm += m < 0;
                for (bool u : used) ne += !u;
                std::string d = "hr rendering " + std::to_string(pass) + " (" + (zd.empty() ? "" : zd[0]->extent) + "): " +
                                std::to_string(G.draws.size()) + " game draws, " + std::to_string(zd.size()) + " hr draws; " +
                                std::to_string(nm) + " game draws without an hr draw, " + std::to_string(ne) + " hr draws without a game draw";
                if (missing >= 0) {
                    const Draw& g = G.draws[missing];
                    float w[3] = {0, 0, 0};
                    const bool hw = world_of(g, w);
                    std::snprintf(buf, sizeof buf, "; first game draw without one: #%d %s keys %s world %s", missing, g.label.c_str(),
                                  keys_text(g).c_str(), hw ? (std::to_string(w[0]) + " " + std::to_string(w[1]) + " " + std::to_string(w[2])).c_str() : "-");
                    d += buf;
                }
                if (extra >= 0) d += "; first hr draw without one: " + zd[extra]->label + " keys " + keys_text(*zd[extra]);
                fire(name, "draw set", d);
                break;
            }
            int out_of_order = -1;
            for (size_t i = 1; i < match.size(); i++)
                if (match[i] < match[i - 1]) {
                    out_of_order = (int)i;
                    break;
                }
            if (out_of_order >= 0) {
                const Draw& g = G.draws[out_of_order];
                fire(name, "draw order", "game draw #" + std::to_string(out_of_order) + " " + g.label + " (" + zd[match[out_of_order]]->label +
                                             ") comes before hr's draw of game draw #" + std::to_string(out_of_order - 1));
                break;
            }
            // (the words each stage reads, per matched draw; a float within 2^-16 relative is noise)
            uint64_t words = 0, noise = 0;
            std::string bad;
            if (reads)
                for (size_t i = 0; i < G.draws.size() && bad.empty(); i++) {
                    const Draw& g = G.draws[i];
                    const Draw& z = *zd[match[i]];
                    for (const Block& gb : g.blocks) {
                        const uint64_t key = gb.stage == 1 ? g.keys[1] : g.keys[0];
                        const auto rk = reads->read.find(key);
                        if (rk == reads->read.end()) continue;
                        const auto rb = rk->second.find(gb.bank);
                        const Block* zb = block_of(z, gb.stage, gb.bank);
                        if (rb == rk->second.end() || !zb) continue;
                        for (const auto& [off, len] : rb->second)
                            for (uint32_t o = off; o + 4 <= off + len; o += 4) {
                                if (o + 4 > gb.bytes.size() || o + 4 > zb->bytes.size()) continue;
                                words++;
                                if (!std::memcmp(gb.bytes.data() + o, zb->bytes.data() + o, 4)) continue;
                                float a, b;
                                uint32_t wa, wb;
                                std::memcpy(&a, gb.bytes.data() + o, 4), std::memcpy(&b, zb->bytes.data() + o, 4);
                                std::memcpy(&wa, &a, 4), std::memcpy(&wb, &b, 4);
                                if (std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= std::ldexp(std::max(std::fabs(a), std::fabs(b)), -16)) {
                                    noise++;
                                    continue;
                                }
                                std::snprintf(buf, sizeof buf, "game draw #%zu %s (hr %s), stage %d c%u +%#x: game %08x (%g), hr %08x (%g)", i,
                                              g.label.c_str(), z.label.c_str(), gb.stage, gb.bank, o, wa, a, wb, b);
                                bad = buf;
                                break;
                            }
                        if (!bad.empty()) break;
                    }
                }
            if (!bad.empty()) {
                fire(name, "block word", bad);
                break;
            }
            head = std::to_string(G.draws.size()) + " draws matched in order (hr rendering " + std::to_string(pass) + "), " +
                   std::to_string(words) + " read words equal (" + std::to_string(noise) + " within float noise); ";
        }
        if (!G.have_draws) rep.pass = 0;
        const ImageResult r = compare_images(G.image, zi->second.image);
        if (!r.comparable) {
            fire(name, "output", "not comparable: " + r.why);
            break;
        }
        if (r.hash_equal) {
            rep.lines.push_back(name + ": " + head + "output equal (hash)");
            continue;
        }
        if (!r.beyond) {
            std::snprintf(buf, sizeof buf, "output within rounding (max |d| %.4g)", r.max);
            rep.lines.push_back(name + ": " + head + buf);
            continue;
        }
        std::snprintf(buf, sizeof buf, "%s%llu of %llu px beyond rounding (%.2f%%), max |d| %.4g, mean %.4g; first at x %d y %d: game [%g %g %g %g] hr [%g %g %g %g]",
                      head.c_str(), (unsigned long long)r.beyond, (unsigned long long)r.total, 100.0 * r.beyond / r.total, r.max, r.mean,
                      r.x, r.y, r.game[0], r.game[1], r.game[2], r.game[3], r.ours[0], r.ours[1], r.ours[2], r.ours[3]);
        fire(name, "output", buf);
        break;
    }
    return rep;
}

}  // namespace hr::cmp
