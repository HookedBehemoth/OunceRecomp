// Programs to shader objects (vk_shader.h). What a draw provides (docs/direct/shader-contract.md): uniform buffers are
// read through device addresses (an address table in the frame arena, each stage's part's address pushed), storage
// buffers by address; textures, images and samplers are the pools' set's entries (vk_pool.h), written at registration
// and indexed by the handle the shader reads; a stage is translated from its code alone (no draw state reaches Env), so
// it can be translated before its first draw. The caches beside the executable (docs/direct/shader-contract.md, "The
// caches"):
// - ounce_renderer_programs.bin: translated variants by code pair (vk_cache_file.h; their interface, constants and driver
//   binaries' keys, no SPIR-V: a variant whose binaries the driver lacks is translated again). Stamped by the translation's code only
//   (OUNCE_RENDERER_SHADER_STAMP, libs/src/vk/meson/shader_stamp.py: the translator, the compiler and flags that build it,
//   and the regions marked "stamp graphics" and "stamp shared" here, vk_spv_late.*, vk_state.h), the record format
//   (kDiskFormat), the device's answers and the switches that change the translation; a file of another stamp is made
//   again. Edits outside the marked regions keep it.
// - ounce_renderer_shader_objects.bin: driver binaries by create info, under the driver's binary UUID and version (sobin).
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "vk_memlog.h"
#include "vk_check.h"
#include "host/host_Log.h"
#include "os.h"
#include "vk_spv_late.h"
#include "shader_recompiler/backend/bindings.h"
#include "shader_recompiler/backend/spirv/emit_spirv.h"
#include "shader_recompiler/backend/spirv/mma_layout.h"
#include "shader_recompiler/environment.h"
#include "shader_recompiler/exception.h"
#include "shader_recompiler/frontend/ampere/control_flow.h"
#include "shader_recompiler/frontend/ampere/program_capture.h"
#include "shader_recompiler/frontend/ampere/translate_program.h"
#include "shader_recompiler/frontend/ir/program.h"
#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/ir_opt/value_probe.h"
#include "shader_recompiler/ir_opt/oot_visual_workaround.h"
#include "shader_recompiler/ir_opt/passes.h"
#include "shader_recompiler/object_pool.h"
#include "common/settings.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/program_header.h"
#include "shader_recompiler/runtime_info.h"

#include "vk_pool.h"
#include "vk_image.h"
#include "vk_compute.h"
#include "vk/vk_Device.h"
#include "vk_dlist.h"
#include "vk_shader.h"
#include "vk_state.h"
#include "vk_shader_parts.h"
#include "vk_work.h"
#include "vk_cache_file.h"
#include "vk_address_map.h"

#ifndef OUNCE_RENDERER_SHADER_STAMP
#define OUNCE_RENDERER_SHADER_STAMP 0ull
#endif

namespace vk {
static_assert(kMeshFirstPush == Shader::Backend::SPIRV::MESH_FIRST_PUSH_OFFSET, "the mesh draw's first: Eden's push offset");
static_assert(kPoolsEndPush == Shader::Backend::SPIRV::POOLS_END_PUSH_OFFSET, "the pools' end: Eden's push offset");
double seconds_since_device();   // (vk_draw.cpp)

namespace {
bool is_depth_minus_w() { return vk::GetDepthMode() == nn::gfx::DepthMode::NearIsMinusW; }

using clk = std::chrono::steady_clock;
constexpr uint32_t kControlMagic = 0x98761234;
constexpr uint32_t kControlSize = 0xd8;
constexpr uint32_t kAmpereHeader = 128;

uint64_t hash_bytes(const void* p, size_t n, uint64_t h = 0xcbf29ce484222325ull) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}

std::string hex16(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", (unsigned long long)v);
    return b;
}

// <stamp graphics>
// ---- a stage's code (graphics stages) ----
struct Code {
    int stage = -1;   // (NVN stage)
    uint64_t key = 0;
    std::vector<u128> code;   // (the native instructions, up to the program's end)
    std::vector<uint8_t> c1;
    bool header_only = false;
    uint8_t sph[sizeof(Shader::ProgramHeader)]{};
    bool ok = false;
    // (NVN2's task (6) and mesh (7) stages: control section +0x58 threads 15:0, payload bytes 31:16; +0x60 max primitives
    // 15:0, max vertices 31:16; +0x5f the output topology, 1 points, 3 triangles (vk_shader.cpp parse_code))
    uint32_t mesh_threads = 0, payload_bytes = 0, max_vertices = 0, max_primitives = 0, topology = 0;
};
void mesh_fields(const uint8_t* ctl, Code& c) {
    if (c.stage != 6 && c.stage != 7) return;
    uint32_t w58, w60;
    std::memcpy(&w58, ctl + 0x58, 4), std::memcpy(&w60, ctl + 0x60, 4);
    c.mesh_threads = w58 & 0xFFFF, c.payload_bytes = w58 >> 16;
    c.max_primitives = w60 & 0xFFFF, c.max_vertices = w60 >> 16;
    c.topology = ctl[0x5f];
}
bool control_end(const uint8_t* ctl, uint32_t* end_out) {
    uint32_t magic, len, c1o, end;
    uint16_t st;
    std::memcpy(&magic, ctl, 4), std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&end, ctl + 0x44, 4);
    std::memcpy(&st, ctl + 0x56, 2);
    if (magic != kControlMagic || !len || end > (16u << 20) || c1o > end || len > end || st > 7) return false;
    return *end_out = end, true;
}
/// The stage's package read: its control section (CPU pointer) and code area (NVN GPU address)
bool read_package(const nn::gfx::ShaderStageCode& sd, uint8_t ctl[kControlSize], std::vector<uint8_t>& area) {
    uint32_t end = 0;
    if (!sd.pControl || !sd.codeAddress) return false;
    std::memcpy(ctl, sd.pControl, kControlSize);
    if (!control_end(ctl, &end)) return false;
    area.resize(end);
    return vk::ReadMemory(sd.codeAddress, area.data(), end);
}
/// The stage's key, NVN stage and header (what a draw's key needs), without lowering it
bool scan_code(const nn::gfx::ShaderStageCode& sd, Code& c) {
    uint8_t ctl[kControlSize];
    std::vector<uint8_t> area;
    if (!read_package(sd, ctl, area)) return false;
    uint32_t len;
    uint16_t st;
    std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&st, ctl + 0x56, 2);
    c.key = hash_bytes(area.data(), area.size(), hash_bytes(ctl, kControlSize));
    c.stage = st;
    if (st != 5) std::memcpy(c.sph, area.data(), std::min<size_t>(sizeof c.sph, area.size()));
    c.header_only = st != 5 && len <= kAmpereHeader + 16;
    mesh_fields(ctl, c);
    return true;
}
/// The stage's native instructions up to the program's end, as the translator reads them, from its control section
/// and code area
bool parse_bytes(const uint8_t* ctl, const std::vector<uint8_t>& area, Code& c) {
    uint32_t len, c1o;
    uint16_t st;
    std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&st, ctl + 0x56, 2);
    c.key = hash_bytes(area.data(), area.size(), hash_bytes(ctl, kControlSize));
    c.stage = st;
    mesh_fields(ctl, c);
    const bool graphics = st != 5;
    const uint32_t hdr = graphics ? kAmpereHeader : 0;
    if (graphics) std::memcpy(c.sph, area.data(), std::min<size_t>(sizeof c.sph, area.size()));
    if (graphics && len <= hdr + 16) return c.header_only = true, c.ok = true;
    using Shader::Ampere::Instruction;
    Shader::Ampere::ProgramCaptureState capture;
    for (uint32_t i = 0; hdr + (i + 1) * sizeof(Instruction) <= len; i++) {
        Instruction insn;
        std::memcpy(&insn, area.data() + hdr + i * sizeof(Instruction), sizeof insn);
        c.code.push_back({uint64_t(insn.words[0]) | uint64_t(insn.words[1]) << 32, uint64_t(insn.words[2]) | uint64_t(insn.words[3]) << 32});
        const auto r = capture.Observe(insn, i);
        if (r == Shader::Ampere::ProgramCaptureState::Result::InvalidTarget) {
            static std::atomic<int> told{0};
            if (told++ < 40) logf("direct: program stage %016llx (NVN stage %u): a branch target outside the program at +%#x", (unsigned long long)c.key, st, i * 16);
            return false;
        }
        if (r == Shader::Ampere::ProgramCaptureState::Result::Complete) break;
    }
    c.c1.assign(area.begin() + c1o, area.end());
    return c.ok = true;
}
bool parse_code(const nn::gfx::ShaderStageCode& sd, Code& c) {
    uint8_t ctl[kControlSize];
    std::vector<uint8_t> area;
    return read_package(sd, ctl, area) && parse_bytes(ctl, area, c);
}
const Shader::ProgramHeader& header_of(const uint8_t* sph) { return *reinterpret_cast<const Shader::ProgramHeader*>(sph); }

// </stamp graphics>
// <stamp shared>
// ---- the bound textures' answers (vk_shader.cpp texture_answer, canonical_answer) ----
uint8_t live_answer(uint32_t handle) {
    const uint8_t a = pool_answer(handle & 0xFFFFF);
    return a == 0xFF ? (uint8_t)Shader::TextureType::Color2D : a;   // (not registered)
}
uint8_t canonical(uint8_t type, bool dim_fixed, uint8_t desc_type, bool depth_float) {
    const uint8_t dim = type & 0x7f;
    if (dim_fixed && dim != (uint8_t)Shader::TextureType::Color2DRect && dim != (uint8_t)Shader::TextureType::Buffer)
        type = (uint8_t)((type & 0x80) | desc_type);
    if (depth_float) return type & 0x7f;
    return type;
}

// </stamp shared>
// <stamp graphics>
// ---- the translator's questions (vk_shader.cpp Env), answered from the stage's code alone ----
// No draw state reaches a translation: a driver bank's word reads 0, so a texture's type is its instruction's (Color2D where
// the instruction has none, a size query's) and no texture is an integer one. The draw checks the bound textures against
// that (shader_pick, check_textures): one that contradicts it is an error
class Env final : public Shader::Environment {
public:
    Env(const Code& c, Shader::Stage st) : nvn{c} {
        stage = st;
        start_address = 0;
        std::memcpy(&sph, nvn.sph, sizeof sph);
        local_memory = static_cast<uint32_t>(sph.LocalMemorySize()) + sph.common3.shader_local_memory_crs_size;
        is_proprietary_driver = true;
    }
    /// (a passthrough geometry stage) the attributes it passes on: those the vertex stage before it stores
    void pass_through(const Shader::VaryingState& vertex_stores) {
        gp_passthrough_mask.fill(0);
        for (size_t i = 0; i < gp_passthrough_mask.size() * 32; i++)
            if (!vertex_stores.mask[i]) gp_passthrough_mask[i / 32] |= 1u << (i % 32);
    }
    u64 ReadInstruction(u32 address) override { throw Shader::LogicError("a 64-bit instruction read at {:#x}", address); }
    u128 ReadInstruction128(u32 address) override {
        if (address % 16 || address / 16 >= nvn.code.size()) throw Shader::RuntimeError("instruction read past the program at {:#x}", address);
        return nvn.code[address / 16];
    }
    u32 ReadCbufValue(u32 index, u32 offset) override {
        if (index == 1) {
            uint32_t v = 0;
            if ((size_t)offset + 4 <= nvn.c1.size()) std::memcpy(&v, nvn.c1.data() + offset, 4);
            return v;
        }
        if (index >= 3) game_words++;   // (a driver bank's or a game buffer's word: not the stage's own, read 0)
        return 0;
    }
    Shader::TextureType ReadTextureType(u32) override { return Shader::TextureType::Color2D; }
    Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override { return Shader::TexturePixelFormat{}; }
    bool IsTexturePixelFormatInteger(u32) override { return false; }
    u32 ReadViewportTransformState() override { return 1; }
    u32 TextureBoundBuffer() const override { return 2; }
    u32 LocalMemorySize() const override { return local_memory; }
    u32 SharedMemorySize() const override { return 0; }
    std::array<u32, 3> WorkgroupSize() const override { return {1, 1, 1}; }
    bool HasHLEMacroState() const override { return stage == Shader::Stage::VertexA || stage == Shader::Stage::VertexB; }
    bool HasNativeInstructions() const override { return true; }
    bool IsNativeProgram() const override { return true; }
    bool IsCbufStorageBufferPointer(u32 index, u32 offset) override {
        // (step B: from the program alone. A word of the driver bank's storage buffer table is a storage buffer's
        // address whatever is bound there; any other is not taken for one: its accesses stay global memory, which is read by
        // address all the same (every stage by address))
        static constexpr uint32_t kSsboTable[8] = {0x110, 0x510, 0x410, 0x210, 0x310, 0, 0x670, 0x770};
        const uint32_t base = nvn.stage >= 0 && nvn.stage < 8 ? kSsboTable[nvn.stage] : 0;
        return index == 0 && base && offset >= base && offset < base + 16 * 16 && (offset - base) % 16 == 0;
    }
    std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32 bank, u32 offset) override {
        if (bank != 0 || !HasHLEMacroState()) return std::nullopt;
        switch (offset) {
        case 0x640: return Shader::ReplaceConstant::BaseVertex;
        case 0x644: return Shader::ReplaceConstant::BaseInstance;
        case 0x648: return Shader::ReplaceConstant::DrawID;
        default: return std::nullopt;
        }
    }
    void Dump(u64, u64) override {}
    /// a mesh program's SET_MESH_SHADER_A / B and SET_MESH_INIT_SHADER, and the header-only stage whose output map lists
    /// its per-primitive outputs (vk_shader.cpp Env::set_mesh)
    void set_mesh(const std::array<u32, 3>& registers, const uint8_t* primitive_sph) {
        mesh_registers = registers;
        if (primitive_sph) std::memcpy(&mesh_primitive_header, primitive_sph, sizeof mesh_primitive_header);
    }
    int game_words = 0;   // (words of game buffers the translator asked for: answered 0)

private:
    const Code& nvn;
    uint32_t local_memory = 0;
};

// </stamp graphics>
// <stamp shared>
// ---- the profile (vk_shader.cpp make_profile with RX_VK_DESC_HEAP_BDA=2 on layer 0) ----
Shader::Profile make_profile() {
    {   // (the translation's per-GPU settings: in the stamp)
        using namespace Shader::Backend::SPIRV;
        frag_nan_guard = true;
        position_invariant = dev.props.vendorID != 0x10DE;
    }
    Shader::Profile p{};
    p.supported_spirv = 0x00010600;
    p.unified_descriptor_binding = true;
    p.support_descriptor_aliasing = true;
    p.support_int8 = p.support_int16 = p.support_int64 = true;
    p.support_uniform_and_storage_buffer_8bit = p.support_storage_buffer_8bit = true;
    p.support_uniform_and_storage_buffer_16bit = p.support_storage_buffer_16bit = true;
    p.support_vertex_instance_id = false;
    p.support_float_controls = true;
    p.support_separate_denorm_behavior = p.support_separate_rounding_mode = true;
    p.support_fp32_denorm_preserve = p.support_fp32_denorm_flush = true;
    p.support_fp16_signed_zero_nan_preserve = p.support_fp32_signed_zero_nan_preserve = true;
    p.support_vote = true;
    p.supported_subgroup_stages = VK_SHADER_STAGE_ALL;
    p.support_viewport_index_layer_non_geometry = true;
    p.support_typeless_image_loads = true;
    p.support_demote_to_helper_invocation = true;
    p.support_int64_atomics = true;
    p.support_derivative_control = true;
    p.support_native_ndc = false;
    p.support_scaled_attributes = false;
    p.support_multi_viewport = true;
    p.support_sampled_image_array_nonuniform_indexing = true;
    p.warp_size_potentially_larger_than_guest = caps.subgroup_size > 32 && (caps.sg32_stages & VK_SHADER_STAGE_ALL_GRAPHICS) != VK_SHADER_STAGE_ALL_GRAPHICS;
    p.lower_left_origin_mode = false;
    p.need_declared_frag_colors = false;
    p.max_subgroup_size = p.warp_size_potentially_larger_than_guest ? caps.subgroup_max : 32;
    p.support_maximal_reconvergence = true;
    p.has_broken_spirv_fragment_shuffle = caps.driver_id == VK_DRIVER_ID_AMD_PROPRIETARY;
    p.min_ssbo_alignment = dev.props.limits.minStorageBufferOffsetAlignment;
    p.ssbo_bda = true;
    p.ssbo_bda_wide = true;
    p.pool_handles = true;   // (step B: the shader reads every handle and indexes the pools with it)
    return p;
}
const Shader::Profile& profile() {
    static const Shader::Profile p = make_profile();
    return p;
}
const Shader::Profile& profile_graphics(VkShaderStageFlags stage) {
    static const Shader::Profile pinned = [] {
        Shader::Profile q = profile();
        q.warp_size_potentially_larger_than_guest = false, q.max_subgroup_size = 32;
        return q;
    }();
    return (caps.sg32_stages & stage) ? pinned : profile();
}
Shader::HostTranslateInfo host_info() {
    Shader::HostTranslateInfo h{};
    h.support_float64 = true;
    h.support_float16 = true;
    h.support_int64 = true;
    h.needs_demote_reorder = false;
    h.support_snorm_render_buffer = true;
    h.support_viewport_index_layer = true;
    h.min_ssbo_alignment = dev.props.limits.minStorageBufferOffsetAlignment;
    h.support_geometry_shader_passthrough = false;
    h.support_conditional_barrier = true;
    h.pool_handles = true;
    return h;
}

// </stamp shared>
// <stamp graphics>
struct Translation {
    Shader::ObjectPool<Shader::IR::Inst> insts;
    Shader::ObjectPool<Shader::IR::Block> blocks;
    Shader::ObjectPool<Shader::Flow::Block> flow_blocks;
    Shader::IR::Program program;
};
std::unique_ptr<Translation> translate(Env& env, bool one_exit = false) {
    auto t = std::make_unique<Translation>();
    // (a mesh program gets one exit: its counts are set there)
    Shader::Ampere::Flow::CFG cfg{env, t->flow_blocks, one_exit};
    t->program = Shader::Ampere::TranslateProgram(t->insts, t->blocks, env, cfg, host_info());
    return t;
}

/// A vertex and fragment program's key: its codes, the colour types the fragment stage writes, and the attribute numeric
/// classes (Float/SignedInt/UnsignedInt/SignedScaled/UnsignedScaled) the vertex stage reads
uint64_t graphics_key(uint64_t vs_key, const uint8_t* vs_sph, uint64_t fs_key, const uint8_t* fs_sph,
                      const uint8_t color_types[8], const uint8_t attr_types[16]) {
    uint64_t key = vs_key ^ (fs_sph ? fs_key * 31 : 0);
    uint8_t written[8];
    for (int i = 0; i < 8; i++) written[i] = fs_sph && header_of(fs_sph).ps.HasOutputComponents(i) ? color_types[i] : 0;
    key = hash_bytes(written, 8, key);
    uint8_t attrs[16];
    for (int i = 0; i < 16; i++) {
        const bool read = vs_sph && (((header_of(vs_sph).vtg.imap_generic_vector[i >> 1] >> ((i & 1) * 4)) & 0xF) != 0);
        attrs[i] = read ? attr_types[i] : 0;
    }
    return hash_bytes(attrs, 16, key);
}
/// A mesh-only program's key (vk_shader.cpp mesh_key with no task stage): its code, the header-only stage's, the colour
/// types the fragment stage writes
uint64_t mesh_key(uint64_t mesh_code, uint64_t fs_key, const uint8_t* fs_sph, const uint8_t* prim_sph, const uint8_t color_types[8]) {
    uint64_t key = hash_bytes("mesh", 4, mesh_code);
    if (fs_sph) key = key * 1099511628211ull ^ fs_key;
    if (prim_sph) key = hash_bytes(prim_sph, sizeof(Shader::ProgramHeader), key);
    uint8_t written[8];
    for (int i = 0; i < 8; i++) written[i] = fs_sph && header_of(fs_sph).ps.HasOutputComponents(i) ? color_types[i] : 0;
    return hash_bytes(written, 8, key);
}
/// SET_MESH_SHADER_A / B and SET_MESH_INIT_SHADER of a mesh program (vk_shader.cpp mesh_registers_of; with its task
/// stage's threads and payload lines when it has one)
std::array<u32, 3> mesh_registers_of(const Code& mesh, const Code* task = nullptr) {
    const uint32_t topology = mesh.topology == 3 ? 4 : mesh.topology == 1 ? 0 : mesh.topology;
    const uint32_t most = std::max(mesh.max_vertices, mesh.max_primitives);
    const uint32_t lines = task ? (task->payload_bytes + 127) / 128 : 0;
    return {(topology & 0xF) | (std::min(most, 0x100u) << 4) | (std::min(most, 0x100u) << 13), std::min(mesh.mesh_threads, 0x3Fu) << 20,
            (task ? std::min(task->mesh_threads, 0x3Fu) : 0u) | (std::min(lines, 0x1FFu) << 12) | (std::min(lines, 0x1FFu) << 22)};
}
/// A task+mesh program's key: the mesh-only key salted with its task stage's code
uint64_t task_mesh_key(uint64_t task_code, uint64_t mesh_code, uint64_t fs_key, const uint8_t* fs_sph, const uint8_t* prim_sph,
                       const uint8_t color_types[8]) {
    return hash_bytes("task", 4, mesh_key(mesh_code, fs_key, fs_sph, prim_sph, color_types) ^ task_code * 0x9E3779B97F4A7C15ull);
}

// ---- variants ----
struct VStage {
    int nvn_stage = 0;
    VkShaderStageFlagBits vk_stage = VK_SHADER_STAGE_VERTEX_BIT;
    Shader::Info info;
    std::vector<uint8_t> c1;
    std::vector<uint32_t> spirv;
    uint32_t threads = 0, payload_words = 0;   // (a task stage's threads and payload words, which the draw's task header needs)
    uint64_t object = 0;   // (its shader object's key in the driver binaries; the SPIR-V is dropped once the object is made)
};
struct Variant {
    DrawProg d;
    std::vector<VStage> stages;
    bool no_binary = false;   // (finish: a kept variant whose binaries the driver does not have)
    Variant* next = nullptr;
};
// </stamp graphics>
/// The variant's SPIR-V let go once its shader objects are made (their binaries are kept)
void drop_spirv(Variant& v) {
    for (VStage& st : v.stages) std::vector<uint32_t>().swap(st.spirv);
}
void count_code(const Variant& v, int sign = 1) {
    int64_t b = sizeof(Variant);
    for (const VStage& st : v.stages) b += (int64_t)(sizeof(VStage) + st.spirv.capacity() * 4 + st.c1.capacity());
    mem_account_main(MO_M_SHADERS, sign * b);
}
struct StageScan {
    uint64_t key = 0;
    uint8_t sph[sizeof(Shader::ProgramHeader)]{};
};
/// The variants of one pair of stage codes, shared by every program slot with that code (the game sets the same code in
/// thousands of program objects: 12,528 set in Kokiri for 149 variants drawn). Freed with the last program of the code: the game
/// releases a program when no draw of it is left, and lists and jobs hold those they name
struct Family {
    std::atomic<Variant*> variants{nullptr};
    std::atomic<bool> loaded{false};   // (its variants kept in the cache file are made)
    std::mutex mu;   // (pending, waiting, and loaded's change)
    std::unordered_map<uint64_t, work::TicketRef> pending;   // (translations queued or running, by key)
    std::unordered_set<uint64_t> failed;    // (translations that failed)
    std::vector<ProgramRef> waiting;  // (other programs of the code, made drawable when its kept variants are)
    uint64_t pair = 0;                // (its key in families)
    int32_t slots = 0;                // (families_mu: the programs of the code)
};
std::mutex families_mu;
std::unordered_map<uint64_t, Family*> families;   // (by pair_key of the stages' code keys)
std::atomic<int64_t> st_families{0};

/// A program with a task stage, its draws counted by its stages' code
struct TaskMesh {
    std::atomic<uint64_t> id{0};
    uint64_t task = 0, mesh = 0, fs = 0;
    std::atomic<int64_t> direct{0}, indirect{0}, programs{0};
    int64_t seen[2]{};
};
TaskMesh task_mesh[512];
std::atomic<int64_t> st_task_mesh_full{0};
TaskMesh* task_mesh_of(uint64_t task, uint64_t mesh, uint64_t fs) {
    const uint64_t k = task ^ mesh * 31 ^ fs * 961;
    for (TaskMesh& t : task_mesh) {
        uint64_t have = t.id.load(std::memory_order_acquire);
        if (!have) {
            static std::mutex mu;
            std::lock_guard lk(mu);
            have = t.id.load(std::memory_order_acquire);
            if (!have) {
                t.task = task, t.mesh = mesh, t.fs = fs;
                t.id.store(k, std::memory_order_release);
                have = k;
            }
        }
        if (have == k) return &t;
    }
    st_task_mesh_full.fetch_add(1, std::memory_order_relaxed);
    return nullptr;
}

}  // namespace
struct GraphicsSlot {
    const vk::Program* prog;   // (whose slot it is)
    // (0 being read, 1 a vertex (+ fragment) or mesh-only (+ fragment) program, 2 not one, 3 its code not readable, 4 a task
    // stage (not drawn))
    std::atomic<int> state{0};
    StageScan vs, fs, prim, gs;   // (vs is the mesh stage's of a mesh program; prim its header-only stage)
    bool has_fs = false, mesh = false, has_prim = false;
    bool has_gs = false;        // (a vertex program with a geometry stage between its vertex and fragment stages)
    bool task = false;          // (a task+mesh program, its task stage run as a compute step; vs is its mesh stage)
    uint64_t task_key = 0;      // (its task stage's code key)
    const char* why = "";
    Family* fam = nullptr;   // (set before state 1)
    std::vector<std::array<uint8_t, 16>> wanted;   // (wanted_mu: the attribute types it is prepared for once it is drawable)
    TaskMesh* tm = nullptr;  // (state 4)
    work::TicketRef scan;    // (its reading, queued at P1 when the game set it: bumped when a draw needs it first)
    uint64_t keys[6]{};      // (logs: each stage's code key and NVN stage, set before the state)
    int16_t stages[6]{-1, -1, -1, -1, -1, -1};
};
namespace {
using Slot = GraphicsSlot;

std::mutex slots_mu;   // (a slot made)
std::mutex wanted_mu;  // (a slot's wanted, and its state 1)
std::atomic<double> last_miss_s{0};
std::atomic<int64_t> st_object_ns{0}, st_disk_ns{0}, st_ubos_max{0}, st_ubos_sum{0}, st_ubos_variants{0}, st_game_words{0}, st_multi_inputs{0}, st_contradicted{0}, st_slots{0}, st_gone{0}, st_translated{0}, st_failed{0}, st_from_disk{0}, st_objects_made{0}, st_late_stages{0}, st_late_changed{0}, st_late_moved{0}, st_late_ns{0},
    st_object_failed{0}, st_translate_ns{0}, st_queued{0}, st_misses{0}, st_scan_failed{0}, st_bumped{0}, st_read_here{0},
    st_waits{0}, st_wait_ns{0}, st_wait_max_ns{0};   // (draws that waited for their variant)

// ---- the program cache file (ounce_renderer_programs.bin, vk_cache_file.h): a record by pair (pair_key_of), each a
// variant's key and stages: their interface (Info), c1 and the key of each shader object's driver binary. No SPIR-V: a
// variant whose binaries the driver no longer has (another driver) is translated again from its code ----
constexpr uint64_t kDiskMagic = 0x3250445348ull;   // ('HSDP2')
constexpr uint64_t kDiskFormat = 6;                 // (the record's layout below, and which variants a precompile keeps: a change to either changes this)
CacheFile disk;

uint64_t pair_key(uint64_t vs, uint64_t fs) { return vs ^ fs * 31; }
/// a slot's family and cache key: a mesh program's code key salted so it never meets a vertex program's
uint64_t pair_key_of(bool mesh, uint64_t first, uint64_t fs) { return pair_key(mesh ? hash_bytes("mesh", 4, first) : first, fs); }

void put_bytes(std::vector<uint8_t>& o, const void* d, size_t n) { o.insert(o.end(), (const uint8_t*)d, (const uint8_t*)d + n); }
template <class T> void put(std::vector<uint8_t>& o, const T& v) { put_bytes(o, &v, sizeof v); }
template <class V> void put_list(std::vector<uint8_t>& o, const V& v) {
    put(o, (uint64_t)v.size());
    for (const auto& e : v) put(o, e);
}
struct Reader {
    const uint8_t* p;
    const uint8_t* end;
    bool bad = false;
    bool has(uint64_t n) {
        if (!bad && n > (uint64_t)(end - p)) bad = true;
        return !bad;
    }
    template <class T> T get() {
        alignas(T) uint8_t b[sizeof(T)]{};
        if (has(sizeof(T))) std::memcpy(b, p, sizeof(T)), p += sizeof(T);
        return *(T*)b;
    }
    uint64_t count(size_t elem) {
        const uint64_t n = get<uint64_t>();
        if (!bad && n > (uint64_t)(end - p) / (elem ? elem : 1)) bad = true;
        return bad ? 0 : n;
    }
    template <class V> void list(V& v) {
        const uint64_t n = count(sizeof(typename V::value_type));
        v.clear();
        v.reserve((size_t)n);
        for (uint64_t i = 0; i < n && !bad; i++) v.push_back(get<typename V::value_type>());
    }
};
void put_info(std::vector<uint8_t>& o, const Shader::Info& i) {
    put_bytes(o, &i, sizeof i);
    put_list(o, i.constant_buffer_descriptors);
    put_list(o, i.storage_buffers_descriptors);
    put_list(o, i.texture_buffer_descriptors);
    put_list(o, i.image_buffer_descriptors);
    put_list(o, i.texture_descriptors);
    put_list(o, i.image_descriptors);
    put(o, (uint64_t)i.legacy_stores_mapping.size());
    for (const auto& kv : i.legacy_stores_mapping) put(o, kv.first), put(o, kv.second);
    put(o, (uint64_t)i.handle_programs.size());
    for (const auto& h : i.handle_programs) put_list(o, h);
}
void get_info(Reader& r, Shader::Info& i) {
    if (!r.has(sizeof i)) return;
    alignas(Shader::Info) static thread_local uint8_t fresh[sizeof(Shader::Info)];
    std::memcpy(fresh, (const void*)&i, sizeof i);
    std::memcpy((void*)&i, r.p, sizeof i);
    r.p += sizeof i;
#define KEEP(m) std::memcpy((void*)&i.m, fresh + ((const uint8_t*)&i.m - (const uint8_t*)&i), sizeof i.m)
    KEEP(constant_buffer_descriptors);
    KEEP(storage_buffers_descriptors);
    KEEP(texture_buffer_descriptors);
    KEEP(image_buffer_descriptors);
    KEEP(texture_descriptors);
    KEEP(image_descriptors);
    KEEP(legacy_stores_mapping);
    KEEP(handle_programs);
#undef KEEP
    r.list(i.constant_buffer_descriptors);
    r.list(i.storage_buffers_descriptors);
    r.list(i.texture_buffer_descriptors);
    r.list(i.image_buffer_descriptors);
    r.list(i.texture_descriptors);
    r.list(i.image_descriptors);
    for (uint64_t n = r.count(2 * sizeof(Shader::IR::Attribute)); n && !r.bad; n--) {
        const auto k = r.get<Shader::IR::Attribute>();
        i.legacy_stores_mapping[k] = r.get<Shader::IR::Attribute>();
    }
    i.handle_programs.resize((size_t)r.count(sizeof(uint64_t)));
    for (auto& h : i.handle_programs) r.list(h);
    auto fit = [](const auto& list) {
        for (const auto& d : list)
            if (d.count > 4096) return false;
        return true;
    };
    if (!fit(i.constant_buffer_descriptors) || !fit(i.storage_buffers_descriptors) || !fit(i.texture_descriptors) ||
        !fit(i.image_descriptors) || !fit(i.texture_buffer_descriptors) || !fit(i.image_buffer_descriptors))
        r.bad = true;
}

// <stamp graphics>
/// A mesh stage's SPIR-V as the translator emitted it, through the register-pressure pass (vk_spv_late.h; docs/direct/spv-late.md)
void schedule_late(std::vector<uint32_t>& spirv) {
    const auto t0 = std::chrono::steady_clock::now();
    LateResult r;
    spv_schedule_late(spirv, &r);
    st_late_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count(), std::memory_order_relaxed);
    st_late_stages.fetch_add(1, std::memory_order_relaxed);
    st_late_changed.fetch_add(r.moved ? 1 : 0, std::memory_order_relaxed);
    st_late_moved.fetch_add(r.moved, std::memory_order_relaxed);
}

// </stamp graphics>

/// Which stages are pinned to 32 lanes (finish): a kept program names its objects, so a change of the rule needs another number
constexpr uint32_t kLaneRule = 3;

/// What translated code depends on besides the translator's source: the device's subgroup answers, the loop cap,
/// the compiler that built the translator, the record's in-memory layout
uint64_t device_stamp() {
    uint64_t h = 0xCBF29CE484222325ull;
    const auto add = [&h](const void* d, size_t n) { h = hash_bytes(d, n, h); };
    const uint32_t lanes[] = {profile().warp_size_potentially_larger_than_guest ? 1u : 0u, profile().max_subgroup_size,
                              profile().has_broken_spirv_fragment_shuffle ? 1u : 0u, (uint32_t)caps.sg32_stages,
                              (uint32_t)Settings::values.shader_loop_safety_count, kLaneRule};
    add(lanes, sizeof lanes);
    add(__VERSION__, sizeof __VERSION__);
    const uint32_t abi[] = {(uint32_t)sizeof(Shader::Info), (uint32_t)sizeof(std::vector<uint32_t>),
#if defined(_LIBCPP_VERSION)
                            1u, (uint32_t)_LIBCPP_VERSION
#else
                            3u, 0u
#endif
    };
    add(abi, sizeof abi);
    return h;
}

/// The program cache's stamp: the translation's code (OUNCE_RENDERER_SHADER_STAMP), the record format (kDiskFormat), the
/// device, and the switches that change the graphics translation
uint64_t disk_stamp() {
    uint64_t h = device_stamp();
    const auto add = [&h](const void* d, size_t n) { h = hash_bytes(d, n, h); };
    const uint64_t translator[2] = {OUNCE_RENDERER_SHADER_STAMP, kDiskFormat};
    add(translator, sizeof translator);
    const uint32_t depth = is_depth_minus_w();
    add(&depth, sizeof depth);
    using namespace Shader::Backend::SPIRV;
    const uint32_t flags = (position_invariant ? 1u : 0u) | (frag_nan_guard ? 2u : 0u) | 4u;
    add(&flags, sizeof flags);
    return h;
}

std::string exe_dir() {
    char b[OS_PATH_MAX];
    std::string p(b, (size_t)os_exe_path(b, sizeof b));
    return p.substr(0, p.find_last_of('/') + 1);
}

void disk_init() {
    static std::once_flag once;
    std::call_once(once, [] {
        const uint64_t h[2] = {kDiskMagic, disk_stamp()};
        disk.open(exe_dir() + "ounce_renderer_programs.bin", "program cache", h, sizeof h);
    });
}

/// The variant's record under its pair, unless one of its key is there (a variant translated again for a driver's binaries)
void disk_save(const Variant& v, uint64_t pair) {
    disk_init();
    if (!disk.on()) return;
    std::vector<uint8_t> o;
    for (const CacheFile::Rec& r : disk.find(pair))
        if (disk.read({r.at, std::min<uint64_t>(r.size, 8)}, o) && o.size() == 8 && !std::memcmp(o.data(), &v.d.key, 8)) return;
    o.clear();
    o.reserve(8 << 10);
    put(o, v.d.key);
    put(o, (uint64_t)v.stages.size());
    for (const VStage& st : v.stages) {
        put(o, st.nvn_stage);
        put(o, st.vk_stage);
        put(o, st.threads), put(o, st.payload_words);
        put(o, st.object);
        put_list(o, st.c1);
        put_info(o, st.info);
    }
    disk.append(pair, o.data(), o.size());
}

bool disk_read(const CacheFile::Rec& d, Variant& v) {
    std::vector<uint8_t> data;
    if (!disk.read(d, data)) return false;
    Reader r{data.data(), data.data() + data.size()};
    v.d.key = r.get<uint64_t>();
    const uint64_t n = r.count(1);
    if (r.bad || n == 0 || n > 3) return false;
    for (uint64_t k = 0; k < n && !r.bad; k++) {
        VStage& st = v.stages.emplace_back();
        st.nvn_stage = r.get<int>();
        st.vk_stage = r.get<VkShaderStageFlagBits>();
        st.threads = r.get<uint32_t>(), st.payload_words = r.get<uint32_t>();
        st.object = r.get<uint64_t>();
        r.list(st.c1);
        get_info(r, st.info);
    }
    return !r.bad;
}

// ---- c1: the programs' own constants, in device memory made at load ----
// A block is put once per distinct content: the draw variants of a program (other colour target types, other state) and
// programs that share their constants ask for the same bytes, and each had its own copy (312 MB of 4 MB chunks in 214 s of
// play). Blocks are keyed by their size and two independent 64-bit hashes of their bytes up to the last
// non-zero one (the rest is zero in the block either way).
std::mutex c1_mu;
struct C1Chunk {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* map = nullptr;
    VkDeviceAddress address = 0;
    uint64_t size = 0;
    std::map<uint64_t, uint64_t> free;   // (its gaps: offset, bytes)
};
std::map<VkDeviceAddress, C1Chunk> c1_chunks;
struct C1Key {
    uint64_t n, h1, h2;
    bool operator==(const C1Key& o) const { return n == o.n && h1 == o.h1 && h2 == o.h2; }
};
struct C1KeyHash {
    size_t operator()(const C1Key& k) const { return (size_t)(k.h1 ^ k.n * 0x9e3779b97f4a7c15ull); }
};
struct C1Block {
    VkDeviceAddress address = 0;
    int holders = 0;   // (variants)
};
std::unordered_map<C1Key, C1Block, C1KeyHash> c1_blocks;
std::unordered_map<VkDeviceAddress, C1Key> c1_keys;
std::atomic<int64_t> st_c1_asked{0}, st_c1_shared_bytes{0};
C1Key c1_key(const std::vector<uint8_t>& bytes, uint64_t n) {
    size_t len = bytes.size();
    while (len && !bytes[len - 1]) len--;
    uint64_t h1 = 0xcbf29ce484222325ull, h2 = 0x84222325cbf29ce4ull ^ len;   // (FNV-1a, and a multiply-xorshift mix)
    for (size_t i = 0; i < len; i++) {
        h1 = (h1 ^ bytes[i]) * 0x100000001b3ull;
        h2 = (h2 + bytes[i] + 1) * 0xff51afd7ed558ccdull;
        h2 ^= h2 >> 29;
    }
    return {n, h1, h2};
}
VkDeviceAddress c1_put(const std::vector<uint8_t>& bytes, uint32_t used) {
    const uint64_t n = (std::max<uint64_t>({bytes.size(), used, 16}) + 255) & ~255ull;
    const C1Key key = c1_key(bytes, n);
    std::lock_guard lk(c1_mu);
    st_c1_asked.fetch_add(1, std::memory_order_relaxed);
    if (auto it = c1_blocks.find(key); it != c1_blocks.end()) {
        st_c1_shared_bytes.fetch_add((int64_t)n, std::memory_order_relaxed);
        it->second.holders++;
        return it->second.address;
    }
    // (the smallest gap it fits)
    C1Chunk* chunk = nullptr;
    uint64_t at = 0, len = UINT64_MAX;
    for (auto& [address, c] : c1_chunks)
        for (const auto& [o, bytes_free] : c.free)
            if (bytes_free >= n && bytes_free < len) chunk = &c, at = o, len = bytes_free;
    if (!chunk) {
        C1Chunk c;
        c.size = len = std::max<uint64_t>(n, 4ull << 20);
        if (!mapped_buffer(c.size, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, c.buffer, c.memory, c.map, c.address, MO_CONST)) return 0;
        chunk = &c1_chunks.emplace(c.address, c).first->second;
    }
    chunk->free.erase(at);
    if (len > n) chunk->free[at + n] = len - n;
    std::memset(chunk->map + at, 0, n);
    std::memcpy(chunk->map + at, bytes.data(), bytes.size());
    const VkDeviceAddress a = chunk->address + at;
    c1_keys.emplace(a, key);
    c1_blocks.emplace(key, C1Block{a, 1});
    return a;
}
/// One holder less; with the last its room is free, and an empty chunk goes (nothing for 0)
void c1_give(VkDeviceAddress a) {
    if (!a) return;
    std::lock_guard lk(c1_mu);
    const auto k = c1_keys.find(a);
    if (k == c1_keys.end()) host::Fatal("a program's constants are given back that no key names");
    const C1Key key = k->second;
    const auto b = c1_blocks.find(key);
    if (--b->second.holders) return;
    c1_blocks.erase(b), c1_keys.erase(k);
    const auto c = std::prev(c1_chunks.upper_bound(a));
    auto& gaps = c->second.free;
    auto it = gaps.emplace(a - c->first, key.n).first;
    if (const auto n = std::next(it); n != gaps.end() && it->first + it->second == n->first) it->second += n->second, gaps.erase(n);
    if (it != gaps.begin())
        if (const auto p = std::prev(it); p->first + p->second == it->first) p->second += it->second, gaps.erase(it), it = p;
    if (it->second != c->second.size) return;
    mapped_buffer_free(c->second.buffer, c->second.memory, MO_CONST);
    c1_chunks.erase(c);
}

// ---- the shader objects' binaries, graphics and compute: ounce_renderer_shader_objects.bin (vk_cache_file.h) ----
// A vkCreateShadersEXT from SPIR-V is paid once per driver: each object made from SPIR-V has its binary
// (vkGetShaderBinaryDataEXT) appended, keyed by a hash of everything its create info carries (stage, next stage, flags, the
// subgroup size, the SPIR-V, the push range); a later make with the same key creates it from the binary. No build stamp
// is in it: a translation that changed comes out as other SPIR-V, another key. VK_EXT_shader_object ties a binary to
// shaderBinaryUUID and shaderBinaryVersion: the file's header holds them, and a file of another driver is made again. A
// binary the driver still refuses (VK_INCOMPATIBLE_SHADER_BINARY_EXT) is a cache miss: the program is translated again
// and compiled, counted.
namespace sobin {
constexpr uint32_t kMagic = 0x4f445348;   // "HSDO"
constexpr uint32_t kVersion = 3;   // (goes up with kDiskFormat when variants are dropped: their binaries go too)
std::once_flag once;
CacheFile file;
PFN_vkGetShaderBinaryDataEXT get_binary = nullptr;
std::atomic<int64_t> st_hits{0}, st_saved{0}, st_refused{0};

struct Header {
    uint32_t magic, version;
    uint8_t uuid[VK_UUID_SIZE];
    uint32_t binary_version, pad;
};
Header want() {
    VkPhysicalDeviceShaderObjectPropertiesEXT so{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_OBJECT_PROPERTIES_EXT};
    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    p2.pNext = &so;
    vkGetPhysicalDeviceProperties2(dev.physical, &p2);
    Header h{};
    h.magic = kMagic, h.version = kVersion, h.binary_version = so.shaderBinaryVersion;
    std::memcpy(h.uuid, so.shaderBinaryUUID, VK_UUID_SIZE);
    return h;
}
void init() {
    std::call_once(once, [] {
        get_binary = (PFN_vkGetShaderBinaryDataEXT)vkGetDeviceProcAddr(dev.device, "vkGetShaderBinaryDataEXT");
        if (!get_binary) return logf("direct: shader object binaries: no vkGetShaderBinaryDataEXT: none kept or saved");
        const Header h = want();
        file.open(exe_dir() + "ounce_renderer_shader_objects.bin", "shader object binaries", &h, sizeof h);
    });
}
uint64_t key_of(const VkShaderCreateInfoEXT& ci, bool size32) {
    // (the layout is the pools' set's, the same for every shader object: its push range's size stands for it)
    const uint32_t head[5] = {(uint32_t)ci.stage, (uint32_t)ci.nextStage, (uint32_t)ci.flags, size32 ? 32u : 0u,
                              ci.pPushConstantRanges ? ci.pPushConstantRanges->size : 0u};
    uint64_t k = hash_bytes(head, sizeof head);
    return hash_bytes(ci.pCode, ci.codeSize, k);
}
/// The binary kept for key, or empty
std::vector<uint8_t> find(uint64_t key) {
    init();
    std::vector<uint8_t> b;
    const std::vector<CacheFile::Rec> r = file.find(key);
    if (r.empty() || !file.read(r[0], b)) return {};
    return b;
}
bool has(uint64_t key) {
    init();
    return file.has(key);
}
void save(uint64_t key, VkShaderEXT obj) {
    init();
    if (!file.on() || file.has(key)) return;
    size_t n = 0;
    if (get_binary(dev.device, obj, &n, nullptr) != VK_SUCCESS || !n) return;
    std::vector<uint8_t> data(n);
    if (get_binary(dev.device, obj, &n, data.data()) != VK_SUCCESS) return;
    file.append(key, data.data(), n);
    st_saved.fetch_add(1, std::memory_order_relaxed);
}
/// The index written for what the file holds now (the precompile's end)
void index_now() { file.index_now(); }
}  // namespace sobin

// ---- the shader objects, graphics and compute: one for a key (sobin::key_of), whichever variants ask for it. The
// variants of a program often differ in one stage only ----
namespace objects {
struct Entry {
    VkShaderEXT object = VK_NULL_HANDLE;   // (null: the first to ask is making it)
    int holders = 1;
    int64_t bytes = 0;   // (its driver binary's, once counted)
};
std::mutex mu;
std::condition_variable made;
std::unordered_map<uint64_t, Entry> by_key;
std::unordered_map<VkShaderEXT, uint64_t> keys;
std::atomic<int64_t> st_shared{0};

/// The object of the key, one holder more, waited for while another thread makes it. Null: the caller makes it and calls put
VkShaderEXT take(uint64_t key) {
    std::unique_lock lk(mu);
    for (;;) {
        const auto [e, is_new] = by_key.try_emplace(key);
        if (is_new) return VK_NULL_HANDLE;
        if (e->second.object) {
            e->second.holders++;
            st_shared.fetch_add(1, std::memory_order_relaxed);
            return e->second.object;
        }
        made.wait(lk);
    }
}
/// What take's caller made. Null: it could not be made, and the next to ask tries itself
void put(uint64_t key, VkShaderEXT object, int64_t bytes) {
    {
        std::lock_guard lk(mu);
        if (object) by_key[key] = {object, 1, bytes}, keys.emplace(object, key);
        else by_key.erase(key);
    }
    made.notify_all();
}
/// One holder less, the object destroyed with the last (nothing for null)
void give_back(VkShaderEXT object) {
    if (!object) return;
    std::lock_guard lk(mu);
    const auto k = keys.find(object);
    if (k == keys.end()) host::Fatal("a shader object is given back that no key names");
    const auto e = by_key.find(k->second);
    if (--e->second.holders) return;
    if (e->second.bytes) memlog::gauges.shaderObjects.fetch_sub(1, std::memory_order_relaxed), memlog::gauges.shaderBytes.fetch_sub(e->second.bytes, std::memory_order_relaxed);
    by_key.erase(e), keys.erase(k);
    vkDestroyShaderEXT(dev.device, object, nullptr);
}
}  // namespace objects

/// The shader objects and constants that finish made, given back
void give_made(DrawProg& d) {
    for (VkShaderEXT* o : {&d.vs, &d.fs, &d.gs, &d.ms, &d.ts}) objects::give_back(*o), *o = VK_NULL_HANDLE;
    for (VkDeviceAddress& a : d.c1) c1_give(a), a = 0;
}

/// The variant's push layout and draw-side tables (v.d), then its shader objects (none for a variant no draw can draw)
bool finish(Variant& v) {
    DrawProg& d = v.d;
    for (const VStage& st : v.stages)   // (a kept variant: its objects from this driver's binaries, or it is translated again)
        if (st.spirv.empty() && st.object && (shader_parts::spv_dumps() || !sobin::has(st.object))) return v.no_binary = true, false;
    uint32_t slots = 0;
    for (size_t si = 0; si < v.stages.size(); si++) {
        const VStage& st = v.stages[si];
        const Shader::Info& info = st.info;
        const uint8_t stage = (uint8_t)st.nvn_stage;
        if (info.uses_render_area) d.uses_render_area = true;
        // (uniform buffers: by device address, each stage's in its part of the draw's table, in its descriptors' order;
        // the push data holds the address of each stage's part, UNIFORM_TABLE_PUSH_OFFSET)
        // (a graphics program's compute stage is its task stage)
        const uint32_t slot = Shader::Backend::SPIRV::UniformTableSlot(st.vk_stage == VK_SHADER_STAGE_FRAGMENT_BIT ? Shader::Stage::Fragment
                                                                       : st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT ? Shader::Stage::Geometry
                                                                       : st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT  ? Shader::Stage::Task
                                                                                                                     : Shader::Stage::VertexB);
        if (!info.constant_buffer_descriptors.empty()) {
            if (slots >> slot & 1) d.skip = d.skip ? d.skip : "two stages in one uniform table slot";
            slots |= 1u << slot;
            d.table_first[slot] = (uint8_t)d.ubos.size();
        }
        for (const auto& c : info.constant_buffer_descriptors) {
            if (c.count != 1) d.skip = d.skip ? d.skip : "a uniform buffer array";
            const uint32_t used = c.index < info.constant_buffer_used_sizes.size() ? info.constant_buffer_used_sizes[c.index] : 0;
            d.ubos.push_back({stage, (uint8_t)c.index, c.index == 0 || c.index == 2 || c.index == kRootBank ? std::clamp<uint32_t>((used + 15) & ~15u, 16, 0xA00) : used});
        }
        // (storage buffers: by address in the shader (ssbo_bda); textures and images: the pools' set, by the handle)
        if (!info.storage_buffers_descriptors.empty() && !info.ssbo_bda) d.skip = d.skip ? d.skip : "storage buffers not by address";
        if (!info.texture_buffer_descriptors.empty()) d.skip = d.skip ? d.skip : "a texel buffer";
        if (!info.image_buffer_descriptors.empty()) d.skip = d.skip ? d.skip : "an image buffer";
        for (const auto& t : info.texture_descriptors) {   // (the handle words its textures read, for the logs; every
                                                           // descriptor, two-word and computed ones too)
            DrawProg::TexWord w{stage, (uint8_t)t.cbuf_index, (uint16_t)t.cbuf_offset};
            w.secondary = t.has_secondary, w.sbank = (uint8_t)t.secondary_cbuf_index, w.soffset = (uint16_t)t.secondary_cbuf_offset;
            w.shift = (uint8_t)t.shift_left, w.sshift = (uint8_t)t.secondary_shift_left, w.type = (uint8_t)t.type;
            w.count = (uint8_t)std::min<uint32_t>(t.count, 255), w.computed = t.handle_program != ~0u;
            d.tex_words.push_back(w);
        }
        if (st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT)
            for (uint32_t i = 0; i < 16; i++)
                if (info.loads.Generic(i)) d.vs_loads |= 1u << i;
        if (st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT || st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT) {   // (a geometry stage last)
            d.frag_inputs = 0;
            for (uint32_t i = 0; i < 32; i++)
                if (info.stores.Generic(i)) d.frag_inputs |= 1u << i;
        }
        if (st.vk_stage == VK_SHADER_STAGE_FRAGMENT_BIT)
            for (int i = 0; i < 8; i++) {
                if (info.stores_frag_color[i]) d.frag_stores |= (uint8_t)(1u << i);
                d.frag_components[i] = info.frag_color_components[i];
            }
        {   // (the shape, for the draw log)
            int bank = 0, game = 0, computed = 0;
            for (const auto& t : info.texture_descriptors) {
                if (t.handle_program != ~0u) computed++;
                else if (t.cbuf_index == 0 || t.cbuf_index == 2) bank++;
                else game++;
            }
            const size_t k = std::strlen(d.shape);
            std::snprintf(d.shape + k, sizeof d.shape - k, "%s%s: tex %d bank %d game %d computed, img %zu, ssbo %zu%s%s",
                          k ? "; " : "", st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT ? "vs" : st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT ? "ms"
                                         : st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT ? "ts" : st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT ? "gs" : "fs", bank, game, computed,
                          info.image_descriptors.size(), info.storage_buffers_descriptors.size(),
                          info.uses_global_memory ? ", global memory" : "", info.texture_buffer_descriptors.size() ? ", texel buffers" : "");
        }
        if (st.nvn_stage >= 0 && st.nvn_stage < 8)
            d.c1[st.nvn_stage] = c1_put(st.c1, info.constant_buffer_used_sizes.size() > 1 ? info.constant_buffer_used_sizes[1] : 0);
        if (st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT) d.mesh = true;
        if (st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT) d.task = true, d.task_threads = st.threads, d.task_payload_words = st.payload_words;
        {   // (the storage buffer slots it reads, for the count of slots read that nothing bound)
            static constexpr uint32_t kSsboTable[8] = {0x110, 0x510, 0x410, 0x210, 0x310, 0, 0x670, 0x770};
            const uint32_t base = st.nvn_stage >= 0 && st.nvn_stage < 8 ? kSsboTable[st.nvn_stage] : 0;
            for (const auto& sb : info.storage_buffers_descriptors)
                if (!(base && sb.cbuf_index == 0 && sb.cbuf_offset >= base && sb.cbuf_offset < base + 256) && st.nvn_stage >= 0)
                    for (uint32_t j = 0; j < std::max<uint32_t>(sb.count, 1); j++)   // (a table: count descriptors 16 bytes apart)
                        d.ptr_words.push_back({(uint8_t)st.nvn_stage, (uint8_t)sb.cbuf_index, (uint16_t)(sb.cbuf_offset + 16 * j), sb.is_written, sb.count > 1});
            for (const auto& sb : info.storage_buffers_descriptors)
                if (base && sb.cbuf_index == 0 && sb.cbuf_offset >= base && sb.cbuf_offset < base + 256)
                    for (uint32_t j = 0; j < std::max<uint32_t>(sb.count, 1) && (sb.cbuf_offset - base) / 16 + j < 16; j++) {
                        d.ssbo_slots[st.nvn_stage] |= (uint16_t)(1u << ((sb.cbuf_offset - base) / 16 + j));
                        if (sb.is_written) d.ssbo_written[st.nvn_stage] |= (uint16_t)(1u << ((sb.cbuf_offset - base) / 16 + j));
                    }
        }
    }
    d.table_slots = (uint8_t)slots;
    d.push_bytes = kPoolsEndPush + 8;
    {   // (what the address table holds: uniform buffers a variant reads)
        const int64_t n = (int64_t)d.ubos.size();
        int64_t m = st_ubos_max.load(std::memory_order_relaxed);
        while (n > m && !st_ubos_max.compare_exchange_weak(m, n)) {}
        st_ubos_sum.fetch_add(n, std::memory_order_relaxed), st_ubos_variants.fetch_add(1, std::memory_order_relaxed);
    }
    // (what a draw checks of its textures whose handle is a driver bank word: that the bound one is what the translation
    // from the code alone took it for, Env's Color2D and not integer as its descriptor canonicalises it; one in a game
    // buffer or made of two words the draw does not see)
    for (const VStage& st : v.stages)
        for (const auto& t : st.info.texture_descriptors) {
            if (t.count != 1 || t.has_secondary || t.handle_program != ~0u || !(t.cbuf_index == 0 || t.cbuf_index == 2)) continue;
            DrawProg::Answer x{};
            x.stage = (uint8_t)st.nvn_stage, x.bank = (uint8_t)t.cbuf_index, x.offset = (uint16_t)t.cbuf_offset;
            x.dim_fixed = t.type_fixed, x.desc_type = (uint8_t)t.type, x.depth_float = t.is_depth && !t.is_integer;
            x.want = canonical((uint8_t)Shader::TextureType::Color2D, x.dim_fixed, x.desc_type, x.depth_float);
            d.answers.push_back(x);
        }
    // (the shader objects, unlinked: vertex then fragment)
    static const VkPipelineShaderStageRequiredSubgroupSizeCreateInfo size32 = [] {
        VkPipelineShaderStageRequiredSubgroupSizeCreateInfo r{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
        r.requiredSubgroupSize = 32;
        return r;
    }();
    for (size_t si = 0; si < v.stages.size() && !d.skip; si++) {
        VStage& st = v.stages[si];
        VkPipelineShaderStageRequiredSubgroupSizeCreateInfo sz = size32;
        VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
        pool_shader_layout(ci);
        // (a mesh stage never has a task stage before it: the device has none enabled)
        if (st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT) ci.flags |= VK_SHADER_CREATE_NO_TASK_SHADER_BIT_EXT;
        ci.stage = st.vk_stage;
        const bool geometry_next = st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT && v.stages.back().vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT;
        ci.nextStage = geometry_next ? VK_SHADER_STAGE_GEOMETRY_BIT
                     : st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT || st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT || st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT
                     ? VK_SHADER_STAGE_FRAGMENT_BIT : 0;
        // (a task stage is a compute shader; its program has no task shader object)
        ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
        ci.codeSize = st.spirv.size() * 4;
        ci.pCode = st.spirv.data();
        ci.pName = "main";
        shader_parts::spv_dump(st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT ? d.task_code : d.codes[st.vk_stage == VK_SHADER_STAGE_FRAGMENT_BIT ? 1 : st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT ? 2 : 0], st.spirv);
        // (a full-screen pass at the driver's own width, 64 on RDNA2: 4 to 25 % faster. Meshes' small triangles are slower so)
        const bool is_wide = st.vk_stage == VK_SHADER_STAGE_FRAGMENT_BIT && v.stages[0].vk_stage == VK_SHADER_STAGE_VERTEX_BIT &&
                             shader_parts::is_full_screen(v.stages[0].spirv) && !shader_parts::uses_lanes(st.spirv);
        const bool is32 = (caps.sg32_stages & st.vk_stage) && !is_wide;
        if (is32) ci.pNext = &sz;
        if (!st.spirv.empty()) st.object = sobin::key_of(ci, is32);
        VkShaderEXT& place = st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT ? d.vs : st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT ? d.ms
                           : st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT ? d.ts : st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT ? d.gs : d.fs;
        // (no key: nothing to share, and a zero key would join every such stage)
        VkShaderEXT obj = st.object ? objects::take(st.object) : VK_NULL_HANDLE;
        const bool making = st.object && !obj;
        if (obj) {
            place = obj;
            continue;
        }
        const auto t0 = clk::now();
        VkResult r = VK_ERROR_UNKNOWN;
        bool from_binary = false;
        int64_t counted = 0;
        if (std::vector<uint8_t> bin = sobin::find(st.object); !bin.empty()) {   // (made before by this driver: no compile)
            VkShaderCreateInfoEXT bi = ci;
            bi.codeType = VK_SHADER_CODE_TYPE_BINARY_EXT, bi.codeSize = bin.size(), bi.pCode = bin.data();
            r = vkCreateShadersEXT(dev.device, 1, &bi, nullptr, &obj);
            from_binary = r == VK_SUCCESS;
            if (from_binary) counted = (int64_t)bin.size(), memlog::gauges.shaderObjects.fetch_add(1, std::memory_order_relaxed), memlog::gauges.shaderBytes.fetch_add(counted, std::memory_order_relaxed);
            if (from_binary) sobin::st_hits.fetch_add(1, std::memory_order_relaxed);
            else obj = VK_NULL_HANDLE, sobin::st_refused.fetch_add(1, std::memory_order_relaxed);
        }
        if (!from_binary && st.spirv.empty()) {   // (refused, and no SPIR-V to compile: translated again)
            if (making) objects::put(st.object, VK_NULL_HANDLE, 0);
            give_made(d);
            return v.no_binary = true, false;
        }
        if (!from_binary) r = vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &obj);
        if (r == VK_SUCCESS && !from_binary) sobin::save(st.object, obj);
        st_object_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
        if (making) objects::put(st.object, r == VK_SUCCESS ? obj : VK_NULL_HANDLE, counted);
        if (r != VK_SUCCESS) {
            st_object_failed.fetch_add(1, std::memory_order_relaxed);
            static std::atomic<int> told{0};
            if (told++ < 20) logf("direct: program %016llx: its %s shader object not made (%d)", (unsigned long long)d.key,
                                  st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT ? "vertex" : st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT ? "mesh"
                                  : st.vk_stage == VK_SHADER_STAGE_COMPUTE_BIT ? "task (compute)"
                                  : st.vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT ? "geometry" : "fragment", (int)r);
            give_made(d);
            return false;
        }
        object_made(1, "a shader object");
        st_objects_made.fetch_add(1, std::memory_order_relaxed);
        place = obj;
    }
    if (d.skip) {
        static std::mutex mu;
        static std::unordered_set<std::string> told;
        std::lock_guard lk(mu);
        if (told.insert(d.skip).second || told.size() < 40)
            logf("direct: program %016llx is drawn as step A cannot: %s", (unsigned long long)d.key, d.skip);
    }
    return true;
}

void publish(Family& s, Variant* v) {
    Variant* head = s.variants.load(std::memory_order_acquire);
    if (head) st_multi_inputs.fetch_add(1, std::memory_order_relaxed);   // (a program's second variant or later: other colour target types)
    do v->next = head;
    while (!s.variants.compare_exchange_weak(head, v, std::memory_order_release, std::memory_order_acquire));
}

/// debug.fsprobe (a diagnosis, shader_recompiler/ir_opt/value_probe.h): the fragment stage whose IR value goes to colour
/// target 0. Its programs are neither read from nor written to the program cache
struct FsProbe {
    bool on = false;
    uint64_t key = 0;
    std::vector<Shader::Optimization::ProbeValue> values;
};
const FsProbe& fs_probe() {
    static const FsProbe p = [] {
        FsProbe f;
        const char* s = dbg_value(SET_DBG_FSPROBE);
        if (s && *s) {
            f.on = Shader::Optimization::ParseValueProbe(s, f.key, f.values);
            logf("direct: debug.fsprobe=%s: %s", s, f.on ? "on" : "not <fs key hex>:<N>=<opcode>[,<N>=<opcode>[,...]], off");
        }
        return f;
    }();
    return p;
}
bool fs_probed(uint64_t fs_key) {
    return fs_probe().on && fs_key == fs_probe().key;
}
/// The probe on a fragment stage of the probed key (with debug.spvdump, its IR first as <folder>/<key>.ir)
void fs_probe_apply(Shader::IR::Program& fs, uint64_t fs_key, uint64_t first_key, const uint8_t color_types[8]) {
    if (const char* dir = dbg_value(SET_DBG_SPVDUMP); dir && *dir) {
        char path[512];
        std::snprintf(path, sizeof path, "%s/%016llx.ir", dir, (unsigned long long)fs_key);
        if (FILE* f = std::fopen(path, "w")) {
            const std::string ir = Shader::IR::DumpProgram(fs);
            std::fwrite(ir.data(), 1, ir.size(), f), std::fclose(f);
        }
    }
    const std::string what = Shader::Optimization::ApplyValueProbe(fs, fs_probe().values);
    logf("direct: debug.fsprobe: fs %016llx (with %016llx, colour 0 type %u): %s", (unsigned long long)fs_key, (unsigned long long)first_key,
         color_types[0], what.c_str());
}

// <stamp graphics>
// ---- translation (vk_shader.cpp translate_into's graphics half), from the stages' code alone ----
/// A stage's SPIR-V: its bindings numbered from 0, its own (each stage's shader object has its own mappings, finish()), so a
/// stage's SPIR-V does not depend on the stages beside it
std::vector<uint32_t> emit_stage(VkShaderStageFlagBits stage, const Shader::RuntimeInfo& rt, Shader::IR::Program& program) {
    Shader::Backend::Bindings bindings{};
    return Shader::Backend::SPIRV::EmitSPIRV(profile_graphics(stage), rt, program, bindings);
}

/// A vertex program: its vertex stage, its geometry stage when it has one (stored last: stages vertex, fragment, geometry;
/// translated for triangle input, the only input the draw path gives it), its fragment stage
bool translate_variant(Variant& v, const Code& vsc, const Code* gsc, const Code* fsc,
                       const uint8_t color_types[8], const uint8_t attr_types[16]) {
    try {
        Env vs_env{vsc, Shader::Stage::VertexB};
        auto vs = translate(vs_env);
        Shader::RuntimeInfo vrt{};
        if (!gsc && !vs->program.info.stores[Shader::IR::Attribute::PointSize]) vrt.fixed_state_point_size = 1.0f;
        for (int i = 0; i < 16; i++) vrt.generic_input_types[i] = static_cast<Shader::AttributeType>(attr_types[i]);
        vrt.previous_stage_stores.mask.set();
        vrt.convert_depth_mode = !gsc && is_depth_minus_w();   // (in the last stage before the rasterizer)
        VStage& vst = v.stages.emplace_back();
        vst.nvn_stage = 0, vst.vk_stage = VK_SHADER_STAGE_VERTEX_BIT;
        vst.spirv = emit_stage(VK_SHADER_STAGE_VERTEX_BIT, vrt, vs->program);
        vst.info = vs->program.info;
        vst.c1 = vsc.c1;
        std::unique_ptr<Translation> gs;
        if (gsc) {
            Env gs_env{*gsc, Shader::Stage::Geometry};
            gs_env.pass_through(vs->program.info.stores);
            gs = translate(gs_env);
            st_game_words.fetch_add(gs_env.game_words, std::memory_order_relaxed);
        }
        if (fsc) {
            Env fs_env{*fsc, Shader::Stage::Fragment};
            auto fs = translate(fs_env);
            st_game_words.fetch_add(fs_env.game_words, std::memory_order_relaxed);
            Shader::RuntimeInfo frt{};
            frt.fragment_inputs_pushed = true;   // (its inputs are what it loads; what the stage before writes is the draw's data)
            frt.previous_stage_stores.mask.set();
            for (int i = 0; i < 8; i++) frt.color_output_types[i] = static_cast<Shader::AttributeType>(color_types[i]);
            uint32_t float_targets = 0;   // (the NaN guard of float targets)
            for (int i = 0; i < 8; i++)
                if (frt.color_output_types[i] == Shader::AttributeType::Float) float_targets |= 1u << i;
            if (fs_probed(fsc->key)) fs_probe_apply(fs->program, fsc->key, vsc.key, color_types);
            Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
            VStage& fst = v.stages.emplace_back();
            fst.nvn_stage = 1, fst.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            fst.spirv = emit_stage(VK_SHADER_STAGE_FRAGMENT_BIT, frt, fs->program);
            fst.info = fs->program.info;
            fst.c1 = fsc->c1;
        }
        if (gs) {
            Shader::RuntimeInfo grt{};
            grt.previous_stage_stores = vs->program.info.stores;
            grt.input_topology = Shader::InputTopology::Triangles;
            grt.convert_depth_mode = is_depth_minus_w();
            VStage& gst = v.stages.emplace_back();
            gst.nvn_stage = 2, gst.vk_stage = VK_SHADER_STAGE_GEOMETRY_BIT;
            gst.spirv = emit_stage(VK_SHADER_STAGE_GEOMETRY_BIT, grt, gs->program);
            gst.info = gs->program.info;
            gst.c1 = gsc->c1;
        }
        st_game_words.fetch_add(vs_env.game_words, std::memory_order_relaxed);
        return true;
    } catch (const std::exception& e) {
        static std::atomic<int> told{0};
        if (told++ < 30) logf("direct: program %016llx not translated: %s", (unsigned long long)v.d.key, e.what());
        return false;
    }
}

// </stamp graphics>

uint64_t slot_pair(const Slot& s) {   // (a task+mesh program's salted with its task code: never a mesh-only program's family)
    return s.task ? pair_key(hash_bytes("task", 4, s.task_key) ^ hash_bytes("mesh", 4, s.vs.key), s.has_fs ? s.fs.key : 0)
                  : pair_key_of(s.mesh, s.vs.key ^ (s.has_gs ? hash_bytes("geom", 4, s.gs.key) : 0), s.has_fs ? s.fs.key : 0);
}

// <stamp graphics>
/// A mesh-only program: its mesh stage (no task stage before it: the device has no task stage enabled) and fragment
/// stage, as vk_shader.cpp translate_mesh_into translates them without the fallback
bool translate_mesh_variant(Variant& v, const Code& mc, const Code* prim, const Code* fsc, const uint8_t color_types[8]) {
    try {
        Env menv{mc, Shader::Stage::Mesh};
        menv.set_mesh(mesh_registers_of(mc), prim ? prim->sph : nullptr);
        auto ms = translate(menv, true);
        Shader::RuntimeInfo mrt{};
        mrt.previous_stage_stores.mask.set();
        mrt.convert_depth_mode = is_depth_minus_w();
        mrt.mesh_without_task = true;
        VStage& mst = v.stages.emplace_back();
        mst.nvn_stage = 7, mst.vk_stage = VK_SHADER_STAGE_MESH_BIT_EXT;
        mst.spirv = emit_stage(VK_SHADER_STAGE_MESH_BIT_EXT, mrt, ms->program);
        schedule_late(mst.spirv);
        mst.info = ms->program.info;
        mst.c1 = mc.c1;
        st_game_words.fetch_add(menv.game_words, std::memory_order_relaxed);
        if (fsc) {
            Env fs_env{*fsc, Shader::Stage::Fragment};
            auto fs = translate(fs_env);
            st_game_words.fetch_add(fs_env.game_words, std::memory_order_relaxed);
            Shader::RuntimeInfo frt{};
            frt.previous_stage_stores = ms->program.info.stores;
            for (const u32 line : ms->program.mesh.primitive_lines) {   // (its per-primitive generics: Eden's MakeRuntimeInfo)
                const auto attribute = static_cast<Shader::IR::Attribute>(line);
                if (Shader::IR::IsGeneric(attribute)) frt.per_primitive_generics.set(Shader::IR::GenericAttributeIndex(attribute));
            }
            // (points: a generic the fragment stage reads and the mesh stage never writes is the point sprite's coordinate)
            if (ms->program.mesh.topology == 0)
                for (size_t i = 0; i < Shader::IR::NUM_GENERICS; i++)
                    if (fs->program.info.loads.Generic(i) && !ms->program.info.stores.Generic(i)) frt.point_coord_generics.set(i);
            for (int i = 0; i < 8; i++) frt.color_output_types[i] = static_cast<Shader::AttributeType>(color_types[i]);
            uint32_t float_targets = 0;
            for (int i = 0; i < 8; i++)
                if (frt.color_output_types[i] == Shader::AttributeType::Float) float_targets |= 1u << i;
            if (fs_probed(fsc->key)) fs_probe_apply(fs->program, fsc->key, mc.key, color_types);
            Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
            VStage& fst = v.stages.emplace_back();
            fst.nvn_stage = 1, fst.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            fst.spirv = emit_stage(VK_SHADER_STAGE_FRAGMENT_BIT, frt, fs->program);
            fst.info = fs->program.info;
            fst.c1 = fsc->c1;
        }
        return true;
    } catch (const std::exception& e) {
        static std::atomic<int> told{0};
        if (told++ < 30) logf("direct: mesh program %016llx not translated: %s", (unsigned long long)v.d.key, e.what());
        return false;
    }
}

/// A task+mesh program: its task stage as a compute shader (Eden's fallback task half, RuntimeInfo::task_buffer: it writes
/// its mesh workgroups and payload to the draw's task header), its mesh stage native with no task stage before it (it reads
/// them from there), its fragment stage. Stages in the order mesh, fragment, task (stage 0 is the mesh stage, as a mesh-only
/// program's)
bool translate_task_mesh_variant(Variant& v, const Code& tc, const Code& mc, const Code* prim, const Code* fsc,
                                 const uint8_t color_types[8]) {
    const size_t at = v.stages.size();
    try {
        const std::array<u32, 3> regs = mesh_registers_of(mc, &tc);
        Env tenv{tc, Shader::Stage::Task};
        tenv.set_mesh(regs, nullptr);
        auto ts = translate(tenv, true);
        const uint32_t threads = ts->program.workgroup_size[0];
        if (threads == 0 || threads > 256)   // (a map entry holds the index in its task in 8 bits)
            throw Shader::NotImplementedException("task stage of {} threads", threads);
        st_game_words.fetch_add(tenv.game_words, std::memory_order_relaxed);
        Env menv{mc, Shader::Stage::Mesh};
        menv.set_mesh(regs, prim ? prim->sph : nullptr);
        auto ms = translate(menv, true);
        Shader::RuntimeInfo mrt{};
        mrt.previous_stage_stores = ts->program.info.stores;
        mrt.convert_depth_mode = is_depth_minus_w();
        mrt.mesh_without_task = true;
        mrt.task_buffer = true;
        VStage& mst = v.stages.emplace_back();
        mst.nvn_stage = 7, mst.vk_stage = VK_SHADER_STAGE_MESH_BIT_EXT;
        mst.spirv = emit_stage(VK_SHADER_STAGE_MESH_BIT_EXT, mrt, ms->program);
        schedule_late(mst.spirv);
        mst.info = ms->program.info;
        mst.c1 = mc.c1;
        st_game_words.fetch_add(menv.game_words, std::memory_order_relaxed);
        if (fsc) {
            Env fs_env{*fsc, Shader::Stage::Fragment};
            auto fs = translate(fs_env);
            st_game_words.fetch_add(fs_env.game_words, std::memory_order_relaxed);
            Shader::RuntimeInfo frt{};
            frt.previous_stage_stores = ms->program.info.stores;
            for (const u32 line : ms->program.mesh.primitive_lines) {
                const auto attribute = static_cast<Shader::IR::Attribute>(line);
                if (Shader::IR::IsGeneric(attribute)) frt.per_primitive_generics.set(Shader::IR::GenericAttributeIndex(attribute));
            }
            if (ms->program.mesh.topology == 0)
                for (size_t i = 0; i < Shader::IR::NUM_GENERICS; i++)
                    if (fs->program.info.loads.Generic(i) && !ms->program.info.stores.Generic(i)) frt.point_coord_generics.set(i);
            for (int i = 0; i < 8; i++) frt.color_output_types[i] = static_cast<Shader::AttributeType>(color_types[i]);
            uint32_t float_targets = 0;
            for (int i = 0; i < 8; i++)
                if (frt.color_output_types[i] == Shader::AttributeType::Float) float_targets |= 1u << i;
            if (fs_probed(fsc->key)) fs_probe_apply(fs->program, fsc->key, mc.key, color_types);
            Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
            VStage& fst = v.stages.emplace_back();
            fst.nvn_stage = 1, fst.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            fst.spirv = emit_stage(VK_SHADER_STAGE_FRAGMENT_BIT, frt, fs->program);
            fst.info = fs->program.info;
            fst.c1 = fsc->c1;
        }
        Shader::RuntimeInfo trt{};
        trt.previous_stage_stores.mask.set();
        trt.mesh_fallback = true;
        trt.task_buffer = true;
        std::vector<uint32_t> tspirv = emit_stage(VK_SHADER_STAGE_COMPUTE_BIT, trt, ts->program);
        VStage& tst = v.stages.emplace_back();
        tst.nvn_stage = 6, tst.vk_stage = VK_SHADER_STAGE_COMPUTE_BIT;
        tst.spirv = std::move(tspirv);
        tst.info = ts->program.info;
        tst.c1 = tc.c1;
        tst.threads = threads, tst.payload_words = ts->program.mesh.payload_words;
        static std::atomic<int> told{0};
        if (told++ < 64)
            logf("direct: task+mesh program %016llx translated: task %016llx (%u threads, payload %u words) as a compute step, mesh %016llx "
                 "(%u threads, payload %u words, max vertices %u primitives %u) native", (unsigned long long)v.d.key, (unsigned long long)tc.key,
                 threads, ts->program.mesh.payload_words, (unsigned long long)mc.key, ms->program.workgroup_size[0], ms->program.mesh.payload_words,
                 ms->program.mesh.max_vertices, ms->program.mesh.max_primitives);
        return true;
    } catch (const std::exception& e) {
        v.stages.resize(at);
        static std::atomic<int> told{0};
        if (told++ < 30)
            logf("direct: task+mesh program %016llx (task %016llx mesh %016llx) not translated: %s",
                 (unsigned long long)v.d.key, (unsigned long long)tc.key, (unsigned long long)mc.key, e.what());
        return false;
    }
}

// </stamp graphics>

uint64_t variant_key(const Slot& s, const uint8_t color_types[8], const uint8_t attr_types[16]) {
    const uint8_t* fs = s.has_fs ? s.fs.sph : nullptr;
    const uint8_t* prim = s.has_prim ? s.prim.sph : nullptr;
    if (s.task) return task_mesh_key(s.task_key, s.vs.key, s.fs.key, fs, prim, color_types);
    if (s.mesh) return mesh_key(s.vs.key, s.fs.key, fs, prim, color_types);
    return graphics_key(s.vs.key, s.vs.sph, s.fs.key, fs, color_types, attr_types) ^ (s.has_gs ? hash_bytes("geom", 4, s.gs.key) : 0);
}
const DrawProg* find_variant(const Family& f, uint64_t key) {
    for (const Variant* v = f.variants.load(std::memory_order_acquire); v; v = v->next)
        if (v->d.key == key) return &v->d;
    return nullptr;
}

/// The job (not queued) that translates the program's variant of a key: its colour and vertex attribute types
work::TicketRef translation(const ProgramRef& program, uint64_t key, const uint8_t color_types[8], const uint8_t attr_types[16]) {
    struct Job {
        ProgramRef program;
        uint64_t key;
        uint8_t ct[8];
        uint8_t at[16];
    };
    auto job = std::make_shared<Job>();
    job->program = program, job->key = key;
    std::memcpy(job->ct, color_types, 8);
    std::memcpy(job->at, attr_types, 16);
    return work::make([job] {
        const auto t0 = clk::now();
        Slot& sl = *job->program->graphics.load(std::memory_order_acquire);
        Code vsc, fsc;
        bool ok = false;
        auto v = std::make_unique<Variant>();
        v->d.key = job->key;
        int vs = -1, fs = -1, ms = -1, prim = -1, ts = -1, gs = -1;
        Code codes[6];
        bool gone = false;   // (the program was released since, and its code is not there any more)
        for (uint32_t i = 0; i < sl.prog->nstage; i++)
            if (parse_code(sl.prog->stages[i], codes[i])) {
                gone |= codes[i].key != sl.keys[i];
                if (codes[i].header_only) prim = codes[i].stage != 6 ? (int)i : prim;
                else if (codes[i].stage == 0) vs = (int)i;
                else if (codes[i].stage == 1) fs = (int)i;
                else if (codes[i].stage == 7) ms = (int)i;
                else if (codes[i].stage == 6) ts = (int)i;
                else if (codes[i].stage == 2 && gs < 0) gs = (int)i;
            }
        gone |= job->program->released.load(std::memory_order_acquire);
        // (a task stage only where the slot found one, and then always)
        const bool made = !gone && (ts >= 0) == sl.task && (fs >= 0) == sl.has_fs && (gs >= 0) == sl.has_gs &&
                          (sl.task ? ms >= 0 && translate_task_mesh_variant(*v, codes[ts], codes[ms], prim >= 0 ? &codes[prim] : nullptr,
                                                                            fs >= 0 ? &codes[fs] : nullptr, job->ct)
                           : sl.mesh ? ms >= 0 && translate_mesh_variant(*v, codes[ms], prim >= 0 ? &codes[prim] : nullptr, fs >= 0 ? &codes[fs] : nullptr, job->ct)
                                     : vs >= 0 && translate_variant(*v, codes[vs], gs >= 0 ? &codes[gs] : nullptr, fs >= 0 ? &codes[fs] : nullptr, job->ct, job->at));
        if (made) {
            v->d.codes[0] = sl.vs.key, v->d.codes[1] = sl.has_fs ? sl.fs.key : 0, v->d.codes[2] = sl.has_prim ? sl.prim.key : sl.has_gs ? sl.gs.key : 0;
            v->d.task_code = sl.task ? sl.task_key : 0;
            ok = finish(*v);
            if (ok && !(sl.has_fs && fs_probed(sl.fs.key))) disk_save(*v, slot_pair(sl));   // (debug.fsprobe: not kept)
            if (ok) drop_spirv(*v);
        }
        st_translate_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
        if (ok) {
            st_translated.fetch_add(1, std::memory_order_relaxed);
            count_code(*v);
            publish(*sl.fam, v.release());
        } else {
            (gone ? st_gone : st_failed).fetch_add(1, std::memory_order_relaxed);
        }
        std::lock_guard lk(sl.fam->mu);
        sl.fam->pending.erase(job->key);
        if (!ok && !gone) sl.fam->failed.insert(job->key);
    });
}
/// The drawable program's variant for float targets and the attribute types, translated on a background worker unless it is
/// there or on its way. A draw that needs it before joins the job
void prepare(const ProgramRef& program, const uint8_t attr_types[16]) {
    const Slot& slot = *program->graphics.load(std::memory_order_acquire);
    static constexpr uint8_t kFloat[8]{};
    const uint64_t key = variant_key(slot, kFloat, attr_types);
    work::TicketRef ticket;
    {
        std::lock_guard lk(slot.fam->mu);
        if (slot.fam->failed.count(key) || slot.fam->pending.count(key) || find_variant(*slot.fam, key)) return;
        ticket = translation(program, key, kFloat, attr_types);
        slot.fam->pending.emplace(key, ticket);
    }
    work::push(ticket, work::P1);
}
/// The program is drawable: prepared for what was asked of it before
void slot_ready(const ProgramRef& program) {
    Slot& slot = *program->graphics.load(std::memory_order_acquire);
    std::vector<std::array<uint8_t, 16>> wanted;
    {
        std::lock_guard lk(wanted_mu);
        slot.state.store(1, std::memory_order_release);
        wanted.swap(slot.wanted);
    }
    for (const auto& types : wanted) prepare(program, types.data());
}

/// (a worker) the program's stages read, and its kept variants made
void scan_slot(const ProgramRef& program) {
    Slot* const s = program->graphics.load(std::memory_order_acquire);
    // (released by its owner: its code may be gone, and what was read of it is not the program's)
    const auto released = [&] {
        if (!program->released.load(std::memory_order_acquire)) return false;
        st_gone.fetch_add(1, std::memory_order_relaxed);
        s->why = "released before it was read", s->state.store(3, std::memory_order_release);
        return true;
    };
    if (released()) return;
    Code codes[6];
    int vs = -1, fs = -1, mesh = -1, task = -1, prim = -1, gs = -1;
    bool other = false;
    for (uint32_t i = 0; i < s->prog->nstage; i++) {
        if (!scan_code(s->prog->stages[i], codes[i])) {
            s->why = "its code is not readable";
            st_scan_failed.fetch_add(1, std::memory_order_relaxed);
            return s->state.store(3, std::memory_order_release);
        }
        const Code& c = codes[i];
        s->keys[i] = c.key, s->stages[i] = (int16_t)(c.header_only ? 100 + c.stage : c.stage);
        if (c.stage == 6) task = (int)i;   // (a task stage in any form makes the program task+mesh: never drawn here)
        else if (c.header_only) prim = (int)i;
        else if (c.stage == 0) vs = (int)i;
        else if (c.stage == 1) fs = (int)i;
        else if (c.stage == 7) mesh = (int)i;
        else if (c.stage == 2 && gs < 0) gs = (int)i;
        else other = true;
    }
    if (released()) return;
    if (gs >= 0 && (task >= 0 || mesh >= 0)) other = true;   // (a geometry stage only after a vertex stage)
    if (task >= 0) {   // (a task+mesh program: its task stage a compute step, its mesh stage native; drawn by DRAW_MESH only)
        s->tm = task_mesh_of(codes[task].key, mesh >= 0 ? codes[mesh].key : 0, fs >= 0 ? codes[fs].key : 0);
        // (what cannot be drawn so: skipped and counted by program, named once with the reason (rule 2))
        s->why = mesh < 0 ? "a task stage with no mesh stage" : vs >= 0 ? "a task stage beside a vertex stage"
               : other ? "a task stage beside a geometry or tessellation stage" : codes[task].header_only ? "a task stage with no code"
               : codes[mesh].header_only ? "a mesh stage with no code" : nullptr;
        if (s->why) {
            if (s->tm && s->tm->programs.fetch_add(1, std::memory_order_relaxed) == 0)
                logf("direct: program serial %llu has a task stage: task %016llx mesh %016llx fragment %016llx: not drawn: %s",
                     (unsigned long long)s->prog->serial, (unsigned long long)codes[task].key, (unsigned long long)(mesh >= 0 ? codes[mesh].key : 0),
                     (unsigned long long)(fs >= 0 ? codes[fs].key : 0), s->why);
            return s->state.store(4, std::memory_order_release);
        }
        if (s->tm) s->tm->programs.fetch_add(1, std::memory_order_relaxed);
        s->why = "";
        s->task = true, s->task_key = codes[task].key;
    }
    if (mesh >= 0 && vs < 0 && !other) {   // (a mesh-only program; or the mesh stage of a task+mesh program)
        s->mesh = true;
        if (prim >= 0) s->has_prim = true, s->prim.key = codes[prim].key, std::memcpy(s->prim.sph, codes[prim].sph, sizeof s->prim.sph);
        vs = mesh;
    } else if (vs < 0 || other || mesh >= 0) {
        s->why = vs < 0 ? "no vertex or mesh stage (compute)" : mesh >= 0 ? "a vertex and a mesh stage" : "a tessellation stage, or a second geometry stage";
        return s->state.store(2, std::memory_order_release);
    }
    s->vs.key = codes[vs].key, std::memcpy(s->vs.sph, codes[vs].sph, sizeof s->vs.sph);
    if (fs >= 0) s->has_fs = true, s->fs.key = codes[fs].key, std::memcpy(s->fs.sph, codes[fs].sph, sizeof s->fs.sph);
    if (gs >= 0) s->has_gs = true, s->gs.key = codes[gs].key, std::memcpy(s->gs.sph, codes[gs].sph, sizeof s->gs.sph);
    const uint64_t pair = slot_pair(*s);
    bool fresh = false;
    {
        std::lock_guard lk(families_mu);
        auto [it, made] = families.try_emplace(pair, nullptr);
        if (made) it->second = new Family, it->second->pair = pair, st_families.fetch_add(1, std::memory_order_relaxed);
        s->fam = it->second, fresh = made;
        s->fam->slots++;
    }
    if (fresh)
        for (const uint64_t k : {s->vs.key, s->has_fs ? s->fs.key : 0, s->has_gs ? s->gs.key : 0, s->task ? s->task_key : 0})
            if (k) pack_check_set(k, "program code");
    static const bool log_mesh = dbg(SET_DBG_LOGALL);
    if (fresh && s->mesh && log_mesh)
        logf("direct: program serial %llu is %s: %s%s%smesh %016llx fragment %016llx (header-only stage %016llx)", (unsigned long long)s->prog->serial,
             s->task ? "task+mesh" : "mesh-only", s->task ? "task " : "", s->task ? hex16(s->task_key).c_str() : "", s->task ? " (a compute step) " : "",
             (unsigned long long)s->vs.key, (unsigned long long)(s->has_fs ? s->fs.key : 0), (unsigned long long)(s->has_prim ? s->prim.key : 0));
    if (!fresh) {   // (the code's variants are made by the slot that saw it first: this one is drawable when they are)
        {
            std::lock_guard lk(s->fam->mu);
            if (!s->fam->loaded.load(std::memory_order_acquire)) return s->fam->waiting.push_back(program);
        }
        return slot_ready(program);
    }
    disk_init();
    for (const CacheFile::Rec& d : (s->has_fs && fs_probed(s->fs.key) ? std::vector<CacheFile::Rec>{} : disk.find(pair))) {   // (debug.fsprobe: not from the cache)
        auto v = std::make_unique<Variant>();
        const auto t0 = clk::now();
        const bool read = disk_read(d, *v);
        st_disk_ns.fetch_add(std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count(), std::memory_order_relaxed);
        if (!read || v->stages.size() != 1u + s->has_fs + s->task + s->has_gs || (v->stages[0].vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT) != s->mesh ||
            (v->stages.back().vk_stage == VK_SHADER_STAGE_COMPUTE_BIT) != s->task ||
            (v->stages.back().vk_stage == VK_SHADER_STAGE_GEOMETRY_BIT) != s->has_gs)
            continue;
        v->d.codes[0] = s->vs.key, v->d.codes[1] = s->has_fs ? s->fs.key : 0, v->d.codes[2] = s->has_prim ? s->prim.key : s->has_gs ? s->gs.key : 0;
        v->d.task_code = s->task ? s->task_key : 0;
        if (!finish(*v)) continue;
        st_from_disk.fetch_add(1, std::memory_order_relaxed);
        count_code(*v);
        publish(*s->fam, v.release());
    }
    std::vector<ProgramRef> waiting;
    {
        std::lock_guard lk(s->fam->mu);
        s->fam->loaded.store(true, std::memory_order_release);
        waiting.swap(s->fam->waiting);
    }
    for (const ProgramRef& w : waiting) slot_ready(w);
    slot_ready(program);
}

/// The program's slot, made the first time (null: a program with no stage)
Slot* slot_of(vk::Program& p) {
    if (Slot* s = p.graphics.load(std::memory_order_acquire)) return s;
    if (!p.nstage) return nullptr;
    std::lock_guard lk(slots_mu);
    if (Slot* s = p.graphics.load(std::memory_order_acquire)) return s;
    Slot* s = new Slot{&p};
    s->scan = work::make([program = ProgramRef(&p)] { scan_slot(program); });
    p.graphics.store(s, std::memory_order_release);
    st_slots.fetch_add(1, std::memory_order_relaxed);
    work::push(s->scan, work::P1);
    return s;
}

/// The bound textures the variant reads by a driver bank word, against what its translation from the code alone took
/// them for (finish: DrawProg::answers). One that contradicts it (an integer format, a rectangle, a buffer, or another type
/// at a size query) is sampled wrong: an error, logged once a program and texture word with the texture, and counted
void check_textures(const DState& s, const DrawProg& p) {
    for (const DrawProg::Answer& a : p.answers) {
        const uint32_t h = bank_word(s, a.bank, a.stage, a.offset);
        if (!h) continue;
        const uint8_t bound = canonical(live_answer(h), a.dim_fixed, a.desc_type, a.depth_float);
        if (bound == a.want) continue;
        st_contradicted.fetch_add(1, std::memory_order_relaxed);
        static std::mutex mu;
        static std::unordered_set<uint64_t> told;
        {
            std::lock_guard lk(mu);
            if (!told.insert(p.key ^ ((uint64_t)a.stage << 56 | (uint64_t)a.bank << 48 | (uint64_t)a.offset << 32 | bound)).second) continue;
        }
        char tex[256];
        pool_describe(h & 0xFFFFF, tex, sizeof tex);
        char where[160];
        std::snprintf(where, sizeof where, "program %016llx stage %d bank %d +%#x handle %#x: bound type %#x%s, translated for %#x",
                      (unsigned long long)p.key, a.stage, a.bank, a.offset, h, bound & 0x7f, bound & 0x80 ? " integer" : "", a.want);
        logf("direct: error: a bound texture contradicts the translation from the code alone: %s; %s", where, tex);
        if (strict_on()) strict_event("a bound texture contradicts the translation from the code alone", "%s", where);
    }
}

}  // namespace

void graphics_program_made(vk::Program* p) { slot_of(*p); }
void graphics_program_prepare(vk::Program* p, const uint8_t attr_types[16]) {
    Slot* const slot = slot_of(*p);
    if (!slot) return;
    {
        std::lock_guard lk(wanted_mu);
        const int state = slot->state.load(std::memory_order_acquire);
        if (state == 0) std::memcpy(slot->wanted.emplace_back().data(), attr_types, 16);
        if (state != 1) return;
    }
    prepare(ProgramRef(p), attr_types);
}
void graphics_slot_free(GraphicsSlot* s) {
    if (!s) return;
    Family* const f = s->fam;
    delete s;
    if (!f) return;
    {
        std::lock_guard lk(families_mu);
        if (--f->slots) return;
        families.erase(f->pair);
    }
    for (Variant* v = f->variants.load(std::memory_order_acquire); v;) {
        Variant* const next = v->next;
        count_code(*v, -1);
        give_made(v->d);
        delete v;
        v = next;
    }
    delete f;
}

void shader_describe(const DState& s, char* out, size_t cap) {
    const Slot* slot = s.has_prog ? s.prog->graphics.load(std::memory_order_acquire) : nullptr;
    const int state = slot ? slot->state.load(std::memory_order_acquire) : -1;
    static const char* const kinds[] = {"being read", "drawable", "not drawable", "unreadable", "task+mesh"};
    int k = std::snprintf(out, cap, "program serial %llu %s%s:", (unsigned long long)program_serial(s.prog),
                          state < 0 ? "unknown" : kinds[std::min(state, 4)], slot && slot->mesh ? " mesh-only" : "");
    if (state > 0)
        for (int i = 0; i < 6 && k < (int)cap - 40; i++)
            if (slot->stages[i] >= 0) k += std::snprintf(out + k, cap - k, " %s%d %016llx", slot->stages[i] >= 100 ? "h" : "", slot->stages[i] % 100, (unsigned long long)slot->keys[i]);
}

void shader_brief(const vk::Program& p, char* out, size_t cap) {
    const Slot* slot = p.graphics.load(std::memory_order_acquire);
    const int state = slot ? slot->state.load(std::memory_order_acquire) : -1;
    if (state <= 0) return void(std::snprintf(out, cap, "?"));
    int k = 0;
    out[0] = 0;
    for (int i = 0; i < 6 && k < (int)cap - 40; i++)
        if (slot->stages[i] >= 0)
            k += std::snprintf(out + k, cap - k, "%s%s%d:%016llx", k ? " " : "", slot->stages[i] >= 100 ? "h" : "", slot->stages[i] % 100,
                               (unsigned long long)slot->keys[i]);
    if (!k) std::snprintf(out, cap, "?");
}

bool shader_uses(const vk::Program& p, std::vector<DlStageUse>& out) {
    const Slot* slot = p.graphics.load(std::memory_order_acquire);
    const int state = slot ? slot->state.load(std::memory_order_acquire) : -1;
    if ((state != 1 && state != 4) || !slot->fam) return false;
    const Variant* v = slot->fam->variants.load(std::memory_order_acquire);
    if (!v) return false;
    const auto bit = [](uint32_t* m, uint32_t i) {
        if (i < 128) m[i / 32] |= 1u << (i % 32);
    };
    for (const VStage& st : v->stages) {
        const Shader::Info& info = st.info;
        DlStageUse u;
        u.stage = st.nvn_stage, u.flags = DLU_KNOWN;
        // (bank 2 holds the bound handles' low words: textures at 0x20 (32 slots) and 0x168 (128), images at 0x120,
        // samplers at 0x568; vk_state.cpp bank_word)
        for (const auto& t : info.texture_descriptors) {
            const uint32_t n = std::max<uint32_t>(t.count, 1);
            // (a handle in a game uniform block, c3 on, or computed from a storage buffer's word: those bytes name the
            // texture, no slot does; its sampler may be a slot's)
            if (t.handle_program != ~0u || (t.cbuf_index >= 3 && (!t.has_secondary || t.secondary_cbuf_index >= 3 || t.secondary_cbuf_index == 2))) {
                u.flags |= DLU_TEX_BUF;
                if (t.has_secondary && t.secondary_cbuf_index == 2 && t.secondary_cbuf_offset >= 0x568)
                    for (uint32_t j = 0; j < n; j++) bit(u.samp, (t.secondary_cbuf_offset - 0x568) / 8 + j);
                continue;
            }
            if (t.handle_program != ~0u || t.cbuf_index != 2 || (t.has_secondary && t.secondary_cbuf_index != 2)) {
                u.flags |= DLU_TEX_ANY;
                continue;
            }
            const uint32_t o = t.cbuf_offset;
            for (uint32_t j = 0; j < n; j++) {
                if (o >= 0x168 && o < 0x568) bit(u.tex, (o - 0x168) / 8 + j);
                else if (o >= 0x20 && o < 0x120) bit(u.tex, (o - 0x20) / 8 + j);
                else u.flags |= DLU_TEX_ANY;
                if (t.has_secondary && t.secondary_cbuf_offset >= 0x568) bit(u.samp, (t.secondary_cbuf_offset - 0x568) / 8 + j);
            }
        }
        for (const auto& im : info.image_descriptors) {
            if (im.handle_program != ~0u || im.cbuf_index != 2 || im.cbuf_offset < 0x120 || im.cbuf_offset >= 0x168) {
                u.flags |= DLU_IMG_ANY;
                continue;
            }
            for (uint32_t j = 0; j < std::max<uint32_t>(im.count, 1) && (im.cbuf_offset - 0x120) / 8 + j < 32; j++) {
                u.img |= 1u << ((im.cbuf_offset - 0x120) / 8 + j);
                if (im.is_written) u.img_written |= 1u << ((im.cbuf_offset - 0x120) / 8 + j);
            }
        }
        for (const auto& c : info.constant_buffer_descriptors) {
            const uint32_t used = c.index < info.constant_buffer_used_sizes.size() ? info.constant_buffer_used_sizes[c.index] : 0;
            if (c.index >= 3 && c.index < 3 + 16) u.ubo |= (uint16_t)(1u << (c.index - 3)), u.ubo_used[c.index - 3] = used;
            else if (c.index == (uint32_t)kRootBank) u.push_used = used;
        }
        // (storage buffers: bank 0's table of the stage, 16 bytes a slot; a pointer from anywhere else reaches any memory)
        static constexpr uint32_t kSsboTable[8] = {0x110, 0x510, 0x410, 0x210, 0x310, 0, 0x670, 0x770};
        const uint32_t base = st.nvn_stage >= 0 && st.nvn_stage < 8 ? kSsboTable[st.nvn_stage] : 0;
        for (const auto& sb : info.storage_buffers_descriptors) {
            if (base && sb.cbuf_index == 0 && sb.cbuf_offset >= base && sb.cbuf_offset < base + 256) {
                for (uint32_t j = 0; j < std::max<uint32_t>(sb.count, 1) && (sb.cbuf_offset - base) / 16 + j < 16; j++) {
                    u.ssbo |= (uint16_t)(1u << ((sb.cbuf_offset - base) / 16 + j));
                    if (sb.is_written) u.ssbo_written |= (uint16_t)(1u << ((sb.cbuf_offset - base) / 16 + j));
                }
            } else {
                u.flags |= sb.is_written ? DLU_GLOBAL_READ | DLU_GLOBAL_WRITE : DLU_GLOBAL_READ;
            }
        }
        if (info.uses_global_memory) u.flags |= DLU_GLOBAL_READ;
        if (info.stores_global_memory) u.flags |= DLU_GLOBAL_WRITE;
        if (st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT)
            for (uint32_t i = 0; i < 16; i++)
                if (info.loads.Generic(i)) u.attrs |= (uint16_t)(1u << i);
        out.push_back(u);
    }
    return true;
}

void shader_task_mesh_draw(const DState& s, bool indirect) {
    const Slot* slot = s.prog->graphics.load(std::memory_order_acquire);
    if (!slot->tm) return;   // (its codes are past the table)
    (indirect ? slot->tm->indirect : slot->tm->direct).fetch_add(1, std::memory_order_relaxed);
}


const DrawProg* shader_pick(const DState& s, const uint8_t color_types[8], const uint8_t attr_types[16], ShaderMiss& why) {
    if (!s.has_prog) return why = SM_NO_PROGRAM, nullptr;
    Slot* slot = slot_of(*s.prog.get());
    if (!slot) return why = SM_NOT_PARSED, nullptr;
    int state = slot->state.load(std::memory_order_acquire);
    if (state == 0) {   // (still queued with the load's programs: this draw needs it now. Read here, or waited for: a draw
                        // the game makes once, such as the pause picture's, has no later frame to be drawn in)
        if (work::run_here(slot->scan)) st_read_here.fetch_add(1, std::memory_order_relaxed);
        // (another slot of its code may still read the family's variants)
        while ((state = slot->state.load(std::memory_order_acquire)) == 0) std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    if (state == 4) return why = SM_TASK_MESH, nullptr;
    if (state != 1) return why = SM_NOT_GRAPHICS, nullptr;
    const uint64_t key = variant_key(*slot, color_types, attr_types);
    if (const DrawProg* v = find_variant(*slot->fam, key)) return check_textures(s, *v), why = SM_NONE, v;
    // (none: translated on a worker, once for these colour and vertex attribute types, and waited for. The console draws
    // every draw, and a draw left out is not always made up for in the next frame: the scene behind the pause menu and the
    // interface's kept pictures are drawn once)
    st_misses.fetch_add(1, std::memory_order_relaxed);
    last_miss_s.store(seconds_since_device(), std::memory_order_relaxed);
    const auto t0 = clk::now();
    const DrawProg* found = nullptr;
    // (a job already on its way may be of another program of the code, which was released before it ran: then this one's own)
    for (bool is_own = false; !found && !is_own;) {
        work::TicketRef ticket = translation(s.prog, key, color_types, attr_types);
        {
            std::lock_guard lk(slot->fam->mu);
            if (slot->fam->failed.count(key)) return why = SM_FAILED, nullptr;
            // (made between the look above and this lock: a translation leaves pending after its variant is published)
            if ((found = find_variant(*slot->fam, key))) return check_textures(s, *found), why = SM_NONE, found;
            const auto [it, made] = slot->fam->pending.try_emplace(key, ticket);
            ticket = it->second, is_own = made;
        }
        if (is_own) st_queued.fetch_add(1, std::memory_order_relaxed), work::push(ticket, work::PW);
        // (another thread's, put in pending a moment ago, may not be queued yet)
        while (!work::wait(ticket)) std::this_thread::yield();
        found = find_variant(*slot->fam, key);
    }
    const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(clk::now() - t0).count();
    st_waits.fetch_add(1, std::memory_order_relaxed), st_wait_ns.fetch_add(ns, std::memory_order_relaxed);
    for (int64_t most = st_wait_max_ns.load(std::memory_order_relaxed); ns > most && !st_wait_max_ns.compare_exchange_weak(most, ns, std::memory_order_relaxed);) {}
    if (found) return check_textures(s, *found), why = SM_NONE, found;
    std::lock_guard lk(slot->fam->mu);
    return why = slot->fam->failed.count(key) ? SM_FAILED : SM_RELEASED, nullptr;
}

// ---- ahead of the draws: a program from its stages' bytes (shader_warm, the game's --precompile) ----
PreResult shader_precompile(const PreStage* st, int n, const uint8_t at[16]) {
    Code codes[6];
    int vs = -1, fs = -1, mesh = -1, task = -1, prim = -1, gs = -1;
    bool other = n > 6;
    for (int i = 0; i < n && i < 6; i++) {
        uint32_t end = 0;
        std::vector<uint8_t> area(st[i].area, st[i].area + st[i].area_n);
        if (!control_end(st[i].ctl, &end) || end != st[i].area_n || !parse_bytes(st[i].ctl, area, codes[i])) {
            logf("direct: precompile: a program's stage %d (NVN stage %u) is not readable", i, (unsigned)st[i].ctl[0x56]);
            return PRE_FAILED;
        }
        const Code& c = codes[i];
        if (c.stage == 5) return compute_precompile(st[i].ctl, st[i].area, st[i].area_n);   // (a compute program: its stage alone)
        if (c.stage == 6) task = i;
        else if (c.header_only) prim = i;
        else if (c.stage == 0) vs = i;
        else if (c.stage == 1) fs = i;
        else if (c.stage == 7) mesh = i;
        else if (c.stage == 2 && gs < 0) gs = i;
        else other = true;
    }
    // (what scan_slot draws: a vertex program with or without a geometry stage, a mesh-only or task+mesh one)
    if (gs >= 0 && (task >= 0 || mesh >= 0)) other = true;
    if (task >= 0 && (mesh < 0 || vs >= 0 || other || codes[task].header_only || codes[mesh].header_only)) return PRE_OTHER;
    const bool is_mesh = mesh >= 0 && vs < 0 && !other;
    if (!is_mesh && (vs < 0 || other || mesh >= 0)) return PRE_OTHER;
    const uint8_t ct[8]{};   // (float targets: every pass the logs saw; another target type is its own variant, made at its draw)
    const Code* fsc = fs >= 0 ? &codes[fs] : nullptr;
    const Code* pc = prim >= 0 ? &codes[prim] : nullptr;
    const Code* gsc = gs >= 0 ? &codes[gs] : nullptr;
    const Code& first = is_mesh ? codes[mesh] : codes[vs];
    const uint64_t key = task >= 0 ? task_mesh_key(codes[task].key, first.key, fsc ? fsc->key : 0, fsc ? fsc->sph : nullptr, pc ? pc->sph : nullptr, ct)
                         : is_mesh ? mesh_key(first.key, fsc ? fsc->key : 0, fsc ? fsc->sph : nullptr, pc ? pc->sph : nullptr, ct)
                                   : graphics_key(first.key, first.sph, fsc ? fsc->key : 0, fsc ? fsc->sph : nullptr, ct, at) ^ (gsc ? hash_bytes("geom", 4, gsc->key) : 0);
    const uint64_t pair = task >= 0 ? pair_key(hash_bytes("task", 4, codes[task].key) ^ hash_bytes("mesh", 4, first.key), fsc ? fsc->key : 0)
                                    : pair_key_of(is_mesh, first.key ^ (gsc ? hash_bytes("geom", 4, gsc->key) : 0), fsc ? fsc->key : 0);
    const size_t want = 1u + (fsc != nullptr) + (task >= 0) + (gsc != nullptr);
    if (fsc && fs_probed(fsc->key)) return PRE_OTHER;   // (debug.fsprobe: made at its draw, never kept)
    disk_init();
    for (const CacheFile::Rec& d : disk.find(pair)) {   // (kept, and this driver has its binaries: nothing to do)
        Variant r;
        if (!disk_read(d, r) || r.d.key != key || r.stages.size() != want) continue;
        bool all = true;
        for (const VStage& s : r.stages) all = all && (!s.object || sobin::has(s.object));
        if (all) return PRE_KEPT;
        break;
    }
    auto v = std::make_unique<Variant>();
    v->d.key = key;
    const bool made = task >= 0 ? translate_task_mesh_variant(*v, codes[task], codes[mesh], pc, fsc, ct)
                      : is_mesh ? translate_mesh_variant(*v, codes[mesh], pc, fsc, ct)
                                : translate_variant(*v, codes[vs], gsc, fsc, ct, at);
    if (!made) return PRE_FAILED;
    v->d.codes[0] = first.key, v->d.codes[1] = fsc ? fsc->key : 0, v->d.codes[2] = pc ? pc->key : gsc ? gsc->key : 0;
    v->d.task_code = task >= 0 ? codes[task].key : 0;
    const bool ok = finish(*v);   // (its objects: compiled from SPIR-V once per driver, their binaries kept)
    give_made(v->d);
    if (!ok) return PRE_FAILED;
    disk_save(*v, pair);
    return PRE_MADE;
}

void shader_cache_index() {
    disk.index_now();
    sobin::index_now();
    compute_cache_index();
}

uint64_t shader_cache_stamp() {
    disk_init();
    sobin::init();
    const sobin::Header h = sobin::want();
    const uint64_t s[2] = {disk_stamp(), compute_cache_stamp()};
    return hash_bytes(&h, sizeof h, hash_bytes(s, sizeof s));
}



}  // namespace vk

// ---- the pieces compute programs share with these (vk_shader_parts.h; vk_compute.cpp) ----
namespace vk::shader_parts {
bool read_stage(const nn::gfx::ShaderStageCode& sd, uint8_t ctl[0xd8], std::vector<uint8_t>& area) { return read_package(sd, ctl, area); }
const Shader::Profile& stage_profile(VkShaderStageFlags stage) { return profile_graphics(stage); }
Shader::HostTranslateInfo translate_info() { return host_info(); }
VkDeviceAddress put_c1(const std::vector<uint8_t>& bytes, uint32_t used) { return c1_put(bytes, used); }
void info_put(std::vector<uint8_t>& o, const Shader::Info& i) { put_info(o, i); }
bool info_get(const uint8_t*& p, const uint8_t* end, Shader::Info& i) {
    Reader r{p, end};
    get_info(r, i);
    p = r.p;
    return !r.bad;
}
uint64_t device_stamp() { return vk::device_stamp(); }
uint64_t object_key(const VkShaderCreateInfoEXT& ci, bool size32) {
    sobin::init();
    return sobin::key_of(ci, size32);
}
std::vector<uint8_t> object_binary(uint64_t key) { return sobin::find(key); }
void object_keep(uint64_t key, VkShaderEXT obj) { sobin::save(key, obj); }
VkShaderEXT object_take(uint64_t key) { return objects::take(key); }
void object_put(uint64_t key, VkShaderEXT object) { objects::put(key, object, 0); }
void object_give_back(VkShaderEXT object) { objects::give_back(object); }
bool object_has(uint64_t key) { return sobin::has(key); }
bool spv_dumps() {
    static const bool on = dbg_value(SET_DBG_SPVDUMP) && *dbg_value(SET_DBG_SPVDUMP);
    return on;
}
void spv_dump(uint64_t key, const std::vector<uint32_t>& spirv) {
    if (!spv_dumps()) return;
    char path[512];
    std::snprintf(path, sizeof path, "%s/%016llx.spv", dbg_value(SET_DBG_SPVDUMP), (unsigned long long)key);
    FILE* const f = std::fopen(path, "wb");
    if (!f) host::Fatal("debug.spvdump: %s cannot be written", path);
    std::fwrite(spirv.data(), 4, spirv.size(), f), std::fclose(f);
}
std::string program_dir() { return exe_dir(); }
uint8_t answer_of(uint32_t handle) { return live_answer(handle); }
uint8_t answer_canonical(uint8_t type, bool dim_fixed, uint8_t desc_type, bool depth_float) {
    return canonical(type, dim_fixed, desc_type, depth_float);
}
}  // namespace vk::shader_parts
