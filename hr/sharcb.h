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
    /// The programs in the file's order (the engine's program array, f_80b66400)
    const std::vector<ProgramEntry>& programs() const { return programs_; }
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

    /// The location word of a uniform (storage false) or storage block by its name in a program's variation, as the
    /// engine's agl program resolves it from `word` (the word's state before; 0xffffffff for a fresh one):
    /// program_uniform_locations_resolve 0x80655ea0 (uniform blocks) and program_storage_locations_resolve 0x80656420
    /// (storage), run on the program object f_80b66400 builds from the archive and shader_program_create 0x806569a0
    /// gates. Any program kind (vertex / fragment / geometry, task / mesh / fragment, compute, stage 6).
    ///
    /// The word: byte 3 the mode, bytes 0..2 one location byte per stage (0xff: none):
    ///   mode 0xff  byte 0 vertex (stage 0), byte 1 geometry (stage 2), byte 2 fragment (stage 1)
    ///   mode 0xfe  byte 0 task (stage 4),   byte 1 mesh (stage 5),     byte 2 fragment (stage 1)
    ///   mode 0xfd  byte 0 compute (stage 3), bytes 1..2 0xff
    ///   mode 0xfc  byte 0 stage 6,           bytes 1..2 0xff
    ///   mode 0xfb  reset: the first stage visited makes the word 0xffffffff, then goes on as mode 0xff
    /// A stage's found location switches the word to its mode (the other stage bytes 0xff, the fragment byte kept
    /// between 0xff and 0xfe); a stage with none leaves a word of another mode as it is. The fragment stage writes byte
    /// 2 in modes 0xff / 0xfe and a word of mode 0xfd or below with a found location becomes 0xffffffff first.
    /// The location byte is the reflection entry's +8 word's low byte; 0xffffffff counts as none.
    /// Assumes the archive's header +0xc has bit 0 set and bit 1 clear (every archive seen: 0x5; the loader then
    /// relocates the reflection lists, shader_sharcb_load 0x80b66080..0x80b660c0) and nvnProgramSetShaders succeeded
    /// (the gate [prog+0x168] is written only then, 0x80656cb8). A stage index past the archive's records counts as no
    /// stage (the engine would walk past them)
    uint32_t location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name,
                      uint32_t word = 0xffffffffu) const;
    /// location() for a compute program (kind bit 3; 0xffffffff for any other): 0xfdffff00 | (location & 0xff), or
    /// 0xffffffff when the block is not found
    uint32_t compute_location(const ProgramEntry& p, uint32_t variation, bool storage, const std::string& name) const;
    /// The location word of a sampler by its name, as the engine resolves an agl program's sampler entries (the table
    /// [prog+0x70], 16 bytes each, its name at +8 from shader_program_sampler_name_set 0x80b6c830, the word at +0) in
    /// program_sampler_locations_resolve 0x806553f0: location()'s walk and word modes on each stage record's sampler list
    /// (count R+0x54, offset R+0x58 from R+0x10; 12-byte entries {u32 name offset, u32, u32 location}, made
    /// {u64 name, u32 location} by sharcb_stage_relocate 0x80b66220). shader_program_texture_bind 0x802a67c0 binds
    /// nothing for a word 0xffffffff
    uint32_t sampler_location(const ProgramEntry& p, uint32_t variation, const std::string& name, uint32_t word = 0xffffffffu) const;
    /// sampler_location() for a compute program (kind bit 3; 0xffffffff for any other)
    uint32_t compute_sampler_location(const ProgramEntry& p, uint32_t variation, const std::string& name) const;

private:
    enum class List : uint8_t { Uniform, Storage, Sampler };
    uint32_t resolve(const ProgramEntry& p, uint32_t variation, List list, const std::string& name, uint32_t word) const;
    /// The stage record of engine stage `s` (0 vertex, 1 fragment, 2 geometry, 3 compute, 4 task, 5 mesh, 6) of a
    /// variation, as f_80b66400 picks it (0x80b66648..0x80b6672c), or null
    const uint8_t* engine_stage_record(const ProgramEntry& p, uint32_t variation, uint32_t s) const;
    /// A block's location in a stage record's uniform (f_80656260), storage (0x80656560..0x8065659c) or sampler
    /// (0x80655554..0x806555dc) list, by name; 0xffffffff: none
    uint32_t block_location(const uint8_t* record, List list, const char* name) const;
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
