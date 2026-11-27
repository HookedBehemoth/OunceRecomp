// agl shader archives (.sharcb, "BAHS" version 11): programs, their option variations and each stage's binary. A port
// of tools/dump/sharcb.py's reading (loaded in game by shader_sharcb_load 0x80b65f00). The reflection lists' headers are not
// established (docs/graphics/sharcb.md); block_slot finds a block's entry by its name alone.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "bfsha.h"

namespace hr {

class Sharcb {
public:
    struct ProgramEntry {
        std::string name;
        uint32_t kinds = 0, first = 0;   // (a bit per stage kind: 0 vertex, 1 fragment, 3 compute, 4 task, 5 mesh)
        std::vector<std::pair<std::string, std::vector<std::string>>> options;
    };
    bool parse(std::vector<uint8_t> bytes, std::string& error);
    const ProgramEntry* program(const std::string& name) const;
    /// The stage of `kind` of a program's variation (one stage per kind bit, in kind order; variations back to back).
    /// nvn_stage is set from the kind (0 vertex, 1 fragment)
    bool stage(const ProgramEntry& p, uint32_t variation, uint32_t kind, StageBinary& out) const;
    uint32_t stage_count() const { return (uint32_t)stages_.size(); }
    /// A uniform or storage block's slot in the stage of `kind` of a variation, by its name: the stage record's entry
    /// {name (string pool offset from +0x150), 0, slot, bytes} (tools/dump/sharcb.py reflection; the entries seen in
    /// FoliageShader.sharcb). The game resolves names in the program's own lookup (cull_ubo_bind_named 0x80583170,
    /// cull_header_bind_named 0x805848d0, cull_list_bind_named 0x80585c40; not ported), which this stands in for:
    /// STOPGAP(sharcb-block-names). false: no entry of that name
    bool block_slot(const ProgramEntry& p, uint32_t variation, uint32_t kind, const std::string& name, uint32_t& slot,
                    uint32_t& bytes) const;

    /// The compute-stage location word of a uniform (storage false) or storage block by its name, as the program's lazy
    /// resolve makes it: f_80655ea0 (uniform blocks: the stage table's list at R+0x24 count / R+0x28 entries) and
    /// f_80656420 (storage: R+0x30 / R+0x34), R the stage record, the entries' name offsets made pointers by f_80b66220
    /// (base: the file + 0x150 when the header's +0xc has bit 2 (shader_sharcb_load 0x80b66068..0x80b660a8), else
    /// R + 0x10); an entry matches by strcmp, or a name with '[' by its part before it (at most 0x3f characters); the
    /// location is the entry's +8 word. A found compute location makes the word 0xfdffff00 | (location & 0xff)
    /// (0x8065605c..0x80656064, 0x80656668..0x80656674); none leaves 0xffffffff. Kind 3 only (the other stages' words
    /// are not this form); the stage gate (g_83f47500[stage] & [prog+0x168]) is the program's, not read here
    uint32_t compute_location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name) const;

private:
    struct StageRec {
        uint32_t kind = 0;
        const uint8_t* control = nullptr;
        const uint8_t* code = nullptr;
        uint32_t code_size = 0;
        const uint8_t* record = nullptr;   // (the stage record, `record_bytes` long)
        uint32_t record_bytes = 0;
    };
    uint32_t pool_end_ = 0;   // (the string pool's end: the data start)
    std::vector<uint8_t> b_;
    std::vector<StageRec> stages_;
    std::vector<ProgramEntry> programs_;
};

}  // namespace hr
