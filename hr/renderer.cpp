// The renderer (renderer.h).
#include "renderer.h"
#include "stand_in.h"
#include "ss_shadow_port.h"

#include <vulkan/utility/vk_format_utils.h>

#include "../renderer/api/nvn_api.h"

#include <set>
#include <tuple>

#include <algorithm>
#include <cmath>
#include <bit>
#include <limits>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <memory>
#include <functional>
#include <map>
#include <mutex>
#include <unordered_map>

#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "layouts.h"
#include "agl/agl_Draw.h"
#include "agl/agl_PrimitiveShape.h"
#include "compute_bind_sink.h"
#include "pass_draw_sink.h"
#include "agl/agl_ViewFrustumCluster.h"
#include "nn/util/util_Arithmetic.h"
#include "terrain_port.h"
#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_OcclusionQuery.h"
#include "gsys/gsys_CameraAlpha.h"
#include "gsys/gsys_Cull.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_Ssao.h"
#include "cull_shapes_port.h"
#include "port_check.h"
#include "select.h"
#include "vfx_port.h"
#include "job_record_port.h"
#include "queue_jobs_port.h"
#include "task_prep_spv.h"
#include "list_sort_spv.h"
#include "slot_sum_spv.h"
#include "draw_id_spv.h"
#include "tonemap_spv.h"
#include "view_occluder.h"
#include "terrain_records.h"
#include "terrain.h"
#include "model_setup_port.h"
#include "foliage_port.h"
#include "../renderer/vk_barrier.h"
#include "water_port.h"

namespace hr {

namespace {
namespace sp = Shader::Backend::SPIRV;
constexpr VkDeviceSize kArena = 64u << 20;
// (kept free at the arena's end: a bank read with a register offset (no bound in the translation) of up to 64 KB, or a
// shader reading somewhat past the bytes given, stays inside the buffer even for the last allocation)
constexpr VkDeviceSize kArenaTail = 1u << 20;
constexpr VkFormat kHalfFormat = VK_FORMAT_B10G11R11_UFLOAT_PACK32;   // (gsys_color_buffer's: Renderer::create)
// (ZOO-ONLY: the slot of one subgroup's float adds (translate.h translate_compute ordered_adds); the analyses
// add below gsys_user1 +0x90, checked where the slots are summed)
constexpr uint32_t kSlotBytes = 0x100;
constexpr uint32_t kBank = 0x1000;   // (a driver bank's bytes: c0, c2)
constexpr uint32_t kSsboTable[2] = {0x110, 0x510};   // (c0's storage-buffer table, by NVN stage: vertex, fragment)
constexpr uint32_t kSsboTask = 0x670, kSsboMesh = 0x770;   // (and NVN's task (6) and mesh (7) stages)
constexpr uint32_t kPushBytes = sp::UNIFORM_TABLE_PUSH_OFFSET + 8 * sp::UNIFORM_TABLE_SLOTS;
/// draw_deformable_model 0x80435bc0: the Ground stage drawer (TeraTerrain's shapes' draw_shape delegate, its +0x30 slot)
constexpr uint64_t kDrawDeformableModel = 0x80435bc0;
static_assert(sp::UNIFORM_TABLE_PUSH_OFFSET == 120, "the push layout renderer/vk_shader.h kTablePush has");

/// Bump allocations in the frame's arena (host-visible; also mapped in the window table, so a storage buffer in it has
/// a guest address)
struct Arena {
    const Buffer& b;
    uint64_t guest;
    VkDeviceSize at = 0;
    bool full = false;
    struct A {
        uint8_t* map = nullptr;
        VkDeviceAddress addr = 0;
        uint64_t guest = 0;
    };
    // (where the writes of an allocation that does not fit go: one block each, kept to the arena's end, as a caller
    // can still hold an earlier one's pointer (bind_banks fills c0's table after later allocations))
    std::vector<std::unique_ptr<uint8_t[]>> sink;
    // (identical read-only bytes within a frame (uniform blocks, storage buffers: every draw's camera and environment)
    // share one allocation: by content and size, checked byte for byte against a host copy (the arena is write-combined
    // device memory: reading it back for the comparison was 90 % of a scene's CPU time))
    struct Shared {
        A a;
        std::vector<uint8_t> bytes;
    };
    std::unordered_multimap<uint64_t, Shared> shared;
    uint64_t saved = 0;
    static uint64_t content_hash(const std::vector<uint8_t>& bytes, size_t n) {
        // (four independent 8-byte lanes (32 bytes a step), the rest byte-wise; a bucket's candidates are compared in full)
        constexpr uint64_t k = 0x9e3779b97f4a7c15ull;
        uint64_t l[4] = {0xcbf29ce484222325ull ^ n, k, k * 3, k * 5};
        const size_t steps = bytes.size() / 32;
        const uint8_t* p = bytes.data();
        for (size_t i = 0; i < steps; i++)
            for (int j = 0; j < 4; j++) {
                uint64_t w;
                std::memcpy(&w, p + 32 * i + 8 * j, 8);
                l[j] = (l[j] ^ w) * k;
                l[j] ^= l[j] >> 31;
            }
        uint64_t h = l[0] ^ (l[1] * 3) ^ (l[2] * 5) ^ (l[3] * 7);
        for (size_t i = 32 * steps; i < bytes.size(); i++) h = (h ^ p[i]) * 0x100000001b3ull;
        return h;
    }
    A alloc_shared(const std::vector<uint8_t>& bytes, size_t n) {
        const uint64_t h = content_hash(bytes, n);
        const size_t want = (n + 255) & ~size_t(255);
        auto [lo, hi] = shared.equal_range(h);
        for (auto it = lo; it != hi; ++it)
            if (it->second.bytes == bytes) {
                saved += want;
                return it->second.a;
            }
        A a = alloc(n);
        std::memcpy(a.map, bytes.data(), bytes.size());
        if (!full) shared.emplace(h, Shared{a, bytes});
        return a;
    }
    A alloc(size_t n) {
        n = (n + 255) & ~size_t(255);
        if (at + n + kArenaTail > b.size) {
            // (full: the bytes go to a host-side sink and the address given is the arena's start. The caller must not
            // submit a draw that uses it (render stops at the first draw that overflows). Wrapping round instead overwrote
            // the zero bank at the start, and a draw reading a garbage address through it faulted the GPU: a device loss
            // and a GPU reset that took the desktop with it)
            full = true;
            sink.push_back(std::make_unique<uint8_t[]>(n));   // (value-initialised: zeros)
            return A{sink.back().get(), b.address, guest};
        }
        A a{b.map + at, b.address + at, guest + at};
        std::memset(a.map, 0, n);
        at += n;
        return a;
    }
};

// ---- the draw range checks (always on) ----------------------------------------------------------------------------
// (an indexed draw whose index range lies outside its bound index buffer, or whose vertices (base vertex + the largest
// index of the range) outside a bound vertex stream, reads unmapped GPU memory: a page fault, a ring timeout, a GPU
// reset. Each is checked before the draw is recorded; a failing one aborts with what it was. The draws are one
// instance with vertex-rate streams only (no instance buffer); the uniform blocks are arena allocations of the size
// the program reads (Arena::alloc_shared(bytes, max(size, used))) and a full arena stops the draw before it is
// recorded, so their ranges hold by construction)
[[noreturn]] void draw_range_fail(const char* where, const std::string& label, const char* what, uint64_t a, uint64_t b) {
    std::fprintf(stderr, "hr: draw range check failed at %s (%s): %s (%llu > %llu)\n", where, label.c_str(), what, (unsigned long long)a,
                 (unsigned long long)b);
    std::fflush(stderr);
    std::abort();
}

/// The largest index of indices [first, first + count) at byte index_off of host (0xffff / 0xffffffff restarts
/// skipped when restart), cached by range
uint32_t draw_range_max_index(const uint8_t* host, uint64_t index_off, VkIndexType t, uint32_t first, uint32_t count, bool restart) {
    static std::mutex lock;
    static std::unordered_map<uint64_t, uint32_t> cache;
    const uint32_t size = t == VK_INDEX_TYPE_UINT32 ? 4 : t == VK_INDEX_TYPE_UINT8_EXT ? 1 : 2;
    uint64_t key = (uint64_t)(uintptr_t)host * 0x9e3779b97f4a7c15ull;
    key ^= (index_off + (uint64_t)first * size) * 0xff51afd7ed558ccdull;
    key ^= ((uint64_t)count << 3 | size << 1 | (restart ? 1 : 0)) * 0xc4ceb9fe1a85ec53ull;
    std::lock_guard<std::mutex> l(lock);
    if (const auto it = cache.find(key); it != cache.end()) return it->second;
    uint32_t mx = 0;
    const uint8_t* p = host + index_off + (uint64_t)first * size;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t v = 0;
        std::memcpy(&v, p + (uint64_t)i * size, size);
        if (restart && v == (size == 4 ? 0xffffffffu : size == 2 ? 0xffffu : 0xffu)) continue;
        mx = std::max(mx, v);
    }
    return cache[key] = mx;
}

/// An indexed draw of a model's data buffer: indices [first, first + count) at index_off, vertices base_vertex + index
/// through the streams fetch[i] the program loads (loads: bit i)
void check_draw_indexed(const char* where, const std::string& label, const GpuModel& model, uint64_t index_off, VkIndexType t, uint32_t first,
                        uint32_t count, int32_t base_vertex, const VertexFetch* fetch, uint32_t loads, bool restart) {
    if (count == 0) return;
    // (the indices on the host: the model's file bytes, else (the terrain's) the buffer's own mapping)
    const Buffer& data = model.data;
    const uint8_t* hp = model.host_bytes().empty() ? data.map : model.host_bytes().data();
    const uint64_t hn = model.host_bytes().empty() ? (data.map ? data.size : 0) : model.host_bytes().size();
    struct {
        const uint8_t* p;
        size_t n;
        size_t size() const { return n; }
    } host{hp, hn};
    const uint64_t size = t == VK_INDEX_TYPE_UINT32 ? 4 : t == VK_INDEX_TYPE_UINT8_EXT ? 1 : 2;
    const uint64_t end = index_off + ((uint64_t)first + count) * size;
    if (end > data.size) draw_range_fail(where, label, "the index range's end beyond the buffer", end, data.size);
    if (end > host.size()) draw_range_fail(where, label, "the index range's end beyond the host bytes", end, host.size());
    if (base_vertex < 0) draw_range_fail(where, label, "a negative base vertex", (uint64_t)(int64_t)base_vertex, 0);
    const uint64_t last = (uint64_t)base_vertex + draw_range_max_index(host.p, index_off, t, first, count, restart);
    for (uint32_t i = 0; i < 16; i++) {
        if (!(loads >> i & 1) || !fetch[i].present) continue;
        const VertexFetch& f = fetch[i];
        const uint64_t vend = f.data_off + last * f.stride + f.offset + 4;   // (at least the attribute's first word)
        if (vend > data.size) draw_range_fail(where, label, "a vertex stream's last vertex beyond the buffer", vend, data.size);
    }
}

/// A non-indexed or foreign-buffer indexed draw: the index range inside the buffer only
void check_index_range(const char* where, const std::string& label, VkDeviceSize buffer_size, uint64_t index_off, VkIndexType t, uint32_t first,
                       uint32_t count) {
    const uint64_t size = t == VK_INDEX_TYPE_UINT32 ? 4 : t == VK_INDEX_TYPE_UINT8_EXT ? 1 : 2;
    const uint64_t end = index_off + ((uint64_t)first + count) * size;
    if (count && end > buffer_size) draw_range_fail(where, label, "the index range's end beyond the buffer", end, buffer_size);
}

void barrier(VkCommandBuffer cb, VkImage im, VkImageAspectFlags aspect, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src,
             VkAccessFlags2 src_a, VkPipelineStageFlags2 dst, VkAccessFlags2 dst_a) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = src, b.srcAccessMask = src_a, b.dstStageMask = dst, b.dstAccessMask = dst_a;
    b.oldLayout = from, b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im, b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &di);
}

/// The verify trace (Renderer::trace_begin): every draw's and dispatch's stages, uniform blocks and handles, in record
/// order, for tools/verify/verify.py (the game's side: the drawlog and blockdump). trace.tsv: seq, pass (the rendering's
/// number from 1, 0: a dispatch; a draw bound before its rendering begins is held until it does), target (its render
/// area), what (the draw's model:label, else empty), NVN stage, code key, type (k the stage, u a block: slot = bank, its
/// bytes at off / len in
/// trace.bin (equal bytes stored once); t a texture handle at sampler location slot, value = handle; i an image handle;
/// s a storage buffer at slot, len its bytes), slot, off, len, value
struct Trace {
    FILE* tsv = nullptr;
    FILE* bin = nullptr;
    // (the memory mode, Renderer::trace_begin_memory: the streams' buffers, open_memstream's)
    bool memory = false;
    char* mem_tsv = nullptr;
    char* mem_bin = nullptr;
    size_t mem_tsv_size = 0, mem_bin_size = 0;
    uint64_t written = 0;
    uint32_t seq = 0, passes = 0;
    std::unordered_map<uint64_t, std::pair<uint64_t, uint64_t>> seen;   // (bytes hash: off, len)
    std::map<int, int> ids;   // (image ids named by a handle)
    std::vector<std::string> held;   // (a draw's rows bound outside a rendering: written by the next begin_rendering)
};
Trace g_trace;
/// Isolation mode: per trace number the game's words (zoo stage, bank, offset, 4 bytes) and the draw's label
/// (verify.py inputs --isolate), written over the zoo's block bytes by bind_stages; a label that differs from the
/// traced draw's, or a word left unwritten, stops the zoo (the trace numbers are not the run's the file was made from)
struct IsolateWord {
    int stage;
    uint32_t bank, offset;
    uint8_t bytes[4];
};
struct Isolate {
    std::map<uint32_t, std::vector<IsolateWord>> words;
    std::map<uint32_t, std::string> label;
    size_t total = 0, applied = 0;
};
Isolate g_isolate;
/// The comparator's substitution (Renderer::set_input_subs), applied by bind_stages
std::vector<Renderer::InputSub> g_input_subs;
/// Captured draw set (Renderer::drawset_load, the zoo's --drawset; sample input): per trace pass the game's draws, each
/// its vertex (or mesh) and fragment code keys and its world position (verify.py gworld: the shape block c4's matrix
/// translation plus its world offset at +0x40). In a listed pass of the traced frame:
/// - draw_one draws a model draw only when an entry matches it: a 'world' entry with its code keys and a world within
///   1 cm (the verifier's match), once; a 'once' entry (no world) with its keys, once; a 'keys' entry with its keys,
///   every time (an instanced draw or the terrain: the game's c4 world is its cell's or shared, so which of hr's draws it
///   stands for is not in the capture). A draw whose keys no entry of the pass has is kept when an entry of other keys
///   is at its world (hr draws that placement with another program than the game: a separate mismatch). Foliage mesh
///   draws are not filtered (their positions are on the GPU), nor the terrain's (Draw::fixed_rec): the game's terrain
///   draws carry no c4 world, and its 28 HF draws are not hr's tiles one for one.
/// - depth_pass (the prepass, the cascades, the static maps) and the colour pass hand a draw that fails a view test (the
///   main view's near and side-plane tests, view_culled 2, and the cascades' sphere test) to draw_one with
///   g_drawset_culled; there only a 'world' or 'once' entry draws it (the capture says the game drew that draw), not a
///   'keys' entry. The terrain keeps its tests. Still applied: the draw and view bits
///   (view_culled 1: the game's display state, not a view test), the caster filters, the static cascade skip,
///   Draw::shadow_only, the instances without a model (the mirror's held-back models) and the cube faces' tests. A game
///   draw that hr has no item for is not drawn (trace_end counts the entries left, DIR/drawset_left.tsv)
struct DrawSetEntry {
    uint64_t vs = 0, fs = 0;
    bool has_world = false;
    float world[3] = {};
    bool any = false;   // ('keys': every draw of its keys)
    bool used = false;
};
struct DrawSet {
    std::map<uint32_t, std::vector<DrawSetEntry>> passes;
    size_t total = 0, kept = 0, dropped = 0, other = 0;   // (other: kept, the game drew other keys at its world)
};
DrawSet g_drawset;
bool g_drawset_culled = false;   // (the draw being recorded failed a view test: only a 'world' or 'once' entry draws it)
thread_local std::string g_trace_what;
uint32_t g_trace_pass = 0;   // (the rendering the draws are in: its number, from 1; 0 outside one)
std::string g_trace_target;   // (its render area, WxH)
/// ZOO_PIXEL_PROBE=x,y (a diagnosis, the zoo's scene mode): every model draw in a rendering of the frame's size is
/// scissored to that one pixel and wrapped in an occlusion query; after the frame the draws whose fragments passed
/// there are printed in order (pass, model, shape label, FS key, samples). The frame's other pixels are then wrong
struct PixelProbe {
    bool on = false;
    int x = 0, y = 0;
    VkQueryPool pool = VK_NULL_HANDLE;
    uint32_t used = 0;
    static constexpr uint32_t kMax = 32768;
    struct Row { uint32_t pass, tseq; std::string what; uint64_t fs; int layer; uint32_t w, h; };
    std::vector<Row> rows;
    uint32_t pass_w = 0, pass_h = 0;
};
PixelProbe g_probe = [] {
    PixelProbe p;
    if (const char* v = std::getenv("ZOO_PIXEL_PROBE")) p.on = std::sscanf(v, "%d,%d", &p.x, &p.y) == 2;
    return p;
}();
/// The open rendering's info and attachments, for resume_rendering
struct OpenRendering {
    VkRenderingInfo ri{};
    std::vector<VkRenderingAttachmentInfo> colour;
    VkRenderingAttachmentInfo depth{}, stencil{};
    bool has_depth = false, has_stencil = false;
} g_open;
/// vkCmdBeginRendering, the trace told which pass its draws are in
void begin_rendering(VkCommandBuffer cb, const VkRenderingInfo* ri) {
    g_open.ri = *ri;
    g_open.colour.assign(ri->pColorAttachments, ri->pColorAttachments + ri->colorAttachmentCount);
    g_open.has_depth = ri->pDepthAttachment, g_open.has_stencil = ri->pStencilAttachment;
    if (ri->pDepthAttachment) g_open.depth = *ri->pDepthAttachment;
    if (ri->pStencilAttachment) g_open.stencil = *ri->pStencilAttachment;
    g_probe.pass_w = ri->renderArea.extent.width, g_probe.pass_h = ri->renderArea.extent.height;
    if (g_trace.tsv) {
        g_trace_pass = ++g_trace.passes, g_trace_target = std::to_string(ri->renderArea.extent.width) + "x" + std::to_string(ri->renderArea.extent.height);
        for (const std::string& r : g_trace.held) std::fprintf(g_trace.tsv, "%s\t%u\t%s\t%s", r.substr(0, r.find('\t')).c_str(), g_trace_pass, g_trace_target.c_str(), r.substr(r.find('\t') + 1).c_str());
        g_trace.held.clear();
    }
    vkCmdBeginRendering(cb, ri);
}
void end_rendering(VkCommandBuffer cb) {
    g_trace_pass = 0, g_trace_target.clear();
    vkCmdEndRendering(cb);
}
/// The open rendering ended for work outside it (a task step's compute), the trace's pass kept: suspend_rendering, then
/// resume_rendering begins it again on what it holds (every attachment loaded, stored)
void suspend_rendering(VkCommandBuffer cb) { vkCmdEndRendering(cb); }
void resume_rendering(VkCommandBuffer cb) {
    for (VkRenderingAttachmentInfo& a : g_open.colour) a.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, a.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    g_open.depth.loadOp = g_open.stencil.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    g_open.depth.storeOp = g_open.stencil.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    g_open.ri.pColorAttachments = g_open.colour.data();
    g_open.ri.pDepthAttachment = g_open.has_depth ? &g_open.depth : nullptr;
    g_open.ri.pStencilAttachment = g_open.has_stencil ? &g_open.stencil : nullptr;
    vkCmdBeginRendering(cb, &g_open.ri);
}
/// In a pass of the captured draw set (DrawSet): the traced frame's rendering is listed
bool drawset_pass() { return g_trace.tsv && g_trace_pass && g_drawset.passes.count(g_trace_pass); }
void trace_row(uint32_t seq, int stage, uint64_t key, char type, uint32_t slot, uint64_t off, uint64_t len, uint64_t value) {
    char rest[256];
    std::snprintf(rest, sizeof rest, "%d\t%016llx\t%c\t%u\t%llu\t%llu\t%#llx\n", stage, (unsigned long long)key, type, slot, (unsigned long long)off,
                  (unsigned long long)len, (unsigned long long)value);
    if (stage != 5 && !g_trace_pass) {   // (a draw bound before its rendering: seq, then what and the rest)
        g_trace.held.push_back(std::to_string(seq) + "\t" + g_trace_what + "\t" + rest);
        return;
    }
    std::fprintf(g_trace.tsv, "%u\t%u\t%s\t%s\t%s", seq, g_trace_pass, g_trace_target.c_str(), g_trace_what.c_str(), rest);
}
/// The traced draw's index count and instance count (a row of type 'n': slot the instances, len the indices), after its
/// bindings' rows
void trace_count(uint32_t indices, uint32_t instances) { trace_row(g_trace.seq - 1, 0, 0, 'n', instances, 0, indices, 0); }
std::pair<uint64_t, uint64_t> trace_bytes(const std::vector<uint8_t>& b) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint8_t c : b) h = (h ^ c) * 0x100000001b3ull;
    h ^= b.size() * 0x9E3779B97F4A7C15ull;
    auto it = g_trace.seen.find(h);
    if (it != g_trace.seen.end()) return it->second;
    const std::pair<uint64_t, uint64_t> at{g_trace.written, b.size()};
    std::fwrite(b.data(), 1, b.size(), g_trace.bin);
    g_trace.written += b.size();
    g_trace.seen.emplace(h, at);
    return at;
}

/// What one stage of a draw reads: uniform blocks by bank (c3 + location), texture handles by sampler location (c2 +
/// 0x20 + 8L), storage buffers by location (c0's table)
struct StageBinding {
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> blocks;
    std::vector<std::pair<uint32_t, uint32_t>> textures;
    /// A storage buffer's bytes, the same for every draw of a frame (SceneInputs::storage by name): placed in the arena
    /// on first use, then that allocation again (no hashing of a 64 KB buffer per draw)
    struct Storage {
        std::vector<uint8_t> bytes;
        bool placed = false;
        uint64_t guest = 0;
    };
    std::vector<std::pair<uint32_t, Storage*>> storage;
};

/// A stage bind_stages fills: its translation, its kind (the push's uniform-table slot) and c0's storage table for it
struct StageRef {
    const TranslatedStage* ts;
    Shader::Stage kind;
    uint32_t ssbo_table;
};

/// The push data's fixed part, then each stage's banks and its address table in its descriptors' order
void bind_stages(Arena& arena, VkDeviceAddress zero, VkDeviceAddress window, const StageRef* refs, int n, const StageBinding* sb, uint32_t frag_inputs,
                 uint8_t* push) {
    const float one = 1.0f;
    std::memcpy(push + offsetof(sp::RescalingLayout, down_factor), &one, 4);
    std::memcpy(push + sp::FRAGMENT_INPUTS_PUSH_OFFSET, &frag_inputs, 4);
    const uint64_t win[4] = {window, 0, 0, 0};
    std::memcpy(push + sp::WINDOW_TABLE_PUSH_OFFSET, win, sizeof win);
    // (every bank is read-only to the programs, so identical bytes share one allocation: c0, c2, c1 and the address
    // tables too, which keeps a scene of thousands of instances (a whole map) within the arena)
    std::vector<uint8_t> c0(kBank), c2(kBank), table;
    const uint32_t tseq = g_trace.tsv ? g_trace.seq++ : 0;
    std::vector<StageBinding> isolated;
    if (g_trace.tsv && !g_isolate.words.empty())
        if (const auto it = g_isolate.words.find(tseq); it != g_isolate.words.end()) {
            const std::string& want = g_isolate.label[tseq];
            if (want != (g_trace_what.empty() ? "-" : g_trace_what)) {
                std::fprintf(stderr, "zoo: --isolate: draw %u is '%s', the file has '%s': not the trace the file was made from\n", tseq,
                             g_trace_what.c_str(), want.c_str());
                std::abort();
            }
            isolated.assign(sb, sb + n);
            for (const IsolateWord& w : it->second) {
                bool written = false;
                for (int s = 0; s < n; s++) {
                    if (refs[s].ts->nvn_stage != w.stage) continue;
                    for (auto& [bank, bytes] : isolated[s].blocks)
                        if (bank == w.bank && w.offset + 4 <= bytes.size()) std::memcpy(bytes.data() + w.offset, w.bytes, 4), written = true;
                }
                g_isolate.applied += written;
            }
            sb = isolated.data();
        }
    // (the comparator's substitution: a handle of a listed image reads the game's image instead, in the draws of its keys)
    std::vector<StageBinding> substituted;
    if (!g_input_subs.empty()) {
        uint64_t vs = 0, fs = 0;
        for (int s = 0; s < n; s++) {
            const int st = refs[s].ts->nvn_stage;
            if (st == 0 || st == 7) vs = refs[s].ts->key;
            else if (st == 1) fs = refs[s].ts->key;
        }
        auto find = [&](uint32_t handle) -> Renderer::InputSub* {
            for (Renderer::InputSub& u : g_input_subs)
                if (u.vs == vs && u.fs == fs && u.from == (handle & 0xfffff) && (u.extent.empty() || g_trace_target.empty() || u.extent == g_trace_target)) return &u;
            return nullptr;
        };
        bool any = false;
        for (int s = 0; s < n && !any; s++)
            for (const auto& [L, handle] : sb[s].textures) any |= find(handle) != nullptr;
        if (any) {
            substituted.assign(sb, sb + n);
            for (StageBinding& b : substituted)
                for (auto& [L, handle] : b.textures)
                    if (Renderer::InputSub* u = find(handle)) handle = (handle & ~0xfffffu) | u->to, u->hits++;
            sb = substituted.data();
        }
    }
    for (int s = 0; s < n; s++) {
        const TranslatedStage& ts = *refs[s].ts;
        if (g_trace.tsv) {
            trace_row(tseq, ts.nvn_stage, ts.key, 'k', 0, 0, 0, 0);
            for (const auto& [bank, bytes] : sb[s].blocks) {
                const auto [o, l] = trace_bytes(bytes);
                trace_row(tseq, ts.nvn_stage, ts.key, 'u', bank, o, l, 0);
            }
            for (const auto& [L, handle] : sb[s].textures) trace_row(tseq, ts.nvn_stage, ts.key, 't', L, 0, 0, handle), g_trace.ids[(int)(handle & 0xfffff)]++;
            for (const auto& [L, st] : sb[s].storage) trace_row(tseq, ts.nvn_stage, ts.key, 's', L, 0, st->bytes.size(), 0);
        }
        VkDeviceAddress bank_addr[32] = {};
        std::fill(c0.begin(), c0.end(), 0), std::fill(c2.begin(), c2.end(), 0);
        for (const auto& [L, st] : sb[s].storage) {
            if (L >= 16) continue;
            if (!st->placed) st->guest = arena.alloc_shared(st->bytes, st->bytes.size()).guest, st->placed = true;
            else arena.saved += (st->bytes.size() + 255) & ~size_t(255);
            const uint32_t size = (uint32_t)st->bytes.size();
            std::memcpy(c0.data() + refs[s].ssbo_table + 16 * L, &st->guest, 8);
            std::memcpy(c0.data() + refs[s].ssbo_table + 16 * L + 8, &size, 4);
        }
        for (const auto& [L, handle] : sb[s].textures)
            if (L < (kBank - 0x24) / 8) std::memcpy(c2.data() + 0x20 + 8 * (size_t)L, &handle, 4);
        bank_addr[0] = arena.alloc_shared(c0, kBank).addr, bank_addr[2] = arena.alloc_shared(c2, kBank).addr;
        bank_addr[1] = arena.alloc_shared(ts.c1, std::max<size_t>(ts.c1.size(), 16)).addr;
        for (const auto& [bank, bytes] : sb[s].blocks) {
            if (bank >= 32 || bytes.empty()) continue;
            uint32_t used = 0;
            for (const auto& [b, u] : ts.cbufs)
                if (b == bank) used = u;
            if (used > bytes.size() && std::getenv("ZOO_SHORT_BLOCKS")) std::printf("zoo: short block: bank %u has 0x%zx bytes, the program reads 0x%x\n", bank, bytes.size(), used);
            Arena::A a = arena.alloc_shared(bytes, std::max<size_t>(bytes.size(), used));
            bank_addr[bank] = a.addr;
        }
        table.assign(8 * std::max<size_t>(ts.cbufs.size(), 1), 0);
        for (size_t k = 0; k < ts.cbufs.size(); k++) {
            const auto [bank, used] = ts.cbufs[k];
            VkDeviceAddress a = bank < 32 ? bank_addr[bank] : 0;
            if (!a) a = used <= 64 * 1024 ? zero : arena.alloc(used).addr;
            std::memcpy(table.data() + 8 * k, &a, 8);
        }
        const Arena::A tab = arena.alloc_shared(table, table.size());
        const uint32_t slot = sp::UniformTableSlot(refs[s].kind);
        std::memcpy(push + sp::UNIFORM_TABLE_PUSH_OFFSET + 8 * slot, &tab.addr, 8);
    }
}

/// A vertex + fragment program's
void bind_banks(Arena& arena, VkDeviceAddress zero, VkDeviceAddress window, const Program& p, const StageBinding sb[2], uint8_t* push) {
    const StageRef refs[2] = {{&p.vs, Shader::Stage::VertexB, kSsboTable[0]}, {&p.fs, Shader::Stage::Fragment, kSsboTable[1]}};
    bind_stages(arena, zero, window, refs, 2, sb, p.vs.stores, push);
}

/// What a compute dispatch binds (renderer/vk_compute.cpp bank_fill and dispatch_impl): c0's push words, its table
/// entries by slot (uniform buffers: the guest address and size in c0, which a program may load through as global
/// memory, and the device address for its address table when it reads the bank c(3 + slot); storage buffers: guest
/// address and size), texture and image handles by slot
struct ComputeBinding {
    const uint8_t* push = nullptr;
    uint32_t push_bytes = 0;
    struct Ubo {
        uint32_t slot;
        uint64_t guest;
        uint32_t size;
        VkDeviceAddress addr;
        uint32_t capacity = 4096;   // (the bytes readable at addr: a bank the program reads further gets zeros instead)
    };
    std::vector<Ubo> ubo;
    std::vector<std::tuple<uint32_t, uint64_t, uint32_t>> ssbo;
    std::vector<std::pair<uint32_t, uint32_t>> tex, img;
};
/// W1's command buffer backend: agl::DispatchViewFrustumCluster's program binds, uniform / storage binds, dispatches
/// and barriers, handed to the renderer's compute calls
struct ClusterBackend final : nn::gfx::CommandBufferBackend, ProgramSink {
    uint32_t variation = 3;   // (the bound program's: 0..2; 3 none)
    ComputeBinding binding;
    std::function<void(const agl::ShaderProgram&)> on_program;
    std::function<void(uint32_t, uint64_t, uint32_t)> on_uniform, on_storage;
    std::function<void(uint32_t)> on_dispatch, on_barrier;

    void activate(const agl::ShaderProgram& p) override { on_program(p); }
    void BindUniformBuffer(void*, u32, s32 slot, u64 address, usize size) override { on_uniform((uint32_t)slot, address, (uint32_t)size); }
    void BindStorageBuffer(void*, u32, s32 slot, u64 address, usize size) override { on_storage((uint32_t)slot, address, (uint32_t)size); }
    void DispatchCompute(void*, s32 x, s32, s32) override { on_dispatch((uint32_t)x); }
    void Barrier(void*, u32 bits) override { on_barrier(bits); }
    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
    void BindChannelMaskState(void*, const void*) override {}
    void BindColorState(void*, const void*) override {}
    void SetBlendColor(void*, const f32*) override {}
    void BindDepthStencilState(void*, const void*) override {}
    void SetStencilValueMask(void*, u32, u32) override {}
    void SetStencilMask(void*, u32, u32) override {}
    void SetStencilRef(void*, u32, u32) override {}
    void SetDepthBounds(void*, bool, f32, f32) override {}
    void BindPolygonState(void*, const void*) override {}
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
    void BindMultisampleState(void*, const void*) override {}
    void SetSampleMask(void*, u32) override {}
    void SetDepthClamp(void*, bool) override {}
    void SetRasterizerDiscard(void*, bool) override {}
    void SetConservativeRasterEnable(void*, bool) override {}
    void BindProgram(void*, const void*, u32) override {}
    void BindVertexAttribState(void*, s32, const void*) override {}
    void BindVertexStreamState(void*, s32, const void*) override {}
    void BindVertexBuffer(void*, s32, u64, usize) override {}
    u64 GetTextureHandle(void*, u32, u32) override { return 0; }
    void BindTexture(void*, u32, s32, u64) override {}
    void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
};
/// c0 in the arena (grid, push words, tables, handles: the program's layout), the address table (0: c0, 1: the
/// program's constants, 3 + slot: the uniform buffer bound there, else zeros) and the push data. false: a slot outside
/// the program's layout (nothing written) or the arena full
bool bind_compute(Arena& arena, VkDeviceAddress zero, VkDeviceAddress window, const ComputeProgram& p, const ComputeBinding& b,
                  const uint32_t grid[3], uint8_t* push) {
    for (const auto& u : b.ubo)
        if (u.slot >= p.ubo) return false;
    for (const auto& s : b.ssbo)
        if (std::get<0>(s) >= p.ssbo) return false;
    for (const auto& t : b.tex)
        if (t.first >= p.tex) return false;
    for (const auto& t : b.img)
        if (t.first >= p.img) return false;
    if (b.push_bytes > p.push) return false;
    if (g_trace.tsv) {
        const uint32_t tseq = g_trace.seq++;
        trace_row(tseq, 5, p.cs.key, 'k', 0, 0, 0, 0);
        for (const auto& u : b.ubo) trace_row(tseq, 5, p.cs.key, 'u', 3 + u.slot, 0, 0, u.guest);   // (the bytes: not kept here)
        for (const auto& [slot, h] : b.tex) trace_row(tseq, 5, p.cs.key, 't', slot, 0, 0, h), g_trace.ids[(int)(h & 0xfffff)]++;
        for (const auto& [slot, h] : b.img) trace_row(tseq, 5, p.cs.key, 'i', slot, 0, 0, h), g_trace.ids[(int)(h & 0xfffff)]++;
        for (const auto& [slot, guest, size] : b.ssbo) trace_row(tseq, 5, p.cs.key, 's', slot, 0, size, guest);
    }
    Arena::A c0 = arena.alloc(p.bank_bytes);
    auto put32 = [&](uint32_t off, uint32_t v) {
        if (off + 4 <= p.bank_bytes) std::memcpy(c0.map + off, &v, 4);
    };
    for (int i = 0; i < 3; i++) put32(4 * i, grid[i]);
    if (0x10 + b.push_bytes <= p.bank_bytes) std::memcpy(c0.map + 0x10, b.push, b.push_bytes);
    for (const auto& u : b.ubo)
        put32(p.ubo_at() + 16 * u.slot, (uint32_t)u.guest), put32(p.ubo_at() + 16 * u.slot + 4, (uint32_t)(u.guest >> 32)), put32(p.ubo_at() + 16 * u.slot + 8, u.size);
    for (const auto& [slot, guest, size] : b.ssbo)
        put32(p.ssbo_at() + 16 * slot, (uint32_t)guest), put32(p.ssbo_at() + 16 * slot + 4, (uint32_t)(guest >> 32)), put32(p.ssbo_at() + 16 * slot + 8, size);
    for (const auto& [slot, h] : b.tex) put32(p.tex_at() + 8 * slot, h);
    for (const auto& [slot, h] : b.img) put32(p.img_at() + 8 * slot, h);
    Arena::A c1 = arena.alloc(std::max<size_t>(p.cs.c1.size(), 16));
    std::memcpy(c1.map, p.cs.c1.data(), p.cs.c1.size());
    Arena::A table = arena.alloc(8 * std::max<size_t>(p.cs.cbufs.size(), 1));
    for (size_t k = 0; k < p.cs.cbufs.size(); k++) {
        const auto [bank, used] = p.cs.cbufs[k];
        VkDeviceAddress a = bank == 0 ? c0.addr : bank == 1 ? c1.addr : 0;
        for (const auto& u : b.ubo)
            if (bank == 3 + u.slot && used <= u.capacity) a = u.addr;
        if (!a) a = used <= 64 * 1024 ? zero : arena.alloc(used).addr;
        std::memcpy(table.map + 8 * k, &a, 8);
    }
    if (arena.full) return false;
    const float one = 1.0f;
    std::memcpy(push + sp::RESCALING_LAYOUT_DOWN_FACTOR_OFFSET, &one, 4);
    const uint64_t win[4] = {window, 0, 0, 0};
    std::memcpy(push + sp::WINDOW_TABLE_PUSH_OFFSET, win, sizeof win);
    std::memcpy(push + sp::UNIFORM_TABLE_PUSH_OFFSET + 8 * sp::UniformTableSlot(Shader::Stage::Compute), &table.addr, 8);
    return true;
}

/// The fixed-function state, all of it dynamic with shader objects (NVN's +y up: the viewport flipped, which keeps the
/// winding); blending off, depth test off, no culling: each draw sets its own after
void fixed_state(VkCommandBuffer cb, const Device& dev, uint32_t w, uint32_t h) {
    const VkViewport vp{0, (float)h, (float)w, -(float)h, 0, 1};
    const VkRect2D sc{{0, 0}, {w, h}};
    vkCmdSetViewportWithCount(cb, 1, &vp);
    vkCmdSetScissorWithCount(cb, 1, &sc);
    vkCmdSetRasterizerDiscardEnable(cb, VK_FALSE);
    vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    vkCmdSetPrimitiveRestartEnable(cb, VK_FALSE);
    vkCmdSetFrontFace(cb, VK_FRONT_FACE_COUNTER_CLOCKWISE);
    vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
    vkCmdSetDepthTestEnable(cb, VK_FALSE);
    vkCmdSetDepthWriteEnable(cb, VK_FALSE);
    vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_ALWAYS);
    vkCmdSetDepthBoundsTestEnable(cb, VK_FALSE);
    vkCmdSetDepthBiasEnable(cb, VK_FALSE);
    vkCmdSetStencilTestEnable(cb, VK_FALSE);
    vkCmdSetLineWidth(cb, 1.0f);
    dev.vkCmdSetPolygonModeEXT(cb, VK_POLYGON_MODE_FILL);
    dev.vkCmdSetRasterizationSamplesEXT(cb, VK_SAMPLE_COUNT_1_BIT);
    const VkSampleMask mask = ~0u;
    dev.vkCmdSetSampleMaskEXT(cb, VK_SAMPLE_COUNT_1_BIT, &mask);
    dev.vkCmdSetAlphaToCoverageEnableEXT(cb, VK_FALSE);
    if (dev.caps.alpha_to_one) dev.vkCmdSetAlphaToOneEnableEXT(cb, VK_FALSE);
    if (dev.caps.logic_op) dev.vkCmdSetLogicOpEnableEXT(cb, VK_FALSE);
    if (dev.caps.depth_clamp) dev.vkCmdSetDepthClampEnableEXT(cb, VK_FALSE);
    const VkBool32 blend = VK_FALSE;
    const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO, VK_BLEND_OP_ADD};
    const VkColorComponentFlags wm = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &blend);
    dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
    dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &wm);
    const VkShaderStageFlagBits unused[] = {VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
                                            VK_SHADER_STAGE_GEOMETRY_BIT};
    const VkShaderEXT nulls[3] = {};
    dev.vkCmdBindShadersEXT(cb, dev.features.tessellationShader ? 3 : 1, dev.features.tessellationShader ? unused : unused + 2, nulls);
    if (dev.caps.mesh) {   // (with the mesh feature on, every draw binds the mesh stage: none for a vertex draw)
        const VkShaderStageFlagBits ms = VK_SHADER_STAGE_MESH_BIT_EXT;
        dev.vkCmdBindShadersEXT(cb, 1, &ms, nulls);
    }
}

/// The vertex input the program reads (every attribute fetched as UINT, converted in the vertex stage by its pushed
/// code; an unset attribute reads one 32-bit zero: (0, 0, 0, 1)), the streams bound from `data`, and the program bound
void vertex_input_and_program(VkCommandBuffer cb, const Device& dev, const Program& p, const VertexFetch fetch[16], VkBuffer data,
                              VkBuffer zero_buf, VkDeviceSize zero_off, uint8_t* push) {
    VkVertexInputBindingDescription2EXT vb[16];
    VkVertexInputAttributeDescription2EXT va[16];
    uint32_t nb = 0, na = 0;
    bool used_binding[16] = {}, zero_binding = false;
    for (uint32_t i = 0; i < 16; i++) {
        if (!(p.vs.loads >> i & 1)) continue;
        const VertexFetch& f = fetch[i];
        VkVertexInputAttributeDescription2EXT& a = va[na++];
        a = {VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT};
        a.location = i;
        if (!f.present) {
            a.binding = 15, a.format = VK_FORMAT_R32_UINT, a.offset = 0;
            push[sp::VERTEX_FORMATS_PUSH_OFFSET + i] = (uint8_t)(sp::VERTEX_CONVERT_RAW | 2 << 4);
            zero_binding = true;
            continue;
        }
        a.binding = f.binding, a.format = f.format, a.offset = f.offset;
        push[sp::VERTEX_FORMATS_PUSH_OFFSET + i] = f.code;
        if (!used_binding[f.binding]) {
            used_binding[f.binding] = true;
            VkVertexInputBindingDescription2EXT& b = vb[nb++];
            b = {VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT};
            b.binding = f.binding, b.stride = f.stride, b.inputRate = VK_VERTEX_INPUT_RATE_VERTEX, b.divisor = 1;
            // (an NVN stream with a divisor is per instance: renderer/vk_draw.cpp's inputRate / divisor rule)
            if (f.divisor) b.inputRate = VK_VERTEX_INPUT_RATE_INSTANCE, b.divisor = f.divisor > 1 ? f.divisor : 1;
            vkCmdBindVertexBuffers(cb, f.binding, 1, &data, &f.data_off);
        }
    }
    if (zero_binding) {
        VkVertexInputBindingDescription2EXT& b = vb[nb++];
        b = {VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT};
        b.binding = 15, b.stride = 0, b.inputRate = VK_VERTEX_INPUT_RATE_VERTEX, b.divisor = 1;
        vkCmdBindVertexBuffers(cb, 15, 1, &zero_buf, &zero_off);
    }
    dev.vkCmdSetVertexInputEXT(cb, nb, vb, na, va);
    const VkShaderStageFlagBits stages[3] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_MESH_BIT_EXT};
    const VkShaderEXT objs[3] = {p.vs.object, p.fs.object, VK_NULL_HANDLE};
    dev.vkCmdBindShadersEXT(cb, dev.caps.mesh ? 3 : 2, stages, objs);
}

/// agl's screen quad as the post programs read it: aPosition (location 0, float3) at +-0.5 (the tonemap's vertex stage
/// doubles it; the present copy's takes it through its matrix), aTexCoord (location 1, float2) with v = 0 at the top
/// (y = +0.5, the top with NVN's y up): the orientation the present copy's own vertex stage derives (C, from its code)
constexpr float kQuad[6][5] = {{-0.5f, 0.5f, 0, 0, 0}, {-0.5f, -0.5f, 0, 0, 1}, {0.5f, 0.5f, 0, 1, 0},
                               {0.5f, 0.5f, 0, 1, 0},  {-0.5f, -0.5f, 0, 0, 1}, {0.5f, -0.5f, 0, 1, 1}};
void quad_fetch(VertexFetch f[16]) {
    f[0].present = true, f[0].binding = 0, f[0].offset = 0, f[0].stride = 20, f[0].format = VK_FORMAT_R32G32B32_UINT;
    f[0].code = (uint8_t)(sp::VERTEX_CONVERT_RAW | 2 << 4 | 2 << 6);
    f[1].present = true, f[1].binding = 0, f[1].offset = 12, f[1].stride = 20, f[1].format = VK_FORMAT_R32G32_UINT;
    f[1].code = (uint8_t)(sp::VERTEX_CONVERT_RAW | 2 << 4 | 1 << 6);
}
/// agl's fullscreen triangle as the sky programs read it: attribute 0 the vertex's first four halves (x, y, 0, 0), RGBA16F
/// at stride 16 (the capture's a0 format 0x29)
void tri_fetch(VertexFetch f[16]) {
    f[0].present = true, f[0].binding = 0, f[0].offset = 0, f[0].stride = 16, f[0].format = VK_FORMAT_R16G16B16A16_UINT;
    f[0].code = (uint8_t)(sp::VERTEX_CONVERT_HALF | 1 << 4 | 3 << 6);
}
/// An NVN vertex format as the vertex stage fetches it (the plain runs of renderer/vk_draw.cpp vertex_fetch: per size R,
/// RG, RGB, RGBA a run of 8-bit {unorm, snorm, uint, sint}, 16-bit {float, unorm, snorm, uint, sint}, 32-bit {float,
/// uint, sint}); false for the others (packed, scaled), which no handed-over primitive has used
bool nvn_plain_fetch(uint32_t f, VkFormat& fmt, uint8_t& code) {
    static const VkFormat uints[3][4] = {
        {VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8A8_UINT},
        {VK_FORMAT_R16_UINT, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16B16_UINT, VK_FORMAT_R16G16B16A16_UINT},
        {VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32A32_UINT}};
    static const struct { uint32_t lo, n, width; } runs[] = {
        {0x01, 1, 0}, {0x05, 1, 1}, {0x0A, 1, 2}, {0x0D, 2, 0}, {0x11, 2, 1}, {0x16, 2, 2},
        {0x19, 3, 0}, {0x1D, 3, 1}, {0x22, 3, 2}, {0x25, 4, 0}, {0x29, 4, 1}, {0x2E, 4, 2}};
    static const uint32_t kinds[3][5] = {
        {sp::VERTEX_CONVERT_UNORM, sp::VERTEX_CONVERT_SNORM, sp::VERTEX_CONVERT_UINT, sp::VERTEX_CONVERT_SINT},
        {sp::VERTEX_CONVERT_HALF, sp::VERTEX_CONVERT_UNORM, sp::VERTEX_CONVERT_SNORM, sp::VERTEX_CONVERT_UINT, sp::VERTEX_CONVERT_SINT},
        {sp::VERTEX_CONVERT_RAW, sp::VERTEX_CONVERT_RAW, sp::VERTEX_CONVERT_RAW}};
    static const uint32_t run_len[3] = {4, 5, 3};
    for (const auto& r : runs)
        if (f >= r.lo && f < r.lo + run_len[r.width]) {
            fmt = uints[r.width][r.n - 1];
            code = (uint8_t)(kinds[r.width][f - r.lo] | r.width << 4 | (r.n - 1) << 6);
            return true;
        }
    return false;
}
/// A plain water item's 0x70-byte volume block as water_volume_view_list_build 0x8034cea0 writes it
/// (libs gsys_Water, 0x8034d064..0x8034d254, the same operations): world rows 0-2 the item's own
/// (+0x20), surface rows 3-5 the world rows times the rotation of sincosf(-pi/4) with the lift 0.5 in the w lane of the
/// y vector, row 6 (float(idx), 0, 0, 0). row1_w: surface row 1's w (the table entry's fourth word)
void water_plain_block(const float rows[12], uint32_t idx, uint8_t out[0x70], float& row1_w) {
    float s = 0, c = 0;
    nn::util::SinCos(&s, &c, std::bit_cast<float>(0xbf490fdbu));
    const float two_s = s + s, two_c = c + c;
    const float s0 = s * 0.0f, s6 = -(s * two_s), s1 = s * -0.0f;
    const float s3 = s0 * s0, s2 = two_s * s0, s1b = s1 * s0, s0b = s0 * two_c, s4 = s * two_c;
    const float s7 = 1.0f - s3, s17 = s2 - s0b, s0c = s2 + s0b, s2b = s6 + 1.0f;
    const float s16 = s7 + s1b, s1c = s2b + s1b, s2c = s3 + s4, s3b = s3 - s4, s4b = s7 + s6;
    const float rot_a[4] = {s16, s17, s0c, 0.0f}, rot_b[4] = {s0c, s1c, s3b, 0.5f}, rot_c[4] = {s17, s2c, s4b, 0.0f};
    float b[28] = {};
    for (int k = 0; k < 12; k++) b[k] = rows[k];
    for (int k = 0; k < 3; k++) {
        const float* r = rows + 4 * k;
        for (int l = 0; l < 4; l++) {
            const float init = l == 3 ? r[3] : 0.0f;
            b[12 + 4 * k + l] = std::fma(rot_c[l], r[2], std::fma(rot_b[l], r[1], std::fma(rot_a[l], r[0], init)));
        }
    }
    b[24] = (float)(int32_t)idx;
    row1_w = b[12 + 4 + 3];
    std::memcpy(out, b, 0x70);
}
}  // namespace

bool Renderer::create(Device& dev, const TargetDesc& t, std::string& error) {
    dev_ = &dev, t_ = t;
    if (!pool_.create(dev, error)) return false;
    auto image = [&](VkFormat f, VkImageUsageFlags usage, Image& out, uint32_t layers = 1, uint32_t w = 0, uint32_t h = 0, bool cube = false) {
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
        ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {w ? w : t.width, h ? h : t.height, 1};
        ci.mipLevels = 1, ci.arrayLayers = layers, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL, ci.usage = usage;
        return dev.make_image(ci, out);
    };
    if (!image(t.color, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, color_) ||
        !image(t.depth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, depth_) ||
        !image(t.tonemapped, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, tonemapped_) ||
        !image(t.present, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, present_) ||
        !image(VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, standin_))
        return error = "the targets", false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.image = color_.image, vi.format = t.color, vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &color_view_) != VK_SUCCESS) return error = "the colour view", false;
    // (the scene colour starts at 0 and is kept in GENERAL between frames: the colour pass loads it, as the game's pass
    // does (no clear of #4605 in the HF capture). ours: the content before the first frame, which the game's is not
    // known for)
    if (!dev.run([&](VkCommandBuffer cb) {
            const VkClearColorValue zero{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            vkCmdClearColorImage(cb, color_.image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        }))
        return error = "the colour target's first clear", false;
    vi.image = tonemapped_.image, vi.format = t.tonemapped;
    if (vkCreateImageView(dev.device, &vi, nullptr, &tonemapped_view_) != VK_SUCCESS) return error = "the tonemap view", false;
    vi.image = present_.image, vi.format = t.present;
    if (vkCreateImageView(dev.device, &vi, nullptr, &present_view_) != VK_SUCCESS) return error = "the present view", false;
    vi.image = depth_.image, vi.format = t.depth, vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &depth_view_) != VK_SUCCESS) return error = "the depth view", false;
    // (the arena is also the zero vertex buffer unset attributes read: binding 15)
    if (!dev.make_buffer(kArena, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, arena_) ||
        !dev.make_buffer((VkDeviceSize)t.width * t.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, readback_, true) ||
        !dev.make_buffer((VkDeviceSize)t.width * t.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, depth_readback_, true) ||
        !dev.make_buffer((VkDeviceSize)t.width * t.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, standin_readback_, true) ||
        !dev.make_buffer(sizeof kQuad, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, quad_))
        return error = "the arena", false;
    arena_guest_ = pool_.map_storage(arena_);
    std::memcpy(quad_.map, kQuad, sizeof kQuad);

    // (the neutral textures: 1x1, 6 layers so that cube views read them too, and a 1x1x1 3D twin; Depth1 a D32 depth of
    // 1.0, which depth-compare lookups can read, and whose plain reads give 1.0 in .x)
    static const VkClearColorValue kNeutral[(int)Neutral::Count] = {{{1, 1, 1, 1}}, {{0, 0, 0, 0}}, {{0.5f, 0.5f, 1, 0}}, {{1, 0, 0, 1}},
                                                                    {{0, 0, 0, 1}}, {{128 / 255.f, 128 / 255.f, 128 / 255.f, 1}},
                                                                    {{50000, 50000, 0, 0}}, {{0, 0, 0, 0}}};
    for (int i = 0; i < (int)Neutral::Count; i++) {
        const bool depth = i == (int)Neutral::Depth1 || i == (int)Neutral::Depth0;
        const VkFormat f = depth ? VK_FORMAT_D32_SFLOAT : i == (int)Neutral::WaterVolume ? VK_FORMAT_R32G32B32A32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
        if (!image(f, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, neutral_[i], 6, 1, 1, true))
            return error = "the neutral textures", false;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_3D, ci.format = VK_FORMAT_R32G32B32A32_SFLOAT, ci.extent = {1, 1, 1};
        ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (!dev.make_image(ci, neutral3d_[i])) return error = "the neutral 3D textures", false;
        dev.run([&](VkCommandBuffer cb) {
            const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
            for (VkImage im : {neutral_[i].image, neutral3d_[i].image}) {
                const bool is3d = im == neutral3d_[i].image;
                const VkImageAspectFlags a = is3d ? VK_IMAGE_ASPECT_COLOR_BIT : aspect;
                barrier(cb, im, a, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT);
                const VkImageSubresourceRange r{a, 0, 1, 0, is3d ? 1u : 6u};
                if (!is3d && depth) {
                    const VkClearDepthStencilValue one{i == (int)Neutral::Depth0 ? 0.0f : 1.0f, 0};
                    vkCmdClearDepthStencilImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &one, 1, &r);
                } else {
                    vkCmdClearColorImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &kNeutral[i], 1, &r);
                }
                barrier(cb, im, a, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
        });
        neutral_id_[i] = pool_.add_image(neutral_[i].image, f, 6, 1, {}, true, neutral3d_[i].image, VK_FORMAT_R32G32B32A32_SFLOAT);
    }
    {   // (gsys_color_buffer: renderer.h. Its format is the game's R11G11B10F (the HF capture's #4229, NVN format 0x3f, swizzle
        // R, G, B, ONE): the blit from the scene colour clamps negatives to 0, rounds to its 6 / 6 / 5-bit mantissas, and a
        // sample's alpha reads 1)
        const uint32_t hw = std::max(1u, t.width / 2), hh = std::max(1u, t.height / 2);
        if (!image(kHalfFormat, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, half_, 1, hw, hh))
            return error = "the half-size target", false;
        dev.run([&](VkCommandBuffer cb) {
            for (VkImage im : {half_.image})
                barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const VkClearColorValue black{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cb, half_.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &r);
            for (VkImage im : {half_.image})
                barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        });
        half_id_ = pool_.add_image(half_.image, kHalfFormat, 1, 1, {}, false);
    }
    {   // (the bloom targets: renderer.h)
        uint32_t w = std::max(1u, t.width / 4), h = std::max(1u, t.height / 4);
        for (int i = 0; i < kBloomImages; i++) {
            if (i >= 1 && i <= 4) w = std::max(1u, w / 2), h = std::max(1u, h / 2);
            const uint32_t iw = i >= 5 ? bloom_[i - 4].width : w, ih = i >= 5 ? bloom_[i - 4].height : h;
            if (!image(VK_FORMAT_B10G11R11_UFLOAT_PACK32, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       bloom_[i], 1, iw, ih))
                return error = "the bloom targets", false;
            vi.image = bloom_[i].image, vi.format = VK_FORMAT_B10G11R11_UFLOAT_PACK32, vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            if (vkCreateImageView(dev.device, &vi, nullptr, &bloom_view_[i]) != VK_SUCCESS) return error = "the bloom views", false;
            bloom_id_[i] = pool_.add_image(bloom_[i].image, VK_FORMAT_B10G11R11_UFLOAT_PACK32, 1, 1, {}, false);
            if (bloom_id_[i] < 0) return error = "the bloom targets' ids", false;
        }
        dev.run([&](VkCommandBuffer cb) {   // (GENERAL between frames, cleared: a frame without bloom samples black)
            const VkClearColorValue black{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (const Image& im : bloom_) {
                barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearColorImage(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &r);
                barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
        });
    }
    {   // (the depth of field's half-size target: renderer.h; GENERAL between frames, cleared)
        const uint32_t hw = std::max(1u, t.width / 2), hh = std::max(1u, t.height / 2);
        if (!image(VK_FORMAT_B10G11R11_UFLOAT_PACK32, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, dof_, 1,
                   hw, hh))
            return error = "the depth-of-field target", false;
        vi.image = dof_.image, vi.format = VK_FORMAT_B10G11R11_UFLOAT_PACK32, vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(dev.device, &vi, nullptr, &dof_view_) != VK_SUCCESS) return error = "the depth-of-field view", false;
        dof_id_ = pool_.add_image(dof_.image, VK_FORMAT_B10G11R11_UFLOAT_PACK32, 1, 1, {}, false);
        depth_id_ = pool_.add_image(depth_.image, t.depth, 1, 1, {}, false);
        if (dof_id_ < 0 || depth_id_ < 0) return error = "the depth-of-field ids", false;
        dev.run([&](VkCommandBuffer cb) {
            const VkClearColorValue black{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            barrier(cb, dof_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            vkCmdClearColorImage(cb, dof_.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &r);
            barrier(cb, dof_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        });
    }
    {   // (SMAA's targets and buffers (renderer.h); the programs and the area texture in load_post)
        VkFormatProperties fp{};
        vkGetPhysicalDeviceFormatProperties(dev.physical, VK_FORMAT_B10G11R11_UFLOAT_PACK32, &fp);
        const bool out_storage = fp.optimalTilingFeatures & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
        const uint32_t ew = (t.width + 3) / 4, eh = (t.height + 3) / 4;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D, ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        const VkImageUsageFlags su = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ci.format = VK_FORMAT_R16G16_UINT, ci.extent = {ew, eh, 1}, ci.usage = su;
        bool ok = out_storage && dev.make_image(ci, smaa_edges_);
        ci.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;   // (R32_UINT stored, RGBA8 sampled: NVN's texture view of format 0x0b)
        ci.format = VK_FORMAT_R32_UINT, ci.extent = {t.width, t.height, 1};
        ok = ok && dev.make_image(ci, smaa_weights_);
        ci.flags = 0, ci.format = VK_FORMAT_B10G11R11_UFLOAT_PACK32, ci.usage = su;
        ok = ok && dev.make_image(ci, smaa_out_);
        ci.format = VK_FORMAT_R8G8_UNORM, ci.extent = {192, 128, 1}, ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ok = ok && dev.make_image(ci, smaa_area_);
        // (s8: ((W*H) >> 3) * 4 bytes as the game's; s9: 16 bytes used, the buffer 4 KB (a uniform read past 16 bytes stays
        // inside it). Both rounded to whole window granules: map_storage points a granule's every byte at the buffer)
        const VkDeviceSize granule = 64u << 10;
        const VkDeviceSize list_bytes = ((VkDeviceSize)t.width * t.height >> 3) * 4;
        smaa_list_cap_ = (uint32_t)(list_bytes >> 2);
        ok = ok && dev.make_buffer((list_bytes + granule - 1) / granule * granule, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false,
                                   smaa_list_);
        ok = ok && dev.make_buffer(granule, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                                   true, smaa_args_, true);
        if (ok) {
            smaa_list_guest_ = pool_.map_storage(smaa_list_), smaa_args_guest_ = pool_.map_storage(smaa_args_);
            std::memset(smaa_args_.map, 0, smaa_args_.size);
            const uint32_t init[4] = {0, 0, 1, 1};   // (edge_count, groups_x, groups_y, groups_z)
            std::memcpy(smaa_args_.map, init, sizeof init);
            vmaFlushAllocation(dev.vma, smaa_args_.alloc, 0, VK_WHOLE_SIZE);
            smaa_edges_img_ = pool_.add_storage_image(smaa_edges_.image, VK_FORMAT_R16G16_UINT);
            smaa_edges_tex_ = pool_.add_image(smaa_edges_.image, VK_FORMAT_R16G16_UINT, 1, 1, {}, false);
            smaa_weights_img_ = pool_.add_storage_image(smaa_weights_.image, VK_FORMAT_R32_UINT);
            smaa_weights_tex_ = pool_.add_image(smaa_weights_.image, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, {}, false);
            smaa_out_img_ = pool_.add_storage_image(smaa_out_.image, VK_FORMAT_B10G11R11_UFLOAT_PACK32);
            smaa_out_tex_ = pool_.add_image(smaa_out_.image, VK_FORMAT_B10G11R11_UFLOAT_PACK32, 1, 1, {}, false);
            smaa_area_tex_ = pool_.add_image(smaa_area_.image, VK_FORMAT_R8G8_UNORM, 1, 1, {}, false);
            ok = smaa_edges_img_ >= 0 && smaa_edges_tex_ >= 0 && smaa_weights_img_ >= 0 && smaa_weights_tex_ >= 0 && smaa_out_img_ >= 0 &&
                 smaa_out_tex_ >= 0 && smaa_area_tex_ >= 0;
        }
        if (!ok) return error = out_storage ? "the SMAA targets" : "the GPU cannot store B10G11R11 (SMAA's output)", false;
        dev.run([&](VkCommandBuffer cb) {   // (GENERAL from here on, cleared)
            const VkClearColorValue zero{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (const Image* im : {&smaa_edges_, &smaa_weights_, &smaa_out_, &smaa_area_}) {
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearColorImage(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &r);
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
            }
            vkCmdFillBuffer(cb, smaa_list_.buffer, 0, VK_WHOLE_SIZE, 0);
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
        });
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};   // (the game's sampler 267: nearest, clamped)
        si.magFilter = si.minFilter = VK_FILTER_NEAREST, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        nearest_sampler_ = std::max(0, pool_.add_sampler(si));
    }
    {   // (the sun's shadow targets (renderer.h): GENERAL between passes, cleared to what an empty pass leaves: the cascades
        // 1.0, the linear depth 1.0, the mask white)
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D, ci.mipLevels = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.format = VK_FORMAT_D16_UNORM, ci.extent = {SunShadow::kSize, SunShadow::kSize, 1}, ci.arrayLayers = SunShadow::kCascades;
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        bool ok = dev.make_image(ci, cascade_);
        // (the linear depth chain's targets (pass_linear_depth_grid 0x8067d7a0): the game's 1920, 960 and 480 R32F, and the D32F depths of
        // the half and quarter passes (NVN 0x34, s30 capture #3579))
        const uint32_t hw = std::max(1u, t.width / 2), hh = std::max(1u, t.height / 2), qw = std::max(1u, t.width / 4), qh = std::max(1u, t.height / 4);
        ci.format = VK_FORMAT_R32_SFLOAT, ci.arrayLayers = 1;
        ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.extent = {t.width, t.height, 1}, ok = ok && dev.make_image(ci, nld_);
        ci.extent = {hw, hh, 1}, ok = ok && dev.make_image(ci, nld_half_);
        ci.extent = {qw, qh, 1}, ok = ok && dev.make_image(ci, nld_quarter_);
        ci.format = VK_FORMAT_D32_SFLOAT;
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ci.extent = {hw, hh, 1}, ok = ok && dev.make_image(ci, depth_half_);
        ci.extent = {qw, qh, 1}, ok = ok && dev.make_image(ci, depth_quarter_);
        // (SSAO's three images: 960x540 R8 (NVN 0x1), storage and sampled)
        ci.format = VK_FORMAT_R8_UNORM, ci.extent = {hw, hh, 1};
        ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        for (Image& im : ssao_) ok = ok && dev.make_image(ci, im);
        // (the screen-space shadow's target: the scene target's size, R8 (pass_screen_space_shadow 0x80664830), written as storage)
        ci.extent = {t.width, t.height, 1}, ok = ok && dev.make_image(ci, ss_);
        ci.extent = {t.width, t.height, 1};
        // (the mask "shadow_prepass_light_buffer" (pass_shadow_prepass 0x8065e180): agl format 0x1e (NVN 0x25, RGBA8) when
        // any of the four aglshpp parameters is set, else 10 (NVN 0x0d, RG8); TargetDesc::shadow_prepass_full)
        const bool mask_full = t.shadow_prepass_full != 0;
        const VkFormat mask_format = mask_full ? VK_FORMAT_R8G8B8A8_UNORM : VK_FORMAT_R8G8_UNORM;
        ci.format = mask_format;
        ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        ok = ok && dev.make_image(ci, mask_);
        if (!ok) return error = "the shadow targets", false;
        VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        dv.viewType = VK_IMAGE_VIEW_TYPE_2D, dv.image = cascade_.image, dv.format = VK_FORMAT_D16_UNORM;
        for (uint32_t i = 0; i < SunShadow::kCascades; i++) {
            dv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, i, 1};
            if (vkCreateImageView(dev.device, &dv, nullptr, &cascade_view_[i]) != VK_SUCCESS) return error = "the cascade views", false;
        }
        dv.image = mask_.image, dv.format = mask_format, dv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(dev.device, &dv, nullptr, &mask_view_) != VK_SUCCESS) return error = "the mask view", false;
        dv.format = VK_FORMAT_R32_SFLOAT;
        for (auto [im, v] : {std::pair{&nld_, &nld_view_}, {&nld_half_, &nld_half_view_}, {&nld_quarter_, &nld_quarter_view_}})
            if (dv.image = im->image; vkCreateImageView(dev.device, &dv, nullptr, v) != VK_SUCCESS) return error = "the linear depth views", false;
        dv.format = VK_FORMAT_D32_SFLOAT, dv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        for (auto [im, v] : {std::pair{&depth_half_, &depth_half_view_}, {&depth_quarter_, &depth_quarter_view_}})
            if (dv.image = im->image; vkCreateImageView(dev.device, &dv, nullptr, v) != VK_SUCCESS) return error = "the linear depth's depth views", false;
        cascade_id_ = pool_.add_image(cascade_.image, VK_FORMAT_D16_UNORM, SunShadow::kCascades, 1, {}, false);
        nld_id_ = pool_.add_image(nld_.image, VK_FORMAT_R32_SFLOAT, 1, 1, {}, false);
        nld_half_id_ = pool_.add_image(nld_half_.image, VK_FORMAT_R32_SFLOAT, 1, 1, {}, false);
        nld_quarter_id_ = pool_.add_image(nld_quarter_.image, VK_FORMAT_R32_SFLOAT, 1, 1, {}, false);
        depth_half_id_ = pool_.add_image(depth_half_.image, VK_FORMAT_D32_SFLOAT, 1, 1, {}, false);
        // (the shadow mask as the draws read it through system slot gsys_shadow_prepass: pass_shadow_prepass's second copy
        // of the target's texture object (V+0xe50, 0x8065e794..0x8065e7cc), whose swizzle bytes +0xe8..+0xeb are (3, 5, 4,
        // 2) = (G, A, B, R) with the RGBA8 mask and (3, 1, 1, 2) = (G, 1, 1, R) with the RG8 one; the binders apply them with
        // nvnTextureViewSetSwizzle (shadows.md "The shadow mask's target and view swizzle"). The mask's draws render into
        // the identity copy (mask_view_))
        mask_id_ = pool_.add_image(mask_.image, mask_format, 1, 1,
                                   mask_full ? VkComponentMapping{VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_A, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_R}
                                             : VkComponentMapping{VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_ONE, VK_COMPONENT_SWIZZLE_R},
                                   false);
        for (int i = 0; i < 3; i++)
            ssao_tex_[i] = pool_.add_image(ssao_[i].image, VK_FORMAT_R8_UNORM, 1, 1, {}, false), ssao_img_[i] = pool_.add_storage_image(ssao_[i].image, VK_FORMAT_R8_UNORM);
        ss_tex_ = pool_.add_image(ss_.image, VK_FORMAT_R8_UNORM, 1, 1, {}, false), ss_img_ = pool_.add_storage_image(ss_.image, VK_FORMAT_R8_UNORM);
        if (cascade_id_ < 0 || nld_id_ < 0 || nld_half_id_ < 0 || nld_quarter_id_ < 0 || depth_half_id_ < 0 || mask_id_ < 0 ||
            *std::min_element(ssao_tex_, ssao_tex_ + 3) < 0 || *std::min_element(ssao_img_, ssao_img_ + 3) < 0 || ss_tex_ < 0 || ss_img_ < 0)
            return error = "the shadow targets' ids", false;
        dev.run([&](VkCommandBuffer cb) {
            barrier(cb, cascade_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            const VkClearDepthStencilValue one{1.0f, 0};
            const VkImageSubresourceRange dr{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, SunShadow::kCascades};
            vkCmdClearDepthStencilImage(cb, cascade_.image, VK_IMAGE_LAYOUT_GENERAL, &one, 1, &dr);
            const VkImageSubresourceRange d1{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
            for (VkImage im : {depth_half_.image, depth_quarter_.image}) {
                barrier(cb, im, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearDepthStencilImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &one, 1, &d1);
            }
            const VkClearColorValue white{{1, 1, 1, 1}};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (VkImage im : {nld_.image, nld_half_.image, nld_quarter_.image, mask_.image, ssao_[0].image, ssao_[1].image, ssao_[2].image, ss_.image}) {
                barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearColorImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &white, 1, &r);
            }
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
        });
        // (the cascades' sampler: linear, mips linear, clamped to a white border; the shader's depth-compare
        // lookups take its twin, compare less-or-equal)
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE, si.maxLod = VK_LOD_CLAMP_NONE;
        shadow_sampler_ = pool_.add_sampler(si);
        if (shadow_sampler_ < 0) return error = "the shadow sampler", false;
        VkShaderCreateInfoEXT sci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        pool_.shader_layout(sci);
        sci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        sci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT, sci.pName = "main";
        if (dev.caps.mesh) {   // (the foliage's task prep step; push constants only)
            sci.codeSize = sizeof task_prep_spv, sci.pCode = task_prep_spv;
            if (dev.vkCreateShadersEXT(dev.device, 1, &sci, nullptr, &task_prep_) != VK_SUCCESS) return error = "the task prep step", false;
            sci.codeSize = sizeof list_sort_spv, sci.pCode = list_sort_spv;
            if (dev.vkCreateShadersEXT(dev.device, 1, &sci, nullptr, &list_sort_) != VK_SUCCESS) return error = "the foliage list sort", false;
        }
        sci.codeSize = sizeof slot_sum_spv, sci.pCode = slot_sum_spv;   // (ZOO-ONLY: the ordered float adds' sum)
        if (dev.vkCreateShadersEXT(dev.device, 1, &sci, nullptr, &slot_sum_) != VK_SUCCESS) return error = "the slot sum step", false;
    }
    {   // (pass_closest_surface's targets (renderer.h): a quarter of the view, GENERAL between frames; each sub-pass clears its own)
        const uint32_t qw = std::max(1u, t.width / 4), qh = std::max(1u, t.height / 4);
        static const VkFormat kFmt[kWaterTargets] = {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16_SFLOAT, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16_SFLOAT,
                                                     VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_D32_SFLOAT};
        bool ok = true;
        for (int i = 0; i < kWaterTargets && ok; i++) {
            const bool depth = i == kWaterDepth;
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType = VK_IMAGE_TYPE_2D, ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.format = kFmt[i], ci.extent = {qw, qh, 1};
            ci.usage = (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) | VK_IMAGE_USAGE_SAMPLED_BIT |
                       VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            ok = dev.make_image(ci, water_t_[i]);
            VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            dv.viewType = VK_IMAGE_VIEW_TYPE_2D, dv.image = water_t_[i].image, dv.format = kFmt[i];
            dv.subresourceRange = {(VkImageAspectFlags)(depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
            ok = ok && vkCreateImageView(dev.device, &dv, nullptr, &water_view_[i]) == VK_SUCCESS;
            if (ok && !depth) ok = (water_id_[i] = pool_.add_image(water_t_[i].image, kFmt[i], 1, 1, {}, false)) >= 0;
        }
        if (!ok) return error = "the water-volume targets", false;
        dev.run([&](VkCommandBuffer cb) {
            for (int i = 0; i < kWaterTargets; i++)
                barrier(cb, water_t_[i].image, i == kWaterDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                        VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
        });
    }
    {   // (the volume fog's volumes (renderer.h): GENERAL from here on, cleared; the noise drawn once (noise generator 2). Not
        // fatal: without 3D storage of a format the fog stays off. Game: gfx_volume_fog_init 0x80b64d80 makes each with
        // gfx_volume_fog_tex3d_create 0x80b653d0 (texture object, heap, w | h << 32, depth, agl format))
        struct Vol {
            VkFormat f;
            uint32_t w, h, d;
        };
        const VkFormat r11 = VK_FORMAT_B10G11R11_UFLOAT_PACK32;
        const Vol vols[kFogVolumes] = {{r11, 128, 72, 96}, {r11, 128, 72, 96}, {VK_FORMAT_R16_SFLOAT, 128, 72, 96},
                                       {r11, 128, 72, 96}, {r11, 128, 72, 96}, {VK_FORMAT_R16_SFLOAT, 128, 72, 96},
                                       {r11, 64, 36, 96},  {r11, 64, 36, 96},  {VK_FORMAT_R8G8_UNORM, 64, 36, 48},
                                       {VK_FORMAT_R8G8_UNORM, 64, 36, 48}, {VK_FORMAT_R8_UNORM, 64, 64, 64}};
        bool ok = true;
        for (int i = 0; i < kFogVolumes && ok; i++) {
            const bool storage = i != kVolNoise;
            VkImageFormatProperties ip{};
            const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                            (storage ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
            if (vkGetPhysicalDeviceImageFormatProperties(dev.physical, vols[i].f, VK_IMAGE_TYPE_3D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &ip) != VK_SUCCESS ||
                ip.maxExtent.width < vols[i].w || ip.maxExtent.height < vols[i].h || ip.maxExtent.depth < vols[i].d) {
                fog_why_ = "a 3D image of format " + std::to_string((int)vols[i].f) + " with storage is not supported";
                ok = false;
                break;
            }
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType = VK_IMAGE_TYPE_3D, ci.format = vols[i].f, ci.extent = {vols[i].w, vols[i].h, vols[i].d};
            ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL, ci.usage = usage;
            ok = dev.make_image(ci, fog_vol_[i]) && (fog_vol_id_[i] = pool_.add_volume(fog_vol_[i].image, vols[i].f, storage)) >= 0;
            if (!ok) fog_why_ = "the fog volumes";
        }
        ok = ok && image(t.color, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, fog_src_) &&
             (fog_src_id_ = pool_.add_image(fog_src_.image, t.color, 1, 1, {}, false)) >= 0;
        // (the fog object's per-view targets (renderer.h): the water depth at the view's size (pass_fog_prepass_depth's
        // dta_alloc, view +0xb28 / +0xb2a), the pre-pass pair at the half rect (pass_fog_water's, view +0x47f0..+0x47fc);
        // the capture's formats: D32F (texture format 0x34), RGBA16F (0x29))
        {
            const uint32_t hw = std::max(1u, t.width / 2), hh = std::max(1u, t.height / 2);
            for (int i = 0; i < 2 && ok; i++)
                ok = image(VK_FORMAT_R16G16B16A16_SFLOAT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
                           fog_pre_[i], 1, hw, hh) &&
                     (fog_pre_id_[i] = pool_.add_image(fog_pre_[i].image, VK_FORMAT_R16G16B16A16_SFLOAT, 1, 1, {}, false)) >= 0;
            ok = ok && image(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, fog_water_depth_) &&
                 (fog_water_depth_id_ = pool_.add_image(fog_water_depth_.image, VK_FORMAT_D32_SFLOAT, 1, 1, {}, false)) >= 0;
            if (ok) {
                VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                dv.image = fog_water_depth_.image, dv.viewType = VK_IMAGE_VIEW_TYPE_2D, dv.format = VK_FORMAT_D32_SFLOAT;
                dv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
                ok = vkCreateImageView(dev.device, &dv, nullptr, &fog_water_depth_view_) == VK_SUCCESS;
                dv.format = VK_FORMAT_R16G16B16A16_SFLOAT, dv.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                for (int i = 0; i < 2 && ok; i++) dv.image = fog_pre_[i].image, ok = vkCreateImageView(dev.device, &dv, nullptr, &fog_pre_view_[i]) == VK_SUCCESS;
            }
            if (!ok) fog_why_ = "the fog pre-pass targets";
        }
        // (noise generator 2's slices: 64 layers of 64x64 R8_UNORM (noise_tex3d_create: agl format 1, 64^3, 1 level), one
        // colour view per layer; not fatal, the noise then stays the mid-grey stand-in)
        if (ok && image(VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, fog_noise_rt_, 64, 64, 64)) {
            bool vok = true;
            for (uint32_t z = 0; z < 64 && vok; z++) {
                VkImageViewCreateInfo nv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
                nv.image = fog_noise_rt_.image, nv.viewType = VK_IMAGE_VIEW_TYPE_2D, nv.format = VK_FORMAT_R8_UNORM;
                nv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, z, 1};
                vok = vkCreateImageView(dev.device, &nv, nullptr, &fog_noise_rt_view_[z]) == VK_SUCCESS;
            }
            fog_noise_ready_ = vok;
        }
        if (ok)
            ok = dev.run([&](VkCommandBuffer cb) {
                const VkClearColorValue zero{}, grey{{128 / 255.f, 128 / 255.f, 128 / 255.f, 1}};
                const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                for (int i = 0; i <= kFogVolumes + 2; i++) {
                    const VkImage im = i < kFogVolumes ? fog_vol_[i].image : i == kFogVolumes ? fog_src_.image : fog_pre_[i - kFogVolumes - 1].image;
                    barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                            VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                    vkCmdClearColorImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, i == kVolNoise ? &grey : &zero, 1, &r);
                    barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
                }
            });
        fog_ready_ = ok;   // (the programs too: load_fog)
    }
    {   // (noise generator 1's texture (renderer.h): noise_tex3d_create(gen, agl format 1 = R8_UNORM, 64, 64, 64), its slices
        // drawn into a 64-layer 2D array and copied in; GENERAL from here on. Not fatal: system slot 25 then stays black)
        bool ok = image(VK_FORMAT_R8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, cell_noise_rt_, 64, 64, 64);
        for (uint32_t z = 0; z < 64 && ok; z++) {
            VkImageViewCreateInfo nv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            nv.image = cell_noise_rt_.image, nv.viewType = VK_IMAGE_VIEW_TYPE_2D, nv.format = VK_FORMAT_R8_UNORM;
            nv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, z, 1};
            ok = vkCreateImageView(dev.device, &nv, nullptr, &cell_noise_rt_view_[z]) == VK_SUCCESS;
        }
        if (ok) {
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType = VK_IMAGE_TYPE_3D, ci.format = VK_FORMAT_R8_UNORM, ci.extent = {64, 64, 64};
            ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;   // (SRC: read_fog's copy)
            ok = dev.make_image(ci, cell_noise_) && (cell_noise_id_ = pool_.add_volume(cell_noise_.image, VK_FORMAT_R8_UNORM, false)) >= 0;
        }
        if (ok)
            ok = dev.run([&](VkCommandBuffer cb) {
                barrier(cb, cell_noise_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
            });
        cell_noise_ready_ = ok;   // (the program too: load_cell_noise)
    }
    {   // (the sky (renderer.h): the main view set's in-scatter LUT, 256x256 RGBA16F (sky_lut_set_setup's arg block), the
        // skybin's 3D part (256x32x16 RGBA16F, sky +0x330), both GENERAL from here on; agl's fullscreen triangle
        // (f_8090d600: three vertices of 8 halves, position xyz, a normal, uv; drawn by its index buffer (0, 2, 1),
        // f_8090ca10), here in that order)
        const VkFormat f16 = VK_FORMAT_R16G16B16A16_SFLOAT;
        bool ok = image(f16, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, sky_lut_, 1, 256, 256) &&
                  (sky_lut_id_ = pool_.add_image(sky_lut_.image, f16, 1, 1, {}, false)) >= 0;
        if (ok) {
            VkImageViewCreateInfo lv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            lv.image = sky_lut_.image, lv.viewType = VK_IMAGE_VIEW_TYPE_2D, lv.format = f16, lv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            ok = vkCreateImageView(dev.device, &lv, nullptr, &sky_lut_view_) == VK_SUCCESS;
        }
        if (ok) {
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType = VK_IMAGE_TYPE_3D, ci.format = f16, ci.extent = {256, 32, 16};
            ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            ok = dev.make_image(ci, sky_vol_) && (sky_vol_id_ = pool_.add_volume(sky_vol_.image, f16, false)) >= 0;
        }
        static const uint16_t kTri[3][8] = {{0xb800, 0x3800, 0, 0, 0, 0x3c00, 0, 0},
                                            {0xb800, 0xbe00, 0, 0, 0, 0x3c00, 0, 0x4000},
                                            {0x3e00, 0x3800, 0, 0, 0, 0x3c00, 0x4000, 0}};
        ok = ok && dev.make_buffer(sizeof kTri, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, true, tri_);
        if (ok) std::memcpy(tri_.map, kTri, sizeof kTri);
        if (ok)
            ok = dev.run([&](VkCommandBuffer cb) {
                barrier(cb, sky_lut_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
                barrier(cb, sky_vol_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
            });
        if (!ok) sky_why_ = "the sky's targets";
    }
    {   // (the env cube (renderer.h): the raw and probe cubes, B10G11R11 128^2 x 6 with 8 mips (the game's #637 and #469:
        // HSTEX format 122), cleared to 0 once; the face depth (pass_cubemap_depth_alloc's "render_cubemap_depth", D32F
        // 128^2); the cube sky's LUT (a second 256^2 RGBA16F set); sampler 258 (trilinear, clamped)
        const VkFormat cf = VK_FORMAT_B10G11R11_UFLOAT_PACK32, f16 = VK_FORMAT_R16G16B16A16_SFLOAT;
        auto cube = [&](Image& out) {
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
            ci.imageType = VK_IMAGE_TYPE_2D, ci.format = cf, ci.extent = {kCubeSize, kCubeSize, 1};
            ci.mipLevels = kCubeMips, ci.arrayLayers = 6, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            return dev.make_image(ci, out);
        };
        bool ok = cube(cube_raw_) && cube(cube_probe_) &&
                  image(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, cube_depth_, 1, kCubeSize, kCubeSize) &&
                  image(f16, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, sky_lut_cube_, 1, 256, 256);
        VkImageViewCreateInfo cv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        cv.viewType = VK_IMAGE_VIEW_TYPE_2D, cv.format = cf;
        for (int l = 0; l < 6 && ok; l++)
            for (uint32_t m = 0; m < kCubeMips && ok; m++) {
                cv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, m, 1, (uint32_t)l, 1};
                cv.image = cube_raw_.image;
                ok = vkCreateImageView(dev.device, &cv, nullptr, &cube_raw_rt_[l][m]) == VK_SUCCESS;
                cv.image = cube_probe_.image;
                ok = ok && vkCreateImageView(dev.device, &cv, nullptr, &cube_probe_rt_[l][m]) == VK_SUCCESS;
            }
        if (ok) {
            cv.image = cube_depth_.image, cv.format = VK_FORMAT_D32_SFLOAT, cv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
            ok = vkCreateImageView(dev.device, &cv, nullptr, &cube_depth_view_) == VK_SUCCESS;
            cv.image = sky_lut_cube_.image, cv.format = f16, cv.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            ok = ok && vkCreateImageView(dev.device, &cv, nullptr, &sky_lut_cube_view_) == VK_SUCCESS;
        }
        ok = ok && (cube_raw_id_ = pool_.add_image(cube_raw_.image, cf, 6, kCubeMips, {}, true)) >= 0 &&
             (cube_probe_id_ = pool_.add_image(cube_probe_.image, cf, 6, kCubeMips, {}, true)) >= 0 &&
             (sky_lut_cube_id_ = pool_.add_image(sky_lut_cube_.image, f16, 1, 1, {}, false)) >= 0;
        if (ok) {
            VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
            si.maxLod = VK_LOD_CLAMP_NONE;
            cube_sampler_ = pool_.add_sampler(si);
            ok = cube_sampler_ >= 0;
        }
        if (ok)
            ok = dev.run([&](VkCommandBuffer cb) {
                const VkClearColorValue zero{};
                const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, kCubeMips, 0, 6};
                for (VkImage im : {cube_raw_.image, cube_probe_.image}) {
                    barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                            VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                    vkCmdClearColorImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
                    barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
                }
                barrier(cb, sky_lut_cube_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
            });
        if (!ok) cube_why_ = "the env cube's targets";
        cube_ready_ = ok;   // (the programs too: load_cube)
    }
    color_id_ = pool_.add_image(color_.image, t.color, 1, 1, {}, false);
    tonemapped_id_ = pool_.add_image(tonemapped_.image, t.tonemapped, 1, 1, {}, false);
    standin_id_ = pool_.add_storage_image(standin_.image, VK_FORMAT_R8G8B8A8_UNORM);
    {   // (the post passes' sampler: linear, clamped (STOPGAP(post-sampler): the game's is not decoded); at texel centres it reads texels)
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.magFilter = si.minFilter = VK_FILTER_LINEAR, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        clamp_sampler_ = std::max(0, pool_.add_sampler(si));
        // (noise generator 1's sampler: the capture's image 581 is read with wrap repeat on all axes)
        si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        wrap_sampler_ = std::max(0, pool_.add_sampler(si));
    }
    {
        VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        pool_.shader_layout(ci);
        ci.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT, ci.codeSize = sizeof tonemap_spv, ci.pCode = tonemap_spv, ci.pName = "main";
        if (color_id_ < 0 || tonemapped_id_ < 0 || standin_id_ < 0 || dev.vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &tonemap_) != VK_SUCCESS)
            return error = "the tonemap pass", false;
    }
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_PIPELINE_STATISTICS, qi.queryCount = 1;
    qi.pipelineStatistics = VK_QUERY_PIPELINE_STATISTIC_VERTEX_SHADER_INVOCATIONS_BIT | VK_QUERY_PIPELINE_STATISTIC_CLIPPING_PRIMITIVES_BIT |
                            VK_QUERY_PIPELINE_STATISTIC_FRAGMENT_SHADER_INVOCATIONS_BIT;
    if (dev.features.pipelineStatisticsQuery && vkCreateQueryPool(dev.device, &qi, nullptr, &query_) != VK_SUCCESS) query_ = VK_NULL_HANDLE;
    return true;
}

bool Renderer::load_post(Assets& assets, std::string& error) {
    struct Want {
        const char* sarc;
        const char* archive;
        const char* program;
        uint32_t vs_variation, fs_variation;
        uint64_t vs_key, fs_key;
        Program* out;
    };
    const Want wants[] = {
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "hdr_compose", 0, 1920, 0x7429ff0f03692b43ull,
         0x73320e720a317817ull, &post_tonemap_},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_common.sharcb", "texture", 0, 0, 0xf2f1fee734612e86ull,
         0x8a0f095aef5b62f2ull, &post_present_},
        // (the bloom chain (pass_bloom_stage 0x8027e6c0): tools/dump/post_chain.json's code keys)
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "bloom_mask", 3, 3, 0x04667446f2bfe57eull,
         0x8b9e43edab6f1cd5ull, &post_bloom_[kBloomMask]},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "bloom_compose", 2, 2, 0x3234df86ca5d0099ull,
         0xb49333f38ad43b88ull, &post_bloom_[kBloomReduce]},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "bloom_gaussian", 0, 0, 0xba0dfb09796471eeull,
         0xcedbbdbdf3c3d815ull, &post_bloom_[kBloomGaussX]},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "bloom_gaussian", 1, 1, 0x7fa82c67c35d3065ull,
         0xa9948d1f15c1e343ull, &post_bloom_[kBloomGaussY]},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "bloom_compose", 0, 0, 0x13f294975e00b2f4ull,
         0x1a856d5d3d408735ull, &post_bloom_[kBloomUp]},
        // (the depth of field (pass_dof_stage 0x8027f550))
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "dof_mipmap", 1, 1, 0xfd4febf700693c7full,
         0xf587b7b6cdfc5d46ull, &post_dof_[kDofMipmap]},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_pfx.sharcb", "dof_final", 208, 208, 0x036a3d0d20a05a28ull,
         0x7ec46e127ebf7cbfull, &post_dof_[kDofFinal]},
        // (the sun's shadow mask: the Sage Room's variation 48 (SSAO 2, DYNAMIC_DEPTH_SHADOW 2))
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "shadow_pre_pass_merge", 48, 48, 0xb25d5396e4398b0bull,
         0xe520b2b15e5a17faull, &shadow_merge_},
        // (with the screen-space shadow: Hyrule Field's variation 120 (SS_SHADOW_TYPE 1, SSAO 2, DYNAMIC_DEPTH_SHADOW 2), the same VS)
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "shadow_pre_pass_merge", 120, 120, 0xb25d5396e4398b0bull,
         0x1548f5f99204d503ull, &shadow_merge_ss_},
        // (with the static depth shadow: Kokiri's variation 51 (STATIC_DEPTH_SHADOW_TYPE 1), the same VS)
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "shadow_pre_pass_merge", 51, 51, 0xb25d5396e4398b0bull,
         0xce62c81dd5a4d9b0ull, &shadow_merge_static_},
        // (without the cascades: Deku's variation 36 (SSAO 2, DYNAMIC_DEPTH_SHADOW 0), its own VS)
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "shadow_pre_pass_merge", 36, 36, 0xbdf04fe642c233dcull,
         0xa6ca4fba6181d394ull, &shadow_merge_nodyn_},
        // (the linear depth chain (pass_linear_depth_grid 0x8067d7a0): agl_common's full (16), half (209), quarter (216), one VS)
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_common.sharcb", "depth_buffer_ex_to_linear_full", 16, 16, 0x9cee381e3b5276cfull,
         0x4fbcb227cf342a6cull, &nld_full_},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_common.sharcb", "depth_buffer_ex_to_linear_half_quat", 209, 209,
         0x9cee381e3b5276cfull, 0x954261b81af3be1eull, &nld_half_prog_},
        {"Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_common.sharcb", "depth_buffer_ex_to_linear_half_quat", 216, 216,
         0x9cee381e3b5276cfull, 0xae33128f159f4a4dull, &nld_quarter_prog_},
        // (the water-volume pass (pass_closest_surface 0x80299510): water_volume's DRAW_TYPE 0-3, the HF capture's code keys)
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 2, 2, 0x26ba3caa3a445283ull,
         0xb6fcdbae068eae69ull, &water_prog_[0]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 5, 5, 0x26ba3caa3a445283ull,
         0xe03f8a917371f94cull, &water_prog_[1]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 8, 8, 0x9080a6f95c19a709ull,
         0x0f63c5091a0d4668ull, &water_prog_[2]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 11, 11, 0x6bf65827f38fe7c5ull,
         0x58116debc3508d5full, &water_prog_[3]},
        // (the plain items' (pass_closest_surface's blocks gated on the list's +0xc0): the surfaces with SHAPE_TYPE 1 (variation
        // = the second option's stride, 0x8029a290), the box passes with SHAPE_TYPE 0 (the first option's stride x 1 / 2 / 3,
        // 0x8029ac08, 0x8029b434, 0x8029c884); keys from the archive's variations)
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 1, 1, 0x37542b1b3efa508eull,
         0xb6fcdbae068eae69ull, &water_plain_prog_[0]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 3, 3, 0xee6e2e50f793cbeeull,
         0xe03f8a917371f94cull, &water_plain_prog_[1]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 6, 6, 0xc3e4e2201eb92f10ull,
         0x0f63c5091a0d4668ull, &water_plain_prog_[2]},
        {"Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", "water_volume", 9, 9, 0x07fc58f80ec0ebdfull,
         0x58116debc3508d5full, &water_plain_prog_[3]}};
    const uint8_t float_targets[8] = {};
    for (const Want& w : wants) {
        const Sharcb* a = assets.sharcb(w.sarc, w.archive, error);
        if (!a) return false;
        const Sharcb::ProgramEntry* p = a->program(w.program);
        StageBinary vs, fs;
        if (!p || !a->stage(*p, w.vs_variation, 0, vs) || !a->stage(*p, w.fs_variation, 1, fs))
            return error = std::string(w.archive) + ": no " + w.program, false;
        if (stage_key(vs) != w.vs_key || stage_key(fs) != w.fs_key) {
            char b[200];
            std::snprintf(b, sizeof b, "%s %s: stage keys %016llx / %016llx, not the frame's", w.archive, w.program,
                          (unsigned long long)stage_key(vs), (unsigned long long)stage_key(fs));
            return error = b, false;
        }
        if (!translate_program(*dev_, pool_, vs, fs, float_targets, *w.out, error)) return error = std::string(w.program) + ": " + error, false;
        if (std::strcmp(w.program, "water_volume") == 0) {   // (which banks each stage reads: the blocks' locations)
            std::string s;
            for (const TranslatedStage* ts : {&w.out->vs, &w.out->fs}) {
                s += ts == &w.out->vs ? " vs" : "; fs";
                for (const auto& [bank, bytes] : ts->cbufs) s += " c" + std::to_string(bank) + ":" + std::to_string(bytes);
            }
            std::printf("    note: water_volume variation %u:%s\n", w.vs_variation, s.c_str());
        }
    }
    if (!load_smaa(assets, error)) return false;
    if (!load_ssao(assets, error)) return false;
    if (!load_ss_shadow(assets, error)) return false;
    if (!load_sun_occlusion(assets, error)) return false;
    std::string why;
    if (fog_ready_ && !load_fog(assets, why)) fog_ready_ = false, fog_why_ = why;
    if (cell_noise_ready_) {
        // (noise generator 1: its vtable +0x70 0x80653810 draws the agl technique entry after noise_gradient's,
        // noise_cellular, variation 0 (IS_RENDER_CUBEMAP 0): VS 4bb0450e, FS 25364b96. Not fatal: slot 25 then stays black)
        const Sharcb* proc = assets.sharcb("Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_proc.sharcb", why);
        const Sharcb::ProgramEntry* np = proc ? proc->program("noise_cellular") : nullptr;
        StageBinary nvs, nfs;
        const uint8_t float_targets[8] = {};
        cell_noise_ready_ = np && proc->stage(*np, 0, 0, nvs) && proc->stage(*np, 0, 1, nfs) && stage_key(nvs) == 0x4bb0450e0636233bull &&
                            stage_key(nfs) == 0x25364b9625b6b3b7ull && translate_program(*dev_, pool_, nvs, nfs, float_targets, cell_noise_prog_, why);
        if (!cell_noise_ready_) std::printf("    note: noise_cellular variation 0 not loaded (%s): system slot 25 stays black\n", why.c_str());
    }
    if (!load_sky(assets, why)) sky_ready_ = false, sky_why_ = why;
    if (cube_ready_ && !load_cube(assets, why)) cube_ready_ = false, cube_why_ = why;
    probe_ready_ = load_probe_interp(assets, why);
    if (!probe_ready_) probe_why_ = why;
    return true;
}

bool Renderer::load_cube(Assets& assets, std::string& error) {
    // (pass_cubemap_filter 0x807d3000 and pass_env_cubemap 0x8025fee0's programs: agl_common's cubemap_mipmap (program table index 183) with USE_CUBEARRAY "0", and
    // texture_cube_map (index 46; the captures' VS 01de0c1c, FS a9b8dadc); AglShader's cube_map_probe_analyze (ab7699ee,
    // 16x16x1). Each found by its option / code key, its constant-buffer reads printed (which bank holds which block))
    const char* const agl = "Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs";
    const Sharcb* common = assets.sharcb(agl, "agl_common.sharcb", error);
    if (!common) return false;
    const uint8_t float_targets[8] = {};
    auto banks = [](const TranslatedStage& t) {
        std::string b;
        for (const auto& [bank, bytes] : t.cbufs) b += " c" + std::to_string(bank) + ":" + std::to_string(bytes);
        return b;
    };
    {
        const Sharcb::ProgramEntry* p = common->program("cubemap_mipmap");
        if (!p) return error = "agl_common.sharcb: no cubemap_mipmap", false;
        // (the variation: options in order, the last varying fastest (the sharcb's variation table); USE_CUBEARRAY "0", every other option its first value)
        uint32_t var = 0, stride = 1;
        bool found = false;
        for (size_t i = p->options.size(); i-- > 0;) {
            const auto& [name, values] = p->options[i];
            if (name == "USE_CUBEARRAY") {
                for (size_t v = 0; v < values.size(); v++)
                    if (values[v] == "0") var += (uint32_t)v * stride, found = true;
            }
            stride *= (uint32_t)std::max<size_t>(values.size(), 1);
        }
        if (!found) return error = "cubemap_mipmap: no USE_CUBEARRAY 0", false;
        StageBinary vs, fs;
        if (!common->stage(*p, var, 0, vs) || !common->stage(*p, var, 1, fs)) return error = "cubemap_mipmap: no stages", false;
        if (!translate_program(*dev_, pool_, vs, fs, float_targets, cube_mipmap_, error)) return error = "cubemap_mipmap: " + error, false;
        std::printf("    note: cubemap_mipmap: variation %u of %zu options, stages %016llx / %016llx, VS loads %#x%s, FS%s\n", var, p->options.size(),
                    (unsigned long long)cube_mipmap_.vs.key, (unsigned long long)cube_mipmap_.fs.key, cube_mipmap_.vs.loads, banks(cube_mipmap_.vs).c_str(),
                    banks(cube_mipmap_.fs).c_str());
    }
    {
        const Sharcb::ProgramEntry* p = common->program("texture_cube_map");
        StageBinary vs, fs;
        uint32_t v = 0;
        for (; p && v < 64; v++)
            if (common->stage(*p, v, 0, vs) && common->stage(*p, v, 1, fs) && stage_key(vs) == 0x01de0c1cc9aae946ull && stage_key(fs) == 0xa9b8dadc667bafdeull) break;
        if (!p || v == 64) return error = "agl_common.sharcb: no texture_cube_map variation with stages 01de0c1c / a9b8dadc", false;
        if (!translate_program(*dev_, pool_, vs, fs, float_targets, cube_copy_, error)) return error = "texture_cube_map: " + error, false;
        std::printf("    note: texture_cube_map: variation %u, VS loads %#x%s, FS%s\n", v, cube_copy_.vs.loads, banks(cube_copy_.vs).c_str(), banks(cube_copy_.fs).c_str());
    }
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("cube_map_probe_analyze");
    StageBinary sb;
    uint32_t v = 0;
    for (; pe && v < 64; v++)
        if (a->stage(*pe, v, 3, sb) && (sb.nvn_stage = 5, stage_key(sb) == 0xab7699ee7f536755ull)) break;
    if (!pe || v == 64) return error = "AglShader.sharcb: no cube_map_probe_analyze variation with code key ab7699ee7f536755", false;
    if (!translate_compute(*dev_, pool_, sb, cube_analyze_, error, {}, kSlotBytes)) return error = "cube_map_probe_analyze: " + error, false;
    const ComputeProgram& c = cube_analyze_;
    std::printf("    note: cube_map_probe_analyze: variation %u, local %ux%ux%u, ubo %u ssbo %u tex %u img %u, tex at %#x%s\n", v, c.local[0], c.local[1],
                c.local[2], c.ubo, c.ssbo, c.tex, c.img, c.tex_at(), banks(c.cs).c_str());
    if (c.local[0] != 16 || c.local[1] != 16 || c.local[2] != 1 || c.ubo < 2 || c.ssbo < 1 || c.tex < 1)
        return error = "cube_map_probe_analyze: not the captured bindings", false;
    std::printf("    note: cube_map_probe_analyze: ZOO-ONLY ordered float adds: %u adds on storage slot %d, %u slots a workgroup\n",
                c.ordered_adds, c.ordered_binding, c.slots_per_group);
    return true;
}

bool Renderer::load_sky(Assets& assets, std::string& error) {
    // (pass_sky_lut 0x802a1ab0's program, sky_bake_inscatter variation 3 (the bake's capture keys: VS c3db4c36, FS
    // 5638f0cf); sky_draw's sky_postfx_sky variation 16 (VS 47f29883, FS fd5ed85c); exposure_record_pass's sky_analyze
    // (AglShader, 499dbfd0, one 32x32 group))
    const char* const agl = "Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs";
    const Sharcb* pfx = assets.sharcb(agl, "agl_technique_pfx.sharcb", error);
    if (!pfx) return false;
    struct Want {
        const char* program;
        uint32_t variation;
        uint64_t vs_key, fs_key;
        Program* out;
    };
    const Want wants[2] = {{"sky_bake_inscatter", 3, 0xc3db4c36cc185af4ull, 0x5638f0cfa2897d74ull, &sky_bake_},
                           {"sky_postfx_sky", 16, 0x47f298834098c29dull, 0xfd5ed85c82643039ull, &sky_draw_}};
    const uint8_t float_targets[8] = {};
    for (const Want& w : wants) {
        const Sharcb::ProgramEntry* p = pfx->program(w.program);
        StageBinary vs, fs;
        if (!p || !pfx->stage(*p, w.variation, 0, vs) || !pfx->stage(*p, w.variation, 1, fs))
            return error = std::string("agl_technique_pfx.sharcb: no ") + w.program + " " + std::to_string(w.variation), false;
        if (stage_key(vs) != w.vs_key || stage_key(fs) != w.fs_key) {
            char b[200];
            std::snprintf(b, sizeof b, "%s %u: stage keys %016llx / %016llx, not the frame's", w.program, w.variation, (unsigned long long)stage_key(vs),
                          (unsigned long long)stage_key(fs));
            return error = b, false;
        }
        if (!translate_program(*dev_, pool_, vs, fs, float_targets, *w.out, error)) return error = std::string(w.program) + ": " + error, false;
        // (agl's fullscreen triangle feeds attribute 0 only: f_80905430's vertex array, slot 0 the stream's element 0)
        if (w.out->vs.loads & ~1u) return error = std::string(w.program) + ": reads vertex attributes other than 0", false;
    }
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("sky_analyze");
    StageBinary sb;
    uint32_t v = 0;
    for (; pe && v < 64; v++)
        if (a->stage(*pe, v, 3, sb) && (sb.nvn_stage = 5, stage_key(sb) == 0x499dbfd0721d2858ull)) break;
    if (!pe || v == 64) return error = "AglShader.sharcb: no sky_analyze variation with code key 499dbfd0721d2858", false;
    std::printf("    note: sky_analyze: variation %u\n", v);
    if (!translate_compute(*dev_, pool_, sb, sky_analyze_, error, {}, kSlotBytes)) return error = "sky_analyze: " + error, false;
    const ComputeProgram& c = sky_analyze_;
    std::printf("    note: sky_analyze: ZOO-ONLY ordered float adds: %u adds on storage slot %d, %u slots a workgroup\n", c.ordered_adds,
                c.ordered_binding, c.slots_per_group);
    if (c.local[0] != 32 || c.local[1] != 32 || c.local[2] != 1 || c.ubo < 1 || c.ssbo < 1 || c.tex < 1) {
        char b[200];
        std::snprintf(b, sizeof b, "sky_analyze: local %ux%ux%u, ubo %u ssbo %u tex %u: not the captured layout", c.local[0], c.local[1], c.local[2], c.ubo,
                      c.ssbo, c.tex);
        return error = b, false;
    }
    sky_ready_ = sky_lut_id_ >= 0 && sky_vol_id_ >= 0 && tri_.buffer;
    if (!sky_ready_) return error = "the sky's targets", false;
    return true;
}

bool Renderer::load_probe_interp(Assets& assets, std::string& error) {
    // (depth_grid_buffers_create 0x80366600 stores the program at mgr +0x210: AglShader's light_probe_interpolator, found
    // here by the captured dispatch's code key)
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("light_probe_interpolator");
    StageBinary sb;
    uint32_t v = 0;
    for (; pe && v < 64; v++)
        if (a->stage(*pe, v, 3, sb) && (sb.nvn_stage = 5, stage_key(sb) == 0x4b03b3040d7cf076ull)) break;
    if (!pe || v == 64) return error = "AglShader.sharcb: no light_probe_interpolator variation with code key 4b03b3040d7cf076", false;
    if (!translate_compute(*dev_, pool_, sb, probe_interp_, error)) return error = "light_probe_interpolator: " + error, false;
    const ComputeProgram& c = probe_interp_;
    std::printf("    note: light_probe_interpolator: variation %u, local %ux%ux%u, ubo %u ssbo %u tex %u\n", v, c.local[0], c.local[1], c.local[2],
                c.ubo, c.ssbo, c.tex);
    if (c.local[0] != 128 || c.local[1] != 1 || c.local[2] != 1 || c.ubo < 3 || c.ssbo < 5 || c.tex < 2) {
        char b[200];
        std::snprintf(b, sizeof b, "light_probe_interpolator: local %ux%ux%u, ubo %u ssbo %u tex %u: not the captured layout", c.local[0], c.local[1],
                      c.local[2], c.ubo, c.ssbo, c.tex);
        return error = b, false;
    }
    return true;
}

bool Renderer::upload_sky_volume(const std::vector<uint16_t>& texels, std::string& error) {
    const VkDeviceSize bytes = 256ull * 32 * 16 * 8;
    if (texels.size() * 2 != bytes) return error = "the skybin's 3D part is not 256x32x16 RGBA16F", false;
    Device& dev = *dev_;
    Buffer up;
    if (!dev.make_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, up)) return error = "the skybin's upload buffer", false;
    std::memcpy(up.map, texels.data(), bytes);
    vmaFlushAllocation(dev.vma, up.alloc, 0, VK_WHOLE_SIZE);
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, sky_vol_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {256, 32, 16};
        vkCmdCopyBufferToImage(cb, up.buffer, sky_vol_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        barrier(cb, sky_vol_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    dev.free_buffer(up);
    if (!ok) return error = "the skybin's upload", false;
    sky_vol_src_ = &texels;
    return true;
}

int Renderer::upload_input(uint32_t format, uint32_t width, uint32_t height, uint32_t layers, const std::vector<uint8_t>& texels, std::string& error) {
    if (!dev_) return error = "no device", -1;
    Device& dev = *dev_;
    const VkFormat f = (VkFormat)format;
    const bool depth = f == VK_FORMAT_D32_SFLOAT || f == VK_FORMAT_D16_UNORM || f == VK_FORMAT_D24_UNORM_S8_UINT || f == VK_FORMAT_D32_SFLOAT_S8_UINT;
    if (f == VK_FORMAT_X8_D24_UNORM_PACK32) return error = "X8_D24 is not read as a depth image by the pool", -1;
    const VkImageAspectFlags aspect = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const bool cube = layers >= 6 && layers % 6 == 0 && width == height;
    Input in;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.flags = cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0;
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {width, height, 1}, ci.mipLevels = 1, ci.arrayLayers = layers;
    ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (!dev.make_image(ci, in.image)) return error = "the input image (format " + std::to_string(format) + ")", -1;
    if (layers > 1 && !depth) {
        VkImageCreateInfo vi = ci;
        vi.flags = 0, vi.imageType = VK_IMAGE_TYPE_3D, vi.extent = {width, height, layers}, vi.arrayLayers = 1;
        if (!dev.make_image(vi, in.volume)) return dev.free_image(in.image), error = "the input's 3D twin", -1;
    }
    Buffer up;
    if (!dev.make_buffer(texels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, up)) {
        dev.free_image(in.image), dev.free_image(in.volume);
        return error = "the input's upload buffer", -1;
    }
    std::memcpy(up.map, texels.data(), texels.size());
    vmaFlushAllocation(dev.vma, up.alloc, 0, VK_WHOLE_SIZE);
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        auto copy = [&](VkImage im, bool vol) {
            barrier(cb, im, aspect, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_MEMORY_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkBufferImageCopy c{};
            c.imageSubresource = {aspect, 0, 0, vol ? 1 : layers};
            c.imageExtent = {width, height, vol ? layers : 1};
            vkCmdCopyBufferToImage(cb, up.buffer, im, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            barrier(cb, im, aspect, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        };
        copy(in.image.image, false);
        if (in.volume.image) copy(in.volume.image, true);
    });
    dev.free_buffer(up);
    if (ok) in.id = pool_.add_image(in.image.image, f, layers, 1, VkComponentMapping{}, cube, in.volume.image, in.volume.image ? f : VK_FORMAT_UNDEFINED);
    if (in.id < 0) {
        dev.free_image(in.image), dev.free_image(in.volume);
        return error = ok ? "the pool is full" : "the input's upload", -1;
    }
    pool_.set_name(in.id, "game input");
    inputs_.push_back(in);
    return in.id;
}

void Renderer::set_input_subs(std::vector<InputSub> subs) { g_input_subs = std::move(subs); }
const std::vector<Renderer::InputSub>& Renderer::input_subs() const { return g_input_subs; }

void Renderer::clear_inputs() {
    g_input_subs.clear();
    for (Input& in : inputs_) {
        pool_.remove_image(in.id);
        dev_->free_image(in.image), dev_->free_image(in.volume);
    }
    inputs_.clear();
}

std::vector<std::string> Renderer::indirect_report() const {
    std::vector<std::string> out;
    if (!indirect_log_.buffer || !dev_) return out;
    vmaInvalidateAllocation(dev_->vma, indirect_log_.alloc, 0, VK_WHOLE_SIZE);
    for (size_t i = 0; i < indirect_reads_.size(); i++) {
        uint32_t w[4];
        std::memcpy(w, (const uint8_t*)indirect_log_.map + 16 * i, 16);
        const IndirectRead& r = indirect_reads_[i];
        const bool over = w[0] > r.limit[0] || w[1] > r.limit[1] || w[2] > r.limit[2];
        char b[320];
        std::snprintf(b, sizeof b, "%s: {%u, %u, %u} (word 3 %u), limits {%u, %u, %u}%s", r.what.c_str(), w[0], w[1], w[2], w[3], r.limit[0], r.limit[1],
                      r.limit[2], over ? " OVER" : "");
        out.push_back(b);
    }
    return out;
}

namespace {

// ---- the effects' port draws (set_vfx_port): the NVN layer's packed objects as the capture hands them over ----

/// An NVN program as the emulator's NVN layer keeps it in place (renderer/api/rx_nvn.h nvn_prog): per stage the code's
/// GPU address and the control section's guest address
struct PortNvnProgram {
    uint32_t magic, nstage;
    struct { uint64_t data, control; } sd[6];
    uint64_t serial;
};
static_assert(sizeof(PortNvnProgram) == 0x70);
/// A descriptor record (model_mirror.c struct vfx_texdesc, GuestTag::kVfxTexDesc)
struct PortDescriptor {
    uint32_t kind, id;   // (kind 1 texture, 2 sampler)
    uint32_t words[10];
    uint8_t sampler[0x30];   // (nvn_samp_par, 0x2c bytes)
    char name[128];          // (the texture store record's name; empty: not a store texture)
};
static_assert(sizeof(PortDescriptor) == 0xe0);

/// A handed-over program translated: its vertex and fragment stages from their control sections (0xd8 bytes, the NVN
/// stage at +0x56, the code area's end at +0x44) and their code (GuestTag::kEmitterBuffer at the code's GPU address)
bool vfx_port_program(Device& dev, const Pool& pool, const GuestObjects& go, uint64_t at, Program& out, std::string& why) {
    PortNvnProgram p;
    const uint8_t* b = go.find(at, sizeof p, GuestTag::kVfxObj);
    if (!b) return why = "the program object not handed over", false;
    std::memcpy(&p, b, sizeof p);
    if (p.nstage > 6) return why = "a program with " + std::to_string(p.nstage) + " stages", false;
    StageBinary st[2];
    for (uint32_t i = 0; i < p.nstage; i++) {
        const uint8_t* ctl = go.find(p.sd[i].control, 0xd8, GuestTag::kVfxObj);
        if (!ctl) return why = "a control section not handed over", false;
        uint32_t end = 0;
        uint16_t stage = 0;
        std::memcpy(&end, ctl + 0x44, 4), std::memcpy(&stage, ctl + 0x56, 2);
        const uint8_t* code = end ? go.find(p.sd[i].data, end, GuestTag::kEmitterBuffer) : nullptr;
        if (!code) return why = "a stage's code not handed over", false;
        if (stage <= 1) st[stage] = StageBinary{stage, ctl, 0xd8, code, end};
    }
    if (!st[0].code || !st[1].code) return why = "no vertex and fragment stage", false;
    const uint8_t float_targets[8] = {};
    return translate_program(dev, pool, st[0], st[1], float_targets, out, why);
}

/// An NVN sampler's create info: the back end's rule (renderer/vk_pool.cpp sampler_key with compare false), without the
/// user's filtering overrides
VkSamplerCreateInfo vfx_port_sampler(const uint8_t raw[0x30], const Device& dev) {
    struct {
        uint8_t minf, magf, ws, wt, wr, cmp_mode, cmp_func, reduction;
        float lod_min, lod_max, lod_bias, aniso, border[4], lod_snap;
    } p;
    static_assert(sizeof p == 0x2c);
    std::memcpy(&p, raw, sizeof p);
    auto wrap = [](uint8_t w) {
        switch (w) {
        case NVN_WRAP_MODE_REPEAT: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
        case NVN_WRAP_MODE_MIRRORED_REPEAT: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
        case NVN_WRAP_MODE_CLAMP_TO_BORDER: case NVN_WRAP_MODE_MIRROR_CLAMP_TO_BORDER: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
        case NVN_WRAP_MODE_MIRROR_CLAMP: case NVN_WRAP_MODE_MIRROR_CLAMP_TO_EDGE: return VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE;
        default: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        }
    };
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.magFilter = p.magf == NVN_MAG_FILTER_NEAREST ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.minFilter = (p.minf == NVN_MIN_FILTER_NEAREST || p.minf == NVN_MIN_FILTER_NEAREST_MIPMAP_NEAREST || p.minf == NVN_MIN_FILTER_NEAREST_MIPMAP_LINEAR)
                       ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.mipmapMode = (p.minf == NVN_MIN_FILTER_NEAREST_MIPMAP_LINEAR || p.minf == NVN_MIN_FILTER_LINEAR_MIPMAP_LINEAR) ? VK_SAMPLER_MIPMAP_MODE_LINEAR
                                                                                                                    : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    ci.addressModeU = wrap(p.ws), ci.addressModeV = wrap(p.wt), ci.addressModeW = wrap(p.wr);
    ci.mipLodBias = std::clamp(p.lod_bias, -dev.props.limits.maxSamplerLodBias, dev.props.limits.maxSamplerLodBias);
    ci.anisotropyEnable = p.aniso > 1.0f && dev.features.samplerAnisotropy;
    ci.maxAnisotropy = std::clamp(p.aniso, 1.0f, dev.props.limits.maxSamplerAnisotropy);
    ci.compareOp = VK_COMPARE_OP_ALWAYS;
    ci.minLod = std::max(0.0f, p.lod_min);
    ci.maxLod = (p.minf == NVN_MIN_FILTER_NEAREST || p.minf == NVN_MIN_FILTER_LINEAR) ? ci.minLod + 0.25f : std::max(ci.minLod, p.lod_max);
    const bool black = !p.border[0] && !p.border[1] && !p.border[2], white = p.border[0] == 1.0f && p.border[1] == 1.0f && p.border[2] == 1.0f;
    ci.borderColor = black && p.border[3] == 1.0f ? VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK
                   : white && p.border[3] == 1.0f ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    return ci;
}

/// NVN's blend function and equation as Vulkan's (renderer/vk_draw.cpp blend_factor / blend_op)
VkBlendFactor vfx_port_blend_factor(uint32_t f) {
    switch (f) {
    case NVN_BLEND_FUNC_ZERO: return VK_BLEND_FACTOR_ZERO;
    case NVN_BLEND_FUNC_ONE: return VK_BLEND_FACTOR_ONE;
    case NVN_BLEND_FUNC_SRC_COLOR: return VK_BLEND_FACTOR_SRC_COLOR;
    case NVN_BLEND_FUNC_ONE_MINUS_SRC_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case NVN_BLEND_FUNC_SRC_ALPHA: return VK_BLEND_FACTOR_SRC_ALPHA;
    case NVN_BLEND_FUNC_ONE_MINUS_SRC_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case NVN_BLEND_FUNC_DST_ALPHA: return VK_BLEND_FACTOR_DST_ALPHA;
    case NVN_BLEND_FUNC_ONE_MINUS_DST_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case NVN_BLEND_FUNC_DST_COLOR: return VK_BLEND_FACTOR_DST_COLOR;
    case NVN_BLEND_FUNC_ONE_MINUS_DST_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    case NVN_BLEND_FUNC_SRC_ALPHA_SATURATE: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
    case NVN_BLEND_FUNC_CONSTANT_COLOR: return VK_BLEND_FACTOR_CONSTANT_COLOR;
    case NVN_BLEND_FUNC_CONSTANT_ALPHA: return VK_BLEND_FACTOR_CONSTANT_ALPHA;
    case NVN_BLEND_FUNC_ONE_MINUS_CONSTANT_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR;
    case NVN_BLEND_FUNC_ONE_MINUS_CONSTANT_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA;
    case NVN_BLEND_FUNC_SRC1_COLOR: return VK_BLEND_FACTOR_SRC1_COLOR;
    case NVN_BLEND_FUNC_SRC1_ALPHA: return VK_BLEND_FACTOR_SRC1_ALPHA;
    case NVN_BLEND_FUNC_ONE_MINUS_SRC1_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR;
    case NVN_BLEND_FUNC_ONE_MINUS_SRC1_ALPHA: return VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
VkBlendOp vfx_port_blend_op(uint32_t e) {
    switch (e) {
    case NVN_BLEND_EQUATION_SUB: return VK_BLEND_OP_SUBTRACT;
    case NVN_BLEND_EQUATION_REVERSE_SUB: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case NVN_BLEND_EQUATION_MIN: return VK_BLEND_OP_MIN;
    case NVN_BLEND_EQUATION_MAX: return VK_BLEND_OP_MAX;
    default: return VK_BLEND_OP_ADD;
    }
}
/// The port's g3d primitive as Vulkan's: nvn_primitive_from_g3d 0x812c3470's table g_83e79c60 (g3d -> NVN: 0, 1, 3, 4,
/// 5, 10, 11, 12, 13, 14, 1, 6, 7, 5, 3), then the back end's (renderer/vk_draw.cpp topology); false: none (quads, line
/// loops, patches)
bool vfx_port_topology(int32_t g3d, VkPrimitiveTopology& t) {
    static const uint8_t kNvn[15] = {0, 1, 3, 4, 5, 10, 11, 12, 13, 14, 1, 6, 7, 5, 3};
    if (g3d < 0 || g3d >= 15) return false;
    switch (kNvn[g3d]) {
    case NVN_DRAW_PRIMITIVE_POINTS: t = VK_PRIMITIVE_TOPOLOGY_POINT_LIST; return true;
    case NVN_DRAW_PRIMITIVE_LINES: t = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; return true;
    case NVN_DRAW_PRIMITIVE_LINE_STRIP: t = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP; return true;
    case NVN_DRAW_PRIMITIVE_TRIANGLES: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; return true;
    case NVN_DRAW_PRIMITIVE_TRIANGLE_STRIP: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP; return true;
    case NVN_DRAW_PRIMITIVE_TRIANGLE_FAN: case NVN_DRAW_PRIMITIVE_POLYGON: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN; return true;
    case NVN_DRAW_PRIMITIVE_LINES_ADJACENCY: t = VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY; return true;
    case NVN_DRAW_PRIMITIVE_LINE_STRIP_ADJACENCY: t = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY; return true;
    case NVN_DRAW_PRIMITIVE_TRIANGLES_ADJACENCY: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY; return true;
    case NVN_DRAW_PRIMITIVE_TRIANGLE_STRIP_ADJACENCY: t = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY; return true;
    default: return false;
    }
}

}  // namespace

bool Renderer::set_vfx_port(const GuestObjects* gop, Assets& assets, std::string& why) {
    Device& dev = *dev_;
    vfx_port_.frame = VfxPortFrame{};
    vfx_port_.valid = false;
    vfx_port_.texture_ids.clear(), vfx_port_.sampler_ids.clear();
    if (!gop) return why = "no guest objects this frame", false;
    const GuestObjects& go = *gop;
    if (!vfx_port_run(go, vfx_port_.frame)) return why = "no draw_method_dispatch calls handed over", false;
    std::map<uint32_t, PortDescriptor> tex, smp;
    for (const GuestObjects::Range* r : go.records(GuestTag::kVfxTexDesc)) {
        if (r->bytes.size() < sizeof(PortDescriptor)) continue;
        PortDescriptor d;
        std::memcpy(&d, r->bytes.data(), sizeof d);
        (d.kind == 1 ? tex : smp)[d.id] = d;
    }
    size_t programs = 0, program_fails = 0, uploaded = 0, upload_fails = 0, not_store = 0, no_desc = 0;
    for (const VfxPortCall& c : vfx_port_.frame.calls)
        for (const VfxPortDraw& d : c.draws) {
            if (d.program && !vfx_port_.programs.count(d.program)) {
                Program& p = vfx_port_.programs[d.program];
                std::string w;
                if (vfx_port_program(dev, pool_, go, d.program, p, w)) programs++;
                else {
                    program_fails++;
                    std::fprintf(stderr, "hr: effects port: program %#llx not translated: %s\n", (unsigned long long)d.program, w.c_str());
                }
            }
            for (const VfxPortDraw::Texture& t : d.textures) {
                if (!vfx_port_.texture_ids.count(t.texture)) {
                    int id = -1;
                    const auto it = tex.find(t.texture);
                    if (it == tex.end()) no_desc++;
                    else if (!it->second.name[0]) not_store++;
                    else {
                        const std::string name(it->second.name, strnlen(it->second.name, sizeof it->second.name));
                        auto im = vfx_port_images_.find(name);
                        if (im == vfx_port_images_.end()) {
                            Image image;
                            std::string desc, w;
                            const int nid = upload_store_texture(dev, pool_, assets, name, image, desc, w);
                            if (nid >= 0) im = vfx_port_images_.emplace(name, std::make_pair(nid, image)).first, uploaded++;
                            else {
                                upload_fails++;
                                std::fprintf(stderr, "hr: effects port: texture '%s' not uploaded: %s\n", name.c_str(), w.c_str());
                            }
                        }
                        if (im != vfx_port_images_.end()) id = im->second.first;
                    }
                    vfx_port_.texture_ids[t.texture] = id;
                }
                if (!vfx_port_.sampler_ids.count(t.sampler)) {
                    const auto it = smp.find(t.sampler);
                    vfx_port_.sampler_ids[t.sampler] = it == smp.end() ? 0u : (uint32_t)std::max(0, pool_.add_sampler(vfx_port_sampler(it->second.sampler, dev)));
                }
            }
        }
    vfx_port_.valid = true;
    std::fprintf(stderr, "hr: effects port at present %lld: %zu programs translated (%zu not), %zu store textures uploaded (%zu failed, %zu kept), "
                 "%zu texture descriptors not a store texture, %zu not handed over; %zu samplers\n",
                 go.present, programs, program_fails, uploaded, upload_fails, vfx_port_images_.size() - uploaded, not_store, no_desc, vfx_port_.sampler_ids.size());
    return true;
}

bool Renderer::set_cluster(const GuestObjects* go, Assets& assets, std::string& why) {
    cluster_.valid = false;
    if (!dev_) return why = "no device", false;
    if (!cluster_loaded_) {
        // (the programs: system program 249 "view_frustum_cluster" of archive 0 (heap_graphics_rest 0x80b72340's table
        // 0x84c23b50, matched by name at 0x80b72548), agl_common.sharcb; f_80b66980's holder: variation 0 = the program
        // itself, the set's [H+0x20] programs variations 1.., their count [H+0x18] = the product of the options' value
        // counts - 1 (0x80b66cec). Location words: Sharcb::compute_location by the slot names the setup gives (case
        // 0x80b76978: uniform 0 AglViewFrustumClusterUBO; storage 0..4 AglViewFrustumClusterDataSSBO,
        // AglEnvObjBoundingDataSSBO, AglEnvObjIndexSSBO, AglTempSSBO, AglOcclusionDepthData))
        const Sharcb* common = assets.sharcb("Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_common.sharcb", why);
        if (!common) return false;
        const Sharcb::ProgramEntry* pe = common->program("view_frustum_cluster");
        if (!pe) return why = "agl_common.sharcb: no view_frustum_cluster", false;
        int32_t product = 1;   // (shader_program_variations_build 0x80b66c94..0x80b66da0: see set_occlusion)
        for (const auto& [name, values] : pe->options) product *= (int32_t)values.size();
        cluster_set_count_ = product - 1 != 0 && product > 0 ? (uint32_t)(product - 1) : 0;
        static const char* const kSsbo[5] = {"AglViewFrustumClusterDataSSBO", "AglEnvObjBoundingDataSSBO", "AglEnvObjIndexSSBO", "AglTempSSBO",
                                             "AglOcclusionDepthData"};
        // (the captures' code keys, a check: variations 0 / 1 / 2 (docs/graphics/lights.md 2))
        static const uint64_t kKeys[3] = {0x138596a0ca6720c8ull, 0x4f38333932b6953eull, 0x7984161db3e053b5ull};
        for (uint32_t v = 0; v < 3; v++) {
            StageBinary sb;
            if (!common->stage(*pe, v, 3, sb)) return why = "view_frustum_cluster: no compute stage of variation " + std::to_string(v), false;
            sb.nvn_stage = 5;
            if (stage_key(sb) != kKeys[v]) std::fprintf(stderr, "hr: cluster: variation %u's code key %016llx is not the captures' %016llx\n", v,
                                                       (unsigned long long)stage_key(sb), (unsigned long long)kKeys[v]);
            std::string err;
            if (!translate_compute(*dev_, pool_, sb, cluster_prog_[v], err)) return why = "view_frustum_cluster " + std::to_string(v) + ": " + err, false;
            cluster_ubo_word_[v] = common->compute_location(*pe, v, false, "AglViewFrustumClusterUBO");
            for (uint32_t k = 0; k < 5; k++) cluster_ssbo_words_[v][4 * k] = common->compute_location(*pe, v, true, kSsbo[k]);
            std::string banks;
            for (const auto& [bank, used] : cluster_prog_[v].cs.cbufs) banks += " c" + std::to_string(bank) + ":" + std::to_string(used);
            std::fprintf(stderr, "hr: cluster: variation %u: banks%s; ubo %u ssbo %u\n", v, banks.c_str(), cluster_prog_[v].ubo, cluster_prog_[v].ssbo);
            std::fprintf(stderr, "hr: cluster: variation %u: ubo %08x, ssbo %08x %08x %08x %08x %08x; local %ux%ux%u\n", v, cluster_ubo_word_[v],
                         cluster_ssbo_words_[v][0], cluster_ssbo_words_[v][4], cluster_ssbo_words_[v][8], cluster_ssbo_words_[v][12], cluster_ssbo_words_[v][16],
                         cluster_prog_[v].local[0], cluster_prog_[v].local[1], cluster_prog_[v].local[2]);
        }
        cluster_loaded_ = true;
    }
    if (!go) return why = "no guest objects this frame", false;
    const auto recs = go->records(GuestTag::kCluster);
    if (recs.empty()) return why = "no cluster record", false;
    // (model_mirror.c struct cluster_rec: u64 C, the object 0x600, the blocks [C+0x420] / [C+0x428] 0x90 each, the counters
    // 16 words, records, index_bytes, occlusion_bytes, eod_capacity; then the variable parts)
    constexpr size_t kRec = 8 + 0x600 + 0x120 + 0x40 + 0x10;
    const std::vector<uint8_t>& b = recs.back()->bytes;
    if (b.size() < kRec) return why = "a short cluster record", false;
    ClusterInputs& c = cluster_;
    c.object.assign(b.begin() + 8, b.begin() + 8 + 0x600);
    c.cluster_data.assign(b.begin() + 0x608, b.begin() + 0x698);
    c.bounding_obj.assign(b.begin() + 0x698, b.begin() + 0x728);
    std::memcpy(c.counters, b.data() + 0x728, sizeof c.counters);
    uint32_t n[4];
    std::memcpy(n, b.data() + 0x768, sizeof n);
    const size_t need = kRec + n[1] + (n[0] ? 0x50ull * n[0] + 0x10 + 0x60ull * n[0] : 0) + n[2];
    if (b.size() < need) return why = "a short cluster record", false;
    size_t at = kRec;
    auto take = [&](std::vector<uint8_t>& v, size_t len) { v.assign(b.begin() + (ptrdiff_t)at, b.begin() + (ptrdiff_t)(at + len)), at += len; };
    take(c.index, n[1]);
    take(c.bounding, n[0] ? 0x50ull * n[0] : 0);
    take(c.eod, n[0] ? 0x10 + 0x60ull * n[0] : 0);
    take(c.occlusion, n[2]);
    c.eod_capacity = n[3];
    // (hr's ClusterData: the engine's block size ([C+0x420]'s member size); kept, made again when the size changes)
    uint32_t cd = 0;
    std::memcpy(&cd, c.cluster_data.data() + 0x40, 4);
    const VkDeviceSize granule = 64u << 10, bytes = ((VkDeviceSize)cd + granule - 1) / granule * granule;
    if (!cd) return why = "no ClusterData block", false;
    if (cluster_data_.size != bytes) {
        if (cluster_data_.buffer) pool_.unmap_storage(cluster_data_guest_, cluster_data_.size), dev_->free_buffer(cluster_data_);
        if (!dev_->make_buffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, cluster_data_, true))
            return why = "ClusterData's buffer", false;
        cluster_data_guest_ = pool_.map_storage(cluster_data_);
        cluster_fresh_ = true;
    }
    c.valid = true;
    return true;
}

/// The primitive shapes hr draws the small passes' meshes with (agl::PrimitiveShape's builders): the box (+0x638's
/// vertices, its triangles +0x760 and lines +0x7c8) and the unit cylinder (+0x2298's vertices, its triangles +0x23c0 and
/// lines +0x24f8, levels 0..2) in one buffer, hr's PrimitiveShapeMeshes / VertexArrays objects standing for the engine's
/// singletons (hr/pass_draw_sink.h: the draws find their geometry by those objects' members). Once
bool Renderer::load_primitive_shapes(std::string& why) {
    if (prim_loaded_) return true;
    agl::PrimitiveVertex box_verts[agl::PrimitiveBoxVertexCount] = {};
    agl::PrimitiveVertex cyl_verts[agl::PrimitiveCylinderVertexCount] = {};
    agl::PrimitiveVertexBufferDesc box_desc{}, cyl_desc{};
    agl::BuildPrimitiveBoxVertices(box_verts, &box_desc);
    agl::BuildPrimitiveCylinderVertices(cyl_verts, &cyl_desc);
    std::vector<uint8_t> g;
    auto put = [&](const void* p, size_t n) {
        const size_t at = (g.size() + 15) & ~size_t(15);
        g.resize(at + n);
        std::memcpy(g.data() + at, p, n);
        return (VkDeviceSize)at;
    };
    prim_box_vb_ = put(box_verts, sizeof box_verts);
    prim_cyl_vb_ = put(cyl_verts, sizeof cyl_verts);
    prim_meshes_ = std::make_unique<agl::PrimitiveShapeMeshes>();
    prim_arrays_ = std::make_unique<agl::PrimitiveShapeVertexArrays>();
    prim_index_.clear();
    auto stream = [&](agl::IndexStream& s, const uint16_t* idx, uint32_t count, uint32_t primitive) {
        s.indexType = 1;
        s.primitive = primitive;
        s.indexCount = count;
        prim_index_[&s] = {put(idx, count * sizeof(uint16_t)), count, primitive == agl::PrimitiveTopology::kLines};
    };
    {
        uint8_t tris[agl::PrimitiveBoxTriangleIndexCount] = {}, lines[agl::PrimitiveBoxLineIndexCount] = {};
        agl::BuildPrimitiveBoxTriangles(tris);
        agl::BuildPrimitiveBoxLines(lines);
        uint16_t t16[agl::PrimitiveBoxTriangleIndexCount], l16[agl::PrimitiveBoxLineIndexCount];
        for (uint32_t i = 0; i < agl::PrimitiveBoxTriangleIndexCount; i++) t16[i] = tris[i];
        for (uint32_t i = 0; i < agl::PrimitiveBoxLineIndexCount; i++) l16[i] = lines[i];
        stream(prim_meshes_->boxTriangles, t16, agl::PrimitiveBoxTriangleIndexCount, agl::PrimitiveTopology::kTriangles);
        stream(prim_meshes_->boxLines, l16, agl::PrimitiveBoxLineIndexCount, agl::PrimitiveTopology::kLines);
    }
    for (uint32_t k = 0; k < 3; k++) {
        uint16_t idx[agl::PrimitiveCylinderMaxIndexCount] = {};
        uint32_t n = agl::BuildPrimitiveCylinderIndices(false, k, idx, agl::PrimitiveCylinderMaxIndexCount);
        stream(prim_meshes_->cylinders[k], idx, n, agl::PrimitiveTopology::kTriangles);
        n = agl::BuildPrimitiveCylinderIndices(true, k, idx, agl::PrimitiveCylinderMaxIndexCount);
        stream(prim_meshes_->cylinderLines[k], idx, n, agl::PrimitiveTopology::kLines);
    }
    if (!dev_->make_buffer(g.size(), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, prim_geo_)) return why = "primitive shape geometry", false;
    std::memcpy(prim_geo_.map, g.data(), g.size());
    // (the vertex arrays: the box's (+0x008: the position), the cylinder's (+0x5a8: position and normal); +0x1e8, the
    // camera alpha renderer's box, reads position and normal like the cylinder's)
    const agl::PrimitiveVertexArrayDesc vb = agl::BuildPrimitiveBoxVertexArray(box_desc), vc = agl::BuildPrimitiveCylinderVertexArray(cyl_desc);
    auto layout = [](const agl::PrimitiveVertexArrayDesc& d, uint32_t n, VkDeviceSize vb_off) {
        PrimLayout l;
        l.count = n;
        for (uint32_t s = 0; s < n; s++) l.attr[s][0] = d.attribs[s].format, l.attr[s][1] = d.attribs[s].offset, l.attr[s][2] = d.streams[d.attribs[s].stream].stride;
        l.vb = vb_off;
        return l;
    };
    prim_layout_.clear();
    prim_layout_[&prim_arrays_->box] = layout(vb, 1, prim_box_vb_);
    prim_layout_[&prim_arrays_->unk968] = layout(vb, 1, prim_box_vb_);
    prim_layout_[&prim_arrays_->cylinder] = layout(vc, 2, prim_cyl_vb_);
    prim_layout_[&prim_arrays_->unk1e8] = layout(vc, 2, prim_box_vb_);
    std::fprintf(stderr, "hr: primitive shapes: box attribute %#x +%u / %u; cylinder %#x +%u, %#x +%u / %u\n", vb.attribs[0].format, vb.attribs[0].offset,
                 vb.streams[0].stride, vc.attribs[0].format, vc.attribs[0].offset, vc.attribs[1].format, vc.attribs[1].offset, vc.streams[0].stride);
    prim_loaded_ = true;
    return true;
}

bool Renderer::set_occlusion(const GuestObjects* go, Assets& assets, std::string& why) {
    occ_.valid = false;
    if (!dev_) return why = "no device", false;
    if (!occ_loaded_) {
        // (the programs: system program 242 "depth_buffer_ex_draw_occlusion" of archive 0 (agl_common.sharcb), variation 0
        // = [[P+8]+0x10]; system program 134 "occlusion_query" of archive 1 (agl_technique.sharcb), its set's [+0x20] +
        // 0x170 when the count [+0x18] >= 2: variation 2 (heap_graphics_rest 0x80b72340's table 0x84c23b50). Their slot names (heap_graphics_rest's cases
        // 0x80b74438 / 0x80b7bb48): 242 uniform 0 AglDepthBufferExView, storage 0 AglDepthBufferExWork, 1
        // AglOcclusionDepthData; 134 uniform 0..3 View, AABB, Sphere, Cylinder. The words: Sharcb::location. The set's
        // count [+0x18]: below, from shader_program_variations_build)
        struct Want {
            const char* archive;
            const char* program;
            uint32_t variation;
            Program* out;
            uint32_t* set_count;
        };
        const Want wants[2] = {{"agl_common.sharcb", "depth_buffer_ex_draw_occlusion", 0, &occ_prog_, &occ_set_count_},
                               {"agl_technique.sharcb", "occlusion_query", 2, &occq_prog_, &occq_set_count_}};
        const uint8_t float_targets[8] = {};
        for (const Want& w : wants) {
            const Sharcb* a = assets.sharcb("Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", w.archive, why);
            if (!a) return false;
            const Sharcb::ProgramEntry* p = a->program(w.program);
            StageBinary vs, fs;
            if (!p || !a->stage(*p, w.variation, 0, vs) || !a->stage(*p, w.variation, 1, fs)) return why = std::string(w.archive) + ": no " + w.program, false;
            std::fprintf(stderr, "hr: occlusion: %s variation %u: stage keys %016llx / %016llx\n", w.program, w.variation, (unsigned long long)stage_key(vs),
                         (unsigned long long)stage_key(fs));
            if (!translate_program(*dev_, pool_, vs, fs, float_targets, *w.out, why)) return why = std::string(w.program) + ": " + why, false;
            // (shader_program_variations_build 0x80b66980: i9 = the product of the options' value counts (each option's
            // record +0x10, 0x80b66c94..0x80b66cd4; int); set+0x18 = i9 - 1 when that is non-zero and i9 > 0 (0x80b66cec,
            // str 0x80b66da0), else the constructor's 0 (0x80b66a1c))
            int32_t product = 1;
            for (const auto& [name, values] : p->options) product *= (int32_t)values.size();
            *w.set_count = product - 1 != 0 && product > 0 ? (uint32_t)(product - 1) : 0;
            if (w.out == &occ_prog_) {
                occ_uniform_[0] = a->location(*p, w.variation, false, "AglDepthBufferExView");
                occ_storage_[0] = a->location(*p, w.variation, true, "AglDepthBufferExWork");
                occ_storage_[4] = a->location(*p, w.variation, true, "AglOcclusionDepthData");
            } else {
                static const char* const kU[4] = {"View", "AABB", "Sphere", "Cylinder"};
                for (int k = 0; k < 4; k++) occq_uniform_[4 * k] = a->location(*p, w.variation, false, kU[k]);
            }
        }
        std::fprintf(stderr, "hr: occlusion: 242 words uniform %08x, storage %08x %08x; 134 words %08x %08x %08x %08x; sets %u / %u\n", occ_uniform_[0], occ_storage_[0],
                     occ_storage_[4], occq_uniform_[0], occq_uniform_[4], occq_uniform_[8], occq_uniform_[12], occ_set_count_, occq_set_count_);
        if (!load_primitive_shapes(why)) return false;
        VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qi.queryType = VK_QUERY_TYPE_OCCLUSION, qi.queryCount = 0x200;
        if (vkCreateQueryPool(dev_->device, &qi, nullptr, &occ_queries_) != VK_SUCCESS) occ_queries_ = VK_NULL_HANDLE;
        occ_loaded_ = true;
    }
    if (!parse_occlusion(go, occ_, why)) return false;
    // (hr's target: the size the pass allocates (w[DBX+0x37bc] << 3 x w[DBX+0x37c0] << 3), agl format 0x5c = NVN 0x34
    // DEPTH32F (the format table 0x83f4848c); made again when the size changes)
    const uint32_t w = occ_.head.grid_x << 3, h = occ_.head.grid_y << 3;
    if (!w || !h || w > 4096 || h > 4096) return occ_.valid = false, why = "occlusion target size", false;
    if (occ_depth_.width != w || occ_depth_.height != h) {
        if (occ_depth_view_) vkDestroyImageView(dev_->device, occ_depth_view_, nullptr), occ_depth_view_ = VK_NULL_HANDLE;
        if (occ_depth_.image) dev_->free_image(occ_depth_);
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D, ci.format = VK_FORMAT_D32_SFLOAT, ci.extent = {w, h, 1};
        ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (!dev_->make_image(ci, occ_depth_)) return occ_.valid = false, why = "occlusion target", false;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = occ_depth_.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = VK_FORMAT_D32_SFLOAT;
        vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(dev_->device, &vi, nullptr, &occ_depth_view_) != VK_SUCCESS) return occ_.valid = false, why = "occlusion target view", false;
    }
    return true;
}

bool Renderer::set_camera_alpha(const GuestObjects* go, Assets& assets, std::string& why) {
    ca_.valid = false;
    if (!dev_) return why = "no device", false;
    if (!ca_loaded_) {
        // (the programs: AglShader.sharcb's "active_camera_alpha_renderer" (X+0x80) and "..._cs" (X+0x88), found by name
        // (dynres_timing_block_create 0x80c54bc8 / 0x80c54c00); their entries as f_80b7caa0 registers them: the draw
        // program uniform 0 ContextUBO, 1 ObjectUBO (0x80b7cb04 / 0x80b7cb20), storage 0 ResultSSBO (0x80b7cb4c), sampler 0
        // cColor (0x80b7cb78; the fragment stage's reflection location 0); the compute program uniform 0 ContextUBO, storage
        // 0 ResultSSBO (0x80b7cbd8..0x80b7cc08). The variations: depth items [P8+0x10] = 0, colour items [P8+0x20] = 1
        // (camera_alpha.h); the compute [P+0x10] = 0. The sets' counts: shader_program_variations_build's rule)
        const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", why);
        if (!a) return false;
        const Sharcb::ProgramEntry* p = a->program("active_camera_alpha_renderer");
        const Sharcb::ProgramEntry* c = a->program("active_camera_alpha_renderer_cs");
        if (!p || !c) return why = "AglShader.sharcb: no active_camera_alpha_renderer(_cs)", false;
        auto set_count = [](const Sharcb::ProgramEntry& e) {
            int32_t product = 1;
            for (const auto& [name, values] : e.options) product *= (int32_t)values.size();
            return product - 1 != 0 && product > 0 ? (uint32_t)(product - 1) : 0u;
        };
        ca_set_count_ = set_count(*p), ca_cs_set_count_ = set_count(*c);
        const uint8_t float_targets[8] = {};
        for (uint32_t v = 0; v < 2; v++) {
            StageBinary vs, fs;
            if (!a->stage(*p, v, 0, vs) || !a->stage(*p, v, 1, fs)) return why = "active_camera_alpha_renderer: no variation " + std::to_string(v), false;
            std::fprintf(stderr, "hr: camera alpha: variation %u: stage keys %016llx / %016llx\n", v, (unsigned long long)stage_key(vs), (unsigned long long)stage_key(fs));
            if (!translate_program(*dev_, pool_, vs, fs, float_targets, ca_prog_[v], why)) return why = "active_camera_alpha_renderer: " + why, false;
        }
        // (each variation's own words: every variation is its own program object with its own tables)
        for (uint32_t v = 0; v < 2; v++) {
            ca_uniform_[v][0] = a->location(*p, v, false, "ContextUBO"), ca_uniform_[v][4] = a->location(*p, v, false, "ObjectUBO");
            ca_storage_[v][0] = a->location(*p, v, true, "ResultSSBO");
            ca_sampler_[v] = a->sampler_location(*p, v, "cColor");
        }
        StageBinary cs;
        if (!c->kinds || !a->stage(*c, 0, 3, cs)) return why = "active_camera_alpha_renderer_cs: no compute stage", false;
        cs.nvn_stage = 5;
        std::fprintf(stderr, "hr: camera alpha: compute stage key %016llx\n", (unsigned long long)stage_key(cs));
        if (!translate_compute(*dev_, pool_, cs, ca_cs_, why)) return why = "active_camera_alpha_renderer_cs: " + why, false;
        ca_cs_uniform_[0] = a->compute_location(*c, 0, false, "ContextUBO"), ca_cs_uniform_[4] = 0xffffffffu;
        ca_cs_storage_[0] = a->compute_location(*c, 0, true, "ResultSSBO");
        std::fprintf(stderr, "hr: camera alpha: words draw 0 %08x %08x / %08x, 1 %08x %08x / %08x, compute %08x / %08x; sets %u / %u\n", ca_uniform_[0][0],
                     ca_uniform_[0][4], ca_storage_[0][0], ca_uniform_[1][0], ca_uniform_[1][4], ca_storage_[1][0], ca_cs_uniform_[0], ca_cs_storage_[0], ca_set_count_,
                     ca_cs_set_count_);
        if (!load_primitive_shapes(why)) return false;
        if (!dev_->make_buffer(0x2000, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, ca_results_buf_, true)) return why = "camera alpha results", false;
        ca_loaded_ = true;
    }
    if (!parse_camera_alpha(go, ca_, why)) return false;
    // (hr's targets: the view's size (V+0x98 / +0x9c); colour agl 0x1e = NVN 0x25 RGBA8, depth 0x5c = 0x34 DEPTH32F (the
    // format table 0x83f4848c); made again when the size changes)
    const uint32_t w = ca_.head.width, h = ca_.head.height;
    if (!w || !h || w > 4096 || h > 4096) return ca_.valid = false, why = "camera alpha target size", false;
    if (ca_colour_.width != w || ca_colour_.height != h) {
        if (ca_colour_id_ >= 0) pool_.remove_image(ca_colour_id_), ca_colour_id_ = -1;
        for (VkImageView* v : {&ca_colour_view_, &ca_depth_view_})
            if (*v) vkDestroyImageView(dev_->device, *v, nullptr), *v = VK_NULL_HANDLE;
        for (Image* im : {&ca_colour_, &ca_depth_})
            if (im->image) dev_->free_image(*im);
        for (int k = 0; k < 2; k++) {
            const VkFormat f = k ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {w, h, 1};
            ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
            ci.usage = (k ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            Image& im = k ? ca_depth_ : ca_colour_;
            if (!dev_->make_image(ci, im)) return ca_.valid = false, why = "camera alpha targets", false;
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image = im.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = f;
            vi.subresourceRange = {(VkImageAspectFlags)(k ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1};
            if (vkCreateImageView(dev_->device, &vi, nullptr, k ? &ca_depth_view_ : &ca_colour_view_) != VK_SUCCESS) return ca_.valid = false, why = "camera alpha views", false;
        }
        ca_colour_id_ = pool_.add_image(ca_colour_.image, VK_FORMAT_R8G8B8A8_UNORM, 1, 1, {}, false);
        if (ca_colour_id_ < 0) return ca_.valid = false, why = "camera alpha: the pool is full", false;
    }
    return true;
}

void Renderer::cluster_m21(const std::string& block, std::vector<uint8_t>& bytes) const {
    constexpr size_t kM21 = 0x940;   // (m21's member offset in gsys_context: [[view+0x3f0]]+0x100's word)
    if (block != "gsys_context" || bytes.size() < kM21 + 0x90) return;
    if (cube_face_) {
        if (cube_m21_) std::memcpy(bytes.data() + kM21, &cube_m21_->header, 0x90);
    } else if (cluster_ran_) {
        std::memcpy(bytes.data() + kM21, cluster_header_, 0x90);
    }
}

bool Renderer::cluster_dump(const std::string& path) const {
    if (!cluster_ran_ || !cluster_data_.buffer || !dev_) return false;
    vmaInvalidateAllocation(dev_->vma, cluster_data_.alloc, 0, VK_WHOLE_SIZE);
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t cd = 0;
    std::memcpy(&cd, cluster_.cluster_data.data() + 0x40, 4);
    std::fwrite(&cd, 4, 1, f);
    std::fwrite(cluster_data_.map, 1, cd, f);
    std::fclose(f);
    return true;
}

bool Renderer::set_vfx(std::vector<VfxDraw> draws, Assets& assets, std::string& why) {
    if (!dev_) return why = "no device", false;
    Device& dev = *dev_;
    const uint8_t float_targets[8] = {};   // (both pair targets RGBA16F)
    std::map<std::string, int> loaded;     // (stored name -> pool id)
    std::map<uint32_t, int> samplers;      // (wrap u | v << 4 | w << 8 | filter << 12 -> pool sampler)
    std::vector<VfxGpu> out;
    VkDeviceSize mesh_bytes = 0;
    for (VfxDraw& d : draws) {
        VfxGpu g;
        StageBinary vs, fs;
        vs.nvn_stage = 0, vs.control = d.vs_control.data(), vs.control_size = (uint32_t)d.vs_control.size();
        vs.code = d.vs_code.data(), vs.code_size = (uint32_t)d.vs_code.size();
        fs.nvn_stage = 1, fs.control = d.fs_control.data(), fs.control_size = (uint32_t)d.fs_control.size();
        fs.code = d.fs_code.data(), fs.code_size = (uint32_t)d.fs_code.size();
        std::string err;
        if (!translate_program(dev, pool_, vs, fs, float_targets, g.prog, err)) {
            std::printf("zoo: vfx %s: not translated: %s\n", d.name.c_str(), err.c_str());
            continue;
        }
        // (the textures: the file's GUID -> its Tex name in the prepared store; the sampler record of
        // vfx_particle_renderer_res_init: wrap = 0x03020001 >> 8 * file value (nn::gfx TextureAddressMode: 0 repeat,
        // 1 mirror, 2 clamp to edge, 3 clamp to border; 0x8128ea54..0x8128eac8), filter 0 -> 0x2a (min / mag / mip
        // linear), 1 -> 0x15 (point), else 0 (0x8128eb6c..0x8128eb8c), lod -1000..1000 (the record's defaults, f_812bd1d0))
        for (const VfxDraw::Tex& t : d.textures) {
            int loc = -1;
            for (const auto& [n, l] : d.fs_smp)
                if (n == t.sampler) loc = l;
            if (loc < 0) continue;
            int id;
            if (const auto it = loaded.find(t.stored); it != loaded.end()) id = it->second;
            else {
                Image im;
                std::string desc, w;
                id = upload_store_texture(dev, pool_, assets, t.stored, im, desc, w);
                if (id < 0) std::printf("zoo: vfx %s: texture %s: %s\n", d.name.c_str(), t.stored.c_str(), w.c_str());
                else vfx_images_.emplace_back(id, im);
                loaded[t.stored] = id;
            }
            if (id < 0) continue;
            auto mode = [](int v) {
                const int m = v >= 0 && v < 4 ? (int)(0x03020001u >> (8 * v) & 0xff) : 0;
                return m == 0 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : m == 1 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                                                                     : m == 2 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
                                                                              : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
            };
            const uint32_t key = (uint32_t)(t.wrap[0] & 15) | (uint32_t)(t.wrap[1] & 15) << 4 | (uint32_t)(t.wrap[2] & 15) << 8 | (uint32_t)(t.filter & 15) << 12;
            int smp;
            if (const auto it = samplers.find(key); it != samplers.end()) smp = it->second;
            else {
                VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
                const bool lin = t.filter == 0;
                si.magFilter = si.minFilter = lin ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
                si.mipmapMode = lin ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
                si.addressModeU = mode(t.wrap[0]), si.addressModeV = mode(t.wrap[1]), si.addressModeW = mode(t.wrap[2]);
                si.minLod = -1000, si.maxLod = 1000;
                si.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
                smp = samplers[key] = std::max(0, pool_.add_sampler(si));
            }
            g.fs_tex.emplace_back(loc, Pool::handle(id, (uint32_t)smp));
        }
        for (const auto& [n, v] : d.streams) g.stream_off[n] = mesh_bytes, mesh_bytes += v.size() * 4;
        g.idx_off = mesh_bytes, mesh_bytes += d.indices.size() * 4;
        mesh_bytes = (mesh_bytes + 15) & ~VkDeviceSize(15);
        g.d = std::move(d);
        out.push_back(std::move(g));
    }
    if (mesh_bytes) {
        if (!dev.make_buffer(mesh_bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true, vfx_mesh_))
            return why = "the vfx mesh buffer", false;
        for (const VfxGpu& g : out) {
            uint8_t* m = (uint8_t*)vfx_mesh_.map;
            for (const auto& [n, v] : g.d.streams)
                if (!v.empty()) std::memcpy(m + g.stream_off.at(n), v.data(), v.size() * 4);
            if (!g.d.indices.empty()) std::memcpy(m + g.idx_off, g.d.indices.data(), g.d.indices.size() * 4);
        }
        vmaFlushAllocation(dev.vma, vfx_mesh_.alloc, 0, VK_WHOLE_SIZE);
    }
    vfx_ = std::move(out);
    return true;
}

bool Renderer::load_fog(Assets& assets, std::string& error) {
    // (the game looks up the volume_fog program's locations by name: gfx_volume_fog_bind_names 0x80b6a7f0)
    // (f_802b22a0's programs: volume_fog's variations without clustered lights and occlusion culling (the zoo has neither the
    // light lists nor the occlusion depth): 0 (STEP 0), 8 (STEP 1, one binary for 8-15), 16 (STEP 2), 24 (STEP 3, one binary);
    // their code keys and local sizes checked, then the slots each binds must exist in its c0 layout)
    const char* const sarc = "Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs";
    const Sharcb* a = assets.sharcb(sarc, "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* vf = a->program("volume_fog");
    if (!vf) return error = "AglShader.sharcb: no volume_fog", false;
    struct Want {
        uint32_t variation;
        uint64_t key;
        uint32_t local[3];
        uint32_t ubo, ssbo, tex, img;   // (the slots the dispatch binds: at least these counts)
    };
    static const Want wants[kFogComputes] = {{0, 0xc4c84220f030a658ull, {8, 4, 4}, 3, 2, 5, 3},
                                             {8, 0x735456b1f220de07ull, {8, 8, 8}, 1, 0, 1, 1},
                                             {16, 0xf5a6dff6c92bd83bull, {8, 8, 8}, 3, 0, 12, 3},
                                             {24, 0x1e2fcee33a0c7209ull, {8, 8, 1}, 1, 0, 3, 3}};
    for (int k = 0; k < kFogComputes; k++) {
        const Want& w = wants[k];
        StageBinary sb;
        if (!a->stage(*vf, w.variation, 3, sb)) return error = "volume_fog: no compute stage in variation " + std::to_string(w.variation), false;
        sb.nvn_stage = 5;
        if (stage_key(sb) != w.key) {
            char b[160];
            std::snprintf(b, sizeof b, "volume_fog variation %u: code key %016llx, not %016llx", w.variation, (unsigned long long)stage_key(sb),
                          (unsigned long long)w.key);
            return error = b, false;
        }
        ComputeProgram& p = fog_cs_[k];
        if (!translate_compute(*dev_, pool_, sb, p, error)) return error = "volume_fog " + std::to_string(w.variation) + ": " + error, false;
        if (p.local[0] != w.local[0] || p.local[1] != w.local[1] || p.local[2] != w.local[2] || p.ubo < w.ubo || p.ssbo < w.ssbo || p.tex < w.tex ||
            p.img < w.img) {
            char b[200];
            std::snprintf(b, sizeof b, "volume_fog variation %u: local %ux%ux%u, slots ubo %u ssbo %u tex %u img %u: not the captured layout",
                          w.variation, p.local[0], p.local[1], p.local[2], p.ubo, p.ssbo, p.tex, p.img);
            return error = b, false;
        }
        for (uint64_t key : p.mixed)
            std::printf("    note: volume_fog %u: c0+%#x (%s) used both ways, taken as float\n", w.variation, (uint32_t)key, key >> 63 ? "image" : "texture");
    }
    // (the composite: fog_pre_pass variation 2 (TYPE 2), VS a91f8e8c / FS 2407c9a1)
    const Sharcb::ProgramEntry* fp = a->program("fog_pre_pass");
    StageBinary vs, fs;
    if (!fp || !a->stage(*fp, 2, 0, vs) || !a->stage(*fp, 2, 1, fs)) return error = "AglShader.sharcb: no fog_pre_pass variation 2", false;
    if (stage_key(vs) != 0xa91f8e8c326846c0ull || stage_key(fs) != 0x2407c9a14d62a1d6ull) return error = "fog_pre_pass 2: not the frame's stage keys", false;
    const uint8_t float_targets[8] = {};
    if (!translate_program(*dev_, pool_, vs, fs, float_targets, fog_composite_, error)) return error = "fog_pre_pass 2: " + error, false;
    // (noise generator 2: agl technique entry 220 noise_gradient (agl_technique_proc.sharcb); noise_gradient_render
    // 0x80653910 picks variation = type (+0x288 = 2) x the RENDER_TYPE stride + (cube ? the IS_RENDER_CUBEMAP stride : 0)
    // (0x8065397c; index 0 the default at +0x10, else entry index - 1 of +0x20) = 2 x 2 + 0 = 4: VS 4bb0450e, FS 03342c9e.
    // Not fatal: without it the noise stays the mid-grey stand-in)
    if (fog_noise_ready_) {
        std::string why;
        const Sharcb* proc = assets.sharcb("Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_technique_proc.sharcb", why);
        const Sharcb::ProgramEntry* np = proc ? proc->program("noise_gradient") : nullptr;
        StageBinary nvs, nfs;
        fog_noise_ready_ = np && proc->stage(*np, 4, 0, nvs) && proc->stage(*np, 4, 1, nfs) && stage_key(nvs) == 0x4bb0450e0636233bull &&
                           stage_key(nfs) == 0x03342c9e55ab5a69ull && translate_program(*dev_, pool_, nvs, nfs, float_targets, fog_noise_prog_, why);
        if (!fog_noise_ready_) std::printf("    note: noise_gradient variation 4 not loaded (%s): the fog noise stays mid-grey\n", why.c_str());
    }
    return true;
}

bool Renderer::prepare_local_shadows(const std::vector<SceneInputs::LocalShadowDraw>& draws, Assets& assets, std::string& error) {
    if (!load_primitive_shapes(error)) return false;
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("local_depth_shadow");
    if (!pe) return error = "AglShader.sharcb: no local_depth_shadow", false;
    const uint8_t float_targets[8] = {};
    for (const SceneInputs::LocalShadowDraw& d : draws) {
        if (local_shadow_prog_.count(d.variation)) continue;
        StageBinary vs, fs;
        if (!a->stage(*pe, d.variation, 0, vs) || !a->stage(*pe, d.variation, 1, fs))
            return error = "local_depth_shadow: no variation " + std::to_string(d.variation), false;
        Program p{};
        if (!translate_program(*dev_, pool_, vs, fs, float_targets, p, error)) return error = "local_depth_shadow: " + error, false;
        local_shadow_prog_.emplace(d.variation, std::move(p));
    }
    for (uint32_t i = 0; i < kLocalShadows && i < draws.size(); i++) {
        if (local_map_view_[i]) continue;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType = VK_IMAGE_TYPE_2D, ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.format = VK_FORMAT_D16_UNORM, ci.extent = {kLocalShadowSize, kLocalShadowSize, 1};
        ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (!dev_->make_image(ci, local_map_[i])) return error = "a local shadow's map", false;
        VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        dv.viewType = VK_IMAGE_VIEW_TYPE_2D, dv.image = local_map_[i].image, dv.format = ci.format;
        dv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(dev_->device, &dv, nullptr, &local_map_view_[i]) != VK_SUCCESS) return error = "a local shadow map's view", false;
        local_map_id_[i] = pool_.add_image(local_map_[i].image, ci.format, 1, 1, {}, false);
    }
    return true;
}

bool Renderer::load_sun_occlusion(Assets& assets, std::string& error) {
    // (pass_sun_occlusion_clear 0x80660190 binds the program entry's variation at +0x20 (the entry's
    // +0x10 is pass_scene_dispatch's, TYPE 0, 600f56f6): AglShader effect_sun_occlusion_cs TYPE 1, code key 82a3a0b9,
    // 1x1x1, its one storage slot the item's Occlusion (sun_occlusion_init 0x80ecdd80: item +0, 0x10 bytes))
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("effect_sun_occlusion_cs");
    StageBinary sb;
    if (!pe || !a->stage(*pe, 1, 3, sb)) return error = "AglShader.sharcb: no effect_sun_occlusion_cs 1", false;
    sb.nvn_stage = 5;
    if (stage_key(sb) != 0x82a3a0b9823e14ceull) return error = "effect_sun_occlusion_cs 1: not the frame's code key", false;
    ComputeProgram& p = sun_clear_;
    if (!translate_compute(*dev_, pool_, sb, p, error)) return error = "effect_sun_occlusion_cs 1: " + error, false;
    if (p.local[0] != 1 || p.local[1] != 1 || p.local[2] != 1 || p.ssbo != 1 || p.tex != 0 || p.img != 0 || p.push != 0) {
        char b[200];
        std::snprintf(b, sizeof b, "effect_sun_occlusion_cs 1: local %ux%ux%u, ubo %u ssbo %u tex %u img %u push %u: not one storage slot", p.local[0],
                      p.local[1], p.local[2], p.ubo, p.ssbo, p.tex, p.img, p.push);
        return error = b, false;
    }
    sun_ready_ = true;
    return true;
}

bool Renderer::load_ssao(Assets& assets, std::string& error) {
    // (pass_ssao_chain 0x802a0590's programs: AglShader's ssao_compute_detect variation 1 (USE_LINEAR_DEPTH 1, USE_MIP_DEPTH 0, USE_FALLOFF 0) and
    // ssao_compute_gaussian 0 (vertical) / 1 (horizontal); code keys and local sizes checked, then the slots each binds:
    // detect u0 Detect, u1 Dynamic, t0 (c0+0x30) the half linear depth, i0 (c0+0x38); the blurs u0 Dynamic, t0 (c0+0x20), i0)
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    struct Want {
        const char* program;
        uint32_t variation;
        uint64_t key;
        uint32_t local[3];
        uint32_t ubo;
        ComputeProgram* out;
    };
    const Want wants[] = {{"ssao_compute_detect", 1, 0x171c34b219c9c1a5ull, {16, 32, 1}, 2, &ssao_detect_},
                          {"ssao_compute_gaussian", 0, 0xde8569e5db7cab73ull, {8, 16, 1}, 1, &ssao_blur_[0]},
                          {"ssao_compute_gaussian", 1, 0xbf75a6300919b337ull, {16, 8, 1}, 1, &ssao_blur_[1]}};
    for (const Want& w : wants) {
        const Sharcb::ProgramEntry* pe = a->program(w.program);
        StageBinary sb;
        if (!pe || !a->stage(*pe, w.variation, 3, sb)) return error = std::string("AglShader.sharcb: no ") + w.program + " " + std::to_string(w.variation), false;
        sb.nvn_stage = 5;
        if (stage_key(sb) != w.key) {
            char b[160];
            std::snprintf(b, sizeof b, "%s %u: code key %016llx, not %016llx", w.program, w.variation, (unsigned long long)stage_key(sb), (unsigned long long)w.key);
            return error = b, false;
        }
        ComputeProgram& p = *w.out;
        if (!translate_compute(*dev_, pool_, sb, p, error)) return error = std::string(w.program) + ": " + error, false;
        if (p.local[0] != w.local[0] || p.local[1] != w.local[1] || p.local[2] != w.local[2] || p.ubo != w.ubo || p.ssbo != 0 || p.tex != 1 || p.img != 1 ||
            p.push != 0) {
            char b[200];
            std::snprintf(b, sizeof b, "%s %u: local %ux%ux%u, ubo %u ssbo %u tex %u img %u push %u: not the captured layout", w.program, w.variation,
                          p.local[0], p.local[1], p.local[2], p.ubo, p.ssbo, p.tex, p.img, p.push);
            return error = b, false;
        }
    }
    ssao_ready_ = true;
    return true;
}

bool Renderer::load_ss_shadow(Assets& assets, std::string& error) {
    // (f_8065e9a0's program: AglShader's screen_space_shadow (one variation); code key and local size checked, then the
    // slots it binds: u0 the context block (0x80), u1 the size block, t0 (c0+0x30) the scene depth, i0 (c0+0x38) the target)
    const Sharcb* a = assets.sharcb("Shader/ApplicationPackage.Nin_Ounce_NVN2.release.sarc.zs", "AglShader.sharcb", error);
    if (!a) return false;
    const Sharcb::ProgramEntry* pe = a->program("screen_space_shadow");
    StageBinary sb;
    if (!pe || !a->stage(*pe, 0, 3, sb)) return error = "AglShader.sharcb: no screen_space_shadow 0", false;
    sb.nvn_stage = 5;
    if (stage_key(sb) != 0xba798e13d3ea7dfaull) {
        char b[120];
        std::snprintf(b, sizeof b, "screen_space_shadow: code key %016llx, not ba798e13d3ea7dfa", (unsigned long long)stage_key(sb));
        return error = b, false;
    }
    if (!translate_compute(*dev_, pool_, sb, ss_prog_, error)) return error = std::string("screen_space_shadow: ") + error, false;
    const ComputeProgram& p = ss_prog_;
    if (p.local[0] != 16 || p.local[1] != 8 || p.local[2] != 1 || p.ubo != 2 || p.ssbo != 0 || p.tex != 1 || p.img != 1 || p.push != 0) {
        char b[200];
        std::snprintf(b, sizeof b, "screen_space_shadow: local %ux%ux%u, ubo %u ssbo %u tex %u img %u push %u: not the captured layout", p.local[0],
                      p.local[1], p.local[2], p.ubo, p.ssbo, p.tex, p.img, p.push);
        return error = b, false;
    }
    // (the depth's sampler, the game's 418 (verify_hf_batch15): nearest, no mips, clamped to a border of 1 on every axis)
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.magFilter = si.minFilter = VK_FILTER_NEAREST, si.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    si.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    si.maxLod = 15;
    ss_depth_sampler_ = pool_.add_sampler(si);
    if (ss_depth_sampler_ < 0) return error = "screen_space_shadow: no sampler", false;
    ss_ready_ = true;
    return true;
}

bool Renderer::load_smaa(Assets& assets, std::string& error) {
    // (agl_ndsr_vr.pck, an NDSR (tools/shadercensus/seed.py ndsr_programs): u32 +0x0c the item count, from +0x14 each item
    // {u32 offset, u32 bytes << 4 | type}; type 6 a compute control section, the item after it (7) its code; type 11 the
    // area texture's header, type 12 its texels)
    std::vector<uint8_t> pck;
    if (!assets.sarc_member("Lib/agl/agl_resource.Nin_Ounce_NVN2.release.sarc.zs", "agl_ndsr_vr.pck", pck, error)) return false;
    auto u32_at = [&](size_t off) {
        uint32_t v = 0;
        if (off + 4 <= pck.size()) std::memcpy(&v, pck.data() + off, 4);
        return v;
    };
    if (pck.size() < 0x14 || std::memcmp(pck.data(), "NDSR", 4) != 0) return error = "agl_ndsr_vr.pck: not an NDSR", false;
    const uint32_t n = u32_at(0x0c);
    if (n > 4096 || 0x14 + 8ull * n > pck.size()) return error = "agl_ndsr_vr.pck: its item table", false;
    struct Item {
        uint32_t off, bytes, type;
    };
    std::vector<Item> items(n);
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t o = u32_at(0x14 + 8 * i), w = u32_at(0x18 + 8 * i);
        items[i] = {o, w >> 4, w & 15};
        if ((uint64_t)o + (w >> 4) > pck.size()) return error = "agl_ndsr_vr.pck: an item past the file", false;
    }
    // (the three programs by their code keys, the frame's: edges 26fe0c70, blend weights 685adb41, neighbourhood e7a39928)
    static const uint64_t kKeys[kSmaaPrograms] = {0x26fe0c70ab9fc547ull, 0x685adb41edc19de7ull, 0xe7a39928abb96f60ull};
    for (int k = 0; k < kSmaaPrograms; k++) {
        bool found = false;
        for (uint32_t i = 0; i + 1 < n && !found; i++) {
            if (items[i].type != 6 || items[i + 1].type != 7 || items[i].bytes < 0xd8) continue;
            StageBinary sb;
            sb.nvn_stage = 5;
            sb.control = pck.data() + items[i].off, sb.control_size = items[i].bytes;
            sb.code = pck.data() + items[i + 1].off, sb.code_size = items[i + 1].bytes;
            if (stage_key(sb) != kKeys[k]) continue;
            found = true;
            // (the integer handles: the edges (RG16_UINT, i0 and t4) and the weights as stored (R32_UINT, i1); t3, t5 (the
            // weights read as RGBA8), t6 and i2 are float ones)
            ComputeProgram& p = smaa_[k];
            const auto integer = [&p](uint64_t key) {
                const bool image = key >> 63 & 1;
                const uint32_t off = (uint32_t)key;
                if ((key >> 32 & 0x7fffffffu) != 0) return false;
                if (image) return off >= p.img_at() && (off - p.img_at()) / 8 <= 1;
                return off >= p.tex_at() && (off - p.tex_at()) / 8 == 4;
            };
            if (!translate_compute(*dev_, pool_, sb, p, error, integer)) return error = "SMAA " + std::to_string(k) + ": " + error, false;
            for (uint64_t key : p.mixed)
                std::printf("    note: SMAA program %016llx: c0+%#x (%s) used both ways, taken as %s\n", (unsigned long long)kKeys[k], (uint32_t)key,
                            key >> 63 ? "image" : "texture", integer(key) ? "integer" : "float");
        }
        if (!found) return error = "agl_ndsr_vr.pck: no SMAA program " + std::to_string(k), false;
    }
    // (the layouts the bindings below write into: the captured SMAA slots must exist, the push words cover 0x74 bytes)
    const ComputeProgram &e = smaa_[kSmaaEdges], &w = smaa_[kSmaaWeights], &b = smaa_[kSmaaBlend];
    if (e.tex < 4 || e.img < 1 || e.ssbo < 10 || w.ubo < 11 || w.ssbo < 9 || w.tex < 7 || w.img < 2 || b.tex < 6 || b.img < 3 || e.push < 0x74 ||
        w.push < 0x74 || b.push < 0x74)
        return error = "the SMAA programs' c0 layouts are not the frame's", false;
    // (the area texture: header {u16 192, u16 128, u16 0x0302, u16 0, u32 NVN format 0xd (RG8)}, then 0xc000 texel bytes
    // block-linear: GOBs of 64 bytes x 8 rows (runtime/nvn_layout.c's bit order: x bit 5 -> 256, y bit 2 -> 128, x bit 4
    // -> 64, y bit 1 -> 32, y bit 0 -> 16), blocks 16 GOBs high (one block row). Checked: that order and height give
    // SMAA's area texture (the 4x4 orthogonal 32x32 tiles, the diagonal 16x16 ones beside them); others give stripes)
    const Item* head = nullptr;
    const Item* texels = nullptr;
    for (const Item& it : items)
        if (it.type == 11 && !head) head = &it;
        else if (it.type == 12 && !texels) texels = &it;
    if (!head || !texels || head->bytes < 12 || texels->bytes < 0xc000) return error = "agl_ndsr_vr.pck: no area texture", false;
    uint16_t hw[4];
    std::memcpy(hw, pck.data() + head->off, 8);
    if (hw[0] != 192 || hw[1] != 128 || hw[2] != 0x0302 || u32_at(head->off + 8) != 0xd) return error = "agl_ndsr_vr.pck: the area texture is not 192x128 RG8", false;
    constexpr uint32_t W = 192, H = 128, WB = W * 2, kBh = 16;
    std::vector<uint8_t> lin(WB * H);
    const uint8_t* src = pck.data() + texels->off;
    for (uint32_t y = 0; y < H; y++)
        for (uint32_t x = 0; x < WB; x++) {
            const uint32_t off = (y / (8 * kBh)) * (WB / 64) * 512 * kBh + (x / 64) * 512 * kBh + ((y / 8) % kBh) * 512 + ((y & 7) >> 2) * 128 +
                                 ((y & 3) >> 1) * 32 + (y & 1) * 16 + ((x & 63) >> 5) * 256 + ((x & 31) >> 4) * 64 + (x & 15);
            lin[y * WB + x] = src[off];
        }
    Buffer staging;
    if (!dev_->make_buffer(lin.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return error = "the area texture's staging", false;
    std::memcpy(staging.map, lin.data(), lin.size());
    vmaFlushAllocation(dev_->vma, staging.alloc, 0, VK_WHOLE_SIZE);
    const bool ok = dev_->run([&](VkCommandBuffer cb) {
        barrier(cb, smaa_area_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {W, H, 1};
        vkCmdCopyBufferToImage(cb, staging.buffer, smaa_area_.image, VK_IMAGE_LAYOUT_GENERAL, 1, &c);
        barrier(cb, smaa_area_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    dev_->free_buffer(staging);
    if (!ok) return error = "the area texture's upload", false;
    smaa_ready_ = true;
    return true;
}

void Renderer::destroy() {
    if (!dev_) return;
    vkDeviceWaitIdle(dev_->device);
    if (query_) vkDestroyQueryPool(dev_->device, query_, nullptr);
    if (occ_queries_) vkDestroyQueryPool(dev_->device, occ_queries_, nullptr), occ_queries_ = VK_NULL_HANDLE;
    if (occ_depth_view_) vkDestroyImageView(dev_->device, occ_depth_view_, nullptr), occ_depth_view_ = VK_NULL_HANDLE;
    if (occ_depth_.image) dev_->free_image(occ_depth_);
    if (prim_geo_.buffer) dev_->free_buffer(prim_geo_);
    prim_loaded_ = false;
    destroy_program(*dev_, occ_prog_), destroy_program(*dev_, occq_prog_);
    if (ca_colour_id_ >= 0) pool_.remove_image(ca_colour_id_), ca_colour_id_ = -1;
    for (VkImageView* v : {&ca_colour_view_, &ca_depth_view_})
        if (*v) vkDestroyImageView(dev_->device, *v, nullptr), *v = VK_NULL_HANDLE;
    for (Image* im : {&ca_colour_, &ca_depth_})
        if (im->image) dev_->free_image(*im);
    if (ca_results_buf_.buffer) dev_->free_buffer(ca_results_buf_);
    destroy_program(*dev_, ca_prog_[0]), destroy_program(*dev_, ca_prog_[1]), destroy_compute(*dev_, ca_cs_);
    if (g_probe.pool) vkDestroyQueryPool(dev_->device, g_probe.pool, nullptr), g_probe.pool = VK_NULL_HANDLE;
    programs_.clear(*dev_);
    destroy_program(*dev_, post_tonemap_), destroy_program(*dev_, post_present_);
    for (Program& p : post_bloom_) destroy_program(*dev_, p);
    for (Program& p : post_dof_) destroy_program(*dev_, p);
    for (auto& [v, p] : local_shadow_prog_) destroy_program(*dev_, p);
    local_shadow_prog_.clear();
    for (uint32_t i = 0; i < kLocalShadows; i++) {
        if (local_map_id_[i] >= 0) pool_.remove_image(local_map_id_[i]), local_map_id_[i] = -1;
        if (local_map_view_[i]) vkDestroyImageView(dev_->device, local_map_view_[i], nullptr), local_map_view_[i] = VK_NULL_HANDLE;
        if (local_map_[i].image) dev_->free_image(local_map_[i]);
    }
    destroy_program(*dev_, shadow_merge_);
    destroy_program(*dev_, shadow_merge_static_);
    destroy_program(*dev_, shadow_merge_ss_);
    destroy_program(*dev_, shadow_merge_nodyn_);
    for (int id : {static_fine_id_, static_coarse_id_})
        if (id >= 0) pool_.remove_image(id);
    for (VkImageView v : {static_fine_view_, static_coarse_view_})
        if (v) vkDestroyImageView(dev_->device, v, nullptr);
    for (Image* im : {&static_fine_, &static_coarse_}) dev_->free_image(*im);
    for (ComputeProgram& p : fog_cs_) destroy_compute(*dev_, p);
    destroy_program(*dev_, fog_composite_);
    for (int i = 0; i < kFogVolumes; i++) pool_.remove_image(fog_vol_id_[i]), dev_->free_image(fog_vol_[i]);
    pool_.remove_image(fog_src_id_), dev_->free_image(fog_src_);
    destroy_compute(*dev_, sun_clear_);
    destroy_program(*dev_, sky_bake_), destroy_program(*dev_, sky_draw_), destroy_compute(*dev_, sky_analyze_), destroy_compute(*dev_, probe_interp_);
    destroy_program(*dev_, cube_mipmap_), destroy_program(*dev_, cube_copy_), destroy_compute(*dev_, cube_analyze_);
    for (int id : {sky_lut_id_, sky_vol_id_, cube_raw_id_, cube_probe_id_, sky_lut_cube_id_})
        if (id >= 0) pool_.remove_image(id);
    if (sky_lut_view_) vkDestroyImageView(dev_->device, sky_lut_view_, nullptr);
    for (int l = 0; l < 6; l++)
        for (uint32_t m = 0; m < kCubeMips; m++)
            for (VkImageView v : {cube_raw_rt_[l][m], cube_probe_rt_[l][m]})
                if (v) vkDestroyImageView(dev_->device, v, nullptr);
    for (VkImageView v : {cube_depth_view_, sky_lut_cube_view_})
        if (v) vkDestroyImageView(dev_->device, v, nullptr);
    dev_->free_image(cube_raw_), dev_->free_image(cube_probe_), dev_->free_image(cube_depth_), dev_->free_image(sky_lut_cube_);
    dev_->free_image(sky_lut_), dev_->free_image(sky_vol_), dev_->free_buffer(tri_);
    for (VfxGpu& g : vfx_) destroy_program(*dev_, g.prog);
    vfx_.clear();
    for (auto& [id, im] : vfx_images_) pool_.remove_image(id), dev_->free_image(im);
    vfx_images_.clear();
    for (auto& [a, p] : vfx_port_.programs) destroy_program(*dev_, p);
    vfx_port_ = VfxPortGpu{};
    for (ComputeProgram& p : cluster_prog_) destroy_compute(*dev_, p);
    cluster_loaded_ = false;
    if (cluster_data_.buffer) pool_.unmap_storage(cluster_data_guest_, cluster_data_.size), dev_->free_buffer(cluster_data_);
    if (cube_cluster_data_.buffer) pool_.unmap_storage(cube_cluster_data_guest_, cube_cluster_data_.size), dev_->free_buffer(cube_cluster_data_);
    for (auto& [n, e] : vfx_port_images_) pool_.remove_image(e.first), dev_->free_image(e.second);
    vfx_port_images_.clear();
    dev_->free_buffer(vfx_mesh_);
    if (indirect_log_.buffer) dev_->free_buffer(indirect_log_);
    for (int i = 0; i < 2; i++)
        if (fog_pre_view_[i]) vkDestroyImageView(dev_->device, fog_pre_view_[i], nullptr), fog_pre_view_[i] = VK_NULL_HANDLE;
    for (int i = 0; i < 2; i++)
        if (fog_pre_id_[i] >= 0) pool_.remove_image(fog_pre_id_[i]), dev_->free_image(fog_pre_[i]);
    if (fog_water_depth_view_) vkDestroyImageView(dev_->device, fog_water_depth_view_, nullptr);
    for (VkImageView& v : fog_noise_rt_view_)
        if (v) vkDestroyImageView(dev_->device, v, nullptr), v = VK_NULL_HANDLE;
    dev_->free_image(fog_noise_rt_), destroy_program(*dev_, fog_noise_prog_);
    for (VkImageView& v : cell_noise_rt_view_)
        if (v) vkDestroyImageView(dev_->device, v, nullptr), v = VK_NULL_HANDLE;
    if (cell_noise_id_ >= 0) pool_.remove_image(cell_noise_id_), cell_noise_id_ = -1;
    dev_->free_image(cell_noise_rt_), dev_->free_image(cell_noise_), destroy_program(*dev_, cell_noise_prog_);
    if (fog_water_depth_id_ >= 0) pool_.remove_image(fog_water_depth_id_);
    dev_->free_image(fog_water_depth_);
    for (int id : {cascade_id_, nld_id_, nld_half_id_, nld_quarter_id_, depth_half_id_, mask_id_, ssao_tex_[0], ssao_tex_[1], ssao_tex_[2], ssao_img_[0],
                   ssao_img_[1], ssao_img_[2], ss_tex_, ss_img_})
        if (id >= 0) pool_.remove_image(id);
    for (VkImageView v : {nld_view_, nld_half_view_, nld_quarter_view_, depth_half_view_, depth_quarter_view_})
        if (v) vkDestroyImageView(dev_->device, v, nullptr);
    for (Program* p : {&nld_full_, &nld_half_prog_, &nld_quarter_prog_}) destroy_program(*dev_, *p);
    for (int i = 0; i < kWaterTargets; i++) {
        if (water_id_[i] >= 0) pool_.remove_image(water_id_[i]), water_id_[i] = -1;
        if (water_view_[i]) vkDestroyImageView(dev_->device, water_view_[i], nullptr), water_view_[i] = VK_NULL_HANDLE;
        dev_->free_image(water_t_[i]);
    }
    for (Program& p : water_prog_) destroy_program(*dev_, p);
    for (Program& p : water_plain_prog_) destroy_program(*dev_, p);
    destroy_compute(*dev_, ssao_detect_);
    destroy_compute(*dev_, ss_prog_);
    for (ComputeProgram& p : ssao_blur_) destroy_compute(*dev_, p);
    for (VkImageView v : cascade_view_)
        if (v) vkDestroyImageView(dev_->device, v, nullptr);
    if (mask_view_) vkDestroyImageView(dev_->device, mask_view_, nullptr);
    for (Image* im : {&cascade_, &nld_, &nld_half_, &nld_quarter_, &depth_half_, &depth_quarter_, &mask_, &ssao_[0], &ssao_[1], &ssao_[2], &ss_}) dev_->free_image(*im);
    if (task_prep_) dev_->vkDestroyShaderEXT(dev_->device, task_prep_, nullptr), task_prep_ = VK_NULL_HANDLE;
    if (list_sort_) dev_->vkDestroyShaderEXT(dev_->device, list_sort_, nullptr), list_sort_ = VK_NULL_HANDLE;
    if (slot_sum_) dev_->vkDestroyShaderEXT(dev_->device, slot_sum_, nullptr), slot_sum_ = VK_NULL_HANDLE;
    for (ComputeProgram& p : smaa_) destroy_compute(*dev_, p);
    for (int id : {smaa_edges_img_, smaa_edges_tex_, smaa_weights_img_, smaa_weights_tex_, smaa_out_img_, smaa_out_tex_, smaa_area_tex_})
        if (id >= 0) pool_.remove_image(id);
    for (Image* im : {&smaa_edges_, &smaa_weights_, &smaa_out_, &smaa_area_}) dev_->free_image(*im);
    if (smaa_list_.buffer) pool_.unmap_storage(smaa_list_guest_, smaa_list_.size);
    if (smaa_args_.buffer) pool_.unmap_storage(smaa_args_guest_, smaa_args_.size);
    dev_->free_buffer(smaa_list_), dev_->free_buffer(smaa_args_);
    pool_.remove_image(dof_id_), pool_.remove_image(depth_id_);
    if (dof_view_) vkDestroyImageView(dev_->device, dof_view_, nullptr);
    dev_->free_image(dof_);
    for (int i = 0; i < kBloomImages; i++) {
        pool_.remove_image(bloom_id_[i]);
        if (bloom_view_[i]) vkDestroyImageView(dev_->device, bloom_view_[i], nullptr);
        dev_->free_image(bloom_[i]);
    }
    if (tonemap_) dev_->vkDestroyShaderEXT(dev_->device, tonemap_, nullptr);
    pool_.remove_image(color_id_), pool_.remove_image(tonemapped_id_), pool_.remove_image(standin_id_);
    pool_.remove_image(half_id_);
    for (int i = 0; i < (int)Neutral::Count; i++)
        pool_.remove_image(neutral_id_[i]), dev_->free_image(neutral_[i]), dev_->free_image(neutral3d_[i]);
    if (arena_.buffer) pool_.unmap_storage(arena_guest_, arena_.size);
    for (Buffer* b : {&arena_, &readback_, &depth_readback_, &standin_readback_, &quad_}) dev_->free_buffer(*b);
    for (VkImageView v : {color_view_, depth_view_, tonemapped_view_, present_view_})
        if (v) vkDestroyImageView(dev_->device, v, nullptr);
    for (Image* im : {&color_, &depth_, &tonemapped_, &present_, &standin_, &half_}) dev_->free_image(*im);
    for (VkImageView* v : {&mark_view_, &mark_lo_view_, &mark_hi_view_})
        if (*v) vkDestroyImageView(dev_->device, *v, nullptr), *v = VK_NULL_HANDLE;
    for (Image* im : {&mark_ds_, &mark_lo_, &mark_hi_}) dev_->free_image(*im);
    dev_->free_buffer(mark_buf_);
    for (IdTarget& t : ids_) {
        if (t.view) vkDestroyImageView(dev_->device, t.view, nullptr), t.view = VK_NULL_HANDLE;
        dev_->free_image(t.img), dev_->free_buffer(t.buf);
        t.kept = false;
    }
    if (id_fs_) dev_->vkDestroyShaderEXT(dev_->device, id_fs_, nullptr), id_fs_ = VK_NULL_HANDLE;
    pool_.destroy();
    dev_ = nullptr;
}

bool Renderer::render(const std::vector<const GpuModel*>& models, SceneInputs& scene, FrameStats& st, std::string& error) {
    std::vector<Instance> inst(models.size());
    for (size_t i = 0; i < models.size(); i++) inst[i].model = models[i];
    return render(inst, scene, st, error);
}

/// The tie mark's own target (Renderer::set_tie_mark): D32 + S8 at the frame's size and a host-visible buffer for the
/// depth copy into it and the stencil out of it; made on first use
bool Renderer::make_tie_mark(std::string& error) {
    if (mark_view_ && mark_lo_view_ && mark_hi_view_) return true;
    Device& dev = *dev_;
    VkFormatProperties fp{};
    vkGetPhysicalDeviceFormatProperties(dev.physical, VK_FORMAT_D32_SFLOAT_S8_UINT, &fp);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    if ((fp.optimalTilingFeatures & need) != need) return error = "the tie mark: D32_SFLOAT_S8_UINT is not a depth-stencil attachment with copies here", false;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = VK_FORMAT_D32_SFLOAT_S8_UINT, ci.extent = {t_.width, t_.height, 1};
    ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (!dev.make_image(ci, mark_ds_)) return error = "the tie mark's image", false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.image = mark_ds_.image, vi.format = ci.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &mark_view_) != VK_SUCCESS) return mark_view_ = VK_NULL_HANDLE, error = "the tie mark's view", false;
    // (RGBA16F whatever the scene colour's format: the replays' MIN / MAX of the whole output, read back as 8-byte texels)
    ci.format = VK_FORMAT_R16G16B16A16_SFLOAT, ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    vi.format = ci.format, vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (auto [im, v] : {std::pair{&mark_lo_, &mark_lo_view_}, std::pair{&mark_hi_, &mark_hi_view_}}) {
        if (!dev.make_image(ci, *im)) return error = "the tie mark's colour image", false;
        vi.image = im->image;
        if (vkCreateImageView(dev.device, &vi, nullptr, v) != VK_SUCCESS) return *v = VK_NULL_HANDLE, error = "the tie mark's colour view", false;
    }
    if ((size_t)t_.width * t_.height % 8) return error = "the tie mark reads its colour at 8-byte aligned offsets", false;
    if (!dev.make_buffer((VkDeviceSize)t_.width * t_.height * 21, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, mark_buf_, true))
        return error = "the tie mark's buffer", false;
    return true;
}

/// Draw-id target k (ids_: read_prepass_ids, read_cascade_ids): R32_UINT at its pass's size, its readback buffer and
/// shaders/draw_id.frag; made on first use. False: not made (the id pass is left out, why in error)
bool Renderer::make_draw_ids(int k, uint32_t width, uint32_t height, std::string& error) {
    IdTarget& t = ids_[k];
    if (t.view && id_fs_ && t.width == width && t.height == height) return true;
    Device& dev = *dev_;
    if (dev.caps.max_push < 256) return error = "the draw ids: push constants below 256 bytes", false;
    if (t.view) vkDestroyImageView(dev.device, t.view, nullptr), t.view = VK_NULL_HANDLE;
    dev.free_image(t.img), dev.free_buffer(t.buf);
    t.width = width, t.height = height;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = VK_FORMAT_R32_UINT, ci.extent = {width, height, 1};
    ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (!dev.make_image(ci, t.img)) return error = "the draw ids' image", false;
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.image = t.img.image, vi.format = ci.format;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(dev.device, &vi, nullptr, &t.view) != VK_SUCCESS) return t.view = VK_NULL_HANDLE, error = "the draw ids' view", false;
    if (!dev.make_buffer((VkDeviceSize)width * height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, t.buf, true))
        return error = "the draw ids' buffer", false;
    if (id_fs_) return true;
    VkShaderCreateInfoEXT sci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
    pool_.shader_layout(sci);
    sci.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    sci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT, sci.pName = "main";
    sci.codeSize = sizeof draw_id_spv, sci.pCode = draw_id_spv;
    if (dev.vkCreateShadersEXT(dev.device, 1, &sci, nullptr, &id_fs_) != VK_SUCCESS) return id_fs_ = VK_NULL_HANDLE, error = "the draw-id fragment stage", false;
    return true;
}

bool Renderer::read_draw_ids(int k, PostImage& out, std::string& error) {
    const IdTarget& t = ids_[k];
    if (!t.kept || !t.buf.map) return error = "the draw ids: not kept" + (t.why.empty() ? std::string() : ": " + t.why), false;
    vmaInvalidateAllocation(dev_->vma, t.buf.alloc, 0, VK_WHOLE_SIZE);
    out.format = VK_FORMAT_R32_UINT, out.width = t.width, out.height = t.height;
    out.bytes.assign(t.buf.map, t.buf.map + (size_t)t.width * t.height * 4);
    return true;
}
bool Renderer::read_prepass_ids(PostImage& out, std::string& error) { return read_draw_ids(0, out, error); }
bool Renderer::read_cascade_ids(int c, PostImage& out, std::string& error) {
    if (c < 0 || c >= SunShadow::kCascades) return error = "read_cascade_ids: no such cascade", false;
    return read_draw_ids(1 + c, out, error);
}

bool Renderer::make_static_maps(std::string& error) {
    if (static_fine_id_ >= 0 && static_coarse_id_ >= 0) return true;
    Device& dev = *dev_;
    const VkPhysicalDeviceLimits& lim = dev.props.limits;
    const uint32_t F = StaticShadow::kFine, C = StaticShadow::kCoarse;
    // (the fine map's size against the device: an image, a framebuffer and a viewport that large)
    if (lim.maxImageDimension2D < F || lim.maxFramebufferWidth < F || lim.maxFramebufferHeight < F || lim.maxViewportDimensions[0] < F ||
        lim.maxViewportDimensions[1] < F)
        return error = "the device's limits are below the static depth shadow's 12288^2", false;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.mipLevels = 1, ci.arrayLayers = 1, ci.samples = VK_SAMPLE_COUNT_1_BIT, ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    ci.format = VK_FORMAT_D16_UNORM, ci.extent = {F, F, 1};
    bool ok = dev.make_image(ci, static_fine_);
    ci.format = VK_FORMAT_D32_SFLOAT, ci.extent = {C, C, 1};
    ok = ok && dev.make_image(ci, static_coarse_);
    if (!ok) return error = "the static depth shadow's maps", false;
    VkImageViewCreateInfo dv{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    dv.viewType = VK_IMAGE_VIEW_TYPE_2D, dv.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
    dv.image = static_fine_.image, dv.format = VK_FORMAT_D16_UNORM;
    if (vkCreateImageView(dev.device, &dv, nullptr, &static_fine_view_) != VK_SUCCESS) return error = "the static fine map's view", false;
    dv.image = static_coarse_.image, dv.format = VK_FORMAT_D32_SFLOAT;
    if (vkCreateImageView(dev.device, &dv, nullptr, &static_coarse_view_) != VK_SUCCESS) return error = "the static coarse map's view", false;
    static_fine_id_ = pool_.add_image(static_fine_.image, VK_FORMAT_D16_UNORM, 1, 1, {}, false);
    static_coarse_id_ = pool_.add_image(static_coarse_.image, VK_FORMAT_D32_SFLOAT, 1, 1, {}, false);
    if (static_fine_id_ < 0 || static_coarse_id_ < 0) return error = "the static depth shadow's ids", false;
    // (GENERAL between passes, cleared to 1: an empty map lights everything)
    return dev.run([&](VkCommandBuffer cb) {
        const VkClearDepthStencilValue one{1.0f, 0};
        const VkImageSubresourceRange dr{VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        for (VkImage im : {static_fine_.image, static_coarse_.image}) {
            barrier(cb, im, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            vkCmdClearDepthStencilImage(cb, im, VK_IMAGE_LAYOUT_GENERAL, &one, 1, &dr);
            barrier(cb, im, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
        }
    }) || (error = "the static depth shadow's clear", false);
}

namespace {
/// a x b, 3x4 rows each (the fourth row (0, 0, 0, 1))
void mul34(const float a[12], const float b[12], float out[12]) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            out[4 * r + c] = a[4 * r] * b[c] + a[4 * r + 1] * b[4 + c] + a[4 * r + 2] * b[8 + c] + (c == 3 ? a[4 * r + 3] : 0.0f);
}
/// A cascade's camera block (sun_shadow_cascade_setup f_80733120): the main view's c3 with m0 the cascade's: the light view (a rotation), its
/// view-projection, projection and inverse view (the zonly vertex stage reads c3 0x00-0xb0 only)
void cascade_context(const SunShadow& s, int layer, std::vector<uint8_t>& c3) {
    namespace ctx = layout::context;
    float inv[12];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) inv[4 * r + c] = s.light_view[4 * c + r];
        inv[4 * r + 3] = 0;
    }
    const std::pair<uint32_t, std::pair<const float*, size_t>> parts[] = {
        {ctx::matrices__view, {s.light_view, sizeof s.light_view}},
        {ctx::matrices__view_proj, {s.view_proj[layer], sizeof s.view_proj[layer]}},
        {ctx::matrices__proj, {s.proj[layer], sizeof s.proj[layer]}},
        {ctx::matrices__inv_view, {inv, sizeof inv}}};
    for (const auto& [off, part] : parts)
        if (off + part.second <= c3.size()) std::memcpy(c3.data() + off, part.first, part.second);
}
/// The static depth shadow's camera block: as cascade_context, with the static map's light view (no
/// translation) and its orthographic projection
/// draw_one's layer of the first local shadow
constexpr int kLocalLayer = SunShadow::kCascades + 2;
/// A local shadow's camera block: as cascade_context, with the light's view and projection
void local_context(const SceneInputs::LocalShadowDraw& s, std::vector<uint8_t>& c3) {
    namespace ctx = layout::context;
    float inv[12];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) inv[4 * r + c] = s.view[4 * c + r];
        inv[4 * r + 3] = -(s.view[r] * s.view[3] + s.view[4 + r] * s.view[7] + s.view[8 + r] * s.view[11]);
    }
    const std::pair<uint32_t, std::pair<const float*, size_t>> parts[] = {
        {ctx::matrices__view, {s.view, sizeof s.view}},
        {ctx::matrices__view_proj, {s.view_proj, sizeof s.view_proj}},
        {ctx::matrices__proj, {s.proj, sizeof s.proj}},
        {ctx::matrices__inv_view, {inv, sizeof inv}}};
    for (const auto& [off, part] : parts)
        if (off + part.second <= c3.size()) std::memcpy(c3.data() + off, part.first, part.second);
}
void static_context(const StaticShadow& s, std::vector<uint8_t>& c3) {
    namespace ctx = layout::context;
    float inv[12];
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 3; c++) inv[4 * r + c] = s.light_view[4 * c + r];
        inv[4 * r + 3] = 0;
    }
    const std::pair<uint32_t, std::pair<const float*, size_t>> parts[] = {
        {ctx::matrices__view, {s.light_view, sizeof s.light_view}},
        {ctx::matrices__view_proj, {s.view_proj, sizeof s.view_proj}},
        {ctx::matrices__proj, {s.proj, sizeof s.proj}},
        {ctx::matrices__inv_view, {inv, sizeof inv}}};
    for (const auto& [off, part] : parts)
        if (off + part.second <= c3.size()) std::memcpy(c3.data() + off, part.first, part.second);
}
bool identity34(const float m[12]) {
    static const float id[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
    return std::memcmp(m, id, sizeof id) == 0;
}
/// A placed instance's draw: the root 3x4 with its translation less the world offset (model_world_matrix_set 0x802ce300
/// stores T - offset in the root; f_80828170's full path zeroes it), times the shape's; the offset goes to the block
void instance_world(const Instance& in, const float shape[12], DrawContext& ctx) {
    float root[12];
    std::memcpy(root, in.world, sizeof root);
    for (int r = 0; r < 3; r++) root[4 * r + 3] -= in.world_offset[r];
    mul34(root, shape, ctx.world);
    std::memcpy(ctx.world_offset, in.world_offset, sizeof ctx.world_offset);
    ctx.shape_seed = in.shape_seed;
}
/// A plane's normal from its edge cross product (x, y, z), as frustum_corners_set normalises it: zero when the length
/// sqrt(fma(z, z, fma(x, x, y · y))) is at most 9.094947e-14 (g_83e604ac); an infinite length (the code's rescale by
/// g_83e60ccc) is not ported: abort
void corner_normal(float x, float y, float z, float n[3]) {
    const float l = std::sqrt(std::fma(z, z, std::fma(x, x, y * y)));
    if (!(l > 9.094947e-14f)) return void(n[0] = n[1] = n[2] = 0);
    if (std::isinf(l)) {
        std::fprintf(stderr, "frustum_corners_set: an infinite edge (the code's rescale is not ported)\n");
        std::abort();
    }
    const float r = 1.0f / l;
    n[0] = x * r, n[1] = y * r, n[2] = z * r;
}
/// The view-space side planes of a camera record (nx, ny, nz, d each; C+0x08..+0x44), frustum_corners_set 0x80361370
/// as frustum_from_projection 0x80360a60 calls it (0x80360e38..0x80360e60): near n, far f, aspect a, t = tanf(fovy · 0.5)
/// (+0x1dc), the offset +0x1e8 taken as (0, 0). Each plane's normal is the cross product of two corner edges, with the
/// code's fused multiply-adds: its rounding (the far corners are large) is the plane's, so it is ported operation by
/// operation. Planes 0..3: left, right, bottom, top (by the stored order); d = n · a corner
void view_side_planes(float n, float f, float a, float fovy, float planes[4][4]) {
    const float t = std::tan(fovy * 0.5f);
    const float ox = 0, oy = 0;   // (+0x1e8, +0x1ec)
    // (0x80361390..0x803613dc: the near and far corners' x and y)
    const float px = std::fma(ox, 2.0f, 1.0f), py = std::fma(oy, 2.0f, 1.0f), mx = std::fma(ox, -2.0f, 1.0f), my = std::fma(oy, -2.0f, 1.0f);
    const float top = t * py, left = -(t * a) * mx, right = (a * t) * px, bottom = -(t * my);
    const float n_top = n * top, n_bot = n * bottom, f_bot = f * bottom, neg_n = -n, f_top = f * top, n_left = n * left, f_left = f * left,
                n_right = n * right, D = f - n, f_right = f * right;
    // (plane 0, 0x803613e4..0x80361498)
    const float s1 = n_top - f_bot, s18 = n_left - f_left, s16 = n_bot - f_bot;
    const float s20 = -(D * s18);
    const float s19 = std::fma(s16, D, -(s1 * D));
    const float s24 = std::fma(D, s18, s20);
    const float s25 = std::fma(s18, s1, -(s18 * s16));
    float nv[3];
    corner_normal(s19, s24, s25, nv);
    planes[0][0] = nv[0], planes[0][1] = nv[1], planes[0][2] = nv[2];
    planes[0][3] = std::fma(neg_n, nv[2], std::fma(n_left, nv[0], n_bot * nv[1]));
    // (plane 1, 0x80361484..0x80361524)
    const float e24 = n_top - f_top, e26 = n_bot - f_top, e19 = n_right - f_right;
    const float s21 = e19 * -D;
    const float p25 = std::fma(e24, D, -(e26 * D));
    const float p26 = std::fma(e19, e26, -(e19 * e24));
    const float p23 = std::fma(D, e19, s21);
    corner_normal(p25, p23, p26, nv);
    planes[1][0] = nv[0], planes[1][1] = nv[1], planes[1][2] = nv[2];
    planes[1][3] = std::fma(neg_n, nv[2], std::fma(n_right, nv[0], n_top * nv[1]));
    // (plane 2, 0x80361500..0x80361588)
    const float e17 = n_right - f_left;
    const float q20 = std::fma(D, e17, s20);
    const float q18 = std::fma(s18, e24, -(e17 * e24));
    const float q22 = std::fma(e24, D, -(e24 * D));
    corner_normal(q22, q20, q18, nv);
    planes[2][0] = nv[0], planes[2][1] = nv[1], planes[2][2] = nv[2];
    planes[2][3] = std::fma(neg_n, nv[2], std::fma(n_left, nv[0], n_top * nv[1]));
    // (plane 3, 0x8036158c..0x803615f4)
    const float e5 = n_left - f_right;
    const float r6 = std::fma(s16, D, -(s16 * D));
    const float r0 = std::fma(D, e5, s21);
    const float r5 = std::fma(e19, s16, -(e5 * s16));
    corner_normal(r6, r0, r5, nv);
    planes[3][0] = nv[0], planes[3][1] = nv[1], planes[3][2] = nv[2];
    planes[3][3] = std::fma(neg_n, nv[2], std::fma(n_right, nv[0], n_bot * nv[1]));
}
}  // namespace

// The frame, as `pass_scene_pipeline` records the game's frame. Each step names the game function it reproduces. The
// zoo records the steps in this order:
//  1. The static depth shadow's two maps, in a submission of their own, when the StaticShadow changes.
//     Game: "Model(StaticDepthShadow/ZOnly)", set up by f_80555e40 (from f_80554440 +0xebc) on the AfterChangeBanc node
//     SeqOneShotUpdateStaticDepthShadow; `pass_static_shadow_depth` 0x809ec950 owns the target.
//  2. The foliage lists: per kind the mesh compute groups, the task prep and the task steps. Game: hook +0x50
//     f_802910a0 and `pass_vegetation_compute`, before the prepass.
//  3. The sky LUT and the sky analysis. Game: `pass_sky_lut` 0x802a1ab0 behind `sky_bake_on_demand_gate` 0x80291850, then `exposure_record_pass` 0x80291ab0's
//     sky_analyze into gsys_user1.
//  4. The env cube, gated as `pass_env_cube_capture_gate` 0x80288be0 gates it (view +0x54dc bit 2, [scene+0x30f0],
//     [[x0+8]+0x540] == 1, faces [entry+0x1b8..0x1b9]): six face frames (`pass_env_cube_capture_face` 0x80288e50, `pass_env_cube_face_end` 0x802b7f70,
//     `pass_cubemap_filter` 0x807d3000), then `pass_env_cubemap` 0x8025fee0 and `env_cube_exposure_pass` 0x802952b0
//     (from `pass_env_cube_compute` 0x80295060).
//  5. The depth prepass. Game: `pass_opaque` 0x806685b0, systex 4, pass key 5; it runs unless [[x0+8]+0x580] == 1 and
//     the view's bit 4 is set.
//  6. The sun occlusion clear. Game: `pass_sun_occlusion_clear` 0x80660190 at stage 8's tail ([x1+0x18] == 8).
//  7. The linear depth chain. Game: `pass_linear_depth_grid` 0x8067d7a0, after the prepass.
//  8. SSAO. Game: stage 9's `pass_ssao_chain` 0x802a0590 when [ssao+0x1e8] == 1 and [[x21+0x1b60]+0x580] == 1
//     (0x806612a8..0x806612c4).
//     Then the screen-space shadow when bit 0 of [[scene+0xc08]+0x318] is set: `f_8065e9a0` (0x8066151c / 0x80661534),
//     before the mask merge, which then takes variation 120.
//  9. The sun cascades, then the shadow mask. Game: `pass_sun_shadow` 0x80668fc0 pass keys 1-4 in mode 2
//     ([[x21+0x168]+0x1eb8] == 2 and +0x1e98 bit 0 clear; STOPGAP(shadow-mode): the zoo takes mode 2 whenever the scene
//     gives a shadow, as every sample's capture does), then the mask (`shadow_pre_pass_merge`) at `pass_deferred_lighting` +0x7a4. The game
//     draws the mask after the froxel fog (step 11); no input of either depends on the other.
// 10. The water-volume pass. Game: `pass_closest_surface` 0x80299510 (`pass_scene_pipeline` +0x13c0) when the frame's
//     pass-bit union & 0xc0000 is non-zero (0x802996c4). The game records it before the cascades; no input of either
//     depends on the other.
// 11. The froxel fog chain, and the volumes published to view slots 11 / 2 / 27 / 28. Game: f_802b22a0 at 0x80661a90,
//     then 0x80661ab0..0x80661b10.
// 12. The colour pass on the prepass's depth: the sky (`sky_draw` 0x802a5e20, `pass_scene_pipeline` +0x25b8), the
//     foliage, the opaque draws (systex 0xf, pass key 0x15), the half colour copy (`pass_half_color`), the water
//     (`pass_scene_layers_b` 0x80668370 keys 0x18 OpaWater / 0x19 XluWater, gate +6 bit 0) and the translucent draws
//     (key 0x1a, gate [view+0x4d48] bit 0).
// 13. The fog object's passes, the vfx draws (DrawPass 5, then 3) and the volume fog composite. Game:
//     `pass_fog_prepass_depth` 0x8028a7f0, `pass_fog_water` 0x8028b110, then f_802a7380 at stage 0x10.
// `present` then runs the post chain: the depth of field (`pass_dof`), the bloom (`pass_bloom_stage` 0x8027e6c0), the
// tonemap, SMAA (`pass_smaa` 0x80270da0) and the present copy (`pass_final_blit` 0x80285b00).
namespace {
// (N8: the render jobs' draw flags and cull volumes as hr's jobs computed them (job_record_port_culls), each checked
// with hr::port_check against the engine's (engine blocks 0x40000000 | pass byte << 16 | k << 8 | w21, model_mirror.c
// mirror_rjr_cull), then each hr layer takes its job's, as hrhost/mirror_draw.cpp takes the engine's: camera slot k 0
// pass byte SLOT_ZPREPASS the depth prepass, SLOT_MATERIAL the colour pass, SLOT_CUBEMAP the cube faces; k 5 + i pass
// byte SLOT_DEPTHSHADOW cascade i (the last w21 in key order). A layer hr's jobs did not reach keeps the engine's; the
// engine's job inputs (PassCull::job_inputs) are kept. HR_JOBS_CULL_OFF: the engine's only)
void jobs_take_pass_culls(const GuestObjects& go, SceneInputs& scene) {
    static const bool off = std::getenv("HR_JOBS_CULL_OFF") && *std::getenv("HR_JOBS_CULL_OFF");
    const std::map<uint32_t, PassCull>& hr_culls = job_record_port_culls();
    const std::map<uint32_t, PassCull>* engine = scene.engine_job_culls();
    size_t checked = 0, equal = 0, hr_only = 0, engine_only = 0;
    int logged = 0;
    auto pack = [](const PassCull& p, std::vector<uint8_t>& b) {
        b.resize(4 + sizeof(sead::CameraVolume));
        std::memcpy(b.data(), &p.w21, 4), std::memcpy(b.data() + 4, &p.volume, sizeof(sead::CameraVolume));
    };
    std::vector<uint8_t> a, e;
    for (const auto& [key, pc] : hr_culls) {
        const PassCull* ep = nullptr;
        if (engine)
            if (const auto it = engine->find(key); it != engine->end()) ep = &it->second;
        if (!ep) {
            hr_only++;
            continue;
        }
        checked++;
        pack(pc, a), pack(*ep, e);
        if (a == e) equal++;
        else if (logged < 5) {
            logged++;
            char item[96];
            std::snprintf(item, sizeof item, "render job cull %#x (w21, the camera record's volume)", key);
            port_check(item, go.present, a.data(), a.size(), e.data(), e.size());
        }
    }
    if (engine)
        for (const auto& [key, pc] : *engine) engine_only += !hr_culls.count(key);
    std::string taken;
    if (!off && !std::getenv("HR_PASS_CULL_OFF"))
        for (const auto& [key, pc] : hr_culls) {
            const uint32_t pass_byte = key >> 16 & 0xff, k = key >> 8 & 0xff;
            int layer = INT32_MIN;
            if (k == 0 && pass_byte == SLOT_ZPREPASS) layer = SceneInputs::kPassCullDepth;
            if (k == 0 && pass_byte == SLOT_MATERIAL) layer = SceneInputs::kPassCullColour;
            if (k == 0 && pass_byte == SLOT_CUBEMAP) layer = SceneInputs::kPassCullCube;
            if (pass_byte == SLOT_DEPTHSHADOW && k >= 5 && k < 8 && !std::getenv("HR_CASCADE_CULL_OFF")) layer = (int)k - 5;
            if (layer == INT32_MIN) continue;
            PassCull take = pc;
            if (const PassCull* was = scene.pass_cull(layer)) take.job_inputs = was->job_inputs;
            scene.take_pass_cull(layer, take);
            char t[48];
            std::snprintf(t, sizeof t, " [layer %d w21 %#x]", layer, pc.w21);
            taken += t;
        }
    std::fprintf(stderr, "hr: render jobs' culls on the port at present %lld: %zu jobs' culls, %zu checked, %zu equal, %zu not handed over, %zu "
                 "handed over not reached; taken:%s\n", go.present, hr_culls.size(), checked, equal, hr_only, engine_only, taken.empty() ? " none" : taken.c_str());
}
}  // namespace

bool Renderer::render(const std::vector<Instance>& instances, SceneInputs& scene, FrameStats& st, std::string& error,
                      std::vector<DrawRecord>* dump) {
    Device& dev = *dev_;
    Arena arena{arena_, arena_guest_};
    std::map<std::string, StageBinding::Storage> storage;   // (the frame's storage buffers by name)
    st = FrameStats{};
    if (dump) dump->clear();
    // (the model setup ports (hr/model_setup_port.h) per unit on the handed-over setup inputs, checked against the
    // instances' engine values. The draws take the item bits these steps own from them)
    std::map<uint32_t, std::vector<uint32_t>> setup_path_flags;   // (by instance)
    if (const std::vector<SceneInputs::ModelSetupInputs>* ms = scene.model_setup_inputs()) {
        std::string why;
        for (ModelSetupResult& r : model_setup_port_run(*ms, instances, ms->empty() ? -1 : ms->front().present, why))
            setup_path_flags[r.instance] = std::move(r.path_flags);   // (the hand-over's present, block 0x21f00)
    }
    // (cull_cpu_shapes on libs from the guest objects as at the calls' entries (hr/cull_shapes_port.h), at every present
    // (N5): the compared present's snapshot, else the registration objects' copy (SceneInputs::frame_objects); checked
    // against the engine's values handed over (the view records 0x20900, the cascade masks 0x20400, the shape loop
    // inputs 0x20c00, the instance records 0x21310). Its results select the draws below; a unit it left out keeps the
    // engine's values)
    // (HR_CULL_FRAME_OFF: the snapshot's presents only, as before N5)
    static const bool cull_frame_off = std::getenv("HR_CULL_FRAME_OFF") && *std::getenv("HR_CULL_FRAME_OFF");
    const GuestObjects* cull_go = scene.guest_objects() ? scene.guest_objects() : cull_frame_off ? nullptr : scene.frame_objects();
    if (cull_go) cull_shapes_port_prepare(*cull_go, scene, scene.model_setup_inputs(), instances);
    else cull_shapes_port_clear();
    // (the pass draw queues on their port (hr/queue_jobs_port.h) on region E2's records, then the render jobs
    // (hr/job_record_port.h); N8: at every present, on the objects the cull ran on (the managers, view elements and
    // pipeline objects the engine's, mirrored). HR_JOBS_FRAME_OFF: the snapshot's presents only, as before N8)
    static const bool jobs_frame_off = std::getenv("HR_JOBS_FRAME_OFF") && *std::getenv("HR_JOBS_FRAME_OFF");
    const GuestObjects* jobs_go = scene.guest_objects() ? scene.guest_objects() : jobs_frame_off ? nullptr : cull_go;
    if (jobs_go && queue_jobs_port_build(*jobs_go) && pass_setup_port_run(*jobs_go)) {
        job_record_port_run(*jobs_go, scene);
        jobs_take_pass_culls(*jobs_go, scene);
    } else job_record_port_clear();
    // (the draws: the opaque ones in instance and shape order, then the translucent ones back to front from the eye
    // (STOPGAP(xlu-order): the game's translucent order is untraced), the nearer of equal distances later)
    struct Item {
        const GpuModel* m;
        const Draw* d;
        float dist;
        uint32_t inst;   // (kNoInstance: a foliage draw (fol its kind's index): the carrier's own world and palette)
        int fol = -1;
        int lod = -1;   // (the instance LOD of the main view and its cascades: an index into Draw::lods; -1: the draw's own mesh)
        bool water = false;   // (a water-plane draw (reads_colour below): not in the main view's prepass)
        const JobDraw* job = nullptr;   // (render_job_record's draws of the item on the port (job_draw): its runs; null: hr's choice)
    };
    constexpr uint32_t kNoInstance = ~0u;
    std::vector<Item> items, water, xlu;
    // (an opaque draw that samples gsys_color_buffer (the water planes): drawn after the other opaque draws and the
    // half-size colour copy, as the game's water reads a colour the scene was already drawn into (its own: the previous
    // frame's finished scene). Drawn with the opaque ones, it read last frame's copy: two frames differed)
    auto reads_colour = [](const Draw& d) {
        for (size_t j = 0; j < d.info.samplers.size() && j < d.model->samplers.size(); j++)
            if ((d.info.samplers[j][0] >= 0 || d.info.samplers[j][1] >= 0) && d.model->samplers[j] == "gsys_color_buffer") return true;
        return false;
    };
    float eye[3] = {};
    const bool have_eye = scene.eye(eye);
    // (each placed instance's palette: the instance's matrix (its translation less the world offset, as the root
    // model_world_matrix_set stores) times the model's bind-pose entries)
    std::vector<std::vector<float>> palettes(instances.size());
    for (uint32_t i = 0; i < instances.size(); i++) {
        const Instance& in = instances[i];
        if (!in.model) continue;
        if (!in.palette.empty()) {
            palettes[i] = in.palette;
        } else if (!identity34(in.world)) {
            float root[12];
            std::memcpy(root, in.world, sizeof root);
            for (int r = 0; r < 3; r++) root[4 * r + 3] -= in.world_offset[r];
            const std::vector<float>& p = in.model->palette;
            palettes[i].resize(p.size());
            for (size_t e = 0; e + 12 <= p.size(); e += 12) mul34(root, p.data() + e, palettes[i].data() + e);
        }
        // (the terrain model Terrain.TeraTerrain: its shape items' drawer is draw_deformable_model 0x80435bc0, which draws
        // the stage's records and seams with the shapes' meshes (libs tera_GroundDraw.h, hr/terrain.cpp), never the
        // shapes themselves)
        if (in.model->name == "TeraTerrain") continue;
        for (const Draw& d : in.model->draws) {
            if (in.is_hidden(d.shape)) continue;
            float c[3];
            for (int r = 0; r < 3; r++)
                c[r] = in.world[4 * r] * d.center[0] + in.world[4 * r + 1] * d.center[1] + in.world[4 * r + 2] * d.center[2] + in.world[4 * r + 3];
            float dist = 0;
            for (int k = 0; k < 3; k++) dist += (c[k] - eye[k]) * (c[k] - eye[k]);
            (d.translucent ? xlu : reads_colour(d) ? water : items).push_back({in.model, &d, have_eye ? dist : 0, i});
        }
    }
    // (the per-model probe light's slots and points (the manager, renderer.h). The game's owners: an actor model
    // component's update model_probe_point_update 0x8050d9f0 allocates a slot once (vfunc +0x10 0x82d032e0, from the free
    // list 1 .. N - 1; cached at component +0xf0, 0x8050e03c..0x8050e05c), writes shape param 6 = {slot, 0, 0, 0}
    // (f_800a8ae0(unit, 6, ..): c4 +0xe0, an integer: 0x43 in the Deku capture's draws) into the model's units, and on that
    // allocating call only (0x8050e038 skips the step while +0xf0 != -1; libs gsys::UpdateModelComponent) sets its point
    // (vfunc +0x18 0x82d03360 at 0x8050e1d4): the model's box centre c = (min +0x3b8 + max +0x3c4) / 2 through its world
    // matrix (translation +0x31c, rows +0x328 / +0x334 / +0x340; 0x8050e144..0x8050e1a8). Not each frame: f_810a54c0 frees
    // the slot and resets +0xf0 to -1, so the next update allocates and sets it again.
    // STOPGAP(probe-slot-owner): the zoo has no actor components: every instance whose draws read storage gsys_user6
    // gets a slot, 1, 2, .. in instance order, and its point is the model's drawn box (GpuModel::box_lo / box_hi, not the
    // game's +0x3b8 box, whose writer is not traced) through the instance's world matrix)
    std::vector<uint32_t> probe_slot(instances.size(), 0);
    std::vector<uint32_t> probe_points;   // ({x, y, z, slot} a point, as the PointsBuffer holds it)
    const bool probes_given = std::any_of(instances.begin(), instances.end(), [](const Instance& in) { return in.probe_given; });
    if (probe_ready_ && probes_given) {
        // (the game's slots and points, each slot once (several instances of one model share its slot))
        std::vector<bool> seen(kProbePoints, false);
        for (uint32_t i = 0; i < instances.size(); i++) {
            const Instance& in = instances[i];
            if (!in.probe_given || !in.probe_slot || in.probe_slot >= kProbePoints) continue;
            probe_slot[i] = in.probe_slot;
            if (seen[in.probe_slot]) continue;
            seen[in.probe_slot] = true;
            for (int r = 0; r < 3; r++) {
                uint32_t u;
                std::memcpy(&u, &in.probe_point[r], 4);
                probe_points.push_back(u);
            }
            probe_points.push_back(in.probe_slot);
        }
    } else if (probe_ready_)
        for (uint32_t i = 0; i < instances.size() && probe_points.size() / 4 + 1 < kProbePoints; i++) {
            const Instance& in = instances[i];
            if (!in.model || in.model->mesh_programs) continue;
            bool reads = false;
            for (const Draw& d : in.model->draws)
                for (size_t j = 0; j < d.info.storage.size() && !reads; j++)
                    reads = j < d.model->storage_buffers.size() && d.model->storage_buffers[j] == "gsys_user6" &&
                            std::any_of(d.info.storage[j].begin(), d.info.storage[j].end(), [](int32_t L) { return L >= 0; });
            if (!reads) continue;
            probe_slot[i] = (uint32_t)(probe_points.size() / 4 + 1);
            const GpuModel& gm = *in.model;
            const float c[3] = {(gm.box_lo[0] + gm.box_hi[0]) / 2, (gm.box_lo[1] + gm.box_hi[1]) / 2, (gm.box_lo[2] + gm.box_hi[2]) / 2};
            for (int r = 0; r < 3; r++) {
                const float p = in.world[4 * r + 3] + c[0] * in.world[4 * r] + c[1] * in.world[4 * r + 1] + c[2] * in.world[4 * r + 2];
                uint32_t u;
                std::memcpy(&u, &p, 4);
                probe_points.push_back(u);
            }
            probe_points.push_back(probe_slot[i]);
        }
    // (the main view's per-instance cull and the instance LOD, by the ports of the game's code (hr/port/):
    // cull_instances_view 0x8363c470 for the main view (its bit index h[view+0] 0, camera record k 0), whose visible list the
    // main view's passes draw, and in it the LOD choice f_836b82e0 (libs/docs/gsys-culling.md,
    // docs/graphics/foliage.md "Recipe: the spruce trees' crowns"). Each instance with Instance::view_cull goes in as
    // an instance set of its own: the port's per-instance work reads no other instance, and hr's LOD table inputs are per
    // instance. Their inputs:
    // - the camera record C: the main view's rows and near (SceneInputs::main_view), its 4 side planes by
    //   frustum_from_projection's operations (view_side_planes), C+0x1e0 = 1 / math_tanf(fovy · 0.5) (std::tan for
    //   math_tanf, I);
    // - the cull flags 0xbe (the pre-actor models'; bit 4 the occluder path, bit 5 n = the model's LOD count).
    //   STOPGAP(occluder): the occlusion read-back is not handed over: the occluder's O+0x6a0 is +inf, so no instance is
    //   tested against it;
    // - the context: the full mask w[ctx+0x24] 0x21 (the view bit and cascade 0's bit 5) and the minimum LOD b[ctx+0x2c] 0,
    //   STOPGAP(lod-table): their writer, the cull job, is not handed over; b[[ctx+8]+0x22] 0 (bits 0 and 1 lost when culled);
    // - the instance: I+0x86 bit 0 (draw_bit), bit 6 (has records), [I+0x70] (view_mask), the sphere [I+0x28];
    // - the owner S (SceneInputs::model_lod, handed over), the scene's vtable (so the inline rule), and its ModelLodParam
    //   node: MaxLevelDistScale (+0x50) as handed over, FovyScaleForNoraml (+0x40) taken as S+0xd88 (the scene word copies it
    //   in normal mode) and StaticOffset (+0x54) 0, STOPGAP(lod-table);
    // - the unit's Q: Q+0x40 / +0x44 the placement's (Instance), Q+0x48, the kind 3 and Q+0x88 bits 22..24 the bfres user
    //   data's (GpuModel::LodWords), Q+0x38 / +0x3c / +0x84 / the kind / bit 5 from SceneInputs::model_lod's rows (a model
    //   without a row: the words Q's constructor f_8051a590 leaves, ModelLod::Row's defaults); the unit's resources
    //   ready (STOPGAP(lod-table): the loader's states are not handed over);
    // - the table T: f_80516f10's words with T+0 / T+8 as model_lod_table_write computes them (lod_table below).
    // No rule (the draw's own mesh): no ModelLod, a model with an o_water_volume material (Q+0x40 / +0x44 from a writer not
    // found), a model whose rule needs the screen words when they are not handed over, or the table when Q+0x24 (the half
    // diagonal) is not written. The LOD n the rule may store (S+0xe36) draws the last mesh. A culled instance keeps its
    // other mask bits and its LOD: it is left out of the main view's passes only)
    std::vector<uint8_t> view_culled(instances.size(), 0);   // (1: step 2, the draw and view bits; 2: the near, a side plane or the occluder)
    std::vector<float> view_z(instances.size(), std::numeric_limits<float>::quiet_NaN());   // (rec+0x10; NaN: no record)
    std::vector<int> inst_lod(instances.size(), -1);
    lod_tables_.clear();
    // (the LOD table T: libs gsys::WriteModelLodTables on the unit's info and the model manager's constructor values (no
    // other float writer found, I). A unit it leaves alone keeps f_80516f10's 0.25 and 16 / 3. Q+0x24 unwritten (a zero
    // diagonal): its value is not known (false))
    const gsys::ModelManager model_manager{};
    auto lod_table = [&](const Instance& in, gsys::ModelUnitParams& params, gsys::LodTable& table) {
        gsys::ModelInfo& info = *params.pInfo;
        constexpr uint32_t gate = gsys::ModelInfoFlag::LodTables | gsys::ModelInfoFlag::NoLodTables;
        if ((info.flags & gate) == gsys::ModelInfoFlag::LodTables && !in.lod_half_diag_set) return false;
        info.displayRadius = in.lod_display, info.halfDiagonal = in.lod_half_diag;
        gsys::ModelLodBlock block{};
        block.lodTable = table;
        gsys::SetupUnit unit;
        unit.lodCount = (uint8_t)in.model->lod_count;
        unit.viewCount = 1;
        unit.pLodBlocks = &block;
        unit.pParams = &params;
        gsys::WriteModelLodTables(model_manager, unit);
        table = block.lodTable;
        return true;
    };
    if (SceneInputs::ViewRecord vr; scene.main_view(vr)) {
        const ModelLod* ML = scene.model_lod();
        static gsys::ViewCamera fcam;
        fcam = gsys::ViewCamera{};
        float side_planes[4][4];
        view_side_planes(vr.near, vr.far, vr.aspect, vr.fovy, side_planes);
        std::memcpy(fcam.sidePlanes, side_planes, sizeof fcam.sidePlanes);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++) fcam.view.m[r][c] = vr.view[4 * r + c];
        fcam.nearZ = vr.near;
        fcam.invTanHalfFovy = 1.0f / std::tan(vr.fovy * 0.5f);

        const ViewOccluder* eo = scene.engine_occluder();
        const bool have_eo = eo != nullptr;
        gsys::GridOccluder occ_inf{};
        occ_inf.minDepth = std::numeric_limits<float>::infinity();
        static gsys::ModelView V;
        V = gsys::ModelView{};
        V.viewIndex = 0;
        V.ppCameras[0] = &fcam;
        V.pOccluder = have_eo && !std::getenv("HR_INST_OCC_OFF") ? &eo->occ : &occ_inf;
        gsys::PassMaterialSet c08{};
        gsys::PassMaterialSet m38{};

        agl::utl::ParameterNode gnode{};
        gnode.ownStaticOffset = agl::utl::kOwnParameterValue;
        gnode.ownFovyScale = agl::utl::kOwnParameterValue;
        gnode.ownMaxLevelDistScale = agl::utl::kOwnParameterValue;
        gsys::LodSceneParams gsp{};
        gsp.pModelLodParam = &gnode;
        gsys::SceneLodSettings gs{};
        gs.pParams = &gsp;
        gs.startScale = 1.0f, gs.screenHeight = 1080.0f, gs.screenScale = 1.0f;
        std::fill(gs.kindSizeFactor, gs.kindSizeFactor + 4, 1.0f);
        if (ML) {
            gs.distanceOffset = ML->d84, gs.fovy = ML->d88, gs.distanceLimit = ML->d8c, gs.startScale = ML->d90;
            gs.renderFlags = ML->e20, gs.lodFlags = ML->e30, gs.forcedMaxKinds = (uint8_t)ML->e36;
            gs.screenHeight = ML->s1510, gs.screenScale = ML->s1514;
            std::copy(ML->s1518, ML->s1518 + 4, gs.kindSizeFactor);
            gnode.maxLevelDistScale = ML->max_level_dist_scale, gnode.fovyScale = ML->d88, gnode.staticOffset = 0;
        }
        static const ModelLod::Row kCtorRow{};
        gsys::ModelInfo gq{};
        gsys::LodTable gt{};
        const gsys::LodGlobals lglob{};
        // (the LOD subject: a model unit whose parameters are gq, and an instance resource that is loaded and ready)
        gsys::ModelUnitParams gup{};
        gup.pInfo = &gq;
        static gsys::ModelUnit gunit;
        gunit = gsys::ModelUnit{};
        gunit.pParams = &gup;
        gsys::ResourceLoadState gstate{};
        gstate.state = gsys::ResourceState::Complete;
        gsys::ResourceHandle ghandle{};
        ghandle.pUnit = &gunit;
        ghandle.flags = gsys::ResourceFlag::Tested | gsys::ResourceFlag::HasState;
        ghandle.pState = &gstate;
        const uint8_t gloaded = 1;
        gsys::ResourceOwner gowner{};
        gowner.pLoaded = &gloaded;
        gsys::ResourceSlot gslot{};
        gslot.pOwner = &gowner;
        gslot.pHandle = &ghandle;
        gslot.status = gsys::ResourceSlotReady;
        gsys::LodInstanceResource gres{};
        gres.pSlot = &gslot;
        auto unit_words = [&](const Instance& in) {
            if (!ML || !in.model || !in.model->lod_count) return false;
            const GpuModel::LodWords& U = in.model->lod_words;
            if (U.water_volume) return false;
            const auto row = ML->rows.find(in.model->name);
            const ModelLod::Row& R = row == ML->rows.end() ? kCtorRow : row->second;
            gq = gsys::ModelInfo{};
            gq.raisedStartLod = R.q38, gq.raiseStart = (uint8_t)R.q3c, gq.startCoefficient = in.lod_start_coef, gq.maxLevelScale = in.lod_max_level_scale;
            std::copy(U.max_deviation, U.max_deviation + 15, gq.maxDeviation);
            gq.forcedLod = static_cast<int8_t>(R.q84), gq.kind = (uint8_t)(U.disable_deviation ? 3 : R.kind);
            gq.flags = in.unit_flags | (R.q88_bit5 ? 0x20u : 0) | (U.only_cube_map ? 0x400000u : 0) | (U.ignore_low_res_handheld ? 0x800000u : 0) |
                       (U.ignore_fovy_timeline ? 0x1000000u : 0);
            const int kind = (int8_t)gq.kind;
            const bool screen = kind != 3 && (ML->e20 >> 22 & 1) && !(gq.maxDeviation[0] < 0 || std::isnan(gq.maxDeviation[0]));
            if (screen && !ML->have_screen) return false;
            gt = gsys::LodTable{};
            gt.distance = 0.25f;
            gt.stepScale = 16.0f / 3.0f;
            gt.cascadeCut = 16;
            if (lod_table(in, gup, gt)) {
                lod_tables_[in.model->name] = {gt.distance, gt.stepScale};
            } else if (!screen) {
                return false;
            }
            return true;
        };
        for (uint32_t i = 0; i < instances.size(); i++) {
            const Instance& in = instances[i];
            if (!in.view_cull) continue;
            st.view_tested++;
            const bool ruled = unit_words(in);
            gsys::InstanceViewRecord rec{};
            rec.pLodSource = &rec.lod;
            if (!ruled) rec.flags = 1;
            gsys::ModelInstance I{};
            I.pViewRecords = &rec;
            I.pResource = &gres;
            I.pWorldSphere = in.sphere;
            I.viewMask = in.view_mask;
            I.flags = static_cast<uint16_t>(gsys::ModelInstanceFlag::kHasRecords | (in.draw_bit ? gsys::ModelInstanceFlag::kDraw : 0u));
            gsys::ModelInstance* list[1] = {&I};
            gsys::ModelVisibleList vl{};
            gsys::ModelInstanceSet M{};
            M.ppInstances = list, M.liveEnd = 1, M.viewCount = 1, M.pVisibleLists = &vl;
            gsys::ModelVisibleEntry entry{};
            gsys::ModelLodBlock lod_block{};
            lod_block.lodTable = gt;
            if (!ruled) lod_block.lodTable = gsys::LodTable{}, lod_block.lodTable.cascadeCut = 16;
            gsys::ModelUnit cm{};
            cm.lodCount = (uint8_t)(in.model ? in.model->lod_count : 0);
            cm.pMaterialSet = &m38;
            cm.pLodBlocks = &lod_block;
            cm.pInstanceSet = &M;
            cm.pLodOwner = &gs;
            gsys::ModelViewRecord ctx{};
            ctx.pView = &V;
            ctx.pMaterialSet = &c08;
            ctx.fullMask = 0x21u;
            ctx.minLod = 0;
            gsys::ModelInstanceCullArgs args{};
            args.pModel = &cm;
            args.pRecord = &ctx;
            args.flags = 0xbeu;
            gsys::ModelInstanceCullGlobals cg{};
            cg.pArenaCursor = &entry;
            // (entry 64: the view tests and the LOD, no queries, read-back or cascades)
            gsys::CallModelInstancesView(64u, args, lglob, cg, gsys::QueryGlobals{});
            if (!(in.draw_bit && (in.view_mask & 1))) {
                view_culled[i] = 1, st.view_flag++;
                if (std::getenv("HR_CULL_LOG")) std::fprintf(stderr, "hr icull: %s draw_bit %d mask %#x -> flag\n", in.model ? in.model->name.c_str() : "?", (int)in.draw_bit, in.view_mask);   // (a diagnostic)
                continue;
            }
            view_z[i] = rec.viewDepth;
            if (!(rec.visibilityMask & 1)) view_culled[i] = 2, st.view_culled++;
            static FILE* icull_log = std::getenv("HR_CULL_LOG") ? std::fopen((std::string(std::getenv("HR_CULL_LOG")) + ".inst").c_str(), "w") : nullptr;   // (a diagnostic)
            if (icull_log)
                std::fprintf(icull_log, "hr icull: %s sphere %g %g %g r %g mask %#x w08 %#x z %g -> %s\n", in.model ? in.model->name.c_str() : "?", in.sphere[0], in.sphere[1],
                             in.sphere[2], in.sphere[3], in.view_mask, rec.visibilityMask, rec.viewDepth, view_culled[i] ? "culled" : "kept"),
                    std::fflush(icull_log);
            if (!ruled || !rec.visibilityMask) continue;
            const int n = (int)in.model->lod_count;
            inst_lod[i] = std::min((int)rec.lod, n - 1);
            st.lod_ruled++;
            if (inst_lod[i] > 0) st.lod_above0++;
        }
        const float* R = vr.view;
        static gsys::ModelView cv;
        cv = gsys::ModelView{};
        cv.viewIndex = 0;
        cv.ppCameras[0] = &fcam;
        cv.pOccluder = have_eo ? &eo->occ : nullptr;
        gsys::PassMaterialSet cm38{};
        for (uint32_t i = 0; i < instances.size(); i++) {
            const Instance& in = instances[i];
            if (in.view_cull || in.template_matrices || !in.model) continue;
            float sp[4];
            if (!in.model->placed_sphere(in.world, sp)) continue;
            const float vz = std::fma(R[10], sp[2], std::fma(R[8], sp[0], R[9] * sp[1])) + R[11];
            view_z[i] = vz;
            gsys::ModelViewRecord vrec{};
            vrec.pView = &cv;
            vrec.pMaterialSet = &cm38;
            vrec.mask = 1;
            gsys::TestModelSphereView(vz, vrec, sp, have_eo && in.cull_flags_given ? (in.cull_flags & gsys::ModelCullFlags::kOccluder) : 0u);
            if (!(vrec.mask & 1)) view_culled[i] = 2, st.view_culled++;
            static FILE* cull_log = std::getenv("HR_CULL_LOG") ? std::fopen(std::getenv("HR_CULL_LOG"), "w") : nullptr;   // (a diagnostic)
            if (cull_log)
                std::fprintf(cull_log, "hr cull: %s flags %s%#x sphere %g %g %g r %g z %g -> %s\n", in.model->name.c_str(), in.cull_flags_given ? "" : "(none) ",
                             in.cull_flags, sp[0], sp[1], sp[2], sp[3], vz, view_culled[i] ? "culled" : "kept"), std::fflush(cull_log);
            if (!in.model->lod_count || !unit_words(in)) continue;
            gsys::InstanceViewRecord rec{};
            rec.pLodSource = &rec.lod;
            rec.visibilityMask = 1;
            rec.viewDepth = vz;
            rec.screenSize = vz < 0 ? -(fcam.invTanHalfFovy * sp[3]) / vz : std::numeric_limits<float>::max();
            gsys::LodQuery q{};
            q.pOwner = &gs;
            q.pLodTable = &gt;
            q.lodCount = (int32_t)in.model->lod_count;
            q.pSphere = sp;
            q.pSubject = &gunit;
            gsys::ChooseInstanceLod(rec, q, lglob);
            inst_lod[i] = std::min((int)rec.lod, (int)in.model->lod_count - 1);
            st.lod_ruled++;
            if (inst_lod[i] > 0) st.lod_above0++;
        }
    }
    // (the port's view loop where it ran this frame (cull_port_results: hr/cull_shapes_port.cpp, a model without an
    // instance set): its view 0 record decides the main view (mask bit 0, ViewMask::kView; none: the model left the loop
    // without one) and its LOD (+0x1a) in place of the tests above; the draw and view bits (view_culled 1) stay)
    uint32_t port_selected = 0;
    struct PortShapes {
        std::vector<uint8_t> camera;     // (by shape entry: a bit per queue holding a view 0 record for it)
        std::vector<uint32_t> cascade;   // (by shape entry: its view 0 cascade record's mask; 0: none)
    };
    std::map<uint32_t, PortShapes> port_shapes;
    // (a draw region E2 gave no view 0 camera record: left out of the main view as the near / side planes are)
    // (queues: the bits of the queues the pass reads, PortShapes::camera)
    auto port_shape_culled = [&](const Item& it, uint32_t queues) {
        if (it.inst == kNoInstance || it.d->fixed_rec) return false;
        const auto p = port_shapes.find(it.inst);
        if (p == port_shapes.end()) return false;
        return !(it.d->shape < p->second.camera.size() && (p->second.camera[it.d->shape] & queues));
    };
    // (an instance set's instance (set_driven): its draws are the instanced drawer's on the port (cull_port_set_draws:
    // draw_occlusion_gated_b per render job on the set model's queue records), per hr layer and shape entry: drawn or
    // not, and the LOD it drew (-1: none named; the instance's own). set_lod: kNotSet for any other draw)
    constexpr int kNotSet = -3, kSetNotDrawn = -2;
    std::vector<uint8_t> set_driven(instances.size(), 0);
    std::map<uint32_t, std::map<int, std::map<uint16_t, int>>> set_drawn;
    auto set_lod = [&](const Item& it, int layer) {
        if (it.inst == kNoInstance || it.d->fixed_rec || it.inst >= set_driven.size() || !set_driven[it.inst]) return kNotSet;
        const auto a = set_drawn.find(it.inst);
        if (a == set_drawn.end()) return kSetNotDrawn;
        const auto b = a->second.find(layer);
        if (b == a->second.end()) return kSetNotDrawn;
        const auto c = b->second.find((uint16_t)it.d->shape);
        return c == b->second.end() ? kSetNotDrawn : c->second;
    };
    auto set_item = [&](const Item& it, int lod) {
        Item c = it;
        if (lod >= 0 && instances[it.inst].model && instances[it.inst].model->lod_count) c.lod = std::min(lod, (int)instances[it.inst].model->lod_count - 1);
        return c;
    };
    // (render_job_record per job on the port at the compared present (job_record_port.h): where every job of the hr
    // layer ran its record loop, an item of a unit region E2 ran for is drawn when a job drew it, at the record's LOD,
    // with the job's runs (draw_one), in place of region E2's lists (port_shape_culled) and hr's run choice. Not an
    // instance set's (set_lod: the instanced drawer's) nor an item that drew itself. True: the jobs decide (out null:
    // not drawn))
    uint32_t depth_queues = 0, colour_queues = 0;
    std::array<uint32_t, 5> job_decided{}, job_drawn{}, job_as_lists{};   // (prepass, colour, cascades 0..2; as_lists: the same as
                                                                          // region E2's lists (port_shape_culled; a cascade: its record's bit))
    auto job_draw = [&](const Item& it, int layer, const JobDraw*& out) {
        out = nullptr;
        if (!scene.guest_objects() || it.inst == kNoInstance || it.d->fixed_rec) return false;
        if (it.inst < set_driven.size() && set_driven[it.inst]) return false;
        if (port_shapes.find(it.inst) == port_shapes.end()) return false;
        const JobLayer* L = job_record_port_layer(layer);
        if (!L || !L->covered) return false;
        const int li = layer == SceneInputs::kPassCullDepth ? 0 : layer == SceneInputs::kPassCullColour ? 1 : 2 + layer;
        if (li >= (int)job_decided.size()) return false;
        if (const auto a = L->drawn.find(it.inst); a != L->drawn.end())
            if (const auto b = a->second.find((uint16_t)it.d->shape); b != a->second.end()) {
                if (b->second.self || b->second.delegate_kind >= 0) return false;   // (drawn by itself / draw_shape's delegate: hr's own)
                out = &b->second;
            }
        job_decided[li]++, job_drawn[li] += out != nullptr;
        const auto& ps = port_shapes.find(it.inst)->second;
        const bool listed = li < 2 ? !port_shape_culled(it, li == 0 ? depth_queues : colour_queues)
                                   : it.d->shape < ps.cascade.size() && (ps.cascade[it.d->shape] >> layer & 1);
        job_as_lists[li] += (out != nullptr) == listed;
        return true;
    };
    if (cull_go) {
        for (const auto& [i, r] : cull_port_results()) {
            if (i >= instances.size() || view_culled[i] == 1) continue;
            view_culled[i] = r.record && (r.mask & 1) ? 0 : 2;
            if (r.record && instances[i].model && instances[i].model->lod_count) inst_lod[i] = std::min((int)r.lod, (int)instances[i].model->lod_count - 1);
            port_selected++;
        }
        // (an instance set's instance: the port's instance cull, view 0's record (its LOD, its view depth); the draws are
        // the instanced drawer's (set_driven); checked against the engine's record where handed over (inst_vis0 / inst_lod0))
        uint32_t inst_selected = 0, inst_checked = 0, inst_equal = 0;
        std::map<uint64_t, uint32_t> inst_of_record;
        for (uint32_t i = 0; i < instances.size(); i++) {
            const Instance& in = instances[i];
            if (!in.view_cull || !in.inst_record || view_culled[i] == 1) continue;
            const auto pi = cull_port_instances().find(in.inst_record);
            if (pi == cull_port_instances().end()) continue;
            const PortInstanceResult& r = pi->second;
            view_culled[i] = r.visibility_mask & 1 ? 0 : 2;
            view_z[i] = r.view_depth;
            if (r.set_model != 0xffffffffu) set_driven[i] = 1, view_culled[i] = 0, inst_of_record[in.inst_record] = i;
            if (in.model && in.model->lod_count) inst_lod[i] = r.visibility_mask ? std::min((int)r.lod, (int)in.model->lod_count - 1) : -1;
            inst_selected++;
            if (in.inst_vis_given) {
                inst_checked++;
                const bool same = in.inst_vis0 == r.visibility_mask && in.inst_lod0 == r.lod;
                inst_equal += same;
                if (!same && inst_checked - inst_equal <= 5) {
                    char item[160];
                    std::snprintf(item, sizeof item, "cull instance record (view 0's mask, LOD), instance %u (I %#llx)", i,
                                  (unsigned long long)in.inst_record);
                    const uint32_t a[2] = {r.visibility_mask, r.lod}, e[2] = {in.inst_vis0, in.inst_lod0};
                    port_check(item, cull_go->present, a, sizeof a, e, sizeof e);
                }
            }
        }
        port_selected += inst_selected;
        // (region E2's lists on the port (cull_port_lists): per instance and shape entry h[SI+0x18], whether view 0's
        // depth pass list has a record for it and its cascade records' masks. The pass reads the list of its key
        // (render_pass_desc_init 0x80554440, shadow::pass_queue_index): the ZPrePass (keys 5 / 6) queue 0, or queue 5
        // with h[R+0x54dc] bit 11 of view 0's read-back record; the cascades (keys 1..4) queue 4, cascade k taking
        // the records whose mask has bit k (the key's item mask 1 << k))
        // The colour passes read queue 0 (opaque: every other key) and queue 1 (translucent, e.g. key 8): hr's colour
        // loop draws both lists)
        uint16_t view0_word = 0;
        const bool have_view0_word = cull_port_view0_word(view0_word);
        const uint32_t cascade_queue = gsys::GetPassQueueIndex(1, view0_word);
        depth_queues = 1u << gsys::GetPassQueueIndex(5, view0_word);
        colour_queues = 1u << gsys::GetPassQueueIndex(0x13, view0_word) | 1u << gsys::GetPassQueueIndex(8, view0_word);
        for (const auto& [i, recs] : cull_port_lists()) {
            if (!have_view0_word) break;
            PortShapes& ps = port_shapes[i];
            for (const PortShapeRecord& r : recs) {
                if (r.view != 0 || r.shape == 0xffff) continue;
                if (ps.camera.size() <= r.shape) ps.camera.resize(r.shape + 1u, 0), ps.cascade.resize(r.shape + 1u, 0);
                if (r.queue < 8) ps.camera[r.shape] |= (uint8_t)(1u << r.queue);
                if (r.queue == cascade_queue) ps.cascade[r.shape] |= r.mask;
            }
        }
        // (the instanced drawer's draws by layer: the records of the queues each pass reads, view 0's)
        for (const auto& [sm, draws] : cull_port_set_draws()) {
            if (!have_view0_word) break;
            for (const PortSetDraw& pd : draws) {
                const uint32_t q = 1u << pd.queue;
                const uint32_t queues = pd.layer == SceneInputs::kPassCullDepth ? depth_queues : pd.layer == SceneInputs::kPassCullColour ? colour_queues : 1u << cascade_queue;
                if (pd.view != 0 || !(q & queues)) continue;
                for (const auto& [I, lod] : pd.drawn)
                    if (const auto ix = inst_of_record.find(I); ix != inst_of_record.end()) set_drawn[ix->second][pd.layer][pd.shape] = lod;
            }
        }
        std::fprintf(stderr, "hr port check: cull instance records (view 0's mask, LOD) at present %lld: %u instances by the port, %u checked, %u equal\n",
                     (long long)cull_go->present, inst_selected, inst_checked, inst_equal);
        std::fprintf(stderr, "hr: draw selection at present %lld (%s): %u instances by the port's view loop, %zu others by hr's own tests\n",
                     (long long)cull_go->present, cull_go == scene.guest_objects() ? "the snapshot" : "the registration objects' copy", port_selected,
                     instances.size() - port_selected);
    }
    std::stable_sort(xlu.begin(), xlu.end(), [](const Item& a, const Item& b) { return a.dist > b.dist; });
    st.translucent = (uint32_t)xlu.size();
    st.water = (uint32_t)water.size();
    for (Item& it : water) it.water = true;
    const size_t first_late = items.size();   // (the copy goes before this item: the first water or translucent draw)
    items.insert(items.end(), water.begin(), water.end());
    items.insert(items.end(), xlu.begin(), xlu.end());
    for (Item& it : items)
        if (it.inst != kNoInstance && it.inst < inst_lod.size()) it.lod = inst_lod[it.inst];
    // (the sun's shadow passes before the colour pass: when the scene gives a shadow and the mask program
    // is loaded)
    const SunShadow* sun = scene.sun_shadow();
    const bool shadow = sun && shadow_merge_.vs.object && nld_full_.vs.object && (sun->cascades || shadow_merge_nodyn_.vs.object);
    // (the static depth shadow, with the sun's: its maps made on first use and drawn, in a submission of
    // their own before the frame, whenever the StaticShadow differs from the one they hold)
    const StaticShadow* stat = shadow && shadow_merge_static_.vs.object ? scene.static_shadow() : nullptr;
    std::vector<uint8_t> stat_key;
    if (stat) {
        if (!make_static_maps(error)) return false;
        stat_key.assign((const uint8_t*)stat, (const uint8_t*)stat + sizeof *stat);
    }
    bool static_pass = stat && stat_key != static_drawn_;   // (while recording: draw the maps only)
    // (recorded, then submitted only when every allocation fitted the arena: an overflowed frame is dropped unsubmitted)
    if (sky_ready_)
        if (const SceneInputs::Sky* sk = scene.sky(); sk && sk->volume && sk->volume != sky_vol_src_ && !upload_sky_volume(*sk->volume, error)) return false;
    const uint8_t* sky_rec_map = nullptr;   // (the sky SH words of the frame's gsys_user1 in the arena: read after the frame)
    const uint8_t* cube_rec_map = nullptr;  // (and its cube mean words, +0x80..+0x8c)
    // (the tie mark's replay (set_tie_mark): each foliage colour draw as it was bound, taped while draw_foliage(0) records)
    struct TieDraw {
        VkShaderEXT fs, ms;
        VkCullModeFlags cull;
        VkBool32 test;
        uint32_t hoff;
        uint8_t push[kPushBytes];
    };
    std::vector<TieDraw> tie_tape;
    bool tie_taping = false;
    // (the prepass's draw ids (read_prepass_ids): id_record while the prepass records (each draw's trace number, in
    // draw order), id_pass while it is replayed onto its depth with shaders/draw_id.frag, id_next the replay's draw)
    bool id_record = false, id_pass = false;
    VkImageView id_view = VK_NULL_HANDLE;   // (the replay's id target)
    std::vector<uint32_t> id_seqs;
    size_t id_next = 0, id_misses = 0;
    auto id_draw = [&](VkCommandBuffer cb, const uint8_t* push) {
        if (id_record) id_seqs.push_back(g_trace.seq - 1);
        if (!id_pass) return;
        vkCmdSetDepthWriteEnable(cb, VK_FALSE);
        vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_EQUAL);
        const VkBool32 off = VK_FALSE;
        dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &off);
        const VkShaderStageFlagBits fs = VK_SHADER_STAGE_FRAGMENT_BIT;
        dev.vkCmdBindShadersEXT(cb, 1, &fs, &id_fs_);
        uint8_t pb[256] = {};
        std::memcpy(pb, push, kPushBytes);
        const uint32_t id = id_next < id_seqs.size() ? id_seqs[id_next] + 1 : (id_misses++, 0u);
        id_next++;
        std::memcpy(pb + 252, &id, 4);
        pool_.push(cb, pb, sizeof pb);
    };
    tie_mark_frame_ = false;
    tie_counts_.clear(), tie_colour_.clear();
    if (tie_mark_ && foliage_ && !foliage_->empty() && !make_tie_mark(error)) return false;
    if (g_probe.on && !g_probe.pool) {
        VkQueryPoolCreateInfo pi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        pi.queryType = VK_QUERY_TYPE_OCCLUSION, pi.queryCount = PixelProbe::kMax;
        if (vkCreateQueryPool(dev.device, &pi, nullptr, &g_probe.pool) != VK_SUCCESS) g_probe.pool = VK_NULL_HANDLE;
    }
    g_probe.used = 0, g_probe.rows.clear();
    auto record = [&](VkCommandBuffer cb) {
        if (query_) vkCmdResetQueryPool(cb, query_, 0, 1);
        if (g_probe.pool) vkCmdResetQueryPool(cb, g_probe.pool, 0, PixelProbe::kMax);
        shadow_frame_ = false;
        cascade_frame_ = false;
        fog_chain_ = false;
        fog_pre_frame_ = false;
        static_frame_ = false;
        cube_static_ = !static_pass && stat && static_drawn_ == stat_key;
        targets_fresh_ = false;
        // (depth cleared to the far end of the first draw's compare: 1 for less / lequal, 0 for greater / gequal)
        float clear_depth = 1.0f;
        if (!items.empty()) {
            const VkCompareOp op = items[0].d->depth_op;
            clear_depth = op == VK_COMPARE_OP_GREATER || op == VK_COMPARE_OP_GREATER_OR_EQUAL ? 0.0f : 1.0f;
        }
        clear_depth_ = clear_depth;
        Arena::A zero = arena.alloc(64 * 1024);   // (a constant buffer nothing provides reads zeros)
        // ---- W1: pass_compute_242 0x80664d00 -> view_frustum_cluster_dispatch 0x80295f30, the worker list's first GPU work
        // (layer_decals_static_shadow 0x8006fba0, before the hook +0x50 stage 0 at 0x8006fa50). The header writer f_800759b0
        // and ubo_view_small_block_write's UBO (agl::BuildViewFrustumClusterHeader, WriteViewFrustumClusterUbo) and the
        // dispatch (agl::DispatchViewFrustumCluster) run as libs code, from the game-logic inputs set_cluster took.
        // hr's blocks: ClusterData (cluster_data_, kept), the UBO, the bounding and index records, the temp counter, the
        // occlusion depth (a previous frame's, the engine's bytes) in the arena; one copy each (copies 1, current 0). The
        // port's binds (hr::g_compute_binds) and dispatches become hr's; its barriers compute-to-all memory barriers.
        // Then ClusterData is gsys_view_proj_data and the eod records gsys_env_obj_data for every later draw
        // (draw_material_bind 0x8008fc00 binds [[ctx+0x18]+0x540] / +0x538 there; job_list_build_b 0x80c7df78 stores
        // ClusterData in both [C+0x420] and the pipeline's +0x540)
        // (W1's and the env cube faces' cluster dispatch (N11): agl::DispatchViewFrustumCluster on hr's cluster object
        // (the game-logic fields of the engine's, hr's blocks: one copy each, copies 0, element count 1), the programs hr's
        // with their location words; its program binds, binds, dispatches and barriers become hr's (ClusterBackend).
        // a_ubo: the arena block its header block names (the program reads 64 KB). Returns the dispatches recorded
        auto cluster_word = [](const std::vector<uint8_t>& v, uint32_t a) {
            uint32_t x = 0;
            std::memcpy(&x, v.data() + a, 4);
            return x;
        };
        auto set_cluster_block = [&](agl::UniformBlock& blk, const std::vector<uint8_t>& from, uint32_t at, uint64_t base, uint32_t size) {
            uint64_t written = 0;
            std::memcpy(&written, from.data() + at + 0x30, 8);
            blk.SetSize(size);
            blk.SetElementCount(1);
            blk.SetCopies(0);
            blk.SetBaseAddress(base);
            // (the engine's pool pointer +0x30: only its being set is read here)
            static const agl::detail::MemoryPool guest_pool{};
            blk.SetMemoryPool(written != 0 ? &guest_pool : nullptr);
        };
        auto set_cluster_storage = [&](agl::ShaderStorageBlock& blk, const std::vector<uint8_t>& from, uint32_t at, uint64_t base, uint32_t size) {
            set_cluster_block(blk, from, at, base, size);
            blk.SetAlignment(std::max<uint32_t>(cluster_word(from, at + 0x88), 1u));
        };
        auto dispatch_cluster = [&](agl::ViewFrustumCluster& cluster, const Arena::A& a_ubo, std::string& variations, uint32_t& failed) -> uint32_t {
            // (the programs: variation 0 the clear, its variations 1 and 2 the clusters'; the system table's entry
            // (GetSystemShaderProgram 249) holds variation 0)
            agl::ShaderLocationEntry locations[3][5] = {}, uniform_locations[3] = {};
            agl::ShaderProgram programs[3] = {};
            for (uint32_t v = 0; v < 3; v++) {
                for (uint32_t k = 0; k < 5; k++) locations[v][k].location = cluster_ssbo_words_[v][4 * k];
                uniform_locations[v].location = cluster_ubo_word_[v];
                programs[v].uniformCount = 1;
                programs[v].pUniformLocations = &uniform_locations[v];
                programs[v].storageCount = 5;
                programs[v].pStorageLocations = locations[v];
            }
            agl::ShaderProgramVariations cluster_variations{}, entry_variations{};
            cluster_variations.count = cluster_set_count_ < 2 ? cluster_set_count_ : 2u;
            cluster_variations.pPrograms = &programs[1];
            programs[0].pVariations = &cluster_variations;
            entry_variations.pDefault = &programs[0];
            agl::ShaderProgram entry{};
            entry.pVariations = &entry_variations;
            uint32_t dispatched = 0;
            auto nvn_barrier = [&](uint32_t bits) {
                const hsd::Dep d = hsd::nvn_barrier_dep((int32_t)bits);
                if (d.empty()) return;
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = d.src, mb.srcAccessMask = d.src_access, mb.dstStageMask = d.dst, mb.dstAccessMask = d.dst_access;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.dependencyFlags = d.flags, di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
            };
            auto run_compute = [&](uint32_t v, const ComputeBinding& b, uint32_t gx) {
                variations += " " + std::to_string(v);
                const ComputeProgram* prog = v < 3 ? &cluster_prog_[v] : nullptr;
                const uint32_t grid[3] = {gx, 1u, 1u};
                uint8_t push[kPushBytes] = {};
                if (!prog || !prog->cs.object || !bind_compute(arena, zero.addr, pool_.window_table(), *prog, b, grid, push)) {
                    failed++;
                    return;
                }
                pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                const VkShaderStageFlagBits st = VK_SHADER_STAGE_COMPUTE_BIT;
                dev.vkCmdBindShadersEXT(cb, 1, &st, &prog->cs.object);
                pool_.push(cb, push, kPushBytes);
                vkCmdDispatch(cb, gx, 1u, 1u);
                dispatched++;
            };
            ClusterBackend backend;
            backend.on_program = [&](const agl::ShaderProgram& p) {
                backend.variation = &p >= programs && &p < programs + 3 ? (uint32_t)(&p - programs) : 3u;
                backend.binding = ComputeBinding{};
            };
            backend.on_uniform = [&](uint32_t slot, uint64_t address, uint32_t size) {
                if (address == a_ubo.guest) backend.binding.ubo.push_back({slot, address, size, a_ubo.addr, 64 * 1024});
                else failed++;
            };
            backend.on_storage = [&](uint32_t slot, uint64_t address, uint32_t size) { backend.binding.ssbo.emplace_back(slot, address, size); };
            backend.on_dispatch = [&](uint32_t gx) { run_compute(backend.variation, backend.binding, gx); };
            backend.on_barrier = nvn_barrier;
            agl::JobHolder holder;
            holder.commandBuffer.SetBackend(&backend);
            g_system_programs[agl::SystemShaderProgram::kViewFrustumCluster] = &entry;
            g_program_sink = &backend;
            agl::DispatchViewFrustumCluster(cluster, holder);
            g_program_sink = nullptr;
            g_system_programs[agl::SystemShaderProgram::kViewFrustumCluster] = nullptr;
            return dispatched;
        };
        Arena::A cluster_bounding{};   // (W1's EnvObjBoundingData placement; the env cube faces' clusters bind it when theirs is the same block)
        uint32_t cluster_bounding_size = 0;
        cluster_ran_ = false;
        if (cluster_.valid && cluster_loaded_ && !arena.full) {
            const std::vector<uint8_t>& o = cluster_.object;
            auto w = [&](const std::vector<uint8_t>& v, uint32_t a) { uint32_t x = 0; std::memcpy(&x, v.data() + a, 4); return x; };
            auto fl = [&](uint32_t a) { float x; std::memcpy(&x, o.data() + a, 4); return x; };
            agl::ViewFrustumClusterParams in{};
            in.flags = w(o, 0), in.maxZ = (int32_t)w(o, 0xc), in.sizeX = (int32_t)w(o, 0x10), in.sizeY = (int32_t)w(o, 0x14);
            in.types = o[0x24], in.listStride = w(o, 0x28), in.nearLimit = fl(0x34), in.farLimit = fl(0x38), in.flags3c = w(o, 0x3c);
            in.depthMinMm = w(o, 0x44), in.depthMaxMm = w(o, 0x48), in.projScaleX = fl(0x1b8), in.projScaleY = fl(0x1cc);
            in.nearZ = fl(0x238), in.farZ = fl(0x23c), in.tanHalfFovy = fl(0x24c);
            agl::ViewFrustumClusterHeader h{};
            std::memcpy(&h, o.data() + 0x390, sizeof h);   // (reserved3c, reserved60: not written by the function; the object's)
            uint32_t lanes[16] = {};
            const int32_t types = std::min<int32_t>((int32_t)w(o, 0x5d8), 16);   // (the record holds 16 counters)
            const bool any = agl::GatherViewFrustumClusterCounters(cluster_.counters, types, lanes);
            const int32_t z = agl::BuildViewFrustumClusterHeader(in, any, h);
            nn::util::MatrixRowMajor4x3f view_mtx{};
            std::memcpy(&view_mtx, o.data() + 0x118, sizeof view_mtx);
            agl::ViewFrustumClusterUbo ubo{};
            agl::WriteViewFrustumClusterUbo(h, view_mtx, lanes, o[0x24], ubo);
            // (a check: the engine ran the same on the same inputs before this call: its header and Z)
            std::memcpy(cluster_header_, &h, sizeof h);
            const bool same = std::memcmp(&h, o.data() + 0x390, sizeof h) == 0 && (uint32_t)z == w(o, 0x18);
            std::fprintf(stderr, "hr: cluster: grid %dx%dx%d, %d types, counters %u %u; header %s the engine's\n", in.sizeX, in.sizeY, z, types,
                         cluster_.counters[0], cluster_.counters[1], same ? "equal to" : "DIFFERS from");
            // hr's blocks
            // (the UBO: 0x100 bytes bound; the program indexes c3 (the translator's 64 KB), so the block it reads is 64 KB:
            // the header, then zeros, as a read past the bound range reads (hr's adapter))
            const Arena::A a_ubo = arena.alloc(64 * 1024), a_bd = arena.alloc(std::max<uint32_t>(w(cluster_.bounding_obj, 0x40), 16)),
                           a_ix = arena.alloc(std::max<uint32_t>(w(o, 0x4b8 + 0x40), 16)), a_tmp = arena.alloc(std::max<uint32_t>(w(o, 0x548 + 0x40), 16)),
                           a_occ = arena.alloc(std::max<size_t>(cluster_.occlusion.size(), 16)),
                           a_eod = arena.alloc(0x10 + 0x60ull * std::max<uint32_t>(cluster_.eod_capacity, 1));
            std::memcpy(a_ubo.map, &ubo, sizeof ubo);
            std::memcpy(a_bd.map, cluster_.bounding.data(), std::min<size_t>(cluster_.bounding.size(), w(cluster_.bounding_obj, 0x40)));
            std::memcpy(a_ix.map, cluster_.index.data(), std::min<size_t>(cluster_.index.size(), w(o, 0x4b8 + 0x40)));
            std::memcpy(a_occ.map, cluster_.occlusion.data(), cluster_.occlusion.size());
            std::memcpy(a_eod.map, cluster_.eod.data(), std::min<size_t>(cluster_.eod.size(), 0x10 + 0x60ull * std::max<uint32_t>(cluster_.eod_capacity, 1)));
            // (a new buffer's zeros, once: the engine zeroes ClusterData's first X·Y·Z·types·2 words once at setup
            // (model_scene_create -> job_list_build_b 0x80c7df08 -> f_80c58d70: memset of the current copy, then flush); the
            // element region past them is never initialised there, zeros here (hr's rule). The barrier: hr's, the fill
            // before the dispatches)
            if (cluster_fresh_) {
                vkCmdFillBuffer(cb, cluster_data_.buffer, 0, VK_WHOLE_SIZE, 0), cluster_fresh_ = false;
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
            }
            const uint32_t cd_size = w(cluster_.cluster_data, 0x40);
            // (the dispatch: dispatch_cluster on hr's cluster object)
            auto cluster = std::make_unique<agl::ViewFrustumCluster>();
            cluster->flags = in.flags;
            cluster->sizeX = (uint32_t)in.sizeX;
            cluster->sizeY = (uint32_t)in.sizeY;
            cluster->sizeZ = (uint32_t)z;
            set_cluster_block(cluster->headerBlock, o, 0x430, a_ubo.guest, w(o, 0x430 + 0x40));
            set_cluster_storage(cluster->indexBlock, o, 0x4b8, a_ix.guest, w(o, 0x4b8 + 0x40));
            set_cluster_storage(cluster->tempBlock, o, 0x548, a_tmp.guest, w(o, 0x548 + 0x40));
            agl::ShaderStorageBlock cluster_data, bounding;
            set_cluster_storage(cluster_data, cluster_.cluster_data, 0, cluster_data_guest_, cd_size);
            set_cluster_storage(bounding, cluster_.bounding_obj, 0, a_bd.guest, w(cluster_.bounding_obj, 0x40));
            cluster->pClusterData = &cluster_data;
            cluster->pBoundingData = &bounding;
            std::unique_ptr<agl::DepthBufferEx> occlusion;
            if (!cluster_.occlusion.empty()) {
                occlusion = std::make_unique<agl::DepthBufferEx>();
                occlusion->currentSlot = 0;
                agl::ShaderStorageBlock& od = occlusion->occlusionData[0];
                od.SetSize((uint32_t)cluster_.occlusion.size()), od.SetElementCount(1), od.SetCopies(0), od.SetAlignment(0x100);
                od.SetBaseAddress(a_occ.guest);
                cluster->pOcclusion = occlusion.get();
            }
            uint32_t failed = 0;
            std::string variations;
            const uint32_t dispatched = dispatch_cluster(*cluster, a_ubo, variations, failed);
            std::fprintf(stderr, "hr: cluster: programs%s, %u dispatches recorded, %u not\n", variations.c_str(), dispatched, failed);
            if (dispatched && !arena.full) {
                StageBinding::Storage& vpd = storage["gsys_view_proj_data"];
                vpd.bytes.assign(cd_size, 0), vpd.guest = cluster_data_guest_, vpd.placed = true;
                StageBinding::Storage& eod = storage["gsys_env_obj_data"];
                eod.bytes.assign(0x10 + 0x60ull * std::max<uint32_t>(cluster_.eod_capacity, 1), 0), eod.guest = a_eod.guest, eod.placed = true;
                cluster_ran_ = true;
                cluster_bounding = a_bd, cluster_bounding_size = cluster_word(cluster_.bounding_obj, 0x40);
            }
        }
        // ---- W3 / W4: the small passes on libs code (hr/pass_draw_sink.h). W3: agl::DepthBufferEx::DrawOcclusionDepth
        // (pass_occlusion_depth 0x802ad740, from pass_vegetation_compute 0x802915d8) on hr's depth buffer object, its
        // callback the query set's agl::OcclusionQueryContext::DrawQueries (f_80684a10 -> f_80684a40 -> f_80684b20); W4:
        // gsys::CameraAlphaRenderer::Draw (f_80291fc0) on hr's renderer object. The objects: the game-logic fields of the
        // captured ones (set_occlusion / set_camera_alpha), their blocks the captured current copies in the arena (one
        // copy each). PassDraws takes the NVN binds, draws, counters and barriers (the command buffer's backend), the
        // program binds (g_program_sink) and the declared engine calls (g_draw_sink) and records them as hr's
        constexpr uint64_t kReportBase = 0x7e0000000000ull;
        struct PassDraws final : nn::gfx::CommandBufferBackend, ProgramSink, DrawSink {
            Renderer& r;
            VkCommandBuffer cb;
            Device& dev;
            Arena& arena;
            VkDeviceAddress zero;
            struct Region {
                uint64_t guest;
                size_t size;
                Arena::A a;
            };
            std::vector<Region> regions;
            std::map<const agl::ShaderProgram*, const Program*> graphics;
            std::map<const agl::ShaderProgram*, const ComputeProgram*> computes;
            const Program* prog = nullptr;
            const ComputeProgram* cprog = nullptr;
            const agl::ShaderProgram* active = nullptr;
            // (each program's sampler entries' location words: BindTextureSampler's index is the entry, its location
            // word's fragment byte the slot)
            std::map<const agl::ShaderProgram*, std::vector<uint32_t>> samplers;
            std::map<uint32_t, std::pair<uint64_t, uint64_t>> at[2][2];   // ([vertex / fragment][uniform / storage] slot: address, size)
            ComputeBinding cbind;
            std::vector<std::pair<uint32_t, uint32_t>> fs_tex;
            struct Texture {
                agl::TextureData data;
                const char* name;
                Image* image;
                VkImageView view;
                bool depth;
                int32_t pool_id;
            };
            std::vector<std::unique_ptr<Texture>> textures;
            const PrimLayout* layout = nullptr;
            agl::DrawState st;
            agl::ViewportBounds vp{};
            bool rendering = false, colour_bound = false;
            uint32_t tw = 0, th = 0;
            // (the occlusion queries: hr's pool; ReportCounter's address names the query (report_base + (index << 16) +
            // the slot's offset))
            VkQueryPool queries = VK_NULL_HANDLE;
            uint32_t* query_n = nullptr;
            std::vector<int64_t>* query_of = nullptr;
            int64_t open = -1;
            std::function<void(const agl::OcclusionDepthCallbackArg&)> on_callback;
            uint32_t viewport_mode_ = 0, barrier_flags_ = 0;
            uint32_t draws = 0, failed = 0, dispatched = 0, barriers = 0, skipped_barriers = 0, unknown = 0;

            PassDraws(Renderer& r, VkCommandBuffer cb, Device& dev, Arena& arena, VkDeviceAddress zero) : r(r), cb(cb), dev(dev), arena(arena), zero(zero) {}

            Arena::A place(const std::vector<uint8_t>& b, size_t min = 0) {
                Arena::A a = arena.alloc(std::max<size_t>({b.size(), min, 16}));
                if (!arena.full) std::memcpy(a.map, b.data(), b.size()), regions.push_back({a.guest, std::max(b.size(), min), a});
                return a;
            }
            const Region* find_region(uint64_t a) const {
                for (const Region& g : regions)
                    if (a >= g.guest && a < g.guest + std::max<size_t>(g.size, 1)) return &g;
                return nullptr;
            }
            Texture* texture(const agl::TextureData* p) {
                for (auto& t : textures)
                    if (&t->data == p) return t.get();
                return nullptr;
            }
            void add_texture(const char* name, Image* image, VkImageView view, bool depth, int32_t pool_id) {
                textures.push_back(std::unique_ptr<Texture>(new Texture{agl::TextureData{}, name, image, view, depth, pool_id}));
            }

            // ---- ProgramSink ----
            void activate(const agl::ShaderProgram& p) override {
                const auto g = graphics.find(&p);
                const auto c = computes.find(&p);
                prog = g != graphics.end() ? g->second : nullptr;
                active = &p;
                cprog = c != computes.end() ? c->second : nullptr;
                if (!prog && !cprog) unknown++;
                for (auto& s : at)
                    for (auto& m : s) m.clear();
                cbind = ComputeBinding{};
            }
            // ---- the backend (NVN stages: 0 vertex, 1 fragment, 5 compute) ----
            void BindUniformBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override {
                if (stage == 5) {
                    if (const Region* g = find_region(address)) cbind.ubo.push_back({(uint32_t)slot, address, (uint32_t)size, g->a.addr + (address - g->guest), 4096});
                    else failed++;
                } else if (stage <= 1) {
                    at[stage][0][(uint32_t)slot] = {address, size};
                }
            }
            void BindStorageBuffer(void*, u32 stage, s32 slot, u64 address, usize size) override {
                if (stage == 5) cbind.ssbo.emplace_back((uint32_t)slot, address, (uint32_t)size);
                else if (stage <= 1) at[stage][1][(uint32_t)slot] = {address, size};
            }
            void DispatchCompute(void*, s32 x, s32 y, s32 z) override {
                const uint32_t grid[3] = {(uint32_t)x, (uint32_t)y, (uint32_t)z};
                uint8_t push[kPushBytes] = {};
                if (!cprog || !cprog->cs.object || !bind_compute(arena, zero, r.pool_.window_table(), *cprog, cbind, grid, push)) {
                    failed++;
                    return;
                }
                r.pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                dev.vkCmdBindShadersEXT(cb, 1, &stage, &cprog->cs.object);
                r.pool_.push(cb, push, kPushBytes);
                vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
                dispatched++;
                // (hr's: the dispatch's writes before what follows reads them)
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
                mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
            }
            void Barrier(void*, u32 bits) override {
                // (inside a render pass hr has no barrier to give: the queries' ordering barrier is the pass's end)
                if (rendering) return void(skipped_barriers++);
                const hsd::Dep d = hsd::nvn_barrier_dep((int32_t)bits);
                barriers++;
                if (d.empty()) return;
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = d.src, mb.srcAccessMask = d.src_access, mb.dstStageMask = d.dst, mb.dstAccessMask = d.dst_access;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.dependencyFlags = d.flags, di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
            }
            void ResetCounter(void*) override {
                if (!queries || !query_n || *query_n >= 0x200 || open >= 0) return;
                open = (*query_n)++;
                vkCmdBeginQuery(cb, queries, (uint32_t)open, VK_QUERY_CONTROL_PRECISE_BIT);
            }
            void ReportCounter(void*, u64 address) override {
                if (open < 0) return;
                vkCmdEndQuery(cb, queries, (uint32_t)open);
                const uint64_t index = (address - kReportBase) >> 16;
                if (query_of && index < query_of->size()) (*query_of)[index] = open;
                open = -1;
            }
            void BindBlendState(void*, const nn::gfx::BlendTargetState*) override {}
            void BindChannelMaskState(void*, const void*) override {}
            void BindColorState(void*, const void*) override {}
            void SetBlendColor(void*, const f32*) override {}
            void BindDepthStencilState(void*, const void*) override {}
            void SetStencilValueMask(void*, u32, u32) override {}
            void SetStencilMask(void*, u32, u32) override {}
            void SetStencilRef(void*, u32, u32) override {}
            void SetDepthBounds(void*, bool, f32, f32) override {}
            void BindPolygonState(void*, const void*) override {}
            void SetPolygonOffsetClamp(void*, f32, f32, f32) override {}
            void BindMultisampleState(void*, const void*) override {}
            void SetSampleMask(void*, u32) override {}
            void SetDepthClamp(void*, bool) override {}
            void SetRasterizerDiscard(void*, bool) override {}
            void SetConservativeRasterEnable(void*, bool) override {}
            void BindProgram(void*, const void*, u32) override {}
            void BindVertexAttribState(void*, s32, const void*) override {}
            void BindVertexStreamState(void*, s32, const void*) override {}
            void BindVertexBuffer(void*, s32, u64, usize) override {}
            u64 GetTextureHandle(void*, u32, u32) override { return 0; }
            void BindTexture(void*, u32, s32, u64) override {}
            void DrawElementsInstanced(void*, u32, u32, u64, s32, s32, s32, s32) override {}
            // ---- DrawSink ----
            agl::TextureData* alloc_texture(const agl::DynamicTextureDesc& desc) override {
                for (auto& t : textures)
                    if (desc.pName && std::strcmp(desc.pName, t->name) == 0 && t->image && t->image->width == desc.width && t->image->height == desc.height)
                        return &t->data;
                unknown++;
                return nullptr;
            }
            void free_texture(agl::TextureData*) override {}
            void texture_info(const agl::TextureData* p, uint16_t& w, uint16_t& h, int32_t& id) override {
                for (size_t i = 0; i < textures.size(); i++)
                    if (&textures[i]->data == p) w = (uint16_t)textures[i]->image->width, h = (uint16_t)textures[i]->image->height, id = (int32_t)i;
            }
            int32_t viewport_mode() override { return (int32_t)viewport_mode_; }
            uint32_t graphics_barrier_flags() override { return barrier_flags_; }
            void apply_viewport() {
                const float vw = vp.x1 - vp.x0, vh = vp.y1 - vp.y0;
                const VkViewport v{vp.x0, vp.y0 + vh, vw, -vh, vp.depthNear, vp.depthFar};
                const VkRect2D sc{{(int32_t)vp.x0, (int32_t)vp.y0}, {(uint32_t)std::max(vw, 0.0f), (uint32_t)std::max(vh, 0.0f)}};
                vkCmdSetViewportWithCount(cb, 1, &v);
                vkCmdSetScissorWithCount(cb, 1, &sc);
            }
            void viewport(const agl::Viewport& v, const agl::RenderBuffer&) override {
                vp = v.bounds;
                if (rendering) apply_viewport();
            }
            Texture* target(const agl::RenderTarget* t) {
                return t && t->GetTextureId() >= 0 && (size_t)t->GetTextureId() < textures.size() ? textures[(size_t)t->GetTextureId()].get() : nullptr;
            }
            void begin(const agl::RenderBuffer& rb, uint32_t clear, const agl::RenderBufferClearValues* values) {
                if (rendering) end_rendering(cb), rendering = false;
                Texture* c = target(rb.GetRenderTargetColor(0));
                Texture* d = target(rb.GetRenderTargetDepth());
                if (!c && !d) return void(failed++);
                VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                VkRenderingInfo li{VK_STRUCTURE_TYPE_RENDERING_INFO};
                Image* size_of = c ? c->image : d->image;
                tw = size_of->width, th = size_of->height;
                li.renderArea = {{0, 0}, {tw, th}};
                li.layerCount = 1;
                if (c) {
                    ca.imageView = c->view, ca.imageLayout = VK_IMAGE_LAYOUT_GENERAL, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    ca.loadOp = (clear & agl::RenderBufferClearFlag::kColor0) && values ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
                    if (values)
                        for (int k = 0; k < 4; k++) ca.clearValue.color.float32[k] = values->colors[0][k];
                    li.colorAttachmentCount = 1, li.pColorAttachments = &ca;
                }
                if (d) {
                    da.imageView = d->view, da.imageLayout = VK_IMAGE_LAYOUT_GENERAL, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    da.loadOp = (clear & agl::RenderBufferClearFlag::kDepth) && values ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
                    if (values) da.clearValue.depthStencil = {values->depth, values->stencil};
                    li.pDepthAttachment = &da;
                }
                begin_rendering(cb, &li);
                rendering = true, colour_bound = c != nullptr;
                r.pool_.bind(cb);
                fixed_state(cb, dev, tw, th);
                apply_viewport();
            }
            void setup(const agl::RenderBuffer& rb, uint32_t clear, const agl::RenderBufferClearValues& values) override { begin(rb, clear, &values); }
            void push(const agl::RenderBuffer&, const char*) override {}
            void bind(const agl::RenderBuffer& rb) override { begin(rb, 0, nullptr); }
            void end(const agl::RenderBuffer&) override {
                if (rendering) end_rendering(cb), rendering = false;
            }
            void state(const agl::DrawState& s) override { st = s; }
            void vertex_array(const agl::VertexArray& a, bool, bool buffers) override {
                const auto it = r.prim_layout_.find(&a);
                if (it == r.prim_layout_.end()) layout = nullptr, unknown++;
                else if (buffers || !layout) layout = &it->second;
            }
            void texture_sampler(int32_t slot, const agl::TextureData* p) override {
                Texture* t = texture(p);
                if (!t || t->pool_id < 0) return void(failed++);
                const auto it = samplers.find(active);
                if (it == samplers.end() || it->second.empty()) return void(failed++);
                const uint32_t word = it->second[(size_t)slot < it->second.size() ? (size_t)slot : 0];
                const agl::DecodedShaderLocation loc = agl::DecodeShaderLocation(word);
                if (word == 0xffffffffu || !loc.valid || loc.fragmentSlot < 0) return;   // (the program does not sample it)
                fs_tex.emplace_back((uint32_t)loc.fragmentSlot, Pool::handle(t->pool_id, (uint32_t)r.nearest_sampler_));
            }
            void occlusion_callback(const agl::OcclusionDepthCallbackArg& arg) override {
                if (on_callback) on_callback(arg);
            }
            const agl::PrimitiveShapeMeshes& primitive_meshes() override { return *r.prim_meshes_; }
            const agl::PrimitiveShapeVertexArrays& primitive_vertex_arrays() override { return *r.prim_arrays_; }
            void draw(const agl::IndexStream& s, uint32_t first, uint32_t instances) override {
                const auto mesh = r.prim_index_.find(&s);
                if (!rendering || !prog || !layout || mesh == r.prim_index_.end() || !instances) return void(failed++);
                StageBinding sb[2];
                std::map<uint32_t, StageBinding::Storage> ssbo[2];
                for (int k = 0; k < 2; k++) {
                    for (const auto& [slot, rg] : at[k][0])
                        if (const Region* g = find_region(rg.first)) {
                            const size_t off = rg.first - g->guest, n = std::min<size_t>(rg.second, g->size - off);
                            sb[k].blocks.push_back({slot + 3, std::vector<uint8_t>(g->a.map + off, g->a.map + off + n)});
                        }
                    for (const auto& [slot, rg] : at[k][1]) {
                        StageBinding::Storage& sto = ssbo[k][slot];
                        sto.bytes.assign(rg.second, 0), sto.guest = rg.first, sto.placed = true;
                        sb[k].storage.push_back({slot, &sto});
                    }
                }
                sb[1].textures = fs_tex;
                uint8_t push[kPushBytes] = {};
                bind_banks(arena, zero, r.pool_.window_table(), *prog, sb, push);
                if (arena.full) return void(failed++);
                // (the draw state: depth test / write, the NVN depth function (1 never .. 8 always), the faces culled
                // (nvn::Face), the first target's channels, the depth clamp)
                static const VkCompareOp kCompare[9] = {VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_NEVER, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL,
                                                        VK_COMPARE_OP_LESS_OR_EQUAL, VK_COMPARE_OP_GREATER, VK_COMPARE_OP_NOT_EQUAL,
                                                        VK_COMPARE_OP_GREATER_OR_EQUAL, VK_COMPARE_OP_ALWAYS};
                vkCmdSetDepthTestEnable(cb, st.depthTest ? VK_TRUE : VK_FALSE);
                vkCmdSetDepthWriteEnable(cb, st.depthWrite ? VK_TRUE : VK_FALSE);
                vkCmdSetDepthCompareOp(cb, kCompare[st.depthFunc < 9 ? st.depthFunc : 0]);
                vkCmdSetCullMode(cb, (VkCullModeFlags)(st.cullMode == 1 ? VK_CULL_MODE_FRONT_BIT : st.cullMode == 2 ? VK_CULL_MODE_BACK_BIT : st.cullMode == 3 ? VK_CULL_MODE_FRONT_AND_BACK : VK_CULL_MODE_NONE));
                vkCmdSetFrontFace(cb, VK_FRONT_FACE_COUNTER_CLOCKWISE);
                if (dev.caps.depth_clamp) dev.vkCmdSetDepthClampEnableEXT(cb, st.depthClamp ? VK_TRUE : VK_FALSE);
                if (colour_bound) {
                    const VkColorComponentFlags wm = st.colorMask & 0xfu;
                    dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &wm);
                    // (draw_state_blend 0x802a2fc0: flags bit t blends target t with its six bytes at +0x28 + 6t: the
                    // colour / alpha source functions (+0, +1), destination functions (+2, +3), equations (+4, +5), NVN's)
                    const VkBool32 blend = (st.flags & 1u) ? VK_TRUE : VK_FALSE;
                    const VkColorBlendEquationEXT eq{vfx_port_blend_factor(st.blend[0].srcColor), vfx_port_blend_factor(st.blend[0].dstColor), vfx_port_blend_op(st.blend[0].colorEquation),
                                                     vfx_port_blend_factor(st.blend[0].srcAlpha), vfx_port_blend_factor(st.blend[0].dstAlpha), vfx_port_blend_op(st.blend[0].alphaEquation)};
                    dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &blend);
                    dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
                }
                vkCmdSetPrimitiveTopology(cb, mesh->second.lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                VertexFetch fetch[16];
                for (uint32_t k = 0; k < layout->count; k++) {
                    VertexFetch& f = fetch[k];
                    f.present = nvn_plain_fetch(layout->attr[k][0], f.format, f.code);
                    f.binding = 0, f.offset = layout->attr[k][1], f.stride = layout->attr[k][2], f.data_off = layout->vb;
                }
                vertex_input_and_program(cb, dev, *prog, fetch, r.prim_geo_.buffer, r.arena_.buffer, zero - r.arena_.address, push);
                r.pool_.push(cb, push, kPushBytes);
                vkCmdBindIndexBuffer(cb, r.prim_geo_.buffer, mesh->second.offset, VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cb, mesh->second.count, instances, 0, 0, first);
                draws++;
            }
        };
        // (an engine block's object as its uobj record holds it: the member size +0x40, the element count +0x48, a
        // storage block's alignment +0x88; hr's: one copy, at base)
        auto uobj_size = [](const OcclusionRecUobj& u) {
            uint32_t sz = 0;
            std::memcpy(&sz, u.bytes + 0x40, 4);
            return sz;
        };
        auto set_block = [&](agl::UniformBlock& blk, const OcclusionRecUobj& u, uint64_t base) {
            uint16_t n = 0;
            std::memcpy(&n, u.bytes + 0x48, 2);
            blk.SetSize(uobj_size(u));
            blk.SetElementCount(n ? n : uint16_t{1});
            blk.SetCopies(0);
            blk.SetBaseAddress(base);
        };
        auto set_storage = [&](agl::ShaderStorageBlock& blk, const OcclusionRecUobj& u, uint64_t base) {
            set_block(blk, u, base);
            uint32_t align = 0;
            std::memcpy(&align, u.bytes + 0x88, 4);
            blk.SetAlignment(std::max<uint32_t>(align, 1u));
        };
        // (a program object of hr's: its uniform and storage location words)
        struct HostProgram {
            agl::ShaderLocationEntry uniforms[4] = {}, storages[4] = {};
            agl::ShaderProgram program{};
            void set(std::initializer_list<uint32_t> u, std::initializer_list<uint32_t> s) {
                uint32_t i = 0;
                for (uint32_t w : u) uniforms[i++].location = w;
                program.uniformCount = i;
                program.pUniformLocations = uniforms;
                i = 0;
                for (uint32_t w : s) storages[i++].location = w;
                program.storageCount = i;
                program.pStorageLocations = storages;
            }
        };
        const VkDeviceAddress zero_addr = zero.addr;

        // ---- W3 ----
        occ_ran_ = false;
        if (occ_.valid && occ_loaded_ && prim_loaded_ && occ_depth_view_ && !arena.full) {
            const OcclusionRecHead& hd = occ_.head;
            PassDraws pd(*this, cb, dev, arena, zero_addr);
            const Arena::A a_view = pd.place(occ_.view), a_work = pd.place(occ_.work), a_slot = pd.place(occ_.slot), a_obj = pd.place(occ_.objects),
                           a_vb = pd.place(occ_.view_block);
            // (the depth buffer: the flags (+0xd, +0x10), the slots (+0x13, +0x14), the grid, the blocks)
            auto dbx = std::make_unique<agl::DepthBufferEx>();
            dbx->flags0d = hd.head[0xd];
            std::memcpy(&dbx->flags10, hd.head + 0x10, 2);
            dbx->currentSlot = hd.head[0x13] & 1u;
            dbx->previousSlot = hd.head[0x14] & 1u;
            dbx->gridX = hd.grid_x;
            dbx->gridY = hd.grid_y;
            set_block(dbx->viewBlock, hd.view, a_view.guest);
            set_storage(dbx->workBlock, hd.work, a_work.guest);
            set_storage(dbx->occlusionData[dbx->previousSlot], hd.slot, a_slot.guest);
            // (the query set: its flags, point size, queries (the record's report slot words, mesh level, view mask; their
            // reports at hr's addresses), the objects block and the view the depth pass is for)
            const uint32_t nq = (uint32_t)occ_.queries.size();
            std::vector<agl::OcclusionQuery> qs(nq);
            std::vector<agl::OcclusionQuery*> qptrs(nq);
            std::vector<std::vector<u8>> issued(nq);
            constexpr uint64_t kQueryTestDefault = 0x8356b630ull, kQueryProgramDefault = 0x80684990ull, kQueryDrawDefault = 0x8356b640ull;
            uint32_t non_default = 0;
            for (uint32_t i = 0; i < nq; i++) {
                const OcclusionRecQuery& q = occ_.queries[i];
                agl::OcclusionQuery& o = qs[i];
                o.slotsPerRow = q.c;
                o.row = q.f;
                o.meshKind = q.kind;
                o.nearViews = q.mask;
                issued[i].assign((size_t)q.c * q.f + 1, 0);
                o.flagCount = (u32)issued[i].size(), o.pSlotFlags = issued[i].data();
                const uint64_t report = kReportBase + ((uint64_t)i << 16);
                std::memcpy(o.reportBuffer.storage, &report, sizeof report);
                non_default += q.test != kQueryTestDefault || q.program != kQueryProgramDefault || q.draw != kQueryDrawDefault;
                qptrs[i] = &o;
            }
            agl::OcclusionQuerySet set{};
            set.flags = hd.q_flags;
            set.queries.setBuffer((s32)nq, qptrs.data());
            set.queries.mPtrNum = (s32)nq;
            set_block(set.objectsBlock, hd.objects, a_obj.guest);
            std::vector<agl::OcclusionQueryView> qviews(std::max<uint32_t>(hd.q_views, (uint32_t)hd.q_view + 1));
            set_block(qviews[hd.q_view].block, hd.view_block, a_vb.guest);
            set.views.setBuffer((s32)qviews.size(), qviews.data());
            set.pointSize = hd.point_size;
            agl::OcclusionQueryContext context{};
            context.pQuerySet = hd.have_queries ? &set : nullptr;
            agl::OcclusionDepthView depth_view{};
            depth_view.index = hd.q_view;
            pd.on_callback = [&](const agl::OcclusionDepthCallbackArg& arg) { context.DrawQueries(*arg.pHolder, depth_view, arg.hasColorTarget); };
            // (the programs: 242's variation 0; 134's set, its variation 2 the one hr translated (pPrograms[1]))
            HostProgram p242, p134[3];
            p242.set({occ_uniform_[0]}, {occ_storage_[0], occ_storage_[4]});
            for (HostProgram& p : p134) p.set({occq_uniform_[0], occq_uniform_[4], occq_uniform_[8], occq_uniform_[12]}, {});
            agl::ShaderProgramVariations v242{}, v134{};
            v242.pDefault = &p242.program;
            agl::ShaderProgram e242{}, e134{}, programs134[3] = {p134[0].program, p134[1].program, p134[2].program};
            e242.pVariations = &v242;
            v134.pDefault = &programs134[0];
            v134.count = occq_set_count_;
            v134.pPrograms = programs134;
            e134.pVariations = &v134;
            pd.graphics[&p242.program] = &occ_prog_;
            pd.graphics[&programs134[1]] = &occq_prog_;
            pd.add_texture("agl::utl::DepthBufferEx::OcclusionDepthBuffer", &occ_depth_, occ_depth_view_, true, -1);
            pd.viewport_mode_ = (uint32_t)hd.viewport_mode;
            pd.queries = occ_queries_;
            pd.query_n = &occ_query_n_;
            pd.query_of = &occ_query_of_;
            occ_query_of_.assign(nq, -1);
            occ_query_n_ = 0;
            if (occ_queries_) vkCmdResetQueryPool(cb, occ_queries_, 0, 0x200);
            barrier(cb, occ_depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
            if (!arena.full) {
                agl::JobHolder holder;
                holder.commandBuffer.SetBackend(&pd);
                g_system_programs[agl::SystemShaderProgram::kOcclusionDepth] = &e242;
                g_system_programs[agl::SystemShaderProgram::kOcclusionQuery] = &e134;
                g_program_sink = &pd;
                g_draw_sink = &pd;
                agl::OcclusionDepthCallback callback;
                dbx->DrawOcclusionDepth(holder, callback, nullptr);
                g_draw_sink = nullptr;
                g_program_sink = nullptr;
                g_system_programs[agl::SystemShaderProgram::kOcclusionDepth] = nullptr;
                g_system_programs[agl::SystemShaderProgram::kOcclusionQuery] = nullptr;
                if (pd.rendering) end_rendering(cb), pd.rendering = false;
            }
            barrier(cb, occ_depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
            std::fprintf(stderr,
                         "hr: occlusion: target %ux%u, %u draws (%u not, %u unknown objects), %u queries, status %02x, barriers %u (%u in the pass), %u queries "
                         "with non-default calls (run as the defaults)\n",
                         occ_depth_.width, occ_depth_.height, pd.draws, pd.failed, pd.unknown, occ_query_n_, context.status, pd.barriers, pd.skipped_barriers,
                         non_default);
            occ_ran_ = pd.draws > 0;
        }
        // ---- W4 ----
        ca_ran_ = ca_drew_ = false;
        if (ca_.valid && ca_loaded_ && prim_loaded_ && ca_colour_view_ && !arena.full) {
            const CameraAlphaRecHead& hd = ca_.head;
            const size_t nitems = ca_.items.size();
            PassDraws pd(*this, cb, dev, arena, zero_addr);
            const Arena::A a_view = pd.place(ca_.view), a_res = pd.place(ca_.results, 0x2000);
            // (the renderer: its flags, the view (its block, the targets' size) at the captured index, the depth items then
            // the colour items (mode, shape, block), the result block)
            auto renderer = std::make_unique<gsys::CameraAlphaRenderer>();
            renderer->flags = hd.flags;
            std::vector<gsys::CameraAlphaView> views(std::max<uint32_t>(hd.views, hd.view + 1));
            gsys::CameraAlphaView& view = views[hd.view];
            set_block(view.block, hd.view_block, a_view.guest);
            view.width = hd.width;
            view.height = hd.height;
            renderer->views.setBuffer((s32)views.size(), views.data());
            std::vector<gsys::CameraAlphaItem> items(nitems);
            std::vector<gsys::CameraAlphaItem*> depth_items, colour_items;
            uint32_t odd_shapes = 0;
            for (size_t i = 0; i < nitems; i++) {
                gsys::CameraAlphaItem& it = items[i];
                it.mode = ca_.items[i].mode;
                it.shape = ca_.items[i].shape;
                set_block(it.block, ca_.items[i].block, pd.place(ca_.item_blocks[i]).guest);
                odd_shapes += it.shape == 1 || it.shape == 2;
                (i < hd.depth_count ? depth_items : colour_items).push_back(&it);
            }
            renderer->depthItems.setBuffer((s32)depth_items.size(), depth_items.data());
            renderer->depthItems.mPtrNum = (s32)depth_items.size();
            renderer->colorItems.setBuffer((s32)colour_items.size(), colour_items.data());
            renderer->colorItems.mPtrNum = (s32)colour_items.size();
            set_storage(renderer->results, hd.results, a_res.guest);
            // (the programs: the draw program's variations 0 (pDefault, the depth items) and 1 (pPrograms[0], the colour
            // items); the compute's variation 0)
            HostProgram pdraw[2], pcs;
            for (int v = 0; v < 2; v++) pdraw[v].set({ca_uniform_[v][0], ca_uniform_[v][4]}, {ca_storage_[v][0]});
            pcs.set({ca_cs_uniform_[0]}, {ca_cs_storage_[0]});
            agl::ShaderProgramVariations vdraw{}, vcs{};
            vdraw.pDefault = &pdraw[0].program;
            vdraw.count = ca_set_count_;
            vdraw.pPrograms = &pdraw[1].program;
            vcs.pDefault = &pcs.program;
            agl::ShaderProgram edraw{}, ecs{};
            edraw.pVariations = &vdraw;
            ecs.pVariations = &vcs;
            renderer->pDrawProgram = &edraw;
            renderer->pComputeProgram = &ecs;
            pd.graphics[&pdraw[0].program] = &ca_prog_[0];
            pd.graphics[&pdraw[1].program] = &ca_prog_[1];
            pd.samplers[&pdraw[0].program] = {ca_sampler_[0]};
            pd.samplers[&pdraw[1].program] = {ca_sampler_[1]};
            pd.computes[&pcs.program] = &ca_cs_;
            pd.add_texture("Color", &ca_colour_, ca_colour_view_, false, ca_colour_id_);
            pd.add_texture("Depth", &ca_depth_, ca_depth_view_, true, -1);
            pd.viewport_mode_ = (uint32_t)hd.viewport_mode;
            pd.barrier_flags_ = hd.barrier_flags;
            for (const Image* im : {&ca_colour_, &ca_depth_})
                barrier(cb, im->image, im == &ca_depth_ ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT);
            if (!arena.full) {
                agl::JobHolder holder;
                holder.commandBuffer.SetBackend(&pd);
                g_program_sink = &pd;
                g_draw_sink = &pd;
                renderer->Draw(holder, hd.view);
                g_draw_sink = nullptr;
                g_program_sink = nullptr;
                if (pd.rendering) end_rendering(cb), pd.rendering = false;
            }
            // (the result block's words after the frame: copied out)
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
            const VkBufferCopy bc{a_res.addr - arena_.address, 0, 0x2000};
            vkCmdCopyBuffer(cb, arena_.buffer, ca_results_buf_.buffer, 1, &bc);
            std::fprintf(stderr,
                         "hr: camera alpha: view %u %ux%u, flags %#x, %u depth / %u colour items (%u of shapes 1, 2: not drawn), %u dispatched, %u draws (%u not, "
                         "%u unknown objects), %u barriers\n",
                         hd.view, hd.width, hd.height, hd.flags, hd.depth_count, hd.colour_count, odd_shapes, pd.dispatched, pd.draws, pd.failed, pd.unknown,
                         pd.barriers);
            ca_ran_ = pd.dispatched > 0;
            ca_drew_ = pd.draws > 0;
        }
        FrameContext fc{t_.width, t_.height, frame_};   // (a cube face's draws: 128^2 while it is drawn)
        // (a noise generator's texture, drawn once after load (noise_gen_holder_render on the first pass_vegetation_compute):
        // noise_render_common 0x80653a60 per slice z = 0..63, a 64x64 viewport, blend off, agl's fullscreen triangle, into
        // rt's layers, then copied into dst (3D, GENERAL; the game renders into the 3D texture's layers directly). FS c3
        // ProceduralNoiseCommon (0x24 bytes): the coord scale (scale, scale, scale) (gen+0x238..+0x240), +0xc (z + 0.5) / 64,
        // the coord offset (0, 0, 0), +0x1c / +0x20 0; c4 the generator's own parameter block. false: the arena is full)
        auto noise_draw = [&](Program& prog, Image& rt, VkImageView* views, VkImage dst, float scale, const std::vector<uint8_t>& c4,
                              VkPipelineStageFlags2 readers) -> bool {
            barrier(cb, rt.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            bool drawn = true;
            for (uint32_t z = 0; z < 64 && drawn; z++) {
                std::vector<uint8_t> c3(0x24, 0);
                const float w[4] = {scale, scale, scale, (z + 0.5f) / 64};
                std::memcpy(c3.data(), w, sizeof w);
                StageBinding sb[2];
                sb[1].blocks = {{3, c3}, {4, c4}};
                uint8_t push[kPushBytes] = {};
                bind_banks(arena, zero.addr, pool_.window_table(), prog, sb, push);
                if (arena.full) {
                    drawn = false;
                    break;
                }
                VkRenderingAttachmentInfo na{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                na.imageView = views[z], na.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                na.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, na.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                VkRenderingInfo ni{VK_STRUCTURE_TYPE_RENDERING_INFO};
                ni.renderArea = {{0, 0}, {64, 64}};
                ni.layerCount = 1, ni.colorAttachmentCount = 1, ni.pColorAttachments = &na;
                begin_rendering(cb, &ni);
                pool_.bind(cb);
                fixed_state(cb, dev, 64, 64);
                VertexFetch tf[16];
                tri_fetch(tf);
                // (aTexCoord at location 1: the triangle's uv, halves 6-7 of each vertex)
                tf[1].present = true, tf[1].binding = 0, tf[1].offset = 12, tf[1].stride = 16, tf[1].format = VK_FORMAT_R16G16_UINT;
                tf[1].code = (uint8_t)(sp::VERTEX_CONVERT_HALF | 1 << 4 | 1 << 6);
                vertex_input_and_program(cb, dev, prog, tf, tri_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdDraw(cb, 3, 1, 0, 0);
                end_rendering(cb);
            }
            if (drawn) {
                barrier(cb, rt.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT);
                barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT);
                VkImageCopy nc{};
                nc.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 64};
                nc.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
                nc.extent = {64, 64, 64};
                vkCmdCopyImage(cb, rt.image, VK_IMAGE_LAYOUT_GENERAL, dst, VK_IMAGE_LAYOUT_GENERAL, 1, &nc);
                barrier(cb, dst, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, readers, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
            return drawn;
        };
        // (noise generator 1 (cellular), system slot 25: c4 CellularNoiseParam, word 0 f[gen+0x288] = 1.0 (the constructor's);
        // the coord scale 3 (texdata_noise_generators)). STOPGAP(noise-bc4): kept as R8; the game's copy is BC4 (image 581))
        if (cell_noise_ready_ && !cell_noise_drawn_ && tri_.buffer && !arena.full) {
            std::vector<uint8_t> c4(16, 0);
            const float one = 1.0f;
            std::memcpy(c4.data(), &one, 4);
            if (noise_draw(cell_noise_prog_, cell_noise_rt_, cell_noise_rt_view_, cell_noise_.image, 3, c4, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT))
                cell_noise_drawn_ = true;
        }
        // (one draw: its blocks, textures and storage through the program's location tables, recorded. layer >= 0: a
        // cascade's draw, whose c3 holds that cascade's light view and projection in m0; record: into the
        // draw dump. false: the arena is full (the draw is not recorded))
        // (the foliage's storage buffers by name: the draws' own, in Foliage::fixed (not the scene's))
        std::vector<std::map<std::string, StageBinding::Storage>> fol_storage, fol_storage_cascade;   // (per kind; the cascades' when the kind has its own list)
        bool fol_ran = false;   // (this frame's foliage compute and task steps recorded: its draws may be drawn)
        // (ZOO_INDIRECT_LOG, a hang check: each foliage indirect read's 16 bytes copied out just before the read, with the
        // limits the read must keep (the device's group counts), for indirect_report after the frame. Off: nothing recorded)
        static const bool ind_log = std::getenv("ZOO_INDIRECT_LOG") != nullptr;
        if (ind_log && !indirect_log_.buffer)
            dev.make_buffer(16ull * kIndirectLogEntries, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, indirect_log_, true);
        indirect_reads_.clear();
        auto log_indirect = [&](VkBuffer src, VkDeviceSize off, const std::string& what, uint32_t lx, uint32_t ly, uint32_t lz) {
            if (!ind_log || !indirect_log_.buffer || indirect_reads_.size() >= kIndirectLogEntries) return;
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
            const VkBufferCopy c{off, 16ull * indirect_reads_.size(), 16};
            vkCmdCopyBuffer(cb, src, indirect_log_.buffer, 1, &c);
            mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = 0;   // (the copy's read before any later write)
            mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.dstAccessMask = 0;
            vkCmdPipelineBarrier2(cb, &di);
            indirect_reads_.push_back({what, {lx, ly, lz}});
        };
        // (the main cull view's occluder for the shape items' run lists, hr/submesh_runs.h)
        // (the terrain of a layer with a selection (SceneInputs::terrain_selection's inputs): the port's selection
        // and record mask (terrain_stage_run: libs tera::GroundSelect, tera::ViewMaskBuild), the engine's their check
        // values; libs tera_GroundDraw's patches per TeraTerrain shape in the model's order (the Deformable
        // and cascade gates, tera_shape_gate), the seams included, drawn in place of hr's tiles (Draw::fixed_rec))
        using TileKey = std::tuple<long, long, long>;
        std::map<int, std::set<TileKey>> terrain_sel;
        // (per layer: the record patches' draws (TerrainTiles::make: the shape's program for the layer's pass slot, the
        // record's tile textures, the port's gsys_user1 block), in the model's shape order, drawn in place of hr's tiles)
        std::map<int, std::vector<Draw>> terrain_patches;
        std::map<int, std::vector<size_t>> terrain_patch_shape;   // (per layer, per patch: its TeraTerrain shape, file order)
        std::map<int, std::vector<uint64_t>> terrain_patch_scene;   // (per layer, per patch: its stage's tera scene (guest))
        const Item* terrain_item = nullptr;
        for (const Item& it : items)
            if (it.d->fixed_rec && it.m->terrain) {
                terrain_item = &it;
                break;
            }
        for (const int layer : {SceneInputs::kPassCullDepth, SceneInputs::kPassCullColour, 0, 1, 2, SceneInputs::kPassCullCube}) {
            const std::vector<SceneInputs::TerrainSelection>* sels = scene.terrain_selection(layer);
            if (!sels) continue;
            // (each terrain stage drawn in the layer, in stage slot order)
            for (const SceneInputs::TerrainSelection& stage_sel : *sels) {
            const SceneInputs::TerrainSelection* sel = &stage_sel;
            TerrainStage stage;
            std::string terr_err;
            std::set<TileKey>& keys = terrain_sel[layer];
            // (hr's stage (hr/terrain_port.h terrain_stage_run, N7): libs tera::GroundSelect on the stage's handed-over
            // select inputs and tera::ViewMaskBuild on its records with the mask call's inputs drive the draws; the engine's
            // records, seams, post block and mask are compared through hr::port_check. Inputs not handed over: the
            // engine's part drawn, logged)
            SceneInputs::TerrainSelection port_sel;
            {
                const std::string what = "layer " + std::to_string(layer) + " stage " + std::to_string(&stage_sel - sels->data());
                std::string tlog;
                const bool ok = terrain_stage_run(stage_sel, scene.engine_occluder(), what, port_sel, tlog);
                std::fprintf(stderr, "hr: terrain %s: %s\n", what.c_str(), tlog.c_str());
                if (!ok) continue;
                sel = &port_sel;
            }
            if (!stage.build(*sel, terr_err)) {
                std::fprintf(stderr, "hr: layer %d: %s\n", layer, terr_err.c_str());
                continue;
            }
            TerrainTiles* tt = terrain_item ? terrain_item->m->terrain.get() : nullptr;
            if (!tt) {
                std::fprintf(stderr, "hr: terrain layer %d: no terrain model with its shapes\n", layer);
                terrain_sel.erase(layer);
                continue;
            }
            // (the pass slot: the prepass ZPREPASS, the colour pass MATERIAL, the env cube face CUBEMAP, the cascades
            // DEPTHSHADOW)
            const TerrainTiles::Slot slot = layer == SceneInputs::kPassCullDepth    ? TerrainTiles::kSlotZPrepass
                                            : layer == SceneInputs::kPassCullColour ? TerrainTiles::kSlotMaterial
                                            : layer == SceneInputs::kPassCullCube   ? TerrainTiles::kSlotCubemap
                                                                                    : TerrainTiles::kSlotDepthShadow;
            std::vector<Draw>& pd = terrain_patches[layer];
            std::map<std::string, int> skipped, drawn_by;
            uint32_t null_extras = 0;   // (patches x extras nodes that are null)
            if (!sel->pass_drawn) {   // (the game's terrain draw did not run in this pass this frame: nothing drawn)
                std::fprintf(stderr, "hr: terrain layer %d: the pass drew no terrain this frame\n", layer);
                continue;
            }
            for (size_t si = 0; si < tt->shapes.size(); si++) {
                const std::string name = "__" + tt->shapes[si].name;
                for (const TerrainPatch& p : stage.draws(name.c_str()).patches) {
                    const uint8_t* r = sel->records[p.record].bytes;
                    float c[2], sz;
                    std::memcpy(c, r + 8, 8), std::memcpy(&sz, r + 0x10, 4);
                    keys.insert({std::lround((c[0] - sz / 2) * 1000), std::lround((c[1] - sz / 2) * 1000), std::lround(sz * 1000)});
                    // (a seam: its block from the seam buffer, the textures of its record's square)
                    const std::vector<uint8_t>& rb = p.seam ? stage.seam_blocks() : stage.record_blocks();
                    if ((size_t)p.block_offset + p.block_size > rb.size()) {
                        skipped[tt->shapes[si].name + " block past the blocks"]++;
                        continue;
                    }
                    Draw d;
                    std::string why;
                    const std::vector<uint8_t> u1(rb.begin() + p.block_offset, rb.begin() + p.block_offset + p.block_size);
                    // (the levels of the record's texture entry's nodes, the main one and extras[0..4]: per kind its node)
                    const std::array<int, 6> lv = stage.entry_levels(p.record);
                    for (int j = 1; j < 6; j++) null_extras += lv[j] < 0;
                    const auto& si_ = stage_sel.select_in;   // (the stage's TeraScene root square, world)
                    const float root[3] = {si_.world_scale * si_.root_x + si_.offset_x, si_.world_scale * si_.root_z + si_.offset_z,
                                           si_.given ? si_.world_scale * si_.root_size : 0.0f};
                    if (!tt->make(si, slot, p.mesh, c[0] - sz / 2, c[1] - sz / 2, sz, lv.data(), stage_sel.scene_path, root, u1, d, why,
                                  si_.given ? &si_.offset_y : nullptr)) {
                        skipped[tt->shapes[si].name + ": " + why]++;
                        continue;
                    }
                    d.base_instance = (uint32_t)p.base_instance;
                    pd.push_back(std::move(d));
                    terrain_patch_shape[layer].push_back(si), terrain_patch_scene[layer].push_back(stage_sel.scene_guest);
                    drawn_by[tt->shapes[si].name + (p.seam ? " seam m" + std::to_string(p.mesh) : " m" + std::to_string(p.mesh))]++;
                }
            }
            std::string sk;
            for (const auto& [w, n] : skipped) sk += "; " + std::to_string(n) + " " + w;
            std::string by;
            for (const auto& [w, n] : drawn_by) by += " " + w + " " + std::to_string(n) + ";";
            std::fprintf(stderr, "hr: terrain layer %d: %zu record patches drawn (%s)%s; %u null extras nodes\n", layer, pd.size(), by.c_str(), sk.c_str(), null_extras);
            }
        }
        std::map<const Draw*, TileKey> tile_keys;
        // (-1: the layer has no selection, or not a terrain tile; 0: a tile the selection does not draw; 1: one it draws)
        auto terrain_pick = [&](const Item& it, int layer) {
            if (!it.d->fixed_rec) return -1;
            const auto sel = terrain_sel.find(layer);
            if (sel == terrain_sel.end()) return -1;
            auto k = tile_keys.find(it.d);
            if (k == tile_keys.end()) {
                const size_t a = it.d->label.find(" (");
                float x0 = 0, z0 = 0, sz = 0;
                if (a != std::string::npos) std::sscanf(it.d->label.c_str() + a, " (%f, %f) %f", &x0, &z0, &sz);
                k = tile_keys.emplace(it.d, TileKey{std::lround(x0 * 1000), std::lround(z0 * 1000), std::lround(sz * 1000)}).first;
            }
            return sel->second.count(k->second) ? 1 : 0;
        };
        const ViewOccluder* view_occ = scene.engine_occluder();
        auto draw_one = [&](const Item& it, const Draw& d, int layer, bool record) {
            // (a shape at an instance LOD at or past its own LOD count draws nothing: draw_occlusion_gated_b's drawers
            // test lod < b[SR+0x69c] (0x800959cc). A meshlet shape draws its decoded LOD (Draw::lods): the game issues
            // the same DrawMeshTasks at every LOD, its task stage reading the LOD from the instance's LOD-nibble word)
            if (it.lod > 0 && it.lod >= (int)d.lod_count) return true;
            const GpuModel* m = it.m;
            DrawContext ctx;
            const bool placed = it.inst != kNoInstance;
            if (placed && instances[it.inst].is_hidden(d.shape)) return true;
            ctx.instance = placed ? it.inst : 0, ctx.label = &d.label, ctx.material = d.material_index;
            // (the shape's material in the file: BlankScene::material writes c5 from it, hr/port/material_block.h)
            if (const auto& rm = m->res().models; !rm.empty() && d.material_index < rm[0].materials.size())
                ctx.res_material = &rm[0].materials[d.material_index];
            // (and the shape in the file: BlankScene::block writes c4 through hr/port/shape_block.h with it)
            if (const auto& rm = m->res().models; !rm.empty() && d.shape < rm[0].shapes.size()) ctx.res_shape = &rm[0].shapes[d.shape];
            ctx.model = &m->name, ctx.shape = d.shape, ctx.palette = !placed || palettes[it.inst].empty() ? &m->palette : &palettes[it.inst];
            if (const auto ub = placed ? cull_port_unit_blocks().find(it.inst) : cull_port_unit_blocks().end(); ub != cull_port_unit_blocks().end()) {
                // (cull_cpu_shapes region G on the port: the unit's c4 world words and its skeleton palette for the frame)
                if (const auto us = ub->second.shapes.find((uint16_t)d.shape); us != ub->second.shapes.end())
                    ctx.unit_block = us->second.block.data(), ctx.unit_staging = us->second.staging;
                if (!ub->second.palette.empty()) ctx.palette = &ub->second.palette;
                if (const auto um = ub->second.materials.find((uint16_t)d.material_index); um != ub->second.materials.end())
                    ctx.unit_material = &um->second;
            }
            if (placed && 12 * (d.shape + 1) <= instances[it.inst].shape_world.size()) {
                // (a posed instance: the shape's world from its handover, already less the world offset)
                const Instance& pin = instances[it.inst];
                std::memcpy(ctx.world, pin.shape_world.data() + 12 * d.shape, sizeof ctx.world);
                std::memcpy(ctx.world_offset, pin.world_offset, sizeof ctx.world_offset);
                ctx.shape_seed = pin.shape_seed;
            } else if (!placed || identity34(instances[it.inst].world)) std::memcpy(ctx.world, d.world, sizeof ctx.world);
            else instance_world(instances[it.inst], d.world, ctx);
            DrawRecord* rec = nullptr;
            if (g_trace.tsv) g_trace_what = m->name.substr(m->name.rfind('.') + 1) + ":" + d.label;
            if (dump && record) {
                rec = &dump->emplace_back();
                rec->model = m->name, rec->label = d.label, rec->instance = it.inst, rec->program = d.program;
                rec->vs_key = d.prog->mesh ? d.prog->ms.key : d.prog->vs.key, rec->fs_key = d.prog->fs.key, rec->translucent = d.translucent;
                rec->lod = it.lod >= 0 && it.lod < (int)d.lods.size() ? it.lod : -1;
                rec->index_count = rec->lod >= 0 ? d.lods[rec->lod].index_count : d.index_count;
                std::memcpy(rec->world, ctx.world, sizeof ctx.world);
                char sb[160];
                std::snprintf(sb, sizeof sb, "cull %u depth test %d write %d op %u blend %u %u/%u/%u", (unsigned)d.cull, d.depth_test, d.depth_write,
                              (unsigned)d.depth_op, (unsigned)d.blend, (unsigned)d.blend_eq.srcColorBlendFactor, (unsigned)d.blend_eq.dstColorBlendFactor,
                              (unsigned)d.blend_eq.colorBlendOp);
                rec->state = sb;
            }
            const Program& p = *d.prog;
            // (what each stage reads, through the program's location tables: a column a stage (vertex, fragment; a mesh
            // program's fragment, task, mesh))
            const int ns = p.mesh ? (int)std::min<size_t>(d.model->columns.size(), 3) : 2;
            StageBinding sb[3];
            for (int s = 0; s < ns; s++) {
                for (size_t j = 0; j < d.info.storage.size(); j++) {   // (storage buffer at location L: c0's table entry L)
                    const int32_t L = d.info.storage[j][s];
                    if (L < 0) continue;
                    const std::string& name = d.model->storage_buffers.at(j);
                    // (a meshlet shape's task and mesh stages: gsys_meshlets, the shape's whole blob (the meshlet mesh
                    // record's buffer [mrec+8], size w[[mrec+0x10]], offset 0; f_802a03f0 from draw_material_bind 0x80094100))
                    if (name == "gsys_meshlets" && d.meshlet && ctx.res_shape) {
                        const Shape& rs = *ctx.res_shape;
                        auto [bit, fresh] = storage.try_emplace("gsys_meshlets " + std::to_string((uintptr_t)m) + " " + std::to_string(d.shape));
                        const std::vector<uint8_t>& fb = m->res().bytes();
                        if (fresh && rs.meshlet_off <= fb.size() && rs.meshlet_size <= fb.size() - rs.meshlet_off)
                            bit->second.bytes.assign(fb.begin() + (ptrdiff_t)rs.meshlet_off, fb.begin() + (ptrdiff_t)(rs.meshlet_off + rs.meshlet_size));
                        if (bit->second.bytes.empty()) return true;   // (no blob: not drawn)
                        if (rec) rec->storage.emplace_back(s, name + " L" + std::to_string(L) + " (the shape's blob)");
                        sb[s].storage.emplace_back((uint32_t)L, &bit->second);
                        continue;
                    }
                    if (it.fol >= 0 && it.fol < (int)fol_storage.size()) {
                        auto& fs = layer >= 0 && layer < SunShadow::kCascades && foliage_->kinds[it.fol]->cascade_buf >= 0 ? fol_storage_cascade : fol_storage;
                        const auto f = fs[it.fol].find(name);
                        if (f != fs[it.fol].end()) {
                            if (rec) rec->storage.emplace_back(s, name + " L" + std::to_string(L) + " (foliage)");
                            sb[s].storage.emplace_back((uint32_t)L, &f->second);
                            continue;
                        }
                    }
                    auto [sit, fresh] = storage.try_emplace(name);
                    if (fresh) {
                        sit->second.bytes.assign(scene.storage_size(name), 0);
                        scene.storage(name, sit->second.bytes);
                    }
                    if (rec) rec->storage.emplace_back(s, name + " L" + std::to_string(L));
                    sb[s].storage.emplace_back((uint32_t)L, &sit->second);
                }
                for (size_t j = 0; j < d.info.samplers.size(); j++) {   // (sampler at location L: c2 + 0x20 + 8L)
                    const int32_t L = d.info.samplers[j][s];
                    if (L < 0) continue;
                    int id = d.sampler_image[j];
                    if (placed && id >= 0 && j < d.sampler_slot.size() && d.sampler_slot[j] >= 0)
                        if (const auto t = instances[it.inst].textures.find({d.material_index, (uint32_t)d.sampler_slot[j]}); t != instances[it.inst].textures.end())
                            id = t->second;
                    uint32_t sys = 0;
                    const bool real = id < 0 && d.sampler_neutral[j] == 0 && scene.system_handle(d.model->samplers[j], sys);
                    if (id < 0)
                        id = neutral_id_[(int)(d.sampler_neutral[j] == 0  ? scene.system_texture(d.model->samplers[j])
                                               : d.sampler_neutral[j] > 0 ? (Neutral)(d.sampler_neutral[j] - 1)
                                                                          : Neutral::White)];
                    const std::string& sname = d.model->samplers[j];
                    // (the renderer's own system images: the half-size colour, user5's black, and in a frame with the sun's
                    // shadow its mask and cascades)
                    const bool sys_own = !real && d.sampler_image[j] < 0 && d.sampler_neutral[j] == 0;
                    // (a cube face's draws: the cube context's own system-texture table, refreshed from mgr+0x1148 + 8i
                    // where that is non-null (env_cube_frame_setup 0x8035d804..0x8035d8a0). Which entries are non-null is
                    // runtime state; the HF capture's cube draws (verify_hf_batch, eb93ed44 / e6f97987) bind the static
                    // depth shadow's coarse map (#447, sampler 399) and White2D (#11) for gsys_gbuffer_albedo and both
                    // projections. The coarse map is bound whether or not the static shadow runs: in HF (gate off,
                    // STOPGAP(static-shadow-gate)) nothing writes it and every texel is 0 (cube_tex447), Depth0 here)
                    const bool system_slot = d.sampler_image[j] < 0 && d.sampler_neutral[j] == 0;
                    const bool cube_white = cube_face_ && system_slot && (sname == "gsys_gbuffer_albedo" || sname == "gsys_projection0" || sname == "gsys_projection1");
                    const bool cube_static = cube_face_ && system_slot && sname == "gsys_static_depth_shadow";
                    const bool real_sys = real && !cube_white && !cube_static;
                    const int own = cube_white                                                       ? neutral_id_[(int)Neutral::White]
                                    : cube_static                                                    ? (cube_static_ ? static_coarse_id_ : neutral_id_[(int)Neutral::Depth0])
                                    : !sys_own                                                       ? -1
                                    : sname == "gsys_color_buffer"                                   ? half_id_
                                    // (system slot 11: the fog pre-pass's AfterWater target (the HF capture's water draw: #4205,
                                    // 960x540 RGBA16F, (0, 0, 0, 1) but for 840 texels) once this frame's pre-pass ran; else black)
                                    : sname == "gsys_user5" ? (fog_pre_frame_ ? fog_pre_id_[1] : neutral_id_[(int)Neutral::BlackOpaque])
                                    : sky_frame_ && sname == "gsys_user0"   // (sysbind_system's "SkyInscatter": the main set's LUT, pass_sky_lut)
                                        ? sky_lut_id_
                                    : cube_frame_ && sname == "gsys_cube_map"   // (the probe cube, pass_env_cubemap 0x8025fee0's copy)
                                        ? cube_probe_id_
                                    : shadow_frame_ && sname == "gsys_shadow_prepass"        ? mask_id_
                                    : cascade_frame_ && sname == "gsys_depth_shadow_cascade" ? cascade_id_
                                    : static_frame_ && sname == "gsys_static_depth_shadow"  ? static_coarse_id_
                                    // (B341 / B342, pass_scene_pipeline 0x80663064-0x8066308c: system slot 9 (+0x68) =
                                    // water obj+0x198, the merge target when pass_closest_surface ran this frame, else the dummy)
                                    : water_frame_ && sname == "gsys_gbuffer_albedo"        ? water_id_[kWaterMerge]
                                    // (system slot 20: the full linear depth of pass_linear_depth_grid (the HF water draw's
                                    // id4889, 1920x1080 R32F) once the chain ran this frame)
                                    : nld_frame_ && sname == "gsys_normalized_linear_depth" ? nld_id_
                                    // (system slots 11 / 2 / 27 = fog +0x7b0 / +0x8a8 / +0x9a0, the volumes the
                                    // composite reads (set A), once this frame's froxel chain (f_802b22a0) ran. Slot 28
                                    // (user4, fog +0xb90) has no Model-stage reader in the translator's table)
                                    : fog_chain_ && sname == "gsys_gbuffer_emission"          ? fog_vol_id_[kVolAddA]
                                    : fog_chain_ && sname == "gsys_depth_shadow_half"         ? fog_vol_id_[kVolMulA]
                                    : fog_chain_ && sname == "gsys_user3"                     ? fog_vol_id_[kVolShadowA]
                                    // (system slot 25: noise generator 1's texture (cellular) once drawn)
                                    : cell_noise_drawn_ && sname == "gsys_user1"              ? cell_noise_id_
                                                                                             : -1;
                    const uint32_t own_sampler = own == cascade_id_ || own == static_coarse_id_ || cube_static ? (uint32_t)shadow_sampler_
                                                 : own == cube_probe_id_                          ? (uint32_t)cube_sampler_
                                                 : own == cell_noise_id_                          ? (uint32_t)wrap_sampler_
                                                                                                  : (uint32_t)clamp_sampler_;
                    sb[s].textures.emplace_back((uint32_t)L, real_sys ? sys : own >= 0 ? Pool::handle(own, own_sampler)
                                                                      : Pool::handle(id, d.sampler_image[j] >= 0 ? (uint32_t)d.sampler_id[j] : 0));
                    if (rec) {
                        static const char* const kNeutralName[] = {"White", "Black", "FlatNormal", "Depth1", "BlackOpaque", "Gray", "WaterVolume", "Depth0"};
                        std::string desc = d.sampler_image[j] >= 0 ? d.sampler_desc[j]
                                           : real_sys ? std::string("system captured")
                                           : own >= 0 ? std::string("system ") + (cube_white ? "White (the cube context's)"
                                                                                  : own == half_id_ ? "half-size colour"
                                                                                  : own == mask_id_ ? "shadow mask"
                                                                                  : own == cascade_id_ ? "shadow cascades"
                                                                                  : own == static_coarse_id_ ? "static depth shadow"
                                                                                  : own == cube_probe_id_ ? "probe cube"
                                                                                  : own == water_id_[kWaterMerge] ? "water-volume merge"
                                                                                  : own == nld_id_ ? "linear depth"
                                                                                  : own == fog_vol_id_[kVolAddA] ? "fog in-scatter (set A)"
                                                                                  : own == fog_vol_id_[kVolMulA] ? "fog extinction (set A)"
                                                                                  : own == fog_vol_id_[kVolShadowA] ? "fog shadow (set A)"
                                                                                  : own == cell_noise_id_ ? "cellular noise"
                                                                                                       : "BlackOpaque")
                                           : d.sampler_neutral[j] == 0
                                               ? std::string("system ") + kNeutralName[(int)scene.system_texture(d.model->samplers[j])]
                                               : std::string("neutral ") + kNeutralName[d.sampler_neutral[j] > 0 ? d.sampler_neutral[j] - 1 : 0];
                        rec->textures.push_back({s, (uint32_t)L, d.model->samplers[j], desc});
                    }
                }
                for (size_t j = 0; j < d.info.blocks.size(); j++) {   // (uniform block at location L: c(3 + L))
                    const int32_t L = d.info.blocks[j][s];
                    if (L < 0) continue;
                    const UniformBlock& blk = d.model->blocks.at(j);
                    std::vector<uint8_t> bytes;
                    const auto own = std::find_if(d.own_blocks.begin(), d.own_blocks.end(), [&](const auto& o) { return o.first == blk.name; });
                    if (own != d.own_blocks.end()) {
                        bytes = own->second;   // (Draw::own_blocks: the terrain's user0 / user1, the foliage's blocks)
                        // (a foliage cascade draw binds UboCtx copy cascade + 1 (Foliage::kCtxCopyWord))
                        if (it.fol >= 0 && layer >= 0 && layer < SunShadow::kCascades && bytes.size() >= Foliage::kCtxCopyWord + 4)
                            for (const Foliage::Bind& b : foliage_->kinds[it.fol]->blocks)
                                if (b.src == Foliage::Src::Ctx && b.name == blk.name) {
                                    const uint32_t copy = (uint32_t)layer + 1;
                                    std::memcpy(bytes.data() + Foliage::kCtxCopyWord, &copy, 4);
                                }
                    } else if (blk.name == "gsys_material") bytes = d.material, scene.material(blk, ctx, bytes);
                    else if (blk.size) {
                        bytes.assign(scene.block_size(blk), 0);
                        scene.block(blk, fc, ctx, bytes);
                        cluster_m21(blk.name, bytes);
                        // (shape param 6 = {slot, 0, 0, 0}: the instance's probe-light slot, above)
                        if (blk.name == "gsys_shape" && it.inst != kNoInstance && probe_slot[it.inst] && bytes.size() >= layout::shape::extra + 0x70) {
                            const uint32_t p6[4] = {probe_slot[it.inst], 0, 0, 0};
                            std::memcpy(bytes.data() + layout::shape::extra + 0x60, p6, sizeof p6);
                        }
                        if (layer >= 0 && blk.name == "gsys_context") {
                            if (layer < SunShadow::kCascades) cascade_context(*sun, layer, bytes);
                            else if (layer >= kLocalLayer) local_context((*scene.local_shadow_draws())[layer - kLocalLayer], bytes);
                            else static_context(*stat, bytes);
                        }
                    }
                    if (rec) rec->blocks.push_back({s, 3 + (uint32_t)L, blk.name, bytes});
                    sb[s].blocks.emplace_back(3 + (uint32_t)L, std::move(bytes));
                }
            }
            uint8_t push[kPushBytes] = {};
            if (p.mesh && it.fol < 0 && p.task && d.meshlet) {
                // (a meshlet shape's taskmesh draw (model_meshlet_taskmesh_override): one direct DrawMeshTasks an instance,
                // (max over its LODs of the meshlet count + 31) >> 5 task workgroups. The task stage runs as Eden's
                // fallback compute (translate_mesh_program) outside the rendering, which is suspended around it; its
                // header is made here as task_prep.comp makes it on the GPU for an indirect draw)
                const Shape& rs = *ctx.res_shape;
                const std::vector<uint8_t>& fb = m->res().bytes();
                uint32_t most = 0, prev = 0;
                const uint32_t nl = std::min<uint32_t>(16, std::max<uint32_t>(1, rs.lod_count));
                if (rs.meshlet_off + 0x14 + 4 * nl > fb.size()) return true;
                for (uint32_t l = 0; l < nl; l++) {   // (the blob's cumulative meshlet ends per LOD, u32[16] at +0x14)
                    uint32_t e;
                    std::memcpy(&e, fb.data() + rs.meshlet_off + 0x14 + 4 * l, 4);
                    most = std::max(most, e - std::min(e, prev)), prev = e;
                }
                const uint32_t x = std::min((most + 31) >> 5, dev.caps.max_compute_groups_x);
                if (rec) rec->index_count = x, rec->lod = -1;
                if (!x) return true;
                int ct = -1, cm = -1, cf = -1;
                for (int s = 0; s < ns; s++) (d.model->columns[s] == 6 ? ct : d.model->columns[s] == 7 ? cm : cf) = s;
                if (ct < 0 || cm < 0 || cf < 0) return true;
                const uint32_t map_words = x * p.task_threads, pay_words = x * p.task_payload_words;
                Arena::A h = arena.alloc(64 + 4 * (size_t)(map_words + pay_words));
                if (arena.full) return false;
                uint32_t hw[16] = {0, 1, 1, 0};
                const VkDeviceAddress map = h.addr + 64, pay = map + 4 * (VkDeviceAddress)map_words;
                hw[4] = (uint32_t)map, hw[5] = (uint32_t)(map >> 32), hw[6] = (uint32_t)pay, hw[7] = (uint32_t)(pay >> 32);
                hw[8] = std::min(map_words, dev.caps.mesh_max_groups), hw[9] = x, hw[10] = x, hw[11] = 1, hw[12] = 1;
                hw[13] = p.task_payload_words, hw[14] = p.task_threads;
                std::memcpy(h.map, hw, sizeof hw);
                const uint64_t z = 0;
                // (one push for the task step and the mesh draw: each stage's tables in its own slots, one traced draw)
                StageRef refs[3] = {{&p.fs, Shader::Stage::Fragment, kSsboTable[1]}, {&p.ts, Shader::Stage::Task, kSsboTask},
                                    {&p.ms, Shader::Stage::Mesh, kSsboMesh}};
                StageBinding mb[3] = {std::move(sb[cf]), std::move(sb[ct]), std::move(sb[cm])};
                bind_stages(arena, zero.addr, pool_.window_table(), refs, 3, mb, 0, push);
                g_trace_what.clear();
                if (arena.full) return false;
                std::memcpy(push + 56, &z, 4);
                std::memcpy(push + 64, &h.addr, 8), std::memcpy(push + 72, &h.addr, 8), std::memcpy(push + 80, &z, 8);
                suspend_rendering(cb);
                {
                    VkMemoryBarrier2 mb2{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb2;
                    pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                    const VkShaderStageFlagBits cs = VK_SHADER_STAGE_COMPUTE_BIT;
                    dev.vkCmdBindShadersEXT(cb, 1, &cs, &p.ts.object);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDispatch(cb, x, 1, 1);
                    mb2.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb2.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
                    mb2.dstStageMask = VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT;
                    mb2.dstAccessMask = VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;
                    vkCmdPipelineBarrier2(cb, &di);
                }
                resume_rendering(cb);
                pool_.bind(cb);
                const VkShaderStageFlagBits stages[3] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_MESH_BIT_EXT};
                const VkShaderEXT objs[3] = {VK_NULL_HANDLE, p.fs.object, p.ms.object};
                dev.vkCmdBindShadersEXT(cb, 3, stages, objs);
                vkCmdSetCullMode(cb, d.cull);
                vkCmdSetDepthTestEnable(cb, d.depth_test);
                vkCmdSetDepthWriteEnable(cb, d.depth_write);
                vkCmdSetDepthCompareOp(cb, d.depth_op);
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &d.blend);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &d.blend_eq);
                pool_.push(cb, push, kPushBytes);
                id_draw(cb, push);
                dev.vkCmdDrawMeshTasksIndirectEXT(cb, arena_.buffer, h.addr - arena_.address, 1, 16);
                st.draws++;
                return true;
            }
            if (p.mesh) {   // (a foliage draw: the fragment and mesh stages' banks (the task stage ran before, foliage_tasks))
                if (it.fol < 0 || !fol_ran) return true;
                StageRef refs[3];
                StageBinding mb[3];
                int n = 0;
                for (int s = 0; s < ns; s++) {
                    const int nvn = d.model->columns[s];
                    if (nvn != 1 && nvn != 7) continue;
                    refs[n] = nvn == 1 ? StageRef{&p.fs, Shader::Stage::Fragment, kSsboTable[1]} : StageRef{&p.ms, Shader::Stage::Mesh, kSsboMesh};
                    mb[n++] = std::move(sb[s]);
                }
                bind_stages(arena, zero.addr, pool_.window_table(), refs, n, mb, 0, push);
                g_trace_what.clear();
                if (arena.full) return false;
                const Foliage::Kind& k = *foliage_->kinds[it.fol];
                // (a cascade's draw reads its cascade's record (foliage.cpp draw_specs); draw_foliage skips the cascades a
                // kind has none for)
                const uint32_t rec_off = layer >= 0 && layer < SunShadow::kCascades && k.cascade_off[layer] >= 0 ? (uint32_t)k.cascade_off[layer] : k.indirect_off;
                // (a task kind: the header of its pass's task step (a cascade's own, run with that cascade's UboCtx copy))
                const int tpass = layer >= 0 && layer < SunShadow::kCascades && k.task_header[1 + layer] ? 1 + layer : 0;
                const bool own_cascade = layer >= 0 && layer < SunShadow::kCascades && k.cascade_buf >= 0;
                const uint32_t hoff = k.task ? k.task_header[tpass] : foliage_->bufs[own_cascade ? k.cascade_buf : k.indirect_buf].off + rec_off;
                const VkDeviceAddress ha = foliage_->fixed.address + hoff;
                const uint64_t z = 0;
                std::memcpy(push + 56, &z, 4);   // (MESH_FIRST_PUSH_OFFSET: 0; the task header's address in the fallback's members)
                std::memcpy(push + 64, &ha, 8), std::memcpy(push + 72, &ha, 8), std::memcpy(push + 80, &z, 8);
                const VkShaderStageFlagBits stages[3] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_MESH_BIT_EXT};
                const VkShaderEXT objs[3] = {VK_NULL_HANDLE, p.fs.object, p.ms.object};
                dev.vkCmdBindShadersEXT(cb, 3, stages, objs);
                vkCmdSetCullMode(cb, d.cull);
                vkCmdSetDepthTestEnable(cb, d.depth_test);
                vkCmdSetDepthWriteEnable(cb, d.depth_write);
                vkCmdSetDepthCompareOp(cb, d.depth_op);
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &d.blend);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &d.blend_eq);
                pool_.push(cb, push, kPushBytes);
                id_draw(cb, push);
                // (the header's words 0-2: the mesh workgroups the task step placed, at most its map's entries)
                // (a mesh-only kind: the mesh compute's instance head {x, 1, 1, n}, as the game's indirect mesh draw reads it)
                log_indirect(foliage_->fixed.buffer, hoff, k.name + " mesh draw (layer " + std::to_string(layer) + ")", dev.caps.mesh_max_groups, 1, 1);
                if (hoff + 12 > foliage_->fixed.size) draw_range_fail("foliage tasks", "foliage", "the indirect record beyond the buffer", hoff + 12, foliage_->fixed.size);
                dev.vkCmdDrawMeshTasksIndirectEXT(cb, foliage_->fixed.buffer, hoff, 1, 16);
                if (tie_taping) {
                    TieDraw& t = tie_tape.emplace_back();
                    t.fs = p.fs.object, t.ms = p.ms.object, t.cull = d.cull, t.test = d.depth_test, t.hoff = hoff;
                    std::memcpy(t.push, push, kPushBytes);
                }
                st.draws++, st.foliage_draws++;
                return true;
            }
            if (drawset_pass() && !it.d->fixed_rec && !d.fixed_rec) {   // (DrawSet: drawn only when the game drew it in this pass; not the terrain)
                const float* w = nullptr;
                float wb[3];
                for (int s : {1, 0}) {   // (verify.py gworld: the fragment stage's c4, else the vertex stage's)
                    if (w || s >= ns) continue;
                    for (const auto& [bank, bytes] : sb[s].blocks)
                        if (bank == 4 && bytes.size() >= 0x4c) {
                            float m[12], o[3];
                            std::memcpy(m, bytes.data(), sizeof m), std::memcpy(o, bytes.data() + 0x40, sizeof o);
                            for (int r = 0; r < 3; r++) wb[r] = m[4 * r + 3] + o[r];
                            w = wb;
                            break;
                        }
                }
                std::vector<DrawSetEntry>& es = g_drawset.passes[g_trace_pass];
                DrawSetEntry* hit = nullptr;
                for (DrawSetEntry& e : es) {   // (a 'world' or 'once' entry first, then a 'keys' one)
                    if (e.used || e.vs != p.vs.key || e.fs != p.fs.key) continue;
                    if (e.any) {
                        if (!hit) hit = &e;
                        continue;
                    }
                    if (w && e.has_world && std::max({std::fabs(e.world[0] - w[0]), std::fabs(e.world[1] - w[1]), std::fabs(e.world[2] - w[2])}) > 0.01f)
                        continue;
                    hit = &e;
                    break;
                }
                // (no entry of its keys, but the game drew a draw of other keys at its world: hr's program differs from the
                // game's there (verify.py inputs lists it); kept, as the capture says the game drew the placement)
                bool other = false;
                if (!hit && w && std::none_of(es.begin(), es.end(), [&](const DrawSetEntry& e) { return e.vs == p.vs.key && e.fs == p.fs.key; }))
                    other = std::any_of(es.begin(), es.end(), [&](const DrawSetEntry& e) {
                        return e.has_world && std::max({std::fabs(e.world[0] - w[0]), std::fabs(e.world[1] - w[1]), std::fabs(e.world[2] - w[2])}) <= 0.01f;
                    });
                if (g_drawset_culled && (other || (hit && hit->any))) hit = nullptr, other = false;   // (hr's view tests stand)
                if (other) g_drawset.other++;
                else if (!hit) {
                    g_drawset.dropped++, g_trace_what.clear();
                    return true;
                }
                if (hit) hit->used = !hit->any, g_drawset.kept++;
            }
            bind_banks(arena, zero.addr, pool_.window_table(), p, sb, push);
            g_trace_what.clear();
            if (arena.full) return false;   // (this draw's data did not fit: it and the rest are not drawn, the frame fails)
            vertex_input_and_program(cb, dev, p, d.fetch, m->data.buffer, arena_.buffer, zero.addr - arena_.address, push);
            vkCmdSetCullMode(cb, d.cull);
            vkCmdSetDepthTestEnable(cb, d.depth_test);
            vkCmdSetDepthWriteEnable(cb, d.depth_write);
            vkCmdSetDepthCompareOp(cb, d.depth_op);
            dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &d.blend);
            dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &d.blend_eq);
            pool_.push(cb, push, kPushBytes);
            id_draw(cb, push);
            // (the instance LOD's mesh (Item::lod), else the draw's own)
            const Draw::Lod own{d.index_off, d.index_count, d.first_vertex, d.index_type};
            const Draw::Lod& mesh = it.lod >= 0 && it.lod < (int)d.lods.size() ? d.lods[it.lod] : own;
            vkCmdBindIndexBuffer(cb, m->data.buffer, mesh.index_off, mesh.index_type);
            if (d.strip) {   // (Draw::strip: the terrain's u16 strips joined by 0xffff restarts)
                vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
                vkCmdSetPrimitiveRestartEnable(cb, VK_TRUE);
            }
            const bool probe = g_probe.on && g_probe.pool && g_probe.used < PixelProbe::kMax && g_probe.x < (int)g_probe.pass_w &&
                               g_probe.y < (int)g_probe.pass_h && g_probe.pass_w >= 1280;
            if (probe) {
                const VkRect2D px{{g_probe.x, g_probe.y}, {1, 1}};
                vkCmdSetScissorWithCount(cb, 1, &px);
                vkCmdBeginQuery(cb, g_probe.pool, g_probe.used, 0);
            }
            // (a shape whose LOD mesh has several submeshes: the visible runs as render_job_record 0x80084de0 draws them
            // (hr/submesh_runs.h), one draw each, from the pass's handed-over inputs (SceneInputs::pass_cull); else the
            // whole mesh)
            std::vector<std::pair<uint32_t, uint32_t>> runs;
            // (an instanced item ([SI] == 0x84c324d0, render_job_record 0x800876e8) is drawn by draw_occlusion_gated_b
            // 0x800955a0: the whole LOD, no runs. Instance::instanced_items when handed over; else the model's being
            // instanced, STOPGAP(submesh-runs-instanced))
            const Instance* rin = placed ? &instances[it.inst] : nullptr;
            const bool instanced = rin && (rin->shape_flags_given ? d.shape < rin->instanced_items.size() && rin->instanced_items[d.shape] != 0
                                                                  : rin->template_matrices);
            const PassCull* pcull = ctx.res_shape && !d.strip && !d.meshlet && !instanced ? scene.pass_cull(layer) : nullptr;   // (a meshlet shape: one mesh-task draw, no runs)
            uint32_t path_flags = kPathFlagsUnknown;   // (the shape item's w[SI+0x54] when the mirror handed it over)
            if (placed && instances[it.inst].shape_flags_given && d.shape < instances[it.inst].path_flags.size())
                path_flags = instances[it.inst].path_flags[d.shape];
            if (path_flags != kPathFlagsUnknown)
                if (const auto own = setup_path_flags.find(it.inst); own != setup_path_flags.end() && d.shape < own->second.size())
                    path_flags = (path_flags & ~kSetupItemBits) | (own->second[d.shape] & kSetupItemBits);
            // (the main view's passes: the item's view 0 list as region E2 built it on the port, when it ran for the model)
            const std::vector<std::array<uint16_t, 3>>* port_list = nullptr;
            if (placed && (layer == SceneInputs::kPassCullDepth || layer == SceneInputs::kPassCullColour) && cull_go)
                if (const auto pr = cull_port_runs().find(it.inst); pr != cull_port_runs().end())
                    if (const auto ps = pr->second.find(d.shape); ps != pr->second.end()) {
                        // (render_job_record 0x80087734: the list only when its LOD b[L+0x10] (signed: 0xff, culled, never
                        // matches) is the drawn LOD; else the occluder path or the run loop, built here)
                        const int bound = it.lod >= 0 && it.lod < (int)d.lods.size() ? it.lod : d.own_lod;
                        if ((int)(int8_t)ps->second.lod == bound) port_list = &ps->second.runs;
                    }
            // (an item the render jobs drew on the port (Item::job): their runs, or the whole LOD; a strip or meshlet draw of
            // hr's whole)
            bool use_runs = false;
            if (it.job) use_runs = !it.job->whole && !d.strip && !d.meshlet, runs = it.job->runs;
            else
                use_runs = pcull && submesh_runs(*ctx.res_shape, it.lod >= 0 && it.lod < (int)d.lods.size() ? it.lod : d.own_lod, ctx.world, ctx.world_offset, path_flags, *pcull,
                                                 view_occ ? &view_occ->occ : nullptr, runs, port_list);
            // (a run outside the bound LOD mesh's indices (hr's mesh and the shape's submesh table disagree): the whole mesh)
            for (const auto& [first, count] : runs)
                if (use_runs && (uint64_t)first + count > mesh.index_count) {
                    use_runs = false;
                    static bool said = false;
                    if (!said) said = true, std::fprintf(stderr, "hr: %s: a submesh run %u+%u beyond the LOD mesh's %u indices, drawn whole\n", d.label.c_str(), first, count, mesh.index_count);
                }
            if (use_runs) {
                for (const auto& [first, count] : runs) {
                    check_draw_indexed("draw_one run", d.label, *m, mesh.index_off, mesh.index_type, first, count,
                                       (int32_t)mesh.first_vertex, d.fetch, p.vs.loads, d.strip);
                    vkCmdDrawIndexed(cb, count, 1, first, (int32_t)mesh.first_vertex, d.base_instance);
                    if (g_trace.tsv) trace_count(count, 1);
                }
                if (runs.empty() && g_trace.tsv) trace_count(0, 0);   // (no run visible: nothing drawn, the comparator drops it)
            } else {
                check_draw_indexed("draw_one", d.label, *m, mesh.index_off, mesh.index_type, 0, mesh.index_count,
                                   (int32_t)mesh.first_vertex, d.fetch, p.vs.loads, d.strip);
                vkCmdDrawIndexed(cb, mesh.index_count, 1, 0, (int32_t)mesh.first_vertex, d.base_instance);
                if (g_trace.tsv) trace_count(mesh.index_count, 1);
            }
            if (probe) {
                vkCmdEndQuery(cb, g_probe.pool, g_probe.used);
                const VkRect2D full{{0, 0}, {g_probe.pass_w, g_probe.pass_h}};
                vkCmdSetScissorWithCount(cb, 1, &full);
                g_probe.rows.push_back({g_trace_pass, g_trace.tsv ? g_trace.seq - 1 : 0, m->name.substr(m->name.rfind('.') + 1) + ":" + d.label,
                                        p.fs.key, layer, g_probe.pass_w, g_probe.pass_h});
                g_probe.used++;
            }
            if (d.strip) {
                vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                vkCmdSetPrimitiveRestartEnable(cb, VK_FALSE);
            }
            st.draws++;
            return true;
        };
        // (foliage.h, outside any rendering: the lists' heads reset, foliage_draw_list_unified, then per kind the task prep
        // step and the task step (renderer/vk_task.cpp task_step's indirect path) whose header its mesh draws read)
        auto mem_barrier = [&](VkPipelineStageFlags2 src, VkAccessFlags2 sa, VkPipelineStageFlags2 dst, VkAccessFlags2 da) {
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = src, mb.srcAccessMask = sa, mb.dstStageMask = dst, mb.dstAccessMask = da;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
        };
        // (ZOO-ONLY (the user's decision of 2026-11-25: exact checks): the lists the foliage
        // draws read, filled by atomic appends in an order that changes run to run, sorted by a key independent of that
        // order (Foliage::Sort, shaders/list_sort.comp) after their last writer and before their readers. maps: the task
        // steps' maps (after the task steps), else the lists (after the mesh compute groups, before the task prep).
        // ZOO_NO_LIST_SORT=1 leaves them as appended (a debugging aid: the draw order then varies again))
        auto foliage_sort = [&](const Foliage& F, bool maps) {
            static const bool off = std::getenv("ZOO_NO_LIST_SORT") != nullptr;
            if (!list_sort_ || off) return;
            struct {
                VkDeviceAddress count, limit, arr, hdr, recs, tmp, inv, count2, limit2;
                uint32_t cap, cap2, op, stride, skip, h, d, rcap;
            } q{};
            static_assert(sizeof q == 104);
            const VkDeviceAddress A = F.fixed.address, X = F.sort_scratch.address;
            const VkShaderStageFlagBits cs = VK_SHADER_STAGE_COMPUTE_BIT;
            bool bound = false;
            auto step = [&](uint32_t groups) {
                pool_.push(cb, &q, sizeof q);
                vkCmdDispatch(cb, std::max(1u, groups), 1, 1);
                mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            };
            // (the bitonic network over q's elements, capacity cap: 512-element blocks in shared memory, the longer steps global)
            auto network = [&](uint32_t cap) {
                uint32_t P = 2;
                while (P < cap) P <<= 1;
                const uint32_t blocks = (cap + 511) / 512;
                q.op = 1, q.h = 512, q.d = 0, step(blocks);
                for (uint32_t h = 1024; h <= P; h <<= 1) {
                    q.op = 0, q.h = h, q.d = 0, step(P / 512);
                    for (uint32_t d = h / 4; d >= 512; d >>= 1) q.d = d, step(P / 512);
                    q.op = 1, q.d = 1, step(blocks);
                }
            };
            auto word = [&](uint32_t list, int32_t w) -> VkDeviceAddress { return w < 0 ? 0 : A + list + 4ull * (uint32_t)w; };
            auto index_params = [&](const Foliage::Sort& so) {
                q = {};
                q.count = word(so.list, (int32_t)so.count_word), q.limit = word(so.list, so.limit_word), q.cap = so.cap;
                q.skip = 0xffffffffu;
                if (so.task_map) q.hdr = A + so.list;
                else q.arr = A + so.list + so.arr;
                if (so.key == Foliage::Sort::Key::Index) q.recs = A + so.list + so.recs, q.stride = so.stride, q.rcap = so.rcap;
            };
            std::vector<bool> done(F.sorts.size(), false);
            for (size_t si = 0; si < F.sorts.size(); si++) {
                const Foliage::Sort& so = F.sorts[si];
                if (so.task_map != maps || done[si]) continue;
                if (!bound) dev.vkCmdBindShadersEXT(cb, 1, &cs, &list_sort_), bound = true;
                if (so.key != Foliage::Sort::Key::Records) {
                    index_params(so), network(so.cap);
                    continue;
                }
                // (records: a permutation sorted by the records it names, the records gathered in that order and copied
                // back, the self index word and the index arrays into them remapped through its inverse, then those sorted)
                const uint32_t groups = (so.cap + 255) / 256;
                q = {};
                q.count = word(so.list, (int32_t)so.count_word), q.limit = word(so.list, so.limit_word), q.cap = so.cap;
                q.arr = X + F.scratch_perm, q.tmp = X, q.inv = X + F.scratch_inv;
                q.recs = A + so.list + so.recs, q.stride = so.stride, q.rcap = so.rcap;
                q.skip = so.self_word >= 0 ? (uint32_t)so.self_word : 0xffffffffu;
                const auto rec = q;
                q.op = 2, step(groups);
                network(so.cap);
                q = rec, q.op = 3, step(groups);
                q.op = 4, step(groups);
                if (so.self_word >= 0) q.op = 6, step(groups);
                for (int r : so.remap) {
                    const Foliage::Sort& ix = F.sorts[(size_t)r];
                    index_params(ix);
                    q.inv = X + F.scratch_inv, q.count2 = rec.count, q.limit2 = rec.limit, q.cap2 = so.cap;
                    q.op = 5, step((ix.cap + 255) / 256);
                    index_params(ix), network(ix.cap);
                    done[(size_t)r] = true;
                }
            }
        };
        auto foliage_compute = [&]() {
            Foliage& F = *foliage_;
            using Src = Foliage::Src;
            std::vector<uint8_t> uctx;
            F.uboctx(uctx);
            // (Env: the frame's gsys_environment with the height map's words (env 0x390 / 0x3a0), for the dispatches and
            // draws that bind it by name)
            std::vector<uint8_t> env;
            {
                UniformBlock be;
                be.name = "gsys_environment";
                env.assign(scene.block_size(be), 0);
                DrawContext ectx;
                scene.block(be, fc, ectx, env);
                if (F.height_map_on && env.size() >= 0x3b0) std::memcpy(env.data() + 0x390, F.height_map, sizeof F.height_map);
            }
            auto block_of = [&](Src s) -> const std::vector<uint8_t>& {
                static const std::vector<uint8_t> none;
                if (s == Src::Ctx) return uctx;
                if (s == Src::Env) return env;
                const std::vector<uint8_t>* b = F.block(s);
                return b ? *b : none;
            };
            // (the draws' blocks and storage by name, from each kind's table (foliage.cpp draw_specs))
            for (auto& k : F.kinds) {
                std::vector<std::pair<std::string, std::vector<uint8_t>>> own;
                for (const Foliage::Bind& b : k->blocks) own.push_back({b.name, block_of(b.src)});
                for (auto* v : {&k->carrier.draws, &k->carrier.depth_draws})
                    for (Draw& d : *v) d.own_blocks = own;
            }
            auto fixed_storage = [&](uint32_t off, uint32_t size) {
                StageBinding::Storage st;
                st.bytes.assign(size, 0), st.placed = true, st.guest = F.fixed_guest + off;
                return st;
            };
            auto where = [&](const Foliage::Bind& b, uint32_t& off, uint32_t& size) {
                switch (b.src) {
                case Src::Header: off = F.header_at[b.type], size = Foliage::kHeaderBytes; return true;
                case Src::List: off = F.list_at[b.type], size = Foliage::kListBytes; return true;
                case Src::Buf: off = F.bufs[b.buf].off, size = F.bufs[b.buf].bytes; return true;
                case Src::User3: off = F.user3, size = Foliage::kUser3; return true;
                case Src::User5: off = F.user5, size = Foliage::kUser5; return true;
                case Src::Behaviour:   // (the draw list's s1 (LowTree) / s0 (Ornament))
                    if (b.type == 2) off = F.behaviour_lowtree, size = Foliage::kBehaviourLowTree;
                    else off = F.behaviour_ornament, size = Foliage::kBehaviourOrnament;
                    return true;
                case Src::Gather: off = F.gather, size = Foliage::kGather; return true;
                default: return false;
                }
            };
            fol_storage.assign(F.kinds.size(), {});
            fol_storage_cascade.assign(F.kinds.size(), {});
            for (size_t ki = 0; ki < F.kinds.size(); ki++)
                for (const Foliage::Bind& b : F.kinds[ki]->storage) {
                    uint32_t off = 0, size = 0;
                    if (!where(b, off, size)) continue;
                    fol_storage[ki][b.name] = fixed_storage(off, size);
                    // (a kind with its own cascade list: there its instance storage is that list)
                    const int cb = F.kinds[ki]->cascade_buf;
                    if (cb >= 0 && b.src == Src::Buf && b.buf == F.kinds[ki]->indirect_buf) off = F.bufs[cb].off, size = F.bufs[cb].bytes;
                    if (cb >= 0) fol_storage_cascade[ki][b.name] = fixed_storage(off, size);
                }
            {   // (user5: the light probes' pointer table (scene storage gsys_user5, probes.h); the rest of kUser5 zeros)
                std::vector<uint8_t> t(scene.storage_size("gsys_user5"), 0);
                scene.storage("gsys_user5", t);
                vkCmdUpdateBuffer(cb, F.fixed.buffer, F.user5, 0x40, t.data());
            }
            // (the heads: three {0, 1, 1, 0} records, then zeros, of every draw list and chain buffer; the task headers {0, 1,
            // 1, 0}; the pools' used and refused words)
            uint32_t head[16] = {0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0};
            for (int t = 0; t < Foliage::kTypes; t++) vkCmdUpdateBuffer(cb, F.fixed.buffer, F.list_at[t], sizeof head, head);
            for (const Foliage::Buf& b : F.bufs) {
                if (!b.head) continue;
                if (b.records == 4) {   // (the impostor lists: four records, no set member)
                    const uint32_t h4[16] = {0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0};
                    vkCmdUpdateBuffer(cb, F.fixed.buffer, b.off, sizeof h4, h4);
                } else if (!b.set_word) vkCmdUpdateBuffer(cb, F.fixed.buffer, b.off, sizeof head, head);
                else {   // (records {0, 1, 1, 0} up to the set member, then the list's value, then a zero count)
                    uint32_t h[24] = {};
                    for (uint32_t i = 0; i + 4 <= b.set_word; i += 4) h[i] = 0, h[i + 1] = 1, h[i + 2] = 1, h[i + 3] = 0;
                    h[b.set_word] = b.set_value;
                    vkCmdUpdateBuffer(cb, F.fixed.buffer, b.off, sizeof h, h);
                }
            }
            for (auto& k : F.kinds) {
                if (!k->task) continue;
                const uint32_t th[16] = {0, 1, 1, 0};
                const uint32_t pz[2] = {};
                for (int i = 0; i < 4; i++)
                    if (i == 0 || k->task_header[i]) {
                        vkCmdUpdateBuffer(cb, F.fixed.buffer, k->task_header[i], sizeof th, th);
                        vkCmdUpdateBuffer(cb, F.fixed.buffer, k->task_pool[i], sizeof pz, pz);
                    }
            }
            mem_barrier(VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            // (foliage_draw_list_unified: u0 UboCtx, u1 UboBindless, u2 the ShootLeaf parameters, u3 the ShootBranch ones;
            // s0 / s1 the Ornament / LowTree behaviour, s2 Gather, s3 GrassCut (zeros))
            constexpr uint32_t kUbo = 0x10000;
            auto place = [&](const std::vector<uint8_t>& bytes) {
                Arena::A a = arena.alloc(kUbo);
                std::memcpy(a.map, bytes.data(), std::min<size_t>(bytes.size(), kUbo));
                return a;
            };
            const Arena::A u0 = place(uctx), u1 = place(F.bindless), u2 = place(F.shoot_leaf), u3 = place(F.shoot_branch);
            if (arena.full) return;
            auto U = [&](uint32_t slot, const Arena::A& a, size_t size) { return ComputeBinding::Ubo{slot, a.guest, (uint32_t)size, a.addr, kUbo}; };
            std::map<Src, Arena::A> placed{{Src::Ctx, u0}, {Src::ShootLeaf, u2}, {Src::ShootBranch, u3}, {Src::Bindless, u1}};
            auto tex_handle = [&](Src s) -> uint32_t {
                // (t0 cFluidSimulationVelocity: the capture's 512x512 is "written never" in that frame: zero velocity (Black,
                // I); cHeightMap: the map's height map, sampler clamped (the capture's 406: linear, clamp); the projection
                // shadows: the scene's gsys_projection0 / 1, the textures the Kokiri drawlog binds there (ShadowClouds,
                // <banc>_shadow_leaves))
                if (s == Src::HeightMap) return Pool::handle(F.height_id, clamp_sampler_);
                if (s == Src::Projection0 || s == Src::Projection1) {
                    const char* name = s == Src::Projection0 ? "gsys_projection0" : "gsys_projection1";
                    uint32_t sys = 0;
                    if (scene.system_handle(name, sys)) return sys;
                    return Pool::handle(neutral_id_[(int)scene.system_texture(name)], clamp_sampler_);
                }
                return Pool::handle(neutral_id_[(int)Neutral::Black], clamp_sampler_);
            };
            // (the port's plan (foliage_port.h) on the game's foliage state: which dispatches run, their variations, the
            // unified draw list's and the impostors' binds and groups, which mesh placement groups run and where
            // AglOcclusionDepthData is bound. Without it no dispatch runs: the heads stay empty and the foliage draws nothing)
            const SceneInputs::FoliageStateInputs* fstate = scene.foliage_state();
            FoliagePlan plan;
            bool planned = false;
            std::string plan_why;
            if (!fstate || !fstate->dispatch_given) plan_why = fstate ? "the dispatch state is not handed over" : "the foliage state is not handed over";
            else if (!F.sharcb()) plan_why = "no FoliageShader.sharcb";
            else planned = foliage_plan(*fstate, *F.sharcb(), plan, plan_why);
            Arena::A occl{};
            bool occl_placed = false;
            if (planned && !fstate->occlusion_bytes.empty()) {
                occl = arena.alloc(kUbo);
                if (arena.full) return;
                std::memcpy(occl.map, fstate->occlusion_bytes.data(), std::min<size_t>(fstate->occlusion_bytes.size(), kUbo));
                occl_placed = true;
            }
            {
                std::string said;
                if (!planned) said = "none run (" + plan_why + ")";
                else {
                    char line[200];
                    std::snprintf(line, sizeof line, "the port's plan: unified %s variation %u, %u groups; mode word %#x", plan.unified_run ? "runs" : "does not run",
                                  plan.unified.variation, plan.unified.groups, fstate->mode_word);
                    said = line;
                    for (int sh = 0; sh < 2; sh++)
                        for (const FoliagePlan::Dispatch& d : plan.impostors[sh]) said += "; " + d.what + (sh ? " (shadow)" : "");
                    for (const FoliagePlan::Dispatch& d : plan.mesh_dispatches)
                        said += "; " + d.what + " (" + std::to_string(d.binds.size()) + " binds" +
                                (d.indirect_buf.empty() ? ", list " + std::to_string(d.list_type) : ", " + d.indirect_buf) + " +" + std::to_string(d.list_off) + ")";
                    for (const std::string& n : plan.notes) said += "; " + n;
                    if (!occl_placed) said += "; AglOcclusionDepthData: no bytes handed over";
                }
                if (said != F.plan_said) std::fprintf(stderr, "hr: foliage dispatches: %s\n", said.c_str()), F.plan_said = said;
            }
            if (!planned) return;
            const uint32_t cs_one[3] = {1, 1, 1};
            const VkShaderStageFlagBits cs = VK_SHADER_STAGE_COMPUTE_BIT;
            // (a plan bind's storage: its range in `fixed`, or the occlusion block)
            auto plan_storage = [&](const FoliagePlan::Bind& pb, uint64_t& guest, uint32_t& size) {
                if (pb.src == Src::Occlusion) {
                    if (!occl_placed) return false;
                    guest = occl.guest, size = (uint32_t)std::min<size_t>(fstate->occlusion_bytes.size(), kUbo);
                    return true;
                }
                if (pb.src == Src::GrassCut) return guest = F.fixed_guest + F.grass_cut, size = Foliage::kGrassCut, true;
                Foliage::Bind fb;
                fb.src = pb.src, fb.type = pb.type, fb.buf = pb.src == Src::Buf ? -1 : 0;
                if (pb.src == Src::Buf)
                    for (size_t i = 0; i < F.bufs.size(); i++)
                        if (F.bufs[i].name == pb.buf) fb.buf = (int)i;
                if (pb.src == Src::Buf && fb.buf < 0) return false;
                uint32_t off = 0;
                if (!where(fb, off, size)) return false;
                guest = F.fixed_guest + off;
                return true;
            };
            // (a plan dispatch's binds: every bind by its name's slot in the variation run)
            auto plan_binds = [&](const FoliagePlan::Dispatch& D, ComputeBinding& b) {
                std::string missing;
                for (const FoliagePlan::Bind& pb : D.binds) {
                    if (pb.kind == FoliagePlan::Bind::Kind::Texture) { b.tex.emplace_back(pb.index, tex_handle(pb.src)); continue; }
                    uint32_t slot = 0;
                    if (!F.block_slot(D.program, D.variation, pb.name, slot)) { missing += " " + pb.name + " (no slot)"; continue; }
                    if (pb.kind == FoliagePlan::Bind::Kind::Ubo) {
                        auto it = placed.find(pb.src);
                        if (it == placed.end() && pb.src == Src::Env) it = placed.emplace(pb.src, place(env)).first;
                        if (it == placed.end() && F.block(pb.src)) it = placed.emplace(pb.src, place(*F.block(pb.src))).first;
                        if (it == placed.end()) { missing += " " + pb.name + " (no source)"; continue; }
                        const size_t size = pb.src == Src::Ctx ? uctx.size() : pb.src == Src::Bindless ? F.bindless.size() : block_of(pb.src).size();
                        b.ubo.push_back(U(slot, it->second, size));
                    } else {
                        uint64_t guest = 0;
                        uint32_t size = 0;
                        if (!plan_storage(pb, guest, size)) { missing += " " + pb.name + " (no source)"; continue; }
                        b.ssbo.emplace_back(slot, guest, size);
                    }
                }
                if (!missing.empty() && F.plan_said.find(D.what + " binds left out") == std::string::npos)
                    std::fprintf(stderr, "hr: foliage: %s binds left out:%s\n", D.what.c_str(), missing.c_str()), F.plan_said += "; " + D.what + " binds left out";
            };
            if (plan.unified_run) {
                // (cull_grass_cut_dispatch: the variation, the binds, the groups)
                std::string err;
                const FoliagePlan::Dispatch& D = plan.unified;
                const ComputeProgram* prog = F.variation(D.program, D.variation, err);
                if (!prog) { std::fprintf(stderr, "hr: foliage: %s\n", err.c_str()); return; }
                ComputeBinding b;
                plan_binds(D, b);
                if (arena.full) return;
                const uint32_t grid[3] = {D.groups, 1, 1};
                uint8_t push[kPushBytes] = {};
                if (!bind_compute(arena, zero.addr, pool_.window_table(), *prog, b, grid, push))
                    return (void)std::fprintf(stderr, "hr: foliage: not run: the unified dispatch's binds (bind_compute)\n");
                pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                dev.vkCmdBindShadersEXT(cb, 1, &cs, &prog->cs.object);
                pool_.push(cb, push, kPushBytes);
                vkCmdDispatch(cb, grid[0], 1, 1);
            }
            mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            // (an indirect dispatch on a head in `fixed`, then the barrier for the next: each reads what the ones before
            // wrote; after the last, the draws read the instance buffers)
            auto run_indirect = [&](const ComputeProgram& prog, const ComputeBinding& cbd, uint32_t ioff, const std::string& what, bool last) {
                uint8_t pd[kPushBytes] = {};
                if (!bind_compute(arena, zero.addr, pool_.window_table(), prog, cbd, cs_one, pd)) {
                    std::string w;   // (which bind is outside the program's layout)
                    for (const auto& u : cbd.ubo) if (u.slot >= prog.ubo) w += " ubo " + std::to_string(u.slot) + " of " + std::to_string(prog.ubo);
                    for (const auto& s : cbd.ssbo) if (std::get<0>(s) >= prog.ssbo) w += " ssbo " + std::to_string(std::get<0>(s)) + " of " + std::to_string(prog.ssbo);
                    for (const auto& t : cbd.tex) if (t.first >= prog.tex) w += " tex " + std::to_string(t.first) + " of " + std::to_string(prog.tex);
                    for (const auto& t : cbd.img) if (t.first >= prog.img) w += " img " + std::to_string(t.first) + " of " + std::to_string(prog.img);
                    return std::fprintf(stderr, "hr: foliage: not run: %s's binds (bind_compute:%s%s)\n", what.c_str(), w.c_str(), arena.full ? " the arena full" : ""), false;
                }
                pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                dev.vkCmdBindShadersEXT(cb, 1, &cs, &prog.cs.object);
                pool_.push(cb, pd, kPushBytes);
                log_indirect(F.fixed.buffer, ioff, what, dev.caps.max_compute_groups_x, dev.caps.max_compute_groups_x, dev.caps.max_compute_groups_x);
                vkCmdDispatchIndirect(cb, F.fixed.buffer, ioff);
                mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | (last ? VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT : 0),
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
                st.foliage_tasks++;
                return true;
            };
            // (the impostors (cull_dispatch_lists): the plan's binds, indirect on the type's draw list record)
            auto run_impostors = [&](int sh, bool last) {
                for (size_t i = 0; i < plan.impostors[sh].size(); i++) {
                    const FoliagePlan::Dispatch& D = plan.impostors[sh][i];
                    std::string err;
                    const ComputeProgram* prog = F.variation(D.program, D.variation, err);
                    if (!prog) return std::fprintf(stderr, "hr: foliage: %s\n", err.c_str()), false;
                    if (D.list_type < 0 || D.list_type >= Foliage::kTypes) return std::fprintf(stderr, "hr: foliage: %s: no draw list\n", D.what.c_str()), false;
                    ComputeBinding cbd;
                    plan_binds(D, cbd);
                    if (arena.full) return false;
                    if (!run_indirect(*prog, cbd, F.list_at[D.list_type] + D.list_off, D.what, last && i + 1 == plan.impostors[sh].size())) return false;
                }
                return true;
            };
            // (the mesh placement groups: vegetation_mesh_placement 0x808833e0 on its port (foliage_port.h
            // FoliagePlan::mesh_dispatches): each group's variation, its binds by their names' slots, and its indirect head (a
            // draw list record, or a mesh temp list of hr/foliage.cpp's buffers))
            auto run_mesh = [&](bool last) {
                for (size_t mi = 0; mi < plan.mesh_dispatches.size(); mi++) {
                    const FoliagePlan::Dispatch& D = plan.mesh_dispatches[mi];
                    std::string err;
                    const ComputeProgram* prog = F.variation(D.program, D.variation, err);
                    if (!prog) return std::fprintf(stderr, "hr: foliage: %s\n", err.c_str()), false;
                    uint32_t ioff = 0;
                    if (!D.indirect_buf.empty()) {
                        FoliagePlan::Bind ib;
                        ib.src = Src::Buf, ib.buf = D.indirect_buf;
                        uint64_t guest = 0;
                        uint32_t size = 0;
                        if (!plan_storage(ib, guest, size)) return std::fprintf(stderr, "hr: foliage: %s: no %s\n", D.what.c_str(), D.indirect_buf.c_str()), false;
                        ioff = (uint32_t)(guest - F.fixed_guest) + D.list_off;
                    } else if (D.list_type >= 0 && D.list_type < Foliage::kTypes) {
                        ioff = F.list_at[D.list_type] + D.list_off;
                    } else {
                        if (F.plan_said.find(D.what + ": no indirect head") == std::string::npos)
                            std::fprintf(stderr, "hr: foliage: %s: no indirect head\n", D.what.c_str()), F.plan_said += "; " + D.what + ": no indirect head";
                        continue;
                    }
                    ComputeBinding cbd;
                    plan_binds(D, cbd);
                    if (arena.full) return false;
                    if (!run_indirect(*prog, cbd, ioff, D.what, last && mi + 1 == plan.mesh_dispatches.size())) return false;
                }
                return true;
            };
            // (the order of the Kokiri drawlog: the colour impostors after the draw list, the mesh groups, the cascades'
            // impostors after leaf STEP 1)
            if (!run_impostors(0, false) || !run_mesh(plan.impostors[1].empty()) || !run_impostors(1, true))
                return (void)std::fprintf(stderr, "hr: foliage: not run: a dispatch stopped (above)%s\n", arena.full ? " (the arena is full)" : "");
            foliage_sort(F, false);
            // (per kind: the prep step (its record: the list's first head record (C: the Moss list's head read back after
            // the draw list, {215, 1, 1, 215} in the Kokiri frame)), then the task step of its colour program's task stage (the same
            // binary in its three programs))
            bool all = true;
            for (size_t ki = 0; ki < F.kinds.size(); ki++)
              for (int tpass = 0; tpass < 4; tpass++) {
                const Foliage::Kind& k = *F.kinds[ki];
                if (!k.task) break;   // (no task step: its draws are mesh-only)
                if (tpass > 0 && !k.task_header[tpass]) continue;   // (a cascade the kind does not draw in)
                const Program& p = *k.material->prog;
                struct {
                    VkDeviceAddress header, record, pool;
                    uint32_t pool_words, max_tasks, max_groups, threads, payload_words;
                } pp{F.fixed.address + k.task_header[tpass], F.fixed.address + F.list_at[k.type], F.fixed.address + k.task_pool[tpass],
                     (k.task_pool_bytes - 64) / 4, std::min(Foliage::kMaxTasks, dev.caps.max_compute_groups_x), dev.caps.mesh_max_groups,
                     p.task_threads, p.task_payload_words};
                dev.vkCmdBindShadersEXT(cb, 1, &cs, &task_prep_);
                pool_.push(cb, &pp, sizeof pp);
                vkCmdDispatch(cb, 1, 1, 1);
                mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT,
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
                // (the task stage's banks: its column of the location tables)
                const Draw& d = *k.material;
                int col = -1;
                for (size_t c = 0; c < d.model->columns.size(); c++)
                    if (d.model->columns[c] == 6) col = (int)c;
                if (col < 0) {
                    all = false;
                    continue;
                }
                StageBinding tb;
                DrawContext ctx;
                ctx.label = &d.label, ctx.model = &k.carrier.name, ctx.shape = d.shape, ctx.palette = &k.carrier.palette;
                std::memcpy(ctx.world, d.world, sizeof ctx.world);
                for (size_t j = 0; j < d.info.storage.size(); j++) {
                    const int32_t L = d.info.storage[j][col];
                    if (L < 0) continue;
                    const auto f = fol_storage[ki].find(d.model->storage_buffers.at(j));
                    if (f == fol_storage[ki].end()) {
                        all = false;   // (a buffer the task stage reads that is not the foliage's: not bound with garbage)
                        continue;
                    }
                    tb.storage.emplace_back((uint32_t)L, &f->second);
                }
                for (size_t j = 0; j < d.info.blocks.size(); j++) {
                    const int32_t L = d.info.blocks[j][col];
                    if (L < 0) continue;
                    const UniformBlock& blk = d.model->blocks.at(j);
                    std::vector<uint8_t> bytes;
                    const auto own = std::find_if(d.own_blocks.begin(), d.own_blocks.end(), [&](const auto& o) { return o.first == blk.name; });
                    if (own != d.own_blocks.end()) {
                        bytes = own->second;
                        // (a cascade's task step: UboCtx copy cascade + 1, as the drawer binds it (Foliage::kCtxCopyWord))
                        if (tpass > 0 && bytes.size() >= Foliage::kCtxCopyWord + 4)
                            for (const Foliage::Bind& b : k.blocks)
                                if (b.src == Foliage::Src::Ctx && b.name == blk.name) {
                                    const uint32_t copy = (uint32_t)tpass;
                                    std::memcpy(bytes.data() + Foliage::kCtxCopyWord, &copy, 4);
                                }
                    } else if (blk.name == "gsys_material") bytes = d.material, scene.material(blk, ctx, bytes);
                    else if (blk.size) bytes.assign(scene.block_size(blk), 0), scene.block(blk, fc, ctx, bytes), cluster_m21(blk.name, bytes);
                    tb.blocks.emplace_back(3 + (uint32_t)L, std::move(bytes));
                }
                bool sampled = false;
                for (size_t j = 0; j < d.info.samplers.size(); j++) sampled |= d.info.samplers[j][col] >= 0;
                if (sampled) all = false;   // (no task stage samples (the Moss one does not): not bound)
                if (!all) break;
                uint8_t tp[kPushBytes] = {};
                const StageRef ref{&p.ts, Shader::Stage::Task, kSsboTask};
                bind_stages(arena, zero.addr, pool_.window_table(), &ref, 1, &tb, 0, tp);
                if (arena.full) return;
                const VkDeviceAddress ha = F.fixed.address + k.task_header[tpass];
                const uint64_t z = 0;
                std::memcpy(tp + 56, &z, 4);
                std::memcpy(tp + 64, &ha, 8), std::memcpy(tp + 72, &ha, 8), std::memcpy(tp + 80, &z, 8);
                dev.vkCmdBindShadersEXT(cb, 1, &cs, &p.ts.object);
                pool_.push(cb, tp, kPushBytes);
                log_indirect(F.fixed.buffer, k.task_header[tpass] + 40, k.name + " task step (pass " + std::to_string(tpass) + ")",
                             std::min(Foliage::kMaxTasks, dev.caps.max_compute_groups_x), 1, 1);
                vkCmdDispatchIndirect(cb, F.fixed.buffer, k.task_header[tpass] + 40);   // (words 10-12: {tasks, 1, 1})
                st.foliage_tasks++;
            }
            if (all) {
                mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
                foliage_sort(F, true);
            }
            mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_MESH_SHADER_BIT_EXT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT);
            fol_ran = all;
            if (!all) std::fprintf(stderr, "hr: foliage: draws left out: a kind's task step could not be bound\n");
        };
        // (the foliage's draws of a pass: which 0 the colour programs, 1 the cascades', 2 the prepass's)
        auto draw_foliage = [&](int which, int layer) {
            if (!fol_ran) return true;
            // (the render jobs' foliage items of this pass (job_record_port: draw_shape's delegate classes): a class whose
            // drawer is ported decides its kind's draw (Turf1: mesh_drawer_gather_a's mesh-task draws, hr/port/foliage/
            // gather_draw.h); the others keep hr's own draw. No job layer (another present, a pass not on the port): hr's)
            const JobLayer* jl = job_record_port_layer(which == 0 ? SceneInputs::kPassCullColour : which == 2 ? SceneInputs::kPassCullDepth : layer);
            if (jl && !jl->foliage_unported.empty()) {
                std::string u;
                for (const auto& [fn, n] : jl->foliage_unported) u += " " + std::to_string(n) + " x " + std::to_string(fn);
                std::fprintf(stderr, "hr: foliage (%s, layer %d): items with an unported class check, hr's own draws stand:%s\n",
                             which == 0 ? "colour" : which == 2 ? "prepass" : "cascade", layer, u.c_str());
            }
            for (size_t ki = 0; ki < foliage_->kinds.size(); ki++) {
                const Foliage::Kind& k = *foliage_->kinds[ki];
                const Draw* d = which == 0 ? k.material : which == 1 ? k.shadow : k.prepass;
                if (!d) continue;
                if (which == 1 && (layer < 0 || layer >= SunShadow::kCascades || k.cascade_off[layer] < 0)) continue;   // (the drawer returns in that cascade)
                if (jl && k.name == "Turf1")
                    if (const auto g = jl->foliage_draws.find(kTurf1Drawer); g != jl->foliage_draws.end()) {
                        std::fprintf(stderr, "hr: foliage (%s, layer %d): Turf1 by the jobs: %u mesh-task draws (hr's draw %s)\n",
                                     which == 0 ? "colour" : which == 2 ? "prepass" : "cascade", layer, g->second, g->second ? "drawn" : "left out");
                        if (!g->second) continue;
                    }
                Item it{&k.carrier, d, 0, kNoInstance, (int)ki};
                // (the colour programs test EQUAL against the prepass's moss depth without writing (model.cpp: the render
                // job's state of a prepass-drawn drawable); the colour pass keeps the prepass's depth)
                if (!draw_one(it, *d, layer, which == 0)) return false;
            }
            return true;
        };
        // (a depth-only pass of the opaque draws' depth-pass draws (Draw::depth[k]) into `view`, cleared to `clear`. layer
        // 0..2: a cascade (without the static-only casters); kCascades: the static fine map, kCascades + 1 the coarse one
        // (without the dynamic-only casters))
        auto depth_pass = [&](VkImageView view, uint32_t w, uint32_t h, float clear, int k, int layer) {
            VkRenderingAttachmentInfo za{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            za.imageView = view, za.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            za.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, za.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            za.clearValue.depthStencil = {clear, 0};
            VkRenderingInfo zi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            zi.renderArea = {{0, 0}, {w, h}};
            zi.layerCount = 1, zi.pDepthAttachment = &za;
            VkRenderingAttachmentInfo ia{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            if (id_pass) {   // (the draw-id replay: the depth kept, the ids cleared to 0)
                za.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
                ia.imageView = id_view, ia.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                ia.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, ia.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                zi.colorAttachmentCount = 1, zi.pColorAttachments = &ia;
            }
            begin_rendering(cb, &zi);
            pool_.bind(cb);
            fixed_state(cb, dev, w, h);
            // (the cascades' fit is tight on the view slice: casters towards the light are clamped)
            if (layer >= 0 && dev.caps.depth_clamp) dev.vkCmdSetDepthClampEnableEXT(cb, VK_TRUE);
            const bool static_layer = layer >= SunShadow::kCascades;
            if (layer == 0 && t_.use_static_depth_shadow != 0) {
                // (cascade 0's draws carry depth bias units 6 r (D16: r = 2^-16), factor 7, no clamp while b[scene+0x190c] & 3
                // is set: scene_env_procedural_update stores the code constant 0x40e0000040c00000 into the view's bias slot
                // m = 4 (0x80495a2c..0x80495a50). Otherwise, and for cascades 1 and 2, the parameter pair P+0x1c38 / +0x1c58,
                // (0, 0) in verify_hf_state (rt 20 / 21: 325 draws). STOPGAP(cascade-bias): the flag taken to follow the env
                // set's IsUseStaticDepthShadow (env_static_shadow_update 0x8049a790 sets bit 0 on that path; the tie is I),
                // and the pair taken as 0)
                vkCmdSetDepthBiasEnable(cb, VK_TRUE);
                vkCmdSetDepthBias(cb, 6.0f, 0.0f, 7.0f);
            }
            if (layer == SunShadow::kCascades + 1) {
                // (the coarse map: the game's #3655 is its fine map plus a bias that grows with the depth slope s per
                // 4096 texel, about 0.09 sqrt(s): 8e-5 at s < 1e-5, 5e-4 at 5e-5, 1.7e-3 at 3e-4, 4.9e-3 at 3e-3 (how the game makes it is
                // not read). STOPGAP(static-bias), fitted to that capture: constant 1000 r (D32F near 0.5:
                // r = 2^-24, ~6e-5), slope 5, clamped to 0.005)
                vkCmdSetDepthBiasEnable(cb, VK_TRUE);
                vkCmdSetDepthBias(cb, 1000.0f, dev.features.depthBiasClamp ? 0.005f : 0.0f, 5.0f);
            }
            // (the view's sun shadow F and A = ctx + 0xae0 as cull_cpu_shapes' cascade test reads them
            // (gsys::ShadowCullContext): SceneInputs::sun_shadow_record, F's cascade records [F+0x390], its counts,
            // F+0x2b0 and the class functions from the shadow port (shadow_port.h), the skip limits [ctx+0xd88 + 8k]
            // handed over. Without it no cascade test passes (the inputs are incomplete). (The cascade jobs' cull
            // volumes, SceneInputs::pass_cull(k), are not F's records: they are open towards the light)
            std::vector<gsys::ShadowCascadePlanes> cplanes;
            gsys::SunShadowCullSet cF{};
            gsys::ShadowCullContext cA{};
            gsys::CascadeSkipLimit cascade_skip_limits[16] = {};
            if (sun && layer >= 0 && !static_layer) {
                const SceneInputs::SunShadowRecord* sr = scene.sun_shadow_record();
                if (sr && sr->shadow_count >= 1 && !sr->records.empty()) {
                    cplanes.resize(sr->records.size());
                    for (size_t c = 0; c < sr->records.size(); c++) {
                        cplanes[c].planeCount = sr->records[c].plane_count;
                        std::memcpy(cplanes[c].planes, sr->records[c].planes, sizeof cplanes[c].planes);
                    }
                    for (int c = 0; c < 16; c++) cascade_skip_limits[c].limit = sr->skip_limit[c];
                    cF.cascadeCount = sr->cascade_count;
                    cF.planesCount = (uint32_t)std::min<size_t>(sr->planes_count, cplanes.size());
                    cF.pCascadePlanes = cplanes.data();
                    // (one F for every view: the depth passes run as view 0; shadow_count 1 in the captures)
                    cA.setCount = 1;
                    cA.pSets = &cF;
                    cA.pSkipLimits = cascade_skip_limits;
                } else if (scene.guest_objects())
                    std::fprintf(stderr, "hr: INPUTS INCOMPLETE: cascade %d: no sun shadow record (the shadow port's)\n", layer);
            }
            bool view_records_given = false;   // (the frame's view records handed over: Instance::view_record_given)
            for (const Instance& in : instances) view_records_given |= in.view_record_given;
            bool patches_drawn = false;
            for (const Item& it : items) {
                if (it.d->translucent || it.d->depth[k] < 0) continue;
                const int tsel = static_layer ? -1 : terrain_pick(it, layer);   // (the engine's terrain selection)
                if (tsel >= 0) {   // (a layer with a selection: its record patches in place of hr's tiles, once)
                    if (patches_drawn) continue;
                    patches_drawn = true;
                    bool ok = true;
                    for (const Draw& pd : terrain_patches[layer]) {
                        Item ip = it;
                        ip.d = &pd;
                        if (!(ok = draw_one(ip, pd, layer, false))) break;
                    }
                    if (!ok) break;
                    continue;
                }
                // (DrawSet: a draw the view tests leave out is drawn when a 'world' or 'once' entry takes it, g_drawset_culled)
                const bool ds = drawset_pass() && !it.d->fixed_rec;
                bool culled = false;
                const int sl = static_layer || tsel >= 0 ? kNotSet : set_lod(it, layer);   // (an instance set's: the drawer's)
                if (sl == kSetNotDrawn) continue;
                const JobDraw* jd = nullptr;   // (the render jobs' draw of the item (job_draw), view 0's prepass and cascades)
                const bool by_job = sl == kNotSet && (layer == SceneInputs::kPassCullDepth || (layer >= 0 && !static_layer && tsel < 0)) &&
                                    job_draw(it, layer, jd);
                if (by_job && !jd) culled = true;
                if (!by_job && sl == kNotSet && layer < 0 && it.inst != kNoInstance && view_culled[it.inst] == 1) continue;   // (the main view's draw and view bits)
                if (!by_job && sl == kNotSet && layer < 0 && it.inst != kNoInstance && view_culled[it.inst]) culled = true;   // (the main view's near and side planes)
                if (!by_job && sl == kNotSet && layer < 0 && port_shape_culled(it, depth_queues)) culled = true;   // (region E2's lists)
                // (the water planes' depth programs are drawn by pass_fog_prepass_depth 0x8028a7f0 ("Depth For FogPrePass",
                // key FogPrePass::OpaWaterDepth, Model program 82d6442d) into its own cleared depth, not by the prepass (pass
                // key 5): verify_hf_batch15 draws fs 8c76bc51 only in rt 32's #4196 (D). In the prepass their depth hid the
                // river bed from the colour pass, so the half-size colour the water refracts held the clear colour)
                if (layer < 0 && it.water) continue;
                // (the casters' filters are the shadow passes' (layer >= 0); the main view's prepass draws every opaque draw
                // that has a prepass draw, as its colour draw tests EQUAL against it (model.cpp))
                if (layer >= 0 && (static_layer ? !it.d->static_caster : !it.d->cascade_caster)) continue;
                // (with the static depth shadow, the cascades leave out the Bakeable actors (I: the
                // Kokiri capture's cascades hold only the others: plants, billboard trees, signs, Link))
                if (!static_layer && layer >= 0 && stat && tsel < 0 && instances[it.inst].static_cascade_skip) continue;
                // (cull_cpu_shapes 0x8009bb80's per-cascade test (0x800a0464..0x800a069c), gsys::TestCascadeSphere:
                // the record is in cascade k when its bit k is set. The sphere: the shape's record
                // [[model+0x100] + shape x 0x70 + 0x38], shape_sphere_world_update's through the model's matrix buffer
                // (GpuModel::shape_rec), the placed record for an instanced model too (STOPGAP(cascade-cull-instanced):
                // its template's record dropped shapes the game draws in verify_hf_batch15's cascades); Draw::fixed_rec:
                // the terrain's record, its template's bones (terrain.cpp). T: Instance::cascade_t (the model's cascade
                // bits & the variant byte e+5). With F+0x2b0 == 2 (see F) the multi-part branch (cascade_box_test over
                // the part boxes) is not taken)
                if (!by_job && sl == kNotSet && tsel < 0 && !static_layer && layer >= 0 && sun && it.inst != kNoInstance && (it.d->fixed_rec || it.d->sphere[3] >= 0)) {
                    const Instance& in = instances[it.inst];
                    uint32_t bits = 0;
                    {
                        float rec[4];
                        const bool have = it.d->fixed_rec ? (std::copy(it.d->rec, it.d->rec + 4, rec), true) : it.m->shape_rec(it.d->shape, in.world, rec);
                        // (T: Instance::cascade_t, the model's cascade bits & e+5, when the model's shapes reached the
                        // per-shape test this frame (cascade_mask_given). With the view record's b[VR+0x1b] bit 4 clear
                        // (the model's F = a1 & h[model+0x10] has bit 8 clear) the per-shape test is not run: the record
                        // mask is e+5 & S, S = (VR+0x1b bit 6 ? 0x20 | (w[VR+0x10] >> 5 & 0xf) : 0) |
                        // (w[VR+0x10] >> 5 & 0x10) (cull_cpu_shapes 0x800a0444..0x800a0460), also for a model whose
                        // per-shape cache was reused (Instance::cascade_e5_given: e+5 of every shape item, view 0). A
                        // model with no view record while the frame has some left cull_cpu_shapes before the view loop
                        // (0x800a0000 / 0x800a0010): no shadow records, no cascade draws, STOPGAP(cascade-no-view-record)
                        // (which exit is not named). An instanced model's instances (Instance::template_matrices): one
                        // model, one view record and e+5 for all of them, the instances split over the cascades by the
                        // instance cull: the sphere test per instance with T = S & 0xf, STOPGAP(cascade-cull-instanced).
                        // Else (the zoo) all three cascades, STOPGAP(cascade-mask-t))
                        uint32_t T = 0x7;
                        bool test = true;
                        const auto S_of = [](uint32_t r1b, uint32_t r10) {
                            return ((r1b & 0x40) ? 0x20u | ((r10 >> 5) & 0xf) : 0u) | ((r10 >> 5) & 0x10);
                        };
                        const auto pc_it = cull_go && !it.d->fixed_rec ? cull_port_results().find(it.inst) : cull_port_results().end();
                        const auto ps_it = cull_go && !it.d->fixed_rec ? port_shapes.find(it.inst) : port_shapes.end();
                        if (ps_it != port_shapes.end()) {
                            // (region E2's cascade records for the shape (pass_queue_index: queue 4): their masks, bit k
                            // cascade k; none: no cascade)
                            bits = it.d->shape < ps_it->second.cascade.size() ? ps_it->second.cascade[it.d->shape] : 0, test = false;
                        } else if (pc_it != cull_port_results().end()) {
                            // (the port's view loop: cull_cpu_shapes_shape_lists' shadow record from its view 0 record and
                            // prepare's e+5 (0x800a0444..0x800a069c): w21 = e+5 & S, the sphere test with T = S & 0xf & e+5
                            // when b[VR+0x1b] bit 4 and w21 bit 5; no record: no shadow record)
                            const PortCullResult& pr = pc_it->second;
                            const uint32_t e5 = it.d->shape < pr.e5.size() ? pr.e5[it.d->shape] : 0;
                            const uint32_t Sp = S_of(pr.flags, pr.mask);
                            bits = pr.record ? e5 & Sp : 0, test = false;
                            if (pr.record && (pr.flags & 0x10) && (bits & 0x20)) {
                                T = Sp & 0xf & e5;
                                bits = (bits & 0x30) | (!cA.pSets ? 0u : have ? gsys::TestCascadeSphere(cA, 1.0f, 0, rec, T, 0) : T);
                            }
                        } else if (!it.d->fixed_rec && in.cascade_mask_given) {
                            const bool known = it.d->shape < in.cascade_t.size();
                            T = known ? in.cascade_t[it.d->shape] : 0x7;
                            if (known && !(in.cascade_r1b & 0x10)) bits = in.cascade_e5[it.d->shape] & S_of(in.cascade_r1b, in.cascade_r10), test = false;
                        } else if (!it.d->fixed_rec && !in.template_matrices && in.view_record_given && in.cascade_e5_given &&
                                   !(in.vr_1b & 0x10) && it.d->shape < in.cascade_e5.size()) {
                            bits = in.cascade_e5[it.d->shape] & S_of(in.vr_1b, (uint32_t)in.vr_10), test = false;
                        } else if (!it.d->fixed_rec && in.view_record_given) {
                            // (an instanced model; else a view record without e+5, or with bit 4 and no per-shape
                            // masks: the sphere test with T = S & 0xf)
                            T = S_of(in.vr_1b, (uint32_t)in.vr_10) & 0xf;
                        } else if (!it.d->fixed_rec && view_records_given) {
                            bits = 0, test = false;
                        }
                        if (test) bits = !cA.pSets ? 0u : have ? gsys::TestCascadeSphere(cA, 1.0f, 0, rec, T, 0) : T;
                    }
                    if (!(bits >> layer & 1)) culled = true;
                }
                if (culled && !ds) continue;
                g_drawset_culled = culled;
                Item dit = sl == kNotSet ? it : set_item(it, sl);
                if (jd) dit = set_item(it, jd->lod), dit.job = jd;
                const bool drawn = draw_one(dit, it.m->depth_draws[it.d->depth[k]], layer, false) &&
                                   !(layer < 0 && it.d->prepass2 >= 0 && !draw_one(dit, it.m->depth_draws[it.d->prepass2], layer, false));
                g_drawset_culled = false;
                if (!drawn) break;
            }
            if (!static_layer && !arena.full) draw_foliage(k == 0 ? 2 : 1, layer);
            end_rendering(cb);
        };
        // (the local shadows, SceneInputs::local_shadow_draws: a light's casters into its map)
        auto local_depth_pass = [&](uint32_t i, const SceneInputs::LocalShadowDraw& d) {
            VkRenderingAttachmentInfo za{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            za.imageView = local_map_view_[i], za.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
            za.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, za.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            za.clearValue.depthStencil = {1.0f, 0};
            VkRenderingInfo zi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            zi.renderArea = {{0, 0}, {kLocalShadowSize, kLocalShadowSize}};
            zi.layerCount = 1, zi.pDepthAttachment = &za;
            begin_rendering(cb, &zi);
            pool_.bind(cb);
            fixed_state(cb, dev, kLocalShadowSize, kLocalShadowSize);
            vkCmdSetDepthBiasEnable(cb, VK_TRUE);
            vkCmdSetDepthBias(cb, d.bias_constant, 0.0f, d.bias_slope);
            uint32_t drawn = 0;
            for (const Item& it : items) {
                if (it.inst == kNoInstance) continue;
                if (std::find(d.casters.begin(), d.casters.end(), std::pair{it.inst, (uint16_t)it.d->shape}) == d.casters.end()) continue;
                if (it.d->depth[1] < 0) {
                    std::fprintf(stderr, "hr: local shadow %u: %s shape %u has no shadow draw\n", i, it.m->name.c_str(), (unsigned)it.d->shape);
                    continue;
                }
                if (!draw_one(it, it.m->depth_draws[it.d->depth[1]], kLocalLayer + (int)i, false)) break;
                drawn++;
            }
            // (grass: hr draws it by kind, not by instance. The blades are the main view's selection: one outside the screen
            // casts nothing here)
            const bool turf = std::any_of(d.casters.begin(), d.casters.end(), [&](const auto& c) {
                return c.first < instances.size() && instances[c.first].model && instances[c.first].model->name.rfind("FoliageTurf", 0) == 0;
            });
            if (turf && fol_ran)
                for (size_t ki = 0; ki < foliage_->kinds.size(); ki++) {
                    const Foliage::Kind& kind = *foliage_->kinds[ki];
                    if (kind.name.rfind("Turf", 0) != 0 || !kind.shadow) continue;
                    if (!draw_one(Item{&kind.carrier, kind.shadow, 0, kNoInstance, (int)ki}, *kind.shadow, kLocalLayer + (int)i, false)) break;
                    drawn++;
                }
            if (drawn < d.casters.size())
                for (const auto& [inst, shape] : d.casters)
                    if (std::none_of(items.begin(), items.end(), [&](const Item& it) { return it.inst == inst && it.d->shape == shape; }))
                        std::fprintf(stderr, "hr: local shadow %u: %s shape %u is not in the frame's draws\n", i,
                                     inst < instances.size() && instances[inst].model ? instances[inst].model->name.c_str() : "?", (unsigned)shape);
            end_rendering(cb);
            return drawn;
        };
        // (and the light's box over the mask: local_depth_shadow darkens G (the shadow) and B (the occlusion) in it. Neither
        // face is culled and no depth is tested: the program drops what is outside the box, and MIN is the same twice)
        auto local_resolve = [&](uint32_t i, const SceneInputs::LocalShadowDraw& d) {
            const auto prog = local_shadow_prog_.find(d.variation);
            const auto array = prim_layout_.find(&prim_arrays_->box);
            const auto mesh = prim_index_.find(&prim_meshes_->boxTriangles);
            if (prog == local_shadow_prog_.end() || array == prim_layout_.end() || mesh == prim_index_.end()) return;
            VkRenderingAttachmentInfo ma{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            ma.imageView = mask_view_, ma.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ma.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ma.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo mi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            mi.renderArea = {{0, 0}, {t_.width, t_.height}};
            mi.layerCount = 1, mi.colorAttachmentCount = 1, mi.pColorAttachments = &ma;
            begin_rendering(cb, &mi);
            pool_.bind(cb);
            fixed_state(cb, dev, t_.width, t_.height);
            const VkBool32 on = VK_TRUE;
            const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_MIN,
                                             VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_MIN};
            const VkColorComponentFlags wm = (d.write_shadow ? VK_COLOR_COMPONENT_G_BIT : 0) | (d.write_ao ? VK_COLOR_COMPONENT_B_BIT : 0);
            dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
            dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
            dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &wm);
            if (dev.caps.depth_clamp) dev.vkCmdSetDepthClampEnableEXT(cb, VK_TRUE);
            UniformBlock b3, b4;
            b3.name = "gsys_context", b4.name = "gsys_environment";
            std::vector<uint8_t> c3(scene.block_size(b3), 0), c4(scene.block_size(b4), 0);
            scene.block(b3, fc, DrawContext{}, c3);
            scene.block(b4, fc, DrawContext{}, c4);
            StageBinding lb[2];
            lb[0].blocks.emplace_back(3, d.block);
            lb[1].blocks.emplace_back(3, c3), lb[1].blocks.emplace_back(4, c4), lb[1].blocks.emplace_back(5, d.block);
            lb[1].textures = {{0, Pool::handle(local_map_id_[i], (uint32_t)shadow_sampler_)}, {1, Pool::handle(nld_id_, (uint32_t)nearest_sampler_)}};
            VertexFetch fetch[16];
            for (uint32_t k = 0; k < array->second.count; k++) {
                VertexFetch& f = fetch[k];
                f.present = nvn_plain_fetch(array->second.attr[k][0], f.format, f.code);
                f.binding = 0, f.offset = array->second.attr[k][1], f.stride = array->second.attr[k][2], f.data_off = array->second.vb;
            }
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), prog->second, lb, push);
            if (!arena.full) {
                vertex_input_and_program(cb, dev, prog->second, fetch, prim_geo_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdBindIndexBuffer(cb, prim_geo_.buffer, mesh->second.offset, VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cb, mesh->second.count, 1, 0, 0, 0);
            }
            end_rendering(cb);
        };
        // (the linear depth chain after the prepass, as pass_linear_depth_grid 0x8067d7a0
        // records it (f_8067c9a0 → f_8067a5f0): "Nld(Full)" (pass_linear_depth, mode 2, when flags [x23+4] bit 0;
        // 0x8067a710), then f_8067a850 (0x8067a760 / 0x8067a7e4 / 0x8067a80c) → pass_half_nld_max: the half NLD and depth
        // from the scene depth, the quarter's from the half depth. Fullscreen draws of agl_common's programs, VS
        // 9cee381e (slot 0 the target, slot 1 the source: its size), FS slot 0 the source depth; FS c3 the
        // AglDepthBufferExView block; the half and quarter write depth too (compare ALWAYS, write on: s30 dop 7). The quarter
        // also writes its storage s0, the 0x5b40-byte work buffer the grid gather reads (CPU occlusion only: no consumer here,
        // a zeroed bounded buffer each frame). depth_ is in GENERAL here)
        bool nld_done = false;
        nld_frame_ = false;
        auto nld_chain = [&]() {
            if (!nld_full_.vs.object || !nld_half_prog_.vs.object || !nld_quarter_prog_.vs.object || arena.full) return;
            UniformBlock cb3;
            cb3.name = "gsys_context";
            std::vector<uint8_t> c3(scene.block_size(cb3), 0);
            scene.block(cb3, fc, DrawContext{}, c3);
            namespace ctx = layout::context;
            // (AglDepthBufferExView, 0x3c0 bytes (the s30 capture's 0x124c30000): +0 m22 (byte-identical),
            // +0x240 the view 3x4 (m22 +0x40), +0x270 the projection (m22 +0xa0), +0x2e0 / +0x2f0 the full and half sizes,
            // +0x300 mOcclusionDivideNum (STOPGAP(occlusion-divide): u32 32, 18, then 1/32, 1/18 as captured; its writer is U), which the quarter
            // reads. The rest (the reprojection +0x2b0, the smaller levels) no program here reads: zeros)
            std::vector<uint8_t> view(0x3c0, 0);
            if (ctx::frustum_depth + 0x240 <= c3.size()) {
                std::memcpy(view.data(), c3.data() + ctx::frustum_depth, 0x240);
                std::memcpy(view.data() + 0x240, c3.data() + ctx::frustum_depth + 0x40, 0x30);
                std::memcpy(view.data() + 0x270, c3.data() + ctx::frustum_depth + 0xa0, 0x40);
            }
            const uint32_t hw = std::max(1u, t_.width / 2), hh = std::max(1u, t_.height / 2), qw = std::max(1u, t_.width / 4), qh = std::max(1u, t_.height / 4);
            {
                const float sz[8] = {(float)t_.width, (float)t_.height, 1.0f / t_.width, 1.0f / t_.height, (float)hw, (float)hh, 1.0f / hw, 1.0f / hh};
                std::memcpy(view.data() + 0x2e0, sz, sizeof sz);
                const uint32_t dn[2] = {32, 18};
                const float inv[2] = {1 / 32.0f, 1 / 18.0f};
                std::memcpy(view.data() + 0x300, dn, 8), std::memcpy(view.data() + 0x308, inv, 8);
            }
            StageBinding::Storage work;
            work.bytes.assign(0x5b40, 0);
            {
                const Arena::A w = arena.alloc(work.bytes.size());   // (zeroed; its own allocation: the quarter writes it)
                work.guest = w.guest, work.placed = true;
            }
            if (arena.full) return;
            const uint32_t near_s = (uint32_t)nearest_sampler_;
            struct Pass {
                const Program* p;
                VkImage color, depth;
                VkImageView color_view, depth_view;
                uint32_t w, h;
                int out_id, src_id;
            };
            const Pass passes[3] = {{&nld_full_, nld_.image, VK_NULL_HANDLE, nld_view_, VK_NULL_HANDLE, t_.width, t_.height, nld_id_, depth_id_},
                                    {&nld_half_prog_, nld_half_.image, depth_half_.image, nld_half_view_, depth_half_view_, hw, hh, nld_half_id_, depth_id_},
                                    {&nld_quarter_prog_, nld_quarter_.image, depth_quarter_.image, nld_quarter_view_, depth_quarter_view_, qw, qh, nld_quarter_id_,
                                     depth_half_id_}};
            for (int k = 0; k < 3 && !arena.full; k++) {
                const Pass& P = passes[k];
                barrier(cb, P.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                if (P.depth)
                    barrier(cb, P.depth, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
                VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                ca.imageView = P.color_view, ca.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                ca.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                da.imageView = P.depth_view, da.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                da.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                ri.renderArea = {{0, 0}, {P.w, P.h}};
                ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
                if (P.depth) ri.pDepthAttachment = &da;
                begin_rendering(cb, &ri);
                pool_.bind(cb);
                fixed_state(cb, dev, P.w, P.h);
                if (P.depth) vkCmdSetDepthTestEnable(cb, VK_TRUE), vkCmdSetDepthWriteEnable(cb, VK_TRUE), vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_ALWAYS);
                const VkColorComponentFlags all_c = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
                dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &all_c);
                StageBinding sb[2];
                sb[0].textures = {{0, Pool::handle(P.out_id, near_s)}, {1, Pool::handle(P.src_id, near_s)}};
                sb[1].textures = {{0, Pool::handle(P.src_id, near_s)}};
                sb[1].blocks.emplace_back(3, view);
                if (k == 2) sb[1].storage.emplace_back(0, &work);
                VertexFetch qf[16];
                quad_fetch(qf);
                uint8_t push[kPushBytes] = {};
                bind_banks(arena, zero.addr, pool_.window_table(), *P.p, sb, push);
                if (!arena.full) {
                    vertex_input_and_program(cb, dev, *P.p, qf, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDraw(cb, 6, 1, 0, 0);
                }
                end_rendering(cb);
                barrier(cb, P.color, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                if (P.depth)
                    barrier(cb, P.depth, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
            nld_done = !arena.full;
            nld_frame_ = nld_done;
        };
        // (stage 9's pass_ssao_chain 0x802a0590, when the SSAO object's +0x1e8 is 1
        // (here: the scene's SSAO param on, SceneInputs::ssao): ssao_compute_detect over the half linear depth into
        // ssao_[0], then ssao_compute_gaussian V, H, V, H ping-ponging ssao_[0] / ssao_[1], the last into ssao_[2] (the s30
        // capture's #3584, #3585, #3583). u1 Dynamic {960, 540, 1/960, 1/540} (ubo_ring_16mb at 0x802a0634, the half target's
        // size); detect's u0 Detect (0x2c0, the SSAO object itself, ubo_object_bind_uniform(x0 = the object)): the SSAO
        // param fields (AlchemyRadius r and 1/r², AlchemyMaxRadius, AlchemyBias, the spiral's turns by the
        // sample count (gsys::SsaoDetectUniform), AlchemyDetectionIntensity, AlchemyDensity, AlchemySamplePairNum and its inverse, ScalableMipBias,
        // ScalableNumMipDepth, AoFar, ScalablePowerExponent; the name / value match is I, the packing function U), m22 at
        // 0x40, (-a t, -t) at 0x280, (0, 0) at 0x288. The blur pairs: BlurNum (2 in both captures' files and 2 pairs in both
        // captures; the loop's bound in pass_ssao_chain is I))
        auto ssao_chain = [&]() {
            ssao_frame_ = false;
            const SceneInputs::Ssao* sp = scene.ssao_params();
            if (!ssao_ready_ || !sp || !sp->on || !nld_done || arena.full) return;
            const SceneInputs::Ssao& S = *sp;
            UniformBlock cb3;
            cb3.name = "gsys_context";
            std::vector<uint8_t> c3(scene.block_size(cb3), 0);
            scene.block(cb3, fc, DrawContext{}, c3);
            namespace ctx = layout::context;
            const uint32_t hw = std::max(1u, t_.width / 2), hh = std::max(1u, t_.height / 2);
            std::vector<uint8_t> detect(0x2c0, 0), dyn(0x100, 0);
            {
                gsys::SsaoDetectUniform u;
                u.SetRadius(S.radius);
                u.SetSampleCount(S.sample_pairs);
                u.unk008 = S.max_radius, u.unk00c = S.bias, u.unk014 = S.detect_intensity, u.unk018 = S.density;
                u.unk024 = (float)S.mip_bias, u.unk028 = (float)S.num_mip_depth, u.unk02c = S.ao_far, u.unk030 = S.power_exponent;
                std::memcpy(detect.data(), &u, offsetof(gsys::SsaoDetectUniform, view));
                float at = 0, tt = 0;
                if (ctx::frustum_depth + 0x240 <= c3.size()) {
                    std::memcpy(detect.data() + 0x40, c3.data() + ctx::frustum_depth, 0x240);
                    std::memcpy(&at, c3.data() + ctx::frustum_depth + 0x30, 4), std::memcpy(&tt, c3.data() + ctx::frustum_depth + 0x34, 4);
                }
                const float sc[4] = {-at, -tt, 0, 0};
                std::memcpy(detect.data() + 0x280, sc, sizeof sc);
                const float dy[4] = {(float)hw, (float)hh, 1.0f / hw, 1.0f / hh};
                std::memcpy(dyn.data(), dy, sizeof dy);
            }
            constexpr uint32_t kUbo = 0x10000;
            auto place = [&](const std::vector<uint8_t>& bytes) {
                Arena::A a = arena.alloc(kUbo);
                std::memcpy(a.map, bytes.data(), bytes.size());
                return a;
            };
            const Arena::A ad = place(detect), ay = place(dyn);
            if (arena.full) return;
            auto U = [&](uint32_t slot, const Arena::A& a, size_t size) { return ComputeBinding::Ubo{slot, a.guest, (uint32_t)size, a.addr, kUbo}; };
            const uint32_t lin = (uint32_t)clamp_sampler_;
            bool ok = true;
            auto run = [&](const ComputeProgram& p, const ComputeBinding& b, int out) {
                if (!ok) return;
                const uint32_t grid[3] = {(hw + p.local[0] - 1) / p.local[0], (hh + p.local[1] - 1) / p.local[1], 1};
                barrier(cb, ssao_[out].image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
                uint8_t push[kPushBytes] = {};
                if (!bind_compute(arena, zero.addr, pool_.window_table(), p, b, grid, push)) return void(ok = false);
                pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                dev.vkCmdBindShadersEXT(cb, 1, &stage, &p.cs.object);
                pool_.push(cb, push, kPushBytes);
                vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
                barrier(cb, ssao_[out].image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                        VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            };
            {
                ComputeBinding b;
                b.ubo = {U(0, ad, detect.size()), U(1, ay, dyn.size())};
                b.tex = {{0, Pool::handle(nld_half_id_, lin)}};
                b.img = {{0, (uint32_t)ssao_img_[0]}};
                run(ssao_detect_, b, 0);
            }
            int src = 0;
            for (uint32_t pair = 0; pair < S.blur_num && ok; pair++)
                for (int dir = 0; dir < 2 && ok; dir++) {
                    const bool last = pair + 1 == S.blur_num && dir == 1;
                    const int dst = last ? 2 : 1 - src;
                    ComputeBinding b;
                    b.ubo = {U(0, ay, dyn.size())};
                    b.tex = {{0, Pool::handle(ssao_tex_[src], lin)}};
                    b.img = {{0, (uint32_t)ssao_img_[dst]}};
                    run(ssao_blur_[dir], b, dst);
                    src = dst;
                }
            ssao_frame_ = ok && src == 2 && !arena.full;
        };
        // (the screen-space shadow, pass_scene_pipeline's f_8065e9a0 (recorded at 0x8066151c / 0x80661534, before the mask
        // merge), when bit 0 of [[scene+0xc08]+0x318] is set (SceneInputs::ss_shadow). The context block is
        // screen_space_shadow_view_update f_8034eff0's, from the main camera (V its view 3x4, P its projection, near, far: the
        // frame's gsys_context words) and L the main light's +0x198, its travel direction; the size block is f_8065e9a0's
        // (0x8065eea4..0x8065eef4) with the light's screen position the same function computes. One dispatch,
        // ((w + 15) >> 4, (h + 7) >> 3, 1), the scene depth at t0 and ss_ at i0)
        auto ss_chain = [&]() {
            ss_frame_ = false;
            const SceneInputs::SsShadow* sp = scene.ss_shadow();
            if (!ss_ready_ || !sp || !shadow_merge_ss_.vs.object || arena.full) return;
            UniformBlock cb3;
            cb3.name = "gsys_context";
            std::vector<uint8_t> c3(scene.block_size(cb3), 0);
            scene.block(cb3, fc, DrawContext{}, c3);
            namespace ctx = layout::context;
            float V[12], P[16], nf[2];
            std::memcpy(V, c3.data() + ctx::matrices__view, sizeof V);
            std::memcpy(P, c3.data() + ctx::matrices__proj, sizeof P);
            std::memcpy(nf, c3.data() + ctx::depth_params__near, 4), std::memcpy(nf + 1, c3.data() + ctx::depth_params__far, 4);
            const SsShadowBlocks blocks = ss_shadow_blocks(*sp, V, P, nf[0], nf[1], t_.width, t_.height);
            const std::vector<uint8_t>&cc = blocks.context, &sz = blocks.size;
            constexpr uint32_t kUbo = 0x10000;
            auto place = [&](const std::vector<uint8_t>& bytes) {
                Arena::A a = arena.alloc(kUbo);
                if (!arena.full) std::memcpy(a.map, bytes.data(), bytes.size());
                return a;
            };
            const Arena::A ac = place(cc), as = place(sz);
            if (arena.full) return;
            ComputeBinding b;
            b.ubo = {ComputeBinding::Ubo{0, ac.guest, (uint32_t)cc.size(), ac.addr, kUbo}, ComputeBinding::Ubo{1, as.guest, (uint32_t)sz.size(), as.addr, kUbo}};
            b.tex = {{0, Pool::handle(depth_id_, (uint32_t)ss_depth_sampler_)}};
            b.img = {{0, (uint32_t)ss_img_}};
            const ComputeProgram& p = ss_prog_;
            const uint32_t grid[3] = {(t_.width + 15) >> 4, (t_.height + 7) >> 3, 1};
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            barrier(cb, ss_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            uint8_t push[kPushBytes] = {};
            if (!bind_compute(arena, zero.addr, pool_.window_table(), p, b, grid, push)) return;
            pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
            const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
            dev.vkCmdBindShadersEXT(cb, 1, &stage, &p.cs.object);
            pool_.push(cb, push, kPushBytes);
            vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
            barrier(cb, ss_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            ss_frame_ = !arena.full;
            ss_words_.assign(cc.begin(), cc.end()), ss_words_.insert(ss_words_.end(), sz.begin(), sz.end());
        };
        if (static_pass) {   // (the static maps only: fine then coarse, the depthshadow programs (slot 8))
            for (VkImage im : {static_fine_.image, static_coarse_.image})
                barrier(cb, im, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            depth_pass(static_fine_view_, StaticShadow::kFine, StaticShadow::kFine, 1.0f, 1, SunShadow::kCascades);
            if (!arena.full) depth_pass(static_coarse_view_, StaticShadow::kCoarse, StaticShadow::kCoarse, 1.0f, 1, SunShadow::kCascades + 1);
            for (VkImage im : {static_fine_.image, static_coarse_.image})
                barrier(cb, im, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            return;
        }
        if (foliage_ && !foliage_->empty() && dev.caps.mesh && task_prep_) foliage_compute();
        // (the sky: pass_sky_lut 0x802a1ab0 (from pass_vegetation_compute 0x802910a0 +0x61c, sky_bake_on_demand_gate 0x80291850) for the main sky's view set 0, then
        // exposure_record_pass 0x80291ab0's sky_analyze. The gates as the code leaves them for a scene with a sky: [sky+0xbc0]
        // = 0x1130060 from sky_lut_set_construct (0x80cfcadc) with bits 0-2 (their writer is not found: the four captures all
        // bake, I), bit 16 cleared by sky_bake_on_demand_gate after its first bake; the set's bytes +0, +1 = 1
        // (sky_lut_set_setup). The cube sky [scene+0xca0] is not made: the zoo has no cube pass)
        // (ZOO-ONLY: an analysis translated with ordered float adds (translate.h) adds into `slots`, one slot a
        // subgroup; this sums the slots into the record's first `bytes` in slot order (shaders/slot_sum.comp), after the
        // analysis and before the record's readers. ZOO_NO_ORDERED_ADDS=1: the analyses add into the record directly, in
        // the order the GPU gives (a debugging aid))
        static const bool ordered_adds = std::getenv("ZOO_NO_ORDERED_ADDS") == nullptr;
        auto slots_for = [&](const ComputeProgram& c, const uint32_t grid[3]) {
            return c.ordered_adds && ordered_adds ? grid[0] * grid[1] * grid[2] * c.slots_per_group : 0u;
        };
        auto slot_sum = [&](const Arena::A& rec, const Arena::A& slots, uint32_t nslots, uint32_t bytes) {
            mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            struct {
                VkDeviceAddress rec, slots;
                uint32_t words, nslots, slot_words, pad;
            } q{rec.addr, slots.addr, bytes / 4, nslots, kSlotBytes / 4, 0};
            const VkShaderStageFlagBits cs = VK_SHADER_STAGE_COMPUTE_BIT;
            dev.vkCmdBindShadersEXT(cb, 1, &cs, &slot_sum_);
            pool_.push(cb, &q, sizeof q);
            vkCmdDispatch(cb, (q.words + 63) / 64, 1, 1);
        };
        sky_frame_ = false;
        // (gsys_user1, the exposure record: exposure_light_readback zeroes its +0x30..+0x8f and the analyses add into it
        // (sky_analyze +0x30..+0x6c, cube_map_probe_analyze +0x80..+0x8c); placed here unshared
        // (the dispatches write it) for every later draw, once)
        Arena::A user1{};
        bool user1_placed = false;
        auto place_user1 = [&]() {
            if (user1_placed) return true;
            const size_t n = scene.storage_size("gsys_user1");
            if (arena.full || n < 0x90) return false;
            StageBinding::Storage& st = storage["gsys_user1"];
            st.bytes.assign(n, 0);
            scene.storage("gsys_user1", st.bytes);
            std::memset(st.bytes.data() + 0x30, 0, 0x60);
            user1 = arena.alloc(n);
            if (arena.full) return false;
            std::memcpy(user1.map, st.bytes.data(), n), st.guest = user1.guest, st.placed = true;
            return user1_placed = true;
        };
        const SceneInputs::Sky* sky = sky_ready_ && !arena.full ? scene.sky() : nullptr;
        if (sky && sky_vol_src_ == sky->volume) {
            // (the bake: dims c3 and atmosphere c4 for both stages, the 3D LUT at the fragment stage's location 0 (agl slot
            // 4), trilinear and clamped (sampler 258); blend off, depth off, back faces culled (the capture's cull 2))
            barrier(cb, sky_lut_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            const std::vector<uint8_t> dims(sky->dims, sky->dims + sizeof sky->dims), atm(sky->atmosphere, sky->atmosphere + sizeof sky->atmosphere);
            StageBinding sb[2];
            for (StageBinding& b : sb) b.blocks = {{3, dims}, {4, atm}};
            sb[1].textures = {{0, Pool::handle(sky_vol_id_, (uint32_t)clamp_sampler_)}};
            VkRenderingAttachmentInfo la{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            la.imageView = sky_lut_view_, la.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            la.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, la.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo li{VK_STRUCTURE_TYPE_RENDERING_INFO};
            li.renderArea = {{0, 0}, {256, 256}};
            li.layerCount = 1, li.colorAttachmentCount = 1, li.pColorAttachments = &la;
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), sky_bake_, sb, push);
            if (!arena.full) {
                begin_rendering(cb, &li);
                pool_.bind(cb);
                fixed_state(cb, dev, 256, 256);
                vkCmdSetCullMode(cb, VK_CULL_MODE_BACK_BIT);
                VertexFetch tf[16];
                tri_fetch(tf);
                vertex_input_and_program(cb, dev, sky_bake_, tf, tri_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdDraw(cb, 3, 1, 0, 0);
                end_rendering(cb);
                barrier(cb, sky_lut_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
            // (sky_analyze (exposure_record_pass 0x80291ab0): exposure_light_readback zeroes the record's +0x30..+0x8f and the analyses
            // add into it; the cube's analysis (+0x80..) is not run, its words stay as SceneInputs gives them. The record
            // is the frame's gsys_user1, placed here unshared (the dispatch writes it) for every later draw)
            const size_t n = scene.storage_size("gsys_user1");
            if (place_user1()) {
                const uint32_t grid[3] = {1, 1, 1};
                const uint32_t nslots = slots_for(sky_analyze_, grid);
                const Arena::A rec = user1, lb = arena.alloc(256), slots = nslots ? arena.alloc(size_t(nslots) * kSlotBytes) : Arena::A{};
                if (!arena.full) {
                    std::memcpy(lb.map, sky->light, sizeof sky->light);
                    ComputeBinding b;
                    b.ubo = {{0, lb.guest, 0x40, lb.addr, 256}};
                    b.ssbo = {{0, rec.guest, (uint32_t)n}};
                    if (nslots) b.ssbo[0] = {(uint32_t)sky_analyze_.ordered_binding, slots.guest, nslots * kSlotBytes};
                    b.tex = {{0, Pool::handle(sky_lut_id_, (uint32_t)clamp_sampler_)}};
                    uint8_t cpush[kPushBytes] = {};
                    if (bind_compute(arena, zero.addr, pool_.window_table(), sky_analyze_, b, grid, cpush)) {
                        pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                        const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                        dev.vkCmdBindShadersEXT(cb, 1, &stage, &sky_analyze_.cs.object);
                        pool_.push(cb, cpush, kPushBytes);
                        vkCmdDispatch(cb, 1, 1, 1);
                        if (nslots) slot_sum(rec, slots, nslots, 0x90);
                        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                        mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_WRITE_BIT;
                        mb.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT;
                        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                        vkCmdPipelineBarrier2(cb, &di);
                        sky_frame_ = true;
                        sky_rec_map = rec.map + 0x30;
                    }
                }
            }
        }
        // (c13 NnVfx3ViewParam of a view from its camera block c3 and its viewport w x h: draw_method_dispatch's header (+0x20
        // 0.1, 1000; +0x30 pi/2, pi/2, 0, 0.001, the 0x1c8 tail cleared), f_8027d040 (0x8027cc1c) from the view rows, the
        // projection, the viewport max(int(w), 1) x max(int(h), 1) and near / far, then f_8027cde0 (0x8027cc30): +0x30 =
        // [[sys+0x1030]+0x22d0], +0x34 = the fovy; +0x200 = f_812bb500(out, 0x200) (a hash; not written here: 0))
        auto vfx_c13 = [&](const std::vector<uint8_t>& c3, uint32_t w, uint32_t h) {
            namespace ctx = layout::context;
            std::vector<uint8_t> c13(0x210, 0);
            {
                float V[16] = {}, P[16];
                std::memcpy(V, c3.data() + ctx::matrices__view, 48);
                V[15] = 1;
                std::memcpy(P, c3.data() + ctx::matrices__proj, 64);
                float nf[2], fovy;
                std::memcpy(nf, c3.data() + ctx::depth_params__near, 4), std::memcpy(nf + 1, c3.data() + ctx::depth_params__far, 4);
                std::memcpy(&fovy, c3.data() + ctx::depth_params__fovy, 4);
                auto mul = [](const float* a, const float* b, float* o) {
                    for (int r = 0; r < 4; r++)
                        for (int c = 0; c < 4; c++) {
                            float x = 0;
                            for (int k = 0; k < 4; k++) x += a[4 * r + k] * b[4 * k + c];
                            o[4 * r + c] = x;
                        }
                };
                auto inv = [](const float* m, float* o) {   // (a general 4x4 inverse, double: I, the game's is SIMD frecpe / frecps)
                    double a[4][8];
                    for (int r = 0; r < 4; r++)
                        for (int c = 0; c < 8; c++) a[r][c] = c < 4 ? m[4 * r + c] : (c - 4 == r);
                    for (int c = 0; c < 4; c++) {
                        int pv = c;
                        for (int r = c + 1; r < 4; r++)
                            if (std::fabs(a[r][c]) > std::fabs(a[pv][c])) pv = r;
                        for (int k = 0; k < 8; k++) std::swap(a[c][k], a[pv][k]);
                        const double d = a[c][c] != 0 ? a[c][c] : 1e-30;
                        for (int k = 0; k < 8; k++) a[c][k] /= d;
                        for (int r = 0; r < 4; r++)
                            if (r != c) {
                                const double f = a[r][c];
                                for (int k = 0; k < 8; k++) a[r][k] -= f * a[c][k];
                            }
                    }
                    for (int r = 0; r < 4; r++)
                        for (int c = 0; c < 4; c++) o[4 * r + c] = (float)a[r][c + 4];
                };
                auto put_cm = [&](uint32_t off, const float* m) {   // (column-major: column j at off + 16 j)
                    for (int c = 0; c < 4; c++)
                        for (int r = 0; r < 4; r++) std::memcpy(c13.data() + off + 16 * c + 4 * r, &m[4 * r + c], 4);
                };
                auto putf = [&](uint32_t off, std::initializer_list<float> v) {
                    uint32_t o = off;
                    for (float x : v) std::memcpy(c13.data() + o, &x, 4), o += 4;
                };
                float PV[16], IV[16], IP[16], IPV[16], R[16];
                mul(P, V, PV), inv(V, IV), inv(P, IP), inv(PV, IPV);
                // (+0x1c0: the inverse view's rotation, its translation 0 (the HF capture's +0x1c0 equals +0x100's 3x3))
                std::memcpy(R, IV, sizeof R);
                R[3] = R[7] = R[11] = 0;
                putf(0x00, {IV[3], IV[7], IV[11], 0});
                {
                    const float x = -V[8], y = -V[9], z = -V[10], l2 = (x * x + z * z) + y * y;
                    const float k = l2 > 0 ? 1 / std::sqrt(l2) : 0;   // (I: the game's frsqrte + two frsqrts steps)
                    putf(0x10, {x * k, y * k, z * k, 0});
                }
                putf(0x20, {nf[0], nf[1]});
                const uint32_t vp[2] = {w, h};
                std::memcpy(c13.data() + 0x28, vp, 8);
                // (+0x30: [[sys+0x1030]+0x22d0], writer not traced: STOPGAP(vfx-c13-30), the HF capture's 0x3fc8f5c3 (1.57))
                uint32_t w30 = 0x3fc8f5c3u;
                std::memcpy(c13.data() + 0x30, &w30, 4);
                putf(0x34, {fovy, (float)w / (float)h, 0.001f});
                put_cm(0x40, V), put_cm(0x80, P), put_cm(0xc0, PV), put_cm(0x100, IV), put_cm(0x140, IP), put_cm(0x180, IPV), put_cm(0x1c0, R);
            }
            return c13;
        };
        // (one vfx emitter draw (set_vfx) into the bound target: the pair of the fog pre-pass (cube false: two colour
        // attachments, gsys's blend) or an env cube face (cube true: one attachment, the file's blend). c3 / c4 / c13 the
        // view's camera, environment and NnVfx3ViewParam blocks. false: the arena is full)
        auto vfx_draw = [&](const VfxGpu& g, const std::vector<uint8_t>& hc3, const std::vector<uint8_t>& c4, const std::vector<uint8_t>& c13,
                            bool cube) -> bool {
            const VfxDraw& d = g.d;
            const uint32_t lin_s = (uint32_t)clamp_sampler_;
            const uint32_t black = Pool::handle(neutral_id_[(int)Neutral::Black], lin_s);
            // (render state: the file's (vfx_particle_renderer_res_init) enable, depth and cull: DisplaySurfaceType 0
            // none, 1 back, 2 front culled; IsZBufferTestEnabled, ZBufferTestPassType 5 = LEQUAL, IsZBufferWriteEnabled.
            // The blend equation is gsys's, not the file's: vfx_renderer_draw_setup 0x805e5a30 runs the system
            // callbacks' slot +0x140 last, vfx_gsys_blend_override 0x80038110, which for the pair's draws (DrawPass 3,
            // and DrawPass 5 with a fog target) binds state k of vfx_gsys_blend_states_init 0x80880160 on both targets:
            // k 0 colour SRC_ALPHA / 1 - SRC_ALPHA, alpha ZERO / 1 - SRC_ALPHA (the alpha becomes the transmittance
            // the composite f_802a7380 weights the scene colour with); k 1 colour SRC_ALPHA / ONE, alpha ZERO / ONE;
            // k 4 (instance flag 6) ONE / ONE MAX, alpha ONE / ONE MIN. STOPGAP(vfx-blend-flag): k = 1 when the
            // file's BlendType is 1 (flag 5 taken to follow it), else 0; flag 6 never set)
            // In an env cube face (scene_listener_draw 0x80279e10 -> draw_method_dispatch, DrawPass mask 0x20, variation 1)
            // there is no fog target and the file's state stands (vfx.md "Render state": BlendType 0 normal, 1 additive,
            // 2 subtractive, 3 multiply, 4 screen, 5 premultiplied; the HF capture's face 1: 54 draws, every one
            // SRC_ALPHA / 1 - SRC_ALPHA ADD, LEQUAL without write, the file's cull. The table gives no alpha factors for 3
            // and 4: the face target (R11G11B10) has no alpha, so they keep the target's)
            if (cube) {
                using F = VkBlendFactor;
                const int bt = d.blend_type;
                const VkColorBlendEquationEXT fe =
                    bt == 1   ? VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_SRC_ALPHA, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, F::VK_BLEND_FACTOR_ONE, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD}
                    : bt == 2 ? VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_SRC_ALPHA, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_REVERSE_SUBTRACT, F::VK_BLEND_FACTOR_ONE, F::VK_BLEND_FACTOR_ONE,
                                                        VK_BLEND_OP_REVERSE_SUBTRACT}
                    : bt == 3 ? VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_ZERO, F::VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_OP_ADD, F::VK_BLEND_FACTOR_ZERO, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD}
                    : bt == 4 ? VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, F::VK_BLEND_FACTOR_ZERO, F::VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD}
                    : bt == 5 ? VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_ONE, F::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, F::VK_BLEND_FACTOR_ONE, F::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
                                                        VK_BLEND_OP_ADD}
                              : VkColorBlendEquationEXT{F::VK_BLEND_FACTOR_SRC_ALPHA, F::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, F::VK_BLEND_FACTOR_ONE,
                                                        F::VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD};
                const VkBool32 fen = d.blend_enabled != 0;
                const VkColorComponentFlags fwm = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &fen);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &fe);
                dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &fwm);
            }
            VkBool32 en[2] = {VK_TRUE, VK_TRUE};
            const VkColorBlendEquationEXT eq = d.blend_type == 1
                ? VkColorBlendEquationEXT{VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD}
                : VkColorBlendEquationEXT{VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ZERO,
                                          VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD};
            const VkColorBlendEquationEXT eqs[2] = {eq, eq};
            const VkColorComponentFlags all_c = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            const VkColorComponentFlags wm[2] = {all_c, all_c};
            if (!cube) {
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 2, en);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 2, eqs);
                dev.vkCmdSetColorWriteMaskEXT(cb, 0, 2, wm);
            }
            static const char* const dbg = std::getenv("ZOO_VFX_DBG");   // (debug A/B: c no cull, d no depth test)
            const bool nocull = dbg && std::strchr(dbg, 'c'), nodepth = dbg && std::strchr(dbg, 'd');
            vkCmdSetCullMode(cb, nocull ? VK_CULL_MODE_NONE : d.surface == 1 ? VK_CULL_MODE_BACK_BIT : d.surface == 2 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE);
            vkCmdSetDepthTestEnable(cb, d.ztest == 1 && !nodepth), vkCmdSetDepthWriteEnable(cb, cube && d.zwrite == 1);
            // (the cube's: the file's ZBufferTestPassType through the byte table 0x0604030105020700 (Vulkan numbering); the
            // pair keeps LEQUAL)
            vkCmdSetDepthCompareOp(cb, cube && d.zfunc >= 0 && d.zfunc < 8 ? (VkCompareOp)(0x0604030105020700ull >> (8 * d.zfunc) & 0xff) : VK_COMPARE_OP_LESS_OR_EQUAL);
            StageBinding sb[2];
            StageBinding::Storage st_inst, st_rec, st_live;
            st_inst.bytes = d.instance, st_rec.bytes = d.records, st_live.bytes = d.live;
            auto blocks = [&](const std::vector<std::pair<std::string, int>>& cbs, StageBinding& b) {
                for (const auto& [n, L] : cbs) {
                    const std::vector<uint8_t>* v = n == "Env" ? &c4 : n == "Context" ? &hc3 : n == "NnVfx3ViewParam" ? &c13
                                                  : n == "NnVfx3EmitterInstanceNativeChannel" ? &d.c14
                                                  : n == "NnVfx3CustomShaderConstantBuffer3" ? &d.u7
                                                  : n == "NnVfx3CustomShaderConstantBuffer2" ? &d.u16 : nullptr;
                    if (v && !v->empty() && L >= 0) b.blocks.emplace_back((uint32_t)L + 3, *v);
                }
            };
            blocks(d.vs_cb, sb[0]), blocks(d.fs_cb, sb[1]);
            for (const auto& [n, L] : d.vs_ss) {
                StageBinding::Storage* p = n == "NnVfx3EmitterInstanceChannel" ? &st_inst : n == "NnVfx3ParticleChannel" ? &st_rec
                                         : n == "NnVfx3ParticleContext" ? &st_live : nullptr;
                if (p && !p->bytes.empty() && L >= 0) sb[0].storage.emplace_back((uint32_t)L, p);
            }
            // (the system textures by sampler name: the 3D samplers 0 / 1 / 2 = set A's AddA / MulA / ShadowA (the
            // HF capture's ids 874 / 876 / 878, the composite's), the sky's in-scatter LUT (id 726), the depth
            // buffer = the half depth (id 4709; vfx_core_texture_set from view record +0xd60, 0x8027c0fc),
            // CustomShaderTexture11 = " Depth For FogPrePass " (id 5217), the env cube; the rest black)
            auto sys_tex = [&](const std::string& n) -> uint32_t {
                if (const char* bl = std::getenv("ZOO_VFX_BLACK"); bl && std::strchr(bl, 'y')) return black;   // (debug A/B)
                if (n == "sysCustomShaderTexture3DSampler0") return Pool::handle(fog_vol_id_[kVolAddA], lin_s);
                if (n == "sysCustomShaderTexture3DSampler1") return Pool::handle(fog_vol_id_[kVolMulA], lin_s);
                if (n == "sysCustomShaderTexture3DSampler2") return Pool::handle(fog_vol_id_[kVolShadowA], lin_s);
                // (the cloud variations name it cSkyInscatter; the HF capture binds id 726 at both)
                if (n == "cSkyInScatter" || n == "cSkyInscatter") return sky_frame_ ? Pool::handle(sky_lut_id_, lin_s) : Pool::handle(neutral_id_[(int)Neutral::BlackOpaque], lin_s);
                // (in a cube face the game binds the main view's 1920x1080 depth (the HF capture's face 1: id 10069, the
                // per-core slot vfx_core_texture_set last stored); STOPGAP(cube-vfx-depth): the zoo binds depth 1, nothing
                // in front)
                if (n == "NnVfx3SamplerDepthBufferTexture")
                    return cube ? Pool::handle(neutral_id_[(int)Neutral::Depth1], (uint32_t)nearest_sampler_) : Pool::handle(depth_half_id_, (uint32_t)nearest_sampler_);
                if (n == "NnVfx3SamplerCustomShaderTexture11") return Pool::handle(fog_water_depth_id_, (uint32_t)nearest_sampler_);
                if (n == "cGSysCubeEnvMap" && cube_frame_ && cube_probe_id_ >= 0) return Pool::handle(cube_probe_id_, (uint32_t)cube_sampler_);
                return black;
            };
            // (a sampler the reflection lists without a location (-1) binds nothing)
            for (const auto& [n, L] : d.vs_smp)
                if (L >= 0) sb[0].textures.emplace_back((uint32_t)L, sys_tex(n));
            for (const auto& [n, L] : d.fs_smp) {
                if (L < 0) continue;
                uint32_t h = 0;
                bool own = false;
                for (const auto& [l2, hh2] : g.fs_tex)
                    if (l2 == L) h = hh2, own = true;
                if (const char* bl = std::getenv("ZOO_VFX_BLACK"); own && bl && std::strchr(bl, 't')) h = black;   // (debug A/B)
                sb[1].textures.emplace_back((uint32_t)L, own ? h : sys_tex(n));
            }
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), g.prog, sb, push);
            if (arena.full) return false;
            VertexFetch vf[16];
            const bool indexed = !d.indices.empty();
            for (const auto& [n, L] : d.vs_in) {
                if (L < 0 || L >= 16 || !indexed) continue;
                // (each input the variation reflects, from the mesh's stream of that name: float components)
                const auto it = g.d.streams.find(n);
                if (it == g.d.streams.end() || !g.d.vertices) continue;
                const uint32_t comps = (uint32_t)(it->second.size() / g.d.vertices);
                if (comps < 1 || comps > 4) continue;
                static const VkFormat fmt[4] = {VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32A32_UINT};
                VertexFetch& f = vf[L];
                f.present = true, f.binding = (uint32_t)L, f.offset = 0, f.stride = 4 * comps;
                f.data_off = g.stream_off.at(n);
                f.format = fmt[comps - 1];
                f.code = (uint8_t)(sp::VERTEX_CONVERT_RAW | 2 << 4 | (comps - 1) << 6);
            }
            vertex_input_and_program(cb, dev, g.prog, vf, vfx_mesh_.buffer ? vfx_mesh_.buffer : arena_.buffer, arena_.buffer, zero.addr - arena_.address, push);
            pool_.push(cb, push, kPushBytes);
            if (indexed) {
                vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                vkCmdBindIndexBuffer(cb, vfx_mesh_.buffer, g.idx_off, VK_INDEX_TYPE_UINT32);
                check_index_range("vfx mesh", std::string("vfx"), vfx_mesh_.size, g.idx_off, VK_INDEX_TYPE_UINT32, 0, (uint32_t)d.indices.size());
                vkCmdDrawIndexed(cb, (uint32_t)d.indices.size(), 1, 0, 0, 0);
            } else {
                // (the 4-vertex draws without attributes: a triangle strip, I (the drawlog does not print the
                // primitive; a quad list would have been counted apart (vk_draw.cpp R_QUADS)))
                vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
                vkCmdDraw(cb, 4, 1, 0, 0);
            }
            return true;
        };
        // (one draw of the effects' port (set_vfx_port) into the bound target (targets colour attachments, the depth
        // attachment when depth): its program, the state objects, uniform / storage ranges, textures, vertex streams and
        // indices the port bound, as the NVN layer would record them (renderer/vk_draw.cpp's rules). The pass's own blocks
        // bound before draw_method_dispatch are hr's: hc3 at c3 and c4 at c4 (the naming of the set_vfx path,
        // STOPGAP(vfx-port-pass-blocks)). A texture descriptor that is not a store texture (the engine's targets: the fog
        // volumes, the depths, the env cube, the sky LUT) binds black, STOPGAP(vfx-port-system-textures). 1 drawn, 0 skipped
        // (why counted), -1 the arena is full)
        std::map<std::string, size_t> vfx_port_skips;
        size_t vfx_port_black = 0;
        auto vfx_port_draw = [&](const VfxPortDraw& d, const std::vector<uint8_t>& hc3, const std::vector<uint8_t>& c4, uint32_t targets,
                                 bool depth) -> int {
            auto skip = [&](const char* why) {
                vfx_port_skips[why]++;
                return 0;
            };
            const auto pit = vfx_port_.programs.find(d.program);
            if (pit == vfx_port_.programs.end() || !pit->second.vs.object) return skip("program not translated");
            const Program& prog = pit->second;
            VkPrimitiveTopology topo;
            if (!vfx_port_topology(d.primitive, topo)) return skip("primitive");
            // (the vertex streams: attribute i from nvn_va_st {fmt:8, offset:19, stream:5}, its stream's nvn_vs_st {stride,
            // divisor} and the bytes bound at that stream)
            VertexFetch vf[16];
            std::map<uint32_t, VkDeviceSize> stream_off;
            const uint32_t nattr = (uint32_t)std::min<size_t>(16, d.attribs.size() / 4);
            for (uint32_t i = 0; i < nattr; i++) {
                if (!(prog.vs.loads >> i & 1)) continue;
                uint32_t w;
                std::memcpy(&w, d.attribs.data() + 4 * i, 4);
                const uint32_t fmt = w & 0xff, off = w >> 8 & 0x7ffff, s = w >> 27;
                if (8 * (size_t)(s + 1) > d.streams.size()) return skip("an attribute's stream not bound");
                uint32_t stride, divisor;
                std::memcpy(&stride, d.streams.data() + 8 * s, 4), std::memcpy(&divisor, d.streams.data() + 8 * s + 4, 4);
                const VfxPortDraw::Buffer* vb = nullptr;
                for (const VfxPortDraw::Buffer& b : d.vertex_buffers)
                    if (b.slot == (int32_t)s && !b.bytes.empty()) vb = &b;
                if (!vb) return skip("a vertex buffer not handed over");
                // (the vertices the draw reads at this stream: within the bytes, else the draw is not recorded)
                uint64_t last = 0;
                const uint64_t inst = (uint64_t)std::max(1, d.instances) + (uint64_t)std::max(0, d.base_instance);
                if (divisor) last = (inst + divisor - 1) / divisor;
                else if (d.elements) {
                    const uint32_t isz = d.index_type == 2 ? 4 : d.index_type == 1 ? 2 : 1;
                    if (d.indices.size() < (size_t)d.count * isz) return skip("indices not handed over");
                    uint32_t mx = 0;
                    for (int32_t k = 0; k < d.count; k++) {
                        uint32_t v = 0;
                        std::memcpy(&v, d.indices.data() + (size_t)k * isz, isz);
                        mx = std::max(mx, v);
                    }
                    last = (uint64_t)mx + (uint64_t)std::max(0, d.first) + 1;
                } else
                    last = (uint64_t)std::max(0, d.first) + (uint64_t)std::max(0, d.count);
                VkFormat vk;
                uint8_t code;
                if (!nvn_plain_fetch(fmt, vk, code)) return skip("a vertex format");
                const uint32_t bytes = (uint32_t)vkuFormatTexelBlockSize(vk);
                if (last && (last - 1) * stride + off + bytes > vb->bytes.size()) return skip("vertices past their buffer");
                auto so = stream_off.find(s);
                if (so == stream_off.end()) {
                    const Arena::A a = arena.alloc(vb->bytes.size());
                    if (arena.full) return -1;
                    std::memcpy(a.map, vb->bytes.data(), vb->bytes.size());
                    so = stream_off.emplace(s, a.addr - arena_.address).first;
                }
                VertexFetch& f = vf[i];
                f.present = true, f.binding = s, f.offset = off, f.stride = stride, f.data_off = so->second, f.format = vk, f.code = code;
                f.divisor = divisor;
            }
            // (the banks: per stage the pass's c3 / c4, then the ranges the port bound at NVN slot L (bank L + 3))
            StageBinding sb[2];
            std::vector<std::unique_ptr<StageBinding::Storage>> storages;
            for (int s = 0; s < 2; s++) {
                std::map<uint32_t, const std::vector<uint8_t>*> banks{{3u, &hc3}, {4u, &c4}};
                for (const VfxPortDraw::Buffer& b : d.uniforms)
                    if (b.stage == (uint32_t)s && !b.bytes.empty()) banks[(uint32_t)b.slot + 3] = &b.bytes;
                for (const auto& [k, v] : banks) sb[s].blocks.emplace_back(k, *v);
                for (const VfxPortDraw::Buffer& b : d.storages)
                    if (b.stage == (uint32_t)s && !b.bytes.empty()) {
                        storages.push_back(std::make_unique<StageBinding::Storage>());
                        storages.back()->bytes = b.bytes;
                        sb[s].storage.emplace_back((uint32_t)b.slot, storages.back().get());
                    }
                for (const VfxPortDraw::Texture& t : d.textures) {
                    if (t.stage != (uint32_t)s) continue;
                    const auto ti = vfx_port_.texture_ids.find(t.texture);
                    const auto si = vfx_port_.sampler_ids.find(t.sampler);
                    int id = ti == vfx_port_.texture_ids.end() ? -1 : ti->second;
                    if (id < 0) id = neutral_id_[(int)Neutral::Black], vfx_port_black++;
                    sb[s].textures.emplace_back((uint32_t)t.slot, Pool::handle(id, si == vfx_port_.sampler_ids.end() ? 0u : si->second));
                }
            }
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), prog, sb, push);
            if (arena.full) return -1;
            // (the state objects (renderer/api/rx_nvn.h layouts; renderer/vk_draw.cpp's translation): nvn_color_st blend_en
            // bit t, nvn_blend_st per target, nvn_chmask_st 4 bits a target, nvn_poly_st, nvn_ds_st)
            VkBool32 en[8] = {};
            VkColorBlendEquationEXT eq[8] = {};
            VkColorComponentFlags wm[8] = {};
            for (uint32_t i = 0; i < targets && i < 8; i++) {
                en[i] = (d.have & 1) && (d.color_st >> i & 1) ? VK_TRUE : VK_FALSE;
                const uint64_t b = d.blend_set >> i & 1 ? d.blend_st[i] : 0;
                eq[i] = {vfx_port_blend_factor((uint32_t)(b >> 3 & 0x7f)), vfx_port_blend_factor((uint32_t)(b >> 10 & 0x7f)), vfx_port_blend_op((uint32_t)(b >> 31 & 7)),
                         vfx_port_blend_factor((uint32_t)(b >> 17 & 0x7f)), vfx_port_blend_factor((uint32_t)(b >> 24 & 0x7f)), vfx_port_blend_op((uint32_t)(b >> 34 & 7))};
                wm[i] = d.have & 2 ? (VkColorComponentFlags)(d.chmask_st >> (4 * i) & 0xf) : (VkColorComponentFlags)0xf;
            }
            dev.vkCmdSetColorBlendEnableEXT(cb, 0, targets, en);
            dev.vkCmdSetColorBlendEquationEXT(cb, 0, targets, eq);
            dev.vkCmdSetColorWriteMaskEXT(cb, 0, targets, wm);
            if (d.have & 16) vkCmdSetBlendConstants(cb, d.blend_color);
            const uint32_t cull = d.have & 4 ? (d.polygon_st & 3) : NVN_FACE_NONE;
            vkCmdSetCullMode(cb, cull == NVN_FACE_FRONT ? VK_CULL_MODE_FRONT_BIT : cull == NVN_FACE_BACK ? VK_CULL_MODE_BACK_BIT
                                 : cull == NVN_FACE_FRONT_AND_BACK ? VK_CULL_MODE_FRONT_AND_BACK : VK_CULL_MODE_NONE);
            vkCmdSetFrontFace(cb, (d.polygon_st >> 2 & 1) == NVN_FRONT_FACE_CCW ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
            const uint32_t df = (uint32_t)(d.depth_st >> 2 & 0xf);
            vkCmdSetDepthTestEnable(cb, depth && (d.have & 8) && (d.depth_st & 1));
            vkCmdSetDepthWriteEnable(cb, depth && (d.have & 8) && (d.depth_st >> 1 & 1));
            vkCmdSetDepthCompareOp(cb, df >= 1 && df <= 8 ? (VkCompareOp)(df - 1) : VK_COMPARE_OP_ALWAYS);
            vkCmdSetPrimitiveTopology(cb, topo);
            vertex_input_and_program(cb, dev, prog, vf, arena_.buffer, arena_.buffer, zero.addr - arena_.address, push);
            pool_.push(cb, push, kPushBytes);
            const uint32_t inst = (uint32_t)std::max(1, d.instances);
            if (d.elements) {
                if (d.index_type < 1 || d.index_type > 2) return skip("an index type");
                const size_t n = (size_t)d.count << d.index_type;
                if (d.indices.size() < n) return skip("indices not handed over");
                const Arena::A a = arena.alloc(n);
                if (arena.full) return -1;
                std::memcpy(a.map, d.indices.data(), n);
                vkCmdBindIndexBuffer(cb, arena_.buffer, a.addr - arena_.address, d.index_type == 2 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16);
                vkCmdDrawIndexed(cb, (uint32_t)d.count, inst, 0, d.first, (uint32_t)std::max(0, d.base_instance));
            } else
                vkCmdDraw(cb, (uint32_t)d.count, inst, (uint32_t)std::max(0, d.first), (uint32_t)std::max(0, d.base_instance));
            return 1;
        };
        // (the env cube, when the scene gives one (SceneInputs::env_cube). The zoo's still frame is the
        // game's first frames: pass_env_cube_capture_face captures one face a frame (pass_env_cube_capture_face 0x80288e50, face [entry+0x18c]), and
        // after the sixth the raw cube's mips are made (pass_env_cube_face_end 0x802b7f70 -> pass_cubemap_filter
        // 0x807d3000). Those six face frames run here first, face 0..5 in order, each with its own work; then the frame's
        // own copy (pass_env_cubemap 0x8025fee0: with the weight >= 1 all six faces unblended, 0x80260068) and the cube analysis
        // (env_cube_exposure_pass 0x802952b0). The face the frame itself would capture next (face 0 again) is not drawn:
        // it changes no input of this frame)
        cube_frame_ = false;
        std::fill(cube_face_draws_, cube_face_draws_ + 6, 0u);
        std::fill(cube_face_vfx_, cube_face_vfx_ + 6, 0u);
        const SceneInputs::EnvCube* ec = cube_ready_ && !arena.full ? scene.env_cube() : nullptr;
        if (ec && place_user1()) {
            const VkColorComponentFlags all_c = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
            const bool cube_sky = ec->sky && sky && sky_vol_src_ == sky->volume;
            // (pass_sky_lut from pass_vegetation_compute +0x63c: the cube sky [ca0]'s LUT, as the main one: dims c3, its atmosphere c4)
            if (cube_sky) {
                const std::vector<uint8_t> dims(sky->dims, sky->dims + sizeof sky->dims), atm(ec->sky_atmosphere, ec->sky_atmosphere + sizeof ec->sky_atmosphere);
                StageBinding sb[2];
                for (StageBinding& b : sb) b.blocks = {{3, dims}, {4, atm}};
                sb[1].textures = {{0, Pool::handle(sky_vol_id_, (uint32_t)clamp_sampler_)}};
                VkRenderingAttachmentInfo la{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                la.imageView = sky_lut_cube_view_, la.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                la.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, la.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                VkRenderingInfo li{VK_STRUCTURE_TYPE_RENDERING_INFO};
                li.renderArea = {{0, 0}, {256, 256}};
                li.layerCount = 1, li.colorAttachmentCount = 1, li.pColorAttachments = &la;
                uint8_t push[kPushBytes] = {};
                bind_banks(arena, zero.addr, pool_.window_table(), sky_bake_, sb, push);
                if (!arena.full) {
                    barrier(cb, sky_lut_cube_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                    begin_rendering(cb, &li);
                    pool_.bind(cb);
                    fixed_state(cb, dev, 256, 256);
                    vkCmdSetCullMode(cb, VK_CULL_MODE_BACK_BIT);
                    VertexFetch tf[16];
                    tri_fetch(tf);
                    vertex_input_and_program(cb, dev, sky_bake_, tf, tri_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDraw(cb, 3, 1, 0, 0);
                    end_rendering(cb);
                    barrier(cb, sky_lut_cube_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                }
            }
            // (pass_env_cube_capture_face 0x80288e50, one face: the face camera (pass_env_cube_camera 0x8025e740); the depth cleared to 1, the colour kept
            // (pass_env_cubemap_face, pass_clear_helper); the cube key job's draws (pass_key_draw, key mgr+0x48: every
            // listed shape, models' and terrain's, in instance order; the per-face cull is not traced); listener phase 1: the
            // cube sky (f_80279e10 -> sky_draw with x5 = 1: depth test on, no write); the vfx and phase 2's bake lights
            // (bake_light_resource) are not drawn (their lists are not traced))
            barrier(cb, cube_raw_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            const FrameContext main_fc = fc;
            // (the cube cull (cull_cpu_shapes 0x8009fb3c..0x8009fc74): per cube
            // camera (one a face: [mgr+0xf20], count +0xf18 = the faces this frame, each the view's +0x60 object), the
            // instance's sphere ([item+0x60]: x, y, z, r) into the camera's view (+0x108); culled when near - r > depth or
            // far < depth - r (+0x1c8 / +0x1cc), or when max over the four planes (+0x8, view space, outward) of
            // n.p - d >= r. The planes (sead_persp_proj_inline_b 0x8035af04..0x8035b1f4) are the frustum's sides through
            // the eye: fovy pi/2, aspect 1, so n.p - d = (|x| or |y| - t depth) / sqrt(1 + t^2), t = tan(fovy / 2).
            // The sphere's writer is not traced: the zoo takes the model's drawn box through the instance's world matrix,
            // its centre and half diagonal (I). The terrain is not culled (its own job, not cull_cpu_shapes))
            std::vector<float> spheres(4 * instances.size(), 0.0f);
            for (size_t i = 0; i < instances.size(); i++) {
                if (!instances[i].model) continue;
                const GpuModel& gm = *instances[i].model;
                const float* w = instances[i].world;
                float lo[3] = {}, hi[3] = {};
                for (int c = 0; c < 8; c++) {
                    const float p[3] = {c & 1 ? gm.box_hi[0] : gm.box_lo[0], c & 2 ? gm.box_hi[1] : gm.box_lo[1], c & 4 ? gm.box_hi[2] : gm.box_lo[2]};
                    for (int k = 0; k < 3; k++) {
                        const float q = w[4 * k] * p[0] + w[4 * k + 1] * p[1] + w[4 * k + 2] * p[2] + w[4 * k + 3];
                        lo[k] = c ? std::min(lo[k], q) : q, hi[k] = c ? std::max(hi[k], q) : q;
                    }
                }
                float r2 = 0;
                for (int k = 0; k < 3; k++) spheres[4 * i + k] = (lo[k] + hi[k]) / 2, r2 += (hi[k] - lo[k]) * (hi[k] - lo[k]) / 4;
                spheres[4 * i + 3] = std::sqrt(r2);
            }
            // (one face's rendering: the raw cube's layer `face` at mip 0 with the 128^2 depth cleared to depth_clear; the colour
            // kept, or cleared to colour when clear_colour (pass_clear_helper's w3 bit 0))
            bool face_open = false;
            auto face_begin = [&](int face, const Camera& cam, bool clear_colour, const float* colour, float depth_clear) {
                scene.face_camera = &cam;
                fc.width = fc.height = kCubeSize;
                barrier(cb, cube_depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
                VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, za{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                ca.imageView = cube_raw_rt_[face][0], ca.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                ca.loadOp = clear_colour ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                if (clear_colour) std::memcpy(ca.clearValue.color.float32, colour, 16);
                za.imageView = cube_depth_view_, za.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
                za.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, za.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
                za.clearValue.depthStencil = {depth_clear, 0};
                VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                ri.renderArea = {{0, 0}, {kCubeSize, kCubeSize}};
                ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca, ri.pDepthAttachment = &za;
                begin_rendering(cb, &ri);
                pool_.bind(cb);
                fixed_state(cb, dev, kCubeSize, kCubeSize);
                face_open = true;
            };
            // (the cube key job's draws for a face: hr's own list (every instance's cube draws) under hr's cube cull from eye)
            auto face_keys = [&](int face, const float* eye) {
                const uint32_t before = st.draws;
                // (the cull camera: the face's look-at camera with the cull near / far; view-space x, y, depth by its basis)
                float fwd[3], right[3], upv[3];
                {
                    const Camera cc = cube_face_camera(face, eye, ec->cull_near, ec->cull_far);
                    float n = 0;
                    for (int k = 0; k < 3; k++) fwd[k] = cc.target[k] - cc.eye[k], n += fwd[k] * fwd[k];
                    for (float& v : fwd) v /= std::sqrt(n);
                    right[0] = fwd[1] * cc.up[2] - fwd[2] * cc.up[1], right[1] = fwd[2] * cc.up[0] - fwd[0] * cc.up[2], right[2] = fwd[0] * cc.up[1] - fwd[1] * cc.up[0];
                    n = right[0] * right[0] + right[1] * right[1] + right[2] * right[2];
                    for (float& v : right) v /= std::sqrt(n);
                    upv[0] = right[1] * fwd[2] - right[2] * fwd[1], upv[1] = right[2] * fwd[0] - right[0] * fwd[2], upv[2] = right[0] * fwd[1] - right[1] * fwd[0];
                }
                const float tf = std::tan(1.57079637f / 2), tk = std::sqrt(1 + tf * tf);
                uint32_t kept = 0, culled = 0;
                cube_face_ = true;
                for (uint32_t i = 0; i < instances.size() && !arena.full; i++)
                    if (instances[i].model && !instances[i].model->cube_draws.empty()) {
                        const float* s = &spheres[4 * i];
                        const float rel[3] = {s[0] - eye[0], s[1] - eye[1], s[2] - eye[2]};
                        const float depth = rel[0] * fwd[0] + rel[1] * fwd[1] + rel[2] * fwd[2];
                        const float x = rel[0] * right[0] + rel[1] * right[1] + rel[2] * right[2];
                        const float y = rel[0] * upv[0] + rel[1] * upv[1] + rel[2] * upv[2];
                        const float r = s[3];
                        const bool out = ec->cull_near - r > depth || ec->cull_far < depth - r ||
                                         (std::max(std::fabs(x), std::fabs(y)) - tf * depth) / tk >= r;
                        (out ? culled : kept)++;
                        if (out) continue;
                        for (const Draw& d : instances[i].model->cube_draws)
                            if (((d.cube_faces >> face) & 1) && !draw_one(Item{instances[i].model, &d, 0, i}, d, SceneInputs::kPassCullCube, false)) break;
                    }
                cube_face_ = false;
                cube_face_draws_[face] = st.draws - before;
                cube_face_kept_[face] = kept, cube_face_culled_[face] = culled;
                st.draws = before;
            };
            // (the key's draws through pass_key_draw on its port (env_cube_port.h): the jobs it called, in call order, each
            // the probe set job of the queue, key and range start (render_job_record's order +0x68) on the job port; an item
            // a job drew is drawn with that job's LOD and runs (Item::job), from hr's cube draw of its shape. The draws go in
            // hr's instance order, not the jobs' record order (I))
            auto face_keys_jobs = [&](int face, const EnvCubeOp& o) {
                const uint32_t before = st.draws;
                std::vector<const JobLayer*> js;
                uint32_t jobs_missing = 0, drawn = 0, self = 0, no_hr_draw = 0, set_instances = 0, terrain_drawn = 0, terrain_missing = 0;
                std::map<uint64_t, uint32_t> self_drawers;   // (the self-drawn items with no draws, by their drawer)
                std::map<uint64_t, uint32_t> inst_of_guest;   // (an instance set's instance by its guest record I)
                for (uint32_t i = 0; i < instances.size(); i++)
                    if (instances[i].inst_record) inst_of_guest[instances[i].inst_record] = i;
                for (const int32_t s0 : o.job_starts) {
                    const JobLayer* L = job_record_port_probe_job(o.entry, o.key_guest, s0);
                    if (!L || !L->covered) jobs_missing++;
                    else js.push_back(L);
                }
                std::map<uint32_t, std::set<uint16_t>> wanted;
                for (const JobLayer* L : js)
                    for (const auto& [i, sh] : L->drawn)
                        for (const auto& [k, d] : sh) wanted[i].insert(k);
                cube_face_ = true;
                for (const auto& [i, shapes] : wanted) {
                    if (arena.full) break;
                    if (i >= instances.size() || !instances[i].model) {
                        no_hr_draw += (uint32_t)shapes.size();
                        continue;
                    }
                    for (const uint16_t k : shapes) {
                        const JobDraw* jd = nullptr;
                        for (const JobLayer* L : js)
                            if (const auto a = L->drawn.find(i); a != L->drawn.end())
                                if (const auto b = a->second.find(k); b != a->second.end() && !jd) jd = &b->second;
                        if (jd->delegate_kind == 1 && jd->delegate == kDrawDeformableModel) {
                            // (draw_shape's +0x30 slot: draw_deformable_model 0x80435bc0, the Ground stage drawer, on its
                            // ports (libs tera_GroundShape.cpp): the cube layer's
                            // record patches of this TeraTerrain shape (file order, the job's shape index))
                            const auto tp = terrain_patches.find(SceneInputs::kPassCullCube);
                            const auto ts = terrain_patch_shape.find(SceneInputs::kPassCullCube);
                            if (!terrain_item || instances[i].model->name != "TeraTerrain" || tp == terrain_patches.end()) {
                                terrain_missing++;
                                continue;
                            }
                            const std::vector<uint64_t>& tsc = terrain_patch_scene[SceneInputs::kPassCullCube];
                            for (size_t pi = 0; pi < tp->second.size(); pi++) {
                                if (ts->second[pi] != k || tsc[pi] != jd->delegate_scene) continue;   // (the item's shape, its stage's scene)
                                Item ip = *terrain_item;
                                ip.d = &tp->second[pi];
                                if (!draw_one(ip, tp->second[pi], SceneInputs::kPassCullCube, false)) break;
                                drawn++, terrain_drawn++;
                            }
                            continue;
                        }
                        if (jd->delegate_kind >= 0) continue;   // (draw_shape's other delegates: not ported, not drawn (logged below))
                        if (jd->self) {   // (an instance set's item: the instances its drawer drew in the job, each at its LOD)
                            if (jd->set_drawn.empty()) self++, self_drawers[jd->drawer]++;
                            for (const auto& [I, slod] : jd->set_drawn) {
                                const auto x = inst_of_guest.find(I);
                                if (x == inst_of_guest.end() || !instances[x->second].model) {
                                    no_hr_draw++;
                                    continue;
                                }
                                for (const Draw& d : instances[x->second].model->cube_draws) {
                                    if (d.shape != k) continue;
                                    Item it = set_item(Item{instances[x->second].model, &d, 0, x->second}, slod);
                                    if (!draw_one(it, d, SceneInputs::kPassCullCube, false)) break;
                                    drawn++, set_instances++;
                                }
                            }
                            continue;
                        }
                        bool any = false;
                        for (const Draw& d : instances[i].model->cube_draws) {
                            if (d.shape != k) continue;
                            any = true;
                            Item it = set_item(Item{instances[i].model, &d, 0, i}, jd->lod);
                            it.job = jd;
                            if (!draw_one(it, d, SceneInputs::kPassCullCube, false)) break;
                            drawn++;
                        }
                        no_hr_draw += !any;
                    }
                }
                cube_face_ = false;
                cube_face_draws_[face] = st.draws - before;
                st.draws = before;
                std::fprintf(stderr, "hr: env cube face %d: key %#llx through pass_key_draw: %zu jobs called (%u not on the job port), %zu instances, "
                             "%u draws (%u of instance sets' instances), %u self-drawn with no drawer draws, %u with no hr cube draw\n", face,
                             (unsigned long long)o.key_guest, o.job_starts.size(), jobs_missing, wanted.size(), drawn, set_instances, self, no_hr_draw);
                for (const auto& [fn, n] : self_drawers) std::fprintf(stderr, "hr: env cube face %d: %u self-drawn items of drawer %#llx not drawn\n", face, n, (unsigned long long)fn);
                std::fprintf(stderr, "hr: env cube face %d: draw_deformable_model: %u terrain patches drawn, %u items with no cube terrain selection\n", face,
                             terrain_drawn, terrain_missing);
                std::map<std::pair<int, uint64_t>, uint32_t> delegates;   // (draw_shape's items: the delegate calls, by kind and function)
                for (const JobLayer* L : js)
                    for (const auto& [i, sh] : L->drawn)
                        for (const auto& [k, d] : sh)
                            if (d.delegate_kind >= 0 && !(d.delegate_kind == 1 && d.delegate == kDrawDeformableModel)) delegates[{d.delegate_kind, d.delegate}]++;
                for (const auto& [kf, n] : delegates)
                    std::fprintf(stderr, "hr: env cube face %d: %u draw_shape items through delegate kind %d function %#llx (not drawn: the delegate is not ported)\n", face, n,
                                 kf.first, (unsigned long long)kf.second);
            };
            // (the listener's phase 1, scene_listener_draw 0x80279e10: the cube sky, then the vfx)
            auto face_sky = [&](int face) {
                if (cube_sky && !arena.full) {
                    const std::vector<uint8_t> view(ec->sky_view[face], ec->sky_view[face] + 0xec), atm(ec->sky_atmosphere, ec->sky_atmosphere + 0xf0);
                    StageBinding sb[2];
                    sb[0].blocks = {{4, view}};
                    sb[1].blocks = {{3, view}, {4, atm}};
                    sb[1].textures = {{0, Pool::handle(sky_lut_cube_id_, (uint32_t)clamp_sampler_)}};
                    uint8_t push[kPushBytes] = {};
                    bind_banks(arena, zero.addr, pool_.window_table(), sky_draw_, sb, push);
                    if (!arena.full) {
                        fixed_state(cb, dev, kCubeSize, kCubeSize);
                        vkCmdSetCullMode(cb, VK_CULL_MODE_BACK_BIT);
                        // (depth test on, write off (x5 = 1); the compare EQUAL: the captures' state of the cube sky draw, dt 1
                        // dw 0 dop 2 (s32_kokiri_fog, s30_dekutree_keys; the log's dop is the Vulkan op: the terrain prepass
                        // logs 1 = LESS, its colour draw 2 = EQUAL). It draws after the scene, on the cleared depth 1 only.
                        // sky_draw's state block itself is not read)
                        vkCmdSetDepthTestEnable(cb, VK_TRUE), vkCmdSetDepthWriteEnable(cb, VK_FALSE), vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_EQUAL);
                        VertexFetch tf[16];
                        tri_fetch(tf);
                        vertex_input_and_program(cb, dev, sky_draw_, tf, tri_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                        pool_.push(cb, push, kPushBytes);
                        vkCmdDraw(cb, 3, 1, 0, 0);
                    }
                }
                // (the vfx after the sky (scene_listener_draw 0x80279e10: sky_draw, then draw_method_dispatch(sys, cb, ..,
                // 1, 0x20, the face's view, 1) at 0x8027a1c8): the DrawPass 5 emitters' variation 1 (set_vfx's cube draws),
                // with the face's camera, environment and NnVfx3ViewParam. STOPGAP(cube-vfx-set): every DrawPass 5 draw the
                // zoo builds, in the main view's order)
                if (!arena.full && std::any_of(vfx_.begin(), vfx_.end(), [](const VfxGpu& g) { return g.d.cube; })) {
                    UniformBlock b3, b4;
                    b3.name = "gsys_context", b4.name = "gsys_environment";
                    std::vector<uint8_t> fc3(scene.block_size(b3), 0), fc4(scene.block_size(b4), 0);
                    scene.block(b3, fc, DrawContext{}, fc3);
                    scene.block(b4, fc, DrawContext{}, fc4);
                    const std::vector<uint8_t> fc13 = vfx_c13(fc3, kCubeSize, kCubeSize);
                    fixed_state(cb, dev, kCubeSize, kCubeSize);
                    uint32_t n = 0;
                    for (const VfxGpu& g : vfx_)
                        if (g.d.cube) {
                            if (!vfx_draw(g, fc3, fc4, fc13, true)) break;
                            n++;
                        }
                    vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                    cube_face_vfx_[face] = n;
                }
            };
            auto face_end = [&] {
                if (face_open) end_rendering(cb);
                face_open = false;
            };
            // (pass_env_cube_face_end 0x802b7f70 -> pass_cubemap_filter 0x807d3000, after the sixth face: cubemap_mipmap for mip m = 1..7, all six layers of mip m as MRT (mask 0x3f),
            // ubo A the six face bases (0x130 bytes: the constants g_83e414a0.. and +0x120 = the first layer, 0 for a
            // 6-layer cube), ubo B (m - 1, 0, 0, 0) (pass_cubemap_filter); the source the raw cube itself, sampler 258)
            auto cube_filter = [&] {
                std::vector<uint8_t> ubo_a(0x130, 0);
                {
                    const float basis[6][3][3] = {{{0, 1, 0}, {0, 0, 1}, {-1, 0, 0}}, {{0, -1, 0}, {0, 0, 1}, {1, 0, 0}}, {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
                                                  {{1, 0, 0}, {0, -1, 0}, {0, 0, 1}}, {{1, 0, 0}, {0, 0, 1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, -1, 0}}};
                    for (int f = 0; f < 6; f++)
                        for (int r = 0; r < 3; r++) std::memcpy(ubo_a.data() + 0x30 * f + 0x10 * r, basis[f][r], 12);
                }
                for (uint32_t m = 1; m < kCubeMips && !arena.full; m++) {
                    const uint32_t sz = std::max(1u, kCubeSize >> m);
                    std::vector<uint8_t> ubo_b(0x10, 0);
                    const float lod = (float)(m - 1);
                    std::memcpy(ubo_b.data(), &lod, 4);
                    // (the stages' reads (load_cube's note): the VS's c3 0x120 bytes = ubo A, the FS's c3 0x10 bytes = ubo B)
                    StageBinding sb[2];
                    sb[0].blocks = {{3, ubo_a}};
                    sb[1].blocks = {{3, ubo_b}};
                    sb[1].textures = {{0, Pool::handle(cube_raw_id_, (uint32_t)cube_sampler_)}};
                    VkRenderingAttachmentInfo ca[6];
                    for (int l = 0; l < 6; l++) {
                        ca[l] = VkRenderingAttachmentInfo{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                        ca[l].imageView = cube_raw_rt_[l][m], ca[l].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                        ca[l].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca[l].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    }
                    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                    ri.renderArea = {{0, 0}, {sz, sz}};
                    ri.layerCount = 1, ri.colorAttachmentCount = 6, ri.pColorAttachments = ca;
                    uint8_t push[kPushBytes] = {};
                    bind_banks(arena, zero.addr, pool_.window_table(), cube_mipmap_, sb, push);
                    if (arena.full) break;
                    begin_rendering(cb, &ri);
                    pool_.bind(cb);
                    fixed_state(cb, dev, sz, sz);
                    const VkBool32 off[6] = {};
                    const VkColorBlendEquationEXT eq[6] = {};
                    const VkColorComponentFlags wm[6] = {all_c, all_c, all_c, all_c, all_c, all_c};
                    dev.vkCmdSetColorBlendEnableEXT(cb, 0, 6, off);
                    dev.vkCmdSetColorBlendEquationEXT(cb, 0, 6, eq);
                    dev.vkCmdSetColorWriteMaskEXT(cb, 0, 6, wm);
                    VertexFetch qf[16];
                    quad_fetch(qf);
                    vertex_input_and_program(cb, dev, cube_mipmap_, qf, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDraw(cb, 6, 1, 0, 0);
                    end_rendering(cb);
                    mem_barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                }
            };
            auto faces_done = [&] {
                mem_barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            };
            ec_port_faces_ = 0, ec_port_drawn_ = -1, ec_frame_used_ = 0, ec_frame_fallback_ = 0;
            ec_clusters_dispatched_ = 0, ec_clusters_skipped_ = 0;
            // (N11: the face's view_frustum_cluster_dispatch (pass_env_cube_capture_face 0x80288eb0) on hr's cluster k of
            // hr's SetupFrame (set_env_cube_frame; its header and UBO libs', from hr's frame frustum and the gather's results),
            // through dispatch_cluster into hr's own ClusterData buffer (cube_cluster_data_: the engine's faces share the
            // main view's block (job_list_build_b 0x80c7dfd4); hr keeps W1's apart, as hr's faces draw after the main view),
            // which the face's draws then bind as gsys_view_proj_data. The index list and temp counter in the arena; the
            // EnvObjBoundingData W1's placement when the cluster's block is the main view's)
            const auto main_vpd = storage.find("gsys_view_proj_data");
            const bool had_vpd = main_vpd != storage.end();
            const StageBinding::Storage main_vpd_value = had_vpd ? main_vpd->second : StageBinding::Storage{};
            int cube_cluster_bound = -1;   // (the cluster whose ClusterData the faces' draws bind: dispatched by hr; -1 none)
            auto cube_cluster = [&](uint32_t k) {
                cube_cluster_bound = -1;
                EnvCubeClusters* cs = ec_frame_clusters_.get();
                const EnvCubeClusterInputs* in = cs && k < cs->inputs.size() ? &cs->inputs[k] : nullptr;
                uint64_t main_bounding = 0;
                if (cluster_.object.size() >= 0x430) std::memcpy(&main_bounding, cluster_.object.data() + 0x428, 8);
                const char* why = nullptr;
                if (!in) why = "no hr cluster";
                else if (!in->built) why = "hr's SetupFrame began no frame on it, or the gate's record lacks its inputs";
                else if (!cluster_loaded_) why = "no programs";
                else if (!cube_cluster_data_.buffer) why = "no ClusterData buffer";
                else if (in->clusterDataObject.size() < 0x90 || in->boundingObject.size() < 0x90) why = "its blocks are not handed over";
                else if (!cluster_ran_ || !cluster_bounding.guest || in->boundingGuest != main_bounding)
                    why = "its EnvObjBoundingData is not W1's placed block";
                else if (in->occlusionGuest) why = "its occlusion depth is not handed over";
                if (why) {
                    ec_clusters_skipped_++;
                    std::fprintf(stderr, "hr: env cube cluster %u: not dispatched (%s)\n", k, why);
                    return;
                }
                agl::ViewFrustumCluster& c = cs->objects[k];
                const std::vector<uint8_t>& o = in->engine;
                const uint32_t ix = cluster_word(o, 0x4b8 + 0x40), tmp = cluster_word(o, 0x548 + 0x40);
                const Arena::A a_ubo = arena.alloc(64 * 1024), a_ix = arena.alloc(std::max<uint32_t>(ix, 16)), a_tmp = arena.alloc(std::max<uint32_t>(tmp, 16));
                if (arena.full) return;
                std::memcpy(a_ubo.map, &in->ubo, sizeof in->ubo);
                std::memcpy(a_ix.map, in->indexList.data(), std::min<size_t>(in->indexList.size(), ix));
                if (in->indexList.size() < ix) std::memset(a_ix.map + in->indexList.size(), 0, ix - in->indexList.size());
                set_cluster_block(c.headerBlock, o, 0x430, a_ubo.guest, cluster_word(o, 0x430 + 0x40));
                set_cluster_storage(c.indexBlock, o, 0x4b8, a_ix.guest, ix);
                set_cluster_storage(c.tempBlock, o, 0x548, a_tmp.guest, tmp);
                const uint32_t cd = std::min<uint32_t>(cluster_word(in->clusterDataObject, 0x40), (uint32_t)cube_cluster_data_.size);
                set_cluster_storage(cs->clusterData[k], in->clusterDataObject, 0, cube_cluster_data_guest_, cd);
                set_cluster_storage(cs->boundingData[k], in->boundingObject, 0, cluster_bounding.guest,
                                    std::min(cluster_word(in->boundingObject, 0x40), cluster_bounding_size));
                if (cube_cluster_fresh_) {   // (a new buffer's zeros, once, as W1's)
                    vkCmdFillBuffer(cb, cube_cluster_data_.buffer, 0, VK_WHOLE_SIZE, 0), cube_cluster_fresh_ = false;
                    mem_barrier(VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                                VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT);
                }
                // (the previous face's draws read the buffer this dispatch writes)
                mem_barrier(VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_STORAGE_READ_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT);
                uint32_t failed = 0;
                std::string variations;
                const uint32_t n = dispatch_cluster(c, a_ubo, variations, failed);
                std::fprintf(stderr, "hr: env cube cluster %u: grid %ux%ux%u, programs%s, %u dispatches recorded, %u not\n", k, c.sizeX, c.sizeY, c.sizeZ,
                             variations.c_str(), n, failed);
                if (!n || arena.full) {
                    ec_clusters_skipped_++;
                    return;
                }
                ec_clusters_dispatched_++;
                StageBinding::Storage& vpd = storage["gsys_view_proj_data"];
                vpd.bytes.assign(cd, 0), vpd.guest = cube_cluster_data_guest_, vpd.placed = true;
                cube_cluster_bound = int(k);
            };
            // (the game captures a face a frame and keeps the cube: what the earlier frames left is hr's own, six faces and the
            // filter. Without it the port's faces (none in most frames) would come into an empty cube)
            if (!ec_port_.ran || !cube_kept_) {
                for (int face = 0; face < 6 && !arena.full; face++) {
                    const Camera cam = cube_face_camera(face, ec->eye, ec->near, ec->far);
                    face_begin(face, cam, false, nullptr, 1.0f);
                    face_keys(face, ec->eye);
                    face_sky(face);
                    face_end();
                }
                scene.face_camera = nullptr;
                fc = main_fc;
                faces_done();
                cube_filter();
                cube_kept_ = !arena.full;
            }
            if (ec_port_.ran) {
                // (the compared present: the env cube capture on its port (env_cube_port.h), its ops drawn in the engine's
                // order. The faces the engine captures this frame, each: the camera's set-up (on the first face the raw
                // cube cleared, f_8353ed30 / f_8353c990), the clear (pass_clear_helper), the listener phase 0 (not drawn:
                // f_802b9490's lists), the key M+0x48 (hr's own cube list), phase 1 (the cube sky, the vfx), the bake lights
                // (f_80289240: not drawn), the key M+0x148 (not drawn: hr has no second list), phase 2 (not drawn:
                // bake_light_cube_draw), the face end; after the sixth face the filter)
                Camera port_cam{};
                float port_eye[3] = {};
                int cur = -1;
                for (const EnvCubeOp& o : ec_port_.ops) {
                    if (arena.full) break;
                    switch (o.kind) {
                    case EnvCubeOp::kCluster:
                        face_end();
                        cube_cluster(o.a);
                        break;
                    case EnvCubeOp::kCubeClear: {
                        face_end();
                        const VkClearColorValue black{{0.0f, 0.0f, 0.0f, 1.0f}};
                        const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, kCubeMips, 0, 6};
                        vkCmdClearColorImage(cb, cube_raw_.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &all);
                        mem_barrier(VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
                        break;
                    }
                    case EnvCubeOp::kFace: {
                        face_end();
                        cur = o.face < 6 ? (int)o.face : -1;
                        if (cur < 0) break;
                        // (N11: the face camera of hr's CubeManager::SetupFrame for the entry and face (set_env_cube_frame);
                        // else the mirrored entry's eye with the face table's look-at, logged)
                        const EnvCubeFaceCamera* hc = nullptr;
                        for (const EnvCubeFaceCamera& c : ec_frame_cameras_)
                            if (c.entry == o.entry && c.face == o.face) hc = &c;
                        // (m21: the header ubo_view_pool_write gave the face's view (EnvCubeFaceCamera), when hr dispatched
                        // that cluster for the face (its ClusterData bound); else the default)
                        cube_m21_ = nullptr;
                        if (hc && hc->m21 && hc->cluster == cube_cluster_bound) cube_m21_ = hc;
                        else if (hc && hc->cluster >= 0)
                            std::fprintf(stderr, "hr: env cube face %d of entry %#llx: m21 the default (cluster %d: %s)\n", cur, (unsigned long long)o.entry,
                                         hc->cluster, !hc->m21 ? "its previous header unknown" : "not dispatched for the face");
                        if (hc) {
                            port_cam = cube_face_camera_from_view(hc->view, hc->near_, hc->far_);
                            ec_frame_used_++;
                        } else {
                            port_cam = cube_face_camera(cur, o.eye, o.near_, o.far_);
                            ec_frame_fallback_++;
                            std::fprintf(stderr, "hr: env cube face %d of entry %#llx: the mirrored camera (%s)\n", cur, (unsigned long long)o.entry,
                                         ec_frame_why_.c_str());
                        }
                        std::memcpy(port_eye, port_cam.eye, sizeof port_eye);
                        break;
                    }
                    case EnvCubeOp::kClear:
                        if (cur < 0) break;
                        {
                            float d;
                            std::memcpy(&d, &o.depth, 4);
                            face_begin(cur, port_cam, (o.a & 1) != 0, o.colour, d);
                        }
                        ec_port_faces_++, ec_port_drawn_ = cur;
                        break;
                    case EnvCubeOp::kKeyDraw:
                        if (!face_open || o.a != 0) break;
                        if (o.key_guest && !o.inline_path) face_keys_jobs(cur, o);
                        else face_keys(cur, port_eye);   // (no key record: hr's own list)
                        break;
                    case EnvCubeOp::kListener:
                        if (face_open && o.a == 1) face_sky(cur);
                        break;
                    case EnvCubeOp::kFaceEnd:
                        face_end();
                        faces_done();
                        break;
                    case EnvCubeOp::kFilter:
                        face_end();
                        faces_done();
                        cube_filter();
                        break;
                    default:
                        break;
                    }
                }
                face_end();
                scene.face_camera = nullptr;
                cube_m21_ = nullptr;
                fc = main_fc;
                faces_done();
                // (the main view's ClusterData again for the draws after the faces)
                if (had_vpd) storage["gsys_view_proj_data"] = main_vpd_value;
                else storage.erase("gsys_view_proj_data");
            }
            // (pass_env_cubemap 0x8025fee0, the frame's copy: texture_cube_map into the probe cube, every mip, the six faces unblended (the
            // weight >= 1 path). Its one block, c3 at location 0 for both stages (the captures' 1edafd48 blocks): +0x20 the
            // matrix (g_83e40770, g_83e40220, g_83e410d0, g_83e40b50: diag(2, 2, 2, 1)), +0x60 the face (u32), +0x100 the mip
            // (float); the source the raw cube, sampler 258; agl's quad)
            barrier(cb, cube_probe_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            for (uint32_t m = 0; m < kCubeMips && !arena.full; m++)
                for (uint32_t face = 0; face < 6 && !arena.full; face++) {
                    const uint32_t sz = std::max(1u, kCubeSize >> m);
                    std::vector<uint8_t> c3(0x110, 0);
                    const float mtx[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1};
                    const float mf = (float)m;
                    std::memcpy(c3.data() + 0x20, mtx, sizeof mtx), std::memcpy(c3.data() + 0x60, &face, 4), std::memcpy(c3.data() + 0x100, &mf, 4);
                    StageBinding sb[2];
                    for (StageBinding& b : sb) b.blocks = {{3, c3}};
                    sb[1].textures = {{0, Pool::handle(cube_raw_id_, (uint32_t)cube_sampler_)}};
                    VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                    ca.imageView = cube_probe_rt_[face][m], ca.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                    ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                    ri.renderArea = {{0, 0}, {sz, sz}};
                    ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
                    uint8_t push[kPushBytes] = {};
                    bind_banks(arena, zero.addr, pool_.window_table(), cube_copy_, sb, push);
                    if (arena.full) break;
                    begin_rendering(cb, &ri);
                    pool_.bind(cb);
                    fixed_state(cb, dev, sz, sz);
                    VertexFetch qf[16];
                    quad_fetch(qf);
                    vertex_input_and_program(cb, dev, cube_copy_, qf, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDraw(cb, 6, 1, 0, 0);
                    end_rendering(cb);
                }
            barrier(cb, cube_probe_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            // (env_cube_exposure_pass 0x802952b0: cube_map_probe_analyze 4x4x6 over the probe cube at LOD 1: c3 (slot 0) the main camera block (m12),
            // c4 (slot 1) (128 >> 1, 128 >> 1, 1) as floats (env_cube_exposure_pass 0x80295300..0x8029533c), s0 / s3 the
            // record (s2 ProbeReference, bound but not read: the record too), the texture the probe cube, sampler 258)
            if (!arena.full) {
                UniformBlock b3;
                b3.name = "gsys_context";
                std::vector<uint8_t> c3(scene.block_size(b3), 0);
                scene.block(b3, fc, DrawContext{}, c3);
                const uint32_t grid[3] = {(kCubeSize >> 1) / 16, (kCubeSize >> 1) / 16, 6};
                const uint32_t nslots = slots_for(cube_analyze_, grid);
                const Arena::A a3 = arena.alloc(std::max<size_t>(c3.size(), 256)), a4 = arena.alloc(256);
                const Arena::A slots = nslots ? arena.alloc(size_t(nslots) * kSlotBytes) : Arena::A{};
                const size_t n = scene.storage_size("gsys_user1");
                if (!arena.full) {
                    std::memcpy(a3.map, c3.data(), c3.size());
                    const float c4[4] = {(float)(kCubeSize >> 1), (float)(kCubeSize >> 1), 1.0f, 0};
                    std::memset(a4.map, 0, 256), std::memcpy(a4.map, c4, sizeof c4);
                    ComputeBinding b;
                    b.ubo = {{0, a3.guest, (uint32_t)c3.size(), a3.addr, (uint32_t)std::max<size_t>(c3.size(), 256)}, {1, a4.guest, 0x10, a4.addr, 256}};
                    for (uint32_t k = 0; k < cube_analyze_.ssbo && k < 4; k++)
                        b.ssbo.emplace_back(k, nslots && (int32_t)k == cube_analyze_.ordered_binding ? slots.guest : user1.guest,
                                            nslots && (int32_t)k == cube_analyze_.ordered_binding ? nslots * kSlotBytes : (uint32_t)n);
                    b.tex = {{0, Pool::handle(cube_probe_id_, (uint32_t)cube_sampler_)}};
                    uint8_t cpush[kPushBytes] = {};
                    if (bind_compute(arena, zero.addr, pool_.window_table(), cube_analyze_, b, grid, cpush)) {
                        pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                        const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                        dev.vkCmdBindShadersEXT(cb, 1, &stage, &cube_analyze_.cs.object);
                        pool_.push(cb, cpush, kPushBytes);
                        vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
                        if (nslots) slot_sum(user1, slots, nslots, 0x90);
                        mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT,
                                    VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
                        cube_frame_ = !arena.full;
                        cube_rec_map = user1.map + 0x80;
                    }
                }
            }
        }
        // (the per-model probe light: cull_gpu_dispatch 0x80364080, which pass_scene_pipeline calls at 0x80661048 after
        // pass_env_cube_compute (0x80661004). It returns unless mgr +0x328 == 1 and [[g_84e5e258+0x1e8]+0xe20] bit 1 is set
        // (both hold in the Deku capture, which has the dispatch). It uploads the points stamped this frame into +0xf0
        // (hr stamps every point every frame (the zoo has no slot owners); the game sets a point when its slot is
        // allocated), then binds and dispatches 8x1x1
        // (0x803645f0): each of 8 x 128 threads interpolates (count >> 10) + 1 points (C, IR))
        probe_frame_ = false, probe_points_ = 0;
        if (probe_ready_ && !probe_points.empty() && place_user1()) {
            const uint32_t count = (uint32_t)(probe_points.size() / 4);
            constexpr uint32_t kUbo = 0x10000;
            UniformBlock bc, be;
            bc.name = "gsys_context", be.name = "gsys_environment";
            std::vector<uint8_t> ctxb(scene.block_size(bc), 0), env(scene.block_size(be), 0);
            scene.block(bc, fc, DrawContext{}, ctxb);
            scene.block(be, fc, DrawContext{}, env);
            // (uniform 0, cPointsInfoUBO: 8 bytes from the 16 MB ring, {count, (count >> 10) + 1}; uniform 2, Env: the
            // environment block (ubo_env_block_write); uniform 1, cViewUBO: mgr +0x2a0, the camera's view 3x4 then its
            // projection 4x4 (the Deku capture's equal the frame's gsys_context +0x0 and +0x70), then (-1, 0.5): the
            // shader maps the point's NDC depth to (z + 1) * 0.5 with them. STOPGAP(lpi-view): the writer of +0x2a0 is not
            // found; the zoo builds it from gsys_context and the captured (-1, 0.5))
            const uint32_t info[4] = {count, (count >> 10) + 1, 0, 0};
            std::vector<uint8_t> view(0x80, 0);
            std::memcpy(view.data(), ctxb.data() + layout::context::matrices__view, 0x30);
            std::memcpy(view.data() + 0x30, ctxb.data() + layout::context::matrices__proj, 0x40);
            const float depth_map[2] = {-1.0f, 0.5f};
            std::memcpy(view.data() + 0x70, depth_map, sizeof depth_map);
            auto place = [&](const void* p, size_t size) {
                Arena::A a = arena.alloc(kUbo);
                if (!arena.full) std::memset(a.map, 0, kUbo), std::memcpy(a.map, p, std::min<size_t>(size, kUbo));
                return a;
            };
            const Arena::A u_env = place(env.data(), env.size()), u_info = place(info, sizeof info), u_view = place(view.data(), view.size());
            // (storage, by the shader's reflection: s0 SceneShadingAnalyzeInfo = the frame's gsys_user1 (f_80296b40's
            // record); s1 PointsBuffer (+0xf0: (N + 2000) x 16 bytes); s2 ProbeReference (STOPGAP(probe-reference): the
            // gsys_user5 table, as the fog's); s3 ResultBuffer (+0x8: N x 0x90, zeroed at creation); s4 IndoorRateBuffer
            // (+0x180: N x 16 bytes of {1e6, 1e6, 1e6, 0}, depth_grid_buffers_create 0x80366830). The zoo's are made
            // fresh each frame: a point's rate starts far away (distance^2 > 1), so the shader takes its target at once,
            // the value a still camera's history converges to)
            const size_t points_bytes = size_t(kProbePoints + 2000) * 16, result_bytes = size_t(kProbePoints) * 0x90, rate_bytes = size_t(kProbePoints) * 16;
            const Arena::A s_points = arena.alloc(points_bytes), s_ref = arena.alloc(256), s_result = arena.alloc(result_bytes),
                           s_rate = arena.alloc(rate_bytes);
            if (!arena.full) {
                std::memset(s_points.map, 0, points_bytes);
                std::memcpy(s_points.map, probe_points.data(), probe_points.size() * 4);
                std::vector<uint8_t> t(scene.storage_size("gsys_user5"), 0);
                scene.storage("gsys_user5", t);
                std::memset(s_ref.map, 0, 256), std::memcpy(s_ref.map, t.data(), std::min<size_t>(t.size(), 0x40));
                std::memset(s_result.map, 0, result_bytes);
                const float far[4] = {1e6f, 1e6f, 1e6f, 0};
                for (uint32_t k = 0; k < kProbePoints; k++) std::memcpy(s_rate.map + 16 * k, far, 16);
                ComputeBinding b;
                b.ubo = {{0, u_env.guest, (uint32_t)env.size(), u_env.addr, kUbo}, {1, u_info.guest, 0x10, u_info.addr, kUbo},
                         {2, u_view.guest, 0x80, u_view.addr, kUbo}};
                b.ssbo = {{0, user1.guest, (uint32_t)scene.storage_size("gsys_user1")},
                          {1, s_points.guest, (uint32_t)points_bytes},
                          {2, s_ref.guest, 0x40},
                          {3, s_result.guest, (uint32_t)result_bytes},
                          {4, s_rate.guest, (uint32_t)rate_bytes}};
                // (textures: cInnerMaskLinear, cInnerMaskNearest, f_802a67c0's [[scene+0xb60]+0x10] + idx x 0x318 and
                // +0xf8. STOPGAP(lpi-inner-mask): what draws them is not traced; Black2D, as the fog's inner mask: no
                // point is inside an inner region)
                const uint32_t black = Pool::handle(neutral_id_[(int)Neutral::BlackOpaque], (uint32_t)clamp_sampler_);
                b.tex = {{0, black}, {1, Pool::handle(neutral_id_[(int)Neutral::BlackOpaque], (uint32_t)nearest_sampler_)}};
                const uint32_t grid[3] = {8, 1, 1};
                uint8_t cpush[kPushBytes] = {};
                if (bind_compute(arena, zero.addr, pool_.window_table(), probe_interp_, b, grid, cpush)) {
                    pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                    const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                    dev.vkCmdBindShadersEXT(cb, 1, &stage, &probe_interp_.cs.object);
                    pool_.push(cb, cpush, kPushBytes);
                    vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
                    mem_barrier(VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                                VK_ACCESS_2_SHADER_READ_BIT);
                    // (the draws' storage gsys_user6: the ResultBuffer, 0x90 bytes a slot)
                    StageBinding::Storage& st6 = storage["gsys_user6"];
                    st6.bytes.assign(result_bytes, 0), st6.guest = s_result.guest, st6.placed = true;
                    probe_frame_ = !arena.full, probe_points_ = count;
                }
            }
        }
        // (1: the main view's depth prepass, with the materials' zprepass programs, with or without the sun's shadow: the
        // colour pass tests against its depth (the game's colour pass keeps it: its prepass-drawn draws test EQUAL without
        // writing, render_job_record 0x8008703c and 0x80086054-0x800860f8; model.cpp))
        barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
        // (the draw ids, a check aid (read_prepass_ids, read_cascade_ids): a depth pass's draws again onto its final depth,
        // EQUAL, no depth write, each writing its trace number + 1 into target k; untraced, the frame's counts kept. Left
        // out when the arena is past half. id_seqs: the pass's draws as it recorded them)
        const bool want_ids = keep_prepass_ && g_trace.tsv && g_drawset.total == 0;
        auto replay_ids = [&](int k, VkImageView depth, uint32_t w, uint32_t h, float clear, int slot, int layer) {
            ids_[k].kept = false;
            std::string& id_why = ids_[k].why;
            id_why.clear();
            if (!want_ids) id_why = "not a traced frame without a captured draw set";
            if (want_ids && (arena.full || arena.at >= arena.b.size / 2))
                id_why = "the arena is past half (" + std::to_string(arena.at >> 20) + " of " + std::to_string(arena.b.size >> 20) + " MB)";
            if (!id_why.empty() || !make_draw_ids(k, w, h, id_why)) {
                if (want_ids && !id_why.empty()) std::fprintf(stderr, "hr: the draw ids %d left out: %s\n", k, id_why.c_str());
                return;
            }
            IdTarget& t = ids_[k];
            barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            FILE* const keep_tsv = g_trace.tsv;
            const FrameStats keep_st = st;
            g_trace.tsv = nullptr, id_pass = true, id_view = t.view, id_next = 0, id_misses = 0;
            depth_pass(depth, w, h, clear, slot, layer);
            g_trace.tsv = keep_tsv, id_pass = false, id_view = VK_NULL_HANDLE, st = keep_st;
            barrier(cb, t.img.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
            VkBufferImageCopy c{};
            c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            c.imageExtent = {w, h, 1};
            vkCmdCopyImageToBuffer(cb, t.img.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t.buf.buffer, 1, &c);
            mem_barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            t.kept = !arena.full && id_next == id_seqs.size() && !id_misses;
            if (!t.kept) t.why = "the replay drew " + std::to_string(id_next) + " draws, the pass " + std::to_string(id_seqs.size());
            if (!t.kept)
                std::fprintf(stderr, "hr: the draw ids %d left out: the replay drew %zu draws, the pass %zu%s\n", k, id_next, id_seqs.size(),
                             arena.full ? " (the arena is full)" : "");
        };
        for (IdTarget& t : ids_) t.kept = false, t.why = "not drawn this frame";
        id_record = want_ids, id_seqs.clear();
        depth_pass(depth_view_, t_.width, t_.height, clear_depth, 0, -1);
        id_record = false;
        prepass_kept_ = false;
        if (keep_prepass_ && (prepass_buf_.buffer || dev.make_buffer((VkDeviceSize)t_.width * t_.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, prepass_buf_, true))) {
            // (the comparator's scene depth as the prepass leaves it (set_keep_prepass_depth): a copy only)
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
            VkBufferImageCopy c{};
            c.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
            c.imageExtent = {t_.width, t_.height, 1};
            vkCmdCopyImageToBuffer(cb, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, prepass_buf_.buffer, 1, &c);
            mem_barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            prepass_kept_ = true;
        }
        replay_ids(0, depth_view_, t_.width, t_.height, clear_depth, 0, -1);
        barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        // (stage 8's tail (pass_scene_pipeline B59, [x1+0x18] == 8): pass_sun_occlusion_clear 0x80660190, one 1x1x1
        // dispatch per item of the sun occlusion object [scene+0xb50] (one item: the s32 capture's one dispatch) with the
        // item's Occlusion storage (16 bytes, ubo_object_bind 0x80660218), which it sets to (1000, 0, 0, 0). Its readers are
        // pass_scene_dispatch 0x8065fa70 (not run) and the CPU (untraced): nothing in the zoo's frame reads it)
        sun_frame_ = false;
        if (sun_ready_ && !arena.full) {
            const Arena::A occ = arena.alloc(256);
            if (!arena.full) {
                std::memset(occ.map, 0, 256);
                ComputeBinding b;
                b.ssbo = {{0, occ.guest, 0x10}};
                const uint32_t grid[3] = {1, 1, 1};
                uint8_t push[kPushBytes] = {};
                if (bind_compute(arena, zero.addr, pool_.window_table(), sun_clear_, b, grid, push)) {
                    pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                    const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                    dev.vkCmdBindShadersEXT(cb, 1, &stage, &sun_clear_.cs.object);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDispatch(cb, 1, 1, 1);
                    sun_frame_ = true;
                }
            }
        }
        // (2: its linear depth chain (pass_linear_depth_grid), then stage 9's SSAO (pass_ssao_chain), before the cascades
        // (pass_sun_shadow) as in the game's order)
        nld_chain();
        ssao_chain();
        ss_chain();
        if (shadow && sun->cascades) {
            // (3: the cascades, one layer each, with the materials' depthshadow programs; no raster bias)
            barrier(cb, cascade_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            for (int i = 0; i < SunShadow::kCascades && !arena.full; i++) {
                id_record = want_ids, id_seqs.clear();
                depth_pass(cascade_view_[i], SunShadow::kSize, SunShadow::kSize, 1.0f, 1, i);
                id_record = false;
                replay_ids(1 + i, cascade_view_[i], SunShadow::kSize, SunShadow::kSize, 1.0f, 1, i);
            }
            barrier(cb, cascade_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            cascade_frame_ = true;
        }
        const std::vector<SceneInputs::LocalShadowDraw>* locals = scene.local_shadow_draws();
        const uint32_t n_local = locals && shadow ? std::min<uint32_t>((uint32_t)locals->size(), kLocalShadows) : 0;
        for (uint32_t i = 0; i < n_local && !arena.full; i++) {
            if (!local_map_view_[i]) continue;
            barrier(cb, local_map_[i].image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            const uint32_t drawn = local_depth_pass(i, (*locals)[i]);
            std::fprintf(stderr, "hr: local shadow %u: %u draws of %zu casters' shapes\n", i, drawn, (*locals)[i].casters.size());
            barrier(cb, local_map_[i].image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        if (shadow) {
            // (4: the mask, shadow_pre_pass_merge's fullscreen triangle onto white with blend MIN into R|G (pass_deferred_lighting +0x7a4):
            // c3 the main view, c4 the environment; c2 + 0x20 the linear depth, + 0x28 the half-size one (the SSAO
            // upsample's depth test), + 0x30 the cascades (compare), + 0x38 SSAO (ssao_[2]; white when the scene's SSAO is
            // off). With the static depth shadow: variation 51 into R|G|A; + 0x38 the fine map (compare),
            // + 0x40 the coarse one, + 0x48 SSAO; c5 (u1.5) the target's size and the fine map's (the s30 kokiri binding).
            // Without the cascades (SunShadow::cascades): variation 36, c3 only; + 0x20 the linear depth, + 0x28 the half one,
            // + 0x30 SSAO (I: the blend and write mask as with the cascades, the pass's state, not the variation's))
            barrier(cb, mask_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            if (!arena.full) {
                VkRenderingAttachmentInfo ma{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                ma.imageView = mask_view_, ma.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                ma.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, ma.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                ma.clearValue.color = {{1, 1, 1, 1}};
                VkRenderingInfo mi{VK_STRUCTURE_TYPE_RENDERING_INFO};
                mi.renderArea = {{0, 0}, {t_.width, t_.height}};
                mi.layerCount = 1, mi.colorAttachmentCount = 1, mi.pColorAttachments = &ma;
                begin_rendering(cb, &mi);
                pool_.bind(cb);
                fixed_state(cb, dev, t_.width, t_.height);
                const VkBool32 on = VK_TRUE;
                const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_MIN,
                                                 VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_MIN};
                // (without the cascades, variation 36 only: the DYNAMIC_DEPTH_SHADOW 0 variations with the static map or the
                // screen-space shadow are not loaded, as no capture draws them)
                const bool nodyn = !sun->cascades;
                const bool with_static = !nodyn && stat && static_drawn_ == stat_key;
                const bool with_ss = !nodyn && !with_static && ss_frame_;
                const Program& merge = nodyn ? shadow_merge_nodyn_ : with_static ? shadow_merge_static_ : with_ss ? shadow_merge_ss_ : shadow_merge_;
                const VkColorComponentFlags rg = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | (with_static ? VK_COLOR_COMPONENT_A_BIT : 0);
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
                dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &rg);
                UniformBlock b3, b4;
                b3.name = "gsys_context", b4.name = "gsys_environment";
                std::vector<uint8_t> c3(scene.block_size(b3), 0), c4(scene.block_size(b4), 0);
                scene.block(b3, fc, DrawContext{}, c3);
                scene.block(b4, fc, DrawContext{}, c4);
                StageBinding mb[2];
                mb[0].blocks.emplace_back(3, c3);
                mb[1].blocks.emplace_back(3, c3), mb[1].blocks.emplace_back(4, c4);
                const uint32_t ssao_h = ssao_frame_ ? Pool::handle(ssao_tex_[2], (uint32_t)clamp_sampler_)
                                                    : Pool::handle(neutral_id_[(int)Neutral::White], (uint32_t)clamp_sampler_);
                mb[1].textures = {{0, Pool::handle(nld_id_, (uint32_t)nearest_sampler_)},
                                  {1, Pool::handle(nld_half_id_, (uint32_t)nearest_sampler_)},
                                  {2, Pool::handle(cascade_id_, (uint32_t)shadow_sampler_)},
                                  {3, ssao_h}};
                if (nodyn) {
                    mb[1].blocks.resize(1);   // (c3 only)
                    mb[1].textures.resize(2);
                    mb[1].textures.push_back({2, ssao_h});
                } else if (with_static) {
                    // (the game's samplers: the fine map's compare LEQUAL with a white border (sampler 421; its gathers ignore
                    // the filter), the coarse map's linear with a white border (399): the cascades' sampler and its twin)
                    mb[1].textures[3] = {3, Pool::handle(static_fine_id_, (uint32_t)shadow_sampler_)};
                    mb[1].textures.push_back({4, Pool::handle(static_coarse_id_, (uint32_t)shadow_sampler_)});
                    mb[1].textures.push_back({5, ssao_h});
                    // (c5, 0x100 bytes as captured: (w, h, 1/w, 1/h), (inf, nan, F, F), (1/F, 1/F))
                    std::vector<uint8_t> c5(0x100, 0);
                    const float F = (float)StaticShadow::kFine;
                    const float w5[10] = {(float)t_.width, (float)t_.height, 1.0f / t_.width, 1.0f / t_.height, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), F, F, 1 / F, 1 / F};
                    std::memcpy(c5.data(), w5, sizeof w5);
                    mb[1].blocks.emplace_back(5, std::move(c5));
                } else if (with_ss) {
                    // (variation 120: + 0x38 the screen-space shadow (the game's sampler 258: linear, clamped to the edge), + 0x40
                    // SSAO; c5 Dynamic (0x100 bytes as captured): (w, h, 1/w, 1/h), then the six words from +0x10
                    // (cSsShadowFadeParam; STOPGAP(ss-shadow-params): HF's captured words, their writer is not read))
                    mb[1].textures[3] = {3, Pool::handle(ss_tex_, (uint32_t)clamp_sampler_)};
                    mb[1].textures.push_back({4, ssao_h});
                    const SceneInputs::SsShadow* sp = scene.ss_shadow();
                    std::vector<uint8_t> c5(0x100, 0);
                    const float w5[4] = {(float)t_.width, (float)t_.height, 1.0f / t_.width, 1.0f / t_.height};
                    std::memcpy(c5.data(), w5, sizeof w5);
                    if (sp) std::memcpy(c5.data() + 0x10, sp->fade, sizeof sp->fade);
                    mb[1].blocks.emplace_back(5, std::move(c5));
                }
                VertexFetch none[16];
                uint8_t push[kPushBytes] = {};
                bind_banks(arena, zero.addr, pool_.window_table(), merge, mb, push);
                if (!arena.full) {
                    vertex_input_and_program(cb, dev, merge, none, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                    pool_.push(cb, push, kPushBytes);
                    vkCmdDraw(cb, 3, 1, 0, 0);
                    if (g_trace.tsv) trace_count(3, 1);   // (the merge's draw: 3 vertices, one instance, as the game's)
                    static_frame_ = with_static;
                }
                end_rendering(cb);
            }
            for (uint32_t i = 0; i < n_local && !arena.full; i++) {
                barrier(cb, mask_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
                if (local_map_view_[i]) local_resolve(i, (*locals)[i]);
            }
            barrier(cb, mask_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            shadow_frame_ = true;
        }
        // (the water-volume pass: pass_closest_surface 0x80299510, recorded where the game records it,
        // after the linear depth chain and before the colour pass that reads its merge target (and the volume fog).
        // The pass's object (scene +0xc60) is made by texdata_water_volume_dummy 0x80c5f1e0; its gate [obj+0x290] bit 0
        // is set unconditionally by scene_rendering_mode_apply 0x80ea2840 (the store at 0x80ea2928), so the zoo runs it always)
        water_frame_ = false;
        if (water_prog_[3].vs.object && !arena.full) {
            // (the volumes, f_8034cea0's per-view list: one item a model instance with water-volume shapes (the model path,
            // registered by f_808a5120 from f_8050d9f0), its box (item +0xc8, o_water_volume) and surface (+0xd0,
            // o_water_volume_surface) the instance's shapes (I: the setter of +0xc8 / +0xd0 is not traced; the HF drawlog's
            // index counts match). STOPGAP(water-view-test): the view test (the instance's view bits and its sphere against the
            // frustum) is not made; the zoo draws every instance)
            struct Vol {
                uint32_t inst;
                std::vector<uint8_t> block;   // (u0.6: the 0x70-byte ubo object)
            };
            std::vector<Vol> vols;
            StageBinding::Storage table;   // (the list's storage ubo (+0x30): 0x60 entries of 16 bytes, zeroed, then each volume's)
            table.bytes.assign(0x600, 0);
            // (handed over (SceneInputs::water_list): the engine's list, its order and slots; else every instance)
            const std::vector<SceneInputs::WaterItem>* wl = scene.water_list();
            // (the list by the port (water_volume_view_list_build 0x8034cea0, hr/water_port.h) from the handed-over entry
            // state: its items, blocks and table drawn; the engine's list, blocks and table its check values. A model
            // item's world rows are an input taken from the engine's block (vfunc +0x78 not ported): circular, its block
            // rows 0-2 check nothing)
            WaterPortList wport;
            bool wport_ok = false;
            if (const SceneInputs::WaterListInputs* wi = scene.water_list_inputs()) {
                std::string why;
                if (water_port_list(*wi, wport, why)) {
                    size_t models = 0;
                    for (const auto& w : wport.items) models += (w.flags & 8) != 0;
                    std::fprintf(stderr, "hr: water list port: %zu items listed (%zu model items, their block rows 0-2 circular)\n",
                                 wport.items.size(), models);
                    water_port_check(*wi, wl, wport, wi->present);
                    wport_ok = true, wl = &wport.items;
                } else {
                    std::fprintf(stderr, "hr: water list port not run (%s): the engine's list drawn\n", why.c_str());
                }
            }
            const size_t n_items = wl ? wl->size() : instances.size();
            // (the plain items (h[item+0xd8] bit 3 clear, pass_closest_surface 0x8029a384): their block from their own rows
            // (water_plain_block), drawn with the module's primitives before the model items in every sub-pass)
            struct Plain {
                std::vector<uint8_t> block;
                uint32_t shape = ~0u;
            };
            std::vector<Plain> plains;
            for (size_t k = 0; k < n_items && vols.size() < 0x60; k++) {
                if (wl && !((*wl)[k].flags & 8)) {
                    const SceneInputs::WaterItem& w = (*wl)[k];
                    if (w.index >= 0x60) continue;
                    Plain pl;
                    pl.shape = w.shape;
                    pl.block.assign(0x70, 0);
                    if (wport_ok && k < wport.blocks.size() && wport.blocks[k].size() == 0x70) {   // (the port's block and entry)
                        pl.block = wport.blocks[k];
                        std::memcpy(table.bytes.data() + 16 * w.index, wport.table.data() + 16 * w.index, 16);
                    } else {
                        float row1_w = 0;
                        water_plain_block(w.rows, w.index, pl.block.data(), row1_w);
                        const float e[4] = {(float)w.fog_type, w.caustics, (w.flags & 0xc0) ? 1.0f : 0.0f, row1_w};
                        std::memcpy(table.bytes.data() + 16 * w.index, e, 16);
                    }
                    plains.push_back(std::move(pl));
                    continue;
                }
                const uint32_t i = wl ? (*wl)[k].instance : (uint32_t)k;
                if (i >= instances.size()) continue;
                const Instance& in = instances[i];
                if (!in.model || in.model->water_draws.empty()) continue;
                // (the 0x70 bytes f_8034cea0 copies from sp+0x60: rows 0-2 and 3-5 the model's world matrix (3x4 rows; the
                // shape item's matrix from [item+0xb8]'s vtable +0x78), row 6 (float(idx), 0, 0, 0). idx = item+8, + 0x40 for
                // a model item (item+0x18 set): item+8 is the item's slot, whose writer is not traced; STOPGAP(water-volume-index): the zoo
                // numbers the frame's volumes 0x40 + k (I). The block and its storage entry only need the same index)
                const uint32_t idx = wl ? (*wl)[k].index : 0x40 + (uint32_t)vols.size();
                if (idx >= 0x60) continue;   // (the storage table's 0x60 entries)
                Vol v;
                v.inst = i;
                v.block.assign(0x70, 0);
                std::memcpy(v.block.data(), in.world, 48), std::memcpy(v.block.data() + 0x30, in.world, 48);
                const float fi = (float)idx;
                std::memcpy(v.block.data() + 0x60, &fi, 4);
                // (the storage entry: (float(WaterFogType item+0x74), CausticsRatio +0x78, (flags & 0xc0) ? 1 : 0, M row 1 .w).
                // f_808a53e0's defaults: WaterFogType 0, CausticsRatio 1.0, IsMainVolume / IsFollowMainVolumeHeight clear;
                // the model path's own values (its hashed parameter tables) are not read: the defaults, which the HF
                // capture's two entries hold)
                const float e[4] = {wl ? (float)(*wl)[k].fog_type : 0.0f, wl ? (*wl)[k].caustics : 1.0f,
                                    wl && ((*wl)[k].flags & 0xc0) ? 1.0f : 0.0f, in.world[7]};
                std::memcpy(table.bytes.data() + 16 * idx, e, 16);
                if (wport_ok && k < wport.blocks.size() && wport.blocks[k].size() == 0x70) {   // (the port's block and entry)
                    v.block = wport.blocks[k];
                    std::memcpy(table.bytes.data() + 16 * idx, wport.table.data() + 16 * idx, 16);
                }
                vols.push_back(std::move(v));
            }
            // (the plain items' primitives in the arena, once a frame: the surface quad (V+0xe30.., X+0x1f8..) and the box
            // passes' by shape (0xb, 0xd); their fetches from the NVN attribute / stream states (fmt 8 bits, offset 19,
            // stream 5; stride, divisor). u8 indices are widened to u16 (the same values)
            struct Prim {
                bool ok = false;
                VertexFetch fetch[16];
                VkDeviceSize index_off = 0;
                VkIndexType index_type = VK_INDEX_TYPE_UINT16;
                uint32_t count = 0;
            };
            std::map<uint32_t, Prim> prims;   // (0x100: the surface quad; else the shape)
            std::string prim_why;
            auto upload_prim = [&](const SceneInputs::WaterPrimitive* wp, Prim& out) {
                if (!wp) return prim_why += " not handed over;", void();
                if (wp->mode != 4) return prim_why += " draw mode " + std::to_string(wp->mode) + ";", void();
                std::vector<VkDeviceSize> base;
                for (const std::vector<uint8_t>& v : wp->vertex) {
                    const Arena::A a = arena.alloc(std::max<size_t>(v.size(), 4));
                    std::memcpy(a.map, v.data(), v.size());
                    base.push_back(a.addr - arena_.address);
                }
                for (int i = 0; i < 16; i++) {
                    uint32_t w = 0;
                    std::memcpy(&w, wp->attribs + 4 * i, 4);
                    const uint32_t fmt = w & 0xff, offset = w >> 8 & 0x7ffff, stream = w >> 27;
                    if (!fmt) continue;
                    uint32_t stride = 0, divisor = 0;
                    std::memcpy(&stride, wp->streams + 8 * stream, 4), std::memcpy(&divisor, wp->streams + 8 * stream + 4, 4);
                    VertexFetch& f = out.fetch[i];
                    if (stream >= base.size() || divisor || !nvn_plain_fetch(fmt, f.format, f.code))
                        return prim_why += " attribute " + std::to_string(i) + " format " + std::to_string(fmt) + " stream " + std::to_string(stream) + ";", void();
                    f.present = true, f.binding = stream, f.offset = offset, f.stride = stride, f.data_off = base[stream];
                }
                std::vector<uint8_t> idx = wp->index;
                if (wp->index_type == 0) {
                    idx.assign(wp->index.size() * 2, 0);
                    for (size_t j = 0; j < wp->index.size(); j++) idx[2 * j] = wp->index[j];
                }
                if (wp->index_type > 2) return prim_why += " index type " + std::to_string(wp->index_type) + ";", void();
                const Arena::A a = arena.alloc(std::max<size_t>(idx.size(), 4));
                std::memcpy(a.map, idx.data(), idx.size());
                out.index_off = a.addr - arena_.address;
                out.index_type = wp->index_type == 2 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16;
                out.count = wp->index_count;
                out.ok = !arena.full;
            };
            if (!plains.empty()) {
                upload_prim(scene.water_primitive(), prims[0x100]);
                for (const Plain& pl : plains)
                    if ((pl.shape == 0xb || pl.shape == 0xd) && !prims.count(pl.shape)) upload_prim(scene.water_box_primitive(pl.shape), prims[pl.shape]);
                if (!prim_why.empty() && g_trace.tsv) std::fprintf(stderr, "hr: water plain items:%s\n", prim_why.c_str());
            }
            if (!vols.empty() || !plains.empty()) {
                UniformBlock bc, be, bs;
                bc.name = "gsys_context", be.name = "gsys_environment", bs.name = "gsys_shape";
                std::vector<uint8_t> c3(scene.block_size(bc), 0), c5(scene.block_size(be), 0);
                scene.block(bc, fc, DrawContext{}, c3);
                scene.block(be, fc, DrawContext{}, c5);
                const uint32_t qw = std::max(1u, t_.width / 4), qh = std::max(1u, t_.height / 4);
                // (the targets: last frame's reads (the colour pass, the fog) before this frame's writes)
                mem_barrier(VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT,
                            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
                                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
                // (a sub-pass: pass_rt_setup's targets and clears, then the draws. NVN cull 1 front, 2 back (draw_state +0x65);
                // func 4 LEQUAL (+0x64))
                struct Att {
                    int target;
                    float clear[4];
                };
                auto sub = [&](int prog, std::initializer_list<Att> atts, bool depth, VkCullModeFlags cull, VkColorComponentFlags mask, bool add,
                               uint8_t kind, bool second_front) {
                    VkRenderingAttachmentInfo ca[2]{};
                    uint32_t n = 0;
                    for (const Att& a : atts) {
                        VkRenderingAttachmentInfo& c = ca[n++];
                        c = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                        c.imageView = water_view_[a.target], c.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                        c.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, c.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                        std::memcpy(c.clearValue.color.float32, a.clear, 16);
                    }
                    VkRenderingAttachmentInfo za{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                    za.imageView = water_view_[kWaterDepth], za.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                    za.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, za.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    za.clearValue.depthStencil = {1.0f, 0};
                    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                    ri.renderArea = {{0, 0}, {qw, qh}};
                    ri.layerCount = 1, ri.colorAttachmentCount = n, ri.pColorAttachments = ca, ri.pDepthAttachment = depth ? &za : nullptr;
                    begin_rendering(cb, &ri);
                    pool_.bind(cb);
                    fixed_state(cb, dev, qw, qh);
                    const Program& p = water_prog_[prog];
                    std::vector<VkBool32> blend(n, add ? VK_TRUE : VK_FALSE);
                    std::vector<VkColorComponentFlags> wm(n, mask);
                    const VkColorBlendEquationEXT one{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, VK_BLEND_OP_ADD};
                    std::vector<VkColorBlendEquationEXT> eq(n, one);
                    dev.vkCmdSetColorBlendEnableEXT(cb, 0, n, blend.data());
                    dev.vkCmdSetColorBlendEquationEXT(cb, 0, n, eq.data());
                    dev.vkCmdSetColorWriteMaskEXT(cb, 0, n, wm.data());
                    vkCmdSetDepthTestEnable(cb, depth), vkCmdSetDepthWriteEnable(cb, depth);
                    vkCmdSetDepthCompareOp(cb, depth ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_ALWAYS);
                    for (int pass = 0; pass < (second_front ? 2 : 1) && !arena.full; pass++) {
                        vkCmdSetCullMode(cb, pass ? VK_CULL_MODE_FRONT_BIT : cull);
                        // (the plain items first (the block gated on the list's +0xc0): the program's plain variation, u0.3 the
                        // context, u0.5 the environment, u0.6 the volume, no shape block; the fragment stage as the model items';
                        // the surface pass draws the quad, the box passes the item's shape's primitive (another shape: no draw))
                        for (const Plain& pl : plains) {
                            const auto pr = prims.find(kind == 2 ? 0x100u : pl.shape);
                            if (pr == prims.end() || !pr->second.ok) continue;
                            const Prim& P = pr->second;
                            const Program& q = water_plain_prog_[prog];
                            StageBinding sb[2];
                            sb[0].blocks = {{3, c3}, {5, c5}, {6, pl.block}};
                            sb[0].storage = {{0u, &table}};
                            if (prog == 1 || prog == 2) sb[1].blocks = {{3, pl.block}};
                            if (prog == 3) {
                                sb[1].blocks = {{3, c3}, {4, pl.block}};
                                sb[1].storage = {{0u, &table}};
                                sb[1].textures = {{0, Pool::handle(water_id_[kWaterSurfaceDepth], (uint32_t)nearest_sampler_)},
                                                  {1, Pool::handle(water_id_[kWaterFrontInfo], (uint32_t)nearest_sampler_)},
                                                  {2, Pool::handle(water_id_[kWaterFrontDepth], (uint32_t)clamp_sampler_)},
                                                  {3, Pool::handle(water_id_[kWaterAddition], (uint32_t)nearest_sampler_)}};
                            }
                            uint8_t push[kPushBytes] = {};
                            bind_banks(arena, zero.addr, pool_.window_table(), q, sb, push);
                            if (arena.full) break;
                            vertex_input_and_program(cb, dev, q, P.fetch, arena_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                            pool_.push(cb, push, kPushBytes);
                            vkCmdBindIndexBuffer(cb, arena_.buffer, P.index_off, P.index_type);
                            vkCmdDrawIndexed(cb, P.count, 1, 0, 0, 0);
                            if (g_trace.tsv) trace_count(P.count, 1);
                            st.draws++;
                        }
                        for (const Vol& v : vols) {
                            const Instance& in = instances[v.inst];
                            for (const Draw& d : in.model->water_draws) {
                                if (d.water_volume != kind || in.is_hidden(d.shape)) continue;
                                DrawContext ctx;
                                ctx.instance = v.inst, ctx.label = &d.label, ctx.material = d.material_index, ctx.model = &in.model->name, ctx.shape = d.shape;
                                if (identity34(in.world)) std::memcpy(ctx.world, d.world, sizeof ctx.world);
                                else instance_world(in, d.world, ctx);
                                std::vector<uint8_t> c4(scene.block_size(bs), 0);
                                scene.block(bs, fc, ctx, c4);
                                // (the vertex stage: u0.3 the context ([ctx+0x18]+0x3e0), u0.4 the shape's block (f_8029ffa0),
                                // u0.5 the environment ([x0+0x598]), u0.6 the volume's ubo object, s0 the list's storage; the
                                // fragment stage as the capture binds it: DRAW_TYPE 1 / 2 u1.3 the volume, DRAW_TYPE 3 u1.3
                                // the context and u1.4 the volume, s0 the storage, and the four targets (f_802a67c0))
                                StageBinding sb[2];
                                sb[0].blocks = {{3, c3}, {4, std::move(c4)}, {5, c5}, {6, v.block}};
                                sb[0].storage = {{0u, &table}};
                                if (prog == 1 || prog == 2) sb[1].blocks = {{3, v.block}};
                                if (prog == 3) {
                                    sb[1].blocks = {{3, c3}, {4, v.block}};
                                    sb[1].storage = {{0u, &table}};
                                    // (the fragment stage's samplers by its reflection: cClosestSurfaceDepth 0, cClosestFrontInfo 1,
                                    // cClosestFrontDepth 2, cAddition 3 (the capture's c2+0x20 .. +0x38); their samplers (D):
                                    // min 5 mag 0 wrap 7, 5196's mag 1)
                                    sb[1].textures = {{0, Pool::handle(water_id_[kWaterSurfaceDepth], (uint32_t)nearest_sampler_)},
                                                      {1, Pool::handle(water_id_[kWaterFrontInfo], (uint32_t)nearest_sampler_)},
                                                      {2, Pool::handle(water_id_[kWaterFrontDepth], (uint32_t)clamp_sampler_)},
                                                      {3, Pool::handle(water_id_[kWaterAddition], (uint32_t)nearest_sampler_)}};
                                }
                                uint8_t push[kPushBytes] = {};
                                bind_banks(arena, zero.addr, pool_.window_table(), p, sb, push);
                                if (arena.full) break;
                                vertex_input_and_program(cb, dev, p, d.fetch, in.model->data.buffer, arena_.buffer, zero.addr - arena_.address, push);
                                pool_.push(cb, push, kPushBytes);
                                vkCmdBindIndexBuffer(cb, in.model->data.buffer, d.index_off, d.index_type);
                                check_draw_indexed("water volume", d.label, *in.model, d.index_off, d.index_type, 0,
                                                   d.index_count, (int32_t)d.first_vertex, d.fetch, p.vs.loads, false);
                                vkCmdDrawIndexed(cb, d.index_count, 1, 0, (int32_t)d.first_vertex, 0);
                                if (g_trace.tsv) trace_count(d.index_count, 1);
                                st.draws++;
                            }
                            if (arena.full) break;
                        }
                    }
                    end_rendering(cb);
                    mem_barrier(VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT |
                                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
                };
                const VkColorComponentFlags R = VK_COLOR_COMPONENT_R_BIT, RG = R | VK_COLOR_COMPONENT_G_BIT,
                                            RGBA = RG | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
                // (1, 0x8029a1e8: pass_rt_setup 0x101, closest_surface_depth cleared (50000, 0, 0, 0) and the depth 1.0; LEQUAL
                // test + write, cull front, mask R, no blend; the surfaces (item +0xd0), DRAW_TYPE 0)
                sub(0, {{kWaterSurfaceDepth, {50000, 0, 0, 0}}}, true, VK_CULL_MODE_FRONT_BIT, R, false, 2, false);
                // (2, 0x8029ab64: 0x103, closest_front_info + closest_front_depth cleared 0, depth 1.0; LEQUAL, cull back, masks
                // R / R; the boxes (+0xc8), DRAW_TYPE 1)
                sub(1, {{kWaterFrontInfo, {0, 0, 0, 0}}, {kWaterFrontDepth, {0, 0, 0, 0}}}, true, VK_CULL_MODE_BACK_BIT, R, false, 1, false);
                // (3, 0x8029b36c: 1, addition cleared 0, no depth; blend ONE + ONE, mask RG; the boxes culled back, then again
                // culled front (0x8029b97c), DRAW_TYPE 2)
                sub(2, {{kWaterAddition, {0, 0, 0, 0}}}, false, VK_CULL_MODE_BACK_BIT, RG, true, 1, true);
                // (4, 0x8029c1b4: 0x101, merge cleared (50000, 50000, 0, 0), depth 1.0; LEQUAL, cull front, mask RGBA; the
                // boxes, DRAW_TYPE 3, reading the other three targets and the addition)
                sub(3, {{kWaterMerge, {50000, 50000, 0, 0}}}, true, VK_CULL_MODE_FRONT_BIT, RGBA, false, 1, false);
                // (obj+0x290 bit 4 (0x802996f8); obj+0x198 = the merge target (0x802997bc), which B341 binds as
                // gsys_gbuffer_albedo and the fog reads)
                water_frame_ = !arena.full;
            }
        }
        // (the volume fog's froxel chain before the colour pass, as pass_scene_pipeline runs f_802b22a0 at
        // 0x80661a90 and then publishes the volumes the composite reads (874 / 876 / 878 in the HF capture) as view slots
        // 11 / 2 / 27 (0x80661ab0..0x80661af0), which every forward draw then samples (fog_chain_)
        auto record_fog_chain = [&](const std::vector<uint8_t>& scx) -> bool {
            // (noise generator 2, once after load (noise_gen_holder_render on the first pass_vegetation_compute):
            // noise_render_common 0x80653a60 per slice z = 0..63, a 64x64 viewport, blend off, agl's fullscreen triangle.
            // FS c3 ProceduralNoiseCommon (0x24 bytes): coord_scale (2, 2, 2), +0xc (z + 0.5) / 64, coord_offset (0, 0, 0),
            // +0x1c / +0x20 0; c4 GradientNoiseParam: value_scale 4.4 (g_83e6014c), feature_intensity 0.8 (g_83e605e8))
            if (fog_noise_ready_ && !fog_noise_drawn_ && tri_.buffer && !arena.full) {
                std::vector<uint8_t> c4(16, 0);
                const float v[2] = {4.4f, 0.8f};
                std::memcpy(c4.data(), v, sizeof v);
                if (noise_draw(fog_noise_prog_, fog_noise_rt_, fog_noise_rt_view_, fog_vol_[kVolNoise].image, 2, c4, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT))
                    fog_noise_drawn_ = true;
            }
            // (the blocks: c3 the camera block, c4 the environment, c5 the SceneContext (c3 of 881 / 889); each placed once,
            // 64 KB with zeros after its bytes, so a read through a register offset stays inside)
            UniformBlock b3, b4;
            b3.name = "gsys_context", b4.name = "gsys_environment";
            std::vector<uint8_t> c3(scene.block_size(b3), 0), c4(scene.block_size(b4), 0);
            scene.block(b3, fc, DrawContext{}, c3);
            scene.block(b4, fc, DrawContext{}, c4);
            constexpr uint32_t kUbo = 0x10000;
            auto place = [&](const std::vector<uint8_t>& bytes) {
                Arena::A a = arena.alloc(std::max<size_t>(bytes.size(), kUbo));
                std::memcpy(a.map, bytes.data(), std::min<size_t>(bytes.size(), kUbo));
                return a;
            };
            const Arena::A a3 = place(c3), a4 = place(c4), a5 = place(scx);
            auto U = [&](uint32_t slot, const Arena::A& a, size_t size) { return ComputeBinding::Ubo{slot, a.guest, (uint32_t)size, a.addr, kUbo}; };
            // (879's storage: s0 SceneShadingAnalyzeInfo = the exposure record (gsys_user1's bytes); s1 ProbeReference, the
            // light probes' pointer table. STOPGAP(probe-reference): the game binds table 0x823c0580, whose C is a second copy at
            // base + 0x140; the zoo binds gsys_user5's table 0x823c0540 (C at base + 0x80, the same contents). Five null
            // pointers without one)
            std::vector<uint8_t> user1(scene.storage_size("gsys_user1"), 0);
            scene.storage("gsys_user1", user1);
            const Arena::A s0 = place(user1), s1 = arena.alloc(256);
            if (arena.full) return false;
            // (with the sky: the record sky_analyze added into, the one the draws read)
            uint64_t s0_guest = s0.guest;
            if (const auto u1 = storage.find("gsys_user1"); sky_frame_ && u1 != storage.end() && u1->second.placed) s0_guest = u1->second.guest;
            {
                std::vector<uint8_t> t(scene.storage_size("gsys_user5"), 0);
                scene.storage("gsys_user5", t);
                std::memset(s1.map, 0, 256), std::memcpy(s1.map, t.data(), 0x40);
            }
            // (the volumes cleared: a first frame, no history)
            {
                const VkClearColorValue zero_c{};
                const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                for (int i = 0; i < kFogVolumes; i++) {
                    if (i == kVolNoise) continue;
                    barrier(cb, fog_vol_[i].image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                    vkCmdClearColorImage(cb, fog_vol_[i].image, VK_IMAGE_LAYOUT_GENERAL, &zero_c, 1, &r);
                    barrier(cb, fog_vol_[i].image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                            VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
                }
            }
            const uint32_t lin = (uint32_t)clamp_sampler_;
            const uint32_t casc = cascade_frame_ ? Pool::handle(cascade_id_, (uint32_t)shadow_sampler_) : Pool::handle(neutral_id_[(int)Neutral::Depth1], 0);
            const uint32_t white = Pool::handle(neutral_id_[(int)Neutral::White], lin), black1 = Pool::handle(neutral_id_[(int)Neutral::BlackOpaque], lin);
            // (cWaterVolume: water obj+0x198 (the fog dispatch's c0+0x88), the merge target when pass_closest_surface ran (renderer.h))
            const uint32_t water = Pool::handle(water_frame_ ? water_id_[kWaterMerge] : neutral_id_[(int)Neutral::WaterVolume], lin);
            auto vol = [&](int i) { return Pool::handle(fog_vol_id_[i], lin); };
            auto img = [&](int i) { return (uint32_t)fog_vol_id_[i]; };
            // (a dispatch over dims threads: the grid ceil(dims / local); the programs bound their writes by the volume's size
            // (C, their IR), and 879's local size covers 64x36x48 exactly)
            bool all = true;
            auto run = [&](int k, const ComputeBinding& b, uint32_t dx, uint32_t dy, uint32_t dz) {
                const ComputeProgram& p = fog_cs_[k];
                const uint32_t grid[3] = {(dx + p.local[0] - 1) / p.local[0], (dy + p.local[1] - 1) / p.local[1], (dz + p.local[2] - 1) / p.local[2]};
                uint8_t push[kPushBytes] = {};
                if (!all || !bind_compute(arena, zero.addr, pool_.window_table(), p, b, grid, push)) return all = false;
                pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
                const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
                dev.vkCmdBindShadersEXT(cb, 1, &stage, &p.cs.object);
                pool_.push(cb, push, kPushBytes);
                vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
                VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
                mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
                mb.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
                VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                vkCmdPipelineBarrier2(cb, &di);
                return true;
            };
            {   // (879, STEP 0: the light probe per froxel pair, the HalfInfoRaw flags. Textures: the cascades, the static
                // shadow (White2D, STOPGAP(fog-static-shadow)), the water volume dummy, the inner mask (Black2D))
                ComputeBinding b;
                b.ubo = {U(0, a3, c3.size()), U(1, a4, c4.size()), U(2, a5, scx.size())};
                b.ssbo = {{0, s0_guest, (uint32_t)user1.size()}, {1, s1.guest, 0x40}};
                b.tex = {{0, casc}, {1, white}, {3, water}, {4, black1}};
                b.img = {{0, img(kVolProbe)}, {1, img(kVolProbeRaw)}, {2, img(kVolHalfRaw)}};
                run(kFog879, b, 64, 36, 48);
            }
            {   // (881, STEP 1: HalfInfoRaw dilated into HalfInfo)
                ComputeBinding b;
                b.ubo = {U(0, a5, scx.size())};
                b.tex = {{0, Pool::handle(fog_vol_id_[kVolHalfRaw], (uint32_t)nearest_sampler_)}};
                b.img = {{0, img(kVolHalf)}};
                run(kFog881, b, 64, 36, 48);
            }
            {   // (882, STEP 2: the per-froxel in-scatter, extinction and shadow into set B. Textures: the cascades, the static
                // shadow (White2D, STOPGAP(fog-static-shadow)), the cloud shadow and projection 1 (White2D, STOPGAP(fog-projection): the
                // chain does not bind the projection textures the scene binds as gsys_projection0 / 1),
                // the height map (Black2DArray, STOPGAP(fog-height-map-tex)), the noise (noise generator 2's volume),
                // the water volume dummy, the history (set A, cleared: unused with cIntParams.z = 0), the light probe, HalfInfo)
                ComputeBinding b;
                b.ubo = {U(0, a3, c3.size()), U(1, a4, c4.size()), U(2, a5, scx.size())};
                b.tex = {{0, casc}, {1, white}, {2, white}, {3, white}, {4, black1}, {5, vol(kVolNoise)}, {6, water}, {7, vol(kVolAddA)},
                         {8, vol(kVolMulA)}, {9, vol(kVolShadowA)}, {10, vol(kVolProbe)}, {11, vol(kVolHalf)}};
                b.img = {{0, img(kVolAddB)}, {1, img(kVolMulB)}, {2, img(kVolShadowB)}};
                run(kFog882, b, 128, 72, 96);
            }
            {   // (889, STEP 3: set B integrated along each column into set A)
                ComputeBinding b;
                b.ubo = {U(0, a5, scx.size())};
                b.tex = {{0, vol(kVolAddB)}, {1, vol(kVolMulB)}, {2, vol(kVolShadowB)}};
                b.img = {{0, img(kVolAddA)}, {1, img(kVolMulA)}, {2, img(kVolShadowA)}};
                run(kFog889, b, 128, 72, 1);
            }
            return all;
        };
        std::vector<uint8_t> scx(layout::volume_fog_scene_context::kBound, 0);
        fog_frame_ = fog_ready_ && !arena.full && scene.volume_fog(fc, scx);
        if (const char* p = std::getenv("ZOO_FOG_SCX_DUMP"); p && fog_frame_)   // (debug: the SceneContext as bound)
            if (FILE* fp = std::fopen(p, "wb")) std::fwrite(scx.data(), 1, scx.size(), fp), std::fclose(fp);
        fog_frame_ = fog_frame_ && record_fog_chain(scx);
        fog_chain_ = fog_frame_;
        // (the colour pass, on the prepass's depth (kept))
        barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
        barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
                VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
        VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        ca.imageView = color_view_, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // (loaded, not cleared, as the game's pass (Renderer::create): the sky covers every pixel. ZOO-ONLY: a frame without
        // the sky (the model items) clears to 0 instead, so one item's pixels do not show through the next)
        ca.loadOp = sky_frame_ ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_CLEAR, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        da.imageView = depth_view_, da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {t_.width, t_.height}};
        ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca, ri.pDepthAttachment = &da;
        if (sky_frame_) {
            // (sky_draw 0x802a5e20 at stage 0xc (pass_scene_pipeline+0x25b8, after pass_depth_buffer and draw_viewport):
            // sky_postfx_sky variation 16 into the HDR colour, the depth bound with test and write off (x5 = 0), blend off,
            // back faces culled (the capture's cull 2). Blocks: the view block (ubo_ring_16mb, 0xec bytes) at the vertex
            // stage's c4 and the fragment stage's c3, the atmosphere block at the fragment stage's c4 (the capture's u0.4,
            // u1.3, u1.4); the fragment stage's one texture, location 0, the set's LUT (agl slot 5, set +0x8), sampler 258)
            const std::vector<uint8_t> view(sky->view, sky->view + sizeof sky->view), atm(sky->atmosphere, sky->atmosphere + sizeof sky->atmosphere);
            StageBinding sb[2];
            sb[0].blocks = {{4, view}};
            sb[1].blocks = {{3, view}, {4, atm}};
            sb[1].textures = {{0, Pool::handle(sky_lut_id_, (uint32_t)clamp_sampler_)}};
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), sky_draw_, sb, push);
            begin_rendering(cb, &ri);
            if (!arena.full) {
                pool_.bind(cb);
                fixed_state(cb, dev, t_.width, t_.height);
                vkCmdSetCullMode(cb, VK_CULL_MODE_BACK_BIT);
                VertexFetch tf[16];
                tri_fetch(tf);
                vertex_input_and_program(cb, dev, sky_draw_, tf, tri_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdDraw(cb, 3, 1, 0, 0);
            }
            end_rendering(cb);
            ca.loadOp = da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        }
        if (fol_ran) {
            // (the foliage's colour draws first, in a rendering of their own: the pipeline statistics query (vertex
            // invocations, clipping primitives) may not be active during a mesh draw, and an opaque draw's order among
            // the opaque ones only decides equal-depth ties)
            begin_rendering(cb, &ri);
            pool_.bind(cb);
            fixed_state(cb, dev, t_.width, t_.height);
            tie_taping = tie_mark_ && mark_view_, tie_tape.clear();
            draw_foliage(0, -1);
            tie_taping = false;
            end_rendering(cb);
            ca.loadOp = da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        }
        if (fol_ran && tie_mark_ && mark_view_ && !tie_tape.empty()) {
            // (the tie mark, a check aid (set_tie_mark): the depth copied into the mark's own D32 + S8, its stencil cleared,
            // the taped foliage colour draws replayed onto it with depth EQUAL and no depth write, stencil + 1 on pass; then the
            // stencil read back. depth_ is only read (a copy); colour_, the arena and the foliage buffers are not touched)
            const VkImageAspectFlags ds = VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
            const VkDeviceSize stencil_at = (VkDeviceSize)t_.width * t_.height * 4;
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            barrier(cb, mark_ds_.image, ds, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkBufferImageCopy c{};
            c.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
            c.imageExtent = {t_.width, t_.height, 1};
            vkCmdCopyImageToBuffer(cb, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mark_buf_.buffer, 1, &c);
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COPY_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            mem_barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            vkCmdCopyBufferToImage(cb, mark_buf_.buffer, mark_ds_.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
            barrier(cb, mark_ds_.image, ds, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            for (Image* im : {&mark_lo_, &mark_hi_})
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                        VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            // (two replays: 0 blends MIN into mark_lo_ (cleared to the largest half) and counts in the stencil (cleared to 0);
            // 1 blends MAX into mark_hi_ (cleared to the lowest half), the stencil test off)
            const VkShaderStageFlagBits stages[3] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_MESH_BIT_EXT};
            for (int r = 0; r < 2; r++) {
                VkRenderingAttachmentInfo ma{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                ma.imageView = mark_view_, ma.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                ma.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ma.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                VkRenderingAttachmentInfo sa = ma;
                if (r == 0) sa.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, sa.clearValue.depthStencil = {0.0f, 0};
                VkRenderingAttachmentInfo xa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                xa.imageView = r == 1 ? mark_hi_view_ : mark_lo_view_, xa.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                xa.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, xa.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                const float big = r ? -65504.0f : 65504.0f;
                for (float& v : xa.clearValue.color.float32) v = big;
                VkRenderingInfo mi{VK_STRUCTURE_TYPE_RENDERING_INFO};
                mi.renderArea = {{0, 0}, {t_.width, t_.height}};
                mi.layerCount = 1, mi.colorAttachmentCount = 1, mi.pColorAttachments = &xa, mi.pDepthAttachment = &ma, mi.pStencilAttachment = &sa;
                begin_rendering(cb, &mi);
                pool_.bind(cb);
                fixed_state(cb, dev, t_.width, t_.height);
                vkCmdSetDepthWriteEnable(cb, VK_FALSE);
                vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_EQUAL);
                const VkBool32 on = VK_TRUE;
                const VkBlendOp op = r ? VK_BLEND_OP_MAX : VK_BLEND_OP_MIN;
                const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, op, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE, op};
                dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
                dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
                vkCmdSetStencilTestEnable(cb, r != 1);
                vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_AND_BACK, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_KEEP,
                                  VK_COMPARE_OP_ALWAYS);
                vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0xff);
                vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0xff);
                vkCmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, 0);
                for (const TieDraw& t : tie_tape) {
                    const VkShaderEXT objs[3] = {VK_NULL_HANDLE, t.fs, t.ms};
                    dev.vkCmdBindShadersEXT(cb, 3, stages, objs);
                    vkCmdSetCullMode(cb, t.cull);
                    vkCmdSetDepthTestEnable(cb, t.test);
                    pool_.push(cb, t.push, kPushBytes);
                    log_indirect(foliage_->fixed.buffer, t.hoff, "tie mark replay", dev.caps.mesh_max_groups, 1, 1);
                    if (t.hoff + 12 > foliage_->fixed.size) draw_range_fail("foliage tasks", "foliage", "the indirect record beyond the buffer", t.hoff + 12, foliage_->fixed.size);
                    dev.vkCmdDrawMeshTasksIndirectEXT(cb, foliage_->fixed.buffer, t.hoff, 1, 16);
                }
                end_rendering(cb);
                if (r == 0)
                    barrier(cb, mark_ds_.image, ds, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                            VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT);
            }
            barrier(cb, mark_ds_.image, ds, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            for (Image* im : {&mark_lo_, &mark_hi_})
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                        VK_ACCESS_2_TRANSFER_READ_BIT);
            c.bufferOffset = stencil_at, c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_STENCIL_BIT;
            vkCmdCopyImageToBuffer(cb, mark_ds_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mark_buf_.buffer, 1, &c);
            c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            c.bufferOffset = stencil_at / 4 * 5;
            vkCmdCopyImageToBuffer(cb, mark_lo_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mark_buf_.buffer, 1, &c);
            c.bufferOffset = stencil_at / 4 * 13;
            vkCmdCopyImageToBuffer(cb, mark_hi_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, mark_buf_.buffer, 1, &c);
            mem_barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            tie_mark_frame_ = true;
        }
        // (the volume fog's passes. pre: the fog object's passes and the vfx into the pre-pass pair, before the colour
        // pass as the game records them (the HF capture: rt 42 / 44 before the opaque rt 46; the colour pass's gsys_user5
        // then reads AfterWater). Else the composite over the scene colour, after the colour pass)
        auto record_fog = [&](bool pre) {
            if (!pre) {
                // (the linear depth of the frame's final depth: cNLD)
                barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                        VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
            // (cNLD / cHalfNLD: the prepass's linear depth chain (pass_linear_depth_grid), as the game's composite reads them (s30: #3672, #3578))
            // (the blocks again for the composite and the vfx: c3 the camera block, c4 the environment)
            UniformBlock b3, b4;
            b3.name = "gsys_context", b4.name = "gsys_environment";
            std::vector<uint8_t> c3(scene.block_size(b3), 0), c4(scene.block_size(b4), 0);
            scene.block(b3, fc, DrawContext{}, c3);
            scene.block(b4, fc, DrawContext{}, c4);
            const uint32_t lin = (uint32_t)clamp_sampler_;
            const uint32_t water = Pool::handle(water_frame_ ? water_id_[kWaterMerge] : neutral_id_[(int)Neutral::WaterVolume], lin);
            auto vol = [&](int i) { return Pool::handle(fog_vol_id_[i], lin); };
            if (pre) {
                // (stage 0xc after the deferred lighting, pass_scene_pipeline 0x80662cec..0x80662ee0).
                // The fog object's gates (+0x18 == 1, +0x38 bit 0 clear) hold from f_80dd9ae0 on. pass_fog_prepass_depth
                // 0x8028a7f0: " Depth For FogPrePass " cleared to 1.0 (pass_rt_setup, the s32 capture's clear of #3607), then the
                // key draws FogPrePass::OpaWaterDepth / XluWaterDepth (Model program 1541, 82d6442d, and 6393d9f1 in the
                // capture): not drawn (the water materials' program for that key is untraced). pass_skin_shading (skin models,
                // none here) and pass_fog_half_depth (the same water draws at 960) draw nothing the composite reads.
                // pass_reduce_prepass 0x8027a310 is not recorded: f_8027be40 finds no vfx emitter set in group 0x400000 (no
                // vfx), and with it fog TYPE 3 (pass_fog_type3 0x802a54e0, gated on its target). pass_fog_water 0x8028b110:
                // "FogPrePass BeforeWataer" (c0) and "FogPrePass AfterWater" (c1) cleared to the fog object's +0x28, (0, 0, 0, 1)
                // (f_80dd9800); then the vfx (none), the fluid fog f_80295650 (128f711b: not drawn, the fluid object
                // [[[g_84c9e740]+0x1e8]+0xb68] is not made) and the vfx again (none))
                {
                    barrier(cb, fog_water_depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                            VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
                    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                    da.imageView = fog_water_depth_view_, da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
                    da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, da.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    da.clearValue.depthStencil = {1.0f, 0};
                    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                    ri.renderArea = {{0, 0}, {t_.width, t_.height}};
                    ri.layerCount = 1, ri.pDepthAttachment = &da;
                    begin_rendering(cb, &ri);
                    end_rendering(cb);
                    barrier(cb, fog_water_depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                            VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                    const VkClearColorValue pre{{0, 0, 0, 1}};
                    const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
                    for (const Image& im : fog_pre_) {
                        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                        vkCmdClearColorImage(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, &pre, 1, &r);
                        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                    }
                }
                // (the vfx (set_vfx) into the pair, after the clear: vfx_draw_by_method 0x8027bfe0 ->
                // draw_method_dispatch 0x8027c9e0 (the list built by f_8027ce80, sorted by f_8027ce10, drawn by vfx_draw_method
                // 0x8027c880 / vfx_draw 0x81270d60; the order is the caller's). Both pair targets are the colour
                // attachments (the program writes two outputs), the half depth (depth_half_, the game's 960x540 D32F) the depth
                // attachment, tested and not written)
                vfx_drawn_ = 0;
                // (the compared present: pass_fog_water's effects on their port (set_vfx_port), vfx_draw_by_method 0x8027bfe0's
                // draw_method_dispatch calls (return 0x8027c280) with method 5, then 3, in the game's order (pass_fog_water
                // 0x8028bc3c / 0x8028c114: both into the pair the pass's RT at fog view +0x510 binds). The fluid fog f_80295650
                // between them is not drawn)
                std::vector<const VfxPortCall*> port_calls;
                if (vfx_port_.valid)
                    for (const VfxPortCall& c : vfx_port_.frame.calls)
                        if (c.run && c.caller == 0x8027c280 && (c.method == 5 || c.method == 3)) port_calls.push_back(&c);
                if ((!vfx_.empty() || vfx_port_.valid) && fog_pre_view_[0] && fog_pre_view_[1] && nld_frame_ && !arena.full) {
                    namespace ctx = layout::context;
                    const uint32_t hw = std::max(1u, t_.width / 2), hh = std::max(1u, t_.height / 2);
                    // (c13 NnVfx3ViewParam: draw_method_dispatch's header (+0x20 0.1, 1000; +0x30 pi/2, pi/2, 0, 0.001, the
                    // 0x1c8 tail cleared), f_8027d040 (0x8027cc1c) from the view rows, the projection, the viewport
                    // max(int(w), 1) x max(int(h), 1) and near / far, then f_8027cde0 (0x8027cc30): +0x30 = [[sys+0x1030]+0x22d0],
                    // +0x34 = the fovy; +0x200 = f_812bb500(out, 0x200) (a hash; not written here: 0))
                    const std::vector<uint8_t> c13 = vfx_c13(c3, hw, hh);
                    if (std::getenv("ZOO_VFX_C13")) {
                        std::printf("zoo: vfx c13");
                        for (size_t o = 0; o < 0x200; o += 4) {
                            float f;
                            std::memcpy(&f, c13.data() + o, 4);
                            std::printf("%s%g", o % 16 ? " " : (o ? " |" : " "), f);
                        }
                        std::printf("\n");
                    }
                    std::vector<uint8_t> hc3 = c3;   // (Context: the camera block at the pass's half size, as the composite's)
                    {
                        const float sz[4] = {(float)hw, (float)hh, 1 / (float)hw, 1 / (float)hh};
                        std::memcpy(hc3.data() + ctx::target_size__render_size, sz, sizeof sz);
                    }
                    if (const char* cbd = std::getenv("ZOO_VFX_CB_DUMP")) {   // (debug: the pass's Context and Env blocks as bound)
                        for (const auto& [suf, v] : {std::pair{".ctx", &hc3}, std::pair{".env", &c4}})
                            if (FILE* fp = std::fopen((std::string(cbd) + suf).c_str(), "wb")) std::fwrite(v->data(), 1, v->size(), fp), std::fclose(fp);
                    }
                    for (const Image& im : fog_pre_)
                        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
                    barrier(cb, depth_half_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                            VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT |
                                                              VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT,
                            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                    {   // (the frame's earlier writes (the fog volumes' compute, the half depth, the sky LUT) made visible to the
                        // draws' vertex stage too: the vfx vertex shaders sample them)
                        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
                        mb.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, mb.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
                        mb.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
                        mb.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT;
                        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
                        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
                        vkCmdPipelineBarrier2(cb, &di);
                    }
                    VkRenderingAttachmentInfo ca[2] = {{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}, {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO}};
                    for (int i = 0; i < 2; i++) {
                        ca[i].imageView = fog_pre_view_[i], ca[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                        ca[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                    }
                    VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                    da.imageView = depth_half_view_, da.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
                    da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, da.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
                    VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
                    ri.renderArea = {{0, 0}, {hw, hh}};
                    ri.layerCount = 1, ri.colorAttachmentCount = 2, ri.pColorAttachments = ca, ri.pDepthAttachment = &da;
                    begin_rendering(cb, &ri);
                    pool_.bind(cb);
                    fixed_state(cb, dev, hw, hh);
                    const uint32_t lin_s = (uint32_t)clamp_sampler_;
                    const uint32_t black = Pool::handle(neutral_id_[(int)Neutral::Black], lin_s);
                    for (const VfxPortCall* c : port_calls)
                        for (const VfxPortDraw& d : c->draws) {
                            if (arena.full) break;
                            const int r = vfx_port_draw(d, hc3, c4, 2, true);
                            if (r < 0) break;
                            vfx_drawn_ += (uint32_t)r;
                        }
                    if (vfx_port_.valid) {
                        std::string sk;
                        for (const auto& [w, n] : vfx_port_skips) sk += ", " + std::to_string(n) + " " + w;
                        std::fprintf(stderr, "hr: effects port: fog pre-pass: %zu calls, %u draws recorded; %zu textures bound black%s\n", port_calls.size(),
                                     vfx_drawn_, vfx_port_black, sk.c_str());
                    }
                    for (VfxGpu& g : vfx_) {
                        if (vfx_port_.valid) break;   // (the port's draws stand in for set_vfx's)
                        if (arena.full) break;
                        if (g.d.cube) continue;
                        if (const char* only = std::getenv("ZOO_VFX_ONLY"); only && g.d.name.find(only) == std::string::npos) continue;   // (debug A/B: only the draws whose name contains it)
                        if (!vfx_draw(g, hc3, c4, c13, false)) break;
                        vfx_drawn_++;
                    }
                    vkCmdSetPrimitiveTopology(cb, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
                    end_rendering(cb);
                    for (const Image& im : fog_pre_)
                        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                                VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
                }
                fog_pre_frame_ = fog_pre_[1].image != VK_NULL_HANDLE;
                return;
            }
            // (the composite, fog_pre_pass TYPE 2: the scene colour copied to fog_src_ (cDstBuffer), then drawn over in place.
            // c3 the camera block with the half-size target at +0x120 (the game's: its pre-pass buffers are 960x540), c4 the
            // environment. Samplers: set A (0-2), cWaterDepth (fog_water_depth_), the water volume mask (Black2D), the
            // sky's in-scatter (the LUT when pass_sky_lut ran; else black and env +0x668 is 0), cNLD / cHalfNLD (nld_),
            // cFogPrePass = AfterWater (fog_pre_[1]) and cFogPrePassBeforeWater = BeforeWater (fog_pre_[0]) (the s32
            // capture: #3615 and #3616), cDstBuffer (nearest). cSkyInScatter is the sky's LUT when pass_sky_lut ran (pass_vegetation_compute 0x802916f8: view+0xe0))
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
            barrier(cb, fog_src_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkImageCopy ic{};
            ic.srcSubresource = ic.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            ic.extent = {t_.width, t_.height, 1};
            vkCmdCopyImage(cb, color_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, fog_src_.image, VK_IMAGE_LAYOUT_GENERAL, 1, &ic);
            barrier(cb, fog_src_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            std::vector<uint8_t> h3 = c3;
            {
                namespace ctx = layout::context;
                const float hw = (float)std::max(1u, t_.width / 2), hh = (float)std::max(1u, t_.height / 2);
                const float sz[4] = {hw, hh, 1 / hw, 1 / hh};
                std::memcpy(h3.data() + ctx::target_size__render_size, sz, sizeof sz);
            }
            StageBinding sb[2];
            sb[0].blocks.emplace_back(3, h3);
            sb[1].blocks.emplace_back(3, h3), sb[1].blocks.emplace_back(4, c4);
            const uint32_t nld_near = Pool::handle(nld_id_, (uint32_t)nearest_sampler_);
            sb[1].textures = {{0, vol(kVolAddA)},
                              {1, vol(kVolMulA)},
                              {2, vol(kVolShadowA)},
                              {3, Pool::handle(fog_water_depth_id_, (uint32_t)nearest_sampler_)},
                              // (location 4 is cWaterVolumeMask and 5 cSkyInScatter (C: the variation's reflection;
                              // the HF capture's c2+0x40 = id5193 the 480x270 water merge, c2+0x48 = id726 the 256x256 sky LUT))
                              {4, water},
                              {5, sky_frame_ ? Pool::handle(sky_lut_id_, (uint32_t)clamp_sampler_) : Pool::handle(neutral_id_[(int)Neutral::BlackOpaque], lin)},
                              {6, nld_near},
                              {7, Pool::handle(nld_half_id_, (uint32_t)nearest_sampler_)},
                              {8, Pool::handle(fog_pre_id_[1], lin)},
                              {9, Pool::handle(fog_pre_id_[0], lin)},
                              {10, Pool::handle(fog_src_id_, (uint32_t)nearest_sampler_)}};
            VkRenderingAttachmentInfo fa{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            fa.imageView = color_view_, fa.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            fa.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, fa.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingInfo fi{VK_STRUCTURE_TYPE_RENDERING_INFO};
            fi.renderArea = {{0, 0}, {t_.width, t_.height}};
            fi.layerCount = 1, fi.colorAttachmentCount = 1, fi.pColorAttachments = &fa;
            begin_rendering(cb, &fi);
            pool_.bind(cb);
            fixed_state(cb, dev, t_.width, t_.height);
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), fog_composite_, sb, push);
            if (!arena.full) {
                VertexFetch qf[16];
                quad_fetch(qf);
                vertex_input_and_program(cb, dev, fog_composite_, qf, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdDraw(cb, 6, 1, 0, 0);
            }
            end_rendering(cb);
        };
        if (fog_frame_) record_fog(true);
        if (query_) vkCmdBeginQuery(cb, query_, 0, 0);
        begin_rendering(cb, &ri);
        pool_.bind(cb);
        fixed_state(cb, dev, t_.width, t_.height);
        bool copied = false;
        // (gsys_color_buffer: the opaque draws' colour at half size (pass_half_color), before the first translucent draw or at
        // the end. STOPGAP(half-copy): the game's point in the layer list is untraced)
        auto copy_half = [&](bool resume) {
            copied = true;
            end_rendering(cb);
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
            barrier(cb, half_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
            VkImageBlit b{};
            b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            b.srcOffsets[1] = {(int32_t)t_.width, (int32_t)t_.height, 1};
            b.dstOffsets[1] = {(int32_t)half_.width, (int32_t)half_.height, 1};
            vkCmdBlitImage(cb, color_.image, VK_IMAGE_LAYOUT_GENERAL, half_.image, VK_IMAGE_LAYOUT_GENERAL, 1, &b, VK_FILTER_LINEAR);
            barrier(cb, half_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_BLIT_BIT,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            if (!resume) return;
            ca.loadOp = da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
            begin_rendering(cb, &ri);
            pool_.bind(cb);
            fixed_state(cb, dev, t_.width, t_.height);
        };
        bool colour_patches_drawn = false;
        for (size_t k = 0; k < items.size(); k++) {
            const Item& it = items[k];
            if (arena.full) break;
            if (k >= first_late && !copied) copy_half(true);
            const int tsel = terrain_pick(it, SceneInputs::kPassCullColour);   // (the engine's terrain selection)
            if (tsel >= 0) {   // (the record patches in place of hr's tiles, once)
                if (colour_patches_drawn) continue;
                colour_patches_drawn = true;
                bool ok = true;
                for (const Draw& pd : terrain_patches[SceneInputs::kPassCullColour]) {
                    Item ip = it;
                    ip.d = &pd;
                    if (!(ok = draw_one(ip, pd, SceneInputs::kPassCullColour, true))) break;
                }
                if (!ok) break;
                continue;
            }
            if (it.d->shadow_only && tsel < 0) continue;   // (Draw::shadow_only: the cascades only)
            const int sl = set_lod(it, SceneInputs::kPassCullColour);   // (an instance set's: the drawer's)
            if (sl == kSetNotDrawn) continue;
            const JobDraw* jd = nullptr;   // (the render jobs' draw of the item (job_draw))
            const bool by_job = sl == kNotSet && job_draw(it, SceneInputs::kPassCullColour, jd);
            if (!by_job && sl == kNotSet && it.inst != kNoInstance && view_culled[it.inst] == 1) continue;   // (the main view's draw and view bits)
            // (the main view's near and side planes; DrawSet: drawn when a 'world' or 'once' entry takes it)
            const bool culled = by_job ? !jd : sl == kNotSet && ((it.inst != kNoInstance && view_culled[it.inst]) || port_shape_culled(it, colour_queues));   // (region E2's lists)
            if (culled && !(drawset_pass() && !it.d->fixed_rec)) continue;
            g_drawset_culled = culled;
            Item cit = sl == kNotSet ? it : set_item(it, sl);
            if (jd) cit = set_item(it, jd->lod), cit.job = jd;
            const bool drawn = draw_one(cit, *it.d, SceneInputs::kPassCullColour, true);
            g_drawset_culled = false;
            if (!drawn) break;
        }
        if (!copied) copy_half(false);
        else end_rendering(cb);
        if (scene.guest_objects())
            std::fprintf(stderr, "hr: render jobs' draw decisions at present %lld: prepass %u items decided, %u drawn (%u as region E2's lists hold them); colour %u decided, %u drawn (%u as the lists); cascades %u / %u / %u decided, %u / %u / %u drawn (%u / %u / %u as the records' bits)\n",
                         (long long)scene.guest_objects()->present, job_decided[0], job_drawn[0], job_as_lists[0], job_decided[1], job_drawn[1], job_as_lists[1],
                         job_decided[2], job_decided[3], job_decided[4], job_drawn[2], job_drawn[3], job_drawn[4], job_as_lists[2], job_as_lists[3], job_as_lists[4]);
        if (query_) vkCmdEndQuery(cb, query_, 0);
        // (the volume fog's tail: the fog object's passes, the vfx, then the composite (f_802a7380, stage 0x10) over the
        // scene colour, before the post passes; the froxel chain ran before the colour pass)
        // (the volume fog's passes, recorded after the colour pass (its depth_ still an attachment, its colour too))
        if (fog_frame_) record_fog(false);
        barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, fog_frame_ ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    };
    if (static_pass) {   // (the static maps' own submission; then the arena starts over for the frame)
        const uint32_t draws = st.draws;
        const bool sok = dev.run_or_drop([&](VkCommandBuffer cb) {
            record(cb);
            return !arena.full;
        });
        if (arena.full) return error = "the static depth shadow's arena overflowed (not submitted)", false;
        if (!sok) return error = "the static depth shadow's submission failed", false;
        static_drawn_ = stat_key;
        static_pass = false;
        st.draws = draws;
        arena.at = 0, arena.full = false, arena.saved = 0;
        arena.sink.clear(), arena.shared.clear();
        storage.clear();   // (the storage buffers were placed in the arena: placed again)
    }
    const bool ok = dev.run_or_drop([&](VkCommandBuffer cb) {
        record(cb);
        return !arena.full;
    });
    frame_++;
    if (ok && sky_frame_ && sky_rec_map) {
        vmaInvalidateAllocation(dev.vma, arena_.alloc, 0, VK_WHOLE_SIZE);
        std::memcpy(sky_record_, sky_rec_map, sizeof sky_record_);
    }
    if (ok && cube_frame_ && cube_rec_map) {
        vmaInvalidateAllocation(dev.vma, arena_.alloc, 0, VK_WHOLE_SIZE);
        std::memcpy(cube_record_, cube_rec_map, sizeof cube_record_);
    }
    if (ok && tie_mark_frame_) {
        vmaInvalidateAllocation(dev.vma, mark_buf_.alloc, 0, VK_WHOLE_SIZE);
        const size_t n = (size_t)t_.width * t_.height;
        tie_counts_.assign(mark_buf_.map + n * 4, mark_buf_.map + n * 5);
        const uint64_t* lo = (const uint64_t*)(mark_buf_.map + n * 5);
        const uint64_t* hi = (const uint64_t*)(mark_buf_.map + n * 13);
        tie_colour_.assign(n, 0);
        for (size_t i = 0; i < n; i++) tie_colour_[i] = tie_counts_[i] >= 2 && lo[i] != hi[i];
    }
    st.arena_bytes = arena.at, st.arena_shared = arena.saved;
    if (arena.full) return error = "the frame's arena overflowed (the frame was dropped, not submitted)", false;
    if (!ok) return error = "the frame's submission failed", false;
    if (query_) {
        uint64_t r[3] = {};
        if (vkGetQueryPoolResults(dev.device, query_, 0, 1, sizeof r, r, sizeof r, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS)
            st.vs_invocations = r[0], st.clip_primitives = r[1], st.fs_invocations = r[2];
    }
    if (g_probe.pool && g_probe.used) {
        std::vector<uint64_t> r(g_probe.used);
        if (vkGetQueryPoolResults(dev.device, g_probe.pool, 0, g_probe.used, r.size() * 8, r.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) ==
            VK_SUCCESS) {
            std::printf("zoo: pixel probe (%d, %d): %u draws probed\n", g_probe.x, g_probe.y, g_probe.used);
            for (uint32_t i = 0; i < g_probe.used; i++)
                if (r[i])
                    std::printf("zoo: pixel probe: #%u pass %u (%ux%u) layer %d trace %u fs %016llx samples %llu %s\n", i, g_probe.rows[i].pass,
                                g_probe.rows[i].w, g_probe.rows[i].h, g_probe.rows[i].layer, g_probe.rows[i].tseq,
                                (unsigned long long)g_probe.rows[i].fs, (unsigned long long)r[i], g_probe.rows[i].what.c_str());
        }
    }
    return true;
}

bool Renderer::present(const Tonemap& tm, Presented& out, std::string& error) {
    if (targets_fresh_) return error = "nothing rendered", false;
    if (!post_tonemap_.vs.object || !post_present_.vs.object) return error = "the post programs are not loaded (load_post)", false;
    Device& dev = *dev_;
    Arena arena{arena_, arena_guest_};
    // (two submissions: the post passes up to SMAA's edge pass, then (its counter checked on the CPU) the rest. cb: the
    // one being recorded, which the helpers below use)
    VkCommandBuffer cb = VK_NULL_HANDLE;
    const bool smaa = tm.smaa && smaa_ready_;
    smaa_count_ = smaa_groups_ = 0;
    Arena::A zero = arena.alloc(64 * 1024);
    VertexFetch fetch[16];
    quad_fetch(fetch);
    // (one full-screen pass of a post program into `view`, of w x h (0: the frame's size); add: blend ONE + dst x
    // CONSTANT_COLOR (1, 1, 1, 1) onto what the target holds (in GENERAL), RGB only (the bloom's upsample), else the
    // target's contents are discarded)
    auto pass = [&](VkImage target, VkImageView view, const Program& p, const StageBinding sb[2], uint32_t w = 0, uint32_t h = 0,
                    bool add = false) {
        w = w ? w : t_.width, h = h ? h : t_.height;
        barrier(cb, target, VK_IMAGE_ASPECT_COLOR_BIT, add ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, add ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT : 0,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
        VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        ca.imageView = view, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        ca.loadOp = add ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {w, h}};
        ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
        begin_rendering(cb, &ri);
        pool_.bind(cb);
        fixed_state(cb, dev, w, h);
        if (add) {
            const VkBool32 on = VK_TRUE;
            const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_OP_ADD,
                                             VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_OP_ADD};
            const VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
            const float one[4] = {1, 1, 1, 1};
            dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
            dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
            dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &rgb);
            vkCmdSetBlendConstants(cb, one);
        }
        uint8_t push[kPushBytes] = {};
        bind_banks(arena, zero.addr, pool_.window_table(), p, sb, push);
        if (arena.full) { end_rendering(cb); return; }   // (not drawn: present fails)
        vertex_input_and_program(cb, dev, p, fetch, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
        pool_.push(cb, push, kPushBytes);
        vkCmdDraw(cb, 6, 1, 0, 0);
        end_rendering(cb);
    };
    // (a target just drawn, read by the next pass)
    auto to_read = [&](VkImage im) {
        barrier(cb, im, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    };
    // (SMAA's push constants (c0 + 0x10, smaa_ndsr_blend_dispatch 0x81503720): the input, edges and weights sizes
    // and their inverses, the UV clamp of the whole frame, the output's quantisation mask (B10G11R11, NVN 0x3f: {0xffff,
    // 0xffff, 0x1ffff, 0}), offset (0, 0), size - 1, sub-offset (0, 0), the edge list's capacity in u32)
    uint8_t smaa_push[0x74] = {};
    {
        const float W = (float)t_.width, H = (float)t_.height, EW = (float)((t_.width + 3) / 4), EH = (float)((t_.height + 3) / 4);
        const float f[16] = {1 / W, 1 / H, W, H, 1 / EW, 1 / EH, EW, EH, 1 / W, 1 / H, W, H, 0.5f / W, 0.5f / H, (W - 0.5f) / W, (H - 0.5f) / H};
        std::memcpy(smaa_push, f, sizeof f);
        const uint32_t q[4] = {0xffff, 0xffff, 0x1ffff, 0};
        std::memcpy(smaa_push + 0x40, q, sizeof q);
        const int32_t i[6] = {0, 0, (int32_t)t_.width - 1, (int32_t)t_.height - 1, 0, 0};
        std::memcpy(smaa_push + 0x50, i, sizeof i);
        std::memcpy(smaa_push + 0x68, &smaa_list_cap_, 4);
    }
    bool dispatched = true;   // (false: a dispatch's bindings fell outside its layout, or the arena filled: not recorded)
    auto dispatch = [&](const ComputeProgram& p, const ComputeBinding& b, const uint32_t grid[3]) {
        uint8_t push[kPushBytes] = {};
        if (!bind_compute(arena, zero.addr, pool_.window_table(), p, b, grid, push)) return dispatched = false;
        pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
        const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
        dev.vkCmdBindShadersEXT(cb, 1, &stage, &p.cs.object);
        pool_.push(cb, push, kPushBytes);
        vkCmdDispatch(cb, grid[0], grid[1], grid[2]);
        return true;
    };
    bool ok = dev.run([&](VkCommandBuffer cmd) {
        cb = cmd;
        // (the depth of field, pass_dof_stage 0x8027f550, before the bloom. Each pass's RegisterUBO (c3 of both stages) as
        // blocks2_sage captured it (C, 1920x1080), the frame-size and camera members computed)
        if (tm.dof && (!tm.dof_run.ran || tm.dof_run.draws) && post_dof_[kDofMipmap].vs.object && post_dof_[kDofFinal].vs.object) {
            const float W = (float)t_.width, H = (float)t_.height;
            auto set4 = [](std::vector<uint8_t>& reg, uint32_t off, float a, float b, float c, float d) {
                const float v[4] = {a, b, c, d};
                std::memcpy(reg.data() + off, v, sizeof v);
            };
            // (dof_mipmap: +0x00 (W/4, H/4, 4/W, 4/H) as captured (I: the bloom mask's size, not read); +0x20..+0x5f the
            // quad's matrix rows (2, 0, 0, 0), (0, 2, 0, 0), (0, 0, 0, -1), (0, 0, 0, 1); cDepthParam +0x70 (-1, 1, 0, 0);
            // cTexParam +0x80 half a scene texel (0.5/W, 0.5/H). cTexColor (location 0): the scene colour)
            std::vector<uint8_t> mip(0x90, 0);
            set4(mip, 0x00, W / 4, H / 4, 4 / W, 4 / H);
            set4(mip, 0x20, 2, 0, 0, 0), set4(mip, 0x30, 0, 2, 0, 0), set4(mip, 0x40, 0, 0, 0, -1), set4(mip, 0x50, 0, 0, 0, 1);
            set4(mip, 0x70, -1, 1, 0, 0);
            set4(mip, 0x80, 0.5f / W, 0.5f / H, 0, 0);
            StageBinding mb[2];
            mb[0].blocks.emplace_back(3, mip), mb[1].blocks.emplace_back(3, mip);
            mb[1].textures = {{0, Pool::handle(color_id_, (uint32_t)clamp_sampler_)}};
            pass(dof_.image, dof_view_, post_dof_[kDofMipmap], mb, dof_.width, dof_.height);
            to_read(dof_.image);
            // (dof_final: tm.dof_run's numbers, else STOPGAP(dof-params): cParam0 +0x00 (0.75, 2^0.75, 5600, 0); +0x20 / +0x30 the quad's rows; cMulParam +0x40 and
            // cAddParam +0x50 (the far ramp: t = 0 at 550.75, 1 at 3006.75 view units); cNearFarParam +0x60 (1/n,
            // 1/n - 1/f, the triangle's z -0.9996448 (I: a constant), 0); cDepthParam +0x70 (-1, 1, 0, 0): the triangle
            // sits just beyond the near plane, the depth test (less-or-equal) passes everything drawn and the clear.
            // cTexDepth (location 0) the scene depth, cTexMipMap (location 1) dof_)
            std::vector<uint8_t> fin(0x80, 0);
            set4(fin, 0x20, 2, 0, 0, 0), set4(fin, 0x30, 0, 2, 0, 0);
            if (const DofRun& r = tm.dof_run; r.ran) {
                auto put4 = [&](uint32_t off, const float (&v)[4]) { std::memcpy(fin.data() + off, v, sizeof v); };
                put4(0x00, r.level), put4(0x40, r.scale), put4(0x50, r.offset), put4(0x60, r.range), put4(0x70, r.depth_mode);
            } else {
                set4(fin, 0x00, 0.75f, 1.681793f, 5600, 0);
                set4(fin, 0x40, 0.000407164072f, 0, 0, 0);
                set4(fin, 0x50, -0.224244595f, 0, 0, 0);
                set4(fin, 0x60, 1 / tm.dof_near, 1 / tm.dof_near - 1 / tm.dof_far, -0.999644756f, 0);
                set4(fin, 0x70, -1, 1, 0, 0);
            }
            StageBinding fb[2];
            fb[0].blocks.emplace_back(3, fin), fb[1].blocks.emplace_back(3, fin);
            fb[1].textures = {{0, Pool::handle(depth_id_, (uint32_t)clamp_sampler_)}, {1, Pool::handle(dof_id_, (uint32_t)clamp_sampler_)}};
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT);
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            ca.imageView = color_view_, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            ca.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
            VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};   // (read only: no store)
            da.imageView = depth_view_, da.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
            da.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, da.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
            VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
            ri.renderArea = {{0, 0}, {t_.width, t_.height}};
            ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca, ri.pDepthAttachment = &da;
            begin_rendering(cb, &ri);
            pool_.bind(cb);
            fixed_state(cb, dev, t_.width, t_.height);
            vkCmdSetDepthTestEnable(cb, VK_TRUE);
            vkCmdSetDepthCompareOp(cb, VK_COMPARE_OP_LESS_OR_EQUAL);
            const VkBool32 on = VK_TRUE;
            const VkColorBlendEquationEXT eq{VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
                                             VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD};
            const VkColorComponentFlags rgb = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
            dev.vkCmdSetColorBlendEnableEXT(cb, 0, 1, &on);
            dev.vkCmdSetColorBlendEquationEXT(cb, 0, 1, &eq);
            dev.vkCmdSetColorWriteMaskEXT(cb, 0, 1, &rgb);
            uint8_t push[kPushBytes] = {};
            bind_banks(arena, zero.addr, pool_.window_table(), post_dof_[kDofFinal], fb, push);
            if (!arena.full) {   // (not drawn: present fails)
                vertex_input_and_program(cb, dev, post_dof_[kDofFinal], fetch, quad_.buffer, arena_.buffer, zero.addr - arena_.address, push);
                pool_.push(cb, push, kPushBytes);
                vkCmdDraw(cb, 6, 1, 0, 0);
            }
            end_rendering(cb);
            barrier(cb, color_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                    VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            barrier(cb, depth_.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                    VK_ACCESS_2_TRANSFER_READ_BIT);
        }
        // (the bloom chain, pass_bloom_stage 0x8027e6c0. One register file (RegisterUBO, c3 of every stage) as the game keeps it:
        // each pass sets its own members, the rest keep earlier passes' values)
        const bool bloom = tm.bloom && post_bloom_[kBloomMask].vs.object;
        if (bloom) {
            std::vector<uint8_t> reg(0x90, 0);
            auto set4 = [&](uint32_t off, float a, float b, float c, float d) {
                const float v[4] = {a, b, c, d};
                std::memcpy(reg.data() + off, v, sizeof v);
            };
            auto sampled = [&](int image) { return Pool::handle(image, (uint32_t)clamp_sampler_); };
            auto run = [&](int prog, int dst, int src, bool add = false, uint32_t src_handle = 0) {
                StageBinding sb[2];
                sb[0].blocks.emplace_back(3, reg), sb[1].blocks.emplace_back(3, reg);
                sb[1].textures = {{0, src_handle ? src_handle : sampled(bloom_id_[src])}};
                if (prog == kBloomUp) sb[0].textures = {{0, Pool::handle(neutral_id_[(int)Neutral::White], (uint32_t)clamp_sampler_)}};
                pass(bloom_[dst].image, bloom_view_[dst], post_bloom_[prog], sb, bloom_[dst].width, bloom_[dst].height, add);
                to_read(bloom_[dst].image);
            };
            // (mask: the frame's scene colour into a quarter; cNearFarTexSize +0x40 (1 - n/f, 1/(f - n), 1/source size; n 0.1,
            // f 25000 as captured, STOPGAP(bloom-near-far)); cLuminanceWeight +0x00 (Rec. 601, -BloomThreshold); cThresholdParam +0x10
            // (BloomClampedLuminance, 0, BloomIntensity, the colour clamp 10000))
            set4(0x40, 0.999996f, 4.000016e-06f, 1.0f / t_.width, 1.0f / t_.height);
            set4(0x00, 0.2989117f, 0.5866104f, 0.1144779f, -tm.bloom_threshold);
            set4(0x10, tm.bloom_clamp, 0, tm.bloom_intensity, 10000.0f);
            run(kBloomMask, 0, -1, false, sampled(color_id_));
            // (per level: reduce from the one before, then the Gaussian along x into the ping image and along y back;
            // cGaussianParam +0x70 the step, (1/W, 0) or (0, 1/H))
            for (int n = 1; n <= 4; n++) {
                run(kBloomReduce, n, n - 1);
                set4(0x70, 1.0f / bloom_[n].width, 0, 0, 0);
                run(kBloomGaussX, 4 + n, n);
                set4(0x70, 0, 1.0f / bloom_[n].height, 0, 0);
                run(kBloomGaussY, n, 4 + n);
            }
            // (upsample: level n + 1 added into level n, n = 3, 2, 1; cComposeColor +0x60 (1, 1, 1, 1), cParam6 +0x80
            // (1, 0, 0, 0); cTextureAutoExposure the white 2D texture, as the game binds)
            set4(0x60, 1, 1, 1, 1);
            set4(0x80, 1, 0, 0, 0);
            for (int n = 3; n >= 1; n--) run(kBloomUp, n, n + 1, true);
        }
        // (the tonemap, hdr_compose: HdrComposeParam (cColorTransformRow0..2, cBaseParam: .x the vertex stage's z, .y the bloom
        // exponent, .z k) at the fragment stage's c3 and the vertex stage's c4 (location 1, the sharcb's reflection); cHDRImage
        // at sampler location 0, cBloom at 1 (bloom level 1; black without the bloom))
        std::vector<uint8_t> param(64, 0);
        std::memcpy(param.data(), tm.m, sizeof tm.m);
        const float base[4] = {0, tm.p, tm.k, 0};
        std::memcpy(param.data() + 0x30, base, sizeof base);
        StageBinding tb[2];
        tb[0].blocks.emplace_back(4, param);
        tb[1].blocks.emplace_back(3, param);
        tb[1].textures = {{0, Pool::handle(color_id_, (uint32_t)clamp_sampler_)},
                          {1, Pool::handle(bloom ? bloom_id_[1] : neutral_id_[(int)Neutral::Black], (uint32_t)clamp_sampler_)}};
        pass(tonemapped_.image, tonemapped_view_, post_tonemap_, tb);
        barrier(cb, tonemapped_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        // (SMAA's clears and edge pass (pass_smaa_edge 0x80271be0): edges and weights zeroed (pass_texture_clear), then 26fe0c70 over
        // 32x24-pixel tiles: t3 the tonemapped image (linear, clamped), i0 the edges, s8 the edge list, s9 the counter)
        if (smaa) {
            const VkClearColorValue zero_c{};
            const VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            for (const Image* im : {&smaa_edges_, &smaa_weights_}) {
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                        VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
                vkCmdClearColorImage(cb, im->image, VK_IMAGE_LAYOUT_GENERAL, &zero_c, 1, &r);
                barrier(cb, im->image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_CLEAR_BIT,
                        VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                        VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
            }
            ComputeBinding b;
            b.push = smaa_push, b.push_bytes = sizeof smaa_push;
            b.tex = {{3, Pool::handle(tonemapped_id_, (uint32_t)clamp_sampler_)}};
            b.img = {{0, (uint32_t)smaa_edges_img_}};
            b.ssbo = {{8, smaa_list_guest_, smaa_list_cap_ * 4}, {9, smaa_args_guest_, 16}};
            const uint32_t grid[3] = {(t_.width + 31) / 32, (t_.height + 23) / 24, 1};
            if (!dispatch(smaa_[kSmaaEdges], b, grid)) return;
            // (the counter to the host, checked before the weight pass is recorded)
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
        }
    });
    if (!ok) return error = "the present's submission failed", false;
    if (arena.full || !dispatched) return error = arena.full ? "the present's arena overflowed" : "an SMAA dispatch's bindings outside its layout", false;
    // (s9 as the edge pass left it: {edge_count, groups_x, groups_y, groups_z}. The weight pass is dispatched with these
    // groups (the game: indirect from s9 + 4) only when they are in bounds: the groups what the list holds at most, y and
    // z 1. Otherwise s9 is reset to {0, 0, 1, 1} and the frame fails. The count may pass the list's capacity: the edge
    // program (26fe0c70) adds a wave's n edges to s9[0] unclamped, writes them from min(old count, capacity - n) (the
    // list's tail rewritten) and raises s9[1] to (that index + n + 95) / 96; the weight program (685adb41) skips an index
    // >= s9[0], and its groups bound the index below 96 x s9[1] <= the capacity)
    uint32_t args[4] = {};
    if (smaa) {
        vmaInvalidateAllocation(dev.vma, smaa_args_.alloc, 0, 16);
        std::memcpy(args, smaa_args_.map, 16);
        const ComputeProgram& wp = smaa_[kSmaaWeights];
        const uint64_t lanes = (uint64_t)std::max(1u, wp.local[0]) * std::max(1u, wp.local[1]) * std::max(1u, wp.local[2]);
        const uint64_t max_groups = (smaa_list_cap_ + lanes - 1) / lanes;
        smaa_count_ = args[0], smaa_groups_ = args[1];
        if (args[1] > max_groups || args[2] != 1 || args[3] != 1) {
            const uint32_t init[4] = {0, 0, 1, 1};
            std::memcpy(smaa_args_.map, init, sizeof init);
            vmaFlushAllocation(dev.vma, smaa_args_.alloc, 0, 16);
            char b[200];
            std::snprintf(b, sizeof b, "SMAA's edge pass left s9 = {%u, %u, %u, %u} (capacity %u, at most %llu groups): weight pass not run", args[0], args[1],
                          args[2], args[3], smaa_list_cap_, (unsigned long long)max_groups);
            return error = b, false;
        }
    }
    ok = dev.run([&](VkCommandBuffer cmd) {
        cb = cmd;
        // (SMAA's weight pass (685adb41: t4 the edges (nearest), t6 the area texture (linear), s8 the list, u10 = s9, i1 the
        // weights as R32_UINT) over the checked groups, then the neighbourhood pass (e7a39928 over 16x16-pixel tiles: t3 the
        // tonemapped image, t5 the weights read as RGBA8 (nearest), i2 the output), then s9's first 8 bytes cleared
        // (nvnCommandBufferClearBuffer after the pass): {0, 0, 1, 1} for the next frame)
        if (smaa) {
            VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, mb.srcAccessMask = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT;
            VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
            vkCmdPipelineBarrier2(cb, &di);
            ComputeBinding w;
            w.push = smaa_push, w.push_bytes = sizeof smaa_push;
            w.tex = {{4, Pool::handle(smaa_edges_tex_, (uint32_t)nearest_sampler_)}, {6, Pool::handle(smaa_area_tex_, (uint32_t)clamp_sampler_)}};
            w.img = {{1, (uint32_t)smaa_weights_img_}};
            w.ssbo = {{8, smaa_list_guest_, smaa_list_cap_ * 4}};
            w.ubo = {{10, smaa_args_guest_, 16, smaa_args_.address}};
            const uint32_t wgrid[3] = {args[1], 1, 1};
            if (args[1] && !dispatch(smaa_[kSmaaWeights], w, wgrid)) return;
            vkCmdPipelineBarrier2(cb, &di);
            ComputeBinding n;
            n.push = smaa_push, n.push_bytes = sizeof smaa_push;
            n.tex = {{3, Pool::handle(tonemapped_id_, (uint32_t)clamp_sampler_)}, {5, Pool::handle(smaa_weights_tex_, (uint32_t)nearest_sampler_)}};
            n.img = {{2, (uint32_t)smaa_out_img_}};
            barrier(cb, smaa_out_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            const uint32_t ngrid[3] = {(t_.width + 15) / 16, (t_.height + 15) / 16, 1};
            if (!dispatch(smaa_[kSmaaBlend], n, ngrid)) return;
            mb.srcStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            mb.srcAccessMask = VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT, mb.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            vkCmdPipelineBarrier2(cb, &di);
            vkCmdFillBuffer(cb, smaa_args_.buffer, 0, 8, 0);
            mb.srcStageMask = VK_PIPELINE_STAGE_2_CLEAR_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            mb.dstStageMask = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_HOST_BIT;
            mb.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT;
            vkCmdPipelineBarrier2(cb, &di);
            barrier(cb, smaa_out_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                    VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
        // (the present copy, agl_common's texture: its vertex stage's c3 RegisterUBO with uProjViewWorld's rows at +0x20
        // (C, from its code): x2 for the +-0.5 quad; uTexture at sampler location 0)
        std::vector<uint8_t> reg(0x60, 0);
        const float m[16] = {2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(reg.data() + 0x20, m, sizeof m);
        StageBinding pb[2];
        pb[0].blocks.emplace_back(3, reg);
        pb[1].textures = {{0, Pool::handle(smaa ? smaa_out_tex_ : tonemapped_id_, (uint32_t)clamp_sampler_)}};   // (#649, or no AA)
        pass(present_.image, present_view_, post_present_, pb);
        barrier(cb, present_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_READ_BIT);

        // (the stand-in, a cross-check behind --standin: shaders/tonemap.comp into its own image)
        if (tm.standin) {
            barrier(cb, standin_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
            struct {
                float m[12], p, k;
                uint32_t src, dst, width, height;
            } sp_push;
            std::memcpy(sp_push.m, tm.m, sizeof sp_push.m);
            sp_push.p = tm.p, sp_push.k = tm.k, sp_push.src = (uint32_t)color_id_, sp_push.dst = (uint32_t)standin_id_;
            sp_push.width = t_.width, sp_push.height = t_.height;
            pool_.bind(cb, VK_PIPELINE_BIND_POINT_COMPUTE);
            const VkShaderStageFlagBits stage = VK_SHADER_STAGE_COMPUTE_BIT;
            dev.vkCmdBindShadersEXT(cb, 1, &stage, &tonemap_);
            pool_.push(cb, &sp_push, sizeof sp_push);
            vkCmdDispatch(cb, (t_.width + 7) / 8, (t_.height + 7) / 8, 1);
            barrier(cb, standin_.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        }

        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {t_.width, t_.height, 1};
        vkCmdCopyImageToBuffer(cb, present_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback_.buffer, 1, &c);
        if (tm.standin) vkCmdCopyImageToBuffer(cb, standin_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, standin_readback_.buffer, 1, &c);
        c.imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        vkCmdCopyImageToBuffer(cb, depth_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, depth_readback_.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (!ok) return error = "the present's submission failed", false;
    if (arena.full || !dispatched) return error = arena.full ? "the present's arena overflowed" : "an SMAA dispatch's bindings outside its layout", false;
    for (Buffer* b : {&readback_, &depth_readback_, &standin_readback_}) vmaInvalidateAllocation(dev.vma, b->alloc, 0, VK_WHOLE_SIZE);
    const size_t n = (size_t)t_.width * t_.height;
    out.rgba.assign(readback_.map, readback_.map + n * 4);
    out.standin.clear();
    out.standin_differ = 0, out.standin_max = 0;
    if (tm.standin) out.standin.assign(standin_readback_.map, standin_readback_.map + n * 4);
    for (size_t i = 0; i < out.standin.size(); i++)
        if (i % 4 != 3 && out.rgba[i] != out.standin[i])
            out.standin_differ++, out.standin_max = std::max(out.standin_max, std::abs((int)out.rgba[i] - (int)out.standin[i]));
    out.covered.assign(n, 0);
    out.covered_pixels = 0;
    const float* depth = (const float*)depth_readback_.map;
    out.depth.assign(depth, depth + n);
    for (size_t i = 0; i < n; i++) out.covered_pixels += out.covered[i] = depth[i] != clear_depth_;
    return true;
}

bool Renderer::read_shadow(int which, PostImage& out, std::string& error) {
    if (which < 0 || which > 2 + SunShadow::kCascades || (which == 2 && static_coarse_id_ < 0)) return error = "read_shadow: no such target", false;
    const int layer = which >= 3 ? which - 3 : 0;
    const Image& im = which == 0 ? mask_ : which == 1 ? nld_ : which == 2 ? static_coarse_ : cascade_;
    const VkImageAspectFlags aspect = which >= 2 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const uint32_t texel = which >= 3 ? 2 : which == 0 && im.format == VK_FORMAT_R8G8_UNORM ? 2 : 4;   // (the cascades: D16; an RG8 mask)
    Device& dev = *dev_;
    Buffer buf;
    if (!dev.make_buffer((VkDeviceSize)im.width * im.height * texel, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true))
        return error = "read_shadow: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, aspect, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {aspect, 0, (uint32_t)layer, 1};
        c.imageExtent = {im.width, im.height, 1};
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = im.format, out.width = im.width, out.height = im.height;
        out.bytes.assign(buf.map, buf.map + (size_t)im.width * im.height * texel);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_shadow: the submission failed", false);
}

bool Renderer::read_prepass_depth(PostImage& out, std::string& error) {
    if (!prepass_kept_ || !prepass_buf_.map) return error = "read_prepass_depth: not kept (set_keep_prepass_depth before the frame)", false;
    vmaInvalidateAllocation(dev_->vma, prepass_buf_.alloc, 0, VK_WHOLE_SIZE);
    out.format = VK_FORMAT_D32_SFLOAT, out.width = t_.width, out.height = t_.height;
    out.bytes.assign(prepass_buf_.map, prepass_buf_.map + (size_t)t_.width * t_.height * 4);
    return true;
}

/// The last frame's camera alpha targets (0 colour, 1 depth); the result block's words into ca_results_
bool Renderer::read_camera_alpha(int which, PostImage& out, std::string& error) {
    if (!ca_drew_ || which < 0 || which > 1) return error = "read_camera_alpha: not drawn", false;
    if (ca_results_buf_.map) {
        vmaInvalidateAllocation(dev_->vma, ca_results_buf_.alloc, 0, VK_WHOLE_SIZE);
        ca_results_.assign((const uint32_t*)ca_results_buf_.map, (const uint32_t*)ca_results_buf_.map + 0x800);
    }
    Device& dev = *dev_;
    const Image& im = which ? ca_depth_ : ca_colour_;
    const VkImageAspectFlags aspect = which ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    Buffer buf;
    if (!dev.make_buffer((VkDeviceSize)im.width * im.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true)) return error = "read_camera_alpha: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, aspect, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {aspect, 0, 0, 1};
        c.imageExtent = {im.width, im.height, 1};
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = im.format, out.width = im.width, out.height = im.height;
        out.bytes.assign(buf.map, buf.map + (size_t)im.width * im.height * 4);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_camera_alpha: the submission failed", false);
}

/// The last frame's occlusion depth and query counts
bool Renderer::read_occlusion_depth(PostImage& out, std::vector<int64_t>& counts, std::string& error) {
    if (!occ_ran_ || !occ_depth_.image) return error = "read_occlusion_depth: not drawn", false;
    Device& dev = *dev_;
    const Image& im = occ_depth_;
    Buffer buf;
    if (!dev.make_buffer((VkDeviceSize)im.width * im.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true)) return error = "read_occlusion_depth: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 0, 1};
        c.imageExtent = {im.width, im.height, 1};
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = VK_FORMAT_D32_SFLOAT, out.width = im.width, out.height = im.height;
        out.bytes.assign(buf.map, buf.map + (size_t)im.width * im.height * 4);
    }
    dev.free_buffer(buf);
    counts.assign(occ_query_of_.size(), -1);
    if (ok && occ_queries_ && occ_query_n_) {
        std::vector<uint64_t> q(occ_query_n_);
        if (vkGetQueryPoolResults(dev.device, occ_queries_, 0, occ_query_n_, q.size() * 8, q.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT) == VK_SUCCESS)
            for (size_t i = 0; i < counts.size(); i++)
                if (occ_query_of_[i] >= 0) counts[i] = (int64_t)q[(size_t)occ_query_of_[i]];
    }
    return ok || (error = "read_occlusion_depth: the submission failed", false);
}

/// pass_closest_surface's colour targets (renderer.h kWaterSurfaceDepth .. kWaterMerge) as the last frame left them
bool Renderer::read_water(int which, PostImage& out, std::string& error) {
    if (which < 0 || which >= kWaterDepth || !water_t_[which].image) return error = "read_water: no such target", false;
    const Image& im = water_t_[which];
    static const uint32_t kTexel[kWaterDepth] = {4, 2, 4, 4, 16};
    const uint32_t texel = kTexel[which];
    Device& dev = *dev_;
    Buffer buf;
    if (!dev.make_buffer((VkDeviceSize)im.width * im.height * texel, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true))
        return error = "read_water: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {im.width, im.height, 1};
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = im.format, out.width = im.width, out.height = im.height;
        out.bytes.assign(buf.map, buf.map + (size_t)im.width * im.height * texel);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_water: the submission failed", false);
}

bool Renderer::read_fog(int which, PostImage& out, std::string& error) {
    // (which = kFogVolumes: noise generator 1's texture, 64^3 R8)
    const Image& im = which == kFogVolumes ? cell_noise_ : which >= 0 && which < kFogVolumes ? fog_vol_[which] : cell_noise_rt_;
    if (which < 0 || which > kFogVolumes || !im.image) return error = "read_fog: no such volume", false;
    const VkFormat f = im.format;
    const uint32_t texel = f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ? 4 : f == VK_FORMAT_R8_UNORM ? 1 : 2;
    VkExtent3D ext{};
    {   // (Image keeps width and height; the depth by volume)
        static const uint32_t kDepth[kFogVolumes + 1] = {96, 96, 96, 96, 96, 96, 96, 96, 48, 48, 64, 64};
        ext = {im.width, im.height, kDepth[which]};
    }
    const VkDeviceSize bytes = (VkDeviceSize)ext.width * ext.height * ext.depth * texel;
    Device& dev = *dev_;
    Buffer buf;
    if (!dev.make_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true)) return error = "read_fog: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = ext;
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = f, out.width = ext.width, out.height = ext.height * ext.depth;
        out.bytes.assign(buf.map, buf.map + bytes);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_fog: the submission failed", false);
}

bool Renderer::read_cube(int which, PostImage& out, std::string& error) {
    const Image& im = which == 0 ? cube_probe_ : cube_raw_;
    Device& dev = *dev_;
    VkDeviceSize total = 0;
    for (uint32_t m = 0; m < kCubeMips; m++) total += 6ull * std::max(1u, kCubeSize >> m) * std::max(1u, kCubeSize >> m) * 4;
    Buffer buf;
    if (!dev.make_buffer(total, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true)) return error = "read_cube: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkDeviceSize at = 0;
        for (uint32_t l = 0; l < 6; l++)   // (layer-major: each layer's mips in order)
            for (uint32_t m = 0; m < kCubeMips; m++) {
                const uint32_t sz = std::max(1u, kCubeSize >> m);
                VkBufferImageCopy c{};
                c.bufferOffset = at;
                c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, l, 1};
                c.imageExtent = {sz, sz, 1};
                vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
                at += (VkDeviceSize)sz * sz * 4;
            }
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = VK_FORMAT_B10G11R11_UFLOAT_PACK32, out.width = kCubeSize, out.height = kCubeSize;
        out.bytes.assign(buf.map, buf.map + total);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_cube: the submission failed", false);
}

bool Renderer::read_cube_face(int face, PostImage& out, std::string& error) {
    if (face < 0 || face >= 6) return error = "read_cube_face: no such face", false;
    PostImage all;
    if (!read_cube(1, all, error)) return false;
    size_t layer = 0;
    for (uint32_t m = 0; m < kCubeMips; m++) layer += (size_t)std::max(1u, kCubeSize >> m) * std::max(1u, kCubeSize >> m) * 4;
    const size_t at = layer * (size_t)face, n = (size_t)kCubeSize * kCubeSize * 4;
    out.format = all.format, out.width = kCubeSize, out.height = kCubeSize;
    out.bytes.assign(all.bytes.begin() + (ptrdiff_t)at, all.bytes.begin() + (ptrdiff_t)(at + n));
    return true;
}

void Renderer::set_env_cube_frame(const EnvCubeFrameRun& run) {
    ec_frame_cameras_ = run.ran ? run.cameras : std::vector<EnvCubeFaceCamera>{};
    ec_frame_why_ = run.ran ? "no hr camera for the entry and face" : run.why.empty() ? "SetupFrame did not run" : run.why;
    ec_frame_clusters_ = run.ran ? run.clusters : nullptr;
}

bool Renderer::set_env_cube_port(const GuestObjects* go, std::string& why) {
    ec_port_ = EnvCubeRun{};
    if (!go) return why = "no guest objects", false;
    ec_port_ = env_cube_port_run(go, ec_frame_clusters_);
    // (N11: the faces' ClusterData buffer: the engine's block size ([C+0x420]'s member size, the largest of hr's clusters');
    // kept, made again when the size changes)
    uint32_t cd = 0;
    if (ec_frame_clusters_)
        for (const EnvCubeClusterInputs& in : ec_frame_clusters_->inputs)
            if (in.clusterDataObject.size() >= 0x90) {
                uint32_t n = 0;
                std::memcpy(&n, in.clusterDataObject.data() + 0x40, 4);
                cd = std::max(cd, n);
            }
    const VkDeviceSize granule = 64u << 10, bytes = ((VkDeviceSize)cd + granule - 1) / granule * granule;
    if (dev_ && cd && cube_cluster_data_.size != bytes) {
        if (cube_cluster_data_.buffer) pool_.unmap_storage(cube_cluster_data_guest_, cube_cluster_data_.size), dev_->free_buffer(cube_cluster_data_);
        cube_cluster_data_guest_ = 0;
        if (dev_->make_buffer(bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, cube_cluster_data_, true))
            cube_cluster_data_guest_ = pool_.map_storage(cube_cluster_data_), cube_cluster_fresh_ = true;
        else
            cube_cluster_data_ = Buffer{};
    }
    if (!ec_port_.ran) {
        why = ec_port_.why;
        ec_port_.ops.clear();
        return false;
    }
    return true;
}

bool Renderer::read_post(int which, PostImage& out, std::string& error) {
    if (which < 0 || which > 12 || ((which == 10 || which == 11) && !fog_pre_[which - 10].image) || (which == 12 && !half_.image))
        return error = "read_post: no such target", false;
    // (12: gsys_color_buffer, the half-size colour the water samples, R11G11B10F)
    const Image& im = which == 0 ? color_ : which <= 5 ? bloom_[which - 1] : which == 6 ? smaa_edges_ : which == 7 ? smaa_weights_ : which == 8 ? smaa_out_ : which == 9 ? sky_lut_ : which == 12 ? half_ : fog_pre_[which - 10];
    const uint32_t texel = which == 0 || which == 12 ? (im.format == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ? 4 : 8) : which >= 9 ? 8 : 4;   // (10 / 11: the fog pre-pass pair, RGBA16F)   // (RGBA16F; B10G11R11, RG16_UINT, R32_UINT; 9 the sky's LUT, RGBA16F)
    Device& dev = *dev_;
    Buffer buf;
    if (!dev.make_buffer((VkDeviceSize)im.width * im.height * texel, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, buf, true))
        return error = "read_post: the buffer", false;
    const bool ok = dev.run([&](VkCommandBuffer cb) {
        barrier(cb, im.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {im.width, im.height, 1};
        vkCmdCopyImageToBuffer(cb, im.image, VK_IMAGE_LAYOUT_GENERAL, buf.buffer, 1, &c);
        VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        mb.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT, mb.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        mb.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT, mb.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
        vkCmdPipelineBarrier2(cb, &di);
    });
    if (ok) {
        vmaInvalidateAllocation(dev.vma, buf.alloc, 0, VK_WHOLE_SIZE);
        out.format = im.format, out.width = im.width, out.height = im.height;
        out.bytes.assign(buf.map, buf.map + (size_t)im.width * im.height * texel);
    }
    dev.free_buffer(buf);
    return ok || (error = "read_post: the submission failed", false);
}

bool Renderer::trace_begin(const std::string& dir) {
    trace_end();
    g_trace.tsv = std::fopen((dir + "/trace.tsv").c_str(), "w");
    g_trace.bin = std::fopen((dir + "/trace.bin").c_str(), "wb");
    if (!g_trace.tsv || !g_trace.bin) return trace_end(), false;
    std::fprintf(g_trace.tsv, "seq\tpass\ttarget\twhat\tstage\tkey\ttype\tslot\toff\tlen\tvalue\n");
    trace_dir_ = dir;
    return true;
}

bool Renderer::trace_begin_memory() {
    trace_end();
    g_trace.memory = true;
    g_trace.tsv = open_memstream(&g_trace.mem_tsv, &g_trace.mem_tsv_size);
    g_trace.bin = open_memstream(&g_trace.mem_bin, &g_trace.mem_bin_size);
    if (!g_trace.tsv || !g_trace.bin) return trace_end(), false;
    std::fprintf(g_trace.tsv, "seq\tpass\ttarget\twhat\tstage\tkey\ttype\tslot\toff\tlen\tvalue\n");
    trace_dir_.clear();
    return true;
}

void Renderer::trace_take(std::string& tsv, std::string& bin) {
    tsv.swap(mem_tsv_), bin.swap(mem_bin_);
    mem_tsv_.clear(), mem_bin_.clear();
}

bool Renderer::isolate_load(const std::string& path, std::string& error) {
    std::ifstream f(path);
    if (!f) return error = path + ": not readable (tools/verify/verify.py inputs --isolate writes it)", false;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> c;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, '\t');) c.push_back(x);
        if (c.size() < 6 || c[4].size() != 8) return error = path + ": not a line of seq, stage, bank, offset, word, label: " + line, false;
        IsolateWord w;
        const uint32_t seq = (uint32_t)std::stoul(c[0]);
        w.stage = std::stoi(c[1]), w.bank = (uint32_t)std::stoul(c[2]), w.offset = (uint32_t)std::stoul(c[3], nullptr, 16);
        for (int i = 0; i < 4; i++) w.bytes[i] = (uint8_t)std::stoul(c[4].substr(2 * i, 2), nullptr, 16);
        g_isolate.words[seq].push_back(w), g_isolate.label[seq] = c[5], g_isolate.total++;
    }
    return true;
}

bool Renderer::drawset_load(const std::string& path, std::string& error) {
    std::ifstream f(path);
    if (!f) return error = path + ": not readable (tools/verify/verify.py drawset writes it)", false;
    g_drawset = {};
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::vector<std::string> c;
        std::stringstream ss(line);
        for (std::string x; std::getline(ss, x, '\t');) c.push_back(x);
        if (c.size() < 8 || c[2].size() != 16 || c[3].size() != 16 || (c[7] != "world" && c[7] != "keys" && c[7] != "once"))
            return error = path + ": not a line of pass, target, vs, fs, x, y, z, match: " + line, false;
        DrawSetEntry e;
        e.any = c[7] == "keys";
        e.vs = std::stoull(c[2], nullptr, 16), e.fs = std::stoull(c[3], nullptr, 16);
        e.has_world = c[4] != "-";
        if (e.has_world)
            for (int i = 0; i < 3; i++) e.world[i] = std::stof(c[4 + i]);
        g_drawset.passes[(uint32_t)std::stoul(c[0])].push_back(e), g_drawset.total++;
    }
    if (!g_drawset.total) return error = path + ": no draws", false;
    return true;
}

void Renderer::trace_end() {
    if (g_trace.tsv && g_drawset.total) {
        size_t left = 0;
        size_t any = 0;
        FILE* lf = trace_dir_.empty() ? nullptr : std::fopen((trace_dir_ + "/drawset_left.tsv").c_str(), "w");   // (the entries no draw took)
        for (const auto& [pass, es] : g_drawset.passes)
            for (const DrawSetEntry& e : es) {
                left += !e.used && !e.any, any += e.any;
                if (lf && !e.used && !e.any)
                    std::fprintf(lf, "%u\t%016llx\t%016llx\t%s\n", pass, (unsigned long long)e.vs, (unsigned long long)e.fs,
                                 e.has_world ? (std::to_string(e.world[0]) + " " + std::to_string(e.world[1]) + " " + std::to_string(e.world[2])).c_str() : "-");
            }
        if (lf) std::fclose(lf);
        std::printf("zoo: --drawset: %zu passes; %zu model draws kept, %zu kept with other keys than the game's at their world, %zu dropped (not in the game's set); %zu of %zu game draws "
                    "('world' or 'once') not drawn (hr has no such draw, or a foliage draw); %zu 'keys' entries\n",
                    g_drawset.passes.size(), g_drawset.kept, g_drawset.other, g_drawset.dropped, left, g_drawset.total - any, any);
    }
    if (g_trace.tsv && g_isolate.total) {
        std::printf("zoo: --isolate: %zu of %zu game words written over the zoo's, in %zu draws\n", g_isolate.applied, g_isolate.total,
                    g_isolate.words.size());
        if (g_isolate.applied != g_isolate.total) {
            std::fprintf(stderr, "zoo: --isolate: %zu words not written (no such draw stage or block)\n", g_isolate.total - g_isolate.applied);
            std::abort();
        }
    }
    if (g_trace.tsv) {
        std::map<int, std::string> own{   // (the renderer's own images: their members' names)
        {cascade_id_, "cascade_id"},
        {color_id_, "color_id"},
        {cube_probe_id_, "cube_probe_id"},
        {cell_noise_id_, "cell_noise_id"},
        {cube_raw_id_, "cube_raw_id"},
        {depth_half_id_, "depth_half_id"},
        {depth_id_, "depth_id"},
        {dof_id_, "dof_id"},
        {fog_src_id_, "fog_src_id"},
        {fog_water_depth_id_, "fog_water_depth_id"},
        {half_id_, "half_id"},
        {mask_id_, "mask_id"},
        {nld_half_id_, "nld_half_id"},
        {nld_id_, "nld_id"},
        {nld_quarter_id_, "nld_quarter_id"},
        {sky_lut_cube_id_, "sky_lut_cube_id"},
        {sky_lut_id_, "sky_lut_id"},
        {sky_vol_id_, "sky_vol_id"},
        {smaa_area_tex_, "smaa_area_tex"},
        {smaa_edges_img_, "smaa_edges_img"},
        {smaa_edges_tex_, "smaa_edges_tex"},
        {smaa_out_img_, "smaa_out_img"},
        {smaa_out_tex_, "smaa_out_tex"},
        {smaa_weights_img_, "smaa_weights_img"},
        {smaa_weights_tex_, "smaa_weights_tex"},
        {standin_id_, "standin_id"},
        {static_coarse_id_, "static_coarse_id"},
        {static_fine_id_, "static_fine_id"},
        {tonemapped_id_, "tonemapped_id"},
        };
        for (size_t i = 0; i < std::size(bloom_id_); i++) own.emplace(bloom_id_[i], "bloom_id" + std::to_string(i));
        for (size_t i = 0; i < std::size(fog_pre_id_); i++) own.emplace(fog_pre_id_[i], "fog_pre_id" + std::to_string(i));
        for (size_t i = 0; i < std::size(fog_vol_id_); i++) own.emplace(fog_vol_id_[i], "fog_vol_id" + std::to_string(i));
        for (size_t i = 0; i < std::size(neutral_id_); i++) own.emplace(neutral_id_[i], "neutral_id" + std::to_string(i));
        for (size_t i = 0; i < std::size(ssao_img_); i++) own.emplace(ssao_img_[i], "ssao_img" + std::to_string(i));
        for (size_t i = 0; i < std::size(ssao_tex_); i++) own.emplace(ssao_tex_[i], "ssao_tex" + std::to_string(i));
        for (size_t i = 0; i < std::size(water_id_); i++) own.emplace(water_id_[i], "water_id" + std::to_string(i));
        if (FILE* f = trace_dir_.empty() ? nullptr : std::fopen((trace_dir_ + "/trace_names.tsv").c_str(), "w")) {
            for (const auto& [id, n] : g_trace.ids) {
                const auto o = own.find(id);
                std::fprintf(f, "%d\t%s\n", id, o != own.end() ? ("zoo:" + o->second).c_str() : pool_.name(id).c_str());
            }
            std::fclose(f);
        }
        for (const std::string& r : g_trace.held) std::fprintf(g_trace.tsv, "%s\t0\t\t%s", r.substr(0, r.find('\t')).c_str(), r.substr(r.find('\t') + 1).c_str());
        std::fclose(g_trace.tsv);
    }
    if (g_trace.bin) std::fclose(g_trace.bin);
    if (g_trace.memory) {   // (the streams are closed: their buffers hold what was written)
        mem_tsv_.assign(g_trace.mem_tsv ? g_trace.mem_tsv : "", g_trace.mem_tsv_size);
        mem_bin_.assign(g_trace.mem_bin ? g_trace.mem_bin : "", g_trace.mem_bin_size);
        std::free(g_trace.mem_tsv), std::free(g_trace.mem_bin);
    }
    g_trace = Trace{};
    g_trace_what.clear();
}

}  // namespace hr

const agl::ShaderProgram* agl::GetSystemShaderProgram(s32 index) { HR_STAND_IN();
    return index >= 0 && index < 256 ? hr::g_system_programs[index] : nullptr;
}
