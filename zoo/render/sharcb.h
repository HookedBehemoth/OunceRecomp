// agl shader archives (.sharcb, "BAHS" version 11): programs, their option variations and each stage's binary. A port
// of tools/dump/sharcb.py's reading (loaded in game by shader_sharcb_load 0x80b65f00); the reflection lists are not read (their headers are not
// established): the zoo binds these programs by the locations the notes give.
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

private:
    struct StageRec {
        uint32_t kind = 0;
        const uint8_t* control = nullptr;
        const uint8_t* code = nullptr;
        uint32_t code_size = 0;
    };
    std::vector<uint8_t> b_;
    std::vector<StageRec> stages_;
    std::vector<ProgramEntry> programs_;
};

}  // namespace hr
