// A program's stage binaries (NVN2 control section + Ampere code, as the archive holds them) translated to SPIR-V by
// the translator (third_party/eden) with the settings the game's back end uses (renderer/vk_shader.cpp; the shader
// contract, docs/direct/shader-contract.md), and made into shader objects on the pools' layout. What the stages read
// at a draw (their uniform buffers in descriptor order, the generics, the program constants c1) is in the result.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "bfsha.h"
#include "gpu.h"
#include "pool.h"

namespace hr {

struct TranslatedStage {
    int nvn_stage = -1;                       // (0 vertex, 1 fragment)
    VkShaderStageFlagBits vk_stage{};
    uint64_t key = 0;                         // (the code key: FNV-1a of the 0xd8 control bytes, then the code area)
    VkShaderEXT object = VK_NULL_HANDLE;
    /// The constant buffers it reads, in the order of its address table: (bank, bytes it reads). Bank 0 / 2 the driver
    /// banks, 1 the program's constants, 3 + L the uniform block at location L
    std::vector<std::pair<uint32_t, uint32_t>> cbufs;
    std::vector<uint8_t> c1;                  // (the program's constants)
    uint32_t loads = 0, stores = 0;           // (generic inputs it reads, outputs it writes: bit i generic i)
    bool uses_render_area = false;
};
struct Program {
    TranslatedStage vs, fs;
    std::string skip;   // (non-empty: a program the draw path cannot draw, and why)
    // (a mesh program (the Foliage shading models, foliage.md 8): ms the mesh stage (NVN 7, vk MESH, made with no task stage
    // before it) in place of vs; with a task stage (task), ts its compute step (NVN 6, vk COMPUTE: Eden's task fallback with
    // RuntimeInfo::task_buffer, renderer/vk_shader.cpp translate_task_mesh_variant), its threads and payload words for the
    // draw's task header)
    bool mesh = false, task = false;
    TranslatedStage ms, ts;
    uint32_t task_threads = 0, task_payload_words = 0;
};

/// A compute program (one stage): its stage (vk_stage COMPUTE; cbufs, c1, object as a graphics stage's) and its control
/// section's c0 layout (renderer/vk_compute.cpp Layout: NVN2 compute's packed bank, the grid at +0, the push constants
/// at +0x10, then the uniform-buffer table (16 B a slot), the storage-buffer table (16 B), the texture handles (8 B) and
/// the image handles (8 B))
struct ComputeProgram {
    TranslatedStage cs;
    uint32_t local[3] = {};
    uint32_t ubo = 0, ssbo = 0, tex = 0, img = 0, push = 0;   // (slot counts; push: bytes, a multiple of 16)
    uint32_t ubo_at() const { return 0x10 + push; }
    uint32_t ssbo_at() const { return ubo_at() + 16 * ubo; }
    uint32_t tex_at() const { return ssbo_at() + 16 * ssbo; }
    uint32_t img_at() const { return tex_at() + 8 * tex; }
    uint32_t end() const { return img_at() + 8 * img; }
    uint32_t bank_bytes = 0;   // (c0's copy: what the program reads of it and the layout, 16..0x1000)
    std::vector<uint64_t> mixed;   // (handles the code uses both as integer and float: the keys the translation asked about)
    /// ZOO-ONLY (translate_compute's ordered_adds; the game has no such pass): the float adds' slots. Each subgroup's adds go into its own
    /// slot of `slot_bytes` bytes (slot = linear workgroup x subgroups a workgroup + linear local index / 32) of the
    /// buffer bound in place of their binding; a later pass adds the slots into the real words in slot order
    uint32_t slot_bytes = 0, slots_per_group = 0, ordered_adds = 0;   // (ordered_adds: the float adds rewritten)
    int32_t ordered_binding = -1;   // (the storage slot the adds use)
};

/// The code key of a stage binary (the one renderer/vk_shader.cpp and tools/dump/pass_manifest.py key stages by)
uint64_t stage_key(const StageBinary& s);
/// Translates the vertex and fragment stages and makes their shader objects; color_types: the targets' numeric
/// classes (Shader::AttributeType, 0 float). false: error says why
bool translate_program(Device& dev, const Pool& pool, const StageBinary& vs, const StageBinary& fs, const uint8_t color_types[8],
                       Program& out, std::string& error);
void destroy_program(Device& dev, Program& p);
/// Translates a mesh program as the game's back end does (renderer/vk_shader.cpp translate_mesh_variant /
/// translate_task_mesh_variant): the mesh stage native (one exit, mesh registers from the control sections), the task stage
/// (null: none) as a compute step writing the draw's task header, the fragment stage after the mesh stage. Not cached on disk
bool translate_mesh_program(Device& dev, const Pool& pool, const StageBinary* task, const StageBinary& mesh, const StageBinary& fs,
                            const uint8_t color_types[8], Program& out, std::string& error);
/// Translates a compute stage (NVN stage 5) as the game's back end does (renderer/vk_compute.cpp Env and
/// translate_variant: handles from c0, integer textures and images from their use, the grid words as NumWorkgroups,
/// storage buffers by c0's table) and makes its shader object. Not cached. integer: for a handle the code uses both ways
/// (key: bank << 32 | c0 offset, bit 63 an image), whether the bound one is an integer texture (the back end picks
/// the variant of what is bound; none: every such handle a float one). false: error says why
/// ordered_adds (ZOO-ONLY; the game has no such pass): non-zero: every float atomic add
/// (StorageAtomicAddF32) goes to its subgroup's own slot, ordered_adds bytes apart (ComputeProgram::slot_bytes), so that
/// the zoo can add the subgroups' sums in a fixed order (the GPU adds them in the order they arrive, which changes run to
/// run). false (error) when the program touches the adds' storage in any other way, or adds through global memory
bool translate_compute(Device& dev, const Pool& pool, const StageBinary& cs, ComputeProgram& out, std::string& error,
                       const std::function<bool(uint64_t key)>& integer = {}, uint32_t ordered_adds = 0);
void destroy_compute(Device& dev, ComputeProgram& p);
/// The folder of the on-disk cache of translations (empty: none); its hit and miss counts
void set_translation_cache(const std::string& dir);
void translation_cache_stats(uint64_t& hits, uint64_t& misses, uint64_t& binaries);

/// Translated programs kept across models, by (shading model, program index): a program is translated once a run
class ProgramCache {
public:
    /// The program, translated now if not kept (fresh); null: not translated or not drawable (why)
    const Program* get(Device& dev, const Pool& pool, const ShadingModel& sm, uint32_t program, bool& fresh, std::string& why);
    void clear(Device& dev);
    size_t size() const { return programs_.size(); }

private:
    struct Entry {
        const ShadingModel* sm;
        uint32_t program;
        Program p;
        std::string why;   // (non-empty: failed, and why)
    };
    std::vector<std::unique_ptr<Entry>> programs_;
};

}  // namespace hr
