// Vfx3 effect files: see vfx.h. Layout, kinds and hashes as tools/dump/ptcl.py (docs/graphics/vfx.md 1).
#include "vfx.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "byml.h"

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

/// The constant kinds (vfx_attr_channel_defaults f_81337e80, vfx.md 1 "Kinds"): the value of channel c at p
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
    else c.constant = false;   // (0x2e and >= 0x33: evaluators, never used by a file (vfx.md 1))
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
                // (the render state channels, "<emitter>/<renderer type>/<path>" (vfx.md 2 "Render state"))
                auto ch = [&](const char* path) -> int {
                    const VfxChannel* c = e.find(rd.type + "/" + path);
                    return c && c->constant ? (int)c->u : -1;
                };
                rd.blend_enabled = ch("RenderSettings/IsBlendEnabled"), rd.blend_type = ch("RenderSettings/BlendType");
                rd.ztest = ch("RenderSettings/IsZBufferTestEnabled"), rd.zfunc = ch("RenderSettings/ZBufferTestPassType");
                rd.zwrite = ch("RenderSettings/IsZBufferWriteEnabled"), rd.surface = ch("DisplaySurfaceType/DisplaySurfaceType");
                rd.draw_pass = ch("DrawPass/DrawPass"), rd.rendering = ch("ParticleRenderingEnabled/IsParticleRenderingEnabled");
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
    for (uint64_t p : inline_arr(root_at + 0x90)) meshes.emplace_back(r.s(p), p);
    return true;
}

int VfxFile::draw_variation(uint64_t value) const {
    const auto it = draw.index.find(value);
    return it == draw.index.end() ? -1 : (int)it->second;
}

VfxSingleParticle vfx_single_particle(const VfxEmitter& e) {
    VfxSingleParticle out;
    auto num = [&](const char* p, float def) {
        const VfxChannel* c = e.find(p);
        return c && c->constant ? c->f[0] : def;
    };
    auto vec = [&](const char* p, float* v) {
        if (const VfxChannel* c = e.find(p); c && c->constant) std::memcpy(v, c->f, 12);
    };
    // (the schedule of vfx_emission_time_calc 0x8128b800 that gives one particle at t = 0 and none after (vfx.md 3a))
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
    if (num("Randomness/RandomType", -1) != 2) return out.why = "RandomType is not 2 (RandomSeed)", out;
    out.seed = (uint32_t)num("Randomness/RandomSeed", 0);
    // (the TinyMT draw order of vfx.md 3a: 0-5 creation (EmitterTransform factors), 6-9 EmitterRandomValueX..W, 10 the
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
    out.ok = true;
    return out;
}

void vfx_dump(const VfxFile& f, std::FILE* out) {
    std::fprintf(out, "vfx %s: PtclBin %zu bytes, %zu textures, draw BNSH 0x%llx (%zu keys), compute BNSH 0x%llx (%zu keys), %zu meshes\n",
                 f.name.c_str(), f.bin.size(), f.textures.size(), (unsigned long long)f.draw.bnsh, f.draw.index.size(),
                 (unsigned long long)f.compute.bnsh, f.compute.index.size(), f.meshes.size());
    for (const VfxEset& es : f.esets) {
        std::fprintf(out, "  eset %s: %zu emitters\n", es.name.c_str(), es.emitters.size());
        for (const VfxEmitter& e : es.emitters) {
            std::fprintf(out, "    emitter %s: %zu/%zu/%zu channels, %zu modules, storage 0x%x instance 0x%x stride 0x%x\n", e.name.c_str(),
                         e.channels.size(), e.instance.size(), e.particle.size(), e.modules.size(), e.storage, e.instance_size, e.stride);
            for (const VfxRenderer& rd : e.renderers) {
                std::fprintf(out, "      %s: DrawPass %d rendering %d blend %d/%d ztest %d func %d zwrite %d surface %d", rd.type.c_str(), rd.draw_pass,
                             rd.rendering, rd.blend_enabled, rd.blend_type, rd.ztest, rd.zfunc, rd.zwrite, rd.surface);
                for (const auto& [n, v] : rd.variations) std::fprintf(out, " %s %016llx -> %d", n.c_str(), (unsigned long long)v, f.draw_variation(v));
                for (const auto& [n, g] : rd.textures) {
                    const auto it = f.textures.find(g);
                    std::fprintf(out, " %s=%s", n.c_str(), it == f.textures.end() ? g.c_str() : it->second.c_str());
                }
                if (!rd.mesh.empty()) std::fprintf(out, " mesh %s", rd.mesh.c_str());
                std::fprintf(out, "\n");
            }
            const VfxSingleParticle sp = vfx_single_particle(e);
            if (!sp.ok) std::fprintf(out, "      single particle: no (%s)\n", sp.why.c_str());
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
