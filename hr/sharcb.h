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
