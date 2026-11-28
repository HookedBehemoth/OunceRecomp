// The terrain (terrain.h).
#include "terrain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

#include "bfres.h"
#include "model.h"
#include "romfs.h"
#include "select.h"
#include "port/terrain/shape_lookup.h"
#include "port/terrain/grid_mesh.h"
#include "port/terrain/normalmap_draw.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"

namespace hr {

namespace {

constexpr uint32_t kTile = 260;       // (the tile textures' size: 256 + a border of 2 each side)
// (r[4], the leaf size: tera_view_set_size 0x80a3a2d0 is called with 16 (0x80a39d3c) and tera_scene_view_setup 0x80a39c40
// sets the Ground stage's again (0x80a39d98); tera_ground_node_test 0x807fb000 makes a node of a smaller size a leaf
// (0x807fbc0c..0x807fbc18))
constexpr float kLeafBelow = 16.0f;
// (view +0x10, the cull distance: 40000 from tera_view_init 0x80a39ff0, copied by the setup; a node farther is culled
// (0x807fbcf0..0x807fbd04))
constexpr float kCullFar = 40000.0f;
constexpr uint32_t kUser0 = 5024, kUser1 = 320;

// (the kinds in gsys_user1's row order 0x60 + 16 k)
enum { kHeight, kNormal, kMaterial, kBakeAo, kBakeGi, kCustom, kKinds };
constexpr uint32_t kKindId[kKinds] = {0x0000, 0x0100, 0x2000, 0x5100, 0x5200, 0x5300};
const char* const kKindName[kKinds] = {"height", "normal", "material", "bake_ao", "bake_gi", "custom"};

struct AreaFile {
    uint32_t kind = 0;
    float lo = 0, hi = 0;
};
struct Area {
    std::string name;
    float x = 0, z = 0, size = 0;   // (world metres: centre with the scene's offset, side)
    std::vector<AreaFile> files;
    const AreaFile* file(uint32_t kind) const {
        for (const AreaFile& f : files)
            if (f.kind == kind) return &f;
        return nullptr;
    }
};
struct Material {
    uint32_t index = 0;
    float u = 1, v = 1;
};
struct Tscb {
    float world_scale = 0, max_height = 0, root_size = 0;
    std::vector<Material> materials;
    std::vector<Area> areas;
};

/// The .tscb: offsets are self-relative u32; every read bounds-checked
bool parse_tscb(const std::vector<uint8_t>& b, const float offset[3], Tscb& t, std::string& error) {
    auto ok = [&](uint64_t o, uint64_t n) { return o + n <= b.size(); };
    auto u32 = [&](uint64_t o) {
        uint32_t v = 0;
        if (ok(o, 4)) std::memcpy(&v, b.data() + o, 4);
        return v;
    };
    auto f32 = [&](uint64_t o) {
        float v = 0;
        if (ok(o, 4)) std::memcpy(&v, b.data() + o, 4);
        return v;
    };
    auto rel = [&](uint64_t o) { return o + u32(o); };
    auto str = [&](uint64_t o) {
        std::string s;
        while (ok(o, 1) && b[o] && s.size() < 256) s += (char)b[o++];
        return s;
    };
    if (b.size() < 0x80 || std::memcmp(b.data(), "TSCB", 4)) return error = "not a TSCB file", false;
    t.world_scale = f32(0x10), t.max_height = f32(0x14), t.root_size = f32(0x58);
    const uint32_t nmat = u32(0x34), narea = u32(0x38);
    if (!(t.world_scale > 0) || !(t.root_size > 0) || nmat > 4096 || narea > 65536) return error = "a TSCB header out of range", false;
    const uint64_t mb = rel(0x74), ab = rel(0x78);
    if (!ok(mb, 4ull * nmat) || !ok(ab, 4ull * narea)) return error = "TSCB tables past the file", false;
    for (uint32_t i = 0; i < nmat; i++) {
        const uint64_t p = rel(mb + 4 * i);
        if (!ok(p, 0x40)) return error = "a TSCB material past the file", false;
        t.materials.push_back({u32(p), f32(p + 0x10), f32(p + 0x14)});
    }
    for (uint32_t i = 0; i < narea; i++) {
        const uint64_t p = rel(ab + 4 * i);
        if (!ok(p, 0x68)) return error = "a TSCB area past the file", false;
        Area a;
        a.x = f32(p) * t.world_scale + offset[0], a.z = f32(p + 4) * t.world_scale + offset[2], a.size = f32(p + 8) * t.world_scale;
        a.name = str(rel(p + 0x60));
        const uint32_t nf = u32(p + 0x20);
        if (nf > 16 || !ok(p + 0x68, 4ull * nf)) return error = "a TSCB area's files out of range", false;
        for (uint32_t k = 0; k < nf; k++) {
            const uint64_t q = rel(p + 0x68 + 4 * k);
            if (!ok(q, 0x28)) return error = "a TSCB file record past the file", false;
            a.files.push_back({u32(q), f32(q + 0x20), f32(q + 0x24)});
        }
        t.areas.push_back(std::move(a));
    }
    return true;
}

/// A TARB tile's GPU part made linear (C: byte-exact against the captures' textures): layers x rows of wb bytes
bool tile_texels(const Romfs& romfs, const std::string& rel, uint32_t bpb, uint32_t blk, uint32_t bh, uint32_t layers, std::vector<uint8_t>& out,
                 std::string& why) {
    std::vector<uint8_t> raw, d;
    if (!romfs.read(rel, raw, &why)) return false;
    if (raw.size() < 0x14 || std::memcmp(raw.data(), "TARB", 4)) return why = rel + ": not a TARB file", false;
    uint16_t hs;
    uint32_t csize;
    std::memcpy(&hs, raw.data() + 10, 2), std::memcpy(&csize, raw.data() + 16, 4);
    if (hs < 0x14 || (uint64_t)hs + csize > raw.size() || !romfs.decompress(raw.data() + hs, csize, d)) return why = rel + ": TARB not decompressed", false;
    if (d.size() < 0x34) return why = rel + ": TARB too short", false;
    uint32_t off, size;
    std::memcpy(&off, d.data() + 0x2c, 4), std::memcpy(&size, d.data() + 0x30, 4);
    const uint64_t at = 0x2cull + off;
    if (at + size > d.size()) return why = rel + ": the GPU part past the tile", false;
    const uint32_t wb = (kTile + blk - 1) / blk * bpb, rows = (kTile + blk - 1) / blk, gw = (wb + 63) / 64;
    const uint64_t layer = (uint64_t)gw * 512 * bh * ((rows + 8 * bh - 1) / (8 * bh));
    if (layer * layers > size) return why = rel + ": the GPU part is smaller than its layers", false;
    out.assign((size_t)wb * rows * layers, 0);
    const uint8_t* src = d.data() + at;
    for (uint32_t l = 0; l < layers; l++)
        for (uint32_t y = 0; y < rows; y++)
            for (uint32_t x = 0; x < wb; x += 16) {
                const uint64_t gob = ((x % 64) / 32) * 256 + ((y % 8) / 4) * 128 + ((x % 32) / 16) * 64 + ((y % 4) / 2) * 32 + (y % 2) * 16;
                const uint64_t o = l * layer + ((y / (8 * bh)) * gw + x / 64) * (512ull * bh) + ((y % (8 * bh)) / 8) * 512 + gob;
                std::memcpy(out.data() + ((size_t)l * rows + y) * wb + x, src + o, std::min<uint32_t>(16, wb - x));
            }
    return true;
}

/// An image of the given texels (mip-major, the layers of a mip together) in the pools; -1: not made
int upload(Device& dev, Pool& pool, VkFormat format, uint32_t layers, uint32_t mips, const std::vector<uint8_t>& bytes, Image& image) {
    const uint32_t bw = format == VK_FORMAT_BC5_UNORM_BLOCK || format == VK_FORMAT_BC6H_SFLOAT_BLOCK ? 4 : 1;
    const uint32_t bs = bw == 4 ? 16 : format == VK_FORMAT_R8G8_UNORM ? 2 : 4;
    std::vector<VkBufferImageCopy> c;
    uint64_t at = 0;
    for (uint32_t m = 0; m < mips; m++) {
        const uint32_t w = std::max(1u, kTile >> m);
        VkBufferImageCopy x{};
        x.bufferOffset = at;
        x.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, layers};
        x.imageExtent = {w, w, 1};
        c.push_back(x);
        at += (uint64_t)((w + bw - 1) / bw) * ((w + bw - 1) / bw) * bs * layers;
    }
    if (at != bytes.size()) return -1;   // (every copy inside the staging buffer: the sizes must agree)
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = format, ci.extent = {kTile, kTile, 1}, ci.mipLevels = mips, ci.arrayLayers = layers;
    ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    Buffer staging;
    if (!dev.make_image(ci, image)) return -1;
    if (!dev.make_buffer(bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return dev.free_image(image), -1;
    std::memcpy(staging.map, bytes.data(), bytes.size());
    dev.run([&](VkCommandBuffer cb) {
        VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = image.image, b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cb, &di);
        vkCmdCopyBufferToImage(cb, staging.buffer, image.image, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)c.size(), c.data());
        b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        vkCmdPipelineBarrier2(cb, &di);
    });
    dev.free_buffer(staging);
    const int id = pool.add_image(image.image, format, layers, mips, VkComponentMapping{}, false);
    if (id < 0) dev.free_image(image);
    return id;
}

// STOPGAP(terrain-material): the material block c5 of the colour programs is not found in the files. These
// are the words that differ from the archive's gsys_material defaults, the same in sample_dekutree, sample_kokiri_day,
// sample_hyrulefield_child and sample_kakariko_child: LOD 0 (c03eaa16b910a708) and LOD 1 (f4abe021f98f0e43)
struct Word {
    uint32_t off, value;
};
constexpr Word kMaterialLod0[] = {{0x060, 0x3a83126f}, {0x06c, 0x3a83126f}, {0x074, 0x3f7fbe77}, {0x08c, 0x00000000}, {0x09c, 0x3ed1eb85},
                                  {0x118, 0x00000001}, {0x11c, 0x00000001}, {0x120, 0x00000000}, {0x124, 0x00000000}, {0x128, 0x3e19999a},
                                  {0x130, 0x3d851eb8}, {0x1b0, 0x3f000000}, {0x1f0, 0x3dcccccd}, {0x1fc, 0x3dcccccd}, {0x204, 0x3f666666},
                                  {0x230, 0x00000000}, {0x234, 0x00000000}, {0x238, 0x00000000}, {0x23c, 0x00000000}, {0x2ec, 0x00000004},
                                  {0x368, 0x3d4ccccd}, {0x3a8, 0x00000000}};
constexpr Word kMaterialLod1[] = {{0x060, 0x3a83126f}, {0x06c, 0x3a83126f}, {0x074, 0x3f7fbe77}, {0x08c, 0x00000000}, {0x118, 0x00000001},
                                  {0x11c, 0x00000001}, {0x120, 0x3e8a3d71}, {0x124, 0x3ecccccd}, {0x1b0, 0x3f000000}, {0x1f0, 0x3dcccccd},
                                  {0x1fc, 0x3dcccccd}, {0x204, 0x3f666666}, {0x230, 0x00000000}, {0x234, 0x00000000}, {0x238, 0x00000000},
                                  {0x23c, 0x00000000}, {0x2ec, 0x00000002}, {0x368, 0x3d4ccccd}, {0x3a8, 0x00000000}};

void put(std::vector<uint8_t>& b, uint32_t off, std::initializer_list<float> v) {
    uint32_t o = off;
    for (float f : v) {
        if (o + 4 <= b.size()) std::memcpy(b.data() + o, &f, 4);
        o += 4;
    }
}

}  // namespace

TerrainFrustum terrain_frustum(const float view[12], float fovy, float aspect, float near_, float far_,
                               const float offset[2]) {
    TerrainFrustum F;
    const float t = std::tan(fovy / 2);
    const float T = t * (1 + 2 * offset[1]), B = -t * (1 - 2 * offset[1]);
    const float L = -t * aspect * (1 - 2 * offset[0]), R = t * aspect * (1 + 2 * offset[0]);
    // (view space, looking down -z, depth w = -z: left x >= L w, right x <= R w, bottom y >= B w, top y <= T w,
    // near w >= near, far w <= far; each as an outward normal n_v and d_v)
    const float nv[6][4] = {{-1, 0, -L, 0}, {1, 0, R, 0}, {0, -1, -B, 0}, {0, 1, T, 0}, {0, 0, 1, -near_}, {0, 0, -1, far_}};
    for (int i = 0; i < 6; i++) {
        // (to world: n_w = R^T n_v; with p_v = R p_w + tv, n_v.p_v <= d_v is n_w.p_w <= d_v - n_v.tv)
        float n[3], ntv = 0;
        for (int k = 0; k < 3; k++) n[k] = view[0 + k] * nv[i][0] + view[4 + k] * nv[i][1] + view[8 + k] * nv[i][2];
        for (int r = 0; r < 3; r++) ntv += nv[i][r] * view[4 * r + 3];
        F.planes[i][0] = n[0], F.planes[i][1] = n[1], F.planes[i][2] = n[2], F.planes[i][3] = nv[i][3] - ntv;
    }
    // (the AABB of the 8 corners: (x w, y w, -w) at w = near and far, x in {L, R}, y in {B, T}, to world p_w = R^T (p_v - tv))
    for (int k = 0; k < 3; k++) F.min[k] = 1e30f, F.max[k] = -1e30f;
    for (int c = 0; c < 8; c++) {
        const float w = c & 4 ? far_ : near_;
        const float pv[3] = {(c & 1 ? R : L) * w - view[3], (c & 2 ? T : B) * w - view[7], -w - view[11]};
        for (int k = 0; k < 3; k++) {
            const float p = view[0 + k] * pv[0] + view[4 + k] * pv[1] + view[8 + k] * pv[2];
            F.min[k] = std::min(F.min[k], p), F.max[k] = std::max(F.max[k], p);
        }
    }
    return F;
}

namespace {

/// tera_normalmap_pass's hooks on the CPU: the n x n heights in, the RG8 map with its mips out (no temporary target:
/// hr's output takes the draw directly)
struct NormalmapCpu final : port::terrain::TeraNormalmapPassHooks {
    const float* h = nullptr;
    uint32_t in_w = 0, out_w = 0, levels = 1;
    float blocks[6][4] = {};
    std::vector<uint8_t> out;   // (level 0, then each mip, tightly packed)

    static uint8_t q(float v) { return (uint8_t)std::lround(std::clamp(v, 0.0f, 1.0f) * 255); }
    void* alloc_target(const port::terrain::TeraNormalmapTargetDesc&) override { return &out; }
    void set_target(void*) override {}
    void bind_program() override {}
    void bind_input(const void*) override {}
    void update_block(uint32_t block, int32_t, const float v[4]) override { std::memcpy(blocks[block], v, 16); }
    // gen_normalmap: the VS's uv = uv r + (1 - r) / 2 (block 1); the FS (4a0bcdc7f43821ff): four LOD 0 texels at offsets
    // (0,0), (1,0), (0,1), (1,1) (x channel, clamped at the edge), dx = (h00 - h10) + (h01 - h11), dy = (h00 - h01) +
    // (h10 - h11), rg = normalize(dx, dy, 2 z) 0.5 + 0.5 with z = cTextureInfo.z (block 4 word 2)
    void draw_quad() override {
        const float z2 = blocks[4][2] + blocks[4][2];
        out.assign((size_t)out_w * out_w * 2, 0);
        for (uint32_t y = 0; y < out_w; y++)
            for (uint32_t x = 0; x < out_w; x++) {
                const float u = ((x + 0.5f) / out_w) * blocks[1][0] + blocks[1][2];
                const float v = ((y + 0.5f) / out_w) * blocks[1][1] + blocks[1][3];
                const uint32_t tx = std::min((uint32_t)std::max(0.0f, std::floor(u * in_w)), in_w - 1);
                const uint32_t ty = std::min((uint32_t)std::max(0.0f, std::floor(v * in_w)), in_w - 1);
                const uint32_t x1 = std::min(tx + 1, in_w - 1), y1 = std::min(ty + 1, in_w - 1);
                const float h00 = h[ty * in_w + tx], h10 = h[ty * in_w + x1], h01 = h[y1 * in_w + tx], h11 = h[y1 * in_w + x1];
                const float dx = (h00 - h10) + (h01 - h11), dy = (h00 - h01) + (h10 - h11);
                const float l = std::sqrt(dx * dx + dy * dy + z2 * z2);
                out[2 * ((size_t)y * out_w + x)] = q(dx / l * 0.5f + 0.5f);
                out[2 * ((size_t)y * out_w + x) + 1] = q(dy / l * 0.5f + 0.5f);
            }
    }
    void unbind() override {}
    void barrier(uint32_t) override {}
    // f_809f13a0: level l drawn from level l - 1 (tera_mip_levels; type 1) by f_809f1bf0: one textureLod of level l - 1
    // at the destination texel's centre (mag LINEAR, min LINEAR_MIPMAP_LINEAR, LOD clamped to [l - 1, l - 1],
    // CLAMP_TO_EDGE), here on the CPU (as unorm; only the GPU's fixed-point bilinear weights differ)
    void build_mips(void*) override {
        std::vector<port::terrain::TeraMipLevel> lv(levels);
        const uint32_t nl = port::terrain::tera_mip_levels((uint16_t)out_w, (uint16_t)out_w, 1, (uint8_t)levels, 1, lv.data());
        size_t prev_at = 0;
        uint32_t pw = out_w;
        for (uint32_t m = 0; m < nl; m++) {
            const uint32_t w = lv[m].width;
            const size_t at = out.size();
            out.resize(at + (size_t)w * w * 2);
            auto texel = [&](int x, int y, int c) {
                x = std::clamp(x, 0, (int)pw - 1), y = std::clamp(y, 0, (int)pw - 1);
                return out[prev_at + 2 * ((size_t)y * pw + x) + c] / 255.0f;
            };
            for (uint32_t y = 0; y < w; y++)
                for (uint32_t x = 0; x < w; x++) {
                    const float sx = (x + 0.5f) * pw / w - 0.5f, sy = (y + 0.5f) * pw / w - 0.5f;
                    const int ix = (int)std::floor(sx), iy = (int)std::floor(sy);
                    const float fx = sx - ix, fy = sy - iy;
                    for (int c = 0; c < 2; c++) {
                        const float v = (texel(ix, iy, c) * (1 - fx) + texel(ix + 1, iy, c) * fx) * (1 - fy) +
                                        (texel(ix, iy + 1, c) * (1 - fx) + texel(ix + 1, iy + 1, c) * fx) * fy;
                        out[at + 2 * ((size_t)y * w + x) + c] = q(v);
                    }
                }
            prev_at = at, pw = w;
        }
    }
    void copy_target(void*, void*) override {}
    void free_target(void*) override {}
};

}  // namespace

std::vector<uint8_t> terrain_normal_map(const float* h, uint32_t n, uint32_t mips) {
    // (tera_normalmap_draw 0x809f1e80 as ported (tera_normalmap_pass): the input the n x n heights, the output the n x n
    // map with `mips` levels, drawn into directly (format byte 0), the mips built (b[G+0xaa8] bit 0 clear). gen_normalmap
    // binds all six blocks (slot words 0x10 k).
    // s = 8.0: tera_scene_game_setup f_82ee2d80 writes it to the tera scene's +0x2c (0x82ee379c) and every
    // NormalMapResource type's +8 (tera_scene_load_tscb copies scene +0x2c too); a constant of the game's code)
    NormalmapCpu cpu;
    cpu.h = h, cpu.in_w = n, cpu.out_w = n, cpu.levels = mips;
    static const int32_t kSlotWords[24] = {0, 0, 0, 0, 0x10, 0, 0, 0, 0x20, 0, 0, 0, 0x30, 0, 0, 0, 0x40, 0, 0, 0, 0x50, 0, 0, 0};
    port::terrain::TeraNormalmapPassInput in;
    in.s = 8.0f;
    in.output = &cpu.out, in.output_w = (uint16_t)n, in.output_levels = (uint8_t)mips, in.format_flag = 0;
    in.input = h, in.input_w = (uint16_t)n;
    in.block_count = 6, in.slot_words = kSlotWords;
    in.g_aa8 = 0, in.device_flags = 0;
    port::terrain::tera_normalmap_pass(in, cpu);
    return std::move(cpu.out);
}

struct TerrainTiles::Impl {
    Device* dev = nullptr;
    Pool* pool = nullptr;
    Assets* assets = nullptr;
    std::vector<std::string> bake_variants;
    int alb = -1, cmb = -1, s_repeat = 0, s_clamp = 0, s_gi = 0;
    uint64_t vbase = 0;   // (the vertex stream's offset in the buffer)
    struct Mesh {
        uint32_t first_vertex = 0;   // (the base vertex)
        uint64_t index_off = 0;
        uint32_t count = 0;
    } meshes[6],   // (the view's six meshes, TeraView +0x128)
        cube_meshes[6];   // (pass 7's: [[g_84ca7c50]]+0x1b0, draw_deformable_model 0x80435c6c..0x80435c7c)
    float rec[4] = {0, 0, 0, -1};
    struct Scene {
        TerrainScene sc;
        Tscb t;
        std::vector<uint8_t> u0;
        float rx = 0, rz = 0, W = 0;
        std::map<std::pair<int, int>, int> tex;      // ((area, kind) -> image id, -1: none)
        std::map<int, std::vector<float>> heights;   // (by area: its normal map's source)
    };
    std::vector<Scene> scenes;
    std::vector<std::pair<int, Image>> images;
    std::set<std::string> said;   // (the notes logged once)
    void note(const std::string& n) {
        if (said.insert(n).second) std::fprintf(stderr, "hr: terrain: %s\n", n.c_str());
    }
    /// The deepest area with a file of `kind` containing the square [x0, x0 + s] x [z0, z0 + s]; -1: none
    int area_of(const Scene& S, uint32_t kind, float x0, float z0, float s, float min_size = 0) const {
        int best = -1;
        const float e = 1e-3f;
        for (size_t i = 0; i < S.t.areas.size(); i++) {
            const Area& a = S.t.areas[i];
            if (!a.file(kind) || a.size < min_size - e) continue;
            if (a.x - a.size / 2 <= x0 + e && a.z - a.size / 2 <= z0 + e && x0 + s <= a.x + a.size / 2 + e && z0 + s <= a.z + a.size / 2 + e)
                if (best < 0 || a.size < S.t.areas[best].size) best = (int)i;
        }
        return best;
    }
    /// The image of (area, kind), loaded on first use (as load_terrain's tile textures); -1: none
    int texture(Scene& S, int area, int kind) {
        if (area < 0) return -1;
        auto [it, fresh] = S.tex.try_emplace({area, kind}, -1);
        if (!fresh) return it->second;
        const Area& a = S.t.areas[area];
        const std::string dir = "TerrainArc/" + S.sc.scene + "/" + a.name;
        std::vector<uint8_t> texels;
        std::string why, rel;
        VkFormat fmt = VK_FORMAT_UNDEFINED;
        uint32_t layers = 1, mips = 1;
        bool ok = false;
        switch (kind) {
        case kHeight:
            rel = dir + ".hght", fmt = VK_FORMAT_R32_SFLOAT;
            ok = tile_texels(*assets->romfs, rel, 4, 1, 16, 1, texels, why);
            if (ok) {
                std::vector<float>& h = S.heights[area];
                h.resize((size_t)kTile * kTile);
                std::memcpy(h.data(), texels.data(), h.size() * 4);
            }
            break;
        case kNormal: {
            const int hid = texture(S, area, kHeight);
            auto h = S.heights.find(area);
            if (hid < 0 || h == S.heights.end()) break;
            fmt = VK_FORMAT_R8G8_UNORM, mips = 9;
            texels = terrain_normal_map(h->second.data(), kTile, mips);
            ok = true;
            break;
        }
        case kMaterial:
            rel = dir + ".mate", fmt = VK_FORMAT_R8G8B8A8_UNORM, layers = 2;
            ok = tile_texels(*assets->romfs, rel, 4, 1, 16, 2, texels, why);
            break;
        case kCustom:
            rel = dir + ".custom.extm", fmt = VK_FORMAT_R8G8B8A8_UNORM;
            ok = tile_texels(*assets->romfs, rel, 4, 1, 16, 1, texels, why);
            break;
        case kBakeAo:
        case kBakeGi:
            fmt = kind == kBakeAo ? VK_FORMAT_BC5_UNORM_BLOCK : VK_FORMAT_BC6H_SFLOAT_BLOCK, layers = kind == kBakeAo ? 1 : 6;
            for (const std::string& var : bake_variants) {
                rel = dir + (var.empty() ? "" : "." + var) + (kind == kBakeAo ? ".bake_ao.extm" : ".bake_gi.extm");
                if (!std::filesystem::exists(assets->romfs->root() + "/" + rel)) continue;
                ok = tile_texels(*assets->romfs, rel, 16, 4, 8, layers, texels, why);
                break;
            }
            if (!ok && why.empty()) why = dir + ": no bake file of the variants tried";
            break;
        }
        if (!ok) {
            note(S.sc.scene + " " + a.name + " " + kKindName[kind] + ": " + why);
            return -1;
        }
        Image im;
        const int id = upload(*dev, *pool, fmt, layers, mips, texels, im);
        if (id < 0) {
            note(S.sc.scene + " " + a.name + " " + kKindName[kind] + ": no image");
            return -1;
        }
        images.emplace_back(id, im);
        return it->second = id;
    }
};

TerrainTiles::TerrainTiles() : m(std::make_unique<Impl>()) {}
TerrainTiles::~TerrainTiles() {
    if (!m || !m->dev) return;
    vkDeviceWaitIdle(m->dev->device);
    for (auto& [id, im] : m->images) m->pool->remove_image(id), m->dev->free_image(im);
}

bool TerrainTiles::make(size_t shape, Slot slot, int mesh, float x0, float z0, float s, const int levels[6], const std::string& scene, const float root[3],
                        const std::vector<uint8_t>& user1, Draw& d, std::string& why, const float* scene_y) {
    Impl& I = *m;
    if (shape >= shapes.size()) return why = "no shape " + std::to_string(shape), false;
    const ShapeProg& p = shapes[shape].slot[slot];
    if (!p.p) return why = shapes[shape].name + ": no program for slot " + std::to_string((int)slot), false;
    if (mesh < 0 || mesh > 5) return why = "mesh " + std::to_string(mesh), false;
    // (the selection's scene: its TeraScene's load name (scene, "TerrainArc/<name>"), the loaded scene of that name)
    std::string want = scene;
    if (want.rfind("TerrainArc/", 0) == 0) want = want.substr(11);
    if (want.size() > 5 && want.compare(want.size() - 5, 5, ".tscb") == 0) want.resize(want.size() - 5);
    Impl::Scene* S = nullptr;
    int ids[kKinds];
    // (the square in the scene's own frame: the record's square is the world's, the stage's TeraScene root square
    // (centre s root_x + offset_x, s root_z + offset_z, size s root_size: tera_ground_select's root item) is the scene
    // file's square (centre rx + W / 2, rz + W / 2, size W); size 0: not handed over, the world's taken as the scene's)
    const float wx0 = x0, wz0 = z0, ws = s;
    auto local = [&](const Impl::Scene& c) {
        if (!root || root[2] <= 0) return;
        const float k = c.W / root[2];
        x0 = (wx0 - root[0]) * k + c.rx + c.W / 2, z0 = (wz0 - root[1]) * k + c.rz + c.W / 2, s = ws * k;
    };
    for (Impl::Scene& c : I.scenes) {
        if (!want.empty() && c.sc.scene != want) continue;
        local(c);
        if (!(x0 + s / 2 >= c.rx && x0 + s / 2 <= c.rx + c.W && z0 + s / 2 >= c.rz && z0 + s / 2 <= c.rz + c.W)) continue;
        const float ts = levels[kHeight] >= 0 ? c.W / float(1u << levels[kHeight]) : 0.0f;
        if (I.texture(c, I.area_of(c, kKindId[kHeight], x0, z0, s, ts), kHeight) < 0) continue;
        S = &c;
        break;
    }
    if (!S) {
        char b[160];
        std::snprintf(b, sizeof b, "no scene holds the record with its height texture (scene \"%s\", texture node level %d)", scene.c_str(), levels[kHeight]);
        why = b;
        // (the named scene's areas holding the square: size, height file)
        for (const Impl::Scene& c : I.scenes) {
            if (!want.empty() && c.sc.scene != want) continue;
            std::snprintf(b, sizeof b, "; %s W %g at (%g, %g), square (%g, %g) %g:", c.sc.scene.c_str(), c.W, c.rx, c.rz, x0, z0, s);
            why += b;
            for (const Area& a : c.t.areas)
                if (a.x - a.size / 2 <= x0 + 1e-3f && a.z - a.size / 2 <= z0 + 1e-3f && x0 + s <= a.x + a.size / 2 + 1e-3f && z0 + s <= a.z + a.size / 2 + 1e-3f) {
                    std::snprintf(b, sizeof b, " %s %g%s", a.name.c_str(), a.size, a.file(kKindId[kHeight]) ? " h" : "");
                    why += b;
                }
        }
        return false;
    }
    // (each kind from its node of the record's texture entry (draw_deformable_model's rebinds): the height from the main
    // node (k = 0), the normal (the NormalMapResource drawn from that node's height tile) and the rest from extras[0..4]
    // (k = 2, 3, 6, 7, 8); a null node keeps the slot's previous binding in the game: here the finest area with the file)
    for (int k = 0; k < kKinds; k++) {
        const float ts = levels[k] >= 0 ? S->W / float(1u << levels[k]) : 0.0f;
        ids[k] = I.texture(*S, I.area_of(*S, kKindId[k == kNormal ? kHeight : k], x0, z0, s, ts), k);
    }
    char label[200];
    x0 = wx0, z0 = wz0, s = ws;   // (the world's square again: the draw's)
    std::snprintf(label, sizeof label, "%s %s (%.3f, %.3f) %.3f m", S->sc.scene.c_str(), shapes[shape].name.c_str(), x0, z0, s);
    d = Draw{};
    d.shape = (uint32_t)shape, d.label = label, d.model = p.sm, d.program = p.index, d.info = p.sm->program(p.index), d.prog = p.p;
    for (const auto& [aname, loc] : p.sm->attributes)
        if (loc == 0) {   // (a0: RG32F at stride 8, the unit grid)
            VertexFetch& f = d.fetch[0];
            f.present = fetch_of(0x17, 5, f.format, f.code);
            f.binding = 0, f.offset = 0, f.stride = 8, f.data_off = I.vbase;
        }
    const Impl::Mesh& ms = (slot == kSlotCubemap ? I.cube_meshes : I.meshes)[mesh];   // (pass 7, the cube: the alternate meshes)
    d.first_vertex = ms.first_vertex;
    d.index_off = ms.index_off, d.index_count = ms.count, d.index_type = VK_INDEX_TYPE_UINT16;
    d.strip = true;
    d.own_blocks = {{"gsys_user0", S->u0}, {"gsys_user1", user1}};
    if (scene_y)   // (tera_scene_view_refresh 0x80a33ad0: w[T+0x34] at the block's +0x14, 0x80a33ba8 / 0x80a33e70)
        std::memcpy(d.own_blocks[0].second.data() + 0x14, scene_y, 4);
    if (const int bi = p.sm->block_index("gsys_material"); bi >= 0) {
        const UniformBlock& blk = p.sm->blocks[bi];
        d.material.assign(blk.size, 0);
        if (blk.defaults) std::memcpy(d.material.data(), blk.defaults, blk.size);
        // (STOPGAP(terrain-material): the captured words of programs 48 (OpaqueNear) and 24 (OpaqueMiddle); the others
        // take OpaqueMiddle's)
        const bool l0 = shapes[shape].material.rfind("OpaqueNear", 0) == 0;
        for (const Word& w : l0 ? std::vector<Word>(std::begin(kMaterialLod0), std::end(kMaterialLod0))
                                : std::vector<Word>(std::begin(kMaterialLod1), std::end(kMaterialLod1)))
            if (w.off + 4 <= d.material.size()) std::memcpy(d.material.data() + w.off, &w.value, 4);
    }
    const size_t ns = p.sm->samplers.size();
    d.sampler_image.assign(ns, -1), d.sampler_id.assign(ns, 0), d.sampler_neutral.assign(ns, -1), d.sampler_desc.assign(ns, "");
    for (size_t j = 0; j < ns; j++) {
        bool used = false;
        for (int32_t l : d.info.samplers[j]) used |= l >= 0;
        if (!used) continue;
        const std::string& sn = p.sm->samplers[j];
        int id = -2, smp = I.s_repeat;
        if (sn == "_a0") id = I.alb;
        else if (sn == "_n0" || sn == "_array1") id = I.cmb;
        else if (sn == "tera_height") id = ids[kHeight];
        else if (sn == "tera_normal") id = ids[kNormal];
        else if (sn == "tera_material") id = ids[kMaterial];
        else if (sn == "tera_bake_ao") id = ids[kBakeAo], smp = I.s_clamp;
        else if (sn == "tera_bake_gi") id = ids[kBakeGi], smp = I.s_gi;
        else if (sn == "tera_custom") id = ids[kCustom], smp = I.s_clamp;
        if (id == -2) {
            d.sampler_neutral[j] = 0;
            continue;
        }
        if (id < 0) {
            d.sampler_neutral[j] = 1 + (int)Neutral::Black;
            continue;
        }
        d.sampler_image[j] = id, d.sampler_id[j] = smp;
        d.sampler_desc[j] = "terrain " + sn;
    }
    d.cull = VK_CULL_MODE_BACK_BIT;
    d.depth_test = d.depth_write = true, d.depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
    d.center[0] = x0 + s / 2, d.center[1] = 0, d.center[2] = z0 + s / 2;
    d.fixed_rec = true;
    std::copy(I.rec, I.rec + 4, d.rec);
    return true;
}

bool load_terrain(Device& dev, Pool& pool, ProgramCache& programs, Assets& assets, const std::vector<TerrainScene>& scenes,
                  const TerrainOptions& opt, GpuModel& out, TerrainStats& st, std::string& error) {
    out.unload();
    out.name = "terrain";
    auto tt = std::make_shared<TerrainTiles>();
    tt->m->dev = &dev, tt->m->pool = &pool, tt->m->assets = &assets, tt->m->bake_variants = opt.bake_variants;
    std::vector<std::pair<int, Image>> images;
    auto fail = [&](const std::string& why) {
        vkDeviceWaitIdle(dev.device);
        for (auto& [id, im] : images) pool.remove_image(id), dev.free_image(im);
        out.draws.clear(), out.depth_draws.clear(), out.cube_draws.clear();
        return error = why, false;
    };
    // (the cascade cull's record (shadows.md "Recipe: the per-cascade CPU cull" step 2): the terrain is the deformable
    // model Terrain.TeraTerrain, drawn through its ModelUnit, whose matrix buffer holds the template's bones, so each shape's
    // record [entry+0x38] is the file's sphere through its bind-pose bone, the same for every tile. A tile's cascade draw is
    // one of the shapes whose material casts into the cascades (gsys_dynamic_depth_shadow 1: OpaqueNear, OpaqueMiddle,
    // OpaqueNearDeformable); which one a tile is, is not read, so the shapes must agree)
    float rec[4] = {0, 0, 0, -1};
    {
        Bfres tera;
        if (!assets.bfres("Model/Terrain.TeraTerrain.bfres.zs", tera, error)) return false;
        if (tera.models.size() != 1) return error = "Terrain.TeraTerrain: not one model", false;
        const ModelRes& m = tera.models[0];
        const std::vector<std::array<float, 4>> recs = bind_pose_shape_recs(m);
        bool have = false;
        for (size_t i = 0; i < m.shapes.size(); i++) {
            const uint16_t mi = m.shapes[i].material;
            if (mi >= m.materials.size() || m.materials[mi].info_string("gsys_dynamic_depth_shadow").rfind("1", 0) != 0) continue;
            char b[200];
            std::snprintf(b, sizeof b, "the cascade record of %s (%s): (%g, %g, %g) r %g", m.shapes[i].name.c_str(), m.materials[mi].name.c_str(),
                          recs[i][0], recs[i][1], recs[i][2], recs[i][3]);
            st.notes.push_back(b);
            if (!have) std::copy(recs[i].begin(), recs[i].end(), rec), have = true;
            else if (std::memcmp(rec, recs[i].data(), sizeof rec) != 0)
                return error = "Terrain.TeraTerrain: the casting shapes' records differ (which shape a tile casts with is not read)", false;
        }
    }
    // (the programs, checked by their code keys (TerrainGround archive))
    const Bfsha* arc = assets.archive("TerrainGround", error);
    if (!arc) return false;
    const ShadingModel* ground = arc->model("terrain_ground");
    const ShadingModel* zonly = arc->model("terrain_zonly");
    if (!ground || !zonly) return error = "TerrainGround: no terrain_ground / terrain_zonly", false;
    // (the program of each TeraTerrain shape per pass slot, as the material driver picks it: the shape's material, the
    // slot's assign type and the option callback's tera_render_type by the shape's name (hr/port/terrain/shape_lookup.h))
    {
        Bfres tera;
        if (!assets.bfres("Model/Terrain.TeraTerrain.bfres.zs", tera, error)) return false;
        const ModelRes& m = tera.models[0];
        for (const Shape& sh : m.shapes) {
            if (sh.material >= m.materials.size()) continue;
            const hr::Material& mat = m.materials[sh.material];
            uint32_t bit = 0;
            const port::terrain::TeraRenderType rt = port::terrain::tera_render_type_option("TeraTerrain", sh.name.c_str(), &bit);
            std::vector<std::pair<std::string, std::string>> dyn;
            if (const char* v = port::terrain::tera_render_type_value(rt)) dyn.emplace_back("tera_render_type", v);
            TerrainTiles::Shape& ts = tt->shapes.emplace_back();
            ts.name = sh.name, ts.material = mat.name;
            int si = 0;
            std::string line = "terrain shape " + sh.name + " (" + mat.name + (dyn.empty() ? "" : ", " + dyn[0].second) + "):";
            for (const int slot : {(int)SLOT_MATERIAL, (int)SLOT_ZPREPASS, (int)SLOT_DEPTHSHADOW, (int)SLOT_CUBEMAP}) {
                Selection sel;
                char b[120];
                if (!select_program(*arc, mat, sh.skin_count, slot, sel, false, dyn) || sel.programs.empty()) {
                    std::snprintf(b, sizeof b, " slot %d none;", slot);
                } else {
                    bool fresh = false;
                    std::string why;
                    const Program* pp = programs.get(dev, pool, *sel.model, sel.programs[0], fresh, why);
                    std::snprintf(b, sizeof b, " slot %d %s %u (%zu) %016llx/%016llx;", slot, sel.model->name.c_str(), sel.programs[0], sel.programs.size(),
                                  pp ? (unsigned long long)pp->vs.key : 0ull, pp ? (unsigned long long)pp->fs.key : 0ull);
                    ts.slot[si] = {sel.model, sel.programs[0], pp};
                }
                si++;
                line += b;
            }
            st.notes.push_back(line);
        }
    }
    struct Prog {
        const ShadingModel* sm;
        uint32_t index;
        uint64_t vs, fs;
        const Program* p = nullptr;
    };
    // (the env cube's: terrain_ground 51 / 27 / 3, assign cubemap, class 0 / 1 / 2 (program 3 takes the class-1 material
    // words, STOPGAP(terrain-material)) (the captures' cube face draws
    // cec7da99 / 762c6821); their stage keys are not recorded: vs = fs = 0 skips the check, the keys are printed)
    enum { kLod0, kLod1, kZLod1, kZLod0, kCube0, kCube1, kCube2, kProgs };
    Prog progs[kProgs] = {{ground, 48, 0xe96efcf1e36c274aull, 0xe44eaa187cd81e7eull},
                          {ground, 24, 0x762d05c635245e6eull, 0xabcfa60e6235ecd3ull},
                          {ground, 54, 0x4e0e6f527e808105ull, 0x76525ac5066e9677ull},
                          {zonly, 2, 0xd1d1a84311b024bbull, 0x59847407de162004ull},
                          {ground, 51, 0, 0},
                          {ground, 27, 0, 0},
                          {ground, 3, 0, 0}};
    for (Prog& p : progs) {
        bool fresh = false;
        std::string why;
        if (p.index >= p.sm->n_programs) return error = p.sm->name + " has no program " + std::to_string(p.index), false;
        p.p = programs.get(dev, pool, *p.sm, p.index, fresh, why);
        if (!p.p) return error = p.sm->name + " program " + std::to_string(p.index) + ": " + why, false;
        if (!p.vs) {
            char b[160];
            std::snprintf(b, sizeof b, "terrain: %s program %u (env cube): stages %016llx / %016llx", p.sm->name.c_str(), p.index,
                          (unsigned long long)p.p->vs.key, (unsigned long long)p.p->fs.key);
            st.notes.push_back(b);
            continue;
        }
        if (p.p->vs.key != p.vs || p.p->fs.key != p.fs) {
            char b[200];
            std::snprintf(b, sizeof b, "%s program %u: stages %016llx / %016llx, expected %016llx / %016llx", p.sm->name.c_str(), p.index,
                          (unsigned long long)p.p->vs.key, (unsigned long long)p.p->fs.key, (unsigned long long)p.vs, (unsigned long long)p.fs);
            return error = b, false;
        }
    }

    // (the meshes: the grid meshes of terrain_streams_create 0x80902560 (hr/port/terrain/grid_mesh): the 45 grids placed
    // in order on one vertex and one index stream (counters from 0, f_809e38d0), each filled by tera_grid_mesh_fill; the
    // buffer holds the vertex stream, then the index stream. A tera view's six meshes (f_80a3abe0, all from M = [G+0x78],
    // r = 32): m0 the 33 x 33 grid (grid 10), m1 = [M + 0x38 + 8 log2(r/4)] the 17 x 17 grid (grid 9), m2 / m3 the
    // 33 x 2 / 17 x 2 strips (grids 42 / 40), m4 / m5 the 2 x 33 / 2 x 17 strips (grids 41 / 39))
    namespace pt = port::terrain;
    std::vector<pt::TeraGridMeshObj> grids(45);
    uint32_t vcount = 0, icount = 0;
    for (uint32_t g = 0; g < 45; g++) pt::tera_grid_mesh_init(&grids[g], pt::kTeraGridMeshVtable, 0, 0, g, &vcount, &icount);
    std::vector<uint8_t> vstream((size_t)vcount * 8, 0);
    std::vector<uint16_t> istream(icount, 0);
    for (pt::TeraGridMeshObj& g : grids) pt::tera_grid_mesh_fill(&g, vstream.data(), istream.data());
    std::vector<uint8_t> mesh;
    auto append = [&](const void* p, size_t n) {
        const size_t at = (mesh.size() + 63) / 64 * 64;
        mesh.resize(at + n);
        std::memcpy(mesh.data() + at, p, n);
        return (uint64_t)at;
    };
    const uint64_t vbase = append(vstream.data(), vstream.size());
    const uint64_t ibase = append(istream.data(), istream.size() * 2);
    const uint32_t kViewGrid[6] = {10, 9, 42, 40, 41, 39};
    // (the env cube's six (pass 7, draw_deformable_model 0x80435c6c..0x80435c7c: [[g_84ca7c50]]+0x1b0), set by f_809e2310's
    // tera_view_meshes_select(+0x1b0, 8) (0x809e2438..0x809e2454): r = 8 takes [M+0x48], [[G+0x3c0]+0x40], [M+0x138],
    // [M+0x128], [M+0x130], [M+0x120] (0x80a3ad68..0x80a3ae08), the grids 8, 7, 38, 36, 37, 35 as grid g is [M + 8 + 8g]
    // (r = 32's [M+0x58], [M+0x158], [M+0x148], [M+0x150], [M+0x140] are 10, 42, 40, 41, 39; m1 as above, [G+0x3c0]'s +0x40
    // the r = 32 +0x50's grid 9 less one)
    const uint32_t kCubeGrid[6] = {8, 7, 38, 36, 37, 35};
    TerrainTiles::Impl::Mesh view_mesh[6], cube_mesh[6];
    for (int k = 0; k < 6; k++) {
        const pt::TeraGridMeshObj& gc = grids[kCubeGrid[k]];
        cube_mesh[k] = {gc.base_vertex, ibase + 2ull * gc.first_index, gc.index_count};
        const pt::TeraGridMeshObj& g = grids[kViewGrid[k]];
        view_mesh[k] = {g.base_vertex, ibase + 2ull * g.first_index, g.index_count};
        for (uint32_t i = 0; i < g.index_count; i++) {
            const uint16_t x = istream[g.first_index + i];
            if (x != 0xffff && x >= g.vertex_count) return error = "terrain grid " + std::to_string(kViewGrid[k]) + ": an index past its vertices", false;
        }
    }
    if (view_mesh[0].count != 2814 || view_mesh[1].count != 702) return error = "the terrain grids are not the captured sizes", false;
    {
        char b[200];
        std::snprintf(b, sizeof b, "grid meshes: %u vertices, %u indices; view meshes (base vertex / first index / count):", vcount, icount);
        std::string line = b;
        for (int k = 0; k < 6; k++) {
            const pt::TeraGridMeshObj& g = grids[kViewGrid[k]];
            std::snprintf(b, sizeof b, " m%d %u / %u / %u;", k, g.base_vertex, g.first_index, g.index_count);
            line += b;
        }
        line += " cube meshes (counts):";
        for (int k = 0; k < 6; k++) line += " " + std::to_string(cube_mesh[k].count);
        st.notes.push_back(line);
    }
    const uint32_t first32 = view_mesh[0].first_vertex, first16 = view_mesh[1].first_vertex;   // (hr's tiles)
    const uint64_t ioff32 = view_mesh[0].index_off, ioff16 = view_mesh[1].index_off;
    const uint32_t nverts = vcount;

    // (the samplers, as the Kokiri draws bind them: linear with mips, anisotropy 2, bias -0.5; wrap per kind)
    auto sampler = [&](VkSamplerAddressMode u, VkSamplerAddressMode v, VkSamplerAddressMode w) {
        VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        ci.magFilter = ci.minFilter = VK_FILTER_LINEAR, ci.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        ci.addressModeU = u, ci.addressModeV = v, ci.addressModeW = w;
        ci.anisotropyEnable = dev.features.samplerAnisotropy;
        ci.maxAnisotropy = ci.anisotropyEnable ? std::min(2.0f, dev.props.limits.maxSamplerAnisotropy) : 1.0f;
        ci.mipLodBias = -0.5f, ci.minLod = 0, ci.maxLod = 13;
        ci.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        return std::max(0, pool.add_sampler(ci));
    };
    const VkSamplerAddressMode R = VK_SAMPLER_ADDRESS_MODE_REPEAT, C = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    const int s_repeat = sampler(R, R, R), s_clamp = sampler(C, C, C), s_gi = sampler(R, R, C);

    // (the material textures: MaterialAlb / MaterialCmb from the store)
    int alb = -1, cmb = -1;
    for (auto [name, id] : {std::pair<const char*, int*>{"MaterialAlb", &alb}, {"MaterialCmb", &cmb}}) {
        Image im;
        std::string desc, why;
        *id = upload_store_texture(dev, pool, assets, name, im, desc, why);
        if (*id < 0) return fail(std::string("terrain: ") + name + ": " + why);
        images.emplace_back(*id, im);
        st.notes.push_back(std::string(name) + " " + desc);
    }

    {
        TerrainTiles::Impl& I = *tt->m;
        I.alb = alb, I.cmb = cmb, I.s_repeat = s_repeat, I.s_clamp = s_clamp, I.s_gi = s_gi;
        I.vbase = vbase;
        std::copy(view_mesh, view_mesh + 6, I.meshes), std::copy(cube_mesh, cube_mesh + 6, I.cube_meshes);
        std::copy(rec, rec + 4, I.rec);
    }
    for (size_t si = 0; si < scenes.size(); si++) {
        const TerrainScene& sc = scenes[si];
        std::vector<uint8_t> file;
        std::string why;
        // (the game's loader f_80a06fa0 loads TerrainArc/<name>.tscb through the resource system: the actor pack's member
        // first (Pack/Actor/<name>.pack.zs: DeathMountainTrail_02, GoronCity_02, KakarikoVillage_02 are pack-only), else
        // the romfs file)
        const std::string member = "TerrainArc/" + sc.scene + ".tscb";
        const std::string pack = !sc.pack.empty() ? sc.pack : "Pack/Actor/" + sc.scene + ".pack.zs";
        bool loaded = false;
        if (!sc.pack.empty() || std::filesystem::exists(assets.romfs->root() + "/" + pack)) {
            loaded = assets.sarc_member(pack, member, file, why);
            if (!loaded && !sc.pack.empty()) return fail("terrain " + sc.scene + ": " + why);
        }
        if (!loaded && !assets.romfs->read(member, file, &why)) {
            st.notes.push_back(sc.scene + " left out: " + why);
            continue;
        }
        Tscb t;
        if (!parse_tscb(file, sc.offset, t, why)) return fail("terrain " + sc.scene + ".tscb: " + why);
        st.scenes++;
        const float W = t.root_size * t.world_scale;
        // (the deepest level: the first whose node size W / 2^k is below the leaf size)
        int max_level = 0;
        while (max_level < 16 && W / std::ldexp(1.0f, max_level) >= kLeafBelow) max_level++;
        if (max_level > 15) return fail("terrain " + sc.scene + ": a root of " + std::to_string(W) + " m");
        // (the LOD ranges, as the game computes them (float, its fused multiply-adds):
        // - tera_lod_ratios 0x80a3c0d0 (m, 0.5): end_k = 0.5^k by repeated products; start_15 = 0, start_k = fma(end_k -
        //   start_{k+1}, m, start_{k+1}); m = view +0x3c = 0.7 (tera_view_init 0x80a39ff0).
        // - The stage's r[0] = 2W, W = scene +0x20 x scene +0x24 (tera_view_set_size 0x80a3a2d0: W + W); tera_scene_view_setup
        //   0x80a39c40 multiplies the Ground stage's by f10 x 0.75 (0x80a39cf0); tera_view_ranges_update 0x80a3a1f0 ->
        //   tera_lod_ranges_scale 0x80a3bfc0: range = (f x r[0]) x ratio, f = view +0x55c.
        // STOPGAP(terrain-lod): f10 is 1.5 / 2.5 (W <= / > 8000) when [g_84e5e258]+0x2e9 == 0, else 0.75 (the byte's writer
        // is not found), and f is the view entry's +0x18 (1 by default; f_8079d830's clamp otherwise, values not known).
        // The captures need f x f10 x 0.75 = 0.5625: the zoo takes f10 = 0.75 and f = 1 (f10 = 1.5 with f = 0.5 gives the
        // same floats: the factors of 2 are exact))
        const float m = 0.7f;
        float ratio_end[16], ratio_start[16];
        ratio_end[0] = 1;
        for (int k = 1; k < 16; k++) ratio_end[k] = 0.5f * ratio_end[k - 1];
        ratio_start[15] = 0;
        for (int k = 14; k >= 0; k--) ratio_start[k] = std::fma(ratio_end[k] - ratio_start[k + 1], m, ratio_start[k + 1]);
        const float f10 = 0.75f, f = 1.0f;
        const float r0 = (f10 * 0.75f) * (W + W), fr0 = f * r0;
        float tstart[16], tend[16];
        for (int k = 0; k < 16; k++) tstart[k] = fr0 * ratio_start[k], tend[k] = fr0 * ratio_end[k];
        // (the zoo's level-L range is the game's tera level L - 1 (the user0 rows, tera_ground_select 0x807faa24..0x807faaa8:
        // row 0 = {e, 4e} with e = tera end_0, row L >= 1 = tera level L - 1's {start, end}); index 16 = tera level 15)
        float end[17], start[17];
        start[0] = tend[0], end[0] = 4.0f * tend[0];
        for (int L = 1; L <= 16; L++) start[L] = tstart[L - 1], end[L] = tend[L - 1];
        // (the root: the area whose size is W, centred on the offset)
        const float rx = sc.offset[0] - W / 2, rz = sc.offset[2] - W / 2;
        const float* eye = opt.eye;

        // (the deepest area with a file of `kind` containing the square [x0, x0 + s] x [z0, z0 + s]; -1: none)
        auto area_of = [&](uint32_t kind, float x0, float z0, float s) {
            int best = -1;
            const float e = 1e-3f;
            for (size_t i = 0; i < t.areas.size(); i++) {
                const Area& a = t.areas[i];
                if (!a.file(kind)) continue;
                if (a.x - a.size / 2 <= x0 + e && a.z - a.size / 2 <= z0 + e && x0 + s <= a.x + a.size / 2 + e && z0 + s <= a.z + a.size / 2 + e)
                    if (best < 0 || a.size < t.areas[best].size) best = (int)i;
            }
            return best;
        };

        struct Tile {
            float x0, z0, s, lo, hi;
            int level, n;
            bool main = true;   // (passes the main view's visibility test)
            uint8_t faces = 0;  // (bit f: passes cube face f's test, TerrainOptions::cube_test)
            int cls = 2;        // (the shader LOD class, tile_class)
        };
        // (the record's class, the shader LOD: 0 NormalNear, 1 NormalMiddle, 2 NormalFar (tera_ground_node_test
        // 0x807fbdc8..0x807fbffc; docs/graphics/terrain.md "Recipe: the shader LOD class"). d is the near eye distance to
        // the box; c = 0 when d <= t18, 1 when d <= t20, else 2; then raised to the minimum class; then once more when
        // c != 2 and the far distance exceeds t1c (c = 0) or t24 (c = 1). The thresholds (tera_scene_view_setup
        // 0x80a39cec..0x80a39e14): 32 / 40 / 300 / 350 when W > 499, else 60 / 70 / 300 / 350; the LOD scale does not
        // scale them. STOPGAP(terrain-class): the minimum class view+0x39 is taken as 0 (its eye-height loop is not read
        // in full), the selection flag as set, and the far distance is the 2D branch's (the far corner in x and z; the 3D
        // branch takes the four corners at their own heights (0x807fbc4c..0x807fbcec), each sampled from the height data
        // (f_83ab6580 / f_83ab6450 at the corners, 0x807fb9b8..0x807fbaa0): hr reads the height area's texel at the corner,
        // which lies on the texel grid (the sampler's filtering is not read))
        const bool big = W > 499.0f;
        const float t18 = big ? 32 : 60, t1c = big ? 40 : 70, t20 = 300, t24 = 350;
        // (corner_y: the corner heights (x0 z0, x1 z0, x0 z1, x1 z1), world; null: none, the 2D branch)
        auto tile_class = [&](float x0, float z0, float s, float lo, float hi, const float* corner_y) {
            const float dx = std::max({x0 - eye[0], 0.0f, eye[0] - (x0 + s)}), dy = std::max({lo - eye[1], 0.0f, eye[1] - hi}),
                        dz = std::max({z0 - eye[2], 0.0f, eye[2] - (z0 + s)});
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            int c = d <= t18 ? 0 : d <= t20 ? 1 : 2;
            float far2 = 0;
            for (int k = 0; k < 4; k++) {
                const float cx = (k & 1 ? x0 + s : x0) - eye[0], cz = (k & 2 ? z0 + s : z0) - eye[2];
                const float cy = corner_y ? corner_y[k] - eye[1] : 0.0f;
                far2 = std::max(far2, cx * cx + cy * cy + cz * cz);
            }
            if (c != 2 && std::sqrt(far2) > (c == 0 ? t1c : t24)) c++;
            return c;
        };
        std::vector<Tile> tiles;
        // (the visibility test of f_8043d720 0x8043d720 for a node's box [x0, x0 + s] x [lo, hi] x [z0, z0 + s], the box
        // of the record (centre +- size / 2, y +0x14 / +0x18). The pre-test (0x8043dc4c..0x8043dc7c): culled unless the
        // box overlaps the frustum's world AABB, touching counts as overlap. The plane test (0x8043dc1c..0x8043dc48): per
        // plane the box corner with the least n.v (the min coordinate where n > 0, else the max); culled when n.v > d.
        // A record is tested only when its parent passed (0x8043db84..0x8043db98))
        auto inside = [](const TerrainFrustum& F, float x0, float z0, float s, float lo, float hi) {
            const float b0[3] = {x0, lo, z0}, b1[3] = {x0 + s, hi, z0 + s};
            for (int k = 0; k < 3 && F.box_test; k++)
                if (b1[k] < F.min[k] || b0[k] > F.max[k]) return false;
            for (const auto& p : F.planes) {
                float v = 0;
                for (int k = 0; k < 3; k++) v += p[k] * (p[k] > 0 ? b0[k] : b1[k]);
                if (v > p[3]) return false;
            }
            return true;
        };
        // (the views a node passes, given its parent's: bit 0 the main view, bit 1 + f cube face f; each view's mask
        // is built from the root, a record tested only when its parent passed (tera_view_mask_build))
        auto visible = [&](float x0, float z0, float s, float lo, float hi, uint32_t parent) {
            uint32_t v = 0;
            if (parent & 1) v |= !opt.frustum_test || inside(opt.frustum, x0, z0, s, lo, hi) ? 1u : 0u;
            for (int f = 0; f < 6; f++)
                if (parent & 2u << f) v |= !opt.cube_test || inside(opt.cube[f], x0, z0, s, lo, hi) ? 2u << f : 0u;
            return v;
        };
        // (STOPGAP(terrain-lod): the distance from the eye to the node's box, its height range from the deepest height area)
        auto select = [&](auto&& self, float x0, float z0, int L, uint32_t parent_visible) -> bool {
            const float s = W / std::ldexp(1.0f, L);
            const int ha = area_of(kKindId[kHeight], x0, z0, s);
            if (ha < 0) return true;
            const AreaFile& hf = *t.areas[ha].file(kKindId[kHeight]);
            const float lo = hf.lo * t.max_height + sc.offset[1], hi = hf.hi * t.max_height + sc.offset[1];
            const float dx = std::max({x0 - eye[0], 0.0f, eye[0] - (x0 + s)}), dy = std::max({lo - eye[1], 0.0f, eye[1] - hi}),
                        dz = std::max({z0 - eye[2], 0.0f, eye[2] - (z0 + s)});
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (d > end[L]) return false;
            if (d > kCullFar) return true;   // (culled)
            const uint32_t vis = visible(x0, z0, s, lo, hi, parent_visible);
            // (a leaf (tera_ground_node_test 0x807fbc0c..0x807fbc48): the size below 16; or the level at least the context's
            // minimum and d > tera end_L; or the level above the context's maximum (STOPGAP(terrain-lod): the context's
            // minimum and maximum levels are not read: 0 and none))
            if (s < kLeafBelow || d > end[L + 1]) {
                tiles.push_back({x0, z0, s, lo, hi, L, 32, (vis & 1) != 0, (uint8_t)(vis >> 1)});
                return true;
            }
            for (int c = 0; c < 4; c++) {
                const float cx = x0 + (c & 1) * s / 2, cz = z0 + (c >> 1) * s / 2;
                if (!self(self, cx, cz, L + 1, vis)) {
                    const int ca = area_of(kKindId[kHeight], cx, cz, s / 2);
                    const AreaFile& cf = *t.areas[ca >= 0 ? ca : ha].file(kKindId[kHeight]);
                    const float clo = cf.lo * t.max_height + sc.offset[1], chi = cf.hi * t.max_height + sc.offset[1];
                    const uint32_t cv = visible(cx, cz, s / 2, clo, chi, vis);
                    tiles.push_back({cx, cz, s / 2, clo, chi, L, 16, (cv & 1) != 0, (uint8_t)(cv >> 1)});
                }
            }
            return true;
        };
        select(select, rx, rz, 0, 0x7fu);

        // (gsys_user0, the scene's block (5024 bytes; C, Kokiri): sizes, the eye, the materials, the LOD ranges, the snap table)
        std::vector<uint8_t> u0(kUser0, 0);
        put(u0, 0x00, {W, t.max_height, 100, 0});
        // (+0x10: .y the placing actor's y, added to the heights; .x / .z as captured (twice the actor's x / z), not read
        // by programs 48 / 24 / 54 / zonly 2 (their IR))
        put(u0, 0x10, {2 * sc.offset[0], sc.offset[1], 2 * sc.offset[2], 0});
        put(u0, 0x20, {eye[0], eye[1], eye[2], 0});
        put(u0, 0x30, {(float)kTile, 1.0f / kTile, 0, 0});
        // (0x50..0x9f: not decoded and not read by these programs; left zero)
        for (size_t i = 0; i < t.materials.size() && 0xa0 + 16 * i + 16 <= 0x10a0; i++)
            put(u0, (uint32_t)(0xa0 + 16 * i), {t.materials[i].u, t.materials[i].v, (float)t.materials[i].index, 4097.0f});
        // (the 16 rows: {start, end, 1 / (end - start), start / (end - start)}, both divides (0x807faa6c / 0x807faa70))
        for (int L = 0; L < 16; L++)
            put(u0, 0x10a0 + 16 * L, {start[L], end[L], 1 / (end[L] - start[L]), start[L] / (end[L] - start[L])});
        for (int k = 0; 0x11a0 + 16 * k + 16 <= (int)kUser0; k++)
            put(u0, 0x11a0 + 16 * k, {std::ldexp(1.0f, k), std::ldexp(1.0f, k - 1), std::ldexp(1.0f, -k), std::ldexp(1.0f, 1 - k)});

        {
            TerrainTiles::Impl::Scene& S = tt->m->scenes.emplace_back();
            S.sc = sc, S.t = t, S.u0 = u0, S.rx = rx, S.rz = rz, S.W = W;
        }
        // (the tile textures, per (area, kind), loaded on first use)
        std::map<std::pair<int, int>, int> tex;
        std::map<int, std::vector<float>> heights;   // (by area: for its normal map)
        std::function<int(int, int)> texture;
        texture = [&](int area, int kind) -> int {
            if (area < 0) return -1;
            auto [it, fresh] = tex.try_emplace({area, kind}, -1);
            if (!fresh) return it->second;
            const Area& a = t.areas[area];
            const std::string dir = "TerrainArc/" + sc.scene + "/" + a.name;
            std::vector<uint8_t> texels;
            std::string why;
            VkFormat fmt = VK_FORMAT_UNDEFINED;
            uint32_t layers = 1, mips = 1;
            std::string rel;
            bool ok = false;
            switch (kind) {
            case kHeight:
                rel = dir + ".hght", fmt = VK_FORMAT_R32_SFLOAT;
                ok = tile_texels(*assets.romfs, rel, 4, 1, 16, 1, texels, why);
                if (ok) {
                    std::vector<float>& h = heights[area];
                    h.resize((size_t)kTile * kTile);
                    std::memcpy(h.data(), texels.data(), h.size() * 4);
                }
                break;
            case kNormal: {
                const int hid = texture(area, kHeight);   // (the normal map of the same area's height, made on the CPU)
                auto h = heights.find(area);
                if (hid < 0 || h == heights.end()) break;
                rel = dir + " (normal map from the height)", fmt = VK_FORMAT_R8G8_UNORM, mips = 9;
                texels = terrain_normal_map(h->second.data(), kTile, mips);
                ok = true;
                break;
            }
            case kMaterial:
                rel = dir + ".mate", fmt = VK_FORMAT_R8G8B8A8_UNORM, layers = 2;
                ok = tile_texels(*assets.romfs, rel, 4, 1, 16, 2, texels, why);
                break;
            case kCustom:
                rel = dir + ".custom.extm", fmt = VK_FORMAT_R8G8B8A8_UNORM;
                ok = tile_texels(*assets.romfs, rel, 4, 1, 16, 1, texels, why);
                break;
            case kBakeAo:
            case kBakeGi:
                fmt = kind == kBakeAo ? VK_FORMAT_BC5_UNORM_BLOCK : VK_FORMAT_BC6H_SFLOAT_BLOCK, layers = kind == kBakeAo ? 1 : 6;
                for (const std::string& var : opt.bake_variants) {
                    rel = dir + (var.empty() ? "" : "." + var) + (kind == kBakeAo ? ".bake_ao.extm" : ".bake_gi.extm");
                    if (!std::filesystem::exists(assets.romfs->root() + "/" + rel)) continue;
                    ok = tile_texels(*assets.romfs, rel, 16, 4, 8, layers, texels, why);
                    break;
                }
                if (!ok && why.empty()) why = dir + ": no bake file of the variants tried";
                break;
            }
            if (!ok) {
                st.notes.push_back(sc.scene + " " + a.name + " " + kKindName[kind] + ": " + why);
                return -1;
            }
            Image im;
            const int id = upload(dev, pool, fmt, layers, mips, texels, im);
            if (id < 0) {
                st.notes.push_back(sc.scene + " " + a.name + " " + kKindName[kind] + ": no image");
                return -1;
            }
            images.emplace_back(id, im);
            st.textures++;
            return it->second = id;
        };

        // (the fade of the VS's bake against the probe, user1 +0x48 / +0x4c: STOPGAP(terrain-fade): sat(d / 55 - 5 / 55)
        // in sample_dekutree, sat(d / 27 - 5 / 27) in sample_kokiri_day; its source is not known)
        const bool deku = sc.scene.rfind("InsideTheDekuTree", 0) == 0;
        const float fade_a = deku ? 1.0f / 55 : 1.0f / 27, fade_b = deku ? -5.0f / 55 : -5.0f / 27;

        for (Tile& tl : tiles) {
            // (gsys_user1, the tile's block (320 bytes; C, Kokiri))
            std::vector<uint8_t> u1(kUser1, 0);
            const float n = (float)tl.n;
            put(u1, 0x00, {tl.s, tl.s, tl.x0, tl.z0});
            put(u1, 0x10, {(float)tl.level, 0, 1 / (end[tl.level] - start[tl.level]), start[tl.level] / (end[tl.level] - start[tl.level])});
            put(u1, 0x20, {n, n / 2, 1 / n, 2 / n});
            put(u1, 0x30, {eye[1], eye[1], eye[1], eye[1]});   // (STOPGAP(terrain-morph-y): the corner heights of the morph distance: the eye's y, as captured)
            put(u1, 0x40, {1.0f / kTile, 0, fade_a, fade_b});
            put(u1, 0x50, {1 / tl.s, 1 / tl.s, -tl.x0 / tl.s, -tl.z0 / tl.s});
            int ids[kKinds];
            for (int k = 0; k < kKinds; k++) {
                const int a = area_of(kKindId[k == kNormal ? kHeight : k], tl.x0, tl.z0, tl.s);
                ids[k] = texture(a, k);
                if (a < 0) continue;
                const Area& ar = t.areas[a];
                const float amin_x = ar.x - ar.size / 2, amin_z = ar.z - ar.size / 2;
                put(u1, 0x60 + 16 * k, {tl.s / ar.size * 256 / kTile, ar.size, (2 + (tl.x0 - amin_x) / ar.size * 256) / kTile,
                                        (2 + (tl.z0 - amin_z) / ar.size * 256) / kTile});
            }
            {   // (the class, with the corner heights from the tile's height area)
                const int ha = area_of(kKindId[kHeight], tl.x0, tl.z0, tl.s);
                auto h = ha >= 0 ? heights.find(ha) : heights.end();
                float cy[4];
                if (h != heights.end()) {
                    const Area& ar = t.areas[ha];
                    for (int k = 0; k < 4; k++) {
                        const float x = (k & 1 ? tl.x0 + tl.s : tl.x0), z = (k & 2 ? tl.z0 + tl.s : tl.z0);
                        const int tx = std::clamp((int)std::lround(2 + (x - (ar.x - ar.size / 2)) / ar.size * 256), 0, (int)kTile - 1);
                        const int tz = std::clamp((int)std::lround(2 + (z - (ar.z - ar.size / 2)) / ar.size * 256), 0, (int)kTile - 1);
                        cy[k] = h->second[(size_t)tz * kTile + tx] * t.max_height + sc.offset[1];
                    }
                }
                tl.cls = tile_class(tl.x0, tl.z0, tl.s, tl.lo, tl.hi, h != heights.end() ? cy : nullptr);
            }
            // (the main passes draw class 0 with 48 (prepass zonly 2 and 54) and class 1 with 24 (prepass 54).
            // STOPGAP(terrain-class): class 2's main-pass program is not read; it draws as class 1. The env cube draws
            // 51 / 27 / 3 by class)
            const bool lod0 = tl.cls == 0;
            if (ids[kHeight] < 0) {
                st.notes.push_back(sc.scene + ": a tile without its height texture skipped");
                continue;
            }
            char label[160];
            std::snprintf(label, sizeof label, "%s L%d n%d c%d (%.3f, %.3f) %.3f m", sc.scene.c_str(), tl.level, tl.n, tl.cls, tl.x0, tl.z0, tl.s);
            auto build = [&](const Prog& p, Draw& d) {
                d.shape = (uint32_t)out.draws.size(), d.label = label, d.model = p.sm, d.program = p.index, d.info = p.sm->program(p.index), d.prog = p.p;
                for (const auto& [aname, loc] : p.sm->attributes)
                    if (loc == 0) {   // (a0: RG32F at stride 8, the unit grid)
                        VertexFetch& f = d.fetch[0];
                        f.present = fetch_of(0x17, 5, f.format, f.code);
                        f.binding = 0, f.offset = 0, f.stride = 8, f.data_off = vbase;
                    }
                d.first_vertex = tl.n == 32 ? first32 : first16;
                d.index_off = tl.n == 32 ? ioff32 : ioff16, d.index_count = tl.n == 32 ? 2814 : 702, d.index_type = VK_INDEX_TYPE_UINT16;
                d.strip = true, d.base_instance = tl.n == 32 ? 5 : 4;
                d.own_blocks = {{"gsys_user0", u0}, {"gsys_user1", u1}};
                if (const int bi = p.sm->block_index("gsys_material"); bi >= 0) {
                    const UniformBlock& blk = p.sm->blocks[bi];
                    d.material.assign(blk.size, 0);
                    if (blk.defaults) std::memcpy(d.material.data(), blk.defaults, blk.size);
                    const bool l0 = &p == &progs[kLod0] || &p == &progs[kCube0];   // (STOPGAP(terrain-material) words as for 48 / 24)
                    for (const Word& w : l0 ? std::vector<Word>(std::begin(kMaterialLod0), std::end(kMaterialLod0))
                                            : std::vector<Word>(std::begin(kMaterialLod1), std::end(kMaterialLod1)))
                        if (w.off + 4 <= d.material.size()) std::memcpy(d.material.data() + w.off, &w.value, 4);
                }
                const size_t ns = p.sm->samplers.size();
                d.sampler_image.assign(ns, -1), d.sampler_id.assign(ns, 0), d.sampler_neutral.assign(ns, -1), d.sampler_desc.assign(ns, "");
                for (size_t j = 0; j < ns; j++) {
                    bool used = false;
                    for (int32_t l : d.info.samplers[j]) used |= l >= 0;
                    if (!used) continue;
                    const std::string& sn = p.sm->samplers[j];
                    int id = -2, smp = s_repeat;
                    if (sn == "_a0") id = alb;
                    else if (sn == "_n0" || sn == "_array1") id = cmb;
                    else if (sn == "tera_height") id = ids[kHeight];
                    else if (sn == "tera_normal") id = ids[kNormal];
                    else if (sn == "tera_material") id = ids[kMaterial];
                    else if (sn == "tera_bake_ao") id = ids[kBakeAo], smp = s_clamp;
                    else if (sn == "tera_bake_gi") id = ids[kBakeGi], smp = s_gi;
                    else if (sn == "tera_custom") id = ids[kCustom], smp = s_clamp;
                    if (id == -2) {
                        d.sampler_neutral[j] = 0;   // (a system sampler: the scene's, as for the models)
                        continue;
                    }
                    if (id < 0) {   // (a kind the tile has no file for: black)
                        d.sampler_neutral[j] = 1 + (int)Neutral::Black;
                        continue;
                    }
                    d.sampler_image[j] = id, d.sampler_id[j] = smp;
                    d.sampler_desc[j] = "terrain " + sn;
                }
                d.cull = VK_CULL_MODE_BACK_BIT;
                d.depth_test = d.depth_write = true, d.depth_op = VK_COMPARE_OP_LESS_OR_EQUAL;
                d.center[0] = tl.x0 + tl.s / 2, d.center[1] = (tl.lo + tl.hi) / 2, d.center[2] = tl.z0 + tl.s / 2;
            };
            Draw d;
            build(progs[lod0 ? kLod0 : kLod1], d);
            // (the colour pass: the game's LOD 0 blends SRC_ALPHA / ONE_MINUS_SRC_ALPHA with the soft edge against
            // gsys_depth_buffer (alpha 1 with the zoo's Depth1 system texture))
            if (lod0) {
                d.blend = VK_TRUE;
                d.blend_eq = {VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
                              VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD};
            }
            // (the prepass and the cascades: terrain_zonly 2 for LOD 0, program 54 otherwise; the LOD-0 tile's prepass draws
            // program 54 too (the s28 capture of sample_dekutree: 17 terrain_zonly 2 and 17 program 54 draws in the prepass,
            // dop LESS, dw 1; 17 program 48 draws in the colour pass, dop EQUAL, dw 0). The colour draw then tests EQUAL
            // against the prepass's depth without writing, as the render job sets a prepass-drawn drawable's state
            // (render_job_record 0x80084de0: 0x8008703c, 0x80086054-0x800860f8; model.cpp). The holes (C, the
            // zonly FSs' IR): the zonly FSs and program 24's FS discard where the material tile marks a hole, program 48's FS does
            // not, so the LOD-0 colour draw is cut by the prepass alone. Program 54's VS computes the position as program
            // 48's; terrain_zonly 2's lies behind it (its height lowered by 0.05, clip z biased), so the prepass depth there
            // is program 54's. Not traced: the CPU code that records both prepass draws for a tile)
            if (opt.depth_passes) {
                Draw z;
                build(progs[lod0 ? kZLod0 : kZLod1], z);
                z.depth_op = VK_COMPARE_OP_LESS;   // (no colour target: LESS, render_job_record 0x800860c8 / 0x800871a4)
                d.depth[0] = d.depth[1] = (int)out.depth_draws.size();
                out.depth_draws.push_back(std::move(z));
                if (lod0) {
                    Draw z2;
                    build(progs[kZLod1], z2);
                    z2.depth_op = VK_COMPARE_OP_LESS;
                    d.prepass2 = (int)out.depth_draws.size();
                    out.depth_draws.push_back(std::move(z2));
                }
                d.depth_write = false, d.depth_op = VK_COMPARE_OP_EQUAL;
            }
            {   // (the env cube's draw of the tile: program 51 / 27 / 3 by its class (every pass draws tera view 0's selection:
                // mirror_draw_26's probe at draw_shape 0x8008f9e4), drawn in the faces whose test it passes (Draw::cube_faces); the render job's LEQUAL with a write, no blend)
                Draw c;
                build(progs[tl.cls == 0 ? kCube0 : tl.cls == 1 ? kCube1 : kCube2], c);
                for (int f = 0; f < 6; f++) st.cube[f][tl.cls] += (tl.faces >> f) & 1;
                if (opt.cube_test) c.cube_faces = tl.faces;
                out.cube_draws.push_back(std::move(c));
            }
            d.fixed_rec = true;
            std::copy(rec, rec + 4, d.rec);
            const bool first = out.draws.empty();
            for (int k = 0; k < 3; k++) {
                out.box_lo[k] = first ? (k == 1 ? tl.lo : k == 0 ? tl.x0 : tl.z0) : std::min(out.box_lo[k], k == 1 ? tl.lo : k == 0 ? tl.x0 : tl.z0);
                out.box_hi[k] = first ? (k == 1 ? tl.hi : k == 0 ? tl.x0 + tl.s : tl.z0 + tl.s)
                                      : std::max(out.box_hi[k], k == 1 ? tl.hi : k == 0 ? tl.x0 + tl.s : tl.z0 + tl.s);
            }
            // (a tile outside the main view (TerrainOptions::frustum_test): not in the main prepass or colour pass; it
            // still casts into the cascades, whose planes (f_8043d720's kinds 5..8) are not applied:
            // STOPGAP(terrain-view-select), and keeps its cube draw)
            if (!tl.main) {
                d.shadow_only = true, d.prepass2 = -1;
                out.draws.push_back(std::move(d));
                st.culled++;
                continue;
            }
            out.draws.push_back(std::move(d));
            st.tiles++, st.lod0 += lod0, st.grid16 += tl.n == 16;
        }
        char line[200];
        std::snprintf(line, sizeof line, "%s: W %.0f m, max level %d, max height %.0f, offset (%.3f, %.3f, %.3f), %zu areas, %zu tiles", sc.scene.c_str(), W,
                      max_level, t.max_height, sc.offset[0], sc.offset[1], sc.offset[2], t.areas.size(), tiles.size());
        st.notes.push_back(line);
    }
    if (opt.cube_test) {
        std::string line = "env cube faces' tiles by class 0 / 1 / 2:";
        for (int f = 0; f < 6; f++) line += " face " + std::to_string(f) + " " + std::to_string(st.cube[f][0]) + " / " + std::to_string(st.cube[f][1]) + " / " + std::to_string(st.cube[f][2]) + (f < 5 ? ";" : "");
        st.notes.push_back(line);
    }
    Buffer buf;
    if (mesh.empty() || !dev.make_buffer(mesh.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, buf))
        return fail("terrain: no mesh buffer");
    std::memcpy(buf.map, mesh.data(), mesh.size());
    // (bounds: the meshes' last vertex and index inside the buffer)
    if (vbase + (uint64_t)nverts * 8 > mesh.size() || ioff16 + 702 * 2 > mesh.size() || ioff32 + 2814 * 2 > mesh.size()) {
        dev.free_buffer(buf);
        return fail("terrain: the meshes past their buffer");
    }
    out.adopt(dev, pool, buf, std::move(images));
    out.terrain = std::move(tt);
    return true;
}

}  // namespace hr
