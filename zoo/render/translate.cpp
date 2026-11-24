// Translation (translate.h). Copied, not shared, from renderer/vk_shader.cpp: Code / parse_bytes, Env, make_profile,
// host_info, translate and translate_variant's vertex + fragment path, and finish's interface and shader-object part,
// with the back end's globals (caps, dev, host->depth_minus_w) as the Device's answers and the game's constant depth
// mode. Those regions are stamped for the game's program cache (renderer/meson/shader_stamp.py): moving them out of
// vk_shader.cpp would change the stamps and the cache layout, so they are copied; a change to the translation settings
// there must be made here too (docs/graphics/zoo.md).
#include "translate.h"

#include <algorithm>
#include <cstring>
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

namespace hr {

namespace {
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
};
/// The control section's checks and the code area's end (its constants included)
bool control_end(const uint8_t* ctl, uint32_t* end_out) {
    uint32_t magic, len, c1o, end;
    uint16_t st;
    std::memcpy(&magic, ctl, 4), std::memcpy(&len, ctl + 0x38, 4), std::memcpy(&c1o, ctl + 0x40, 4), std::memcpy(&end, ctl + 0x44, 4);
    std::memcpy(&st, ctl + 0x56, 2);
    if (magic != kControlMagic || !len || end > (16u << 20) || c1o > end || len > end || st > 7) return false;
    return *end_out = end, true;
}
bool parse_stage(const StageBinary& s, Code& c, std::string& error) {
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
    if (st != 0 && st != 1) return error = "not a vertex or fragment stage", false;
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

private:
    const Code& nvn;
    uint32_t local_memory = 0;
};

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
std::unique_ptr<Translation> translate(const Device& dev, Env& env) {
    auto t = std::make_unique<Translation>();
    Shader::Ampere::Flow::CFG cfg{env, t->flow_blocks, false};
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

bool make_object(Device& dev, const Pool& pool, TranslatedStage& st, const std::vector<uint32_t>& spirv, std::string& error) {
    VkPipelineShaderStageRequiredSubgroupSizeCreateInfo sz{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_REQUIRED_SUBGROUP_SIZE_CREATE_INFO};
    sz.requiredSubgroupSize = 32;
    VkShaderCreateInfoEXT ci{VK_STRUCTURE_TYPE_SHADER_CREATE_INFO_EXT};
    pool.shader_layout(ci);
    ci.stage = st.vk_stage;
    ci.nextStage = st.vk_stage == VK_SHADER_STAGE_VERTEX_BIT ? VK_SHADER_STAGE_FRAGMENT_BIT : 0;
    ci.codeType = VK_SHADER_CODE_TYPE_SPIRV_EXT;
    ci.codeSize = spirv.size() * 4, ci.pCode = spirv.data();
    ci.pName = "main";
    if (dev.caps.sg32_stages & st.vk_stage) ci.pNext = &sz;
    const VkResult r = dev.vkCreateShadersEXT(dev.device, 1, &ci, nullptr, &st.object);
    if (r != VK_SUCCESS) return error = "shader object not made (" + std::to_string((int)r) + ")", false;
    return true;
}
}  // namespace

uint64_t stage_key(const StageBinary& s) {
    uint32_t end = 0;
    if (s.control_size < kControlSize || !control_end(s.control, &end) || end > s.code_size) return 0;
    return fnv(s.code, end, fnv(s.control, kControlSize));
}

bool translate_program(Device& dev, const Pool& pool, const StageBinary& vsb, const StageBinary& fsb, const uint8_t color_types[8],
                       Program& out, std::string& error) {
    Code vsc, fsc;
    if (!parse_stage(vsb, vsc, error) || !parse_stage(fsb, fsc, error)) return false;
    if (vsc.stage != 0 || fsc.stage != 1) return error = "not a vertex + fragment program", false;
    std::vector<uint32_t> vs_spirv, fs_spirv;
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
        Shader::Optimization::GuardFragmentOutputs(fs->program, float_targets);
        Shader::Backend::Bindings fb{};
        fs_spirv = Shader::Backend::SPIRV::EmitSPIRV(make_profile(dev, VK_SHADER_STAGE_FRAGMENT_BIT), frt, fs->program, fb);
        out.fs.nvn_stage = 1, out.fs.vk_stage = VK_SHADER_STAGE_FRAGMENT_BIT, out.fs.key = fsc.key, out.fs.c1 = fsc.c1;
        interface_of(fs->program.info, out.fs, out.skip);
    } catch (const std::exception& e) {
        error = std::string("not translated: ") + e.what();
        return false;
    }
    if (!make_object(dev, pool, out.vs, vs_spirv, error) || !make_object(dev, pool, out.fs, fs_spirv, error)) {
        destroy_program(dev, out);
        return false;
    }
    return true;
}

void destroy_program(Device& dev, Program& p) {
    for (TranslatedStage* s : {&p.vs, &p.fs})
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
    if (stages.size() != 2) e->why = "not two stages";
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
