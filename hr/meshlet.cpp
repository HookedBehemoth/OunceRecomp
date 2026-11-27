// The meshlet decoder (meshlet.h). The layout is the mesh stage's of model_meshlet_taskmesh_override, read from its
// translated IR.
#include "meshlet.h"

#include <cmath>
#include <cstring>

namespace hr {

namespace {

// (the attribute mask's bit for each MeshletAttr)
constexpr int kBit[ML_COUNT] = {0, 5, 6, 10, 11, 12, 13, 16};
constexpr int kComponents[ML_COUNT] = {3, 3, 4, 4, 4, 2, 2, 2};
constexpr uint32_t kKnownBits = 1u << 0 | 1u << 5 | 1u << 6 | 1u << 10 | 1u << 11 | 1u << 12 | 1u << 13 | 1u << 16;
constexpr uint32_t kHeader = 84;   // (float3 offset, float scale, u32 mask, u32[16] meshlet end per LOD)

/// Bits of the data area, LSB first in little-endian words, each read checked against the area
struct Bits {
    const uint8_t* p;
    uint64_t n;   // (bytes)
    bool ok = true;
    uint32_t get(uint64_t bit, uint32_t width) {
        if (!width) return 0;
        if (width > 32 || (bit + width + 7) / 8 > n) return ok = false, 0;
        uint64_t v = 0;
        const uint64_t first = bit / 8, last = (bit + width - 1) / 8;
        for (uint64_t k = first; k <= last; k++) v |= (uint64_t)p[k] << 8 * (k - first);
        return (uint32_t)(v >> (bit % 8)) & (width == 32 ? 0xffffffffu : (1u << width) - 1);
    }
};

/// Octahedral (x, y) in -1..1 to a unit vector
void oct(float x, float y, float* o) {
    float z = 1 - std::fabs(x) - std::fabs(y);
    if (z < 0) {
        const float nx = (1 - std::fabs(y)) * (x >= 0 ? 1.f : -1.f), ny = (1 - std::fabs(x)) * (y >= 0 ? 1.f : -1.f);
        x = nx, y = ny;
    }
    const float l = std::sqrt(x * x + y * y + z * z);
    const float r = l > 0 ? 1 / l : 0;
    o[0] = x * r, o[1] = y * r, o[2] = z * r;
}

/// A component of an octahedral pair: u of `width` bits to -1..1 as the stage does (u * (32/31) / 2^width * 2 - 1)
float snorm_oct(uint32_t u, uint32_t width) { return (float)u * (1.032258f / (float)(1u << width)) * 2.f - 1.f; }

int32_t sext16(uint32_t v) { return (int32_t)(int16_t)(uint16_t)v; }

}  // namespace

const char* meshlet_attr_name(int a) {
    static const char* const kNames[ML_COUNT] = {"_p0", "_n0", "_t0", "_c0", "_c1", "_u0", "_u1", "_u254"};
    return a >= 0 && a < ML_COUNT ? kNames[a] : "";
}

bool decode_meshlets(const uint8_t* file, size_t file_size, uint64_t off, uint32_t size, uint32_t lods, MeshletGeometry& g,
                     std::string& error) {
    g = MeshletGeometry();
    if (off > file_size || size > file_size - off) return error = "blob past the file", false;
    if (size < kHeader) return error = "blob shorter than its header", false;
    const uint8_t* blob = file + off;
    float origin[3], scale;
    std::memcpy(origin, blob, 12), std::memcpy(&scale, blob + 12, 4);
    std::memcpy(&g.mask, blob + 16, 4);
    if (lods < 1 || lods > 16) return error = "LOD count outside 1..16", false;
    uint32_t ends[16];
    std::memcpy(ends, blob + 20, sizeof ends);
    for (uint32_t l = 1; l < lods; l++)
        if (ends[l] < ends[l - 1]) return error = "meshlet LOD ends not ascending", false;
    const uint32_t last_end = ends[lods - 1];
    if (!(g.mask & 1)) return error = "no position", false;
    if (g.mask & ~kKnownBits) {
        char b[64];
        std::snprintf(b, sizeof b, "attribute mask %#x not decoded", g.mask);
        return error = b, false;
    }
    // (the descriptor: 4 u64, then one u64 per UV set (bits 12..16), then one per colour (bits 10, 11))
    int uv_sets = 0, colours = 0;
    for (int k = 12; k <= 16; k++) uv_sets += g.mask >> k & 1;
    for (int k = 10; k <= 11; k++) colours += g.mask >> k & 1;
    const uint32_t desc_words = 2 * (4 + uv_sets + colours);
    Bits bits{blob + kHeader, size - kHeader};
    if ((uint64_t)last_end * desc_words * 4 > bits.n) return error = "meshlet descriptors past the blob", false;
    g.meshlets = last_end;

    // (the decoded vertex: the present attributes' floats, in MeshletAttr order)
    uint32_t floats = 0;
    for (int a = 0; a < ML_COUNT; a++) {
        const bool present = g.mask >> kBit[a] & 1;
        g.offset[a] = present ? (int)(floats * 4) : -1;
        g.components[a] = present ? kComponents[a] : 0;
        floats += present ? kComponents[a] : 0;
    }
    g.stride = floats * 4;

    uint32_t lod = 0;
    g.lod_first.push_back(0);
    for (uint32_t mi = 0; mi < last_end; mi++) {
        while (mi >= ends[lod]) {   // (the next LOD's first meshlet)
            if (lod == 0) g.lod0_vertex_end = g.vertex_count;
            g.lod_count.push_back((uint32_t)g.indices.size() - g.lod_first.back());
            g.lod_first.push_back((uint32_t)g.indices.size()), lod++;
        }
        uint32_t d[2 * (4 + 5 + 2)];
        std::memcpy(d, blob + kHeader + (uint64_t)mi * desc_words * 4, desc_words * 4);
        const uint32_t nv = d[4] >> 24, nprim = d[4] >> 16 & 255;
        const uint32_t stride = d[6] & 1023;
        const uint64_t vstart = (uint64_t)(d[5] >> 4) * 8;
        const uint32_t bw[3] = {d[6] >> 16 & 31, d[6] >> 21 & 31, d[6] >> 26 & 31};
        const uint32_t base[3] = {d[0] & 0x1fffff, (d[0] >> 21 | d[1] << 11) & 0x1fffff, d[1] >> 10 & 0x1fffff};
        const uint32_t nb = 6 + (d[5] & 15), tb = 6 + (d[7] & 15);
        const uint32_t first = g.vertex_count;
        for (uint32_t v = 0; v < nv; v++) {
            uint64_t p = vstart + (uint64_t)v * stride;
            float out[3 + 3 + 4 + 4 + 4 + 2 + 2 + 2];
            float* o = out;
            for (int k = 0; k < 3; k++) {
                *o++ = (float)(base[k] + bits.get(p, bw[k])) * scale + origin[k];
                p += bw[k];
            }
            if (g.mask & 1u << 5) {
                const float x = snorm_oct(bits.get(p, nb), nb), y = snorm_oct(bits.get(p + nb, nb), nb);
                oct(x, y, o), o += 3, p += 2 * nb;
            }
            if (g.mask & 1u << 6) {
                const uint32_t sign = bits.get(p, 1);
                p++;
                const float x = snorm_oct(bits.get(p, tb), tb), y = snorm_oct(bits.get(p + tb, tb), tb);
                oct(x, y, o), o[3] = sign ? -1.f : 1.f, o += 4, p += 2 * tb;
            }
            // (colours: the descriptor's mask word, low 4 bits the constant channels; its colour word, RGBA8, holds the
            // constants; each varying channel is 8 bits of the stream (unorm), in channel order, or a 32-bit float when
            // bits 4..7 of the mask word are not all set)
            for (int c = 0; c < colours; c++) {
                const uint32_t mw = d[8 + 2 * uv_sets + 2 * c], cw = d[9 + 2 * uv_sets + 2 * c];
                const bool wide = (mw & 0xf0) != 0xf0;
                for (int ch = 0; ch < 4; ch++) {
                    float x = (float)(cw >> 8 * ch & 255) * (1.f / 255.f);
                    if (!(mw >> ch & 1)) {
                        if (wide) {
                            const uint32_t u = bits.get(p, 32);
                            std::memcpy(&x, &u, 4);
                            if (!std::isfinite(x)) x = 0;
                            p += 32;
                        } else {
                            x = (float)bits.get(p, 8) * (1.f / 255.f);
                            p += 8;
                        }
                    }
                    *o++ = x;
                }
            }
            for (int u = 0; u < uv_sets; u++) {
                const uint32_t bwd = d[8 + 2 * u], ew = d[9 + 2 * u];
                const uint32_t ub = (ew >> 24 & 15) + 1, vb = (ew >> 28) + 1;
                const float su = std::exp2((float)((int)(ew & 4095) - 16)), sv = std::exp2((float)((int)(ew >> 12 & 4095) - 16));
                *o++ = (float)(sext16(bwd & 0xffff) + (int32_t)bits.get(p, ub)) * su;
                p += ub;
                *o++ = (float)(sext16(bwd >> 16) + (int32_t)bits.get(p, vb)) * sv;
                p += vb;
            }
            if (p != vstart + (uint64_t)v * stride + stride) {
                char b[96];
                std::snprintf(b, sizeof b, "meshlet %u: vertex bits %llu, stride %u", mi, (unsigned long long)(p - vstart - (uint64_t)v * stride), stride);
                return error = b, false;
            }
            g.vertices.insert(g.vertices.end(), out, o);
        }
        // (the triangles: after the vertices, 3 indices of bit_width(nv - 1) bits each)
        const uint64_t istart = vstart + (uint64_t)nv * stride;
        uint32_t ib = 0;
        while (nv > 1 && (nv - 1) >> ib) ib++;
        for (uint32_t t = 0; t < nprim; t++)
            for (uint32_t k = 0; k < 3; k++) {
                const uint32_t i = bits.get(istart + (uint64_t)(3 * t + k) * ib, ib);
                if (i >= nv) return error = "an index past its meshlet's vertices", false;
                g.indices.push_back(first + i);
            }
        if (!bits.ok) return error = "meshlet data past the blob", false;
        g.vertex_count += nv;
    }
    if (lod == 0) g.lod0_vertex_end = g.vertex_count;   // (one LOD decoded: all of them)
    while (g.lod_count.size() < lods) {   // (the last LOD's end; an empty LOD's range is empty)
        g.lod_count.push_back((uint32_t)g.indices.size() - g.lod_first.back());
        if (g.lod_first.size() < lods) g.lod_first.push_back((uint32_t)g.indices.size());
    }
    if (!g.vertex_count || g.indices.empty() || !g.lod_count[0]) return error = "no triangles", false;
    return true;
}

}  // namespace hr
