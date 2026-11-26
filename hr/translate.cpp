// Translation (translate.h). Copied, not shared, from renderer/vk_shader.cpp: Code / parse_bytes, Env, make_profile,
// host_info, translate and translate_variant's vertex + fragment path, and finish's interface and shader-object part,
// with the back end's globals (caps, dev, host->depth_minus_w) as the Device's answers and the game's constant depth
// mode. Those regions are stamped for the game's program cache (renderer/meson/shader_stamp.py): moving them out of
// vk_shader.cpp would change the stamps and the cache layout, so they are copied; a change to the translation settings
// there must be made here too.
#include "translate.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <memory>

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
#include "shader_recompiler/ir_opt/oot_visual_workaround.h"
#include "shader_recompiler/object_pool.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/program_header.h"
#include "shader_recompiler/runtime_info.h"
#include "translate_stamp.h"
#include "shader_recompiler/ir_opt/value_probe.h"
#include "../renderer/vk_spv_late.h"

namespace Shader::Optimization {   // (collect_shader_info_pass.cpp: NVN2 compute's storage buffer table, this thread's program)
extern thread_local u32 g_nvn2_compute_ssbo_base;
extern thread_local u32 g_nvn2_compute_ssbo_count;
extern thread_local u32 g_nvn2_compute_layout_end;
}  // namespace Shader::Optimization

namespace hr {

namespace {
std::string g_cache_dir;   // (the on-disk cache's folder: below)
std::atomic<uint64_t> g_hits{0}, g_misses{0}, g_binary_hits{0};
constexpr uint32_t kControlMagic = 0x98761234;
constexpr uint32_t kControlSize = 0xd8;
constexpr uint32_t kAmpereHeader = 128;
constexpr uint32_t kRootBank = 24;   // (a stage's root table: its graphics push constants)
// (OoT's depth mode from its start, runtime/nvn_native.c depth_minus_w: clip z in -w..w, converted in the last stage
// before the rasterizer)
constexpr bool kDepthMinusW = true;

uint64_t fnv(const void* p, size_t n, uint64_t h = 0xcbf29ce484222325ull) {
    const uint8_t* b = (const uint8_t*)p;
    for (size_t i = 0; i < n; i++) h = (h ^ b[i]) * 0x100000001b3ull;
    return h;
}

// ---- a stage's code (vk_shader.cpp Code, parse_bytes) ----
struct Code {
    int stage = -1;
    uint64_t key = 0;
    std::vector<u128> code;
    std::vector<uint8_t> c1;
    uint8_t sph[sizeof(Shader::ProgramHeader)]{};
    // (NVN2's task (6) and mesh (7) stages: control section +0x58 threads 15:0, payload bytes 31:16; +0x60 max primitives
    // 15:0, max vertices 31:16; +0x5f the output topology, 1 points, 3 triangles (vk_shader.cpp mesh_fields))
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
/// The control section's checks and the code area's end (its constants included)
bool control_end(const uint8_t* ctl, uint32_t* end_out) {
    uint32_t magic, len, c1o, end;
    uint16_t st;
    std::memcpy(&magic, ctl, 4), std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&end, ctl + 0x44, 4);
    std::memcpy(&st, ctl + 0x56, 2);
    if (magic != kControlMagic || !len || end > (16u << 20) || c1o > end || len > end || st > 7) return false;
    return *end_out = end, true;
}
bool parse_stage(const StageBinary& s, Code& c, std::string& error, bool mesh_ok = false) {
    uint32_t end = 0;
    if (s.control_size < kControlSize || !control_end(s.control, &end)) return error = "not an NVN2 control section", false;
    if (end > s.code_size) return error = "a code area past its binary", false;
    const uint8_t* ctl = s.control;
    const uint8_t* area = s.code;
    uint32_t len, c1o;
    uint16_t st;
    std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&st, ctl + 0x56, 2);
    c.key = fnv(area, end, fnv(ctl, kControlSize));
    c.stage = st;
    if (st != 0 && st != 1 && !(mesh_ok && (st == 6 || st == 7))) return error = "not a vertex or fragment stage", false;
    mesh_fields(ctl, c);
    std::memcpy(c.sph, area, std::min<size_t>(sizeof c.sph, end));
    if (len <= kAmpereHeader + 16) return error = "a header-only stage", false;
    using Shader::Ampere::Instruction;
    Shader::Ampere::ProgramCaptureState capture;
    for (uint32_t i = 0; kAmpereHeader + (i + 1) * sizeof(Instruction) <= len; i++) {
        Instruction insn;
        std::memcpy(&insn, area + kAmpereHeader + i * sizeof(Instruction), sizeof insn);
        c.code.push_back({uint64_t(insn.words[0]) | uint64_t(insn.words[1]) << 32, uint64_t(insn.words[2]) | uint64_t(insn.words[3]) << 32});
        const auto r = capture.Observe(insn, i);
        if (r == Shader::Ampere::ProgramCaptureState::Result::InvalidTarget) return error = "a branch target outside the program", false;
        if (r == Shader::Ampere::ProgramCaptureState::Result::Complete) break;
    }
    c.c1.assign(area + c1o, area + end);
    return true;
}

// ---- the translator's questions (vk_shader.cpp Env), answered from the stage's code alone ----
class Env final : public Shader::Environment {
public:
    Env(const Code& c, Shader::Stage st) : nvn{c} {
        stage = st;
        start_address = 0;
        std::memcpy(&sph, nvn.sph, sizeof sph);
        local_memory = static_cast<uint32_t>(sph.LocalMemorySize()) + sph.common3.shader_local_memory_crs_size;
        is_proprietary_driver = true;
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

private:
    const Code& nvn;
    uint32_t local_memory = 0;
};

/// SET_MESH_SHADER_A / B and SET_MESH_INIT_SHADER of a mesh program (vk_shader.cpp mesh_registers_of)
std::array<u32, 3> mesh_registers_of(const Code& mesh, const Code* task = nullptr) {
    const uint32_t topology = mesh.topology == 3 ? 4 : mesh.topology == 1 ? 0 : mesh.topology;
    const uint32_t most = std::max(mesh.max_vertices, mesh.max_primitives);
    const uint32_t lines = task ? (task->payload_bytes + 127) / 128 : 0;
    return {(topology & 0xF) | (std::min(most, 0x100u) << 4) | (std::min(most, 0x100u) << 13), std::min(mesh.mesh_threads, 0x3Fu) << 20,
            (task ? std::min(task->mesh_threads, 0x3Fu) : 0u) | (std::min(lines, 0x1FFu) << 12) | (std::min(lines, 0x1FFu) << 22)};
}

// ---- the profile (vk_shader.cpp make_profile, RX_VK_DESC_HEAP_BDA=2) ----
Shader::Profile make_profile(const Device& dev, VkShaderStageFlags stage) {
    {
        using namespace Shader::Backend::SPIRV;
        frag_nan_guard = true;
        position_invariant = dev.props.vendorID != 0x10DE;
    }
    const Caps& caps = dev.caps;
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
    p.warp_size_potentially_larger_than_guest =
        caps.subgroup_size > 32 && (caps.sg32_stages & VK_SHADER_STAGE_ALL_GRAPHICS) != VK_SHADER_STAGE_ALL_GRAPHICS;
    p.lower_left_origin_mode = false;
    p.need_declared_frag_colors = false;
    p.max_subgroup_size = p.warp_size_potentially_larger_than_guest ? caps.subgroup_max : 32;
    p.support_maximal_reconvergence = caps.maximal_reconvergence;
    p.has_broken_spirv_fragment_shuffle = caps.driver_id == VK_DRIVER_ID_AMD_PROPRIETARY;
    p.min_ssbo_alignment = dev.props.limits.minStorageBufferOffsetAlignment;
    p.ssbo_bda = true;
    p.ssbo_bda_check = false;
    p.ssbo_bda_wide = true;
    p.pool_handles = true;
    if (caps.sg32_stages & stage) p.warp_size_potentially_larger_than_guest = false, p.max_subgroup_size = 32;   // (profile_graphics)
    return p;
}
Shader::HostTranslateInfo host_info(const Device& dev) {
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

struct Translation {
    Shader::ObjectPool<Shader::IR::Inst> insts;
    Shader::ObjectPool<Shader::IR::Block> blocks;
    Shader::ObjectPool<Shader::Flow::Block> flow_blocks;
    Shader::IR::Program program;
};
std::unique_ptr<Translation> translate(const Device& dev, Shader::Environment& env, bool one_exit = false) {
    auto t = std::make_unique<Translation>();
    // (a mesh or task program gets one exit: its counts are set there, as the back end translates it)
    Shader::Ampere::Flow::CFG cfg{env, t->flow_blocks, one_exit};
    t->program = Shader::Ampere::TranslateProgram(t->insts, t->blocks, env, cfg, host_info(dev));
    return t;
}

/// The stage's interface from the translator's Info (vk_shader.cpp finish)
void interface_of(const Shader::Info& info, TranslatedStage& st, std::string& skip) {
    st.uses_render_area = info.uses_render_area;
    for (const auto& c : info.constant_buffer_descriptors) {
        if (c.count != 1 && skip.empty()) skip = "a uniform buffer array";
        const uint32_t used = c.index < info.constant_buffer_used_sizes.size() ? info.constant_buffer_used_sizes[c.index] : 0;
        st.cbufs.emplace_back(c.index, c.index == 0 || c.index == 2 || c.index == kRootBank ? std::clamp<uint32_t>((used + 15) & ~15u, 16, 0xA00) : used);
    }
    if (!info.storage_buffers_descriptors.empty() && !info.ssbo_bda && skip.empty()) skip = "storage buffers not by address";
    if (!info.texture_buffer_descriptors.empty() && skip.empty()) skip = "a texel buffer";
    if (!info.image_buffer_descriptors.empty() && skip.empty()) skip = "an image buffer";
    for (uint32_t i = 0; i < 32; i++) {
        if (i < 16 && info.loads.Generic(i)) st.loads |= 1u << i;
        if (info.stores.Generic(i)) st.stores |= 1u << i;
    }
}

/// (a diagnosis: HR_DUMP_SPIRV=<folder> writes each translated stage's SPIR-V as <code key>.spv)
void dump_spirv(uint64_t key, const std::vector<uint32_t>& spirv) {
    static const char* dir = std::getenv("HR_DUMP_SPIRV");
    if (!dir) return;
    char path[512];
    std::snprintf(path, sizeof path, "%s/%016llx.spv", dir, (unsigned long long)key);
    if (FILE* f = std::fopen(path, "wb")) std::fwrite(spirv.data(), 4, spirv.size(), f), std::fclose(f);
}

/// 16-byte aligned storage for driver shader binaries (VK_EXT_shader_object requires it)
struct alignas(16) Chunk16 {
    uint8_t b[16];
};

/// The stage's shader object: from the driver binary kept for it when there is one the driver takes, else from its
/// SPIR-V (its binary then kept at `binary_path`)
bool make_object(Device& dev, const Pool& pool, TranslatedStage& st, const std::vector<uint32_t>& spirv, std::string& error,
                 const std::string& binary_path = {});
bool make_object(Device& dev, const Pool& pool, TranslatedStage& st, const std::vector<uint32_t>& spirv, std::string& error,
                 const std::string& binary_path) {
    dump_spirv(st.key, spirv);
    if (!binary_path.empty()) {   // (the kept binary: 16-byte UUID, u32 version, then the driver's bytes)
        std::vector<uint8_t> b;
        if (FILE* f = std::fopen(binary_path.c_str(), "rb")) {
            std::fseek(f, 0, SEEK_END);
            b.resize((size_t)std::max(0L, std::ftell(f)));
            std::fseek(f, 0, SEEK_SET);
            if (std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
            std::fclose(f);
        }
        uint32_t ver = 0;
        if (b.size() > 20) std::memcpy(&ver, b.data() + 16, 4);
        if (b.size() > 20 && !std::memcmp(b.data(), dev.caps.shader_binary_uuid, 16) && ver == dev.caps.shader_binary_version) {
            VkPipelineShaderStageRequiredSubgroupSizeCreateInfo sz{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
            sz.requiredSubgroupSize = 32;
            VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
            pool.shader_layout(ci);
            ci.stage = st.vk_stage;
            ci.nextStage = st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT || st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT ? VK_SHADER_STAGE_FRAGMENT_BIT : 0;
            if (st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT) ci.flags |= VK_SHADER_CREATE_NO_TASK_SHADER_BIT_EXT;
            ci.codeType = VK_SHADER_CODE_TYPE_BINARY_EXT;
            // (the driver's bytes must be 16-byte aligned, VUID-VkShaderCreateInfoEXT-pCode-08492; the file's 20-byte header
            // leaves them at +20, so they are copied)
            std::vector<Chunk16> code((b.size() - 20 + 15) / 16);
            std::memcpy(code.data(), b.data() + 20, b.size() - 20);
            ci.codeSize = b.size() - 20, ci.pCode = code.data();
            ci.pName = "main";
            if (dev.caps.sg32_stages & st.vk_stage) ci.pNext = &sz;
            if (dev.vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &st.object) == VK_SUCCESS) return g_binary_hits++, true;
            st.object = VK_NULL_HANDLE;
        }
    }
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo sz{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    sz.requiredSubgroupSize = 32;
    VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
    pool.shader_layout(ci);
    ci.stage = st.vk_stage;
    ci.nextStage = st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT || st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT ? VK_SHADER_STAGE_FRAGMENT_BIT : 0;
    if (st.vk_stage == VK_SHADER_STAGE_MESH_BIT_EXT) ci.flags |= VK_SHADER_CREATE_NO_TASK_SHADER_BIT_EXT;
    ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
    ci.codeSize = spirv.size() * 4, ci.pCode = spirv.data();
    ci.pName = "main";
    if (dev.caps.sg32_stages & st.vk_stage) ci.pNext = &sz;
    const VkResult r = dev.vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &st.object);
    if (r != VK_SUCCESS) return error = "shader object not made (" + std::to_string((int)r) + ")", false;
    size_t n = 0;
    if (!binary_path.empty() && dev.vkGetShaderBinaryDataEXT(dev.device, st.object, &n, nullptr) == VK_SUCCESS && n) {
        uint8_t head[20];
        std::memcpy(head, dev.caps.shader_binary_uuid, 16);
        std::memcpy(head + 16, &dev.caps.shader_binary_version, 4);
        std::vector<Chunk16> code((n + 15) / 16);   // (pData must be 16-byte aligned, VUID-vkGetShaderBinaryDataEXT-pData-08499)
        if (dev.vkGetShaderBinaryDataEXT(dev.device, st.object, &n, code.data()) == VK_SUCCESS) {
            const std::string tmp = binary_path + ".tmp";
            if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
                const bool ok = std::fwrite(head, 1, 20, f) == 20 && std::fwrite(code.data(), 1, n, f) == n;
                if (std::fclose(f) == 0 && ok) std::rename(tmp.c_str(), binary_path.c_str());
            }
        }
    }
    return true;
}
}  // namespace

// ---- the on-disk cache of translations (set_translation_cache): one file a program, by its stages' code keys, the
// colour target classes, the device's answers the profile reads and the translation stamp (the translator's and this
// file's sources, the compiler and flags: gen_stamp.py) ----
namespace {
constexpr uint64_t kCacheMagic = 0x3130305650534852ull;   // ("HRSPV001")

uint64_t cache_key(const Device& dev, uint64_t vs, uint64_t fs, const uint8_t color_types[8]) {
    const Caps& c = dev.caps;
    struct {
        uint64_t stamp, vs, fs;
        uint8_t colors[8];
        uint32_t sg32, sg, sgmax, driver, vendor, reconv;
        uint64_t ssbo_align;
    } k{HR_TRANSLATE_STAMP, vs, fs, {}, c.sg32_stages, c.subgroup_size, c.subgroup_max, (uint32_t)c.driver_id, dev.props.vendorID,
        c.maximal_reconvergence, dev.props.limits.minStorageBufferOffsetAlignment};
    std::memcpy(k.colors, color_types, 8);
    return fnv(&k, sizeof k);
}
std::string cache_path(uint64_t key) {
    char b[32];
    std::snprintf(b, sizeof b, "/%016llx.spv2", (unsigned long long)key);
    return g_cache_dir + b;
}
template <class T> void put(std::vector<uint8_t>& o, const T& v) { o.insert(o.end(), (const uint8_t*)&v, (const uint8_t*)&v + sizeof v); }
void put_bytes(std::vector<uint8_t>& o, const void* p, size_t n) {
    put(o, (uint32_t)n);
    o.insert(o.end(), (const uint8_t*)p, (const uint8_t*)p + n);
}
void put_stage(std::vector<uint8_t>& o, const TranslatedStage& st, const std::vector<uint32_t>& spirv) {
    put(o, st.key), put(o, st.loads), put(o, st.stores), put(o, (uint8_t)st.uses_render_area);
    put(o, (uint32_t)st.cbufs.size());
    for (const auto& [b, u] : st.cbufs) put(o, b), put(o, u);
    put_bytes(o, st.c1.data(), st.c1.size());
    put_bytes(o, spirv.data(), spirv.size() * 4);
}
struct In {
    const uint8_t *p, *end;
    template <class T> bool get(T& v) {
        if (end - p < (ptrdiff_t)sizeof v) return false;
        std::memcpy(&v, p, sizeof v), p += sizeof v;
        return true;
    }
    template <class V> bool get_bytes(V& v) {
        uint32_t n;
        if (!get(n) || end - p < (ptrdiff_t)n || n % sizeof(v[0])) return false;
        v.resize(n / sizeof(v[0]));
        std::memcpy(v.data(), p, n), p += n;
        return true;
    }
};
bool get_stage(In& in, TranslatedStage& st, std::vector<uint32_t>& spirv) {
    uint8_t ra;
    uint32_t n;
    if (!in.get(st.key) || !in.get(st.loads) || !in.get(st.stores) || !in.get(ra) || !in.get(n) || n > 64) return false;
    st.uses_render_area = ra;
    st.cbufs.resize(n);
    for (auto& [b, u] : st.cbufs)
        if (!in.get(b) || !in.get(u)) return false;
    return in.get_bytes(st.c1) && in.get_bytes(spirv);
}
}  // namespace

void set_translation_cache(const std::string& dir) {
    g_cache_dir = dir;
    if (!dir.empty()) std::filesystem::create_directories(dir);
}
void translation_cache_stats(uint64_t& hits, uint64_t& misses, uint64_t& binaries) {
    hits = g_hits, misses = g_misses, binaries = g_binary_hits;
}

uint64_t stage_key(const StageBinary& s) {
    uint32_t end = 0;
    if (s.control_size < kControlSize || !control_end(s.control, &end) || end > s.code_size) return 0;
    return fnv(s.code, end, fnv(s.control, kControlSize));
}

/// (a diagnosis, the shader value probe (shader_recompiler/ir_opt/value_probe.h): HR_FSPROBE=<fs key>:<N>=<opcode>[,...] writes
/// up to three IR values of that fragment stage to colour target 0 in every draw of it; HR_FSPROBE_IR=<file> also writes the stage's IR
/// before the probe (IR::DumpProgram, the numbering N is in). The probed program is not read from or written to the cache)
struct FsProbe {
    bool on = false;
    uint64_t key = 0;
    std::vector<Shader::Optimization::ProbeValue> values;
};
const FsProbe& fs_probe() {
    static const FsProbe p = [] {
        FsProbe f;
        if (const char* s = std::getenv("HR_FSPROBE")) {
            f.on = Shader::Optimization::ParseValueProbe(s, f.key, f.values);
            if (!f.on) std::fprintf(stderr, "hr: HR_FSPROBE=%s: not <fs key hex>:<N>=<opcode>[,<N>=<opcode>[,...]]\n", s);
        }
        return f;
    }();
    return p;
}
/// The probe on a fragment stage whose key is the probe's: HR_FSPROBE_IR first, then the probe, its result logged
void apply_fs_probe(Shader::IR::Program& fs, uint64_t fs_key, uint64_t first_key, const uint8_t color_types[8]) {
    if (const char* path = std::getenv("HR_FSPROBE_IR"))
        if (FILE* f = std::fopen(path, "w")) {
            const std::string ir = Shader::IR::DumpProgram(fs);
            std::fwrite(ir.data(), 1, ir.size(), f), std::fclose(f);
        }
    const std::string what = Shader::Optimization::ApplyValueProbe(fs, fs_probe().values);
    std::fprintf(stderr, "hr: HR_FSPROBE: fs %016llx (with %016llx, colour 0 type %u): %s\n", (unsigned long long)fs_key,
                 (unsigned long long)first_key, color_types[0], what.c_str());
}

bool translate_program(Device& dev, const Pool& pool, const StageBinary& vsb, const StageBinary& fsb, const uint8_t color_types[8],
                       Program& out, std::string& error) {
    std::vector<uint32_t> vs_spirv, fs_spirv;
    const bool probed = fs_probe().on && stage_key(fsb) == fs_probe().key;
    if (const char* dir = std::getenv("ZOO_DUMP_STAGES"))   // (ZOO_DUMP_STAGES=DIR: each translated stage as DIR/<code key>.bin, the 0xd8 control bytes then the code, for
        // work/handover/tools/stagetool.cpp)
        for (const StageBinary* sb : {&vsb, &fsb}) {
            char path[512];
            std::snprintf(path, sizeof path, "%s/%016llx.bin", dir, (unsigned long long)stage_key(*sb));
            if (FILE* f = std::fopen(path, "wb")) {
                std::fwrite(sb->control, 1, std::min<uint32_t>(sb->control_size, kControlSize), f), std::fwrite(sb->code, 1, sb->code_size, f), std::fclose(f);
            }
        }
    const uint64_t ck = g_cache_dir.empty() || probed ? 0 : cache_key(dev, stage_key(vsb), stage_key(fsb), color_types);
    if (ck) {   // (a kept translation: its interface and SPIR-V)
        std::vector<uint8_t> b;
        if (FILE* f = std::fopen(cache_path(ck).c_str(), "rb")) {
            std::fseek(f, 0, SEEK_END);
            b.resize((size_t)std::max(0L, std::ftell(f)));
            std::fseek(f, 0, SEEK_SET);
            if (std::fread(b.data(), 1, b.size(), f) != b.size()) b.clear();
            std::fclose(f);
        }
        In in{b.data(), b.data() + b.size()};
        uint64_t magic = 0;
        std::vector<char> skip;
        if (!b.empty() && in.get(magic) && magic == kCacheMagic && get_stage(in, out.vs, vs_spirv) && get_stage(in, out.fs, fs_spirv) &&
            in.get_bytes(skip)) {
            out.skip.assign(skip.begin(), skip.end());
            out.vs.nvn_stage = 0, out.vs.vk_stage = VK_SHADER_STAGE_VERTEX_BIT;
            out.fs.nvn_stage = 1, out.fs.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT;
            g_hits++;
            if (!make_object(dev, pool, out.vs, vs_spirv, error, cache_path(ck) + ".vs") ||
                !make_object(dev, pool, out.fs, fs_spirv, error, cache_path(ck) + ".fs")) {
                destroy_program(dev, out);
                return false;
            }
            return true;
        }
        out = Program{};
        vs_spirv.clear(), fs_spirv.clear();
    }
    g_misses++;
    Code vsc, fsc;
    if (!parse_stage(vsb, vsc, error) || !parse_stage(fsb, fsc, error)) return false;
    if (vsc.stage != 0 || fsc.stage != 1) return error = "not a vertex + fragment program", false;
    try {
        Env vs_env{vsc, Shader::Stage::VertexB};
        auto vs = translate(dev, vs_env);
        Shader::RuntimeInfo vrt{};
        if (!vs->program.info.stores[Shader::IR::Attribute::PointSize]) vrt.fixed_state_point_size = 1.0f;
        vrt.vertex_formats_pushed = true;   // (the attributes' formats: the draw's push data)
        vrt.previous_stage_stores.mask.set();
        vrt.convert_depth_mode = kDepthMinusW;
        Shader::Backend::Bindings vb{};
        vs_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_VERTEX_BIT), vrt, vs->program, vb);
        out.vs.nvn_stage = 0, out.vs.vk_stage = VK_SHADER_STAGE_VERTEX_BIT, out.vs.key = vsc.key, out.vs.c1 = vsc.c1;
        interface_of(vs->program.info, out.vs, out.skip);

        Env fs_env{fsc, Shader::Stage::Fragment};
        auto fs = translate(dev, fs_env);
        Shader::RuntimeInfo frt{};
        frt.fragment_inputs_pushed = true;   // (which generics the stage before writes: the draw's push data)
        frt.previous_stage_stores.mask.set();
        uint32_t float_targets = 0;
        for (int i = 0; i < 8; i++) {
            frt.color_output_types[i] = static_cast<Shader::AttributeType>(color_types[i]);
            if (frt.color_output_types[i] == Shader::AttributeType::Float) float_targets |= 1u << i;
        }
        if (probed) apply_fs_probe(fs->program, fsc.key, vsc.key, color_types);
        Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
        Shader::Backend::Bindings fb{};
        fs_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_FRAGMENT_BIT), frt, fs->program, fb);
        out.fs.nvn_stage = 1, out.fs.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT, out.fs.key = fsc.key, out.fs.c1 = fsc.c1;
        interface_of(fs->program.info, out.fs, out.skip);
    } catch (const std::exception& e) {
        error = std::string("not translated: ") + e.what();
        return false;
    }
    if (ck) {   // (kept: written to a temporary name, then renamed, so a reader never sees half a file)
        std::vector<uint8_t> o;
        put(o, kCacheMagic);
        put_stage(o, out.vs, vs_spirv), put_stage(o, out.fs, fs_spirv);
        put_bytes(o, out.skip.data(), out.skip.size());
        const std::string path = cache_path(ck), tmp = path + ".tmp";
        if (FILE* f = std::fopen(tmp.c_str(), "wb")) {
            const bool ok = std::fwrite(o.data(), 1, o.size(), f) == o.size();
            if (std::fclose(f) == 0 && ok) std::rename(tmp.c_str(), path.c_str());
        }
    }
    const std::string base = ck ? cache_path(ck) : std::string();
    if (!make_object(dev, pool, out.vs, vs_spirv, error, ck ? base + ".vs" : base) ||
        !make_object(dev, pool, out.fs, fs_spirv, error, ck ? base + ".fs" : base)) {
        destroy_program(dev, out);
        return false;
    }
    return true;
}

bool translate_mesh_program(Device& dev, const Pool& pool, const StageBinary* tsb, const StageBinary& msb, const StageBinary& fsb,
                            const uint8_t color_types[8], Program& out, std::string& error) {
    out = Program{};
    if (!dev.caps.mesh) return error = "the device has no mesh shaders", false;
    Code tc, mc, fc;
    if ((tsb && !parse_stage(*tsb, tc, error, true)) || !parse_stage(msb, mc, error, true) || !parse_stage(fsb, fc, error)) return false;
    if ((tsb && tc.stage != 6) || mc.stage != 7 || fc.stage != 1) return error = "not a [task +] mesh + fragment program", false;
    if (const char* dir = std::getenv("ZOO_DUMP_STAGES"))   // (as translate_program's: the stages for stagetool / meshtool)
        for (const StageBinary* sb : {tsb, &msb, &fsb}) {
            if (!sb) continue;
            char path[512];
            std::snprintf(path, sizeof path, "%s/%016llx.bin", dir, (unsigned long long)stage_key(*sb));
            if (FILE* f = std::fopen(path, "wb")) {
                std::fwrite(sb->control, 1, std::min<uint32_t>(sb->control_size, kControlSize), f), std::fwrite(sb->code, 1, sb->code_size, f), std::fclose(f);
            }
        }
    std::vector<uint32_t> ms_spirv, fs_spirv, ts_spirv;
    try {
        const std::array<u32, 3> regs = mesh_registers_of(mc, tsb ? &tc : nullptr);
        std::unique_ptr<Translation> ts;
        if (tsb) {
            Env tenv{tc, Shader::Stage::Task};
            tenv.set_mesh(regs, nullptr);
            ts = translate(dev, tenv, true);
            out.task_threads = ts->program.workgroup_size[0];
            if (out.task_threads == 0 || out.task_threads > 256)   // (a map entry holds the index in its task in 8 bits)
                return error = "a task stage of " + std::to_string(out.task_threads) + " threads", false;
            out.task_payload_words = ts->program.mesh.payload_words;
        }
        Env menv{mc, Shader::Stage::Mesh};
        menv.set_mesh(regs, nullptr);
        auto ms = translate(dev, menv, true);
        Shader::RuntimeInfo mrt{};
        if (ts) mrt.previous_stage_stores = ts->program.info.stores;
        else mrt.previous_stage_stores.mask.set();
        mrt.convert_depth_mode = kDepthMinusW;
        mrt.mesh_without_task = true;
        mrt.task_buffer = tsb != nullptr;
        Shader::Backend::Bindings mb{};
        ms_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_MESH_BIT_EXT), mrt, ms->program, mb);
        // (the back end's register-pressure pass on every mesh stage, as renderer/vk_shader.cpp schedule_late runs it
        // (docs/direct/spv-late.md): the translator's order can hold enough values to spill, and a spilling mesh stage
        // loses the device on this GPU (docs/direct/task-mesh.md))
        hsd::spv_schedule_late(ms_spirv);
        out.ms.nvn_stage = 7, out.ms.vk_stage = VK_SHADER_STAGE_MESH_BIT_EXT, out.ms.key = mc.key, out.ms.c1 = mc.c1;
        interface_of(ms->program.info, out.ms, out.skip);

        Env fs_env{fc, Shader::Stage::Fragment};
        auto fs = translate(dev, fs_env);
        Shader::RuntimeInfo frt{};
        frt.previous_stage_stores = ms->program.info.stores;
        for (const u32 line : ms->program.mesh.primitive_lines) {   // (its per-primitive generics: Eden's MakeRuntimeInfo)
            const auto attribute = static_cast<Shader::IR::Attribute>(line);
            if (Shader::IR::IsGeneric(attribute)) frt.per_primitive_generics.set(Shader::IR::GenericAttributeIndex(attribute));
        }
        if (ms->program.mesh.topology == 0)   // (points: a generic the fragment stage reads and the mesh stage never writes)
            for (size_t i = 0; i < Shader::IR::NUM_GENERICS; i++)
                if (fs->program.info.loads.Generic(i) && !ms->program.info.stores.Generic(i)) frt.point_coord_generics.set(i);
        uint32_t float_targets = 0;
        for (int i = 0; i < 8; i++) {
            frt.color_output_types[i] = static_cast<Shader::AttributeType>(color_types[i]);
            if (frt.color_output_types[i] == Shader::AttributeType::Float) float_targets |= 1u << i;
        }
        if (fs_probe().on && fc.key == fs_probe().key) apply_fs_probe(fs->program, fc.key, mc.key, color_types);
        Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
        Shader::Backend::Bindings fb{};
        fs_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_FRAGMENT_BIT), frt, fs->program, fb);
        out.fs.nvn_stage = 1, out.fs.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT, out.fs.key = fc.key, out.fs.c1 = fc.c1;
        interface_of(fs->program.info, out.fs, out.skip);

        if (ts) {
            Shader::RuntimeInfo trt{};
            trt.previous_stage_stores.mask.set();
            trt.mesh_fallback = true;
            trt.task_buffer = true;
            Shader::Backend::Bindings tb{};
            ts_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_COMPUTE_BIT), trt, ts->program, tb);
            out.ts.nvn_stage = 6, out.ts.vk_stage = VK_SHADER_STAGE_COMPUTE_BIT, out.ts.key = tc.key, out.ts.c1 = tc.c1;
            interface_of(ts->program.info, out.ts, out.skip);
        }
    } catch (const std::exception& e) {
        return error = std::string("not translated: ") + e.what(), false;
    }
    out.mesh = true, out.task = tsb != nullptr;
    if (!make_object(dev, pool, out.ms, ms_spirv, error) || !make_object(dev, pool, out.fs, fs_spirv, error) ||
        (out.task && !make_object(dev, pool, out.ts, ts_spirv, error))) {
        destroy_program(dev, out);
        return false;
    }
    return true;
}

// ---- compute (renderer/vk_compute.cpp parse_code, Env, translate_variant, finish) ----
namespace {
struct ComputeCode {
    uint64_t key = 0;
    std::vector<u128> code;
    std::vector<uint8_t> c1;
    uint32_t local[3] = {}, shared = 0, local_mem = 0;
    const ComputeProgram* lay = nullptr;
};
class ComputeEnv final : public Shader::Environment {
public:
    ComputeEnv(const ComputeCode& c, const std::function<bool(uint64_t)>& integer) : nvn{c}, integer{integer} {
        stage = Shader::Stage::Compute;
        start_address = 0;
        is_proprietary_driver = true;
    }
    u64 ReadInstruction(u32 address) override { throw Shader::LogicError("a 64-bit instruction read at {:#x}", address); }
    u128 ReadInstruction128(u32 address) override {
        if (address % 16 || address / 16 >= nvn.code.size()) throw Shader::RuntimeError("instruction read past the program at {:#x}", address);
        return nvn.code[address / 16];
    }
    u32 ReadCbufValue(u32 index, u32 offset) override {
        uint32_t v = 0;
        if (index == 1 && (size_t)offset + 4 <= nvn.c1.size()) std::memcpy(&v, nvn.c1.data() + offset, 4);
        return v;
    }
    Shader::TextureType ReadTextureType(u32) override { return Shader::TextureType::Color2D; }
    Shader::TexturePixelFormat ReadTexturePixelFormat(u32) override { return Shader::TexturePixelFormat{}; }
    bool IsTexturePixelFormatInteger(u32) override { return false; }
    bool IntegerFromUse() const override { return true; }
    bool IntegerChoice(u64 key) override {   // (the variant of the bound textures; none: the back end's first, all floats)
        mixed.push_back(key);
        return integer && integer(key);
    }
    std::vector<uint64_t> mixed;
    u32 ReadViewportTransformState() override { return 1; }
    u32 TextureBoundBuffer() const override { return 0; }   // (NVN2 compute: c0)
    u32 LocalMemorySize() const override { return nvn.local_mem; }
    u32 SharedMemorySize() const override { return nvn.shared; }
    std::array<u32, 3> WorkgroupSize() const override {
        return {std::max(1u, nvn.local[0]), std::max(1u, nvn.local[1]), std::max(1u, nvn.local[2])};
    }
    bool HasHLEMacroState() const override { return true; }   // (the grid's words: GetReplaceConstBuffer)
    bool HasNativeInstructions() const override { return true; }
    bool IsNativeProgram() const override { return true; }
    bool IsCbufStorageBufferPointer(u32 index, u32 offset) override {
        const uint32_t base = nvn.lay->ssbo_at();
        return index == 0 && offset >= base && offset < base + 16 * nvn.lay->ssbo && (offset - base) % 16 == 0;
    }
    std::optional<Shader::ReplaceConstant> GetReplaceConstBuffer(u32 bank, u32 offset) override {
        if (bank != 0) return std::nullopt;
        switch (offset) {
        case 0x0: return Shader::ReplaceConstant::NumWorkgroupsX;
        case 0x4: return Shader::ReplaceConstant::NumWorkgroupsY;
        case 0x8: return Shader::ReplaceConstant::NumWorkgroupsZ;
        default: return std::nullopt;
        }
    }
    void Dump(u64, u64) override {}

private:
    const ComputeCode& nvn;
    const std::function<bool(uint64_t)>& integer;
};
}  // namespace

namespace {
/// ZOO-ONLY: the float atomic adds of a compute program into per-subgroup slots (translate.h translate_compute)
bool order_float_adds(Shader::IR::Program& prog, const uint32_t local[3], uint32_t slot_bytes, ComputeProgram& out, std::string& why) {
    using namespace Shader;
    int binding = -1;
    for (IR::Block* b : prog.blocks)
        for (IR::Inst& i : b->Instructions()) {
            const IR::Opcode op = i.GetOpcode();
            if (op == IR::Opcode::GlobalAtomicAddF32 || op == IR::Opcode::GlobalAtomicAddF16x2 || op == IR::Opcode::GlobalAtomicAddF32x2 ||
                op == IR::Opcode::StorageAtomicAddF16x2 || op == IR::Opcode::StorageAtomicAddF32x2)
                return why = std::string("a float add the slots do not take: ") + std::string(IR::NameOf(op)), false;
            if (op != IR::Opcode::StorageAtomicAddF32) continue;
            if (!i.Arg(0).IsImmediate()) return why = "a float add on a dynamic binding", false;
            if (binding >= 0 && binding != (int)i.Arg(0).U32()) return why = "float adds on two bindings", false;
            binding = (int)i.Arg(0).U32();
        }
    if (binding < 0) return why = "no float add", false;
    for (IR::Block* b : prog.blocks)
        for (IR::Inst& i : b->Instructions()) {
            const IR::Opcode op = i.GetOpcode();
            const std::string_view name = IR::NameOf(op);
            const bool storage = name.starts_with("LoadStorage") || name.starts_with("WriteStorage") || name.starts_with("StorageAtomic");
            if (storage && op != IR::Opcode::StorageAtomicAddF32 && (!i.Arg(0).IsImmediate() || (int)i.Arg(0).U32() == binding))
                return why = std::string("the adds' storage is also touched by ") + std::string(name), false;
        }
    const uint32_t threads = local[0] * local[1] * local[2], per_group = (threads + 31) / 32;
    uint32_t n = 0;
    for (IR::Block* b : prog.blocks)
        for (IR::Inst& i : b->Instructions()) {
            if (i.GetOpcode() != IR::Opcode::StorageAtomicAddF32) continue;
            IR::IREmitter ir{*b, IR::Block::InstructionList::s_iterator_to(i)};
            const IR::U32 wg = ir.IAdd(ir.WorkgroupIdX(), ir.IMul(ir.NumWorkgroups(0), ir.IAdd(ir.WorkgroupIdY(), ir.IMul(ir.NumWorkgroups(1), ir.WorkgroupIdZ()))));
            const IR::U32 li = ir.IAdd(ir.LocalInvocationIdX(), ir.IMul(ir.Imm32(local[0]), ir.IAdd(ir.LocalInvocationIdY(), ir.IMul(ir.Imm32(local[1]), ir.LocalInvocationIdZ()))));
            const IR::U32 slot = ir.IAdd(ir.IMul(wg, ir.Imm32(per_group)), ir.ShiftRightLogical(li, ir.Imm32(5)));
            i.SetArg(1, ir.IAdd(IR::U32{i.Arg(1)}, ir.IMul(slot, ir.Imm32(slot_bytes))));
            n++;
        }
    prog.info.uses_workgroup_id = prog.info.uses_num_workgroups = prog.info.uses_local_invocation_id = true;   // (the slot's inputs)
    out.slot_bytes = slot_bytes, out.slots_per_group = per_group, out.ordered_adds = n, out.ordered_binding = binding;
    return true;
}
}  // namespace

bool translate_compute(Device& dev, const Pool& pool, const StageBinary& csb, ComputeProgram& out, std::string& error,
                       const std::function<bool(uint64_t)>& integer, uint32_t ordered_adds) {
    out = ComputeProgram{};
    uint32_t end = 0;
    if (csb.control_size < kControlSize || !control_end(csb.control, &end)) return error = "not an NVN2 control section", false;
    if (const char* dir = std::getenv("ZOO_DUMP_STAGES")) {   // (as translate_program's: the stage for stagetool)
        char path[512];
        std::snprintf(path, sizeof path, "%s/%016llx.bin", dir, (unsigned long long)stage_key(csb));
        if (FILE* f = std::fopen(path, "wb")) std::fwrite(csb.control, 1, kControlSize, f), std::fwrite(csb.code, 1, csb.code_size, f), std::fclose(f);
    }
    if (end > csb.code_size) return error = "a code area past its binary", false;
    const uint8_t* ctl = csb.control;
    uint32_t len, c1o;
    uint16_t st;
    std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&st, ctl + 0x56, 2);
    if (st != 5) return error = "not a compute stage", false;
    out.ubo = ctl[0xb1], out.ssbo = ctl[0xb2], out.tex = ctl[0xb3], out.img = ctl[0xb6];
    out.push = ((uint32_t)ctl[0xa9] * 4 + 15) & ~15u;
    ComputeCode c;
    c.lay = &out;
    c.key = fnv(csb.code, end, fnv(ctl, kControlSize));
    using Shader::Ampere::Instruction;
    Shader::Ampere::ProgramCaptureState capture;
    for (uint32_t i = 0; (i + 1) * sizeof(Instruction) <= len && (i + 1) * sizeof(Instruction) <= end; i++) {
        Instruction insn;
        std::memcpy(&insn, csb.code + i * sizeof(Instruction), sizeof insn);
        c.code.push_back({uint64_t(insn.words[0]) | uint64_t(insn.words[1]) << 32, uint64_t(insn.words[2]) | uint64_t(insn.words[3]) << 32});
        const auto r = capture.Observe(insn, i);
        if (r == Shader::Ampere::ProgramCaptureState::Result::InvalidTarget) return error = "a branch target outside the program", false;
        if (r == Shader::Ampere::ProgramCaptureState::Result::Complete) break;
    }
    c.c1.assign(csb.code + c1o, csb.code + end);
    std::memcpy(c.local, ctl + 0x58, 12);
    std::memcpy(&c.shared, ctl + 0x64, 4);
    std::memcpy(&c.local_mem, ctl + 0x68, 4);
    std::memcpy(out.local, c.local, sizeof out.local);
    std::vector<uint32_t> spirv;
    try {
        ComputeEnv env{c, integer};
        Shader::Optimization::g_nvn2_compute_ssbo_base = out.ssbo ? out.ssbo_at() : 0;
        Shader::Optimization::g_nvn2_compute_ssbo_count = out.ssbo ? out.ssbo : 16;
        Shader::Optimization::g_nvn2_compute_layout_end = 0;   // (no 0x880 pointer table: global memory by address)
        struct Reset {
            ~Reset() {
                Shader::Optimization::g_nvn2_compute_ssbo_base = 0, Shader::Optimization::g_nvn2_compute_ssbo_count = 16;
                Shader::Optimization::g_nvn2_compute_layout_end = 0;
            }
        } reset;
        auto t = translate(dev, env);
        if (ordered_adds) {
            std::string why;
            if (!order_float_adds(t->program, c.local, ordered_adds, out, why)) return error = "ordered float adds: " + why, false;
        }
        Shader::RuntimeInfo rt{};
        Shader::Backend::Bindings bindings{};
        spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_COMPUTE_BIT), rt, t->program, bindings);
        const Shader::Info& info = t->program.info;
        out.mixed = env.mixed;
        std::string skip;
        interface_of(info, out.cs, skip);
        if (info.uses_cooperative_matrix && skip.empty()) skip = "cooperative matrices";
        if (!skip.empty()) return error = "cannot be dispatched: " + skip, false;
        const uint32_t used = info.constant_buffer_used_sizes.empty() ? 0 : info.constant_buffer_used_sizes[0];
        out.bank_bytes = std::clamp<uint32_t>((std::max(used, out.end()) + 15) & ~15u, 16, 0x1000);
    } catch (const std::exception& e) {
        return error = std::string("not translated: ") + e.what(), false;
    }
    out.cs.nvn_stage = 5, out.cs.vk_stage = VK_SHADER_STAGE_COMPUTE_BIT, out.cs.key = c.key, out.cs.c1 = c.c1;
    return make_object(dev, pool, out.cs, spirv, error);
}

void destroy_compute(Device& dev, ComputeProgram& p) {
    if (p.cs.object) dev.vkDestroyShaderEXT(dev.device, p.cs.object, nullptr), p.cs.object = VK_NULL_HANDLE;
}

void destroy_program(Device& dev, Program& p) {
    for (TranslatedStage* s : {&p.vs, &p.fs, &p.ms, &p.ts})
        if (s->object) dev.vkDestroyShaderEXT(dev.device, s->object, nullptr), s->object = VK_NULL_HANDLE;
}

const Program* ProgramCache::get(Device& dev, const Pool& pool, const ShadingModel& sm, uint32_t program, bool& fresh, std::string& why) {
    fresh = false;
    for (const auto& e : programs_)
        if (e->sm == &sm && e->program == program) return why = e->why, e->why.empty() ? &e->p : nullptr;
    fresh = true;
    auto e = std::make_unique<Entry>();
    e->sm = &sm, e->program = program;
    const std::vector<StageBinary> stages = sm.stages(program);
    const uint8_t color_types[8] = {};   // (every target float)
    const bool mesh = !stages.empty() && stages.back().nvn_stage == 7;
    if (mesh && stages.size() >= 2 && stages.size() <= 3 && stages[0].nvn_stage == 1) {   // (fragment, [task,] mesh: sorted by NVN stage)
        if (!translate_mesh_program(dev, pool, stages.size() == 3 ? &stages[1] : nullptr, stages.back(), stages[0], color_types, e->p, e->why)) {
            if (e->why.empty()) e->why = "not translated";
        } else if (!e->p.skip.empty()) {
            e->why = e->p.skip;
            destroy_program(dev, e->p);
        }
    } else if (stages.size() != 2) e->why = "not two stages";
    else if (!translate_program(dev, pool, stages[0], stages[1], color_types, e->p, e->why)) {
        if (e->why.empty()) e->why = "not translated";
    } else if (!e->p.skip.empty()) {
        e->why = e->p.skip;
        destroy_program(dev, e->p);
    }
    why = e->why;
    programs_.push_back(std::move(e));
    return why.empty() ? &programs_.back()->p : nullptr;
}

void ProgramCache::clear(Device& dev) {
    for (auto& e : programs_) destroy_program(dev, e->p);
    programs_.clear();
}

}  // namespace hr
