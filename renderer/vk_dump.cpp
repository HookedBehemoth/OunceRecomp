// The frame dump (vk_dump.h). The copies as gpu/legacy/vk/vk_dump.cpp makes them (a nearest blit of colour into a small
// RGBA32 image of its numeric kind, depth copied as it is), the statistics line and the PNG as it writes them.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include <unordered_set>

#include "vk_dump.h"
#include "vk_fence.h"
#include "os.h"
#include "vk_image.h"
#include "vk_check.h"
#include "vk_pool.h"
#include "vk_internal.h"

namespace hsd {
namespace {

// (the dumped pictures' width, at most: 320; debug.dumpw=<w> another (M4g: patterns finer than a thumbnail holds))
uint32_t dump_width() {
    static const uint32_t w = [] {
        const char* v = dbg_value(SET_DBG_DUMPW);
        const int n = v ? atoi(v) : 0;
        return n >= 16 ? (uint32_t)n : 320u;
    }();
    return w;
}
std::mutex mu;   // (the claimed items, the graveyard)
std::vector<DumpItem*> claimed;
std::vector<std::pair<DumpItem*, uint64_t>> graveyard;   // (unclaimed items of freed lists, and the value they wait for)
uint64_t claimed_value = 0;
int seq = 0;
bool written = false;
std::string dir;
std::atomic<int64_t> st_recorded{0}, st_claims{0};

// (debug.dump=<present>[+<count>]: that many frames from there, in one folder, steps numbered on)
int64_t target() {
    static const int64_t t = [] {
        const char* v = dbg_value(SET_DBG_DUMP);
        return v ? atoll(v) : -1;
    }();
    return t;
}
int64_t frames() {
    static const int64_t n = [] {
        const char* v = dbg_value(SET_DBG_DUMP);
        const char* plus = v ? strchr(v, '+') : nullptr;
        return plus ? std::max(1, atoi(plus + 1)) : 1;
    }();
    return n;
}

int kind_of(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_B8G8R8A8_UINT:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32: case VK_FORMAT_A2R10G10B10_UINT_PACK32: case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16G16_UINT: case VK_FORMAT_R16G16B16A16_UINT: case VK_FORMAT_R32_UINT: case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_A8B8G8R8_UINT_PACK32: return 1;
    case VK_FORMAT_R8_SINT: case VK_FORMAT_R8G8_SINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_B8G8R8A8_SINT:
    case VK_FORMAT_R16_SINT: case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R32G32_SINT: case VK_FORMAT_R32G32B32A32_SINT: case VK_FORMAT_A8B8G8R8_SINT_PACK32: return 2;
    default: return 0;
    }
}

void full_barrier(VkCommandBuffer cb) {   // (the dump's own: a debug aid, not in the validation runs)
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = 1;
    d.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}
void to_general(VkCommandBuffer cb, VkImage image) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    b.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}

/// One target's copy recorded into cb (outside a rendering)
DumpItem* copy(VkCommandBuffer cb, const Target& t, const char* what) {
    const DebugObjects debug_aid;   // (M6b: its copies are not strict's events)
    Image* im = t.im;
    if (!im || im->placeholder || im->samples != VK_SAMPLE_COUNT_1_BIT) return nullptr;
    auto* it = new DumpItem;
    it->cb = cb, it->format = im->format, it->gpu = im->gpu, it->id = im->id;
    it->what = std::string(what) + " #" + std::to_string(im->id);
    it->src_w = std::max(1u, im->width >> t.level), it->src_h = std::max(1u, im->height >> t.level);
    if (!(im->aspect & VK_IMAGE_ASPECT_COLOR_BIT)) {
        if (!(im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) return delete it, nullptr;
        it->w = it->src_w, it->h = it->src_h;
        it->depth_bytes = im->format == VK_FORMAT_D16_UNORM ? 2 : 4;
        it->depth_float = im->format == VK_FORMAT_D32_SFLOAT || im->format == VK_FORMAT_D32_SFLOAT_S8_UINT;
        if (!mem_buffer((uint64_t)it->w * it->h * it->depth_bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, it->buffer,
                        it->buffer_mem, &it->map))
            return delete it, nullptr;
        full_barrier(cb);
        const VkBufferImageCopy c{0, 0, 0, {VK_IMAGE_ASPECT_DEPTH_BIT, t.level, t.layer, 1}, {0, 0, 0}, {it->w, it->h, 1}};
        vkCmdCopyImageToBuffer(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, it->buffer, 1, &c);
        full_barrier(cb);
        return it;
    }
    it->kind = kind_of(im->format);
    it->w = std::min(it->src_w, dump_width());
    it->h = std::max(1u, (uint32_t)((uint64_t)it->src_h * it->w / it->src_w));
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = it->kind == 1 ? VK_FORMAT_R32G32B32A32_UINT : it->kind == 2 ? VK_FORMAT_R32G32B32A32_SINT : VK_FORMAT_R32G32B32A32_SFLOAT;
    ci.extent = {it->w, it->h, 1};
    ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!mem_image(ci, it->image, it->image_mem)) return delete it, nullptr;
    if (!mem_buffer((uint64_t)it->w * it->h * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, it->buffer, it->buffer_mem, &it->map)) {
        mem_image_free(it->image, it->image_mem);
        return delete it, nullptr;
    }
    full_barrier(cb);
    to_general(cb, it->image);
    VkImageBlit b{};
    const bool d3 = im->type == VK_IMAGE_TYPE_3D;
    b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, t.level, d3 ? 0 : t.layer, 1};
    const int32_t z = d3 ? (int32_t)t.layer : 0;
    b.srcOffsets[0] = {0, 0, z};
    b.srcOffsets[1] = {(int32_t)it->src_w, (int32_t)it->src_h, z + 1};
    b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    b.dstOffsets[1] = {(int32_t)it->w, (int32_t)it->h, 1};
    vkCmdBlitImage(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, it->image, VK_IMAGE_LAYOUT_GENERAL, 1, &b, VK_FILTER_NEAREST);
    full_barrier(cb);
    const VkBufferImageCopy c{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {it->w, it->h, 1}};
    vkCmdCopyImageToBuffer(cb, it->image, VK_IMAGE_LAYOUT_GENERAL, it->buffer, 1, &c);
    full_barrier(cb);
    return it;
}

void free_item(DumpItem* it) {
    if (it->buffer) mem_buffer_free(it->buffer, it->buffer_mem), it->buffer = VK_NULL_HANDLE;
    if (it->image) mem_image_free(it->image, it->image_mem), it->image = VK_NULL_HANDLE;
}

uint8_t unit(float v) { return (uint8_t)std::clamp((int)std::lround(v * 255.0f), 0, 255); }

bool write_png(const char* path, const uint8_t* rgba, uint32_t w, uint32_t h) {   // (stored deflate, as vk_replay.cpp's)
    auto crc = [](const uint8_t* p, size_t n, uint32_t c) {
        static uint32_t table[256];
        if (!table[1])
            for (uint32_t i = 0; i < 256; i++) {
                uint32_t k = i;
                for (int j = 0; j < 8; j++) k = k & 1 ? 0xEDB88320u ^ (k >> 1) : k >> 1;
                table[i] = k;
            }
        for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
        return c;
    };
    std::vector<uint8_t> raw;
    raw.reserve((size_t)(w * 3 + 1) * h);
    for (uint32_t y = 0; y < h; y++) {
        raw.push_back(0);
        for (uint32_t x = 0; x < w; x++) raw.insert(raw.end(), rgba + ((size_t)y * w + x) * 4, rgba + ((size_t)y * w + x) * 4 + 3);
    }
    std::vector<uint8_t> z = {0x78, 0x01};
    uint32_t a = 1, b = 0;
    for (uint8_t c : raw) a = (a + c) % 65521, b = (b + a) % 65521;
    for (size_t at = 0; at < raw.size();) {
        const size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back((uint8_t)n), z.push_back((uint8_t)(n >> 8)), z.push_back((uint8_t)~n), z.push_back((uint8_t)(~n >> 8));
        z.insert(z.end(), raw.begin() + (long)at, raw.begin() + (long)(at + n));
        at += n;
    }
    const uint32_t adler = b << 16 | a;
    for (int i = 3; i >= 0; i--) z.push_back((uint8_t)(adler >> (i * 8)));
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    auto be = [](uint32_t v, uint8_t* o) { o[0] = v >> 24, o[1] = v >> 16, o[2] = v >> 8, o[3] = v; };
    auto chunk = [&](const char* type, const uint8_t* d, size_t n) {
        uint8_t hdr[8];
        be((uint32_t)n, hdr);
        std::memcpy(hdr + 4, type, 4);
        fwrite(hdr, 1, 8, f);
        if (n) fwrite(d, 1, n, f);
        uint8_t c[4];
        be(crc(d, n, crc((const uint8_t*)type, 4, 0xFFFFFFFFu)) ^ 0xFFFFFFFFu, c);
        fwrite(c, 1, 4, f);
    };
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    fwrite(sig, 1, 8, f);
    uint8_t ihdr[13] = {};
    be(w, ihdr), be(h, ihdr + 4);
    ihdr[8] = 8, ihdr[9] = 2;
    chunk("IHDR", ihdr, 13);
    chunk("IDAT", z.data(), z.size());
    chunk("IEND", nullptr, 0);
    return fclose(f) == 0;
}

/// The item's line (vk_dump.cpp write_item's) and its PNG
void write_item(DumpItem& it, int n_seq) {
    mem_invalidate(it.buffer_mem);
    std::vector<float> depth;
    const void* map = it.map;
    if (it.depth_bytes) {   // (depth in red, green and blue, scaled to at most 320 wide)
        const uint32_t w = std::min(it.src_w, dump_width()), h = std::max(1u, (uint32_t)((uint64_t)it.src_h * w / it.src_w));
        depth.assign((size_t)w * h * 4, 1.0f);
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) {
                const size_t at = (size_t)(y * it.src_h / h) * it.src_w + (size_t)x * it.src_w / w;
                float v;
                if (it.depth_bytes == 2) v = ((const uint16_t*)it.map)[at] / 65535.0f;
                else if (it.depth_float) std::memcpy(&v, (const uint8_t*)it.map + at * 4, 4);
                else v = (((const uint32_t*)it.map)[at] & 0xFFFFFF) / 16777215.0f;
                float* o = &depth[((size_t)y * w + x) * 4];
                o[0] = o[1] = o[2] = v;
            }
        it.w = w, it.h = h, map = depth.data();
    }
    const size_t n = (size_t)it.w * it.h;
    std::vector<uint8_t> rgba(n * 4, 255);
    char line[1024];
    if (it.kind == 0) {
        const float* p = (const float*)map;
        int64_t nan = 0, inf = 0, finite = 0;
        double sum[4]{}, mx[4] = {-1e30, -1e30, -1e30, -1e30}, mn[4] = {1e30, 1e30, 1e30, 1e30};
        for (size_t i = 0; i < n; i++) {
            const float* q = p + i * 4;
            bool bn = false, bi = false;
            for (int c = 0; c < 4; c++) bn |= std::isnan(q[c]), bi |= std::isinf(q[c]);
            if (bn || bi) {
                nan += bn, inf += bi && !bn;
                continue;
            }
            finite++;
            for (int c = 0; c < 4; c++) sum[c] += q[c], mx[c] = std::max(mx[c], (double)q[c]), mn[c] = std::min(mn[c], (double)q[c]);
        }
        const bool hdr = std::max({mx[0], mx[1], mx[2]}) > 1.0;
        for (size_t i = 0; i < n; i++)
            for (int c = 0; c < 3; c++) {
                const float v = std::max(p[i * 4 + c], 0.0f);
                rgba[i * 4 + c] = std::isnan(v) ? 255 : unit(hdr ? v / (1.0f + v) : v);
            }
        const double f = finite ? 1.0 / (double)finite : 0.0;
        std::snprintf(line, sizeof line,
                      "vk: dump %03d %s: tex %#llx format %d %ux%u: NaN %lld, Inf %lld of %lld; mean %.4g %.4g %.4g %.4g, "
                      "min %.4g %.4g %.4g %.4g, max %.4g %.4g %.4g %.4g",
                      n_seq, it.what.c_str(), (unsigned long long)it.gpu, (int)it.format, it.src_w, it.src_h, (long long)nan,
                      (long long)inf, (long long)n, sum[0] * f, sum[1] * f, sum[2] * f, sum[3] * f, mn[0], mn[1], mn[2], mn[3],
                      mx[0], mx[1], mx[2], mx[3]);
    } else {
        const int32_t* p = (const int32_t*)map;
        int64_t mx[4] = {INT64_MIN, INT64_MIN, INT64_MIN, INT64_MIN}, mn[4] = {INT64_MAX, INT64_MAX, INT64_MAX, INT64_MAX}, nz = 0;
        auto val = [&](size_t i, int c) { return it.kind == 1 ? (int64_t)(uint32_t)p[i * 4 + c] : (int64_t)p[i * 4 + c]; };
        for (size_t i = 0; i < n; i++) {
            bool z = false;
            for (int c = 0; c < 4; c++) mx[c] = std::max(mx[c], val(i, c)), mn[c] = std::min(mn[c], val(i, c)), z |= c < 3 && val(i, c);
            nz += z;
        }
        for (size_t i = 0; i < n; i++)
            for (int c = 0; c < 3; c++) rgba[i * 4 + c] = (uint8_t)((val(i, c) - mn[c]) * 255 / std::max<int64_t>(1, mx[c] - mn[c]));
        std::snprintf(line, sizeof line,
                      "vk: dump %03d %s: tex %#llx format %d %ux%u: %s, %lld of %lld texels not zero; min %lld %lld %lld %lld, "
                      "max %lld %lld %lld %lld",
                      n_seq, it.what.c_str(), (unsigned long long)it.gpu, (int)it.format, it.src_w, it.src_h,
                      it.kind == 1 ? "uint" : "sint", (long long)nz, (long long)n, (long long)mn[0], (long long)mn[1], (long long)mn[2],
                      (long long)mn[3], (long long)mx[0], (long long)mx[1], (long long)mx[2], (long long)mx[3]);
    }
    logf("%s", line);
    char path[1024];
    std::snprintf(path, sizeof path, "%s/%03d_%s_%llx.png", dir.c_str(), n_seq, it.what.c_str(), (unsigned long long)it.gpu);
    for (char* c = path + dir.size() + 1; *c; c++)
        if (*c == ' ' || *c == ':' || *c == '/') *c = '_';
    write_png(path, rgba.data(), it.w, it.h);
    // (debug.dumpraw= a float item's values beside its PNG, <name>.f32: u32 width, u32 height, then RGBA32F rows; the
    // dark values of HDR targets that the PNG rounds to 0. With dumpw:4096, the full-resolution dump tools/direct_picture_check.py packs)
    static const bool raw = dbg(SET_DBG_DUMPRAW);
    const char* png = std::strrchr(path, '/') + 1;
    char rawname[1024] = "";
    if (raw) {   // (M6b: depth too, as the frozen back end's RX_VK_DUMP_RAW writes it: its value in R, G and B; integer
                 // formats as their RGBA32 rows, .u32 / .s32)
        std::snprintf(rawname, sizeof rawname, "%s", png);
        std::snprintf(rawname + std::strlen(rawname) - 4, 5, it.kind == 1 ? ".u32" : it.kind == 2 ? ".s32" : ".f32");
        const std::string rp = dir + "/" + rawname;
        if (FILE* f = fopen(rp.c_str(), "wb")) {
            const uint32_t wh[2] = {it.w, it.h};
            fwrite(wh, 4, 2, f);
            fwrite(map, 16, n, f);
            fclose(f);
        }
    }
    static FILE* index = nullptr;   // (one dump per run)
    if (!index) {
        index = fopen((dir + "/index.tsv").c_str(), "w");
        if (index) std::fprintf(index, "step\tls\tlist_kind\tlr\trt\tprog\tatt\timage\tgpu\tformat\tsrc_w\tsrc_h\tw\th\tpng\traw\tlevel\tlayer\n");
    }
    if (index) {
        std::fprintf(index, "%d\t%u\t%u\t%#llx\t%llu\t%016llx\t%s%d\t%u\t%#llx\t%d\t%u\t%u\t%u\t%u\t%s\t%s\t%u\t%u\n", n_seq, it.ls, it.list_kind,
                     (unsigned long long)it.lr, (unsigned long long)it.rt, (unsigned long long)it.prog, it.att < 0 ? "d" : "c", it.att < 0 ? 0 : it.att,
                     it.id, (unsigned long long)it.gpu, (int)it.format, it.src_w, it.src_h, it.w, it.h, png, rawname, it.level, it.layer);
        fflush(index);
    }
}


// ---- debug.texdump ----
// A file per image: an 80-byte header (le) "HSTEX1\0\0", u32 Vulkan format, u32 NVN format, u32 image type (0 1D, 1 2D,
// 2 3D), u32 width, height, depth, levels, layers, block width, block height, bytes per block as copied, aspect (1 colour,
// 2 depth), u32 image id, u32 the first texture id that named it, u64 guest address, 8 zero bytes; then a u64 offset and
// u64 size per level (offsets from the file's start, 256-aligned); then the levels, each its layers (or depth slices) of
// tightly packed block rows
struct TexItem {
    VkBuffer buffer = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    void* map = nullptr;
    std::vector<uint8_t> header;
    uint64_t data = 0;   // (the bytes copied)
    uint32_t image = 0;
};
std::mutex tex_mu;
std::vector<TexItem> tex_items;
std::vector<TexdumpUse> tex_jobs;   // (jobs' noted textures, waiting for their caller's rendering to end)
std::unordered_set<uint32_t> tex_images;   // (images copied or refused)
uint64_t tex_bytes = 0;
bool tex_written = false;
int64_t tex_target() {
    static const int64_t t = [] {
        const char* v = dbg_value(SET_DBG_TEXDUMP);
        return v ? atoll(v) : -1;
    }();
    return t;
}

// (an image's texels copied into a new buffer, kept for texdump_present; tex_mu held)
void copy_image(VkCommandBuffer cb, uint32_t id, bool asset_too = false) {
    const DebugObjects debug_aid;
    constexpr uint64_t kTotal = 2048ull << 20;
    const Image* im = pool_image(id);
    if (!im || im->placeholder || (im->asset && !asset_too) || im->samples != VK_SAMPLE_COUNT_1_BIT || !im->image) return;
    if (!tex_images.insert(im->id).second) return;
    const bool depth = !(im->aspect & VK_IMAGE_ASPECT_COLOR_BIT);
    if (depth && !(im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT)) return;
    const uint32_t bpb = depth ? (im->format == VK_FORMAT_D16_UNORM ? 2u : 4u) : (uint32_t)im->bpb;
    const uint32_t bw = depth ? 1u : (uint32_t)std::max(1, im->bw), bh = depth ? 1u : (uint32_t)std::max(1, im->bh);
    if (!bpb) return;
    const bool d3 = im->type == VK_IMAGE_TYPE_3D;
    const uint64_t head = 80 + 16ull * im->levels;
    std::vector<uint64_t> off(im->levels), size(im->levels);
    uint64_t at = (head + 255) & ~255ull, data = 0;
    for (uint32_t lv = 0; lv < im->levels; lv++) {
        const uint32_t w = std::max(1u, im->width >> lv), h = std::max(1u, im->height >> lv), d = d3 ? std::max(1u, im->depth >> lv) : 1u;
        size[lv] = (uint64_t)((w + bw - 1) / bw) * ((h + bh - 1) / bh) * d * (d3 ? 1 : im->layers) * bpb;
        off[lv] = at;
        at = (at + size[lv] + 255) & ~255ull;
    }
    data = at;
    if (tex_bytes + data > kTotal) {
        logf("direct: texdump: image #%u (%llu bytes) not copied: over %llu MB", im->id, (unsigned long long)data,
             (unsigned long long)(kTotal >> 20));
        return;
    }
    TexItem it;
    it.image = im->id, it.data = data;
    if (!mem_buffer(data, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, it.buffer, it.mem, &it.map)) {
        logf("direct: texdump: image #%u: no buffer of %llu bytes", im->id, (unsigned long long)data);
        return;
    }
    tex_bytes += data;
    std::vector<VkBufferImageCopy> regions;
    for (uint32_t lv = 0; lv < im->levels; lv++) {
        VkBufferImageCopy c{};
        c.bufferOffset = off[lv];
        c.imageSubresource = {depth ? (VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT : (VkImageAspectFlags)VK_IMAGE_ASPECT_COLOR_BIT, lv, 0,
                              d3 ? 1u : im->layers};
        c.imageExtent = {std::max(1u, im->width >> lv), std::max(1u, im->height >> lv), d3 ? std::max(1u, im->depth >> lv) : 1u};
        regions.push_back(c);
    }
    full_barrier(cb);
    vkCmdCopyImageToBuffer(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, it.buffer, (uint32_t)regions.size(), regions.data());
    full_barrier(cb);
    it.header.assign(head, 0);
    uint8_t* hp = it.header.data();
    std::memcpy(hp, "HSTEX1\0\0", 8);
    const uint32_t words[14] = {(uint32_t)im->format, (uint32_t)im->nvn_format, (uint32_t)im->type, im->width, im->height, im->depth,
                                im->levels, im->layers, bw, bh, bpb, depth ? 2u : 1u, im->id, id};
    std::memcpy(hp + 8, words, sizeof words);
    std::memcpy(hp + 64, &im->gpu, 8);
    for (uint32_t lv = 0; lv < im->levels; lv++) std::memcpy(hp + 80 + 16 * lv, &off[lv], 8), std::memcpy(hp + 88 + 16 * lv, &size[lv], 8);
    tex_items.push_back(std::move(it));
}

}  // namespace

void texdump_job(const TexdumpUse& u) {
    std::lock_guard lk(tex_mu);
    tex_jobs.push_back(u);
}

/// debug.texdumpid (diagnosis): at the texdump's present, at the first rendering that ends, each listed pool texture (a hex
/// id, or a u32 handle read at a GPU address + offset, e.g. a handle a storage buffer holds) logged with pool_describe and
/// copied as debug.texdump's images are, asset textures included
void texdump_ids(VkCommandBuffer cb) {
    static bool done = false;
    if (done || tex_target() < 0 || (int64_t)present_count() != tex_target()) return;
    done = true;
    const char* v = dbg_value(SET_DBG_TEXDUMPID);
    for (const char* p = v; p && *p;) {
        char* e = nullptr;
        const uint64_t a = std::strtoull(p, &e, 16);
        if (e == p) break;
        uint32_t h = (uint32_t)a;
        char src[80];
        std::snprintf(src, sizeof src, "id %#llx", (unsigned long long)a);
        if (*e == '+') {
            const uint64_t off = std::strtoull(e + 1, &e, 16);
            h = 0;
            const bool ok = host->nvn_read(a + off, &h, 4);
            std::snprintf(src, sizeof src, "the u32 at %#llx+%#llx%s", (unsigned long long)a, (unsigned long long)off, ok ? "" : " (not readable)");
        }
        char d[400];
        pool_describe(h & 0xFFFFF, d, sizeof d);
        logf("direct: texdumpid: %s: handle %#x (id %u, sampler %u): %s", src, h, h & 0xFFFFF, h >> 20, d);
        if (h & 0xFFFFF) {
            std::lock_guard lk(tex_mu);
            copy_image(cb, h & 0xFFFFF, true);
        }
        p = *e == ',' ? e + 1 : e;
        if (*e && *e != ',') break;
    }
}

void texdump_pass(List* l, VkCommandBuffer cb) {
    if (l->pass.n) texdump_ids(cb);
    std::vector<TexdumpUse> uses;
    uses.swap(l->texdump);
    if (tex_target() >= 0 && l->pass.n) {
        std::lock_guard lk(tex_mu);
        for (size_t i = 0; i < tex_jobs.size();)
            if (tex_jobs[i].format == l->pass.color[0].format && tex_jobs[i].w == l->pass.w && tex_jobs[i].h == l->pass.h)
                uses.push_back(tex_jobs[i]), tex_jobs[i] = tex_jobs.back(), tex_jobs.pop_back();
            else
                i++;
    }
    if (uses.empty()) return;
    for (const TexdumpUse& u : uses) {
        std::lock_guard lk(tex_mu);
        copy_image(cb, u.handle & 0xFFFFF);
    }
}

namespace {
// ---- debug.ubopeek ----
struct PeekItem {
    const List* list = nullptr;
    bool secondary = false;
    int format = 0;
    uint32_t w = 0, h = 0;
    VkBuffer src = VK_NULL_HANDLE;
    VkDeviceSize off = 0, size = 0;
    std::vector<uint8_t> cpu;
    std::string name;
    VkBuffer dst = VK_NULL_HANDLE;
    Mem* mem = nullptr;
    void* map = nullptr;
};
std::mutex peek_mu;
std::vector<PeekItem> peek_noted, peek_copied;
uint64_t peek_last = 0;
}  // namespace

void ubopeek_note(const List* l, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize size, const std::vector<uint8_t>& cpu, const char* name) {
    PeekItem it;
    it.list = l, it.secondary = l->secondary, it.format = l->pass.n ? (int)l->pass.color[0].format : -1, it.w = l->pass.w, it.h = l->pass.h;
    it.src = buffer, it.off = offset, it.size = size, it.cpu = cpu, it.name = name;
    std::lock_guard lk(peek_mu);
    peek_noted.push_back(std::move(it));
    peek_last = present_count();
}

void ubopeek_pass(const List* l, VkCommandBuffer cb) {
    std::lock_guard lk(peek_mu);
    if (peek_noted.empty()) return;
    const int format = l->pass.n ? (int)l->pass.color[0].format : -1;
    for (size_t i = 0; i < peek_noted.size();) {
        PeekItem& it = peek_noted[i];
        const bool here = it.list == l || (it.secondary && !l->secondary && it.format == format && it.w == l->pass.w && it.h == l->pass.h);
        if (!here) {
            i++;
            continue;
        }
        if (it.src && mem_buffer(it.size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, it.dst, it.mem, &it.map)) {
            full_barrier(cb);
            const VkBufferCopy r{it.off, 0, it.size};
            static const PFN_vkCmdCopyBuffer copy = (PFN_vkCmdCopyBuffer)vkGetDeviceProcAddr(dev.device, "vkCmdCopyBuffer");
            copy(cb, it.src, it.dst, 1, &r);
            full_barrier(cb);
        }
        peek_copied.push_back(std::move(it));
        peek_noted[i] = std::move(peek_noted.back());
        peek_noted.pop_back();
    }
}

void ubopeek_present(uint64_t present) {
    std::vector<PeekItem> items, left;
    {
        std::lock_guard lk(peek_mu);
        if ((peek_copied.empty() && peek_noted.empty()) || present < peek_last + 3) return;
        items.swap(peek_copied), left.swap(peek_noted);
    }
    const bool done = sync_wait_value(sync_pushed(), 10'000'000'000ull);
    os_mkdir("ubopeek");
    for (const PeekItem& it : left) logf("direct: ubopeek: %s: not copied (no rendering like its own ended)", it.name.c_str());
    for (PeekItem& it : items) {
        char path[256];
        std::snprintf(path, sizeof path, "ubopeek/%s.cpu", it.name.c_str());
        if (FILE* f = fopen(path, "wb")) fwrite(it.cpu.data(), 1, it.cpu.size(), f), fclose(f);
        if (!it.dst || !done) {
            logf("direct: ubopeek: %s: %s", it.name.c_str(), !it.src ? "no region buffer (not copied)" : !it.dst ? "no readback buffer" : "the GPU did not finish in 10 s");
            if (it.dst) mem_buffer_free(it.dst, it.mem);
            continue;
        }
        mem_invalidate(it.mem);
        const uint8_t* g = (const uint8_t*)it.map;
        std::snprintf(path, sizeof path, "ubopeek/%s.gpu", it.name.c_str());
        if (FILE* f = fopen(path, "wb")) fwrite(g, 1, it.size, f), fclose(f);
        uint32_t words = 0;
        char first[400];
        int k = 0;
        first[0] = 0;
        for (VkDeviceSize o = 0; o + 4 <= it.size && o + 4 <= it.cpu.size(); o += 4)
            if (std::memcmp(g + o, it.cpu.data() + o, 4)) {
                if (words++ < 8 && k < 300) {
                    float a, b;
                    std::memcpy(&a, g + o, 4), std::memcpy(&b, it.cpu.data() + o, 4);
                    k += std::snprintf(first + k, sizeof first - k, " +%#llx gpu %g cpu %g;", (unsigned long long)o, a, b);
                }
            }
        logf("direct: ubopeek: %s: %llu bytes, %u words differ between the GPU's copy and the CPU's bytes at the draw%s%s", it.name.c_str(),
             (unsigned long long)it.size, words, words ? ":" : "", first);
        mem_buffer_free(it.dst, it.mem);
    }
}

namespace {
struct ProgWant { uint64_t key; int64_t from; bool done; };
std::vector<ProgWant>& prog_wants() {
    static std::vector<ProgWant> w = [] {
        std::vector<ProgWant> out;
        const char* v = dbg_value(SET_DBG_TEXDUMPPROG);
        const int64_t t = tex_target();
        for (const char* p = v; p && *p;) {
            char* e = nullptr;
            ProgWant x{std::strtoull(p, &e, 16), t >= 0 ? t : 0, false};
            if (e == p) break;
            if (*e == '@') x.from = std::strtoll(e + 1, &e, 10);
            out.push_back(x);
            p = *e == ',' ? e + 1 : e;
            if (*e && *e != ',') break;
        }
        return out;
    }();
    return w;
}
}  // namespace

bool texdump_prog_first(const uint64_t* keys, int n) {
    std::vector<ProgWant>& w = prog_wants();
    if (w.empty()) return false;
    const int64_t now = (int64_t)present_count();
    std::lock_guard lk(tex_mu);
    for (ProgWant& x : w)
        for (int i = 0; i < n; i++)
            if (!x.done && keys[i] && keys[i] == x.key && now >= x.from) {
                x.done = true;
                logf("direct: texdump: program %016llx's first use at or after present %lld: present %lld", (unsigned long long)x.key,
                     (long long)x.from, (long long)now);
                return true;
            }
    return false;
}

void texdump_dispatch(VkCommandBuffer cb, uint64_t key, const uint32_t* handles, int n) {
    std::lock_guard lk(tex_mu);
    for (int i = 0; i < n; i++) {
        const uint32_t id = handles[i] & 0xFFFFF;
        if (!id) continue;
        char e[320];
        pool_describe(id, e, sizeof e);
        logf("direct: texdump: dispatch %016llx at present %llu samples %#x (%s)", (unsigned long long)key, (unsigned long long)present_count(),
             handles[i], e);
        copy_image(cb, id);
    }
}

void texdump_present(uint64_t present) {
    const int64_t t = std::max<int64_t>(tex_target(), prog_wants().empty() ? -1 : 0);
    if (t < 0 || (int64_t)present < t + 3) return;
    std::vector<TexItem> items;
    {
        std::lock_guard lk(tex_mu);
        if (tex_items.empty() || (tex_written && (int64_t)present % 60)) return;   // (after the first: pending copies once a second)
        items.swap(tex_items);
        tex_written = true;
    }
    const bool done = sync_wait_value(sync_pushed(), 10'000'000'000ull);
    os_mkdir("texdump");
    uint64_t total = 0;
    for (TexItem& it : items) {
        if (done) {
            mem_invalidate(it.mem);
            char path[64];
            std::snprintf(path, sizeof path, "texdump/img%u.bin", it.image);
            if (FILE* f = fopen(path, "wb")) {
                fwrite(it.header.data(), 1, it.header.size(), f);
                const uint64_t pad = ((it.header.size() + 255) & ~255ull) - it.header.size();
                static const uint8_t zero[256]{};
                fwrite(zero, 1, pad, f);
                fwrite((const uint8_t*)it.map + it.header.size() + pad, 1, it.data - it.header.size() - pad, f);
                fclose(f);
                total += it.data;
            }
        }
        mem_buffer_free(it.buffer, it.mem);
    }
    logf("direct: texdump: %zu images, %llu bytes written to texdump/%s", items.size(), (unsigned long long)total,
         done ? "" : " (not: the GPU did not finish in 10 s)");
}

namespace {
}  // namespace

/// The item's pass, for the index
void note(DumpItem* it, const List* l, int att) {
    it->ls = l->serial, it->list_kind = l->info.kind, it->lr = l->info.lr, it->rt = l->pass.set_rt_at, it->prog = l->pass.last_prog, it->att = att;
    const Target& t = att < 0 ? l->pass.depth : l->pass.color[att];
    it->level = t.level, it->layer = t.layer;
}

namespace {
bool dump_window() {
    const int64_t t = target();
    if (t < 0 || written) return false;
    const int64_t p = (int64_t)present_count();
    return p >= t - 2 && p < t + frames();
}
}  // namespace

bool dump_recording() { return dump_window() || fence_recording(); }

void dump_pass(List* l, VkCommandBuffer cb) {
    fence_pass(l, cb);
    if (!dump_window()) return;
    char what[96];
    for (int i = 0; i < l->pass.n; i++)
        if (l->pass.color[i].view) {
            std::snprintf(what, sizeof what, "pass c%d prog %016llx list %s rt %llu", i, (unsigned long long)l->pass.last_prog,
                          l->info.kind == GPU_LIST_GATE ? "gate" : l->info.kind == GPU_LIST_LAYER ? "layer" : "other",
                          (unsigned long long)l->pass.set_rt_at);
            if (DumpItem* it = copy(cb, l->pass.color[i], what)) note(it, l, i), l->dumps.push_back(it), st_recorded++;
        }
    if (l->pass.depth.view) {
        std::snprintf(what, sizeof what, "pass depth prog %016llx rt %llu", (unsigned long long)l->pass.last_prog,
                      (unsigned long long)l->pass.set_rt_at);
        if (DumpItem* it = copy(cb, l->pass.depth, what)) note(it, l, -1), l->dumps.push_back(it);
    }
}

bool dump_claim(const std::vector<DumpItem*>& items, uint64_t frame) {
    const bool fenced = fence_claim(items, frame);   // (hr.compare's items, vk_fence.cpp)
    const int64_t t = target();
    if (t < 0 || written || (int64_t)frame < t || (int64_t)frame >= t + frames()) return fenced;
    std::lock_guard lk(mu);
    st_claims++;
    for (DumpItem* it : items)
        if (!it->claimed && !it->fence) it->claimed = true, claimed.push_back(it);
    return true;
}

void dump_sent(uint64_t value) {
    fence_sent(value);
    std::lock_guard lk(mu);
    claimed_value = std::max(claimed_value, value);
}

void dump_present(uint64_t present) {
    fence_present(present);
    texdump_present(present);
    ubopeek_present(present);
    const int64_t t = target();
    {
        std::lock_guard lk(mu);
        for (size_t i = 0; i < graveyard.size();)
            if (sync_completed() >= graveyard[i].second) {
                free_item(graveyard[i].first);
                delete graveyard[i].first;
                graveyard[i] = graveyard.back(), graveyard.pop_back();
            } else {
                i++;
            }
    }
    if (t < 0 || written || (int64_t)present < t + frames() + 2) return;   // (its submissions sent by then: some are held at waits)
    uint64_t v;
    std::vector<DumpItem*> items;
    {
        std::lock_guard lk(mu);
        v = claimed_value;
        items.swap(claimed);
    }
    sync_wait_value(v, UINT64_MAX);
    const char* d = dbg_value(SET_DBG_DUMPDIR);
    dir = std::string(d ? d : ".") + "/dump_" + std::to_string(t);
    os_mkdir(dir.c_str());
    logf("vk: dumping the frame after present %lld to %s (direct: %lld frames, %zu items; %lld recorded, %lld submissions "
         "claimed)", (long long)t, dir.c_str(), (long long)frames(), items.size(), (long long)st_recorded.load(), (long long)st_claims.load());
    for (DumpItem* it : items) {
        write_item(*it, seq++);
        free_item(it);   // (the struct stays: its list may still name it)
    }
    logf("vk: dump of the frame after present %lld: %d steps so far", (long long)t, seq);
    written = true;
}

void dump_free(std::vector<DumpItem*>& items) {
    if (items.empty()) return;
    std::lock_guard lk(mu);
    const uint64_t v = sync_pushed();
    for (DumpItem* it : items)
        if (!it->claimed) graveyard.push_back({it, v});
    items.clear();
}

bool dump_write_png(const char* path, const uint8_t* rgba, uint32_t w, uint32_t h) { return write_png(path, rgba, w, h); }

}  // namespace hsd
