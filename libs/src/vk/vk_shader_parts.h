// What vk_shader.cpp shares with the compute programs (vk_compute.cpp): reading a stage's package,
// the translator's profile and host settings, the programs' constants (c1) in device memory, the cache records' Info format,
// the device's part of the caches' stamps, the driver binaries' file, the bound textures' answers. Thin calls into vk_shader.cpp's own (one copy of each).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "shader_recompiler/host_translate_info.h"
#include "shader_recompiler/profile.h"
#include "shader_recompiler/shader_info.h"

#include "vk_internal.h"
#include "nn/gfx/gfx_Enum.h"

namespace vk::shader_parts {

/// The stage's control section (0xd8 bytes) and code area
bool read_stage(const nn::gfx::ShaderStageCode& sd, uint8_t ctl[0xd8], std::vector<uint8_t>& area);
/// The profile of a stage (pinned to 32 lanes where the device runs it so)
const Shader::Profile& stage_profile(VkShaderStageFlags stage);
Shader::HostTranslateInfo translate_info();
VkDeviceAddress put_c1(const std::vector<uint8_t>& bytes, uint32_t used);
void info_put(std::vector<uint8_t>& o, const Shader::Info& i);
bool info_get(const uint8_t*& p, const uint8_t* end, Shader::Info& i);
/// The module works across a subgroup's lanes, of which the console has 32
inline bool uses_lanes(const std::vector<uint32_t>& spirv) {
    constexpr uint32_t kCapability = 17, kGroupNonUniform = 61, kGroupNonUniformQuad = 68, kBallotKHR = 4423, kVoteKHR = 4431;
    for (size_t at = 5; at + 1 < spirv.size() && (spirv[at] & 0xffff) == kCapability; at += 2) {
        const uint32_t c = spirv[at + 1];
        if ((c >= kGroupNonUniform && c <= kGroupNonUniformQuad) || c == kBallotKHR || c == kVoteKHR) return true;
    }
    return false;
}

/// The vertex stage of a pass over the whole target: it reads fewer constants than a camera's matrix has
inline bool is_full_screen(const std::vector<uint32_t>& vertex) {
    constexpr uint32_t kLoad = 61, kPlainLoadWords = 4, kMatrixWords = 12;
    uint32_t reads = 0;   // (loads by address: they alone name an alignment)
    for (size_t at = 5; at < vertex.size() && vertex[at] >> 16; at += vertex[at] >> 16) reads += (vertex[at] & 0xffff) == kLoad && vertex[at] >> 16 > kPlainLoadWords;
    return reads < kMatrixWords;
}

/// What translated code depends on besides the translator's own code: the device's subgroup answers, the record layout
uint64_t device_stamp();
/// The driver binaries of shader objects (ounce_renderer_shader_objects.bin), by a hash of the create info
uint64_t object_key(const VkShaderCreateInfoEXT& ci, bool size32);
/// The binary kept for key, or empty
std::vector<uint8_t> object_binary(uint64_t key);
/// Whether this driver's binary of key is kept
bool object_has(uint64_t key);
/// Keeps a shader object made from SPIR-V
void object_keep(uint64_t key, VkShaderEXT obj);
/// The one shader object of the key, held once more (waited for while another thread makes it). Null: the caller makes it and
/// calls object_put, with null when it could not
VkShaderEXT object_take(uint64_t key);
void object_put(uint64_t key, VkShaderEXT object);
/// Held once less, destroyed with its last holder
void object_give_back(VkShaderEXT object);
/// debug.spvdump: the SPIR-V of a stage in use, written as <folder>/<code key>.spv. (A kept program has none: translated again)
bool spv_dumps();
void spv_dump(uint64_t key, const std::vector<uint32_t>& spirv);
std::string program_dir();
/// A texture handle's answer (pool_answer; not registered: Color2D)
uint8_t answer_of(uint32_t handle);
uint8_t answer_canonical(uint8_t type, bool dim_fixed, uint8_t desc_type, bool depth_float);

}  // namespace vk::shader_parts
