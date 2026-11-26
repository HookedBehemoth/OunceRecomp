// Vfx3 effect files: see vfx.h. Layout, kinds and hashes as tools/dump/ptcl.py.
#include "vfx.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "bfsha.h"
#include "byml.h"
#include "translate.h"

namespace hr {

namespace {

constexpr uint64_t K0 = 0xc3a5c85c97cb3127ull, K1 = 0xb492b66fbe98f273ull, K2 = 0x9ae16a3b2f90404full;
uint64_t rot(uint64_t v, int s) { return s == 0 ? v : (v >> s) | (v << (64 - s)); }
uint64_t sm(uint64_t v) { return v ^ (v >> 47); }
uint64_t l64(const uint8_t* s, size_t o) {
    uint64_t v;
    std::memcpy(&v, s + o, 8);
    return v;
}
uint32_t l32(const uint8_t* s, size_t o) {
    uint32_t v;
    std::memcpy(&v, s + o, 4);
    return v;
}
uint64_t h16(uint64_t u, uint64_t v, uint64_t mul) {
    uint64_t a = (u ^ v) * mul;
    a ^= a >> 47;
    uint64_t b = (v ^ a) * mul;
    b ^= b >> 47;
    return b * mul;
}
std::pair<uint64_t, uint64_t> wh(const uint8_t* s, size_t o, uint64_t a, uint64_t b) {
    const uint64_t w = l64(s, o), x = l64(s, o + 8), y = l64(s, o + 16), z = l64(s, o + 24);
    a += w;
    b = rot(b + a + z, 21);
    const uint64_t c = a;
    a += x + y;
    b += rot(a, 44);
    return {a + z, b + c};
}
uint64_t h32(const uint8_t* s, size_t o, uint64_t mul, uint64_t seed0 = 0, uint64_t seed1 = 0) {
    uint64_t a = l64(s, o) * K1, b = l64(s, o + 8), c = l64(s, o + 24) * mul, d = l64(s, o + 16) * K2;
    const uint64_t u = rot(a + b, 43) + rot(c, 30) + d + seed0, v = a + rot(b + K2, 18) + c + seed1;
    a = sm((u ^ v) * mul);
    return sm((v ^ a) * mul);
}

// f_812c6650's table (0x83e7aaf8, 171 floats): the "table" kinds' values (ptcl.py CONST_TABLE)
const float kConstTable[171] = {
    -0.9f, -0.8f, -0.75f, -0.7f, -0.6f, -0.5f, -0.4f, -0.3f, -0.25f, -0.2f, -0.1f, -0.09f, -0.08f, -0.075f, -0.07f, -0.06f, -0.05f, -0.04f,
    -0.03f, -0.025f, -0.02f, -0.01f, -0.0075f, -0.005f, -0.0025f, -0.001f, -0.0005f, -0.0001f, 0.0001f, 0.0002f, 0.0003f, 0.0004f, 0.0005f,
    0.0006f, 0.0007f, 0.0008f, 0.0009f, 0.001f, 0.002f, 0.0025f, 0.003f, 0.004f, 0.005f, 0.006f, 0.007f, 0.0075f, 0.008f, 0.009f, 0.01f,
    0.02f, 0.025f, 0.03f, 0.04f, 0.05f, 0.06f, 0.07f, 0.075f, 0.08f, 0.09f, 0.1f, 0.11f, 0.12f, 0.13f, 0.14f, 0.15f, 0.16f, 0.17f, 0.18f,
    0.19f, 0.2f, 0.21f, 0.22f, 0.23f, 0.24f, 0.25f, 0.26f, 0.27f, 0.28f, 0.29f, 0.3f, 0.31f, 0.32f, 0.33f, 0.34f, 0.35f, 0.36f, 0.37f,
    0.38f, 0.39f, 0.4f, 0.41f, 0.42f, 0.43f, 0.44f, 0.45f, 0.46f, 0.47f, 0.48f, 0.49f, 0.5f, 0.51f, 0.52f, 0.53f, 0.54f, 0.55f, 0.56f,
    0.57f, 0.58f, 0.59f, 0.6f, 0.61f, 0.62f, 0.63f, 0.64f, 0.65f, 0.66f, 0.67f, 0.68f, 0.69f, 0.7f, 0.71f, 0.72f, 0.73f, 0.74f, 0.75f,
    0.76f, 0.77f, 0.78f, 0.79f, 0.8f, 0.81f, 0.82f, 0.83f, 0.84f, 0.85f, 0.86f, 0.87f, 0.88f, 0.89f, 0.9f, 0.91f, 0.92f, 0.93f, 0.94f,
    0.95f, 0.96f, 0.97f, 0.98f, 0.99f, 0.999f, 0.9999f, 1.01f, 1.02f, 1.03f, 1.04f, 1.05f, 1.06f, 1.07f, 1.08f, 1.09f, 1.1f, 1.2f, 1.3f,
    1.4f, 1.5f, 1.6f, 1.7f, 1.8f, 1.9f, 2.5f, 3.6f};

/// The constant kinds (vfx_attr_channel_defaults 0x81337e80): the value of channel c at p
void const_value(const uint8_t* b, size_t p, uint64_t desc, VfxChannel& c) {
    const uint32_t kind = c.kind, arg = (uint32_t)(desc >> 45) & 0xffff;
    auto scalar = [&](int src) -> float {   // (0 payload f32, 1 int16, 2 table)
        if (src == 0) {
            float f;
            std::memcpy(&f, b + p + 0x10, 4);
            return f;
        }
        if (src == 1) return (float)(int16_t)arg;
        return arg < 171 ? kConstTable[arg] : 0.0f;
    };
    auto splat = [&](float v, const char* mask) {
        for (int i = 0; i < 4; i++) c.f[i] = std::strchr(mask, "xyzw"[i]) ? v : 0.0f;
    };
    static const char* m2[] = {"x", "y", "xy"};
    static const char* m3[] = {"x", "y", "z", "xy", "yz", "xz", "xyz"};
    static const char* m4i[] = {"x", "y", "z", "w", "xyzw"};
    static const char* m4p[] = {"w", "x", "y", "z", "xyzw"};
    c.constant = true;
    if (kind <= 2) c.f[0] = scalar(kind == 0 ? 0 : kind == 1 ? 1 : 2);
    else if (kind == 0x3 || kind == 0xd || kind == 0x23) std::memcpy(c.f, b + p + 0x10, 4 * (kind == 0x3 ? 2 : kind == 0xd ? 3 : 4));
    else if (kind >= 0x4 && kind <= 0xc) splat(scalar(kind < 0x7 ? 1 : kind < 0xa ? 2 : 0), m2[(kind - 4) % 3]);
    else if (kind >= 0xe && kind <= 0x22) splat(scalar(kind < 0x15 ? 1 : kind < 0x1c ? 2 : 0), m3[(kind - 0xe) % 7]);
    else if (kind >= 0x24 && kind <= 0x28) splat(scalar(1), m4i[kind - 0x24]);
    else if (kind >= 0x29 && kind <= 0x2d) splat(scalar(0), m4p[kind - 0x29]);
    else if (kind == 0x2f) c.u = l32(b, p + 0x10), c.f[0] = (float)c.u;
    else if (kind == 0x30) c.u = arg, c.f[0] = (float)arg;
    else if (kind == 0x31) c.u = arg != 0, c.f[0] = (float)c.u;
    else if (kind == 0x32) c.u = 0;
    else c.constant = false;   // (0x2e and >= 0x33: evaluators, never used by a file (the ptcl.py census of romfs/Effect))
}

struct Reader {
    const uint8_t* b;
    size_t n;
    size_t sp0 = 0, sp1 = 0;   // (the StringPool section)
    uint64_t q(size_t o) const { return o + 8 <= n ? l64(b, o) : 0; }
    uint32_t u(size_t o) const { return o + 4 <= n ? l32(b, o) : 0; }
    std::string cstr(uint64_t p) const {
        if (!p || p >= n) return {};
        size_t e = p;
        while (e < n && b[e]) e++;
        return std::string((const char*)b + p, e - p);
    }
    std::string s(size_t o) const {   // (a pointer field to a pooled string)
        const uint64_t p = q(o);
        return p >= sp0 && p < sp1 ? cstr(p) : std::string();
    }
    std::vector<uint64_t> ptrs(size_t o) const {
        std::vector<uint64_t> out;
        const uint64_t p = q(o);
        const uint32_t cnt = u(o + 8);
        if (p && cnt < 0x100000)
            for (uint32_t i = 0; i < cnt; i++) out.push_back(q(p + 8 * i));
        return out;
    }
    VfxChannel channel(uint64_t p) const {
        VfxChannel c;
        if (p + 0x10 > n) return c;
        c.hash = q(p);
        const uint64_t d = q(p + 8);
        c.type = (d >> 2) & 31, c.offset = (d >> 7) & 0xfffff, c.kind = (d >> 32) & 0x3ff;
        if (p + 0x20 <= n) const_value(b, p, d, c);
        return c;
    }
};

}  // namespace

uint64_t farmhash64(const void* data, size_t n) {
    const uint8_t* s = (const uint8_t*)data;
    if (n <= 16) {
        if (n >= 8) {
            const uint64_t mul = K2 + n * 2, a = l64(s, 0) + K2, b = l64(s, n - 8);
            return h16(rot(b, 37) * mul + a, (rot(a, 25) + b) * mul, mul);
        }
        if (n >= 4) {
            const uint64_t mul = K2 + n * 2;
            return h16(n + ((uint64_t)l32(s, 0) << 3), l32(s, n - 4), mul);
        }
        if (n) {
            const uint32_t y = (uint32_t)s[0] + ((uint32_t)s[n >> 1] << 8), z = (uint32_t)n + ((uint32_t)s[n - 1] << 2);
            return sm((uint64_t)y * K2 ^ (uint64_t)z * 0xc949d7c7509e6557ull) * K2;
        }
        return K2;
    }
    if (n <= 32) {
        const uint64_t mul = K2 + n * 2, a = l64(s, 0) * K1, b = l64(s, 8), c = l64(s, n - 8) * mul, d = l64(s, n - 16) * K2;
        return h16(rot(a + b, 43) + rot(c, 30) + d, a + rot(b + K2, 18) + c, mul);
    }
    if (n <= 64) {
        const uint64_t mul0 = K2 - 30, mul1 = K2 - 30 + 2 * n;
        return (h32(s, n - 32, mul1) * mul1 + h32(s, 0, mul0)) * mul1;
    }
    if (n <= 96) {
        const uint64_t mul0 = K2 - 114, mul1 = K2 - 114 + 2 * n;
        const uint64_t h0 = h32(s, 0, mul0), h1 = h32(s, 32, mul1), h2 = h32(s, n - 32, mul1, h0, h1);
        return (h2 * 9 + (h0 >> 17) + (h1 >> 21)) * mul1;
    }
    if (n > 256) return 0;   // (farmhash uo: no channel path is that long)
    // (farmhashna::Hash64, 97..256 bytes)
    uint64_t x = 81, y = 81 * K1 + 113, z = sm(y * K2 + 113) * K2;
    std::pair<uint64_t, uint64_t> v{0, 0}, w{0, 0};
    x = x * K2 + l64(s, 0);
    const size_t end = ((n - 1) / 64) * 64, last = n - 64;
    size_t o = 0;
    while (true) {
        x = rot(x + y + v.first + l64(s, o + 8), 37) * K1;
        y = rot(y + v.second + l64(s, o + 48), 42) * K1;
        x ^= w.second;
        y += v.first + l64(s, o + 40);
        z = rot(z + w.first, 33) * K1;
        v = wh(s, o, v.second * K1, x + w.first);
        w = wh(s, o + 32, z + w.second, y + l64(s, o + 16));
        std::swap(z, x);
        o += 64;
        if (o == end) break;
    }
    const uint64_t mul = K1 + ((z & 0xff) << 1);
    o = last;
    w.first += (n - 1) & 63;
    v.first += w.first;
    w.first += v.first;
    x = rot(x + y + v.first + l64(s, o + 8), 37) * mul;
    y = rot(y + v.second + l64(s, o + 48), 42) * mul;
    x ^= w.second * 9;
    y += v.first * 9 + l64(s, o + 40);
    z = rot(z + w.first, 33) * mul;
    v = wh(s, o, v.second * mul, x + w.first);
    w = wh(s, o + 32, z + w.second, y + l64(s, o + 16));
    std::swap(z, x);
    return h16(h16(v.first, w.first, mul) + sm(y) * K0 + z, h16(v.second, w.second, mul) + x, mul);
}

void TinyMt::init(uint32_t seed) {
    constexpr uint32_t M1 = 0x8f7011ee, M2 = 0xfc78ff1f, TM = 0x3793fdff;
    s[0] = seed, s[1] = M1, s[2] = M2, s[3] = TM;
    for (uint32_t i = 1; i < 8; i++) s[i & 3] ^= i + 1812433253u * (s[(i - 1) & 3] ^ (s[(i - 1) & 3] >> 30));
    for (int i = 0; i < 8; i++) u32();
}

uint32_t TinyMt::u32() {
    constexpr uint32_t M1 = 0x8f7011ee, M2 = 0xfc78ff1f, TM = 0x3793fdff;
    uint32_t y = s[3], x = (s[0] & 0x7fffffff) ^ s[1] ^ s[2];
    x ^= x << 1;
    y ^= (y >> 1) ^ x;
    s[0] = s[1], s[1] = s[2], s[2] = x ^ (y << 10), s[3] = y;
    if (y & 1) s[1] ^= M1, s[2] ^= M2;
    uint32_t t0 = s[3];
    const uint32_t t1 = s[0] + (s[2] >> 8);
    t0 ^= t1;
    if (t1 & 1) t0 ^= TM;
    return t0;
}

const VfxChannel* VfxEmitter::find(const std::string& path) const {
    const uint64_t h = farmhash64(name + "/" + path);
    for (const auto* list : {&channels, &instance, &particle})
        for (const VfxChannel& c : *list)
            if (c.hash == h) return &c;
    return nullptr;
}

const VfxChannel* VfxEmitter::find_in(const std::vector<VfxChannel>& list, const std::string& path) const {
    const uint64_t h = farmhash64(name + "/" + path);
    for (const VfxChannel& c : list)
        if (c.hash == h) return &c;
    return nullptr;
}

const VfxChannel* VfxEset::find(const std::string& path) const {
    const uint64_t h = farmhash64(path);   // (the eset's channels are hashed without the eset's name)
    for (const VfxChannel& c : channels)
        if (c.hash == h) return &c;
    return nullptr;
}

bool VfxFile::load(const Romfs& romfs, const std::string& file, std::string& error) {
    name = file;
    std::vector<uint8_t> raw;
    const std::string rel = "Effect/" + file + ".Nin_Ounce_NVN2.vsetb.byml.zs";
    if (!romfs.read(rel, raw, &error)) return error = rel + ": " + error, false;
    BymlNode root;
    if (!byml_read(raw, root)) return error = rel + ": not a BYML file", false;
    const BymlNode* pb = root.get("PtclBin");
    if (!pb || pb->str.size() < 0x30) return error = rel + ": no PtclBin", false;
    if (const BymlNode* t = root.get("Textures"))
        for (const BymlNode& e : t->items) {
            const BymlNode *g = e.get("guid"), *nm = e.get("name");
            if (g && nm) textures[g->str.empty() ? std::to_string(g->u64) : g->str] = nm->str;
        }
    bin = pb->str;
    Reader r{(const uint8_t*)bin.data(), bin.size()};
    if (bin.compare(0, 4, "BFFH") != 0) return error = rel + ": PtclBin is not BFFH", false;
    const uint32_t first = r.u(0x10), nsec = r.u(0x18);
    size_t root_at = 0;
    for (uint32_t i = 0; i < nsec && i < 8; i++) {
        const size_t h = first + 0x28 * i;
        const std::string sec = r.cstr(h + 0x18);
        if (sec == "Default") root_at = r.u(h + 4);
        if (sec == "StringPool") r.sp0 = r.u(h + 4), r.sp1 = r.sp0 + r.u(h + 8);
    }
    if (!root_at) return error = rel + ": no Default section", false;
    auto inline_arr = [&](size_t o) {
        std::vector<uint64_t> out;
        const uint64_t p = r.q(o);
        const uint32_t cnt = r.u(o + 8), stride = r.u(o + 12);
        if (p && cnt < 0x10000)
            for (uint32_t i = 0; i < cnt; i++) out.push_back(p + (uint64_t)stride * i);
        return out;
    };
    for (uint64_t ep : inline_arr(root_at + 0x30)) {
        VfxEset es;
        es.name = r.s(ep);
        for (uint64_t c : r.ptrs(ep + 0x18)) es.channels.push_back(r.channel(c));
        for (uint64_t mp : r.ptrs(ep + 0x08)) {
            VfxEmitter e;
            e.name = r.s(mp);
            for (uint64_t c : r.ptrs(mp + 0x08)) e.channels.push_back(r.channel(c));
            for (uint64_t c : r.ptrs(mp + 0x18)) e.instance.push_back(r.channel(c));
            for (uint64_t c : r.ptrs(mp + 0x28)) e.particle.push_back(r.channel(c));
            for (uint64_t m : r.ptrs(mp + 0x38)) e.modules.push_back(r.s(m + 0x20));
            const uint64_t cv = r.q(mp + 0x60);
            const uint32_t cn = r.u(mp + 0x70);
            if (cv && cn < 8)
                for (uint32_t i = 0; i < cn; i++) e.compute.push_back(r.q(cv + 8 * i));
            e.storage = r.u(mp + 0x78), e.instance_size = r.u(mp + 0x7c), e.stride = r.u(mp + 0x80);
            for (uint64_t rp : r.ptrs(mp + 0x48)) {
                VfxRenderer rd;
                rd.type = r.s(rp + 0x20);
                // (the three tables at +0x30 / +0x50 / +0x70: {u64 names, u64 values, u64 hashes, u32 n, u32 8})
                for (int t = 0; t < 3; t++) {
                    const size_t o = rp + 0x30 + 0x20 * t;
                    const uint64_t names = r.q(o), vals = r.q(o + 8);
                    const uint32_t cnt = r.u(o + 0x18), st = r.u(o + 0x1c);
                    if (st != 8 || cnt > 64) break;
                    for (uint32_t i = 0; i < cnt; i++) {
                        const std::string nm = r.s(names + 8 * i);
                        const uint64_t v = r.q(vals + 8 * i);
                        if (t == 0) rd.variations.emplace_back(nm, v);
                        else if (t == 1) rd.textures.emplace_back(nm, r.s(vals + 8 * i));
                        else rd.mesh = r.s(vals + 8 * i);
                    }
                }
                // (the render state channels, "<emitter>/<renderer type>/<path>" (vfx_particle_renderer_res_init 0x8128e0c0))
                auto ch = [&](const char* path) -> int {
                    const VfxChannel* c = e.find(rd.type + "/" + path);
                    return c && c->constant ? (int)c->u : -1;
                };
                rd.blend_enabled = ch("RenderSettings/IsBlendEnabled"), rd.blend_type = ch("RenderSettings/BlendType");
                rd.ztest = ch("RenderSettings/IsZBufferTestEnabled"), rd.zfunc = ch("RenderSettings/ZBufferTestPassType");
                rd.zwrite = ch("RenderSettings/IsZBufferWriteEnabled"), rd.surface = ch("DisplaySurfaceType/DisplaySurfaceType");
                rd.draw_pass = ch("DrawPass/DrawPass"), rd.rendering = ch("ParticleRenderingEnabled/IsParticleRenderingEnabled");
                for (const auto& [sn0, g] : rd.textures) {
                    (void)g;
                    // (the format's argument is the sampler name + 0xd: past "NnVfx3Sampler" (13 characters), x27 + 0xd at 0x8128e9e8)
                    const std::string sn = sn0.rfind("NnVfx3Sampler", 0) == 0 ? sn0.substr(13) : sn0;
                    rd.sampler.push_back({ch((sn + "/WrapTypeU").c_str()), ch((sn + "/WrapTypeV").c_str()), ch((sn + "/WrapTypeW").c_str()),
                                          ch((sn + "/FilterType").c_str())});
                }
                e.renderers.push_back(std::move(rd));
            }
            es.emitters.push_back(std::move(e));
        }
        esets.push_back(std::move(es));
    }
    for (int k = 0; k < 2; k++) {
        VfxShaders& sh = k == 0 ? draw : compute;
        for (uint64_t p : inline_arr(root_at + (k == 0 ? 0x60 : 0x70))) {
            if (!r.q(p)) continue;
            sh.bnsh = r.q(p), sh.size = r.u(p + 8);
            const uint64_t names = r.q(p + 0x10), idx = r.q(p + 0x18);
            const uint32_t cnt = r.u(p + 0x28);
            for (uint32_t i = 0; names && idx && i < cnt; i++) {
                const std::string nm = r.cstr(r.q(names + 8 * i));
                if (!nm.empty() && nm.find_first_not_of("0123456789") == std::string::npos && nm.size() <= 20)
                    sh.index[std::strtoull(nm.c_str(), nullptr, 10)] = r.u(idx + 4 * i);
            }
            break;
        }
    }
    for (uint64_t p : inline_arr(root_at + 0x90)) {
        // (the mesh table (0x38): +0x08 the keys (the GUID strings the renderers' ParticleMesh names, sorted), +0x10 u32
        // value indices parallel to the keys (stride +0x24: 4), +0x18 the keys' u64 hashes, +0x20 u32 count, +0x28 the
        // values (count +0x30, stride +0x34), each a mesh record named at +0x00. C: static's 154 entries; through the
        // indices the cloud GUIDs name Cloud_Shape_EnvDome_* meshes whose index counts (1296, 1566, 1836, 2160, 150) are
        // the HF capture's cloud draws')
        const uint64_t keys = r.q(p + 8), idx = r.q(p + 0x10), vals = r.q(p + 0x28);
        const uint32_t cnt = r.u(p + 0x20), istride = r.u(p + 0x24), nval = r.u(p + 0x30), vstride = r.u(p + 0x34);
        if (cnt > 0x10000 || istride != 4) continue;
        for (uint32_t i = 0; keys && idx && vals && i < cnt; i++)
            if (const uint32_t j = r.u(idx + 4ull * i); j < nval) meshes.emplace_back(r.s(keys + 8ull * i), vals + (uint64_t)vstride * j);
    }
    return true;
}

std::vector<StageBinary> VfxFile::draw_stages(uint32_t variation, std::string& why) const {
    if (!draw.bnsh || draw.bnsh + draw.size > bin.size()) return why = "no draw shader container", std::vector<StageBinary>{};
    return bnsh_variation_stages((const uint8_t*)bin.data() + draw.bnsh, draw.size, variation, why);
}

std::vector<std::pair<std::string, int>> VfxFile::draw_reflection(uint32_t variation, int stage, int kind) const {
    if (!draw.bnsh || draw.bnsh + draw.size > bin.size()) return {};
    return bnsh_reflection((const uint8_t*)bin.data() + draw.bnsh, draw.size, variation, stage, kind);
}

bool VfxFile::mesh(const std::string& guid, VfxMesh& out, std::string& why) const {
    for (const auto& [g, at] : meshes) {
        if (g != guid) continue;
        const uint8_t* b = (const uint8_t*)bin.data();
        const size_t n = bin.size();
        auto q = [&](uint64_t o) { return o + 8 <= n ? l64(b, o) : 0; };
        auto u = [&](uint64_t o) { return o + 4 <= n ? l32(b, o) : 0u; };
        const uint64_t m = at;
        out.vertices = u(m + 0x10);
        const uint32_t ni = u(m + 0x14), ns = u(m + 0x20), sst = u(m + 0x24);
        const uint64_t st = q(m + 0x18), ix = q(m + 0x28);
        if (u(m + 0x30) != ni || u(m + 0x34) != 4 || sst != 0x10 || ns > 8 || out.vertices > 0x10000 || ni > 0x30000)
            return why = "mesh " + guid + ": not the layout read so far", false;
        if (ix + 4ull * ni > n) return why = "mesh " + guid + ": indices outside the file", false;
        for (uint32_t i = 0; i < ni; i++) out.indices.push_back(u(ix + 4 * i));
        uint64_t data = ix + 4ull * ni;
        for (uint32_t k = 0; k < ns; k++) {
            const uint64_t e = st + 0x10ull * k;
            const uint64_t np = q(e);
            std::string nm;
            for (uint64_t c = np; c && c < n && b[c]; c++) nm += (char)b[c];
            const uint32_t comps = b[e + 9 < n ? e + 9 : 0] + 1u;
            if (comps > 4 || data + 4ull * comps * out.vertices > n) return why = "mesh " + guid + ": a stream outside the file", false;
            std::vector<float>& v = out.streams[nm];
            v.resize((size_t)comps * out.vertices);
            std::memcpy(v.data(), b + data, 4 * v.size());
            out.components[nm] = comps;
            data += 4ull * v.size();
        }
        {
            const uint64_t np = q(m);
            for (uint64_t c = np; c && c < n && b[c]; c++) out.name += (char)b[c];
        }
        return true;
    }
    std::string have;
    return why = "mesh " + guid + ": not in the file's " + std::to_string(meshes.size()) + " meshes", false;
}

int VfxFile::draw_variation(uint64_t value) const {
    const auto it = draw.index.find(value);
    return it == draw.index.end() ? -1 : (int)it->second;
}

bool vfx_elink_curve(const std::vector<uint8_t>& d, uint32_t index, float x, float& y, std::string& why) {
    const size_t rec = 0x5fda4 + 0x18ull * index;
    if (d.size() < 4 || std::memcmp(d.data(), "XLNK", 4) != 0) return why = "not an XLNK file", false;
    if (rec + 0x18 > d.size()) return why = "curve " + std::to_string(index) + " past the file", false;
    uint16_t first, n, mode;
    std::memcpy(&first, d.data() + rec, 2), std::memcpy(&n, d.data() + rec + 2, 2), std::memcpy(&mode, d.data() + rec + 4, 2);
    if (mode != 0) return why = "curve " + std::to_string(index) + ": mode " + std::to_string(mode) + " (only 0 is read)", false;
    if (n == 0 || 0x613f4 + 8ull * (first + n) > d.size()) return why = "curve " + std::to_string(index) + ": no points", false;
    auto pt = [&](int k, int c) {
        float v;
        std::memcpy(&v, d.data() + 0x613f4 + 8ull * (first + k) + 4 * c, 4);
        return v;
    };
    for (int k = 0; k < n; k++) {
        const float px = pt(k, 0);
        if (x == px) return y = k + 1 < n && pt(k + 1, 0) == px ? pt(k + 1, 1) : pt(k, 1), true;
        if (x < px) {
            if (k == 0) return y = pt(0, 1), true;
            const float x0 = pt(k - 1, 0), y0 = pt(k - 1, 1);
            return y = std::fma((pt(k, 1) - y0) / (px - x0), x - x0, y0), true;
        }
    }
    return y = pt(n - 1, 1), true;
}

int vfx_random_type(const VfxEmitter& e) {
    const VfxChannel* c = e.find("Randomness/RandomType");
    return c && c->constant ? (int)c->f[0] : -1;
}

uint32_t vfx_name_seed(const std::string& name, uint32_t h) {
    // (MurmurHash3_x86_32, as determinism.c's murmur3_32)
    const uint32_t c1 = 0xcc9e2d51, c2 = 0x1b873593;
    const uint8_t* p = (const uint8_t*)name.data();
    const size_t len = name.size();
    size_t i = 0;
    for (; i + 4 <= len; i += 4) {
        uint32_t k;
        std::memcpy(&k, p + i, 4);
        k *= c1, k = k << 15 | k >> 17, k *= c2;
        h ^= k, h = h << 13 | h >> 19, h = h * 5 + 0xe6546b64;
    }
    uint32_t k = 0;
    switch (len & 3) {
    case 3: k ^= (uint32_t)p[i + 2] << 16; [[fallthrough]];
    case 2: k ^= (uint32_t)p[i + 1] << 8; [[fallthrough]];
    case 1: k ^= p[i], k *= c1, k = k << 15 | k >> 17, k *= c2, h ^= k;
    }
    h ^= (uint32_t)len;
    h ^= h >> 16, h *= 0x85ebca6b, h ^= h >> 13, h *= 0xc2b2ae35, h ^= h >> 16;
    return h;
}

VfxSingleParticle vfx_single_particle(const VfxEmitter& e, const uint32_t* module_seed) {
    VfxSingleParticle out;
    auto num = [&](const char* p, float def) {
        const VfxChannel* c = e.find(p);
        return c && c->constant ? c->f[0] : def;
    };
    auto vec = [&](const char* p, float* v) {
        if (const VfxChannel* c = e.find(p); c && c->constant) std::memcpy(v, c->f, 12);
    };
    // (the schedule of vfx_emission_time_calc 0x8128b800 that gives one particle at t = 0 and none after)
    if (num("EmissionTimeBased/IsOneTimeEnabled", 0) != 1) return out.why = "not one-time", out;
    if (num("EmissionTimeBased/EmissionInterval", 0) != 1 || num("EmissionTimeBased/EmissionDuration", 0) != 1 ||
        num("EmissionTimeBased/StartFrame", -1) != 0 || num("EmissionTimeBased/EmissionRate", 0) != 1 ||
        num("EmissionTimeBased/EmissionRateRandom", -1) != 0 || num("EmissionTimeBased/RandomEmissionInterval", -1) != 0)
        return out.why = "not one particle at t = 0", out;
    if (num("ParticleLifetime/IsInfiniteLifespanEnabled", 0) != 1) return out.why = "finite lifespan", out;
    if (num("EmitterTransform/IsRandomWidthUpdateEnabled", 1) != 0) return out.why = "IsRandomWidthUpdateEnabled", out;
    if (num("EmitterShapePoint/RandomEmissionPositionRadius", -1) != 0) return out.why = "not a point shape at radius 0", out;
    for (const std::string& m : e.modules)
        if (m.rfind("EmitterShape", 0) == 0 && m != "EmitterShapePoint") return out.why = "shape " + m, out;
    const int rt = (int)num("Randomness/RandomType", -1);
    if (rt == 2) out.seed = (uint32_t)num("Randomness/RandomSeed", 0);
    else if ((rt == 0 || rt == 1) && module_seed) out.seed = *module_seed;
    else return out.why = "RandomType " + std::to_string(rt) + " without a seed (a seeded capture's)", out;
    // (the TinyMT draw order (vfx_emitter_set_random 0x812620a0, vfx_randomness_emitter_values 0x8127e560,
    // vfx_randomness_particle_values 0x8127e720): 0-5 creation (EmitterTransform factors), 6-9 EmitterRandomValueX..W, 10 the
    // batch, 11-15 EmitterShapePoint, 16-19 ParticleRandomValueX..W)
    TinyMt mt;
    mt.init(out.seed);
    float d[20];
    for (float& x : d) x = mt.f01();
    std::memcpy(out.emitter_random, d + 6, 16);
    std::memcpy(out.particle_random, d + 16, 16);
    vec("EmitterTransform/EmitterTransformPosition", out.position);
    vec("EmitterTransform/EmitterTransformRotation", out.rotation_deg);
    vec("EmitterTransform/EmitterTransformScale", out.scale);
    float rp[3] = {}, rr[3] = {};
    vec("EmitterTransform/EmitterTransformRandomPosition", rp);
    vec("EmitterTransform/EmitterTransformRandomRotation", rr);
    if (rp[0] || rp[1] || rp[2] || rr[0] || rr[1] || rr[2]) return out.why = "random emitter transform (draws 0-5 not applied)", out;
    const float R = num("RandomMomentum/RandomMomentum", 0);
    out.momentum = R + 1.0f - 2.0f * R * out.particle_random[0];
    {
        const VfxChannel* base = e.find_in(e.channels, "Vfx2ParticleRenderer/ParticleScaleBasic/ParticleScaleBaseValue");
        const VfxChannel* rnd = e.find_in(e.channels, "Vfx2ParticleRenderer/ParticleScaleBasic/ParticleScaleRandomness");
        if (!base || !base->constant || !rnd || !rnd->constant) return out.why = "no constant ParticleScaleBasic channels", out;
        const float* k = rnd->f;
        const bool same = std::fabs(k[0] - k[1]) < 1.1920929e-07f && std::fabs(k[0] - k[2]) < 1.1920929e-07f;
        for (int i = 0; i < 3; i++) {
            const float r = out.particle_random[same ? 0 : i];
            out.particle_scale[i] = (base->f[i] * 1.0f) * std::fma(-r, k[i] / 100.0f, 1.0f);
        }
    }
    out.ok = true;
    return out;
}

VfxBound vfx_eset_bound(const VfxEset& es) {
    VfxBound b;
    const VfxChannel* dis = es.find("BoundingSphereInfo/IsBoundingDisabled");
    const VfxChannel* rad = es.find("BoundingSphereInfo/BoundingRadius");
    const VfxChannel* off = es.find("BoundingSphereInfo/BoundingOffset");
    // (vfx_eset_init 0x8126fc90..0x8126fcd0: a missing channel (lookup result 1) clears +0xb4; else +0xb4 = !value)
    b.enabled = dis && dis->constant && dis->u == 0;
    if (rad && rad->constant) b.radius = rad->f[0];
    if (off && off->constant) std::memcpy(b.offset, off->f, 12);
    return b;
}

bool vfx_eset_in_view(const VfxEset& es, const float m[12], const VfxCullView& v, std::string* why) {
    auto say = [&](const char* w, bool r) {
        if (why) *why = w;
        return r;
    };
    const VfxBound b = vfx_eset_bound(es);
    // (f_82bf1020: +0xb4 != 1 -> drawn (0x82bf1078); radius [+0x108] == 0 takes the global default [g_84eb3030]+0x13c:
    // not read here, so such an eset is drawn)
    if (!b.enabled) return say("bound disabled", true);
    if (b.radius == 0) return say("radius 0 (the global default, not read)", true);
    // (the max of the eset's scale +0x300..+0x308 (0x82bf10b4..0x82bf10e0): the columns' lengths of the SRT here)
    float sc = 0;
    for (int c = 0; c < 3; c++) sc = std::max(sc, std::sqrt(m[c] * m[c] + m[4 + c] * m[4 + c] + m[8 + c] * m[8 + c]));
    const float r = b.radius * sc, o[3] = {b.offset[0] * sc, b.offset[1] * sc, b.offset[2] * sc};
    // (center = eset matrix +0x270..+0x2a8 x the scaled offset (0x82bf1110..0x82bf1124); the eset matrix's rotation is
    // the SRT's with the scale divided out: o is already scaled)
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = (m[4 * i] * o[0] + m[4 * i + 1] * o[1] + m[4 * i + 2] * o[2]) / sc + m[4 * i + 3];
    float p[3];
    for (int i = 0; i < 3; i++) p[i] = v.view[4 * i] * c[0] + v.view[4 * i + 1] * c[1] + v.view[4 * i + 2] * c[2] + v.view[4 * i + 3];
    const float z = -p[2];
    // (0x82bf1178 / 0x82bf1184: -z < near - r or far < -z - r)
    if (z < v.near - r || v.far < z - r) return say("near / far", false);
    // (0x82bf11a4..0x82bf11b8: the four side planes, max(n.p - d) >= r culls; here the planes of the symmetric frustum
    // (I: the view's planes +0x08..+0x44 are not traced to their writer))
    const float ty = v.tan_half_fovy, tx = ty * v.aspect;
    const float ny = 1 / std::sqrt(1 + ty * ty), nx = 1 / std::sqrt(1 + tx * tx);
    const float d[4] = {(p[0] - tx * z) * nx, (-p[0] - tx * z) * nx, (p[1] - ty * z) * ny, (-p[1] - ty * z) * ny};
    if (std::max(std::max(d[0], d[1]), std::max(d[2], d[3])) >= r) return say("outside a side plane", false);
    return say("in view", true);
}

namespace {
float fbits(uint32_t u) {
    float f;
    std::memcpy(&f, &u, 4);
    return f;
}
/// The emitter's sin / cos, as vfx_emitter_calc (0x8125f8f0..0x8125fa2c) and vfx_particle_stream_write (0x81260a08..
/// 0x81260b60) compute them, lane for lane: radians = degrees * 0x3c8efa35; k = frintn(a * 0x3e22f983); y = fma(-2 pi,
/// k, a) (fmls, 0x40c90fdb); y > pi/2: y = pi - y; y < -pi/2: y = -pi - y, the cosine's sign negated in both; then the
/// odd / even polynomials of the tables at [g_84ca2be8] (0x85b7116c) and [g_84ca2bf0] (0x85b71180), every step an fma
void game_sincos(float deg, float& s, float& c) {
    const float a = deg * fbits(0x3c8efa35);
    const float k = std::nearbyint(a * fbits(0x3e22f983));   // (frintn: ties to even, the default rounding)
    float y = std::fma(-fbits(0x40c90fdb), k, a);
    bool neg = false;
    if (y > fbits(0x3fc90fdb)) y = fbits(0x40490fdb) - y, neg = true;
    if (fbits(0xbfc90fdb) > y) y = fbits(0xc0490fdb) - y, neg = true;
    const float x2 = y * y;
    static const uint32_t S[5] = {0x32d46a65, 0x36391b32, 0x39500fbd, 0x3c088896, 0x3e2aaaab};
    static const uint32_t C[5] = {0x348cb96f, 0x37cfc9cf, 0x3ab60a5d, 0x3d2aaaa8, 0x3f000000};
    float p = std::fma(-x2, fbits(S[0]), fbits(S[1]));
    p = std::fma(x2, p, -fbits(S[2]));
    p = std::fma(x2, p, fbits(S[3]));
    p = std::fma(x2, p, -fbits(S[4]));
    p = std::fma(x2, p, 1.0f);
    s = y * p;
    float q = std::fma(-x2, fbits(C[0]), fbits(C[1]));
    q = std::fma(x2, q, -fbits(C[2]));
    q = std::fma(x2, q, fbits(C[3]));
    q = std::fma(x2, q, -fbits(C[4]));
    q = std::fma(x2, q, 1.0f);
    c = neg ? -q : q;
}
/// The emitter's local transform (e+0xa80..+0xabf in vfx_emitter_calc, c14 +0xc0 in vfx_particle_stream_write
/// 0x81260b64..0x81260c1c): columns c0 = (cz cy, sz cy, -sy) sx_, c1 = (sy cz sx - sz cx, sy sz sx + cz cx, cy sx) sy_,
/// c2 = (sy cz cx + sz sx, sy sz cx - cz sx, cy cx) sz_ (R = Rz Ry Rx; products as the game's lanes: (a*b)*c, then
/// one fadd, then the scale), translation the position; 3x4 row-major out
void game_local(const float deg[3], const float scale[3], const float pos[3], float m[12]) {
    float sx, cx, sy, cy, sz, cz;
    game_sincos(deg[0], sx, cx), game_sincos(deg[1], sy, cy), game_sincos(deg[2], sz, cz);
    const float c0[3] = {(cz * cy) * scale[0], (sz * cy) * scale[0], (sy * -1.0f) * scale[0]};
    const float c1[3] = {((sy * cz) * sx + (sz * cx) * -1.0f) * scale[1], ((sy * sz) * sx + (cz * cx)) * scale[1], ((cy * 1.0f) * sx + 0.0f) * scale[1]};
    const float c2[3] = {((sy * cz) * cx + (sz * sx)) * scale[2], ((sy * sz) * cx + (cz * sx) * -1.0f) * scale[2], ((cy * 1.0f) * cx + 0.0f) * scale[2]};
    for (int r = 0; r < 3; r++) m[4 * r] = c0[r], m[4 * r + 1] = c1[r], m[4 * r + 2] = c2[r], m[4 * r + 3] = pos[r];
}
/// ARM FRSQRTE on a positive normal single (the ARMv8 pseudocode FPRSqrtEstimate / RecipSqrtEstimate: an 8-bit estimate)
float arm_frsqrte(float x) {
    uint32_t u;
    std::memcpy(&u, &x, 4);
    const int exp = (int)((u >> 23) & 0xff);
    const uint32_t frac = u & 0x7fffff;
    int a = (exp & 1) == 0 ? (int)(0x100 | (frac >> 15)) : (int)(0x80 | (frac >> 16));
    if (a < 256) a = a * 2 + 1;
    else a = ((a >> 1) << 1), a = (a + 1) * 2;
    int b = 512;
    while ((int64_t)a * (b + 1) * (b + 1) < (int64_t(1) << 28)) b++;
    const uint32_t r = (uint32_t)((b + 1) / 2);
    const uint32_t rexp = (uint32_t)((380 - exp) / 2);
    const uint32_t o = ((rexp & 0xff) << 23) | ((r & 0xff) << 15);
    float f;
    std::memcpy(&f, &o, 4);
    return f;
}
/// The eset's matrix setter f_8012ba70 (x0 the eset, x1 the 3x4): +0x70 the matrix; +0x2b0 the column lengths fsqrt(s),
/// s = (c.x^2 + c.z^2) + (c.y^2 + 0) (0x8012bab0..0x8012baec, lane 3 of a column 0); +0x270 / +0x280 / +0x290 the columns
/// times frsqrte(s) refined by two frsqrts steps (0x8012bb1c.., 0x8012bb64.., 0x8012bb94..; 0 when s == 0), +0x2a0 the
/// translation. In and out 3x4 row-major
void eset_set_matrix(const float m[12], float rt[12], float len[3]) {
    for (int c = 0; c < 3; c++) {
        const float x = m[c], y = m[4 + c], z = m[8 + c];
        const float s = (x * x + z * z) + (y * y + 0.0f);
        len[c] = std::sqrt(s);
        float k = 0;
        if (len[c] > 0) {
            float e = arm_frsqrte(s);
            float t = s * e;
            t = std::fma(-e, t, 3.0f) * 0.5f;
            e = e * t;
            t = s * e;
            t = std::fma(-e, t, 3.0f) * 0.5f;
            e = e * t;
            k = e;
        }
        rt[c] = x * k, rt[4 + c] = y * k, rt[8 + c] = z * k;
        if (s == 0) rt[c] = rt[4 + c] = rt[8 + c] = 0;
    }
    rt[3] = m[3], rt[7] = m[7], rt[11] = m[11];
}
/// A 3x4 row-major matrix as a column-major 4x4 at out
void put_cm(const float m[12], uint8_t* out) {
    float c[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 3; row++) c[4 * col + row] = m[4 * row + col];
        c[4 * col + 3] = col == 3 ? 1.0f : 0.0f;
    }
    std::memcpy(out, c, sizeof c);
}
size_t type_bytes(uint32_t type) { return type == 0 ? 4 : type == 1 ? 8 : type == 2 ? 12 : type == 3 ? 16 : 4; }
}  // namespace

bool vfx_single_particle_blocks(const VfxEmitter& e, const VfxSingleParticle& sp, const float eset[12], float t, const float c14_1c0[4],
                                VfxDrawBlocks& out, std::string& why, float eset_alpha) {
    if (!sp.ok) return why = "not a single-particle emitter: " + sp.why, false;
    if (e.stride < 0x100 || e.stride > 0x200 || e.instance_size != 0x80) return why = "record stride / instance size", false;
    // (the emitter's local transform: EmitterTransformScale, Rotation (degrees), Position (game_local, term by term);
    // the world = the eset matrix x local as vfx_particle_stream_write 0x81260d5c..0x81260dec: column j = fma(E2, L2j,
    // fma(E1, L1j, E0 * L0j)); translation E3 + fma(E2, p.z, fma(E1, p.y, E0 * p.x)))
    float local[12];
    game_local(sp.rotation_deg, sp.scale, sp.position, local);
    for (int row = 0; row < 3; row++)
        for (int c = 0; c < 4; c++) {
            const float v = std::fma(eset[4 * row + 2], local[8 + c], std::fma(eset[4 * row + 1], local[4 + c], eset[4 * row] * local[c]));
            out.world[4 * row + c] = c == 3 ? eset[4 * row + 3] + v : v;
        }
    // (c14, NnVfx3EmitterInstanceNativeChannel, written by vfx_particle_stream_write 0x81260600: +0x00 world, +0x40 the
    // eset matrix (eset +0x70), +0x80 its normalised columns (eset +0x270), +0xc0 and +0x100 the local transform
    // (column-major 4x4); +0x140 the eset column lengths (eset +0x2b0), +0x150 the emitter scale ([e+0x530]: 1 here),
    // +0x160 eset +0x300 (1: f_8126f440); +0x16c = t - 1 (e+0xe0); +0x1a0 1, 1, +0x1a8 0; the rest ones as the
    // writer's header (0x812608f0..). +0x1c0 = [sys+0xea0] (f_812ac530), set only by f_832c4c40 (0x832c7234) from the
    // world manager's wind object: the caller's (STOPGAP(vfx-wind): the captured (-4.82764, 0, -2.53643, 0))
    out.c14.assign(0x1d0, 0);
    float eset_rt[12], eset_len[3];
    eset_set_matrix(eset, eset_rt, eset_len);
    put_cm(out.world, out.c14.data()), put_cm(eset, out.c14.data() + 0x40), put_cm(eset_rt, out.c14.data() + 0x80);
    put_cm(local, out.c14.data() + 0xc0), put_cm(local, out.c14.data() + 0x100);
    const float one = 1.0f, tm1 = t - 1.0f;
    for (size_t o = 0x140; o < 0x1a8; o += 4) std::memcpy(out.c14.data() + o, &one, 4);
    std::memcpy(out.c14.data() + 0x140, eset_len, 12);   // (eset +0x2b0, 0x81260df8)
    std::memcpy(out.c14.data() + 0x16c, &tm1, 4);
    // (+0x170 = eset +0x320..+0x32f (f_805ea910, 0x81260e34..0x81260e44): its +0x32c the eset's alpha, the ELink asset's
    // Alpha param (C: Env_HyruleField_Desert_Fog_00's Alpha 0.5 is the HF seeded capture's +0x17c); the other three
    // words stay the header's ones (their writer is not read; 1 in every HF draw))
    std::memcpy(out.c14.data() + 0x17c, &eset_alpha, 4);
    std::memset(out.c14.data() + 0x1a8, 0, 8);
    std::memcpy(out.c14.data() + 0x1c0, c14_1c0, 16);
    // (the instance channels (s9 / s11): vfx_attr_buffer_init's 0x6f fill; Randomness/EmitterRandomValueX..W (draws 6-9) and
    // BasicChannels/Time at their channels' offsets)
    out.instance.assign(0x80, 0x6f);
    auto put = [&](std::vector<uint8_t>& b, size_t base, const VfxChannel* c, const void* v, size_t n) {
        if (!c || base + c->offset + n > b.size()) return false;
        std::memcpy(b.data() + base + c->offset, v, n);
        return true;
    };
    static const char* xyzw = "XYZW";
    for (int i = 0; i < 4; i++)
        if (!put(out.instance, 0, e.find_in(e.instance, std::string("Randomness/EmitterRandomValue") + xyzw[i]), &sp.emitter_random[i], 4))
            return why = "no EmitterRandomValue channel", false;
    if (!put(out.instance, 0, e.find_in(e.instance, "BasicChannels/Time"), &t, 4)) return why = "no BasicChannels/Time channel", false;
    // (the records: 64 (the pool) of vfx_attr_buffer_init 0x812efb80's 0x6f fill; record 0 = the particle born at t = 0: every particle
    // channel's constant at its offset, then the setters of vfx_particle_init_callbacks 0x812618c0: EmitterMatrixPerParticle0..2
    // (the world's rows), ParticleRandomValueX..W (draws 16-19), ParticleBirthTime 0, RandomMomentum, ParticleLifespan
    // 0x10000000 (the compute's int(float(0x0fffffff))), ParticlePositionDelta (0, 1e-6, 0) (the compute's rule for a
    // still particle (C: compute 274's IR)))
    out.records.assign(64 * (size_t)e.stride, 0x6f);
    for (const VfxChannel& c : e.particle)
        if (c.constant && c.offset + type_bytes(c.type) <= e.stride)
            std::memcpy(out.records.data() + c.offset, c.type >= 6 ? (const void*)&c.u : (const void*)c.f, type_bytes(c.type));
    for (int i = 0; i < 3; i++)
        if (!put(out.records, 0, e.find_in(e.particle, "EmitterMatrixPerParticle/EmitterMatrixPerParticle" + std::to_string(i)), out.world + 4 * i, 16))
            return why = "no EmitterMatrixPerParticle channel", false;
    for (int i = 0; i < 4; i++)
        if (!put(out.records, 0, e.find_in(e.particle, std::string("Randomness/ParticleRandomValue") + xyzw[i]), &sp.particle_random[i], 4))
            return why = "no ParticleRandomValue channel", false;
    const float zero = 0, delta[3] = {0, 1e-6f, 0};
    const uint32_t life = 0x10000000;
    if (!put(out.records, 0, e.find_in(e.particle, "BasicChannels/ParticleBirthTime"), &zero, 4) || !put(out.records, 0, e.find_in(e.particle, "RandomMomentum/RandomMomentum"), &sp.momentum, 4) ||
        !put(out.records, 0, e.find_in(e.particle, "ParticleLifetime/ParticleLifespan"), &life, 4) || !put(out.records, 0, e.find_in(e.particle, "BasicChannels/ParticlePositionDelta"), delta, 12) ||
        !put(out.records, 0, e.find_in(e.particle, "Vfx2ParticleRenderer/ParticleScale/ParticleScale"), sp.particle_scale, 12))
        return why = "a record channel is missing", false;
    // (the live list: record 0 only, at instance 0 (vfx_emitter_calc 0x8125f0e0's list))
    out.live.assign(0x400, 0);
    return true;
}

void vfx_dump(const VfxFile& f, std::FILE* out) {
    std::fprintf(out, "vfx %s: PtclBin %zu bytes, %zu textures, draw BNSH 0x%llx (%zu keys), compute BNSH 0x%llx (%zu keys), %zu meshes\n",
                 f.name.c_str(), f.bin.size(), f.textures.size(), (unsigned long long)f.draw.bnsh, f.draw.index.size(),
                 (unsigned long long)f.compute.bnsh, f.compute.index.size(), f.meshes.size());
    for (const auto& [g, at] : f.meshes) {
        std::fprintf(out, "  mesh \"%s\" at 0x%llx:", g.c_str(), (unsigned long long)at);
        for (uint64_t o = 0; o < 0x38 && at + o + 8 <= f.bin.size(); o += 8) std::fprintf(out, " %016llx", (unsigned long long)l64((const uint8_t*)f.bin.data(), at + o));
        std::fprintf(out, "\n");
    }
    for (const VfxEset& es : f.esets) {
        std::fprintf(out, "  eset %s: %zu emitters\n", es.name.c_str(), es.emitters.size());
        for (const VfxEmitter& e : es.emitters) {
            std::fprintf(out, "    emitter %s: %zu/%zu/%zu channels, %zu modules, storage 0x%x instance 0x%x stride 0x%x\n", e.name.c_str(),
                         e.channels.size(), e.instance.size(), e.particle.size(), e.modules.size(), e.storage, e.instance_size, e.stride);
            for (const VfxRenderer& rd : e.renderers) {
                std::fprintf(out, "      %s: DrawPass %d rendering %d blend %d/%d ztest %d func %d zwrite %d surface %d", rd.type.c_str(), rd.draw_pass,
                             rd.rendering, rd.blend_enabled, rd.blend_type, rd.ztest, rd.zfunc, rd.zwrite, rd.surface);
                for (const auto& [n, v] : rd.variations) {
                    const int vi = f.draw_variation(v);
                    std::fprintf(out, " %s %016llx -> %d", n.c_str(), (unsigned long long)v, vi);
                    std::string w;
                    if (vi >= 0)   // (the stages' code keys, as the drawlog prints them: compare with a capture's "codes")
                        for (const StageBinary& sb : f.draw_stages((uint32_t)vi, w)) std::fprintf(out, " %s%016llx", sb.nvn_stage == 0 ? "vs " : sb.nvn_stage == 1 ? "fs " : "? ", (unsigned long long)stage_key(sb));
                }
                for (size_t ti = 0; ti < rd.textures.size(); ti++) {
                    const auto& [n, g] = rd.textures[ti];
                    const auto it = f.textures.find(g);
                    std::fprintf(out, " %s=%s", n.c_str(), it == f.textures.end() ? g.c_str() : it->second.c_str());
                    if (ti < rd.sampler.size())
                        std::fprintf(out, " (wrap %d/%d/%d filter %d)", rd.sampler[ti][0], rd.sampler[ti][1], rd.sampler[ti][2], rd.sampler[ti][3]);
                }
                if (!rd.mesh.empty()) std::fprintf(out, " mesh %s", rd.mesh.c_str());
                std::fprintf(out, "\n");
            }
            const VfxSingleParticle sp = vfx_single_particle(e);
            if (!sp.ok) std::fprintf(out, "      single particle: no (%s; RandomType %d)\n", sp.why.c_str(), vfx_random_type(e));
            else
                std::fprintf(out, "      single particle: seed %u; emitter random %.6f %.6f %.6f %.6f; particle random %.6f %.6f %.6f %.6f; "
                             "position %g %g %g rotation %g %g %g scale %g %g %g\n", sp.seed, sp.emitter_random[0], sp.emitter_random[1],
                             sp.emitter_random[2], sp.emitter_random[3], sp.particle_random[0], sp.particle_random[1], sp.particle_random[2],
                             sp.particle_random[3], sp.position[0], sp.position[1], sp.position[2], sp.rotation_deg[0], sp.rotation_deg[1],
                             sp.rotation_deg[2], sp.scale[0], sp.scale[1], sp.scale[2]);
        }
    }
}

}  // namespace hr
