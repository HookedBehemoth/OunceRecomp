// A program's stage binaries (NVN2 control section + Ampere code, as the archive holds them) translated to SPIR-V by
// the translator (third_party/eden) with the settings the game's back end uses (renderer/vk_shader.cpp; the shader
// contract, docs/direct/shader-contract.md), and made into shader objects on the pools' layout. What the stages read
// at a draw (their uniform buffers in descriptor order, the generics, the program constants c1) is in the result.
#pragma once

#include <cstdint>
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
};

/// The code key of a stage binary (the one renderer/vk_shader.cpp and tools/dump/pass_manifest.py key stages by)
uint64_t stage_key(const StageBinary& s);
/// Translates the vertex and fragment stages and makes their shader objects; color_types: the targets' numeric
/// classes (Shader::AttributeType, 0 float). false: error says why
bool translate_program(Device& dev, const Pool& pool, const StageBinary& vs, const StageBinary& fs, const uint8_t color_types[8],
                       Program& out, std::string& error);
void destroy_program(Device& dev, Program& p);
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
