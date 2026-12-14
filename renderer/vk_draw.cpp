// A draw (vk_draw.h). The state's conversion is gpu/legacy/vk/vk_draw.cpp's (dynamic_state, so_state, so_bind, push_bytes,
// topology, target_write_mask; vertex_fetch is ours: every attribute fetched as UINT, the vertex stage converts it) and the calls gpu/legacy/vk/eng_job.cpp's (on_draw), without the replay's diff caches
// (each command buffer sets everything once: RADV inherits no dynamic state) and without its special cases (the shadow and
// cascade depth biases, the EQ bias, footprints: plan rule 8).
#include <string>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "os.h"
#include "vk_pass.h"
#include "vk_check.h"
#include "vk_cmd.h"
#include "vk_counters.h"
#include "vk_dlist.h"
#include "vk_marks.h"
#include "vk_pstats.h"
#include "vk_draw.h"
#include "vk_dump.h"
#include "vk_fence.h"
#include "vk_pool.h"
#include "vk_image.h"
#include "vk_shader.h"
#include "vk_state.h"
#include "vk_task.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include <shaders/dlist_flat_spv.h>

namespace hsd {
struct List;
bool cap_pass(const List* l);   // (vk_pass.cpp, debug.capture)
}

namespace hsd {

// ---- the frame arena ----
struct Arena {
    struct Chunk {
        uint8_t* map = nullptr;
        VkDeviceAddress address = 0;
        uint64_t size = 0;
        VkBuffer buffer = VK_NULL_HANDLE;   // (M4c: a task+mesh draw's indirect arguments are in the arena)
    };
    std::vector<Chunk> chunks;
    size_t cur = 0;
    uint64_t used = 0;
};
void arena_reset(Arena* a) {
    if (a) a->cur = 0, a->used = 0;
}

bool deferred_check;   // (debug.deferredcheck: set by renderer_init, once the host is known)

namespace {

constexpr uint64_t kChunk = 4ull << 20;
std::atomic<int64_t> st_chunks{0};

bool arena_alloc(CmdSlot* slot, uint32_t bytes, uint8_t*& map, VkDeviceAddress& addr, VkBuffer* buf = nullptr, VkDeviceSize* off = nullptr) {
    if (!slot) return false;
    if (!slot->arena) slot->arena = new Arena;
    Arena& a = *slot->arena;
    bytes = (bytes + 63) & ~63u;
    if (bytes > kChunk) return false;
    while (a.cur < a.chunks.size() && a.used + bytes > a.chunks[a.cur].size) a.cur++, a.used = 0;
    if (a.cur == a.chunks.size()) {
        Arena::Chunk c;
        VkBuffer b;
        VkDeviceMemory m;
        if (!mapped_buffer(kChunk, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT |
                               VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                           b, m, c.map, c.address, MO_ARENA))
            return false;
        c.size = kChunk, c.buffer = b;
        a.chunks.push_back(c);
        a.used = 0;
        st_chunks.fetch_add(1, std::memory_order_relaxed);
    }
    Arena::Chunk& c = a.chunks[a.cur];
    map = c.map + a.used, addr = c.address + a.used;
    if (buf) *buf = c.buffer, *off = a.used;
    a.used += bytes;
    return true;
}

// ---- what a draw reads besides the arena: the window table (BDA), the zero buffer ----
uint64_t* window_table = nullptr;
VkDeviceAddress window_table_address = 0, null_window = 0, zero_address = 0;
VkBuffer zero_buffer = VK_NULL_HANDLE;
// (the table's shape is the translator's, bda_emit.h: an entry per 64 KB granule of the guest's 512 GB window, each the
// distance from its guest addresses to their device addresses; the null window's entry; the split granules' page entries;
// the check words. The claims' regions fill their granules and pages, vk_claims.cpp)
constexpr uint32_t kTableShift = 16, kEntries = 1u << (39 - kTableShift), kSplitFirst = kEntries + 8, kSplits = 1u << 16;
constexpr uint32_t kTableBytes = 8 * (kSplitFirst + 16 * kSplits) + 128;

// ---- skips, by reason ----
enum Reason {
    R_DRAWN, R_MESH, R_TASK_MESH, R_NO_TARGETS, R_CONDITION, R_DISABLED, R_TOPOLOGY, R_QUADS, R_NO_PROGRAM, R_NOT_PARSED,
    R_NOT_GRAPHICS, R_TRANSLATING, R_FAILED, R_STEP_A, R_VERTEX_MEM, R_INDEX_MEM, R_INDEX_U8, R_UBO_MEM, R_ARENA,
    R_RESOLVED_JOB, R_RESOLVED_LOAD, R_RESOLVED_OTHER, R_DRAWN_INDIRECT, R_DRAWN_MESH, R_DRAWN_MESH_INDIRECT, R_KIND,
    R_ARGS_MEM, R_MESH_STRIDE, R_TASK_STEP, R_TASK_MULTI, R_DRAWN_TASK, R_TASK_APART, R_COUNT
};
const char* const kReasons[R_COUNT] = {
    "drawn", "mesh draws without the device's mesh stage", "task+mesh programs that cannot be drawn", "no render targets set in the list", "under a render condition",
    "rendering disabled", "a topology Vulkan lacks", "quads (indices made on the CPU)", "no program bound in the list",
    "program not read yet", "program not vertex + fragment", "variant being translated", "variant does not translate",
    "step A cannot draw the variant", "a vertex buffer not in a region", "the index buffer not in a region", "8-bit indices",
    "a uniform buffer not in a region", "the frame arena full", "resolved in a job list (no command buffer: M3)",
    "resolved in a load-time list", "resolved in an unclassified list", "of the drawn: indirect", "of the drawn: mesh, direct",
    "of the drawn: mesh, indirect", "a draw kind its program has no stage for", "indirect arguments or count not in a region",
    "mesh argument records closer than 12 bytes",
    "task+mesh draws whose task step was not recorded", "task+mesh indirect draws of several records or with a count",
    "of the drawn: task+mesh (a task step)",
    "of the drawn: task+mesh, after a wait for the work before it"};
// (M3b: the counters a draw bumps are the recording thread's own: a global atomic added to by every draw on every recording
// thread was a shared cache line. draw_log sums them, each block's last sum kept to report the change)
struct TStats {
    std::atomic<int64_t> by_kind[GPU_LIST_KINDS][R_COUNT];
    std::atomic<int64_t> ns, banks, tables, ub_copies, ub_reads, ub_bytes, past_range, mesh_first, unbound_draws, unbound_mesh;
    int64_t seen_by_kind[GPU_LIST_KINDS][R_COUNT];   // (draw_log's: the sums it reported last)
    int64_t seen[10];
    TStats* next = nullptr;
};
std::atomic<TStats*> tstats_all{nullptr};
thread_local TStats* tstats = nullptr;
TStats& me() {
    if (!tstats) {
        TStats* t = new TStats();
        t->next = tstats_all.load(std::memory_order_acquire);
        while (!tstats_all.compare_exchange_weak(t->next, t, std::memory_order_release, std::memory_order_acquire)) {}
        tstats = t;
    }
    return *tstats;
}
inline void bump(std::atomic<int64_t>& c, int64_t n = 1) { c.store(c.load(std::memory_order_relaxed) + n, std::memory_order_relaxed); }
/// (draw_log, the Presentation Thread) the change of a thread counter since it last read it, summed over the threads
enum { T_NS, T_BANKS, T_TABLES, T_UB_COPIES, T_UB_READS, T_UB_BYTES, T_PAST, T_MESH_FIRST, T_UNBOUND, T_UNBOUND_MESH };
int64_t take(std::atomic<int64_t> TStats::*f, int slot) {
    int64_t n = 0;
    for (TStats* t = tstats_all.load(std::memory_order_acquire); t; t = t->next) {
        const int64_t v = (t->*f).load(std::memory_order_relaxed);
        n += v - t->seen[slot], t->seen[slot] = v;
    }
    return n;
}
int64_t take_kind(int k, int r) {
    int64_t n = 0;
    for (TStats* t = tstats_all.load(std::memory_order_acquire); t; t = t->next) {
        const int64_t v = t->by_kind[k][r].load(std::memory_order_relaxed);
        n += v - t->seen_by_kind[k][r], t->seen_by_kind[k][r] = v;
    }
    return n;
}
struct UbUpdates;
struct GatedDraws;
ThreadCounters<UbUpdates, 1> st_ub_updates;
ThreadCounters<GatedDraws, GPU_LIST_KINDS> st_gated;   // (gated draws drawn, by list kind)
std::atomic<int64_t> st_fixups{0}, st_fixup_lists{0}, st_ssbo_unbound{0};// (the variants' step A reasons: static strings, a few)
struct StepA {
    std::atomic<const char*> why{nullptr};
    std::atomic<int64_t> n[GPU_LIST_KINDS];
};
StepA step_a[16];
void count_step_a(const char* why, uint32_t kind) {
    for (StepA& s : step_a) {
        const char* have = s.why.load(std::memory_order_acquire);
        if (!have) {
            const char* want = nullptr;
            if (!s.why.compare_exchange_strong(want, why)) have = want;
            else have = why;
        }
        if (have == why) return void(s.n[kind].fetch_add(1, std::memory_order_relaxed));
    }
}
// (the layer and gate lists' draws, by the list's return address: which pass a UI draw is in)
struct Site {
    std::atomic<uint64_t> lr{0};
    std::atomic<int64_t> n[R_COUNT];
};
Site sites[24];
void count_site(uint64_t lr, Reason r) {
    for (Site& s : sites) {
        uint64_t have = s.lr.load(std::memory_order_acquire);
        if (!have) {
            uint64_t want = 0;
            have = s.lr.compare_exchange_strong(want, lr) ? lr : want;
        }
        if (have == lr) return void(s.n[r].fetch_add(1, std::memory_order_relaxed));
    }
}

struct Fixup {
    uint8_t* dst;
    uint64_t src;
    uint32_t bound;   // (debug.deferredcheck= the word in the game's array when it was bound)
};
// (debug.deferredcheck= how many deferred words change between their bind and the submit, and since the last submit
// that read the same word)
std::mutex deferred_mu;
std::unordered_map<uint64_t, uint32_t> deferred_last;
std::atomic<int64_t> st_def_bind{0}, st_def_frame{0}, st_def_words{0};
struct Dyn {
    VkViewport vp;
    VkRect2D sc;
    float blend[4];
    uint32_t sref[2], scmp[2], swm[2];
    float bias[3];
    VkBool32 bias_en;
    VkCullModeFlags cull;
    VkFrontFace front;
    VkPrimitiveTopology topo;
    VkBool32 restart, dt, dw;
    VkCompareOp dop;
    VkBool32 st;
    VkStencilOp sops[2][3];
    VkCompareOp scmpop[2];
    VkBool32 discard;
    VkPolygonMode poly;
    VkBool32 clamp, a2c;
    VkSampleCountFlagBits samples;
    uint32_t n;
    VkBool32 en[8];
    VkColorBlendEquationEXT eq[8];
    VkColorComponentFlags wm[8];
};
struct BankCopy {
    uint32_t gen = ~0u, bytes = 0, area = ~0u;   // (area: the render area's generation a blit block was made for)
    VkDeviceAddress addr = 0;
};
}  // namespace

struct ListDraw {
    DState s;
    // (what the command buffer being recorded has: set again from nothing for each new one)
    VkCommandBuffer cb = VK_NULL_HANDLE;
    bool bound = false, dyn_valid = false, vi_valid = false, vb_valid = false, ib_valid = false, push_valid = false;
    VkShaderEXT vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE, ms = VK_NULL_HANDLE, gs = VK_NULL_HANDLE;
    bool shaders = false;
    uint32_t vb_bound = 0;   // (the vertex bindings given a buffer in this command buffer)
    Dyn dyn;
    uint64_t vi_sig = 0;
    VkBuffer vb[16];
    VkDeviceSize vo[16];
    VkBuffer ib = VK_NULL_HANDLE;
    VkDeviceSize io = 0;
    VkIndexType it = VK_INDEX_TYPE_UINT16;
    uint8_t push[256];
    uint32_t push_n = 0;
    // (the list's: in its slot's arena, good while the list lives)
    BankCopy bank[kBankStages][3];   // (c0, c2, the root table)
    uint32_t area_w = 0, area_h = 0, area_gen = 0;   // (the render area, for the root tables of stages without push constants)
    const DrawProg* table_prog = nullptr;
    uint32_t table_ubo_gen = ~0u, table_area_gen = ~0u, table_bank_gen[kBankStages]{~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u, ~0u};
    VkDeviceAddress table_addr = 0;
    std::vector<VkDeviceAddress> table_entries;
    std::vector<Fixup> fixups;
    // (inline uniform updates, in order: later draws of the list read copies of their buffers with them applied)
    struct Update {
        uint64_t dst;
        uint32_t size, at;   // (its bytes at update_bytes[at])
    };
    std::vector<Update> updates;
    std::vector<uint8_t> update_bytes;
    struct UbCopy {
        uint64_t addr, size;
        size_t nupdates;
        VkDeviceAddress copy;
    };
    std::vector<UbCopy> ub_copies;
    // a buffer the list updates: its bytes as the list's updates leave them, read once from guest memory where no update
    // covers them, the updates applied as they come; a draw's copy is [0, the program's used size) of it
    struct Shadow {
        uint64_t addr = 0, size = 0;
        std::vector<uint8_t> bytes;
        uint64_t valid = 0;     // (bytes [0, valid) hold the buffer: read and updated)
        size_t applied = 0;     // (the list's updates applied to them)
    };
    std::vector<Shadow> shadows;
    // the game's uniform buffers' device addresses, per stage and index, kept while the binding is the same
    struct UboAddr {
        uint64_t addr = 0, size = 0;
        VkDeviceAddress dev = 0;
    };
    UboAddr ubo_addr[kBankStages][16];
    // the vertex buffers' window spans, per stream, kept while the binding is the same; the last index buffer's
    struct Span {
        uint64_t addr = 0, size = 0;
        VkBuffer b = VK_NULL_HANDLE;
        VkDeviceSize o = 0;
    };
    Span vb_span[16], ib_span;
    // (M3b: what the dynamic state and the vertex input last set were made from: set again only when one changed)
    struct DynKey {
        uint32_t gen;
        VkPrimitiveTopology topo;
        const DrawProg* prog;
        uint64_t rt;
        uint32_t w, h;
        int n;
    } dyn_key{};
    uint32_t vi_key_gen = 0, vi_key_loads = 0, vi_key_nattr = 0;
    bool vi_used[16]{};
    // (the last pick, and what it was made from)
    const DrawProg* pick = nullptr;
    uint32_t pick_prog_gen = 0, pick_bank_gen[kBankStages]{};
    uint64_t pick_ct = 0;
    uint8_t pick_at[16]{};
};

namespace {

ListDraw& ctx(List* l) {
    if (!l->dctx) l->dctx = new ListDraw, mem_account_main(MO_M_LISTS, (int64_t)sizeof(ListDraw));
    return *l->dctx;
}

VkCompareOp compare_op(uint32_t f) { return f >= 1 && f <= 8 ? (VkCompareOp)(f - 1) : VK_COMPARE_OP_ALWAYS; }
VkStencilOp stencil_op(uint32_t o) { return o >= 1 && o <= 8 ? (VkStencilOp)(o - 1) : VK_STENCIL_OP_KEEP; }
VkBlendFactor blend_factor(uint32_t f) {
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
VkBlendOp blend_op(uint32_t e) {
    switch (e) {
    case NVN_BLEND_EQUATION_SUB: return VK_BLEND_OP_SUBTRACT;
    case NVN_BLEND_EQUATION_REVERSE_SUB: return VK_BLEND_OP_REVERSE_SUBTRACT;
    case NVN_BLEND_EQUATION_MIN: return VK_BLEND_OP_MIN;
    case NVN_BLEND_EQUATION_MAX: return VK_BLEND_OP_MAX;
    default: return VK_BLEND_OP_ADD;
    }
}
/// Vulkan's topology; false: none (line loops, quad strips, patches); quads apart
bool topology(int prim, VkPrimitiveTopology& t) {
    switch (prim) {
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
/// An NVN vertex format as a native Vulkan vertex buffer format plus its SPIR-V numeric class (Shader::AttributeType:
/// 0 Float, 1 SignedInt, 2 UnsignedInt, 3 SignedScaled, 4 UnsignedScaled). Undefined: not a vertex format.
VkFormat vertex_format(int f, uint8_t& attr_type) {
    attr_type = 0;   // Float
    static const VkFormat f8[4][4] = {
        {VK_FORMAT_R8_UNORM, VK_FORMAT_R8_SNORM, VK_FORMAT_R8_UINT, VK_FORMAT_R8_SINT},
        {VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8_SINT},
        {VK_FORMAT_R8G8B8_UNORM, VK_FORMAT_R8G8B8_SNORM, VK_FORMAT_R8G8B8_UINT, VK_FORMAT_R8G8B8_SINT},
        {VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R8G8B8A8_SNORM, VK_FORMAT_R8G8B8A8_UINT, VK_FORMAT_R8G8B8A8_SINT}};
    static const VkFormat f16[4][5] = {
        {VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16_UNORM, VK_FORMAT_R16_SNORM, VK_FORMAT_R16_UINT, VK_FORMAT_R16_SINT},
        {VK_FORMAT_R16G16_SFLOAT, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16_SINT},
        {VK_FORMAT_R16G16B16_SFLOAT, VK_FORMAT_R16G16B16_UNORM, VK_FORMAT_R16G16B16_SNORM, VK_FORMAT_R16G16B16_UINT, VK_FORMAT_R16G16B16_SINT},
        {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_R16G16B16A16_UNORM, VK_FORMAT_R16G16B16A16_SNORM, VK_FORMAT_R16G16B16A16_UINT, VK_FORMAT_R16G16B16A16_SINT}};
    static const VkFormat f32[4][3] = {
        {VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32_UINT, VK_FORMAT_R32_SINT},
        {VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32_SINT},
        {VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32_UINT, VK_FORMAT_R32G32B32_SINT},
        {VK_FORMAT_R32G32B32A32_SFLOAT, VK_FORMAT_R32G32B32A32_UINT, VK_FORMAT_R32G32B32A32_SINT}};
    static const VkFormat scaled8[4][2] = {
        {VK_FORMAT_R8_USCALED, VK_FORMAT_R8_SSCALED}, {VK_FORMAT_R8G8_USCALED, VK_FORMAT_R8G8_SSCALED},
        {VK_FORMAT_R8G8B8_USCALED, VK_FORMAT_R8G8B8_SSCALED}, {VK_FORMAT_R8G8B8A8_USCALED, VK_FORMAT_R8G8B8A8_SSCALED}};
    static const VkFormat scaled16[4][2] = {
        {VK_FORMAT_R16_USCALED, VK_FORMAT_R16_SSCALED}, {VK_FORMAT_R16G16_USCALED, VK_FORMAT_R16G16_SSCALED},
        {VK_FORMAT_R16G16B16_USCALED, VK_FORMAT_R16G16B16_SSCALED}, {VK_FORMAT_R16G16B16A16_USCALED, VK_FORMAT_R16G16B16A16_SSCALED}};
    static const struct { int lo, n, width; } runs[] = {
        {0x01, 1, 0}, {0x05, 1, 1}, {0x0A, 1, 2}, {0x0D, 2, 0}, {0x11, 2, 1}, {0x16, 2, 2},
        {0x19, 3, 0}, {0x1D, 3, 1}, {0x22, 3, 2}, {0x25, 4, 0}, {0x29, 4, 1}, {0x2E, 4, 2}};
    static const int run_len[3] = {4, 5, 3};
    static const uint8_t types[3][5] = {{0, 0, 2, 1}, {0, 0, 0, 2, 1}, {0, 2, 1}};
    for (const auto& r : runs) {
        if (f >= r.lo && f < r.lo + run_len[r.width]) {
            const int k = f - r.lo;
            attr_type = types[r.width][k];
            return r.width == 0 ? f8[r.n - 1][k] : r.width == 1 ? f16[r.n - 1][k] : f32[r.n - 1][k];
        }
    }
    if (f >= 0x51 && f <= 0x68) {   // (*_UI2F / *_I2F: 8/16-bit use native USCALED/SSCALED; 32-bit use UINT/SINT + shader UToF/SToF)
        const auto& r = runs[(f - 0x51) / 2];
        const int is_signed = (f - 0x51) & 1;
        if (r.width == 0) return scaled8[r.n - 1][is_signed];
        if (r.width == 1) return scaled16[r.n - 1][is_signed];
        attr_type = is_signed ? 3 : 4;   // SignedScaled / UnsignedScaled
        return f32[r.n - 1][is_signed ? 2 : 1];
    }
    switch (f) {
    case NVN_FORMAT_RGB10A2: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case NVN_FORMAT_RGB10A2SN: return VK_FORMAT_A2B10G10R10_SNORM_PACK32;
    case NVN_FORMAT_RGB10A2UI: attr_type = 2; return VK_FORMAT_A2B10G10R10_UINT_PACK32;
    case NVN_FORMAT_RGB10A2I: attr_type = 1; return VK_FORMAT_A2B10G10R10_SINT_PACK32;
    case NVN_FORMAT_RGB10A2_UI2F: return VK_FORMAT_A2B10G10R10_USCALED_PACK32;
    case NVN_FORMAT_RGB10A2_I2F: return VK_FORMAT_A2B10G10R10_SSCALED_PACK32;
    case NVN_FORMAT_R11G11B10F: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
    case NVN_FORMAT_BGRA8: case NVN_FORMAT_BGRX8: return VK_FORMAT_B8G8R8A8_UNORM;
    case NVN_FORMAT_RGBX8: return VK_FORMAT_R8G8B8A8_UNORM;
    default: return VK_FORMAT_UNDEFINED;
    }
}
/// 3-component 8/16-bit vertex formats a GPU does not fetch natively: widen to 4 components of the same numeric class
VkFormat supported_vertex_format(VkFormat f) {
    static std::once_flag once;
    static VkFormat known[256];
    std::call_once(once, [] {
        for (int i = 0; i < 256; i++) {
            const VkFormat g = (VkFormat)i;
            VkFormatProperties p{};
            vkGetPhysicalDeviceFormatProperties(dev.physical, g, &p);
            VkFormat out = g;
            if (!(p.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT)) switch (g) {
                case VK_FORMAT_R8G8B8_UNORM: out = VK_FORMAT_R8G8B8A8_UNORM; break;
                case VK_FORMAT_R8G8B8_SNORM: out = VK_FORMAT_R8G8B8A8_SNORM; break;
                case VK_FORMAT_R8G8B8_USCALED: out = VK_FORMAT_R8G8B8A8_USCALED; break;
                case VK_FORMAT_R8G8B8_SSCALED: out = VK_FORMAT_R8G8B8A8_SSCALED; break;
                case VK_FORMAT_R8G8B8_UINT: out = VK_FORMAT_R8G8B8A8_UINT; break;
                case VK_FORMAT_R8G8B8_SINT: out = VK_FORMAT_R8G8B8A8_SINT; break;
                case VK_FORMAT_R16G16B16_SFLOAT: out = VK_FORMAT_R16G16B16A16_SFLOAT; break;
                case VK_FORMAT_R16G16B16_UNORM: out = VK_FORMAT_R16G16B16A16_UNORM; break;
                case VK_FORMAT_R16G16B16_SNORM: out = VK_FORMAT_R16G16B16A16_SNORM; break;
                case VK_FORMAT_R16G16B16_USCALED: out = VK_FORMAT_R16G16B16A16_USCALED; break;
                case VK_FORMAT_R16G16B16_SSCALED: out = VK_FORMAT_R16G16B16A16_SSCALED; break;
                case VK_FORMAT_R16G16B16_UINT: out = VK_FORMAT_R16G16B16A16_UINT; break;
                case VK_FORMAT_R16G16B16_SINT: out = VK_FORMAT_R16G16B16A16_SINT; break;
                default: break;
                }
            known[i] = out;
        }
    });
    return (uint32_t)f < 256 ? known[f] : f;
}
uint8_t color_type(VkFormat f) {   // (Shader::AttributeType: 0 float, 1 signed, 2 unsigned)
    switch (f) {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_R16_UINT:
    case VK_FORMAT_R16G16_UINT: case VK_FORMAT_R16G16B16A16_UINT: case VK_FORMAT_R32_UINT: case VK_FORMAT_R32G32_UINT:
    case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_A2B10G10R10_UINT_PACK32: return 2;
    case VK_FORMAT_R8_SINT: case VK_FORMAT_R8G8_SINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R32G32B32A32_SINT: return 1;
    default: return 0;
    }
}
uint64_t mix(uint64_t h, uint64_t v) {
    h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    return h * 0xff51afd7ed558ccdull;
}

/// The command buffer's first draw: everything set from nothing
void cb_fresh(ListDraw& d, VkCommandBuffer cb) {
    if (d.cb == cb) return;
    d.cb = cb;
    d.bound = d.dyn_valid = d.vi_valid = d.vb_valid = d.ib_valid = d.push_valid = d.shaders = false;
    d.vb_bound = 0;
}

void set_dynamic(ListDraw& x, VkCommandBuffer cb, const DState& s, const PassRec& p, VkPrimitiveTopology topo, const DrawProg& prog) {
    Dyn d;
    std::memset(&d, 0, sizeof d);
    // (the viewport upside down: NVN's NDC has +y up, Vulkan's down; none set: the whole target)
    float vx = s.viewport[0], vy = s.viewport[1], vw = s.viewport[2], vh = s.viewport[3];
    if (vw == 0.0f && vh == 0.0f) vx = 0, vy = 0, vw = (float)p.w, vh = (float)p.h;
    d.vp = {vx, vy + vh, vw, -vh, std::clamp(s.depth_near, 0.0f, 1.0f), std::clamp(s.depth_far, 0.0f, 1.0f)};
    d.sc = {{0, 0}, {p.w, p.h}};
    if (s.scissor[2] > 0 && s.scissor[3] > 0) {
        const int32_t x0 = std::max(0, s.scissor[0]), y0 = std::max(0, s.scissor[1]);
        const int32_t x1 = std::min<int32_t>(s.scissor[0] + s.scissor[2], (int32_t)p.w);
        const int32_t y1 = std::min<int32_t>(s.scissor[1] + s.scissor[3], (int32_t)p.h);
        d.sc = {{std::min<int32_t>(x0, (int32_t)p.w), std::min<int32_t>(y0, (int32_t)p.h)}, {(uint32_t)std::max(0, x1 - x0), (uint32_t)std::max(0, y1 - y0)}};
    }
    std::memcpy(d.blend, s.blend_color, sizeof d.blend);
    for (int f = 0; f < 2; f++) d.sref[f] = s.stencil_ref[f] & 0xFF, d.scmp[f] = s.stencil_value_mask[f] & 0xFF, d.swm[f] = s.stencil_mask[f] & 0xFF;
    d.bias[0] = s.poly_offset[1], d.bias[1] = s.poly_offset[2], d.bias[2] = s.poly_offset[0];
    d.bias_en = s.poly.offset_en != 0;
    d.cull = s.poly.cull == NVN_FACE_FRONT ? VK_CULL_MODE_FRONT_BIT : s.poly.cull == NVN_FACE_BACK ? VK_CULL_MODE_BACK_BIT
           : s.poly.cull == NVN_FACE_FRONT_AND_BACK ? VK_CULL_MODE_FRONT_AND_BACK : VK_CULL_MODE_NONE;
    d.front = s.poly.front == NVN_FRONT_FACE_CCW ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;   // (the flipped viewport keeps the winding)
    d.topo = topo;
    d.restart = s.restart && topo != VK_PRIMITIVE_TOPOLOGY_POINT_LIST && topo != VK_PRIMITIVE_TOPOLOGY_LINE_LIST &&
                topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST && topo != VK_PRIMITIVE_TOPOLOGY_PATCH_LIST &&
                topo != VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY && topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY;
    const VkImageAspectFlags da = p.depth.aspect;   // (M3a: a job's secondary has formats, no images)
    d.dt = (da & VK_IMAGE_ASPECT_DEPTH_BIT) && s.ds.dt;
    d.dw = (da & VK_IMAGE_ASPECT_DEPTH_BIT) && s.ds.dw;
    d.dop = compare_op(s.ds.df);
    d.st = (da & VK_IMAGE_ASPECT_STENCIL_BIT) && s.ds.st;
    d.sops[0][0] = stencil_op(s.ds.fail_f), d.sops[0][1] = stencil_op(s.ds.zpass_f), d.sops[0][2] = stencil_op(s.ds.zfail_f);
    d.sops[1][0] = stencil_op(s.ds.fail_b), d.sops[1][1] = stencil_op(s.ds.zpass_b), d.sops[1][2] = stencil_op(s.ds.zfail_b);
    d.scmpop[0] = compare_op(s.ds.sf_f), d.scmpop[1] = compare_op(s.ds.sf_b);
    d.discard = s.raster_discard;
    d.poly = s.poly.mode == 0 ? VK_POLYGON_MODE_POINT : s.poly.mode == 1 ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    d.clamp = s.depth_clamp, d.a2c = s.ms.a2c != 0;
    d.samples = p.samples;
    d.n = (uint32_t)p.n;
    for (int i = 0; i < p.n; i++) {
        const nvn_blend_st& b = s.blend[i];
        const bool has = p.color[i].format != VK_FORMAT_UNDEFINED;
        d.en[i] = has && (s.color.blend_en >> i & 1) ? VK_TRUE : VK_FALSE;
        d.eq[i] = {blend_factor(b.src_rgb), blend_factor(b.dst_rgb), blend_op(b.eq_rgb), blend_factor(b.src_a), blend_factor(b.dst_a), blend_op(b.eq_a)};
        // (a target the fragment stage leaves unwritten: no write (Maxwell keeps its texels); and only the components it writes)
        const uint32_t written = prog.frag_components[i];
        d.wm[i] = has && (prog.frag_stores >> i & 1) ? (s.chmask.mask >> (4 * i)) & 0xF & (written ? written : 0xFu) : 0;
    }
    const bool all = !x.dyn_valid;
    const Dyn& o = x.dyn;
#define CH(f) (all || std::memcmp(&d.f, &o.f, sizeof d.f))
    if (all) {   // (state no NVN call sets: once a command buffer)
        vkCmdSetLineWidth(cb, 1.0f);
        vkCmdSetDepthBoundsTestEnable(cb, VK_FALSE);
        if (caps.alpha_to_one) vkCmdSetAlphaToOneEnableEXT(cb, VK_FALSE);
        if (caps.logic_op) vkCmdSetLogicOpEnableEXT(cb, VK_FALSE);
        if (caps.provoking_vertex) vkCmdSetProvokingVertexModeEXT(cb, VK_PROVOKING_VERTEX_MODE_LAST_VERTEX_EXT);
    }
    if (CH(vp)) vkCmdSetViewportWithCount(cb, 1, &d.vp);
    if (CH(sc)) vkCmdSetScissorWithCount(cb, 1, &d.sc);
    if (CH(blend)) vkCmdSetBlendConstants(cb, d.blend);
    if (CH(sref)) vkCmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_BIT, d.sref[0]), vkCmdSetStencilReference(cb, VK_STENCIL_FACE_BACK_BIT, d.sref[1]);
    if (CH(scmp)) vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_BIT, d.scmp[0]), vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_BACK_BIT, d.scmp[1]);
    if (CH(swm)) vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_BIT, d.swm[0]), vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_BACK_BIT, d.swm[1]);
    if (CH(bias)) vkCmdSetDepthBias(cb, d.bias[0], d.bias[1], d.bias[2]);
    if (CH(bias_en)) vkCmdSetDepthBiasEnable(cb, d.bias_en);
    if (CH(cull)) vkCmdSetCullMode(cb, d.cull);
    if (CH(front)) vkCmdSetFrontFace(cb, d.front);
    if (CH(topo)) vkCmdSetPrimitiveTopology(cb, d.topo);
    if (CH(restart)) vkCmdSetPrimitiveRestartEnable(cb, d.restart);
    if (CH(dt)) vkCmdSetDepthTestEnable(cb, d.dt);
    if (CH(dw)) vkCmdSetDepthWriteEnable(cb, d.dw);
    if (CH(dop)) vkCmdSetDepthCompareOp(cb, d.dop);
    if (CH(st)) vkCmdSetStencilTestEnable(cb, d.st);
    if (CH(sops) || CH(scmpop)) {
        vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_BIT, d.sops[0][0], d.sops[0][1], d.sops[0][2], d.scmpop[0]);
        vkCmdSetStencilOp(cb, VK_STENCIL_FACE_BACK_BIT, d.sops[1][0], d.sops[1][1], d.sops[1][2], d.scmpop[1]);
    }
    if (CH(discard)) vkCmdSetRasterizerDiscardEnable(cb, d.discard);
    if (CH(poly)) vkCmdSetPolygonModeEXT(cb, d.poly);
    if (CH(clamp)) vkCmdSetDepthClampEnableEXT(cb, d.clamp);
    if (CH(a2c)) vkCmdSetAlphaToCoverageEnableEXT(cb, d.a2c);
    if (CH(samples)) {
        const VkSampleMask mask[2] = {~0u, ~0u};
        vkCmdSetRasterizationSamplesEXT(cb, d.samples);
        vkCmdSetSampleMaskEXT(cb, d.samples, mask);
    }
    if (d.n) {
        const bool same_n = !all && o.n == d.n;
        if (!same_n || std::memcmp(d.en, o.en, sizeof(VkBool32) * d.n)) vkCmdSetColorBlendEnableEXT(cb, 0, d.n, d.en);
        if (!same_n || std::memcmp(d.eq, o.eq, sizeof(VkColorBlendEquationEXT) * d.n)) vkCmdSetColorBlendEquationEXT(cb, 0, d.n, d.eq);
        if (!same_n || std::memcmp(d.wm, o.wm, sizeof(VkColorComponentFlags) * d.n)) vkCmdSetColorWriteMaskEXT(cb, 0, d.n, d.wm);
    }
#undef CH
    x.dyn = d;
    x.dyn_valid = true;
}

/// The vertex input the program reads (so_state's), set when it changed; the streams it binds in used
void set_vertex_input(ListDraw& x, VkCommandBuffer cb, const DState& s, const DrawProg& prog, bool used[16]) {
    VkVertexInputBindingDescription2EXT vb[16];
    VkVertexInputAttributeDescription2EXT va[16];
    uint32_t nb = 0, na = 0;
    std::memset(vb, 0, sizeof vb), std::memset(va, 0, sizeof va);
    bool zero = false;
    for (uint32_t i = 0; i < 16; i++) {
        if (!(prog.vs_loads >> i & 1)) continue;
        const nvn_va_st a = *reinterpret_cast<const nvn_va_st*>(&s.vattr[i]);
        uint8_t attr_type = 0;
        const VkFormat f = (int)i < s.nvattr ? vertex_format(a.fmt, attr_type) : VK_FORMAT_UNDEFINED;
        VkVertexInputAttributeDescription2EXT& d = va[na++];
        d.sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_ATTRIBUTE_DESCRIPTION_2_EXT;
        d.location = i;
        if (f == VK_FORMAT_UNDEFINED || a.stream >= 15) {   // (an unset attribute reads (0, 0, 0, 1): one 32-bit zero float)
            d.binding = 15, d.format = VK_FORMAT_R32_SFLOAT, d.offset = 0;
            zero = true;
            continue;
        }
        d.binding = a.stream, d.format = supported_vertex_format(f), d.offset = a.offset & 0x3FFF;
        used[a.stream] = true;
    }
    for (uint32_t b = 0; b < 15; b++)
        if (used[b]) {
            VkVertexInputBindingDescription2EXT& d = vb[nb++];
            d.sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT;
            d.binding = b, d.stride = s.vstream[b].stride;
            d.inputRate = s.vstream[b].divisor ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX;
            d.divisor = s.vstream[b].divisor > 1 && caps.vertex_divisor ? s.vstream[b].divisor : 1;
        }
    if (zero) {
        VkVertexInputBindingDescription2EXT& d = vb[nb++];
        d.sType = VK_STRUCTURE_TYPE_VERTEX_INPUT_BINDING_DESCRIPTION_2_EXT;
        d.binding = 15, d.stride = 0, d.inputRate = VK_VERTEX_INPUT_RATE_VERTEX, d.divisor = 1;
        used[15] = true;
    }
    uint64_t sig = 0xcbf29ce484222325ull ^ (nb << 8 | na);
    for (uint32_t i = 0; i < nb; i++) sig = mix(sig, (uint64_t)vb[i].binding << 48 ^ (uint64_t)vb[i].stride << 16 ^ vb[i].inputRate ^ (uint64_t)vb[i].divisor << 32);
    for (uint32_t i = 0; i < na; i++) sig = mix(sig, (uint64_t)va[i].location << 56 ^ (uint64_t)va[i].binding << 48 ^ (uint64_t)va[i].format << 16 ^ va[i].offset);
    if (!x.vi_valid || x.vi_sig != sig) {
        vkCmdSetVertexInputEXT(cb, nb, vb, na, va);
        x.vi_sig = sig, x.vi_valid = true;
    }
}

/// A graphics stage's driver bank (c0 / c2) or root table in the list's arena, made again when the stage's binds changed; its
/// deferred words noted for the submit
bool bank_copy(List* l, ListDraw& x, int stage, int bank, uint32_t bytes, VkDeviceAddress& out) {
    BankCopy& c = x.bank[stage][bank == kRootBank ? 2 : bank == 2];
    const uint32_t area = bank == kRootBank && !(x.s.pushed >> stage & 1) ? x.area_gen : ~0u;
    if (c.addr && c.gen == x.s.bank_gen[stage] && c.area == area && c.bytes >= bytes) return out = c.addr, true;
    uint8_t* map;
    VkDeviceAddress a;
    if (!arena_alloc(l->slot, bytes, map, a)) return false;
    bank_fill(x.s, bank, stage, map, bytes, x.area_w, x.area_h);
    if (bank == 2 && x.s.deferred[stage]) {   // (the handles the game's arrays hold at its submit: copied then)
        auto note = [&](uint32_t off, uint64_t src) {
            if (!src || off + 4 > bytes) return;
            uint64_t h = 0;
            if (deferred_check) std::memcpy(&h, reinterpret_cast<const void*>(static_cast<uintptr_t>(src)), 8);
            x.fixups.push_back({map + off, src, (uint32_t)h});
        };
        for (uint32_t i = 0; i < 128; i++) {
            if (i < 32) note(0x20 + 8 * i, x.s.tex_src[stage][i]);
            note(0x168 + 8 * i, x.s.tex_src[stage][i]);
            note(0x568 + 8 * i, x.s.samp_src[stage][i]);
            if (i < 9) note(0x120 + 8 * i, x.s.img_src[stage][i]);
        }
    }
    c.gen = x.s.bank_gen[stage], c.area = area, c.bytes = bytes, c.addr = a;
    bump(me().banks);
    return out = a, true;
}

/// guest [addr, addr + size) in its region, through a span kept while it is the same
bool span_of(List* l, MemUse use, ListDraw::Span& c, uint64_t addr, uint64_t size, VkBuffer& b, VkDeviceSize& o) {
    if (c.b && c.addr == addr && c.size >= size) return b = c.b, o = c.o, true;
    if (!memory_span(l, use, addr, size, b, o)) return false;
    c.addr = addr, c.size = size, c.b = b, c.o = o;
    return true;
}

/// the list's shadow of a buffer its updates write, brought up to n bytes and to every update so far
const uint8_t* shadow_of(ListDraw& x, uint64_t addr, uint64_t size, uint64_t n) {
    ListDraw::Shadow* sh = nullptr;
    for (ListDraw::Shadow& c : x.shadows)
        if (c.addr == addr && c.size == size) sh = &c;
    if (!sh) {
        sh = &x.shadows.emplace_back();
        sh->addr = addr, sh->size = size;
    }
    if (sh->valid < n) {   // (the part not read yet: guest memory as it is now, then the updates over it)
        sh->bytes.resize(n);
        if (!nvn_gpu_read(addr + sh->valid, sh->bytes.data() + sh->valid, n - sh->valid))
            std::memset(sh->bytes.data() + sh->valid, 0, n - sh->valid);
        bump(me().ub_reads);
        for (size_t i = 0; i < sh->applied; i++) {
            const ListDraw::Update& up = x.updates[i];
            const uint64_t lo = std::max(up.dst, addr + sh->valid), hi = std::min(up.dst + up.size, addr + n);
            if (lo < hi) std::memcpy(sh->bytes.data() + (lo - addr), x.update_bytes.data() + up.at + (lo - up.dst), hi - lo);
        }
        sh->valid = n;
    }
    for (; sh->applied < x.updates.size(); sh->applied++) {
        const ListDraw::Update& up = x.updates[sh->applied];
        const uint64_t lo = std::max(up.dst, addr), hi = std::min(up.dst + up.size, addr + sh->valid);
        if (lo < hi) std::memcpy(sh->bytes.data() + (lo - addr), x.update_bytes.data() + up.at + (lo - up.dst), hi - lo);
    }
    return sh->bytes.data();
}

/// The address a uniform buffer of the variant reads (0 and a reason: none)
Reason ubo_address(List* l, ListDraw& x, const DrawProg& p, const DrawProg::Ubo& u, VkDeviceAddress& a) {
    if (u.stage >= kBankStages) return R_STEP_A;
    if (u.index == 0 || u.index == 2 || u.index == kRootBank) return bank_copy(l, x, u.stage, u.index, u.bytes, a) ? R_DRAWN : R_ARENA;
    if (u.index == 1) return a = p.c1[u.stage] ? p.c1[u.stage] : zero_address, R_DRAWN;
    if (u.index >= 3 + 16) return a = zero_address, R_DRAWN;
    const BufBind& b = x.s.ubo[u.stage][u.index - 3];
    if (!b.addr) return a = zero_address, R_DRAWN;
    const uint64_t size = std::max<uint64_t>(b.size, 16);
    // (a program that may read past the bound range reads the guest memory after it through the address, where Maxwell reads
    // zeros; counted. M4a settled it by evidence: of 316 such bindings in Kokiri 314 are dynamically indexed
    // arrays (Eden's 64 KB used size) and 2 a vertex stage's constant offsets to 688 B on 192 bound, and zeros there instead
    // (debug.uboclamp) change no pass beyond run noise: the translator's interface stays the address alone, no bound)
    static const bool clamp = dbg(SET_DBG_UBOCLAMP);   // (a diagnosis: reads past the bound range give zeros, through a copy)
    if (u.bytes > size) {
        bump(me().past_range);
        // (M6b: a dynamically indexed array (Eden's used size, 64 KB) is not a read past the range: the bound is the translator's
        // not knowing the index, and the game binds the range its index stays in. A read at a constant offset past the bound
        // range is one: Maxwell reads zeros there, this reads the memory after it. Strict's event)
        if (strict_on() && u.bytes < 0x10000) {
            char w[512];
            pass_where(l, w, sizeof w);
            strict_event("a uniform buffer read at a constant offset past its bound range", "program %016llx stage %u c%u reads %u bytes, %llu bound; %s",
                         (unsigned long long)p.key, u.stage, u.index, u.bytes, (unsigned long long)b.size, w);
        }
        static std::atomic<int> told{0};
        if (told.load(std::memory_order_relaxed) < 12 && told++ < 12)
            logf("direct: program %016llx stage %u reads c%u up to %u bytes, %llu bound (%s)", (unsigned long long)p.key, u.stage,
                 u.index, u.bytes, (unsigned long long)b.size, u.bytes >= 0x10000 ? "indexed dynamically" : "past the bound range");
        static const bool range_log = dbg(SET_DBG_UBORANGE);   // (a diagnosis: each binding read past its range once, what lies there)
        if (range_log) {
            static std::mutex mu;
            static std::unordered_set<uint64_t> seen;
            const uint64_t id = p.key ^ (uint64_t)u.stage << 60 ^ (uint64_t)u.index << 52 ^ b.size << 20 ^ u.bytes;
            bool fresh;
            {
                std::lock_guard lk(mu);
                fresh = seen.size() < 400 && seen.insert(id).second;
            }
            if (fresh) {
                uint8_t past[256]{};
                const uint64_t n = std::min<uint64_t>(sizeof past, std::min<uint64_t>(u.bytes, 0x10000) - size);
                const bool read = nvn_gpu_read(b.addr + size, past, n) != 0;
                uint32_t nonzero = 0;
                for (uint64_t i = 0; i < n; i++) nonzero += past[i] != 0;
                logf("direct: uborange program %016llx stage %u c%u: reads to %u, bound %llu at %#llx (%s); the %llu bytes after: %s%u nonzero; list kind %u",
                     (unsigned long long)p.key, u.stage, u.index, u.bytes, (unsigned long long)b.size, (unsigned long long)b.addr,
                     u.bytes >= 0x10000 ? "indexed dynamically" : "constant offsets", (unsigned long long)n, read ? "" : "unreadable, ",
                     nonzero, l->info.kind);
            }
        }
    }
    if (clamp && u.bytes > size && u.bytes < 0x10000) {   // (the bound range from guest memory now, zeros past it)
        const uint64_t total = ((uint64_t)u.bytes + 15) & ~15ull;
        uint8_t* map;
        if (!arena_alloc(l->slot, (uint32_t)total, map, a)) return R_ARENA;
        std::memset(map, 0, total);
        if (!nvn_gpu_read(b.addr, map, size)) std::memset(map, 0, size);
        return R_DRAWN;
    }
    bool updated = false;
    for (const ListDraw::Update& up : x.updates) updated |= up.dst < b.addr + size && up.dst + up.size > b.addr;
    if (!updated) {
        ListDraw::UboAddr& c = x.ubo_addr[u.stage][u.index - 3];
        if (c.dev && c.addr == b.addr && c.size == size) return a = c.dev, R_DRAWN;
        if (!memory_address(l, MU_UNIFORM, b.addr, size, a)) return R_UBO_MEM;
        c.addr = b.addr, c.size = size, c.dev = a;
        return R_DRAWN;
    }
    // (a copy with the list's updates so far: the bytes the program reads of it (at least the 16 of a row), zeros past the bound
    // range as Maxwell reads there)
    const uint64_t want = std::max<uint64_t>(16, ((uint64_t)(u.bytes ? u.bytes : size) + 15) & ~15ull);
    // (a dynamically indexed one (Eden's used size 64 KB) gets its bound range only: zeros to 64 KB a copy are not worth it)
    const uint64_t n = std::min<uint64_t>(size, want), total = want >= (64u << 10) ? n : want;
    for (const ListDraw::UbCopy& c : x.ub_copies)   // (made for these updates already)
        if (c.addr == b.addr && c.size >= total && c.nupdates == x.updates.size()) return a = c.copy, R_DRAWN;
    if (n > (64u << 10)) return R_UBO_MEM;
    uint8_t* map;
    if (!arena_alloc(l->slot, (uint32_t)std::max(n, total), map, a)) return R_ARENA;
    std::memcpy(map, shadow_of(x, b.addr, size, n), n);
    if (total > n) std::memset(map + n, 0, total - n);
    x.ub_copies.push_back({b.addr, std::max(n, total), x.updates.size(), a});
    bump(me().ub_copies);
    bump(me().ub_bytes, (int64_t)n);
    return R_DRAWN;
}

/// The address table, and each stage's part's address pushed (from kTablePush); false: a reason
/// a stored storage buffer's address and size (Maxwell's words: the address, then the size); false where they cannot be read
/// the driver bank of the stage last read (stage -1: none yet)
struct PtrBanks {
    uint8_t bank[0xA00 + 16];
    int stage = -1;
};
bool ptr_word(const ListDraw& x, const DrawProg::PtrWord& w, uint64_t& a, uint32_t& size, PtrBanks& pb) {
    uint32_t v[3]{};
    if (w.bank >= 3 && w.bank < 3 + 16) {
        const BufBind& b = x.s.ubo[w.stage][w.bank - 3];
        if (!b.addr || !nvn_gpu_read(b.addr + w.offset, v, 12)) return false;
    } else if (w.bank == 0) {
        if (w.offset + 12u > 0xA00) return false;
        if (pb.stage != w.stage) bank_fill(x.s, 0, w.stage, pb.bank, 0xA00, x.area_w, x.area_h), pb.stage = w.stage;
        std::memcpy(v, pb.bank + w.offset, 12);
    } else {
        return false;
    }
    a = v[0] | (uint64_t)v[1] << 32, size = v[2];
    return true;
}
Reason bind_data(List* l, ListDraw& x, const DrawProg& p, uint8_t push[256]) {
    bool same = x.table_prog == &p && x.table_ubo_gen == x.s.ubo_gen &&
                !std::memcmp(x.table_bank_gen, x.s.bank_gen, sizeof x.table_bank_gen);
    if (same && x.table_area_gen != x.area_gen)   // (a root table holding the blit block is made again for another render area)
        for (const DrawProg::Ubo& u : p.ubos)
            if (u.index == kRootBank && !(x.s.pushed >> u.stage & 1)) same = false;
    if (!same) {
        for (int st = 0; st < 8; st++)
            for (uint32_t m = p.ssbo_slots[st]; m; m &= m - 1) {
                const int i = std::countr_zero(m);
                const BufBind& b = x.s.ssbo[st][i];
                VkDeviceAddress unused;
                if (b.addr && !memory_address(l, p.ssbo_written[st] >> i & 1 ? MU_STORAGE_WRITTEN : MU_STORAGE, b.addr,
                                              std::max<uint64_t>(b.size, 16), unused))
                    st_ssbo_unbound.fetch_add(1, std::memory_order_relaxed);
            }
        PtrBanks pb;
        for (const DrawProg::PtrWord& w : p.ptr_words) {
            uint64_t a;
            uint32_t size;
            VkDeviceAddress unused;
            if (ptr_word(x, w, a, size, pb) && a && size && (!w.table || memory_holds(a, std::max<uint32_t>(size, 16))) &&
                !memory_address(l, w.written ? MU_STORAGE_WRITTEN : MU_STORAGE, a, std::max<uint32_t>(size, 16), unused))
                st_ssbo_unbound.fetch_add(1, std::memory_order_relaxed);
        }
        x.table_entries.resize(p.ubos.size());
        for (size_t i = 0; i < p.ubos.size(); i++) {
            const Reason r = ubo_address(l, x, p, p.ubos[i], x.table_entries[i]);
            if (r != R_DRAWN) return x.table_prog = nullptr, r;
        }
        uint8_t* map;
        VkDeviceAddress a;
        if (!arena_alloc(l->slot, std::max<uint32_t>(8, 8 * (uint32_t)p.ubos.size()), map, a)) return x.table_prog = nullptr, R_ARENA;
        std::memcpy(map, x.table_entries.data(), 8 * p.ubos.size());
        x.table_addr = a, x.table_prog = &p, x.table_ubo_gen = x.s.ubo_gen, x.table_area_gen = x.area_gen;
        std::memcpy(x.table_bank_gen, x.s.bank_gen, sizeof x.table_bank_gen);
        bump(me().tables);
    }
    for (uint32_t slot = 0; slot < 3; slot++)
        if (p.table_slots >> slot & 1) {
            const VkDeviceAddress a = x.table_addr + 8ull * p.table_first[slot];
            std::memcpy(push + kTablePush + 8 * slot, &a, 8);
        }
    return R_DRAWN;
}

/// debug.drawlog=<present>: the recording lists' draws of the frame after that present, each with what it was drawn with
bool drawlog_on() {
    static const int64_t at = [] {
        const char* v = dbg_value(SET_DBG_DRAWLOG);
        return v ? atoll(v) : -1;
    }();
    return at >= 0 && (int64_t)present_count() == at;
}
/// debug.phlog= the first draw that samples each texture id holding the placeholder (or no image), named once: the
/// texture, the list's kind and return address, the program
void phlog(const List* l, const DrawProg* p) {
    static const bool on = dbg(SET_DBG_PHLOG);
    const bool cap = p && cap_pass(l);   // (debug.capture= what a draw into the 543x306 target samples)
    if ((!on && !strict_on() && !cap) || !p) return;
    static std::mutex mu;
    static std::vector<uint8_t> seen(1u << 20);
    const DState& s = l->dctx->s;
    if (cap) logf("capture: the draw's program %016llx, %zu texture words", (unsigned long long)p->key, p->tex_words.size());
    for (const auto& t : p->tex_words) {
        if (cap) {
            const uint32_t hc = t.bank < 3 && !t.computed && !t.secondary ? bank_word(s, t.bank, t.stage, t.offset) : 0;
            char e[320] = "";
            if (hc) pool_describe(hc & 0xFFFFF, e, sizeof e);
            logf("capture:   texture word c%u+%#x stage %u%s%s: handle %#x %s", t.bank, t.offset, t.stage, t.computed ? " computed" : "",
                 t.secondary ? " secondary" : "", hc, e);
        }
        if (t.computed || t.secondary) continue;
        const uint32_t h = t.bank < 3 ? bank_word(s, t.bank, t.stage, t.offset) : 0, id = h & 0xFFFFF;
        if (!h) continue;
        if (strict_on()) {   // (M6b: every draw that samples one, by a handle in a driver bank; handles in game buffers are not seen here)
            if (pool_stale(id)) {   // (the transient pool: a target sampled after another took its memory)
                char e[320], w[512];
                pool_describe(id, e, sizeof e);
                pass_where(l, w, sizeof w);
                image_stale_bound();
                strict_event("a transient target sampled after another took its memory", "handle %#x (c%u+%#x of stage %u), "
                             "program %016llx: %s; %s", h, t.bank, t.offset, t.stage, (unsigned long long)p->key, e, w);
            }
            if (const int ph = pool_placeholder(id)) {
                char e[320], w[512];
                pool_describe(id, e, sizeof e);
                pass_where(l, w, sizeof w);
                strict_event(ph == 1 ? "the placeholder texture sampled" : "a texture with no image sampled",
                             "handle %#x (c%u+%#x of stage %u), program %016llx: %s; %s", h, t.bank, t.offset, t.stage,
                             (unsigned long long)p->key, e, w);
            }
            if (!on) continue;
        }
        {
            std::lock_guard lk(mu);
            if (seen[id]) continue;
            seen[id] = 1;
        }
        const int ph = pool_placeholder(id);
        if (!ph) continue;
        char e[320];
        pool_describe(id, e, sizeof e);
        logf("direct: phlog: %s sampled (handle %#x, c%u+%#x of stage %u) by a draw in a list of kind %u (lr %#llx) at present %llu, "
             "program %016llx: %s", ph == 1 ? "the placeholder" : "no image", h, t.bank, t.offset, t.stage, l->info.kind,
             (unsigned long long)l->info.lr, (unsigned long long)present_count(), (unsigned long long)p->key, e);
    }
}
/// debug.pstats= what a draw is, for its query's line
PstatWhat pstat_what(const List* l, const DrawProg& p, const char* what, uint32_t count, uint32_t instances, bool gated) {
    PstatWhat w;
    w.what = what, w.key = p.key, w.codes[0] = p.codes[0], w.codes[1] = p.codes[1], w.codes[2] = p.task ? p.task_code : p.codes[2];
    w.kind = l->info.kind, w.lr = l->info.lr, w.w = l->pass.w, w.h = l->pass.h;
    w.format = l->pass.n ? (int32_t)l->pass.color[0].format : -1, w.targets = l->pass.n;
    w.count = count, w.instances = instances, w.extra = gated;
    w.pass = l->info.kind == GPU_LIST_JOB ? l->info.pass_key : l->pass.set_rt_at;
    return w;
}
/// debug.blockdump=<present>: the frame after that present (as debug.drawlog), each binding a draw or dispatch reads: a line in
/// blockdump.tsv (list kind, lr, pass, what, program, stage, u/s, slot, address, size, the bytes' offset in blockdump.bin and their
/// length); the bytes of each distinct address+size are read once, when the first binding is resolved (at replay). A uniform
/// buffer the list has updated inline (UpdateUniformBuffer: agl's RegisterUBO, whose guest memory never holds the values) is
/// written instead as type 'U': the bytes this draw reads of the list's shadow, its updates so far applied, one record a draw
bool blockdump_on() {
    static const int64_t at = [] {
        const char* v = dbg_value(SET_DBG_BLOCKDUMP);
        return v ? atoll(v) : -1;
    }();
    return at >= 0 && (int64_t)present_count() == at;
}
thread_local uint32_t blockdump_dn = 0;   // (the draw or dispatch being dumped: its number in its list, List::logged)
void blockdump_write(const List* l, const char* what, uint64_t prog, int stage, char type, int slot, uint64_t addr, uint64_t size,
                     const uint8_t* bytes = nullptr, uint64_t nbytes = 0) {
    if (!addr || !size) return;
    static std::mutex mu;
    static FILE* tsv = nullptr;
    static FILE* bin = nullptr;
    static uint64_t written = 0;
    static std::unordered_map<std::string, std::pair<uint64_t, uint64_t>> seen;   // (address+size: offset, length in the .bin)
    constexpr uint64_t kEach = 1ull << 20, kTotal = 768ull << 20;
    std::lock_guard lk(mu);
    if (!tsv) {
        tsv = std::fopen("blockdump.tsv", "w");
        bin = std::fopen("blockdump.bin", "wb");
        if (!tsv || !bin) return logf("direct: blockdump: blockdump.tsv/.bin not written");
        std::fprintf(tsv, "present\tlist_kind\tlr\tpass\twhat\tprog\tstage\ttype\tslot\taddr\tsize\tbin_off\tbin_len\tls\tdn\n");
        logf("direct: blockdump: present %llu", (unsigned long long)present_count());
    }
    char key[40];
    std::snprintf(key, sizeof key, "%llx+%llx", (unsigned long long)addr, (unsigned long long)size);
    std::pair<uint64_t, uint64_t> own{written, 0};   // (bytes given: this record's own, not shared by address)
    if (bytes && written + nbytes <= kTotal) std::fwrite(bytes, 1, nbytes, bin), written += nbytes, own.second = nbytes;
    auto it = seen.find(key);
    if (!bytes && it == seen.end()) {
        const uint64_t n = std::min(size, kEach);
        std::pair<uint64_t, uint64_t> at{written, 0};
        if (written + n <= kTotal) {
            std::vector<uint8_t> buf(n);
            if (nvn_gpu_read(addr, buf.data(), n)) {
                std::fwrite(buf.data(), 1, n, bin);
                written += n, at.second = n;
            }
        }
        it = seen.emplace(key, at).first;
    }
    std::fprintf(tsv, "%llu\t%u\t%#llx\t%#llx\t%s\t%016llx\t%d\t%c\t%d\t%#llx\t%#llx\t%llu\t%llu\t%u\t%u\n", (unsigned long long)present_count(),
                 l->info.kind, (unsigned long long)l->info.lr,
                 (unsigned long long)(l->info.kind == GPU_LIST_JOB ? l->info.pass_key : l->pass.set_rt_at), what, (unsigned long long)prog,
                 stage, type, slot, (unsigned long long)addr, (unsigned long long)size, (unsigned long long)(bytes ? own.first : it->second.first),
                 (unsigned long long)(bytes ? own.second : it->second.second), l->serial, blockdump_dn);
    // (the baked light probes' pointer table, docs/graphics/light-probes.md: a storage buffer whose qwords hold five
    // ascending addresses, the second 0x40 after the first. Each buffer they name is written once as type 'P' (slot = its
    // index in the table), up to the next one's address (the last: kProbeLast bytes))
    static std::unordered_map<uint64_t, bool> probe_tables;
    if (type == 's' && !bytes && size >= 0x28) {
        constexpr uint64_t kProbeEach = 32ull << 20, kProbeLast = 64ull << 20;
        uint8_t head[0x100] = {};
        const uint64_t hn = std::min<uint64_t>(size, sizeof head);
        if (nvn_gpu_read(addr, head, hn))
            for (uint64_t o = 0; o + 0x28 <= hn; o += 8) {
                uint64_t p[5];
                std::memcpy(p, head + o, sizeof p);
                if (!p[0] || p[1] != p[0] + 0x40 || !(p[2] > p[1] && p[3] > p[2] && p[4] > p[3]) || p[4] - p[0] > (1ull << 32)) continue;
                if (!probe_tables.emplace(addr + o, true).second) break;
                for (int k = 0; k < 5; k++) {
                    uint64_t n = std::min(k < 4 ? p[k + 1] - p[k] : kProbeLast, kProbeEach * (k < 4 ? 1 : 2));
                    uint64_t at = written, got = 0;
                    for (; n >= 0x40 && !got; n /= 2) {   // (a range the read refuses: half of it, down to 64 bytes)
                        if (written + n > kTotal + (192ull << 20)) continue;
                        std::vector<uint8_t> buf(n);
                        if (nvn_gpu_read(p[k], buf.data(), n)) std::fwrite(buf.data(), 1, n, bin), written += n, got = n;
                    }
                    if (!got) n = 0;
                    else n = got;
                    std::fprintf(tsv, "%llu\t%u\t%#llx\t%#llx\tprobe_table\t%016llx\t%d\tP\t%d\t%#llx\t%#llx\t%llu\t%llu\t%u\t%u\n",
                                 (unsigned long long)present_count(), l->info.kind, (unsigned long long)l->info.lr,
                                 (unsigned long long)(addr + o), (unsigned long long)prog, stage, k, (unsigned long long)p[k],
                                 (unsigned long long)n, (unsigned long long)at, (unsigned long long)got, l->serial, blockdump_dn);
                }
                break;
            }
    }
    std::fflush(tsv), std::fflush(bin);   // (the process may end without closing them)
}
void blockdump_draw(const List* l, const char* what, const DrawProg* p) {
    ListDraw& x = *l->dctx;
    const DState& s = x.s;
    for (const auto& u : p->ubos)
        if (u.index >= 3 && u.index < 3 + 16 && u.stage < kBankStages) {
            const BufBind& b = s.ubo[u.stage][u.index - 3];
            bool updated = false;
            for (const ListDraw::Update& up : x.updates) updated |= up.dst < b.addr + b.size && up.dst + up.size > b.addr;
            if (b.addr && b.size && updated) {   // (as ubo_address's copy: the bytes the program reads, at least a row, within the range)
                const uint64_t n = std::min<uint64_t>(std::max<uint64_t>(b.size, 16), std::max<uint64_t>(16, ((uint64_t)(u.bytes ? u.bytes : b.size) + 15) & ~15ull));
                if (n <= (64u << 10)) {
                    blockdump_write(l, what, p->key, u.stage, 'U', u.index, b.addr, b.size, shadow_of(x, b.addr, std::max<uint64_t>(b.size, 16), n), n);
                    continue;
                }
            }
            blockdump_write(l, what, p->key, u.stage, 'u', u.index, b.addr, b.size);
        }
    for (int st = 0; st < kStages; st++)
        for (uint32_t m = p->ssbo_slots[st]; m; m &= m - 1) {
            const int i = std::countr_zero(m);
            blockdump_write(l, what, p->key, st, 's', i, s.ssbo[st][i].addr, s.ssbo[st][i].size);
        }
}
/// debug.texdump=<present>: in the frame after that present (as debug.blockdump), each distinct texture handle a scene-colour
/// draw samples (its pass's first colour target at least 1280x720, colour written; jobs' draws too, whose rendering is
/// their caller's): a line in texdump/index.tsv (the handle,
/// where it was, the program, the list, what the pool id holds, the sampler's state), and the image's texels copied as the
/// rendering ends (vk_dump.cpp texdump_pass) when it has no asset name, so they hold what the draw sampled
bool texdump_on() {
    static const int64_t at = [] {
        const char* v = dbg_value(SET_DBG_TEXDUMP);
        return v ? atoll(v) : -1;
    }();
    return at >= 0 && (int64_t)present_count() == at;
}
/// hr.compare (vk_fence.h): a draw drawlog just numbered, while fence_recording: its record (its code keys and counts,
/// each uniform block's bytes (a block the list updated inline: its shadow now; one in guest memory: read when the list is
/// submitted (fence_claim), as the GPU reads it after that, not now: the list is replayed while the game still records
/// later steps of the same frame, which can write the block, e.g. ubo_view_camera_write's c3 m21 in layer step 1), each storage buffer's range) and the slot rows' textures it
/// samples, kept in the list for its rendering's end
void fence_record(List* l, const DrawProg* p, uint32_t count, uint32_t instances) {
    if (!p || !l->dctx || !fence_recording()) return;
    ListDraw& x = *l->dctx;
    const DState& s = x.s;
    FenceDraw& r = l->fence_draws.emplace_back();
    r.ls = l->serial, r.dn = l->logged - 1, r.keys[0] = p->codes[0], r.keys[1] = p->codes[1], r.count = count, r.instances = instances;
    for (const auto& u : p->ubos) {
        if (u.index < 3 || u.index >= 3 + 16 || u.stage >= kBankStages) continue;
        const BufBind& b = s.ubo[u.stage][u.index - 3];
        FenceBinding& fb = r.bindings.emplace_back();
        fb.stage = u.stage, fb.kind = 0, fb.slot = u.index, fb.size = (uint32_t)b.size, fb.address = b.addr;
        if (!b.addr || !b.size) continue;
        const uint64_t n = std::min<uint64_t>(std::max<uint64_t>(b.size, 16), std::max<uint64_t>(16, ((uint64_t)(u.bytes ? u.bytes : b.size) + 15) & ~15ull));
        if (n > (64u << 10)) continue;
        bool updated = false;
        for (const ListDraw::Update& up : x.updates) updated |= up.dst < b.addr + b.size && up.dst + up.size > b.addr;
        fb.bytes.resize(n);
        if (updated) std::memcpy(fb.bytes.data(), shadow_of(x, b.addr, std::max<uint64_t>(b.size, 16), n), n);
        else fb.deferred = true;   // (guest memory: read at the submission, vk_fence.cpp fence_claim)
    }
    // (c3 of stage 0 (the context block: view_proj at +0x30) and c4 of stages 0 and 1 (the world) as bound, also when the
    // program does not read them: hr places every draw with them)
    for (const auto& [st, bank] : {std::pair<int, int>{0, 3}, {0, 4}, {1, 4}}) {
        bool have = false;
        for (const FenceBinding& fb : r.bindings) have |= fb.kind == 0 && fb.stage == st && fb.slot == bank && !fb.bytes.empty();
        const BufBind& b = s.ubo[st][bank - 3];
        if (have || !b.addr || !b.size || b.size > (64u << 10)) continue;
        FenceBinding& fb = r.bindings.emplace_back();
        fb.stage = (uint8_t)st, fb.kind = 0, fb.slot = (uint16_t)bank, fb.size = (uint32_t)b.size, fb.address = b.addr;
        bool updated = false;
        for (const ListDraw::Update& up : x.updates) updated |= up.dst < b.addr + b.size && up.dst + up.size > b.addr;
        fb.bytes.resize(b.size);
        if (updated) std::memcpy(fb.bytes.data(), shadow_of(x, b.addr, b.size, b.size), b.size);
        else fb.deferred = true;
    }
    for (int st = 0; st < kStages; st++)
        for (uint32_t m = p->ssbo_slots[st]; m; m &= m - 1) {
            const int i = std::countr_zero(m);
            FenceBinding& fb = r.bindings.emplace_back();
            fb.stage = (uint8_t)st, fb.kind = 1, fb.slot = (uint16_t)i, fb.size = (uint32_t)s.ssbo[st][i].size, fb.address = s.ssbo[st][i].addr;
        }
    const bool inputs = fence_inputs_wanted();
    for (const auto& t : p->tex_words) {
        if (t.computed) continue;
        const int g = fence_slot_group(p->key, t.stage, t.bank, t.offset);
        if (g < 0 && !inputs) continue;
        uint32_t h = (t.bank == 0 || t.bank == 2 ? bank_word(s, t.bank, t.stage, t.offset) : 0) << t.shift;
        if (t.secondary && (t.sbank == 0 || t.sbank == 2)) h |= bank_word(s, t.sbank, t.stage, t.soffset) << t.sshift;
        if (!(h & 0xFFFFF)) continue;
        if (inputs) {
            bool seen = false;
            for (const FenceInput& u : l->fence_inputs) seen |= u.texture == (h & 0xFFFFF);
            if (!seen) l->fence_inputs.push_back({t.stage, t.bank, t.offset, h & 0xFFFFF});
        }
        if (g < 0) continue;
        bool seen = false;
        for (const FenceUse& u : l->fence_uses) seen |= u.rule == g && u.texture == (h & 0xFFFFF);
        if (!seen) l->fence_uses.push_back({g, h & 0xFFFFF});
    }
}
void texdump_draw(List* l, const DrawProg* p, const Dyn* d) {
    if (!p || !d || !l->dctx || !texdump_on()) return;
    const PassRec& ps = l->pass;
    if (!ps.n || ps.color[0].format == VK_FORMAT_UNDEFINED || !d->n || !d->wm[0] || (uint64_t)ps.w * ps.h < 1280ull * 720) return;
    const DState& s = l->dctx->s;
    static std::mutex mu;
    static std::unordered_set<uint32_t> seen;   // (handles: texture id | sampler id << 20)
    static FILE* index = nullptr;
    for (const auto& t : p->tex_words) {
        if (t.computed) continue;
        auto word = [&](uint8_t bank, uint8_t stage, uint16_t off) -> uint32_t {   // (as drawlog's)
            if (bank == 0 || bank == 2) return bank_word(s, bank, stage, off);
            if (bank < 3 || bank >= 3 + 16 || stage >= kBankStages || !s.ubo[stage][bank - 3].addr) return 0;
            uint32_t v = 0;
            nvn_gpu_read(s.ubo[stage][bank - 3].addr + off, &v, 4);
            return v;
        };
        uint32_t h = word(t.bank, t.stage, t.offset) << t.shift;
        if (t.secondary) h |= word(t.sbank, t.stage, t.soffset) << t.sshift;
        if (!(h & 0xFFFFF)) continue;
        std::lock_guard lk(mu);
        if (!seen.insert(h).second) continue;
        if (!index) {
            os_mkdir("texdump");
            index = std::fopen("texdump/index.tsv", "w");
            if (!index) return logf("direct: texdump: texdump/index.tsv not written");
            std::fprintf(index, "present\thandle\tid\tsampler\tlist_kind\tlr\tpass\tprog\tword\tpass_w\tpass_h\ttexture\tsampler_state\n");
            logf("direct: texdump: present %llu", (unsigned long long)present_count());
        }
        char e[400], sm[200];
        pool_describe(h & 0xFFFFF, e, sizeof e);
        pool_sampler_describe(h >> 20, sm, sizeof sm);
        std::fprintf(index, "%llu\t%#x\t%u\t%u\t%u\t%#llx\t%#llx\t%016llx\tc%u+%#x s%u\t%u\t%u\t%s\t%s\n", (unsigned long long)present_count(), h,
                     h & 0xFFFFF, h >> 20, l->info.kind, (unsigned long long)l->info.lr,
                     (unsigned long long)(l->info.kind == GPU_LIST_JOB ? l->info.pass_key : ps.set_rt_at), (unsigned long long)p->key, t.bank,
                     t.offset, t.stage, ps.w, ps.h, e, sm);
        std::fflush(index);
        TexdumpUse u;
        u.handle = h, u.bank = t.bank, u.stage = t.stage, u.offset = t.offset, u.prog = p->key;
        u.format = ps.color[0].format, u.w = ps.w, u.h = ps.h;
        if (l->secondary) texdump_job(u);   // (a job's rendering secondary: copied as its caller's matching rendering ends)
        else l->texdump.push_back(u);
    }
}
/// A draw named by fragment code key and c4 world translation (debug.drawcut, debug.ubopeek): <fs hex>@<x>:<y>:<z>[#a-b],...
struct DrawSpec { uint64_t fs; float x, y, z; int a = 0, b = 1 << 30; int64_t at = -1; int seen = 0; };
std::vector<DrawSpec> parse_draw_specs(const char* v) {
    std::vector<DrawSpec> out;
    while (v && *v) {
        DrawSpec c{};
        int n = 0;
        if (std::sscanf(v, "%llx@%f:%f:%f%n", (unsigned long long*)&c.fs, &c.x, &c.y, &c.z, &n) < 4) break;
        v += n;
        if (*v == '#') {
            if (std::sscanf(v, "#%d-%d%n", &c.a, &c.b, &n) < 2) break;
            v += n;
        }
        out.push_back(c);
        if (*v != ',') break;
        v++;
    }
    return out;
}
int64_t dump_present_setting() {
    static const int64_t at = [] {
        const char* v = dbg_value(SET_DBG_DUMP);
        return v ? atoll(v) : -1;
    }();
    return at;
}
/// The spec this draw matches (its fragment code key, and its c4 world translation: rows 0..2 column 3 + c4 +0x40, within
/// 0.01), its ordinal among the present's matches in t[3]'s draw order; nullptr: none. Callers hold their own lock
DrawSpec* match_draw_spec(std::vector<DrawSpec>& specs, const List* l, const DrawProg* p, int& ord, float t[3]) {
    const int64_t now = (int64_t)present_count();
    const DState& s = l->dctx->s;
    for (DrawSpec& c : specs) {
        if (c.fs != p->codes[1]) continue;
        for (int st = 0; st < kBankStages; st++) {
            if (!s.ubo[st][1].addr) continue;
            float w[19] = {};
            if (!nvn_gpu_read(s.ubo[st][1].addr, w, sizeof w)) continue;
            t[0] = w[3] + w[16], t[1] = w[7] + w[17], t[2] = w[11] + w[18];
            if (std::fabs(t[0] - c.x) > 0.01f || std::fabs(t[1] - c.y) > 0.01f || std::fabs(t[2] - c.z) > 0.01f) break;
            if (c.at != now) c.at = now, c.seen = 0;
            ord = c.seen++;
            return &c;
        }
    }
    return nullptr;
}
/// debug.drawcut (diagnosis): true when this draw is one the setting names (match_draw_spec; with #a-b only the a-th to b-th
/// such draw of the present, counted from 0 in replay order) at debug.dump's present or the two after; it is logged and not
/// drawn
bool drawcut(const List* l, const DrawProg* p) {
    static std::vector<DrawSpec> cuts = parse_draw_specs(dbg_value(SET_DBG_DRAWCUT));
    const int64_t at = dump_present_setting();
    if (cuts.empty() || !p || !l->dctx || at < 0) return false;
    const int64_t now = (int64_t)present_count();
    if (now < at || now > at + 2) return false;
    static std::mutex mu;
    std::lock_guard<std::mutex> lock(mu);
    int ord = 0;
    float t[3];
    DrawSpec* c = match_draw_spec(cuts, l, p, ord, t);
    if (!c) return false;
    if (ord < c->a || ord > c->b) {
        logf("direct: drawcut: present %lld ls %u dn %u match #%d: drawn", (long long)now, l->serial, l->logged ? l->logged - 1 : 0, ord);
        return false;
    }
    logf("direct: drawcut: present %lld match #%d ls %u dn %u rt %llu prog %016llx fs %016llx world (%.4f, %.4f, %.4f): not drawn", (long long)now, ord,
         l->serial, l->logged ? l->logged - 1 : 0, (unsigned long long)l->pass.set_rt_at, (unsigned long long)p->key,
         (unsigned long long)p->codes[1], t[0], t[1], t[2]);
    return true;
}
/// debug.ubopeek (diagnosis): at debug.dump's present, a matching draw's uniform buffers (banks 3..18 of each stage the
/// program reads) logged as this draw resolves them (ubo_address: the guest range, the list's inline updates over it, the
/// device address the program's table holds, the region buffer and offset), with the CPU's bytes now and, through
/// ubopeek_note, the GPU's bytes copied from that buffer as the draw's rendering ends
void ubopeek(List* l, const DrawProg* p) {
    static std::vector<DrawSpec> specs = parse_draw_specs(dbg_value(SET_DBG_UBOPEEK));
    const int64_t at = dump_present_setting();
    if (specs.empty() || !p || !l->dctx || at < 0 || (int64_t)present_count() != at) return;
    static std::mutex mu;
    std::lock_guard<std::mutex> lock(mu);
    int ord = 0;
    float t[3];
    if (!match_draw_spec(specs, l, p, ord, t)) return;
    ListDraw& x = *l->dctx;
    const uint32_t dn = l->logged ? l->logged - 1 : 0;
    logf("direct: ubopeek: present %lld match #%d ls %u dn %u rt %llu prog %016llx fs %016llx world (%.4f, %.4f, %.4f) list kind %u%s",
         (long long)present_count(), ord, l->serial, dn, (unsigned long long)l->pass.set_rt_at, (unsigned long long)p->key,
         (unsigned long long)p->codes[1], t[0], t[1], t[2], l->info.kind, l->secondary ? " (secondary)" : "");
    for (size_t i = 0; i < p->ubos.size(); i++) {
        const DrawProg::Ubo& u = p->ubos[i];
        if (u.index < 3 || u.index >= 3 + 16 || u.stage >= kBankStages) continue;
        const BufBind& b = x.s.ubo[u.stage][u.index - 3];
        const VkDeviceAddress dev = x.table_prog == p && i < x.table_entries.size() ? x.table_entries[i] : 0;
        if (!b.addr) {
            logf("direct: ubopeek:   stage %u c%u: unbound (reads %u bytes), table %#llx", u.stage, u.index, u.bytes, (unsigned long long)dev);
            continue;
        }
        const uint64_t size = std::max<uint64_t>(b.size, 16), n = std::min<uint64_t>(size, 64u << 10);
        bool updated = false;
        for (const ListDraw::Update& up : x.updates) updated |= up.dst < b.addr + size && up.dst + up.size > b.addr;
        std::vector<uint8_t> cpu(n);
        if (updated) std::memcpy(cpu.data(), shadow_of(x, b.addr, size, n), n);
        else if (!nvn_gpu_read(b.addr, cpu.data(), n)) cpu.clear();
        VkBuffer buf = VK_NULL_HANDLE;
        VkDeviceSize off = 0;
        VkDeviceAddress direct = 0;
        const bool spanned = memory_span(l, MU_UNIFORM, b.addr, n, buf, off) && memory_address(l, MU_UNIFORM, b.addr, n, direct);
        logf("direct: ubopeek:   stage %u c%u: guest %#llx bound %#llx, reads %u bytes; %s; table %#llx, guest range at device %#llx "
             "(buffer %p + %#llx)%s",
             u.stage, u.index, (unsigned long long)b.addr, (unsigned long long)b.size, u.bytes,
             updated ? "inline updates over it: the program reads a copy with them" : "no inline updates: the program reads the guest range",
             (unsigned long long)dev, (unsigned long long)direct, (void*)buf, (unsigned long long)off,
             !spanned ? ", not in a region" : !updated && dev != direct ? ", the table differs from the guest range" : "");
        char name[96];
        std::snprintf(name, sizeof name, "p%lld_m%d_ls%u_dn%u_s%u_c%u", (long long)present_count(), ord, l->serial, dn, u.stage, u.index);
        ubopeek_note(l, spanned ? buf : VK_NULL_HANDLE, off, n, cpu, name);
    }
}
void drawlog(const List* l, const char* what, const DrawProg* p, const Dyn* d, uint32_t count) {
    phlog(l, p);
    const uint32_t dn = l->logged++;
    blockdump_dn = dn;
    if (p && l->dctx && blockdump_on()) blockdump_draw(l, what, p);
    if (!drawlog_on()) return;
    static std::atomic<int> n{0};
    if (n++ > 40000) return;   // (M3b: every draw of the frame, jobs too)
    static thread_local char b[20000];
    int k = std::snprintf(b, sizeof b, "direct: drawlog lr %#llx kind %u rt %llu %ux%u c0 %d: %s", (unsigned long long)l->info.lr, l->info.kind,
                          (unsigned long long)l->pass.set_rt_at, l->pass.w, l->pass.h, l->pass.n ? (int)l->pass.color[0].format : -1, what);
    if (l->info.kind == GPU_LIST_JOB) k += std::snprintf(b + k, sizeof b - k, " key %#llx", (unsigned long long)l->info.pass_key);
    // (the pass's attachments by image number, and its load-op clears: which pass writes which image)
    for (int i = 0; i < 8 && i < l->pass.n; i++)
        if (l->pass.color[i].im) k += std::snprintf(b + k, sizeof b - k, " tg c%d #%u", i, l->pass.color[i].im->id);
    if (l->pass.depth.im) k += std::snprintf(b + k, sizeof b - k, " tg d #%u", l->pass.depth.im->id);
    k += std::snprintf(b + k, sizeof b - k, " ls %u dn %u", l->serial, dn);   // (the list's serial, the draw's number in it: the blockdump's ls / dn)
    if (l->pass.load) {
        k += std::snprintf(b + k, sizeof b - k, " load %#x", l->pass.load);
        for (int i = 0; i < 8; i++)
            if (l->pass.load >> i & 1)
                k += std::snprintf(b + k, sizeof b - k, " clear%d %.4g,%.4g,%.4g,%.4g", i, l->pass.clear[i].color.float32[0], l->pass.clear[i].color.float32[1],
                                   l->pass.clear[i].color.float32[2], l->pass.clear[i].color.float32[3]);
    }
    k = drawlog_bt(b, k, (int)sizeof b);
    if (p)
        k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " prog %016llx codes %016llx/%016llx vs_loads %#x stores %#x comp %x push %u ubos %zu ra %d", (unsigned long long)p->key, (unsigned long long)p->codes[0], (unsigned long long)p->codes[1],
                           p->vs_loads, p->frag_stores, p->frag_components[0], p->push_bytes, p->ubos.size(), p->uses_render_area);
    if (p) {
        for (const auto& u : p->ubos)
            k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " u%u.%u%s%llx", u.stage, u.index, u.index >= 3 ? "=" : "",
                               u.index >= 3 && u.stage < kBankStages ? (unsigned long long)l->dctx->s.ubo[u.stage][u.index - 3].addr : 0ull);
        const DState& s = l->dctx->s;
        for (int i = 0; i < 16 && k < 7000; i++)
            if (p->vs_loads >> i & 1) {
                const nvn_va_st a = *reinterpret_cast<const nvn_va_st*>(&s.vattr[i]);
                k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " a%d fmt %#x s%u off %u stride %u buf %#llx+%llu", i, a.fmt, a.stream, a.offset,
                                   a.stream < 16 ? s.vstream[a.stream].stride : 0, a.stream < 16 ? (unsigned long long)s.vbuf[a.stream].address : 0ull,
                                   a.stream < 16 ? (unsigned long long)s.vbuf[a.stream].size : 0ull);
            }
        k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " [%s]", p->shape);
        for (int st = 0; st < kStages && k < 7000; st++)   // (M4f: the storage buffers read, and the pointers a small one holds: bound or not)
            for (uint32_t m = p->ssbo_slots[st]; m && k < 7000; m &= m - 1) {
                const int i = std::countr_zero(m);
                const BufBind& sb = s.ssbo[st][i];
                k += std::snprintf(b + k, sizeof b - k, " s%d.%d=%#llx+%#llx", st, i, (unsigned long long)sb.addr, (unsigned long long)sb.size);
                if (!sb.addr || !sb.size || sb.size > 0x40) continue;
                uint64_t w[8]{};
                nvn_gpu_read(sb.addr, w, std::min<uint64_t>(sb.size, sizeof w));
                for (int j = 0; j < 8 && k < 7000; j++)
                    if (w[j] >> 32 >= 0x10 && w[j] >> 32 < 0x200)
                        k += std::snprintf(b + k, sizeof b - k, " [+%d %#llx%s]", 8 * j, (unsigned long long)w[j],
                                           memory_in_region(w[j]) ? "" : " not in a region");
            }
        k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " discard %d poly %u front %u", (int)s.raster_discard, s.poly.mode, s.poly.front);
        // (M4h: every texture descriptor: a driver bank's word, a game buffer's word (read now: a diagnosis), a second word and its
        // shifts, the sampler the handle names; a computed handle has no word to read)
        auto word = [&](uint8_t bank, uint8_t stage, uint16_t off) -> uint32_t {
            if (bank == 0 || bank == 2) return bank_word(s, bank, stage, off);
            if (bank < 3 || bank >= 3 + 16 || stage >= kBankStages || !s.ubo[stage][bank - 3].addr) return 0;
            uint32_t v = 0;
            nvn_gpu_read(s.ubo[stage][bank - 3].addr + off, &v, 4);
            return v;
        };
        for (const auto& t : p->tex_words) {
            if (k > 15000) break;
            if (t.computed) {
                k += std::snprintf(b + k, sizeof b - k, " tex[s%u type %u] computed", t.stage, t.type);
                continue;
            }
            uint32_t h = word(t.bank, t.stage, t.offset) << t.shift;
            if (t.secondary) h |= word(t.sbank, t.stage, t.soffset) << t.sshift;
            char e[400], sm[200];
            pool_describe(h & 0xFFFFF, e, sizeof e);
            pool_sampler_describe(h >> 20, sm, sizeof sm);
            k += std::snprintf(b + k, sizeof b - k, " tex[s%u type %u] c%u+%#x", t.stage, t.type, t.bank, t.offset);
            if (t.secondary) k += std::snprintf(b + k, sizeof b - k, "|c%u+%#x", t.sbank, t.soffset);
            k += std::snprintf(b + k, sizeof b - k, "=%#x(%s; %s)", h, e, sm);
        }
    }
    if (d)
        k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " n %u vp %.0f,%.0f %.0fx%.0f z %.2f-%.2f sc %d,%d %ux%u wm0 %x en0 %u eq0 %d/%d/%d cull %u dt %u dw %u dop %u st %u count %u samples %u bc %.4g,%.4g,%.4g,%.4g",
                           d->n, d->vp.x, d->vp.y, d->vp.width, d->vp.height, d->vp.minDepth, d->vp.maxDepth, d->sc.offset.x, d->sc.offset.y,
                           d->sc.extent.width, d->sc.extent.height, d->n ? d->wm[0] : 0, d->n ? d->en[0] : 0, d->n ? (int)d->eq[0].srcColorBlendFactor : 0,
                           d->n ? (int)d->eq[0].dstColorBlendFactor : 0, d->n ? (int)d->eq[0].colorBlendOp : 0, d->cull, d->dt, d->dw, (unsigned)d->dop, d->st, count, (unsigned)d->samples,
                           l->dctx ? l->dctx->s.blend_color[0] : 0.f, l->dctx ? l->dctx->s.blend_color[1] : 0.f,
                           l->dctx ? l->dctx->s.blend_color[2] : 0.f, l->dctx ? l->dctx->s.blend_color[3] : 0.f);
    if (d) {   // (the rest of the draw's state, as set_dynamic made it: depth bias, clamp, alpha to coverage, topology, restart,
               // stencil, and every colour target's enable, equation and write mask)
        k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1,
                           " bias %g,%g,%g en %u clamp %u a2c %u topo %d restart %u sops %d/%d/%d/%d ref %u cmpm %x wrm %x", d->bias[0], d->bias[1], d->bias[2],
                           d->bias_en, d->clamp, d->a2c, (int)d->topo, d->restart, (int)d->sops[0][0], (int)d->sops[0][1], (int)d->sops[0][2],
                           (int)d->scmpop[0], d->sref[0], d->scmp[0], d->swm[0]);
        for (uint32_t i = 0; i < d->n && i < 8; i++)
            k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " t%u %x %u %d/%d/%d/%d/%d/%d", i, d->wm[i],
                               d->en[i], (int)d->eq[i].srcColorBlendFactor, (int)d->eq[i].dstColorBlendFactor, (int)d->eq[i].colorBlendOp,
                               (int)d->eq[i].srcAlphaBlendFactor, (int)d->eq[i].dstAlphaBlendFactor, (int)d->eq[i].alphaBlendOp);
    }
    if (p && l->dctx)   // (the vertex streams' divisors of the attributes the program reads)
        for (int i = 0; i < 16; i++)
            if (p->vs_loads >> i & 1) {
                const nvn_va_st a = *reinterpret_cast<const nvn_va_st*>(&l->dctx->s.vattr[i]);
                if (a.stream < 16 && l->dctx->s.vstream[a.stream].divisor)
                    k += std::snprintf(b + std::min<int>(k, (int)sizeof b - 1), k < (int)sizeof b - 1 ? sizeof b - 1 - k : 1, " div a%d %u", i,
                                       l->dctx->s.vstream[a.stream].divisor);
            }
    log_long(b, "direct: drawlog");
}

std::atomic<bool> scene_seen{false};   // (M3b: the first job draw logged once)
uint64_t tsc_device = 0;
int64_t t_device = 0;   // (hos_now_ns() when the draws' device part was made: the start of the start-time lines)
void strict_draw(List* l, Reason r);
void count(List* l, Reason r) {
    if (cap_pass(l)) logf("capture: a draw into the 543x306 target: %s (list kind %u, present %llu)", kReasons[r], l->info.kind,
                          (unsigned long long)present_count());
    if (r != R_DRAWN && strict_on()) strict_draw(l, r);
    if (r != R_DRAWN && l->dl) dlist_skip(l, kReasons[r]);   // (debug.dlist: beside the draw's record)
    if (r == R_DRAWN) l->n_drawn++;
    else if (r == R_MESH || r == R_TASK_MESH) l->n_mesh++;
    else if (r == R_STEP_A) l->n_step_a++;
    if (l->info.kind == GPU_LIST_JOB) {   // (M3b: the first job draw, the scene's first frame: the start time's end)
        if (!scene_seen.load(std::memory_order_relaxed) && !scene_seen.exchange(true))
            logf("direct: start: the first job draw at present %llu, %.2f s after the device", (unsigned long long)present_count(),
                 (hos_now_ns() - t_device) / 1e9);
    }
    if (r != R_DRAWN && drawlog_on()) {   // (M4f: every list's skipped draws in the trace frame, with what was bound)
        char why[512];
        int k = std::snprintf(why, sizeof why, "skipped: %s; ", kReasons[r]);
        if (l->dctx) shader_describe(l->dctx->s, why + k, sizeof why - k);
        drawlog(l, why, nullptr, nullptr, 0);
    }
    bump(me().by_kind[l->info.kind][r]);
    if (l->info.kind == GPU_LIST_LAYER || l->info.kind == GPU_LIST_GATE) count_site(l->info.lr, r);
}
/// A draw not drawn, for strict mode (vk_check.h): what (the reason, the program as the list's state names it) and where
void strict_draw(List* l, Reason r) {
    char where[512], prog[400] = "";
    pass_where(l, where, sizeof where);
    if (l->dctx) shader_describe(l->dctx->s, prog, sizeof prog);
    if (r == R_TRANSLATING || r == R_NOT_PARSED) strict_program_miss((std::string("draw: ") + kReasons[r] + "; " + prog + "; " + where).c_str());
    else strict_event(kReasons[r], "draw: %s; %s", prog, where);
}
/// a share of the drawn, counted beside them
void sub(List* l, Reason r) { bump(me().by_kind[l->info.kind][r]); }

/// debug.meshlog=<present>: the frame after that present's indirect and mesh draws and dispatches, with their program's
/// stages, argument addresses and what the records hold when recorded (a guest read: a diagnosis only), and a dispatch's
/// storage and uniform buffers: which dispatch writes which argument records
int64_t meshlog_at() {
    static const int64_t at = [] {
        const char* v = dbg_value(SET_DBG_MESHLOG);
        return v ? atoll(v) : -1;
    }();
    return at;
}
bool meshlog_on() { return meshlog_at() >= 0 && (int64_t)present_count() == meshlog_at(); }
// (the argument records of that frame's indirect mesh draws that the culling lists' resets (cull_lists.c) did not reach ({0, 0, ...}): a sentinel is
// put in their w2 (nothing on the GPU or CPU reads it: Vulkan's z, so the draw stays empty) and they are read again 120
// presents later: a word still there says no CPU code resets the record; and the next frame's dispatches have their uniform
// buffers searched for a pointer into them)
std::mutex meshlog_mu;
std::vector<uint64_t> meshlog_recs;
std::vector<std::pair<uint64_t, uint64_t>> meshlog_gpu;   // (M4a: the frame's indirect mesh records and their program serials)
constexpr uint32_t kSentinel = 0x5a5a0000;
bool meshlog_later() { return meshlog_at() >= 0 && (int64_t)present_count() == meshlog_at() + 120; }
bool meshlog_next() { return meshlog_at() >= 0 && (int64_t)present_count() == meshlog_at() + 1; }
void mesh_log(const List* l, const DrawCmd& dc) {
    const bool is_mesh = dc.kind == DrawCmd::Mesh;
    const bool is_ind = dc.kind == DrawCmd::Indirect;
    if (is_mesh && dc.mesh_kind != 0 && meshlog_later()) {
        uint32_t w[4]{};
        nvn_gpu_read(dc.indirect, w, sizeof w);
        std::lock_guard lk(meshlog_mu);
        for (const uint64_t r : meshlog_recs)
            if (r == dc.indirect) logf("direct: meshlog record %#llx 120 presents later: %u %u %#x %u (%s)", (unsigned long long)r, w[0], w[1], w[2], w[3],
                                       (w[2] & 0xffff0000u) == kSentinel ? "the sentinel stayed: no CPU reset" : "reset since");
    }
    if ((!is_ind && !is_mesh) || !meshlog_on()) return;
    if (is_mesh && dc.mesh_kind != 0) {   // (M4a: read again once the GPU has run the frame: draw_meshlog_after)
        std::lock_guard lk(meshlog_mu);
        meshlog_gpu.push_back({dc.indirect, l->dctx ? l->dctx->s.prog.serial : 0});
    }
    static std::atomic<int> n{0};
    if (n++ > 3000) return;
    char prog[256];
    shader_describe(l->dctx->s, prog, sizeof prog);
    if (is_ind) {
        uint32_t w[5]{}, c = 0;
        nvn_gpu_read(dc.indirect, w, sizeof w);
        if (dc.count_addr) nvn_gpu_read(dc.count_addr, &c, 4);
        return logf("direct: meshlog indirect %s prim %d max %d stride %d at %#llx count %#llx (%u): %u %u %u %u %u; list kind %u lr %#llx; %s",
                    dc.indexed ? "elements" : "arrays", dc.prim, dc.max_draws, dc.stride, (unsigned long long)dc.indirect, (unsigned long long)dc.count_addr,
                    c, w[0], w[1], w[2], w[3], w[4], l->info.kind, (unsigned long long)l->info.lr, prog);
    }
    if (dc.mesh_kind == 0)
        return logf("direct: meshlog mesh direct first %d count %d (%d); list kind %u lr %#llx; %s", dc.x, dc.y, dc.z, l->info.kind,
                    (unsigned long long)l->info.lr, prog);
    uint32_t w[8]{}, c = 0;
    nvn_gpu_read(dc.indirect, w, sizeof w);
    if (dc.count_addr) nvn_gpu_read(dc.count_addr, &c, 4);
    if (!w[1] && !w[2]) {   // (not a patched record: the sentinel)
        std::lock_guard lk(meshlog_mu);
        if (std::find(meshlog_recs.begin(), meshlog_recs.end(), dc.indirect) == meshlog_recs.end() && meshlog_recs.size() < 64) {
            meshlog_recs.push_back(dc.indirect);
            const uint32_t v = kSentinel | (uint32_t)meshlog_recs.size();
            nvn_gpu_write(dc.indirect + 8, &v, 4);
        }
    }
    logf("direct: meshlog mesh indirect kind %d max %d stride %d at %#llx count %#llx (%u): %u %u %u %u | %u %u %u %u; list kind %u lr %#llx; %s",
         dc.mesh_kind, dc.max_draws, dc.stride, (unsigned long long)dc.indirect, (unsigned long long)dc.count_addr, c, w[0], w[1], w[2], w[3], w[4], w[5],
         w[6], w[7], l->info.kind, (unsigned long long)l->info.lr, prog);
}
void dispatch_log_impl(const List* l, bool indirect, int gx, int gy, int gz, uint64_t addr) {
    if (meshlog_next() && l->dctx) {   // (a pointer into the frame's unpatched argument records in a uniform or storage buffer it binds)
        std::vector<uint64_t> recs;
        {
            std::lock_guard lk(meshlog_mu);
            recs = meshlog_recs;
        }
        const DState& s = l->dctx->s;
        for (int kind = 0; kind < 2; kind++)
            for (int i = 0; i < 16; i++) {
                const BufBind& b = (kind ? s.ssbo : s.ubo)[5][i];
                if (!b.addr || !b.size) continue;
                std::vector<uint64_t> q((size_t)std::min<uint64_t>(b.size, kind ? 0x400 : 0x10000) / 8);
                if (q.empty() || !nvn_gpu_read(b.addr, q.data(), q.size() * 8)) continue;
                for (size_t k = 0; k < q.size(); k++)
                    for (const uint64_t r : recs)
                        if (q[k] >= (r & ~0xffull) && q[k] < (r & ~0xffull) + 0x100) {
                            char d[512];
                            shader_describe(s, d, sizeof d);
                            logf("direct: meshlog pointer to the records at %#llx in %s%d (%#llx) + %#zx = %#llx; %s", (unsigned long long)r,
                                 kind ? "s" : "u", i, (unsigned long long)b.addr, k * 8, (unsigned long long)q[k], d);
                        }
            }
    }
    if (!meshlog_on() || !l->dctx) return;
    static std::atomic<int> n{0};
    if (n++ > 3000) return;
    const DState& s = l->dctx->s;
    char b[4096];
    shader_describe(s, b, 512);
    int k = (int)std::strlen(b);
    uint32_t g[3]{(uint32_t)gx, (uint32_t)gy, (uint32_t)gz};
    if (indirect) k += std::snprintf(b + k, sizeof b - k, " indirect at %#llx", (unsigned long long)addr);
    for (int i = 0; i < 16 && k < 3800; i++)
        if (s.ssbo[5][i].addr) k += std::snprintf(b + k, sizeof b - k, " s%d=%#llx+%#llx", i, (unsigned long long)s.ssbo[5][i].addr, (unsigned long long)s.ssbo[5][i].size);
    for (int i = 0; i < 16 && k < 3800; i++)
        if (s.ubo[5][i].addr) k += std::snprintf(b + k, sizeof b - k, " u%d=%#llx+%#llx", i, (unsigned long long)s.ubo[5][i].addr, (unsigned long long)s.ubo[5][i].size);
    logf("direct: meshlog dispatch %u %u %u in list kind %u lr %#llx: %s", g[0], g[1], g[2], l->info.kind, (unsigned long long)l->info.lr, b);
}

}  // namespace

bool draw_log_frame() { return drawlog_on(); }
int drawlog_bt(char* b, int k, int cap) {
    uint64_t f[12];
    const int n = nvn_guest_frames(f, 12);
    if (k < cap - 1) k += std::snprintf(b + k, cap - k, " bt");
    for (int i = 0; i < n && k < cap - 20; i++) k += std::snprintf(b + k, cap - k, " %llx", (unsigned long long)f[i]);
    return std::min(k, cap - 1);
}
bool blockdump_frame() { return blockdump_on(); }
uint32_t draw_number(const List* l) { return blockdump_dn = l->logged++; }
void blockdump_buffer(const List* l, const char* what, uint64_t prog, int stage, char type, int slot, uint64_t addr, uint64_t size) {
    blockdump_write(l, what, prog, stage, type, slot, addr, size);
}

DState& draw_state_mut(List* l) { return ctx(l).s; }

void draw_log_dispatch(const List* l, bool indirect, int x, int y, int z, uint64_t addr) {
    dispatch_log_impl(l, indirect, x, y, z, addr);
}

void draw_log_buffer_op(const List* l, bool is_clear, uint64_t a, uint64_t b, uint64_t c) {
    if (meshlog_on())
        logf("direct: meshlog %s %#llx %#llx %#llx in list kind %u lr %#llx", is_clear ? "clear buffer (dst, size, value)" : "copy buffer",
             (unsigned long long)a, (unsigned long long)b, (unsigned long long)c, l->info.kind, (unsigned long long)l->info.lr);
}

void draw_update_uniform_buffer(List* l, uint64_t dst, uint64_t size, const void* data) {
    if (meshlog_on())
        logf("direct: meshlog update buffer %#llx +%llu in list kind %u lr %#llx", (unsigned long long)dst, (unsigned long long)size,
             l->info.kind, (unsigned long long)l->info.lr);
    ListDraw& x = ctx(l);
    x.updates.push_back({dst, (uint32_t)size, (uint32_t)x.update_bytes.size()});
    if (size && data) x.update_bytes.insert(x.update_bytes.end(), (const uint8_t*)data, (const uint8_t*)data + size);
    x.s.ubo_gen++;
    st_ub_updates.add(0);
}

void draw_list_free(List* l) {
    if (l->dctx) mem_account_main(MO_M_LISTS, -(int64_t)sizeof(ListDraw));
    delete l->dctx;
    l->dctx = nullptr;
}

void draw_emit(List* l, const DrawCmd& dc, bool recording) {
    // (M3b: the draw path's own timer on the time-stamp counter, converted at draw_log: two host clock calls a draw were 5% of it)
    struct Timer {
        uint64_t t0 = __builtin_ia32_rdtsc();
        ~Timer() { bump(me().ns, (int64_t)(__builtin_ia32_rdtsc() - t0)); }
    } timer;
    if (!pool_on()) return count(l, R_NOT_GRAPHICS);
    ListDraw& x = ctx(l);
    const DState& s = x.s;
    const bool mesh = dc.kind == DrawCmd::Mesh, ind = dc.kind == DrawCmd::Indirect;
    const bool is_elements = dc.kind == DrawCmd::Elements;
    const bool indexed = is_elements || (ind && dc.indexed);
    const bool mesh_ind = mesh && dc.mesh_kind != 0;
    mesh_log(l, dc);
    if (mesh && !caps.mesh) return count(l, R_MESH);
    const int prim = mesh ? NVN_DRAW_PRIMITIVE_TRIANGLES : dc.prim;
    const int itype = dc.itype;
    const PassRec& p = l->pass;
    const bool records = l->rec;   // (M3a: jobs with their pass's formats too)
    if (records && !p.noted) return count(l, R_NO_TARGETS);
    const bool gated = s.conditional;   // (M5: a render condition is evaluated on the GPU: vk_query.cpp begins it before the draw)
    if (!s.render_enabled) return count(l, R_DISABLED);
    VkPrimitiveTopology topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;   // (a mesh draw: its program's own, none set)
    if (!mesh) {
        if (prim == NVN_DRAW_PRIMITIVE_QUADS) return count(l, R_QUADS);
        if (!topology(prim, topo)) return count(l, R_TOPOLOGY);
    }
    // (the targets' colour types (Shader::AttributeType); a list with none of its own: float, as every logged pass. A location
    // with no attachment is float: the fragment stage writes it all the same, and Vulkan discards the write)
    uint8_t ct[8]{};
    if (records)
        for (int i = 0; i < 8; i++) ct[i] = i < p.n && p.color[i].format != VK_FORMAT_UNDEFINED ? color_type(p.color[i].format) : 0;
    uint8_t at[16]{};
    if (!mesh) {
        for (int i = 0; i < s.nvattr && i < 16; i++) {
            const nvn_va_st a = *reinterpret_cast<const nvn_va_st*>(&s.vattr[i]);
            if (a.stream < 15) {
                uint8_t t = 0;
                if (vertex_format(a.fmt, t) != VK_FORMAT_UNDEFINED) at[i] = t;
            }
        }
    }
    ShaderMiss why = SM_NONE;
    const DrawProg* prog;
    uint64_t ctw;
    std::memcpy(&ctw, ct, 8);
    if (x.pick && x.pick_prog_gen == s.prog_gen &&
        !std::memcmp(x.pick_bank_gen, s.bank_gen, sizeof x.pick_bank_gen) && x.pick_ct == ctw &&
        !std::memcmp(x.pick_at, at, sizeof at)) {   // (nothing the pick reads changed since the last draw)
        prog = x.pick;
    } else {
        prog = shader_pick(s, ct, at, why);
        x.pick = prog, x.pick_prog_gen = s.prog_gen, x.pick_ct = ctw;
        std::memcpy(x.pick_bank_gen, s.bank_gen, sizeof x.pick_bank_gen);
        std::memcpy(x.pick_at, at, sizeof at);
    }
    // (M4c: a task+mesh program's draws counted by its stages' code, drawn or skipped (any reason): at the return)
    struct TaskCount {
        const DState* s = nullptr;
        bool indirect = false, drawn = false;
        ~TaskCount() {
            if (s) shader_task_mesh_draw(*s, indirect, drawn);
        }
    } task_count;
    if (prog ? prog->task : why == SM_TASK_MESH || (why != SM_NONE && mesh && shader_has_task(s))) task_count.s = &s, task_count.indirect = mesh_ind;
    if (!prog) {
        if (why == SM_TASK_MESH) return count(l, mesh ? R_TASK_MESH : R_KIND);   // (M4b: not drawable: counted by program)
        static const Reason map[SM_COUNT] = {R_DRAWN, R_NO_PROGRAM, R_NOT_PARSED, R_NOT_GRAPHICS, R_TRANSLATING, R_FAILED, R_STEP_A, R_TASK_MESH};
        return count(l, map[why]);
    }
    if (prog->mesh != mesh) return count(l, R_KIND);
    // (a geometry stage is translated for triangle input)
    if (prog->gs && topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST && topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP &&
        topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN) {
        static std::atomic<int> told{0};
        if (told.load(std::memory_order_relaxed) < 8 && told++ < 8)
            logf("direct: program %016llx has a geometry stage translated for triangle input, drawn with topology %d: not drawn",
                 (unsigned long long)prog->key, (int)topo);
        return count(l, R_KIND);
    }
    if (prog->skip) {
        count_step_a(prog->skip, l->info.kind);
        return count(l, R_STEP_A);
    }
    if (indexed && itype == NVN_INDEX_TYPE_UNSIGNED_BYTE && !caps.index_uint8) return count(l, R_INDEX_U8);
    if (!recording || !l->cur) {   // (resolved this far; no command buffer to record it in at this stage)
        return count(l, l->info.kind == GPU_LIST_JOB ? R_RESOLVED_JOB : l->info.kind == GPU_LIST_LOAD ? R_RESOLVED_LOAD : R_RESOLVED_OTHER);
    }
    VkCommandBuffer cb = l->cur;
    cb_fresh(x, cb);
    // (the buffers first: a draw that cannot have them is skipped before anything is recorded)
    bool used[16]{};
    VkBuffer vb[16];
    VkDeviceSize vo[16];
    for (int b = 0; b < 16; b++) vb[b] = zero_buffer, vo[b] = 0;
    if (!mesh) {
        for (uint32_t i = 0; i < 16; i++) {
            if (!(prog->vs_loads >> i & 1) || (int)i >= s.nvattr) continue;
            const nvn_va_st a = *reinterpret_cast<const nvn_va_st*>(&s.vattr[i]);
            uint8_t t = 0;
            if (a.stream < 15 && vertex_format(a.fmt, t) != VK_FORMAT_UNDEFINED) used[a.stream] = true;
        }
        for (int b = 0; b < 15; b++) {
            if (!used[b] || !s.vbuf[b].address) continue;
            if (!span_of(l, MU_VERTEX, x.vb_span[b], s.vbuf[b].address, std::max<uint64_t>(s.vbuf[b].size, 1), vb[b], vo[b])) return count(l, R_VERTEX_MEM);
        }
    }
    VkBuffer ib = VK_NULL_HANDLE;
    VkDeviceSize io = 0;
    VkIndexType it = VK_INDEX_TYPE_UINT16;
    if (indexed) {
        // (an indirect draw's index count is the GPU's: the index buffer from its address to its window's end)
        const uint32_t unit = itype == 0 ? 1 : itype == 1 ? 2 : 4;
        const uint64_t at = dc.ibuf, bytes = ind ? unit : (uint64_t)std::max(dc.count, 1) * unit;
        if (!span_of(l, MU_INDEX, x.ib_span, at, bytes, ib, io)) return count(l, R_INDEX_MEM);
        it = itype == 0 ? VK_INDEX_TYPE_UINT8 : itype == 1 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32;
    }
    // (M4b: the arguments the GPU wrote, read by the GPU where they are: their region)
    VkBuffer ab = VK_NULL_HANDLE, cntb = VK_NULL_HANDLE;
    VkDeviceSize ao = 0, cnto = 0;
    uint32_t nargs = 1, stride = 16;
    const uint64_t count_addr = (ind || mesh_ind) ? dc.count_addr : 0;
    if (mesh_ind && prog->task && (count_addr || std::max(dc.max_draws, 1) > 1)) return count(l, R_TASK_MULTI);   // (M4c: none seen)
    if (ind || mesh_ind) {
        const uint32_t rec = ind ? (dc.indexed ? 20u : 16u) : 12u;
        nargs = (uint32_t)std::clamp(dc.max_draws, 1, 1 << 16);
        stride = (uint32_t)dc.stride;
        if (nargs == 1 && stride < rec) stride = std::max(rec, 16u);   // (one record: Vulkan does not read the stride)
        if (stride < rec || (stride & 3)) return count(l, mesh ? R_MESH_STRIDE : R_ARGS_MEM);
        if (!memory_span(l, MU_INDIRECT, dc.indirect, (uint64_t)(nargs - 1) * stride + rec, ab, ao)) return count(l, R_ARGS_MEM);
        if (count_addr && !memory_span(l, MU_INDIRECT, count_addr, 4, cntb, cnto)) return count(l, R_ARGS_MEM);
    }
    {   // (M4b: a storage buffer slot the program reads that nothing bound in this list: read as the null window, counted)
        bool unbound = false;
        int ust = 0, uslot = 0;
        for (int st = 0; st < kStages && !unbound; st++)
            for (uint32_t m = prog->ssbo_slots[st]; m && !unbound; m &= m - 1)
                if (!s.ssbo[st][std::countr_zero(m)].addr) unbound = true, ust = st, uslot = std::countr_zero(m);
        if (unbound) {
            bump(mesh ? me().unbound_mesh : me().unbound_draws);
            if (strict_on()) {   // 
                char w[512];
                pass_where(l, w, sizeof w);
                strict_event("a storage buffer slot read that nothing bound (the null window)", "draw: program %016llx stage %d slot %d; %s",
                             (unsigned long long)prog->key, ust, uslot, w);
            }
        }
    }
    uint8_t push[256];
    std::memset(push, 0, prog->push_bytes);
    if (p.w != x.area_w || p.h != x.area_h) x.area_w = p.w, x.area_h = p.h, x.area_gen++;
    if (const Reason r = bind_data(l, x, *prog, push); r != R_DRAWN) return count(l, r);
    {   // (Eden's block: the render area, the down factor, the window table; a mesh draw's first workgroup)
        const float one = 1.0f;
        std::memcpy(push + 24, &one, 4);
        std::memcpy(push + 88, &window_table_address, 8);
        uint64_t window[3];   // (the transient pool's range: its storage buffer uses, vk_vma.cpp)
        mem_pool_window(window);
        std::memcpy(push + 96, window, sizeof window);
        if (prog->uses_render_area) {
            const float ra[4] = {(float)p.w, (float)p.h, 0.0f, 0.0f};
            std::memcpy(push, ra, sizeof ra);
        }
        if (mesh) {   // (NVN draws mesh workgroups [first, first + count); an indirect one's records have no first: 0)
            const uint32_t first = mesh_ind ? 0u : (uint32_t)dc.x;
            std::memcpy(push + kMeshFirstPush, &first, 4);
            if (first && !prog->task) bump(me().mesh_first);   // (M4b: a direct mesh draw from a first past 0: counted, see the report)
        }
    }
    // (M4c: a task+mesh draw's task stage, a compute step outside the rendering (vk_task.h); its mesh draw reads the header)
    VkBuffer task_hb = VK_NULL_HANDLE;
    VkDeviceSize task_ho = 0;
    if (prog->task) {
        const char* twhy = nullptr;
        if (!task_step(l, *prog, mesh_ind, dc.indirect, mesh_ind ? 0u : (uint32_t)std::max(dc.x, 0), mesh_ind ? 0u : (uint32_t)std::max(dc.y, 0),
                       push, task_hb, task_ho, twhy)) {
            static std::atomic<int> told{0};
            if (told++ < 20) logf("direct: task+mesh draw of %016llx not drawn: %s", (unsigned long long)prog->key, twhy ? twhy : "?");
            return count(l, R_TASK_STEP);
        }
        if (!l->secondary) x.push_valid = false;   // (the compute step pushed into this command buffer)
    }
    // (recorded)
    if (!x.bound) pool_bind(cb, VK_PIPELINE_BIND_POINT_GRAPHICS), x.bound = true;
    const VkShaderEXT want_vs = mesh ? VK_NULL_HANDLE : prog->vs, want_ms = mesh ? prog->ms : VK_NULL_HANDLE;
    const VkShaderEXT want_fs = prog->fs, want_gs = mesh ? VK_NULL_HANDLE : prog->gs;
    if (!x.shaders || x.vs != want_vs || x.fs != want_fs || x.ms != want_ms || x.gs != want_gs) {
        // (every graphics stage the device has: the ones the program has not bound to none; never a task stage)
        VkShaderStageFlagBits st[6] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT};
        VkShaderEXT sh[6] = {want_vs, want_fs};
        uint32_t n = 2;
        if (dev.features.tessellationShader)
            st[n] = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, sh[n++] = VK_NULL_HANDLE,
            st[n] = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, sh[n++] = VK_NULL_HANDLE;
        if (dev.features.geometryShader) st[n] = VK_SHADER_STAGE_GEOMETRY_BIT, sh[n++] = want_gs;
        if (caps.mesh) st[n] = VK_SHADER_STAGE_MESH_BIT_EXT, sh[n++] = want_ms;
        vkCmdBindShadersEXT(cb, n, st, sh);
        x.vs = want_vs, x.fs = want_fs, x.ms = want_ms, x.gs = want_gs, x.shaders = true;
    }
    {
        const ListDraw::DynKey k{s.dyn_gen, topo, prog, p.set_rt_at, p.w, p.h, p.n};
        if (!x.dyn_valid || std::memcmp(&k, &x.dyn_key, sizeof k)) set_dynamic(x, cb, s, p, topo, *prog), x.dyn_key = k;
    }
    if (!mesh) {
        bool vi_used[16]{};
        if (!x.vi_valid || x.vi_key_gen != s.vi_gen || x.vi_key_loads != prog->vs_loads || x.vi_key_nattr != (uint32_t)s.nvattr) {
            set_vertex_input(x, cb, s, *prog, vi_used);
            std::memcpy(x.vi_used, vi_used, sizeof vi_used);
            x.vi_key_gen = s.vi_gen, x.vi_key_loads = prog->vs_loads, x.vi_key_nattr = (uint32_t)s.nvattr;
        } else {
            std::memcpy(vi_used, x.vi_used, sizeof vi_used);
        }
        std::memcpy(push + Shader::Backend::SPIRV::FRAGMENT_INPUTS_PUSH_OFFSET, &prog->frag_inputs, 4);
        uint32_t first = 16, last = 0, want = 0;
        for (uint32_t b = 0; b < 16; b++)
            if (vi_used[b]) first = std::min(first, b), last = b, want |= 1u << b;
        if (first < 16 && (!x.vb_valid || (want & ~x.vb_bound) || std::memcmp(x.vb + first, vb + first, sizeof(VkBuffer) * (last - first + 1)) ||
                           std::memcmp(x.vo + first, vo + first, sizeof(VkDeviceSize) * (last - first + 1)))) {
            vkCmdBindVertexBuffers2(cb, first, last - first + 1, vb + first, vo + first, nullptr, nullptr);
            std::memcpy(x.vb + first, vb + first, sizeof(VkBuffer) * (last - first + 1));
            std::memcpy(x.vo + first, vo + first, sizeof(VkDeviceSize) * (last - first + 1));
            for (uint32_t b = first; b <= last; b++) x.vb_bound |= 1u << b;
            x.vb_valid = true;
        }
    }
    if (indexed && (!x.ib_valid || x.ib != ib || x.io != io || x.it != it)) {
        vkCmdBindIndexBuffer(cb, ib, io, it);
        x.ib = ib, x.io = io, x.it = it, x.ib_valid = true;
    }
    if (!x.push_valid || x.push_n != prog->push_bytes || std::memcmp(x.push, push, prog->push_bytes)) {
        pool_push(cb, push, prog->push_bytes);
        std::memcpy(x.push, push, prog->push_bytes);
        x.push_n = prog->push_bytes, x.push_valid = true;
    }
    if (mesh) {
        static const bool log_mesh = dbg_log(SET_DBG_LOGMESH);
        if (!prog->used.load(std::memory_order_relaxed) && !prog->used.exchange(true) && log_mesh)   // (each mesh program's first use)
            logf("direct: mesh program first use: key %016llx, stages mesh %016llx fragment %016llx header %016llx, no task stage "
                 "(the shader objects: mesh %p, fragment %p); a %s draw in a list of kind %u (lr %#llx) at present %llu",
                 (unsigned long long)prog->key, (unsigned long long)prog->codes[0], (unsigned long long)prog->codes[1],
                 (unsigned long long)prog->codes[2], (void*)prog->ms, (void*)prog->fs, mesh_ind ? "indirect" : "direct",
                 l->info.kind, (unsigned long long)l->info.lr, (unsigned long long)present_count());
        texdump_draw(l, prog, &x.dyn);
        drawlog(l, gated ? (prog->task ? mesh_ind ? "drawn gated task+mesh indirect" : "drawn gated task+mesh" : mesh_ind ? "drawn gated mesh indirect" : "drawn gated mesh")
                         : (prog->task ? mesh_ind ? "drawn task+mesh indirect" : "drawn task+mesh" : mesh_ind ? "drawn mesh indirect" : "drawn mesh"), prog, &x.dyn,
                mesh_ind ? nargs : (uint32_t)dc.y);
        fence_record(l, prog, mesh_ind ? nargs : (uint32_t)dc.y, 1);
        const uint32_t mk = marks_on() ? mark_before(cb, prog->task ? "task+mesh draw" : mesh_ind ? "mesh draw indirect" : "mesh draw", prog->key,
                                                     l->info.kind, l->info.lr, mesh_ind ? nargs : (uint32_t)dc.y, 0) : 0;   // (M6c: debug.marks)
        if (marks_on() && prog->task) mark_header(mk, task_last_header);
        // (debug.tmwait= a framebuffer-local barrier before every task+mesh draw, so that no two task+mesh draws' mesh stages
        // overlap; a lever for a mesh stage that hangs the device, which the translator's late scheduling is meant to prevent)
        const auto apart = [cb] {
            const VkPipelineStageFlags2 fb = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                             VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            b.srcStageMask = b.dstStageMask = fb;
            b.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
            VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            d.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
            d.memoryBarrierCount = 1, d.pMemoryBarriers = &b;
            vkCmdPipelineBarrier2(cb, &d);
        };
        static const bool tm_wait = dbg(SET_DBG_TMWAIT);
        if (prog->task && tm_wait) apart(), sub(l, R_TASK_APART);
        const uint32_t ps = pstats_on() ? pstat_before(cb, pstat_what(l, *prog, prog->task ? "task+mesh draw" : mesh_ind ? "mesh draw indirect" : "mesh draw",
                                                                      mesh_ind ? nargs : (uint32_t)std::max(dc.y, 0), 1, gated)) : ~0u;   // 
        if (prog->task) vkCmdDrawMeshTasksIndirectEXT(cb, task_hb, task_ho, 1, 16);   // (M4c: the groups the task step placed)
        else if (!mesh_ind) vkCmdDrawMeshTasksEXT(cb, (uint32_t)std::max(dc.y, 0), 1, 1);
        else if (cntb) vkCmdDrawMeshTasksIndirectCountEXT(cb, ab, ao, cntb, cnto, nargs, stride);
        else vkCmdDrawMeshTasksIndirectEXT(cb, ab, ao, nargs, stride);
        if (pstats_on()) pstat_after(cb, ps);
        if (marks_on()) mark_after(cb, mk);
        l->pass.last_prog = l->last_prog = prog->key;   // (M6b: the dump's pass identity)
        count(l, R_DRAWN);
        sub(l, mesh_ind ? R_DRAWN_MESH_INDIRECT : R_DRAWN_MESH);
        if (prog->task) sub(l, R_DRAWN_TASK), task_count.drawn = true;
        if (gated) st_gated.add(l->info.kind);
        return;
    }
    texdump_draw(l, prog, &x.dyn);
    drawlog(l, gated ? (ind ? "drawn gated indirect" : indexed ? "drawn gated indexed" : "drawn gated") : (ind ? "drawn indirect" : indexed ? "drawn indexed" : "drawn"),
            prog, &x.dyn,
            ind ? nargs : (uint32_t)dc.count);
    fence_record(l, prog, ind ? nargs : (uint32_t)dc.count, ind ? 0u : (uint32_t)std::max(1, dc.instances));
    if (ind && drawlog_on()) {
        uint32_t w[5]{};
        nvn_gpu_read(dc.indirect, w, sizeof w);
        logf("direct: drawlog indirect: arguments %#llx (stride %u, count at %#llx; %u %u %u %u %u when recorded), indices %#llx",
             (unsigned long long)dc.indirect, stride, (unsigned long long)count_addr, w[0], w[1], w[2], w[3], w[4],
             indexed ? (unsigned long long)dc.ibuf : 0ull);
    }
    if (!ind && drawlog_on())   // (the draw's own numbers: the topology, the index type and buffer, the bases)
        logf("direct: drawlog draw: prog %016llx prim %d itype %d ibuf %#llx first %d count %d base_vertex %d base_instance %d instances %d",
             (unsigned long long)prog->key, dc.prim, indexed ? itype : -1, indexed ? (unsigned long long)dc.ibuf : 0ull, dc.first, dc.count,
             dc.base_vertex, dc.base_instance, dc.instances);
    if (!ind && indexed && blockdump_on() && dc.count > 0) {
        // (debug.blockdump: a small indexed draw's indices as type 'I' (slot = the index type), and the vertices they reach,
        // [base_vertex + min, base_vertex + max], of each stream the program reads as type 'V' (slot = the stream))
        const uint32_t unit = itype == 0 ? 1 : itype == 1 ? 2 : 4;
        const uint64_t ibytes = (uint64_t)dc.count * unit;
        if (ibytes <= (64u << 10)) {
            std::vector<uint8_t> ix(ibytes);
            if (nvn_gpu_read(dc.ibuf, ix.data(), ibytes)) {
                blockdump_write(l, "indices", prog->key, 0, 'I', itype, dc.ibuf, ibytes, ix.data(), ibytes);
                uint32_t lo = ~0u, hi = 0;
                for (int i = 0; i < dc.count; i++) {
                    const uint32_t v = unit == 1 ? ix[i] : unit == 2 ? (uint32_t)ix[2 * i] | (uint32_t)ix[2 * i + 1] << 8
                                                                     : (uint32_t)ix[4 * i] | (uint32_t)ix[4 * i + 1] << 8 | (uint32_t)ix[4 * i + 2] << 16 |
                                                                           (uint32_t)ix[4 * i + 3] << 24;
                    if (unit == 2 && v == 0xffff) continue;
                    if (unit == 4 && v == 0xffffffffu) continue;
                    lo = std::min(lo, v), hi = std::max(hi, v);
                }
                for (int b = 0; b < 15 && lo <= hi; b++) {
                    if (!used[b] || !s.vbuf[b].address) continue;
                    const uint64_t st = s.vstream[b].stride, n = (uint64_t)(hi - lo + 1) * st;
                    if (!st || n > (256u << 10)) continue;
                    blockdump_write(l, "vertices", prog->key, 0, 'V', b, s.vbuf[b].address + ((int64_t)dc.base_vertex + lo) * st, n);
                }
            }
        }
    }
    if (drawcut(l, prog)) return;
    ubopeek(l, prog);
    const uint32_t mk = marks_on() ? mark_before(cb, ind ? "draw indirect" : indexed ? "draw indexed" : "draw", prog->key, l->info.kind, l->info.lr,
                                                 ind ? nargs : (uint32_t)dc.count,
                                                 ind ? 0 : (uint32_t)std::max(1, dc.instances)) : 0;   // 
    const uint32_t ps = pstats_on() ? pstat_before(cb, pstat_what(l, *prog, ind ? "draw indirect" : indexed ? "draw indexed" : "draw",
                                                                  ind ? nargs : (uint32_t)dc.count,
                                                                  ind ? 0 : (uint32_t)std::max(1, dc.instances), gated))
                                    : ~0u;   // (M6h: debug.pstats)
    if (ind) {   // (the game's records are VkDrawIndirectCommand / VkDrawIndexedIndirectCommand: fallbacks.md 2a)
        if (indexed) {
            if (cntb) vkCmdDrawIndexedIndirectCount(cb, ab, ao, cntb, cnto, nargs, stride);
            else vkCmdDrawIndexedIndirect(cb, ab, ao, nargs, stride);
        } else {
            if (cntb) vkCmdDrawIndirectCount(cb, ab, ao, cntb, cnto, nargs, stride);
            else vkCmdDrawIndirect(cb, ab, ao, nargs, stride);
        }
    } else if (is_elements) {
        vkCmdDrawIndexed(cb, (uint32_t)dc.count, (uint32_t)std::max(1, dc.instances), 0, dc.base_vertex, (uint32_t)dc.base_instance);
    } else {
        vkCmdDraw(cb, (uint32_t)dc.count, (uint32_t)std::max(1, dc.instances), (uint32_t)dc.first, (uint32_t)dc.base_instance);
    }
    if (pstats_on()) pstat_after(cb, ps);
    if (marks_on()) mark_after(cb, mk);
    l->pass.last_prog = l->last_prog = prog->key;   // (M6b: the dump's pass identity)
    count(l, R_DRAWN);
    if (ind) sub(l, R_DRAWN_INDIRECT);
    if (gated) st_gated.add(l->info.kind);
}

void draw_flat(List* l, const DrawCmd& dc) {
    static const VkShaderEXT flat = [] {
        VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        pool_shader_layout(ci);
        ci.stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
        ci.codeSize = sizeof dlist_flat_spv;
        ci.pCode = dlist_flat_spv;
        ci.pName = "main";
        VkShaderEXT s = VK_NULL_HANDLE;
        if (!pool_on() || vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &s) != VK_SUCCESS) logf("direct: the viewer's flat shader was not made"), s = VK_NULL_HANDLE;
        else object_made(1, "the viewer's flat shader");
        return s;
    }();
    if (!flat || !l->dctx || !l->cur || dc.kind == DrawCmd::Mesh) return;
    ListDraw& x = *l->dctx;
    const DrawProg* prog = x.pick;
    const PassRec& p = l->pass;
    if (!prog || prog->mesh || x.cb != l->cur || p.n < 1 || p.color[0].format == VK_FORMAT_UNDEFINED || color_type(p.color[0].format) != 0) return;
    const VkCommandBuffer cb = l->cur;
    VkShaderStageFlagBits st[6] = {VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_FRAGMENT_BIT};
    VkShaderEXT sh[6] = {prog->vs, flat};
    uint32_t n = 2;
    if (dev.features.tessellationShader)
        st[n] = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, sh[n++] = VK_NULL_HANDLE,
        st[n] = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, sh[n++] = VK_NULL_HANDLE;
    if (dev.features.geometryShader) st[n] = VK_SHADER_STAGE_GEOMETRY_BIT, sh[n++] = prog->gs;
    if (caps.mesh) st[n] = VK_SHADER_STAGE_MESH_BIT_EXT, sh[n++] = VK_NULL_HANDLE;
    vkCmdBindShadersEXT(cb, n, st, sh);
    VkBool32 off[8]{};
    VkColorComponentFlags wm[8]{};
    wm[0] = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    const uint32_t targets = (uint32_t)std::min(p.n, 8);
    vkCmdSetColorBlendEnableEXT(cb, 0, targets, off);
    vkCmdSetColorWriteMaskEXT(cb, 0, targets, wm);
    vkCmdSetDepthTestEnable(cb, VK_FALSE);
    vkCmdSetDepthWriteEnable(cb, VK_FALSE);
    vkCmdSetStencilTestEnable(cb, VK_FALSE);
    vkCmdSetRasterizerDiscardEnable(cb, VK_FALSE);
    vkCmdSetAlphaToCoverageEnableEXT(cb, VK_FALSE);
    vkCmdSetCullMode(cb, VK_CULL_MODE_NONE);
    vkCmdSetPolygonModeEXT(cb, VK_POLYGON_MODE_FILL);
    if (dc.kind == DrawCmd::Indirect) {
        const uint32_t rec = dc.indexed ? 20u : 16u;
        const uint32_t nargs = (uint32_t)std::clamp(dc.max_draws, 1, 1 << 16);
        uint32_t stride = (uint32_t)dc.stride;
        if (nargs == 1 && stride < rec) stride = std::max(rec, 16u);
        VkBuffer ab = VK_NULL_HANDLE, cntb = VK_NULL_HANDLE;
        VkDeviceSize ao = 0, cnto = 0;
        if (memory_span(l, MU_INDIRECT, dc.indirect, (uint64_t)(nargs - 1) * stride + rec, ab, ao) &&
            (!dc.count_addr || memory_span(l, MU_INDIRECT, dc.count_addr, 4, cntb, cnto))) {
            if (dc.indexed) cntb ? vkCmdDrawIndexedIndirectCount(cb, ab, ao, cntb, cnto, nargs, stride) : vkCmdDrawIndexedIndirect(cb, ab, ao, nargs, stride);
            else cntb ? vkCmdDrawIndirectCount(cb, ab, ao, cntb, cnto, nargs, stride) : vkCmdDrawIndirect(cb, ab, ao, nargs, stride);
        }
    } else if (dc.kind == DrawCmd::Elements) {
        vkCmdDrawIndexed(cb, (uint32_t)dc.count, (uint32_t)std::max(1, dc.instances), 0, dc.base_vertex, (uint32_t)dc.base_instance);
    } else {
        vkCmdDraw(cb, (uint32_t)dc.count, (uint32_t)std::max(1, dc.instances), (uint32_t)dc.first, (uint32_t)dc.base_instance);
    }
    x.shaders = false, x.dyn_valid = false;
}

void draw_invalidate(List* l) {
    if (l->dctx) l->dctx->cb = VK_NULL_HANDLE;
}

void draw_push_invalidate(List* l) {
    if (l->dctx) l->dctx->push_valid = false;
}

void draw_list_submitted(const List* l) {
    std::vector<const List*> work{l};
    while (!work.empty()) {
        const List* x = work.back();
        work.pop_back();
        for (const FrameOp& o : x->ops)
            if (o.kind == FrameOpKind::Call && o.callee) work.push_back(o.callee);
        if (!x->dctx || x->dctx->fixups.empty()) continue;
        for (const Fixup& f : x->dctx->fixups) {
            uint64_t h = 0;
            std::memcpy(&h, reinterpret_cast<const void*>(static_cast<uintptr_t>(f.src)), 8);
            const uint32_t lo = (uint32_t)h;
            std::memcpy(f.dst, &lo, 4);
            if (deferred_check) {
                st_def_words.fetch_add(1, std::memory_order_relaxed);
                if (lo != f.bound) st_def_bind.fetch_add(1, std::memory_order_relaxed);
                std::lock_guard lk(deferred_mu);
                auto [it, made] = deferred_last.try_emplace(f.src, lo);
                if (!made && it->second != lo) st_def_frame.fetch_add(1, std::memory_order_relaxed), it->second = lo;
            }
        }
        st_fixups.fetch_add((int64_t)x->dctx->fixups.size(), std::memory_order_relaxed);
        st_fixup_lists.fetch_add(1, std::memory_order_relaxed);
    }
}

void draw_table_set(uint32_t index, uint64_t value) {
    if (window_table && index < kSplitFirst + 16 * kSplits) __atomic_store_n(&window_table[index], value, __ATOMIC_RELEASE);
}
uint64_t draw_table_null(uint64_t guest) { return null_window - (guest >> kTableShift << kTableShift); }

/// (vk_pool.cpp draw_device_created) the address table: every entry the null window until a region takes it; the zero buffer
double seconds_since_device() { return (hos_now_ns() - t_device) / 1e9; }
void draw_window_table_init() {
    t_device = hos_now_ns(), tsc_device = __builtin_ia32_rdtsc();
    VkBuffer b;
    VkDeviceMemory m;
    uint8_t* map;
    if (!mapped_buffer(kTableBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, b, m, map, window_table_address, MO_TABLES)) return logf("direct: no window table");
    {   // (the null window: a 4 GB sparse buffer with nothing bound, which reads zeros)
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT;
        bi.size = (4ull << 30) - (64ull << 10);
        bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        uint32_t fam[2];
        share_concurrent(bi, fam);
        VkBuffer nb;
        if (vkCreateBuffer(dev.device, &bi, nullptr, &nb) == VK_SUCCESS) {
            VkBufferDeviceAddressInfo da{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
            da.buffer = nb;
            null_window = vkGetBufferDeviceAddress(dev.device, &da);
            object_made(1, "the null window");
        }
    }
    std::memset(map, 0, kTableBytes);
    uint64_t* t = (uint64_t*)map;
    for (uint32_t k = 0; k < kEntries; k++) t[k] = null_window - ((uint64_t)k << kTableShift);   // (a distance: g + it is in the null window)
    t[kEntries] = null_window;
    window_table = t;
    {   // (attributes no stream supplies, uniform buffers not bound: 64 KB of zeros)
        VkDeviceMemory zm;
        uint8_t* zmap;
        if (mapped_buffer(64 << 10, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, zero_buffer, zm, zmap, zero_address, MO_TABLES))
            std::memset(zmap, 0, 64 << 10);
    }
}

/// (draw_log) nanoseconds a time-stamp tick, from the host clock and the counter since the device was made
double ns_per_tick() {
    const uint64_t dt = __builtin_ia32_rdtsc() - tsc_device;
    const int64_t dn = hos_now_ns() - t_device;
    return dt && dn > 0 ? (double)dn / (double)dt : 0.0;
}
void draw_totals(int64_t* drawn, int64_t* waiting) {
    int64_t d = 0, w = 0;
    for (const TStats* t = tstats_all.load(std::memory_order_acquire); t; t = t->next)
        for (int k = 0; k < GPU_LIST_KINDS; k++)
            d += t->by_kind[k][R_DRAWN].load(std::memory_order_relaxed),
                w += t->by_kind[k][R_NOT_PARSED].load(std::memory_order_relaxed) + t->by_kind[k][R_TRANSLATING].load(std::memory_order_relaxed);
    *drawn = d, *waiting = w;
}
void draw_log(double frames) {
    static char out[8192];
    const size_t cap = sizeof out;
    // (the draws drawn since the last line)
    static int64_t drawn_before;
    int64_t drawn = 0, waiting = 0;
    draw_totals(&drawn, &waiting);
    const double drawn_a_frame = drawn >= drawn_before ? (double)(drawn - drawn_before) / frames : 0.0;
    drawn_before = drawn;
    int k = std::snprintf(out, cap, "draws a frame: %.1f drawn (%.3f ms in the draw path, all threads; %.1f bank copies, %.1f address tables, %.1f "
                          "deferred words copied at submits in %.1f lists, %lld arena chunks, %lld storage buffers not bound)",
                          drawn_a_frame, take(&TStats::ns, T_NS) * ns_per_tick() / 1e6 / frames, take(&TStats::banks, T_BANKS) / frames, take(&TStats::tables, T_TABLES) / frames,
                          st_fixups.exchange(0) / frames, st_fixup_lists.exchange(0) / frames, (long long)st_chunks.load(),
                          (long long)st_ssbo_unbound.load());
    if (deferred_check)
        logf("direct: deferredcheck: %.1f deferred words copied a frame, %.2f changed between bind and submit, %.2f changed since the "
             "last submit that read the same word", st_def_words.exchange(0) / frames, st_def_bind.exchange(0) / frames, st_def_frame.exchange(0) / frames);
    logf("direct: %s; inline uniform updates %.1f a frame, buffer copies with them %.1f (%.1f KB), guest reads for their rest %.1f",
         out, st_ub_updates.take(0) / frames, take(&TStats::ub_copies, T_UB_COPIES) / frames,
         take(&TStats::ub_bytes, T_UB_BYTES) / 1024.0 / frames, take(&TStats::ub_reads, T_UB_READS) / frames);
    static const bool log_draw = dbg_log(SET_DBG_LOGDRAW), log_mesh = dbg_log(SET_DBG_LOGMESH);
    if (log_draw) {
        logf("direct: uniform buffers a program may read past their bound range: %.1f a frame (of the address tables made)",
             take(&TStats::past_range, T_PAST) / frames);
    }
    if (log_mesh) {
        logf("direct: direct mesh draws from a first workgroup past 0: %.2f a frame; draws reading a storage buffer slot nothing bound in "
             "their list: %.2f mesh, %.2f others a frame", take(&TStats::mesh_first, T_MESH_FIRST) / frames,
             take(&TStats::unbound_mesh, T_UNBOUND_MESH) / frames, take(&TStats::unbound_draws, T_UNBOUND) / frames);
    }
    if (log_draw) {
        static const char* const kinds[GPU_LIST_KINDS] = {"unclassified", "load", "job", "layer", "gate", "compute", "head", "immediate"};
        for (int kind = 0; kind < GPU_LIST_KINDS; kind++) {
            k = std::snprintf(out, cap, "draws a frame in %s lists:", kinds[kind]);
            bool any = false;
            for (int r = 0; r < R_COUNT; r++) {
                const int64_t n = take_kind(kind, r);
                if (!n) continue;
                k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "%s %s %.2f", any ? "," : "", kReasons[r], n / frames);
                any = true;
            }
            if (const int64_t g = st_gated.take(kind))
                k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, "; of the drawn under a render condition (on the GPU) %.2f", g / frames), any = true;
            if (any) logf("direct: %s", out);
        }
        k = std::snprintf(out, cap, "draws a frame that step A cannot draw, by the variant's reason:");
        for (StepA& s : step_a) {
            const char* why = s.why.load();
            if (!why) break;
            for (int kind = 0; kind < GPU_LIST_KINDS; kind++)
                if (const int64_t n = s.n[kind].exchange(0)) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " [%s] %s %.2f;", why, kinds[kind], n / frames);
        }
        logf("direct: %s", out);
        for (Site& s : sites) {
            const uint64_t lr = s.lr.load();
            if (!lr) break;
            k = std::snprintf(out, cap, "draws a frame in the lists begun from %#llx:", (unsigned long long)lr);
            for (int r = 0; r < R_COUNT; r++)
                if (const int64_t n = s.n[r].exchange(0)) k += std::snprintf(out + k, k < (int)cap ? cap - k : 0, " %s %.2f,", kReasons[r], n / frames);
            logf("direct: %s", out);
        }
    }
    shader_stats(out, cap, frames);
    logf("direct: %s", out);
    if (log_mesh) {
        shader_task_mesh_log(frames);
        task_stats(out, cap, frames);
        logf("direct: %s", out);
    }
    pool_stats(out, cap);
    logf("direct: %s", out);
    if (log_draw) {
        state_stats(out, cap, frames);
        logf("direct: %s", out);
    }
}

// ---- what the dispatches share with the draws (vk_compute.cpp) ----
bool draw_arena(CmdSlot* slot, uint32_t bytes, uint8_t*& map, VkDeviceAddress& addr) { return arena_alloc(slot, bytes, map, addr); }
bool draw_arena_buffer(CmdSlot* slot, uint32_t bytes, uint8_t*& map, VkDeviceAddress& addr, VkBuffer& buf, VkDeviceSize& off) {
    return arena_alloc(slot, bytes, map, addr, &buf, &off);
}
VkDeviceAddress draw_window_table() { return window_table_address; }
VkDeviceAddress draw_zero_address() { return zero_address; }
/// (debug.meshlog) at the present after that frame: the GPU idle, its indirect mesh records as the GPU left them
void draw_meshlog_after() {
    if (meshlog_at() < 0 || (int64_t)present_count() != meshlog_at() + 1) return;
    std::vector<std::pair<uint64_t, uint64_t>> recs;
    {
        std::lock_guard lk(meshlog_mu);
        recs.swap(meshlog_gpu);
    }
    if (recs.empty()) return;
    vkDeviceWaitIdle(dev.device);
    int drawing = 0;
    for (const auto& [r, serial] : recs) {
        uint32_t w[4]{};
        nvn_gpu_read(r, w, sizeof w);
        drawing += w[0] && w[1] && w[2];
        logf("direct: meshlog after the GPU: record %#llx (program serial %llu): %u %u %#x %u", (unsigned long long)r, (unsigned long long)serial,
             w[0], w[1], w[2], w[3]);
    }
    logf("direct: meshlog after the GPU: %d of %zu indirect mesh records draw something", drawing, recs.size());
}

}  // namespace hsd
