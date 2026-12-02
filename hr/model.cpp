// A model on the GPU (model.h).
#include "model.h"

#include <cstdlib>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <algorithm>
#include <array>
#include <cstring>

#include <vulkan/utility/vk_format_utils.h>

#include "meshlet.h"
#include "select.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {
namespace sp = Shader::Backend::SPIRV;
using clk = std::chrono::steady_clock;
double ms_since(clk::time_point t) { return std::chrono::duration<double, std::milli>(clk::now() - t).count(); }

}  // namespace

/// A BFRES vertex attribute format as the vertex stage fetches it: the UINT format of its layout and the conversion code
/// (renderer/vk_draw.cpp vertex_fetch, from the BFRES's (type, variant) instead of NVN's format)
bool fetch_of(uint8_t type, uint8_t variant, VkFormat& f, uint8_t& code) {
    static const VkFormat uints[3][4] = {
        {VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8A8_UINT},
        {VK_FORMAT_R16_UINT, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16B16_UINT, VK_FORMAT_R16G16B16A16_UINT},
        {VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32A32_UINT}};
    uint32_t width, n;
    switch (type) {   // (the channel layouts, bfres.py ATTR_TYPE)
    case 0x02: width = 0, n = 1; break;
    case 0x09: width = 0, n = 2; break;
    case 0x0b: width = 0, n = 4; break;
    case 0x0a: width = 1, n = 1; break;
    case 0x12: width = 1, n = 2; break;
    case 0x15: width = 1, n = 4; break;
    case 0x14: case 0x16: width = 2, n = 1; break;
    case 0x17: width = 2, n = 2; break;
    case 0x18: width = 2, n = 3; break;
    case 0x19: width = 2, n = 4; break;
    case 0x0e: width = 3, n = 4; break;
    default: return false;
    }
    uint32_t kind;
    switch (variant) {   // (bfres.py ATTR_VAR)
    case 0: case 1: kind = sp::VERTEX_CONVERT_UNORM; break;
    case 2: kind = sp::VERTEX_CONVERT_SNORM; break;
    case 3: kind = sp::VERTEX_CONVERT_UINT; break;
    case 4: kind = sp::VERTEX_CONVERT_SINT; break;
    case 5:
        if (width == 1) kind = sp::VERTEX_CONVERT_HALF;
        else if (width == 2) kind = sp::VERTEX_CONVERT_RAW;
        else return false;
        break;
    case 8: kind = sp::VERTEX_CONVERT_USCALED; break;
    case 0xa: kind = sp::VERTEX_CONVERT_SSCALED; break;
    default: return false;
    }
    f = width == 3 ? VK_FORMAT_A2B10G10R10_UINT_PACK32 : uints[width][n - 1];
    code = (uint8_t)(kind | width << 4 | (n - 1) << 6);
    return true;
}

namespace {

/// The bytes a shader param's data has (bfres.py PARAM_TYPE)
uint32_t param_bytes(uint16_t type) {
    static const uint8_t kBytes[32] = {4, 8, 12, 16, 4, 8, 12, 16, 4, 8, 12, 16, 4, 8, 12, 16,
                                       0, 16, 24, 32, 0, 24, 36, 48, 0, 32, 48, 64, 20, 36, 24, 28};
    return type < 32 ? kBytes[type] : 0;
}

/// A 2D texture SRT as the 2x3 matrix the shader reads: three float2 columns, [m00 m10 m01 m11 m02 m12] (the layout
/// of the archive's own identity default for ns_tex_mtx*, (1, -0, 0, 1, 0, 0)). The SRT-to-matrix formula is G3d's Maya
/// convention (mode 0) as other tools have it (ASSUMED; the other modes taken as Maya too); for an identity SRT it
/// gives the archive's default bytes exactly
void srt_matrix(float sx, float sy, float rot, float tx, float ty, float out[8]) {
    const float s = std::sin(rot), c = std::cos(rot);
    const float sin_part = 0.5f * s - 0.5f, cos_part = -0.5f * c;
    const float m00 = sx * c, m01 = sx * s, m02 = sx * (cos_part - sin_part - tx);
    const float m10 = -sy * s, m11 = sy * c, m12 = sy * (sin_part + cos_part + ty) + 1.0f;
    const float m[8] = {m00, m10, m01, m11, m02, m12, 0, 0};
    std::memcpy(out, m, sizeof m);
}

/// The material block: the archive's default data with the material's params over it, by member name
/// (STOPGAP(world-wind-affect-ratio): p_world_wind_affect_ratio stays the bfres value; the engine overwrites it per actor)
std::vector<uint8_t> material_block(const UniformBlock& blk, const Material& mat) {
    std::vector<uint8_t> out(blk.size, 0);
    if (blk.defaults) std::memcpy(out.data(), blk.defaults, blk.size);
    if (!mat.param_data || !mat.assign) return out;
    for (const ShaderParam& p : mat.assign->params) {
        const BlockMember* m = nullptr;
        for (const BlockMember& bm : blk.members)
            if (bm.name == p.name && bm.offset >= 0) m = &bm;
        if (!m) continue;
        // (the member's room: up to the next member or the block's end)
        uint32_t room = blk.size - m->offset;
        for (const BlockMember& bm : blk.members)
            if (bm.offset > m->offset) room = std::min<uint32_t>(room, bm.offset - m->offset);
        const uint8_t* src = mat.param_data + p.offset;
        if (p.offset + param_bytes(p.type) > mat.assign->param_size) continue;
        if (p.type == 28 || p.type == 30 || p.type == 31) {   // (srt2d: sx sy rot tx ty; texsrt(ex): mode, then the same)
            float v[5];
            std::memcpy(v, src + (p.type == 28 ? 0 : 4), sizeof v);
            float mtx[8];
            srt_matrix(v[0], v[1], v[2], v[3], v[4], mtx);
            std::memcpy(out.data() + m->offset, mtx, std::min<uint32_t>(room, sizeof mtx));
        } else if (p.type == 29) {
            continue;   // (srt3d: PLACEHOLDER, the default data stays)
        } else {
            std::memcpy(out.data() + m->offset, src, std::min(room, param_bytes(p.type)));
        }
    }
    return out;
}

/// A BFRES sampler record as a Vulkan sampler (the field meanings ASSUMED from nn::gfx SamplerInfo, bfres.h)
VkSamplerCreateInfo sampler_of(const SamplerRec& r, const Device& dev) {
    static const VkSamplerAddressMode kAddress[] = {VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT,
                                                    VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                                                    VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE};
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.mipmapMode = (r.filter & 3) == 1 ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    ci.magFilter = (r.filter >> 2 & 3) == 1 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.minFilter = (r.filter >> 4 & 3) == 1 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.addressModeU = kAddress[std::min<int>(r.address[0], 4)];
    ci.addressModeV = kAddress[std::min<int>(r.address[1], 4)];
    ci.addressModeW = kAddress[std::min<int>(r.address[2], 4)];
    // (the engine's adjustment the Sage Room capture shows for 1093 of 1093 bound material samplers: the record's LOD
    // bias - 0.5 and its anisotropy capped at 2 (the records say 0 and 4); C from the capture's sampler words, the rule
    // that makes it (a quality setting?) not read)
    constexpr float kEngineLodBias = -0.5f, kEngineMaxAniso = 2.0f;
    ci.anisotropyEnable = (r.filter & 0x40) && r.max_aniso > 1 && dev.features.samplerAnisotropy;
    ci.maxAnisotropy = ci.anisotropyEnable ? std::min({(float)r.max_aniso, kEngineMaxAniso, dev.props.limits.maxSamplerAnisotropy}) : 1.0f;
    ci.minLod = r.min_lod, ci.maxLod = r.max_lod, ci.mipLodBias = r.lod_bias + kEngineLodBias;
    ci.borderColor = r.border == 1 ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : r.border == 2 ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                                                                                         : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    return ci;
}

/// A UV attribute's two components (unorm / snorm 16, half, float)
bool uv_of(const uint8_t* at, const VertexFetch& f, float out[2]) {
    const uint32_t kind = f.code & 0xf, width = f.code >> 4 & 3;
    for (int k = 0; k < 2; k++) {
        if (width == 1) {
            uint16_t h;
            std::memcpy(&h, at + 2 * k, 2);
            if (kind == sp::VERTEX_CONVERT_UNORM) out[k] = h / 65535.0f;
            else if (kind == sp::VERTEX_CONVERT_SNORM) out[k] = std::max(-1.0f, (int16_t)h / 32767.0f);
            else if (kind == sp::VERTEX_CONVERT_HALF) {
                const uint32_t e = h >> 10 & 0x1f, m = h & 0x3ff;
                const float v = e == 0 ? std::ldexp((float)m, -24) : std::ldexp((float)(m | 0x400), (int)e - 25);
                out[k] = h & 0x8000 ? -v : v;
            } else return false;
        } else if (width == 2 && kind == sp::VERTEX_CONVERT_RAW) {
            std::memcpy(&out[k], at + 4 * k, 4);
        } else {
            return false;
        }
    }
    return true;
}

/// A position attribute's xyz (half or float components)
bool position_of(const uint8_t* at, const VertexFetch& f, float out[3]) {
    const uint32_t kind = f.code & 0xf, width = f.code >> 4 & 3;
    for (int k = 0; k < 3; k++) {
        if (kind == sp::VERTEX_CONVERT_HALF && width == 1) {
            uint16_t h;
            std::memcpy(&h, at + 2 * k, 2);
            const uint32_t e = h >> 10 & 0x1f, m = h & 0x3ff;
            float v = e == 0 ? std::ldexp((float)m, -24) : e == 31 ? INFINITY : std::ldexp((float)(m | 0x400), (int)e - 25);
            out[k] = h & 0x8000 ? -v : v;
        } else if (kind == sp::VERTEX_CONVERT_RAW && width == 2) {
            std::memcpy(&out[k], at + 4 * k, 4);
        } else {
            return false;
        }
    }
    return true;
}

/// 3x4 row-major matrices (a point: dot(row, (p, 1)))
using M34 = std::array<float, 12>;
constexpr M34 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
M34 mul(const M34& a, const M34& b) {
    M34 r{};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            r[4 * i + j] = a[4 * i] * b[j] + a[4 * i + 1] * b[4 + j] + a[4 * i + 2] * b[8 + j] + (j == 3 ? a[4 * i + 3] : 0);
    return r;
}
void apply(const float* m, const float p[3], float out[3]) {
    for (int i = 0; i < 3; i++) out[i] = m[4 * i] * p[0] + m[4 * i + 1] * p[1] + m[4 * i + 2] * p[2] + m[4 * i + 3];
}
/// A bone's local matrix: translation x rotation x scale; the rotation Euler XYZ (Rz Ry Rx: X applied first) or a
/// quaternion (x, y, z, w)
/// One shape sphere (x, y, z, w, r) through a bone's model-space matrix, as shape_sphere_world_update 0x800a8400 does it
/// (0x800a8444..0x800a84d0): the matrix as the code's column-major 4x4 (columns 0..2 the 3x4's, w 0; column 3 the
/// translation, w 1); centre = fma(col2, z, fma(col1, y, col0 · x)) + col3; radius = r · the longest column of 0..2,
/// |col|² summed as (z² + x²) + (w² + y²)
struct Sphere5 {
    float c[4], r;
};
Sphere5 sphere_through(const M34& m, const float* s) {
    Sphere5 o;
    for (int k = 0; k < 4; k++) {
        const float c0 = k < 3 ? m[4 * k] : 0, c1 = k < 3 ? m[4 * k + 1] : 0, c2 = k < 3 ? m[4 * k + 2] : 0, c3 = k < 3 ? m[4 * k + 3] : 1;
        o.c[k] = std::fma(c2, s[2], std::fma(c1, s[1], c0 * s[0])) + c3;
    }
    float len[3];
    for (int c = 0; c < 3; c++) {
        const float x = m[c] * m[c], y = m[4 + c] * m[4 + c], z = m[8 + c] * m[8 + c], w = 0.0f * 0.0f;
        len[c] = std::sqrt((z + x) + (w + y));
    }
    float l = len[0];
    if (l < len[1]) l = len[1];
    if (l < len[2]) l = len[2];
    o.r = s[3] * l;
    return o;
}
/// Two spheres' union into a, f_800a8000 (and its copy inlined in shape_sphere_world_update 0x800a850c..0x800a8650):
/// d = b.c - a.c (4 lanes), |d|² = (d2² + d0²) + (d3² + d1²); with e = max((b.r - a.r)², 1e-4): when |d|² < e the larger
/// sphere (a when a.r > b.r, else b); else R = (|d|² · (1 / sqrt|d|²) + (a.r + b.r)) · 0.5 and
/// c = a.c + d · ((R - a.r) / (|d|² · (1 / sqrt|d|²)))
void sphere_union(Sphere5& a, const Sphere5& b) {
    float d[4], q[4];
    for (int k = 0; k < 4; k++) d[k] = b.c[k] - a.c[k], q[k] = d[k] * d[k];
    const float dd = (q[2] + q[0]) + (q[3] + q[1]);
    float e = (b.r - a.r) * (b.r - a.r);
    if (e < 1e-4f) e = 1e-4f;
    if (!(dd >= e)) {
        if (!(a.r > b.r)) a = b;
        return;
    }
    const float len = dd * (1.0f / std::sqrt(dd));
    const float R = (len + (a.r + b.r)) * 0.5f;
    const float t = (R - a.r) / len;
    for (int k = 0; k < 4; k++) a.c[k] = a.c[k] + d[k] * t;
    a.r = R;
}
/// The model's sphere [model+0x60] (cull_cpu_shapes 0x8009c210..0x8009c330): the shapes in index order (the model's
/// shape list +0x30, entry k shape k: so in every model of `verify_hf_batch15`'s walk), each shape's sphere
/// (shape_sphere_world_update 0x800a8400: entry 0 through the bone +0x54 (a skinned shape: through its first skin bone,
/// and each further skin bone's entry unioned in, 0x800a84d4..), with the bones' model-space matrices), the first copied, the
/// others unioned in (f_800a8000). Not ported: model+0x2fc bit 8's offset +0x2d0 (0x8009c26c; clear on the pre-actor
/// models in that walk) and the shapes linked from [[shape+0x48]+0x640] (0x8009d528)
/// One shape's record [entry+0x38] (shape_sphere_world_update 0x800a8400): entry 0 through the bone +0x54's matrix (a
/// skinned shape: through its first skin bone, and each further skin bone's entry unioned in, 0x800a84d4..), the matrices
/// the model's matrix buffer's (bone_world, times place when the buffer carries the placement). False: no sphere
bool shape_rec(const Shape& sh, const std::vector<M34>& bone_world, const M34* place, Sphere5& s) {
    if (sh.spheres.size() < 4) return false;
    auto bone = [&](size_t i) -> M34 {
        const size_t b = sh.skin_count ? (i < sh.skin_bones.size() ? sh.skin_bones[i] : ~size_t(0)) : sh.bone;
        const M34& m = b < bone_world.size() ? bone_world[b] : kIdentity;
        return place ? mul(*place, m) : m;
    };
    s = sphere_through(bone(0), sh.spheres.data());
    for (size_t i = 1; sh.skin_count && 4 * (i + 1) <= sh.spheres.size(); i++) sphere_union(s, sphere_through(bone(i), sh.spheres.data() + 4 * i));
    return true;
}
bool model_sphere(const std::vector<Shape>& shapes, const std::vector<M34>& bone_world, float out[4]) {
    Sphere5 acc{};
    bool have = false;
    for (const Shape& sh : shapes) {
        Sphere5 s;
        if (!shape_rec(sh, bone_world, nullptr, s)) continue;
        if (!have) acc = s, have = true;
        else sphere_union(acc, s);
    }
    if (!have) return false;
    for (int k = 0; k < 3; k++) out[k] = acc.c[k];
    out[3] = acc.r;
    return true;
}

M34 bone_local(const Bone& b) {
    float r[9];
    if (b.euler()) {
        const float cx = std::cos(b.rotation[0]), sx = std::sin(b.rotation[0]), cy = std::cos(b.rotation[1]), sy = std::sin(b.rotation[1]);
        const float cz = std::cos(b.rotation[2]), sz = std::sin(b.rotation[2]);
        const float m[9] = {cy * cz, sx * sy * cz - cx * sz, cx * sy * cz + sx * sz, cy * sz, sx * sy * sz + cx * cz, cx * sy * sz - sx * cz,
                            -sy, sx * cy, cx * cy};
        std::memcpy(r, m, sizeof m);
    } else {
        const float x = b.rotation[0], y = b.rotation[1], z = b.rotation[2], w = b.rotation[3];
        const float m[9] = {1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z),
                            2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)};
        std::memcpy(r, m, sizeof m);
    }
    M34 o{};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) o[4 * i + j] = r[3 * i + j] * b.scale[j];
        o[4 * i + 3] = b.translation[i];
    }
    return o;
}

VkBlendFactor blend_factor(const std::string& s, VkBlendFactor dflt) {
    static const struct { const char* n; VkBlendFactor f; } k[] = {
        {"zero", VK_BLEND_FACTOR_ZERO}, {"one", VK_BLEND_FACTOR_ONE}, {"src_color", VK_BLEND_FACTOR_SRC_COLOR},
        {"one_minus_src_color", VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR}, {"src_alpha", VK_BLEND_FACTOR_SRC_ALPHA},
        {"one_minus_src_alpha", VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA}, {"dst_alpha", VK_BLEND_FACTOR_DST_ALPHA},
        {"one_minus_dst_alpha", VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA}, {"dst_color", VK_BLEND_FACTOR_DST_COLOR},
        {"one_minus_dst_color", VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR}, {"const_color", VK_BLEND_FACTOR_CONSTANT_COLOR},
        {"one_minus_const_color", VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR}, {"const_alpha", VK_BLEND_FACTOR_CONSTANT_ALPHA},
        {"one_minus_const_alpha", VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA}, {"src_alpha_saturate", VK_BLEND_FACTOR_SRC_ALPHA_SATURATE}};
    for (const auto& e : k)
        if (s == e.n) return e.f;
    return dflt;
}
VkBlendOp blend_op(const std::string& s) {
    return s == "sub" ? VK_BLEND_OP_SUBTRACT : s == "rev_sub" ? VK_BLEND_OP_REVERSE_SUBTRACT : s == "min" ? VK_BLEND_OP_MIN
         : s == "max" ? VK_BLEND_OP_MAX : VK_BLEND_OP_ADD;
}

VkCompareOp compare_of(const std::string& s) {
    static const char* const n[] = {"never", "less", "equal", "lequal", "greater", "nequal", "gequal", "always"};
    for (int i = 0; i < 8; i++)
        if (s == n[i]) return (VkCompareOp)i;   // (the same order as VkCompareOp)
    return VK_COMPARE_OP_LESS_OR_EQUAL;
}
}  // namespace

std::vector<std::array<float, 4>> bind_pose_shape_recs(const ModelRes& m) {
    const Skeleton& sk = m.skeleton;
    std::vector<M34> bone_world(sk.bones.size(), kIdentity);
    for (size_t i = 0; i < sk.bones.size(); i++) {
        const M34 local = bone_local(sk.bones[i]);
        const int p = sk.bones[i].parent;
        bone_world[i] = p >= 0 && (size_t)p < i ? mul(bone_world[p], local) : local;
    }
    std::vector<std::array<float, 4>> out(m.shapes.size(), {0, 0, 0, -1});
    for (size_t i = 0; i < m.shapes.size(); i++) {
        Sphere5 s;
        if (!shape_rec(m.shapes[i], bone_world, nullptr, s)) continue;
        out[i] = {s.c[0], s.c[1], s.c[2], s.r};
    }
    return out;
}

int GpuModel::texture(Assets& assets, const std::string& tname, LoadStats& st) {
    for (const Tex& t : textures_)
        if (t.name == tname) return t.id;
    return load_texture(assets, tname, st);
}

int upload_store_texture(Device& dev, Pool& pool, Assets& assets, const std::string& stored, Image& image, std::string& desc, std::string& why) {
    uint32_t rec;
    TexDesc d;
    std::vector<uint8_t> raw;
    if (!assets.store.find(stored, rec) || !assets.store.desc(rec, d) || !assets.store.read(rec, raw)) return why = "not in the prepared store", -1;
    const bool cube = d.view == VK_IMAGE_VIEW_TYPE_CUBE || d.view == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.flags = cube && d.layers % 6 == 0 ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = d.format;
    ci.extent = {d.width, d.height, 1}, ci.mipLevels = d.mips, ci.arrayLayers = d.layers;
    ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    // (every mip's copy inside the raw data: a copy reading past the staging buffer is an unchecked device read)
    bool fits = d.mips_at.size() >= d.mips;
    for (uint32_t m = 0; m < d.mips && fits; m++) {
        const VkExtent3D blk = vkuFormatTexelBlockExtent(d.format);
        const uint64_t w = std::max(1u, d.width >> m), h = std::max(1u, d.height >> m);
        const uint64_t bytes = (w + blk.width - 1) / blk.width * ((h + blk.height - 1) / blk.height) * vkuFormatTexelBlockSize(d.format) * d.layers;
        fits = d.mips_at[m].offset <= raw.size() && bytes <= raw.size() - d.mips_at[m].offset;
    }
    if (!fits) return why = "its mips are larger than its data", -2;
    Buffer staging;
    if (!dev.make_image(ci, image) || !dev.make_buffer(raw.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) {
        dev.free_image(image);
        return why = "no image", -1;
    }
    std::memcpy(staging.map, raw.data(), raw.size());
    dev.run([&](VkCommandBuffer cb) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.image, b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cb, &di);
        std::vector<VkBufferImageCopy> c;
        for (uint32_t m = 0; m < d.mips; m++) {
            VkBufferImageCopy x{};
            x.bufferOffset = d.mips_at[m].offset;
            x.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, d.layers};
            x.imageExtent = {std::max(1u, d.width >> m), std::max(1u, d.height >> m), 1};
            c.push_back(x);
        }
        vkCmdCopyBufferToImage(cb, staging.buffer, image.image, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)c.size(), c.data());
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        vkCmdPipelineBarrier2(cb, &di);
    });
    dev.free_buffer(staging);
    const int id = pool.add_image(image.image, d.format, d.layers, d.mips, d.swizzle, ci.flags != 0);
    pool.set_name(id, stored);
    if (id < 0) {
        dev.free_image(image);
        return why = "the pool is full", -1;
    }
    desc = std::to_string(d.width) + "x" + std::to_string(d.height) + "x" + std::to_string(d.layers) + " L" + std::to_string(d.mips) + " vk" +
           std::to_string((int)d.format);
    return id;
}

const TextureCache::Entry& TextureCache::acquire(Device& dev, Pool& pool, Assets& assets, const std::string& stored) {
    dev_ = &dev, pool_ = &pool;
    auto [it, fresh] = entries_.try_emplace(stored);
    Entry& e = it->second;
    if (fresh) e.id = upload_store_texture(dev, pool, assets, stored, e.image, e.desc, e.why);
    e.refs++;
    return e;
}

void TextureCache::release(const std::string& stored) {
    auto it = entries_.find(stored);
    if (it == entries_.end() || --it->second.refs) return;
    if (it->second.id >= 0) pool_->remove_image(it->second.id), dev_->free_image(it->second.image);
    entries_.erase(it);
}

TextureCache::~TextureCache() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (auto& [n, e] : entries_)
        if (e.id >= 0) pool_->remove_image(e.id), dev_->free_image(e.image);
}

int GpuModel::load_texture(Assets& assets, const std::string& tname, LoadStats& st) {
    Tex t;
    t.name = tname;
    uint32_t rec;
    // (a name the game does not ship: the texture UnifyTex gives for it, the same content under another name)
    std::string stored = tname;
    if (!assets.store.find(stored, rec))
        if (auto u = assets.unify_tex.find(tname); u != assets.unify_tex.end()) {
            stored = u->second;
            st.textures_unified++;
            st.notes.push_back("texture " + tname + ": as " + stored + " (UnifyTex)");
        }
    std::string why;
    if (textures) {
        const TextureCache::Entry& e = textures->acquire(*dev_, *pool_, assets, stored);
        t.id = e.id, t.desc = e.desc, why = e.why, t.stored = stored;
    } else
        t.id = upload_store_texture(*dev_, *pool_, assets, stored, t.image, t.desc, why);
    if (t.id < 0) {
        if (t.id == -2 || why == "not in the prepared store") {   // (counted with the missing ones: the sampler reads the neutral Gray2D)
            st.textures_missing++;
            st.missing_textures.push_back(t.id == -2 ? tname + " (mips)" : tname);
        }
        st.notes.push_back("texture " + tname + ": " + why);
        t.id = -1;
        textures_.push_back(t);
        return -1;
    }
    st.textures++;
    textures_.push_back(t);
    return t.id;
}

bool GpuModel::load(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::string& rel, int slot, LoadStats& st, std::string& error) {
    dev_ = &dev, pool_ = &pool;
    auto t0 = clk::now();
    if (!assets.bfres(rel, res_, error)) return false;
    if (res_.models.size() != 1) return error = rel + ": " + std::to_string(res_.models.size()) + " models, not one", false;
    const ModelRes& m = res_.models[0];
    name = m.name;
    st.parse_ms += ms_since(t0);
    // (the material entries' world-offset conditions, model_instance_setup 0x80514940..0x8051497c (blocks-camera.md, the
    // shape block's world offset))
    any_bake_cast_ao = any_priority_vr = false;
    for (const Material& mat : m.materials) {
        any_bake_cast_ao |= mat.info_string("r_nbake_cast_ao") == "true";
        any_priority_vr |= mat.info_string("gsys_priority_hint") == "vr";
    }
    // (the bones' world matrices in bind pose, the model's world matrix the identity; then the palette)
    const Skeleton& sk = m.skeleton;
    std::vector<M34> bone_world(sk.bones.size(), kIdentity);
    for (size_t i = 0; i < sk.bones.size(); i++) {
        const M34 local = bone_local(sk.bones[i]);
        const int p = sk.bones[i].parent;
        bone_world[i] = p >= 0 && (size_t)p < i ? mul(bone_world[p], local) : local;
    }
    sphere[3] = -1;
    model_sphere(m.shapes, bone_world, sphere);
    bone_world_.assign(bone_world.begin(), bone_world.end());
    palette.clear();
    for (size_t i = 0; i < sk.matrix_to_bone.size(); i++) {
        const int b = sk.matrix_to_bone[i];
        const M34 e = i < sk.smooth || b < 0 || (size_t)b >= bone_world.size() ? kIdentity : bone_world[b];
        palette.insert(palette.end(), e.begin(), e.end());
    }

    // (meshlet shapes: their LODs (the meshlet record's count +0x45, Shape::lod_count) decoded to triangles (meshlet.h),
    // appended to the file's bytes as one float vertex buffer and u32 indices; their vertex buffer and one mesh record
    // per LOD are made here)
    t0 = clk::now();
    bytes_ = res_.bytes();
    struct Decoded {
        VertexBuffer vb;
        Mesh mesh;                  // (LOD 0)
        std::vector<Mesh> lods;     // (every decoded LOD, 0 first)
        std::string error;
        uint32_t box_vertices = 0;   // (LOD 0's vertices: the box and the framing points take only these)
    };
    std::vector<Decoded> decoded(m.shapes.size());
    for (uint32_t si = 0; si < m.shapes.size(); si++) {
        const Shape& sh = m.shapes[si];
        if (!sh.encoded) continue;
        Decoded& dc = decoded[si];
        MeshletGeometry g;
        if (!sh.meshlet_size) {
            dc.error = "no meshlet blob";
            continue;
        }
        if (!decode_meshlets(res_.bytes().data(), res_.bytes().size(), sh.meshlet_off, sh.meshlet_size, std::max<uint32_t>(1, sh.lod_count), g, dc.error)) continue;
        const Material& mat = m.materials.at(sh.material);
        bytes_.resize((bytes_.size() + 63) / 64 * 64);
        const uint64_t voff = bytes_.size();
        bytes_.resize(voff + g.vertices.size() * 4);
        std::memcpy(bytes_.data() + voff, g.vertices.data(), g.vertices.size() * 4);
        bytes_.resize((bytes_.size() + 63) / 64 * 64);
        const uint64_t ioff = bytes_.size();
        bytes_.resize(ioff + g.indices.size() * 4);
        std::memcpy(bytes_.data() + ioff, g.indices.data(), g.indices.size() * 4);
        dc.vb.vertex_count = g.vertex_count;
        dc.box_vertices = g.lod0_vertex_end;
        dc.vb.bufs.push_back({(uint32_t)(g.vertices.size() * 4), g.stride, voff});
        for (int a = 0; a < ML_COUNT; a++) {
            if (g.offset[a] < 0) continue;
            auto it = mat.attrib_assign.find(meshlet_attr_name(a));   // (named as the material assigns it)
            if (it == mat.attrib_assign.end()) continue;
            VertexAttr va;
            va.name = it->second;
            va.type = g.components[a] == 2 ? 0x17 : g.components[a] == 3 ? 0x18 : 0x19, va.variant = 5;   // (float)
            va.offset = (uint16_t)g.offset[a], va.buffer = 0;
            dc.vb.attrs.push_back(va);
        }
        for (size_t l = 0; l < g.lod_first.size(); l++) {
            Mesh& lm = dc.lods.emplace_back();
            lm.primitive = 3, lm.index_format = 2, lm.index_count = g.lod_count[l];
            lm.index_off = ioff + (uint64_t)g.lod_first[l] * 4, lm.index_size = g.lod_count[l] * 4;
        }
        dc.mesh = dc.lods[0];
        char line[200];
        std::snprintf(line, sizeof line, "shape %s: meshlets decoded: mask %#x, %u meshlets, %u vertices, %zu triangles (%zu LODs, LOD 0 %u)",
                      sh.name.c_str(), g.mask, g.meshlets, g.vertex_count, g.indices.size() / 3, dc.lods.size(), g.lod_count[0] / 3);
        st.notes.push_back(line);
        st.meshlet_shapes++;
    }
    st.meshlet_ms += ms_since(t0);

    t0 = clk::now();
    if (!dev.make_buffer(bytes_.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, data))
        return error = "no model buffer", false;
    std::memcpy(data.map, bytes_.data(), bytes_.size());
    st.upload_ms += ms_since(t0);

    bool have_box = false;
    for (uint32_t si = 0; si < m.shapes.size(); si++) {
        const Shape& sh = m.shapes[si];
        st.shapes++;
        const Material& mat = m.materials.at(sh.material);
        const auto skip = [&](const std::string& why) {
            st.notes.push_back("shape " + sh.name + ": " + why);
            st.skipped[why.substr(0, why.find(':'))]++;
            st.skipped_detail[why]++;
        };
        if (sh.encoded && !decoded[si].error.empty()) { skip("meshlet geometry not decoded: " + decoded[si].error); continue; }
        if (!sh.encoded && sh.meshes.empty()) { skip("no mesh"); continue; }
        if (!mat.assign) { skip("no shader assign"); continue; }
        // (water-volume shapes (C by the code and the HF capture): instance setup f_805134c0 reads the options
        // o_water_volume / o_water_volume_surface (f_80512b40; 0x8051445c -> B463) and gives the material entry +4 bits
        // 7 / 8 instead of its pass setup, +0xe |= 0x10 (0x80515654); model_shape_pass_bits_build (0x8051f560) turns them
        // into pass bits 0x40000 / 0x80000 (0x8051ffd4 / 0x8051ffec), which pass_closest_surface (0x80299510) gates on
        // (& 0xc0000, 0x802996c4) and draws with its own program "water_volume". The material's own programs are drawn by
        // no pass (none of their keys in the HF drawlog). Their geometry goes to water_draws (below), which the water-volume
        // pass draws (renderer.cpp, pass_closest_surface 0x80299510))
        uint8_t water_kind = 0;
        {
            const auto opt = [&](const char* k) { auto it = mat.options.find(k); return it != mat.options.end() && it->second == "1"; };
            water_kind = opt("o_water_volume_surface") ? 2 : opt("o_water_volume") ? 1 : 0;
        }
        if (no_xlu && mat.info_string("gsys_render_state_mode") == "translucent") { skip("translucent (--no-xlu)"); continue; }
        const std::string label = sh.name + "__" + mat.name;
        if (std::any_of(skip_shapes.begin(), skip_shapes.end(), [&](const std::string& s) {
                return s == sh.name || s == label ||
                       (sh.name.size() > s.size() + 2 && sh.name.compare(0, s.size(), s) == 0 && sh.name.compare(s.size(), 2, "__") == 0);
            })) {
            skip("named (--skip-shape)");
            continue;
        }
        const Mesh& mesh0 = sh.encoded ? decoded[si].mesh : sh.meshes[0];
        const Mesh* use_mesh = &mesh0;   // (the mesh a build draws: LOD 0 (the others in Draw::lods), the env cube's its own (below))
        if (mesh0.primitive != 3 || mesh0.index_format > 2 || mesh0.index_format == 0) { skip("not u16/u32 triangles"); continue; }
        t0 = clk::now();
        const Bfsha* arc = assets.archive(mat.assign->archive, error);
        st.archive_ms += ms_since(t0);
        if (!arc) { skip("no shader archive: " + mat.assign->archive); continue; }
        // (a draw of the shape for a pass slot: the main one (primary: it also gives the model's box and sample points),
        // or a depth pass's (depth_slots); false: not drawable for that slot, why noted (counted as a skip if primary))
        auto build = [&](int use_slot, bool primary, Draw& d) -> bool {
            const Mesh& mesh = *use_mesh;
            const auto fail = [&](const std::string& why) {
                if (primary) skip(why);
                else st.notes.push_back("shape " + sh.name + ": depth slot " + std::to_string(use_slot) + ": " + why);
                return false;
            };
            Selection sel;
            if (mesh_programs) {   // (GpuModel::mesh_programs: the program by the slot's gsys_assign_type)
                sel.model = arc->model(mat.assign->model);
                if (!sel.model) return fail("no shading model " + mat.assign->model);
                const uint32_t index = use_slot == SLOT_MATERIAL ? 0 : use_slot == SLOT_DEPTHSHADOW || use_slot == SLOT_ZONLY ? 1 : 2;
                if (index >= sel.model->n_programs) return fail("no program for the slot");
                sel.programs = {index};
            } else if (!select_program(*arc, mat, sh.skin_count, use_slot, sel, sh.encoded) &&
                       // (a meshlet shape whose static key the base set has no program for (Mt_Wood_LonLon_Fence_A:
                       // o_enable_bake_texture_fetch_on_vertex 1): the override set's task + mesh program, as the game
                       // draws every meshlet shape (renderer.cpp draw_one's task path))
                       !(sh.encoded && select_program(*arc, mat, sh.skin_count, use_slot, sel, false)))
                return fail("no program for the slot");
            d.shape = si, d.model = sel.model, d.program = sel.programs[0];
            d.label = sh.name + "__" + mat.name;
            d.material_index = sh.material;
            d.info = sel.model->program(d.program);
            const bool taskmesh = sh.encoded && sel.model->columns == std::vector<int>{1, 6, 7};
            if (mesh_programs ? sel.model->columns.empty() || sel.model->columns.back() != 7 : sel.model->columns != std::vector<int>{0, 1} && !taskmesh)
                return fail(mesh_programs ? "not a mesh shading model" : "not a vertex + fragment shading model");

            // (the program: translated once a run)
            {
                t0 = clk::now();
                bool fresh = false;
                std::string why;
                d.prog = programs.get(dev, pool, *d.model, d.program, fresh, why);
                st.translate_ms += ms_since(t0);
                (fresh ? st.programs : st.programs_cached)++;
                if (!d.prog) return fail("program not drawable: " + std::to_string(d.program) + " " + why);
            }

            // (vertex fetch: per shader attribute, its location, the vertex attribute the material assigns to it)
            const VertexBuffer& vb = sh.encoded ? decoded[si].vb : m.vertex_buffers.at(sh.vertex_buffer);
            std::string bad_format;
            for (const auto& [aname, loc] : d.model->attributes) {
                if (loc >= 16) continue;
                auto it = mat.attrib_assign.find(aname);
                if (it == mat.attrib_assign.end()) continue;
                for (const VertexAttr& va : vb.attrs) {
                    if (va.name != it->second || va.buffer >= vb.bufs.size()) continue;
                    VertexFetch& f = d.fetch[loc];
                    if (!fetch_of(va.type, va.variant, f.format, f.code)) {
                        char fb[48];
                        std::snprintf(fb, sizeof fb, " (type %#x variant %#x)", va.type, va.variant);
                        bad_format = "vertex format not taken: " + va.name + fb;
                        break;
                    }
                    f.present = true, f.binding = va.buffer, f.offset = va.offset;
                    f.stride = vb.bufs[va.buffer].stride, f.data_off = vb.bufs[va.buffer].data_off;
                }
            }
            if (!bad_format.empty()) return fail(bad_format);
            // (the geometry inside the file: the device has no robust buffer access, so an index or a vertex fetch past the
            // model buffer is an unchecked read that can fault the GPU; the box and _u0 loops below read vertex_count vertices)
            // (a mesh's geometry: empty when inside the file, else why not)
            const auto out_of_range = [&](const Mesh& mesh) -> std::string {
                const std::vector<uint8_t>& file = bytes_;
                const uint32_t isz = mesh.index_format == 1 ? 2 : 4;
                if (mesh.index_off > file.size() || (uint64_t)mesh.index_count * isz > file.size() - mesh.index_off) return "indices past the file";
                uint32_t top = 0;
                const uint8_t* ix = file.data() + mesh.index_off;
                if (isz == 2)
                    for (uint32_t k = 0; k < mesh.index_count; k++) {
                        uint16_t i;
                        std::memcpy(&i, ix + 2 * (uint64_t)k, 2);
                        top = std::max<uint32_t>(top, i);
                    }
                else
                    for (uint32_t k = 0; k < mesh.index_count; k++) {
                        uint32_t i;
                        std::memcpy(&i, ix + 4 * (uint64_t)k, 4);
                        top = std::max(top, i);
                    }
                const uint64_t verts = std::max<uint64_t>(mesh.index_count ? (uint64_t)top + mesh.first_vertex + 1 : 0, vb.vertex_count);
                for (const VertexFetch& f : d.fetch) {
                    if (!f.present || !verts) continue;
                    const uint32_t width = f.code >> 4 & 3, n = (f.code >> 6) + 1;
                    const uint64_t end = f.data_off + (verts - 1) * f.stride + f.offset + (width == 3 ? 4 : (1u << width) * n);
                    if (end > file.size()) return "vertices past the file";
                }
                return {};
            };
            if (const std::string bad = out_of_range(mesh); !bad.empty()) return fail("geometry out of range: " + bad);
            // (a shape with no skin weights is placed by its bone's world matrix (I); a skinned one by the
            // palette, which the vertex stage reads)
            const M34 shape_world = !sh.skin_count && sh.bone < bone_world.size() ? bone_world[sh.bone] : kIdentity;
            std::memcpy(d.world, shape_world.data(), sizeof d.world);
            // (the box: positions through the shape's world matrix; a rigid skin's (one weight) through its palette entry,
            // its first index _i0 at location 6)
            const VertexFetch& i0 = d.fetch[6];
            float shape_lo[3] = {}, shape_hi[3] = {};
            // (a meshlet shape's stream holds every decoded LOD's vertices: only LOD 0's are the box's)
            const uint32_t box_vertices = sh.encoded ? decoded[si].box_vertices : vb.vertex_count;
            if (const VertexFetch& p0 = d.fetch[0]; primary && p0.present)   // (location 0 is _p0, the position)
                for (uint32_t v = 0; v < box_vertices; v++) {
                    const uint8_t* at = bytes_.data() + p0.data_off + (uint64_t)v * p0.stride + p0.offset;
                    float local[3], pos[3];
                    if (!position_of(at, p0, local)) break;
                    const float* place = shape_world.data();
                    if (sh.skin_count == 1 && i0.present) {
                        const uint8_t* ip = bytes_.data() + i0.data_off + (uint64_t)v * i0.stride + i0.offset;
                        const uint32_t idx = (i0.code >> 4 & 3) == 0 ? ip[0] : (uint32_t)ip[0] | ip[1] << 8;
                        if (12 * (idx + 1) <= palette.size()) place = palette.data() + 12 * idx;
                    }
                    apply(place, local, pos);
                    if (v % std::max(1u, box_vertices / 1024) == 0) points.insert(points.end(), pos, pos + 3);
                    for (int k = 0; k < 3; k++) {
                        shape_lo[k] = v ? std::min(shape_lo[k], pos[k]) : pos[k], shape_hi[k] = v ? std::max(shape_hi[k], pos[k]) : pos[k];
                        box_lo[k] = have_box ? std::min(box_lo[k], pos[k]) : pos[k];
                        box_hi[k] = have_box ? std::max(box_hi[k], pos[k]) : pos[k];
                    }
                    have_box = true;
                }
            d.index_off = mesh.index_off, d.index_count = mesh.index_count, d.first_vertex = mesh.first_vertex;
            d.lod_count = sh.lod_count, d.meshlet = sh.encoded;
            d.own_lod = !sh.encoded && &mesh >= sh.meshes.data() && &mesh < sh.meshes.data() + sh.meshes.size() ? (int)(&mesh - sh.meshes.data()) : -1;
            d.index_type = mesh.index_format == 1 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
            // (the shape's LOD meshes for the instance LOD choice: all of them, or none when one is not u16 / u32 triangles
            // inside the file)
            if (use_mesh == &mesh0) {
                for (const Mesh& lm : sh.encoded ? decoded[si].lods : sh.meshes) {
                    if (lm.primitive != 3 || lm.index_format < 1 || lm.index_format > 2 || !out_of_range(lm).empty()) {
                        d.lods.clear();
                        break;
                    }
                    d.lods.push_back({lm.index_off, lm.index_count, lm.first_vertex, lm.index_format == 1 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32});
                }
            }

            // (the material block, by the shading model's reflection)
            if (const int bi = d.model->block_index("gsys_material"); bi >= 0) d.material = material_block(d.model->blocks[bi], mat);
            // (the alpha test's reference: render info gsys_alpha_test_value into gsys_alpha_test_ref_value (+0x1b0), which
            // the zprepass program compares the texel's alpha with (moss: 0.5, gequal; the block's default is 0, which kept
            // every texel and drew the moss as solid triangles). For every material (C: Kokiri's blockdump, all 162
            // distinct game material blocks hold 0.5 there, and the 813 zoo draws matched to one of them by the other
            // words agree; the render info is 0.5 in the materials read. Most materials already had 0.5 from their shader
            // params; those without the param (the Kokiri NPCs' Mt_EyeShadow / Mt_Eye_Outer) had 0)
            {
                if (const int bi = d.model->block_index("gsys_material"); bi >= 0)
                    if (auto ri = mat.render_infos.find("gsys_alpha_test_value"); ri != mat.render_infos.end() && !ri->second.f.empty())
                        for (const BlockMember& bm : d.model->blocks[bi].members)
                            if (bm.name == "gsys_alpha_test_ref_value" && bm.offset >= 0 && (size_t)bm.offset + 4 <= d.material.size())
                                std::memcpy(d.material.data() + bm.offset, &ri->second.f[0], 4);
            }

            // (diagnostics: _u0's range as decoded, and through ns_tex_mtx0 as the material block holds it)
            if (const VertexFetch& u0 = d.fetch[8]; primary && u0.present && vb.vertex_count) {
                float lo[2] = {1e30f, 1e30f}, hi[2] = {-1e30f, -1e30f}, tlo[2] = {1e30f, 1e30f}, thi[2] = {-1e30f, -1e30f};
                float mtx[6] = {1, 0, 0, 1, 0, 0};
                if (const int bi = d.model->block_index("gsys_material"); bi >= 0)
                    for (const BlockMember& bm : d.model->blocks[bi].members)
                        if (bm.name == "ns_tex_mtx0" && bm.offset >= 0 && (size_t)bm.offset + 24 <= d.material.size())
                            std::memcpy(mtx, d.material.data() + bm.offset, 24);
                bool ok = true;
                for (uint32_t v = 0; v < vb.vertex_count && ok; v++) {
                    const uint8_t* at = bytes_.data() + u0.data_off + (uint64_t)v * u0.stride + u0.offset;
                    float uv[2];
                    ok = uv_of(at, u0, uv);
                    const float t[2] = {mtx[0] * uv[0] + mtx[2] * uv[1] + mtx[4], mtx[1] * uv[0] + mtx[3] * uv[1] + mtx[5]};
                    for (int k = 0; k < 2; k++)
                        lo[k] = std::min(lo[k], uv[k]), hi[k] = std::max(hi[k], uv[k]), tlo[k] = std::min(tlo[k], t[k]), thi[k] = std::max(thi[k], t[k]);
                }
                char line[200];
                if (ok)
                    std::snprintf(line, sizeof line, "shape %s: _u0 u %.3f..%.3f v %.3f..%.3f; through ns_tex_mtx0 u %.3f..%.3f v %.3f..%.3f", sh.name.c_str(),
                                  lo[0], hi[0], lo[1], hi[1], tlo[0], thi[0], tlo[1], thi[1]);
                else
                    std::snprintf(line, sizeof line, "shape %s: _u0 in a format the diagnostic does not decode", sh.name.c_str());
                st.notes.push_back(line);
            }
            // (textures: a material sampler's through the material's assign; a system one's from the scene)
            t0 = clk::now();
            d.sampler_image.assign(d.model->samplers.size(), -1);
            d.sampler_neutral.assign(d.model->samplers.size(), -1);
            d.sampler_id.assign(d.model->samplers.size(), 0);
            d.sampler_slot.assign(d.model->samplers.size(), -1);
            d.sampler_desc.assign(d.model->samplers.size(), std::string());
            for (size_t s = 0; s < d.model->samplers.size(); s++) {
                bool used = false;
                for (int32_t l : d.info.samplers[s]) used |= l >= 0;
                if (!used) continue;
                const std::string& sname = d.model->samplers[s];
                auto it = mat.sampler_assign.find(sname);
                if (it == mat.sampler_assign.end()) {
                    d.sampler_neutral[s] = 0;   // (a system sampler: SceneInputs::system_texture at the draw)
                    continue;
                }
                if (flat_normals && sname.rfind("_n", 0) == 0) {
                    d.sampler_neutral[s] = 1 + (int)Neutral::FlatNormal;
                    continue;
                }
                int idx = -1;
                for (size_t k = 0; k < mat.samplers.size(); k++)
                    if (mat.samplers[k] == it->second) idx = (int)k;
                if (idx < 0 || (size_t)idx >= mat.textures.size()) {
                    fail("sampler with no texture: " + sname);
                    continue;
                }
                d.sampler_image[s] = texture(assets, mat.textures[idx], st);
                d.sampler_slot[s] = (int16_t)idx;
                // (a texture the zoo has not got: the engine's Gray2D, which a name in neither Tex nor UnifyTex most likely
                // resolves to (I: g3d_res_bind_textures f_80380230 -> texres_request_retry_dummy f_831ded30; which branch a
                // model load takes ([bindarg+0x1d]) is untraced, STOPGAP(missing-texture)); also for one the zoo could not upload)
                if (d.sampler_image[s] < 0) d.sampler_neutral[s] = 1 + (int)Neutral::Gray;
                if ((size_t)idx < mat.sampler_recs.size()) {
                    const VkSamplerCreateInfo sci = sampler_of(mat.sampler_recs[idx], dev);
                    d.sampler_id[s] = std::max(0, pool.add_sampler(sci));
                    static const char* const kWrap[] = {"repeat", "mirror", "clamp", "border", "mirror-clamp"};
                    char line[200];
                    std::snprintf(line, sizeof line, "sampler %s (%s): wrap %s/%s/%s, filter %#x, lod %.0f..%.0f bias %.1f, aniso %u", sname.c_str(),
                                  mat.textures[idx].c_str(), kWrap[sci.addressModeU], kWrap[sci.addressModeV], kWrap[sci.addressModeW],
                                  mat.sampler_recs[idx].filter, sci.minLod, sci.maxLod, sci.mipLodBias, mat.sampler_recs[idx].max_aniso);
                    st.notes.push_back(line);
                    std::string tdesc = "-";
                    for (const Tex& t : textures_)
                        if (t.name == mat.textures[idx]) tdesc = t.desc.empty() ? "missing" : t.desc;
                    std::snprintf(line, sizeof line, "%s %s wrap %u/%u/%u mag %u min %u mip %u lod %.2f..%.2f bias %.2f aniso %u", mat.textures[idx].c_str(),
                                  tdesc.c_str(), (unsigned)sci.addressModeU, (unsigned)sci.addressModeV, (unsigned)sci.addressModeW, (unsigned)sci.magFilter,
                                  (unsigned)sci.minFilter, (unsigned)sci.mipmapMode, sci.minLod, sci.maxLod, sci.mipLodBias,
                                  (unsigned)(sci.anisotropyEnable ? sci.maxAnisotropy : 1));
                    d.sampler_desc[s] = line;
                }
            }
            st.textures_ms += ms_since(t0);

            // (fixed-function state from the render infos, as model_render_state_from_render_info parses them)
            const std::string face = mat.info_string("gsys_render_state_display_face");
            d.cull = face == "both" ? VK_CULL_MODE_NONE : face == "back" ? VK_CULL_MODE_FRONT_BIT : face == "none" ? VK_CULL_MODE_FRONT_AND_BACK
                                                                                                              : VK_CULL_MODE_BACK_BIT;
            d.depth_test = mat.info_string("gsys_depth_test_enable") != "false";
            d.depth_write = mat.info_string("gsys_depth_test_write") != "false";
            d.depth_op = compare_of(mat.info_string("gsys_depth_test_func"));
            // (translucent: the blend from the render infos, gsys_color_blend_*; blend mode "none" draws unblended)
            d.translucent = mat.info_string("gsys_render_state_mode") == "translucent";
            if (d.translucent && mat.info_string("gsys_render_state_blend_mode") != "none") {
                d.blend = VK_TRUE;
                d.blend_eq = {blend_factor(mat.info_string("gsys_color_blend_rgb_src_func"), VK_BLEND_FACTOR_SRC_ALPHA),
                              blend_factor(mat.info_string("gsys_color_blend_rgb_dst_func"), VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA),
                              blend_op(mat.info_string("gsys_color_blend_rgb_op")),
                              blend_factor(mat.info_string("gsys_color_blend_alpha_src_func"), VK_BLEND_FACTOR_ONE),
                              blend_factor(mat.info_string("gsys_color_blend_alpha_dst_func"), VK_BLEND_FACTOR_ZERO),
                              blend_op(mat.info_string("gsys_color_blend_alpha_op"))};
            }
            if (have_box)
                for (int k = 0; k < 3; k++) d.center[k] = (shape_lo[k] + shape_hi[k]) / 2;
            std::copy(sh.sphere, sh.sphere + 4, d.sphere);
            if (d.translucent) {
                char tl[256];
                std::snprintf(tl, sizeof tl, "shape %s: translucent, blend %s (%s %s %s / %s %s %s), depth test %d write %d func %s", sh.name.c_str(),
                              mat.info_string("gsys_render_state_blend_mode").c_str(), mat.info_string("gsys_color_blend_rgb_src_func").c_str(),
                              mat.info_string("gsys_color_blend_rgb_op").c_str(), mat.info_string("gsys_color_blend_rgb_dst_func").c_str(),
                              mat.info_string("gsys_color_blend_alpha_src_func").c_str(), mat.info_string("gsys_color_blend_alpha_op").c_str(),
                              mat.info_string("gsys_color_blend_alpha_dst_func").c_str(), d.depth_test, d.depth_write,
                              mat.info_string("gsys_depth_test_func").c_str());
                st.notes.push_back(tl);
            }
            char line[160];
            std::snprintf(line, sizeof line, "shape %s: %s program %u, stages %016llx / %016llx", sh.name.c_str(), d.model->name.c_str(), d.program,
                          (unsigned long long)(d.prog->mesh ? d.prog->ms.key : d.prog->vs.key), (unsigned long long)d.prog->fs.key);
            st.notes.push_back(line);
            return true;
        };
        if (water_kind) {   // (its geometry (the position stream, location 0 _p0), world and indices; not in the model's box)
            Draw w;
            if (!build(slot, false, w)) { skip("water volume: geometry not built"); continue; }
            w.water_volume = water_kind;
            water_draws.push_back(std::move(w));
            skip("water volume: drawn by the water-volume pass only");
            continue;
        }
        Draw d;
        if (!build(slot, true, d)) continue;
        auto starts_1 = [&](const char* k) { const std::string v = mat.info_string(k); return !v.empty() && v[0] == '1'; };
        // (the env cube's draw: a material in the cube key job's lists, gsys_cube_map or
        // gsys_cube_map_only starting with '1' (model_render_state_from_render_info 0x80451d60's bits 4 / 5), drawn with
        // its cubemap slot program. Its depth state is the render job's for a drawable without a prepass draw (the cube
        // pass has none): LEQUAL, written (render_job_record, below); a translucent one keeps its render infos')
        if (slot == SLOT_MATERIAL && (starts_1("gsys_cube_map") || starts_1("gsys_cube_map_only"))) {
            Draw c;
            // (its LOD: min(mgr+0xa, the LOD count - 1) (cull_cpu_shapes 0x8009fc84..0x8009fcbc, the job entry's +0xe bits
            // 6..9), mgr+0xa = 0x10 (texdata_model_procedural 0x80ddabe4): the last. The count is the cull item's +0x17,
            // taken as the shape's mesh count (I); a meshlet shape's decoded LODs)
            const Mesh* lod_mesh = sh.encoded ? &decoded[si].lods[std::min<size_t>(16, decoded[si].lods.size() - 1)]
                                              : &sh.meshes[std::min<size_t>(16, sh.meshes.size() - 1)];
            if (lod_mesh->primitive == 3 && lod_mesh->index_format >= 1 && lod_mesh->index_format <= 2) use_mesh = lod_mesh;
            const bool built = build(SLOT_CUBEMAP, false, c);
            use_mesh = &mesh0;
            if (built) {
                if (!c.translucent) c.depth_test = true, c.depth_write = true, c.depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
                cube_draws.push_back(std::move(c));
            }
        }
        // (gsys_*_only render infos: a shape for one pass only. dynamic_depth_shadow_only: the sun cascades only (Draw::
        // shadow_only); static_depth_shadow_only: the static maps only (Draw::static_only); cube_map_only: the env cube's
        // draw only (above))
        if (slot == SLOT_MATERIAL && mat.info_string("gsys_cube_map_only") == "1") {
            skip("cube-map only (gsys_cube_map_only): the env cube's draw only");
            continue;
        }
        d.static_only = slot == SLOT_MATERIAL && mat.info_string("gsys_static_depth_shadow_only") == "1";
        d.static_caster = d.static_only || (slot == SLOT_MATERIAL && mat.info_string("gsys_dynamic_depth_shadow") == "1");
        d.shadow_only = d.static_only || (slot == SLOT_MATERIAL && mat.info_string("gsys_dynamic_depth_shadow_only") == "1");
        // (the cascades (C by the code): model_render_state_from_render_info (0x80451d60) sets render-state bit 0
        // when gsys_dynamic_depth_shadow starts with '1', bit 1 for _only, and clears them when the info is absent;
        // f_80518380 copies them into the shape's flags, and f_8051f560 marks the shape a cascade caster (0x20) only with
        // one of them set. static_only: f_805134c0 clears both bits when the static depth shadow is on (0x80514aec))
        d.cascade_caster = !d.static_only && (slot != SLOT_MATERIAL || starts_1("gsys_dynamic_depth_shadow") ||
                                              starts_1("gsys_dynamic_depth_shadow_only"));
        // (the depth passes' draws of an opaque shape: the material's zprepass / depthshadow programs (pass slots; each falls back to zonly))
        if (!d.translucent)
            for (size_t k = 0; k < depth_slots.size() && k < 2; k++) {
                Draw z;
                if (!build(depth_slots[k], false, z)) continue;
                d.depth[k] = (int)depth_draws.size();
                depth_draws.push_back(std::move(z));
            }
        if (d.shadow_only) {   // (no prepass draw; the cascades' draw only)
            d.depth[0] = depth_slots.size() >= 1 && depth_slots[0] == SLOT_DEPTHSHADOW ? d.depth[0] : -1;
            if (depth_slots.size() < 2 || d.depth[1] < 0) {
                skip(d.static_only ? "static shadow only (gsys_static_depth_shadow_only), shadows off"
                                   : "dynamic shadow only (gsys_dynamic_depth_shadow_only), shadows off");
                continue;
            }
        }
        // (the colour draw's depth state of an opaque or mask material: the render job's, not the render infos'. The job
        // (render_job_record 0x80084de0, its depth block 0x80086054-0x800860f8; the gated draws' the same in
        // draw_occlusion_gated 0x8008d640, 0x8008d6f8 and 0x8008ea28-0x8008eaf0) tests with LEQUAL and writes; a drawable
        // whose pass mask (+8) meets the pass key's equal mask (key +0x4c into ctx +0x68, 0x80085b84) and whose +0xe bit 10
        // is clear is or-ed 0xffffff80 (0x8008703c): EQUAL, no write. draw_material_bind (0x8008fc00) changes the depth
        // state only for modes translucent and custom. So a draw that has a prepass draw tests EQUAL against the prepass's
        // depth (the colour pass keeps it, renderer.cpp) without writing; one without tests LEQUAL and writes. The alpha
        // test is the prepass program's KILL only (the game never calls nvnColorStateSetAlphaTest; the colour program has
        // no discard). Verified by the s28 capture of sample_dekutree (dop in the drawlog): every alpha-tested, terrain
        // and moss colour draw dt 1 dw 0 EQUAL. Not traced: which pass bits key +0x4c holds and which drawables set +0xe
        // bit 10 (the capture's seven LEQUAL dw 1 colour draws))
        if (slot == SLOT_MATERIAL && !d.translucent && !d.shadow_only && mat.info_string("gsys_render_state_mode") != "custom") {
            d.depth_test = true;
            if (!depth_slots.empty() && depth_slots[0] == SLOT_ZPREPASS && d.depth[0] >= 0) d.depth_write = false, d.depth_op = VK_COMPARE_OP_EQUAL;
            else d.depth_write = true, d.depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
        }
        // (the depth passes' draws: no colour target, so the job's func is LESS (ctx +0x70's colour word 0: 0x800860c8,
        // 0x800871a4; the capture's prepass draws: dop LESS, dw 1. The cascades' func is not in that capture: their draws keep the
        // render infos'))
        if (!depth_slots.empty() && depth_slots[0] == SLOT_ZPREPASS && d.depth[0] >= 0) depth_draws[d.depth[0]].depth_op = VK_COMPARE_OP_LESS, depth_draws[d.depth[0]].depth_write = true;
        draws.push_back(std::move(d));
        st.draws++;
    }
    // (the LOD count b[mu+0x17]: model_unit_init 0x8051cd58..0x8051cdac takes max(1, b[SR+0x69c]) over the model's shape
    // entries (SR = [FSHP+0x48], Shape::lod_count) and stores it through vfunc +0x250 (0x8051d520, strb w1, [x0, #0x17]);
    // a shape drawn at a LOD at or past its own count draws nothing (draw_occlusion_gated_b's drawers, 0x800959cc))
    lod_count = 1;
    for (const Shape& sh : m.shapes) lod_count = std::max(lod_count, (uint32_t)sh.lod_count);
    // (the LOD words from the user data and the materials; see GpuModel::LodWords)
    for (const UserData& u : m.user_data) {
        const uint32_t w0 = u.words.empty() ? 0 : u.words[0];
        if (u.name == "has_only_cube_map_lod") lod_words.only_cube_map = true;
        else if (u.name == "disable_deviation") lod_words.disable_deviation = w0 != 0;
        else if (u.name == "lod_max_deviation") {
            const size_t k = u.count < 1 ? 0 : std::min<size_t>({(size_t)u.count, u.words.size(), 15});
            if (k) std::memcpy(lod_words.max_deviation, u.words.data(), 4 * k);
        }
        else if (u.name == "lod_ignore_low_resolutions_for_handheld") lod_words.ignore_low_res_handheld = w0 != 0;
        else if (u.name == "lod_ignore_fovy_scale_timeline") lod_words.ignore_fovy_timeline = w0 != 0;
    }
    for (const Material& mt : m.materials) {
        auto it = mt.options.find("o_water_volume");
        if (it != mt.options.end() && it->second == "1") lod_words.water_volume = true;
    }
    return true;
}

void GpuModel::adopt(Device& dev, Pool& pool, Buffer buffer, std::vector<std::pair<int, Image>> images) {
    dev_ = &dev, pool_ = &pool;
    data = buffer;
    for (auto& [id, im] : images) {
        Tex t;
        t.id = id, t.image = im;
        textures_.push_back(t);
    }
}

void GpuModel::unload() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    for (Tex& t : textures_) {
        if (!t.stored.empty()) {
            textures->release(t.stored);
            continue;
        }
        if (t.id < 0) continue;
        pool_->remove_image(t.id);
        dev_->free_image(t.image);
    }
    textures_.clear();
    draws.clear();
    depth_draws.clear();
    cube_draws.clear();
    water_draws.clear();
    points.clear();
    dev_->free_buffer(data);
    res_ = Bfres();
    bytes_ = std::vector<uint8_t>();
    dev_ = nullptr;
}

}  // namespace hr

namespace hr {

bool GpuModel::shape_rec(uint32_t shape, const float* place, float out[4]) const {
    if (res_.models.empty() || shape >= res_.models[0].shapes.size()) return false;
    M34 p;
    if (place) std::copy(place, place + 12, p.begin());
    Sphere5 s;
    if (!hr::shape_rec(res_.models[0].shapes[shape], bone_world_, place ? &p : nullptr, s)) return false;
    for (int k = 0; k < 3; k++) out[k] = s.c[k];
    out[3] = s.r;
    return true;
}

bool GpuModel::placed_sphere(const float* place, float out[4]) const {
    if (res_.models.empty()) return false;
    M34 p;
    std::copy(place, place + 12, p.begin());
    Sphere5 acc{};
    bool have = false;
    for (const Shape& sh : res_.models[0].shapes) {
        Sphere5 s;
        if (!hr::shape_rec(sh, bone_world_, &p, s)) continue;
        if (!have) acc = s, have = true;
        else sphere_union(acc, s);
    }
    if (!have) return false;
    for (int k = 0; k < 3; k++) out[k] = acc.c[k];
    out[3] = acc.r;
    return true;
}

bool instance_world_sphere(const float model_sphere[4], const float rows[12], const float scale[3], float out[4]) {
    if (!(model_sphere[3] >= 0)) return false;
    // (model_world_matrix_set_full 0x80828194..0x80828234: the rows' 3x3 part scaled by column, m[r][c] = rows[r][c] x
    // scale[c], the translation as it is; 0x80828270..0x808282b8: t + fmadd(m2, cz, fmadd(m0, cx, m1 · cy)))
    const float sx = scale[0], sy = scale[1], sz = scale[2];
    for (int r = 0; r < 3; r++) {
        const float m0 = rows[4 * r] * sx, m1 = rows[4 * r + 1] * sy, m2 = rows[4 * r + 2] * sz;
        out[r] = rows[4 * r + 3] + std::fma(m2, model_sphere[2], std::fma(m0, model_sphere[0], m1 * model_sphere[1]));
    }
    // (0x808282bc..0x808282dc: the largest of sx, sy, sz by the code's selects)
    const float m = sx <= sy ? (sy <= sz ? sz : sy) : (sx <= sz ? sz : sx);
    out[3] = model_sphere[3] * m;
    return true;
}

}  // namespace hr
