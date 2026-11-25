// BFSHA (NintendoWare shader archive 9.1.1) with its embedded BNSH: shading models, their options and sorted key
// table, programs with their per-stage location tables, the uniform blocks' reflection (gsys_material's member offsets
// and default data) and each program's stage binaries (NVN2 control section + code). A port of tools/dump/bfsha.py.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace hr {

struct ShaderOption {
    std::string name;
    std::vector<std::string> choices;
    int16_t def = 0;
    uint8_t key_offset = 0, word = 0, shift = 0;
    uint32_t mask = 0;
    bool dynamic = false;
    int choice(const std::string& value) const;   // (-1: not a choice)
    uint32_t key_word(uint32_t static_len) const { return dynamic ? static_len + word - key_offset : word; }
};
struct BlockMember {
    std::string name;
    int32_t offset = -1;   // (-1: none)
};
struct UniformBlock {
    std::string name;
    uint8_t index = 0, type = 0;   // (type 0 plain, 1 material, 2 shape, 3 skeleton, 4 option)
    uint16_t size = 0;
    const uint8_t* defaults = nullptr;   // (size bytes, or null)
    std::vector<BlockMember> members;
};
/// A stage binary of a program: its NVN2 control section and code (in the archive)
struct StageBinary {
    int nvn_stage = -1;   // (0 vertex, 1 fragment, 6 task, 7 mesh)
    const uint8_t* control = nullptr;
    uint32_t control_size = 0;
    const uint8_t* code = nullptr;
    uint32_t code_size = 0;
};
/// A program's resources: per resource one location per stage column (-1: unused there)
struct ProgramInfo {
    uint32_t variation = 0;
    uint32_t attr_bits = 0;
    std::vector<std::vector<int32_t>> samplers, blocks, storage;
};

class ShadingModel {
public:
    std::string name;
    std::vector<ShaderOption> static_options, dynamic_options;
    std::unordered_map<std::string, uint32_t> static_by_name, dynamic_by_name;
    uint32_t static_len = 0, dynamic_len = 0, n_programs = 0;
    const uint32_t* keys = nullptr;   // (n_programs x (static_len + dynamic_len) words, sorted)
    std::vector<std::pair<std::string, uint8_t>> attributes;   // (name, location)
    std::vector<std::string> samplers, storage_buffers;
    std::vector<UniformBlock> blocks;
    std::vector<int> columns;   // (the location tables' columns: NVN stages in order)

    const uint32_t* key(uint32_t program) const { return keys + (size_t)program * (static_len + dynamic_len); }
    ProgramInfo program(uint32_t i) const;
    /// The program's stage binaries (in its variation)
    std::vector<StageBinary> stages(uint32_t program) const;
    int block_index(const std::string& n) const;

private:
    friend class Bfsha;
    const uint8_t* b_ = nullptr;
    size_t n_ = 0;
    uint64_t prog_off_ = 0, bnsh_off_ = 0, var_start_ = 0;
    uint32_t n_variations_ = 0;
};

/// A bare BNSH (a Vfx3 PtclBin's shader container, docs/graphics/vfx.md 1; the layout bfsha.cpp reads inside a BFSHA:
/// 'BNSH' header 0x20, 0x40 reserved, 'grsc' with the variation count at +0x1c and the variation start at +0x20; a
/// variation 0x40 with its binary program at +0x10; the program's 11 stage slots at +8). data / n: the BNSH's bytes.
/// The variation's stages (NVN order; empty with why set: not readable)
std::vector<StageBinary> bnsh_variation_stages(const uint8_t* data, size_t n, uint32_t variation, std::string& why);
/// A variation's reflection (binary program +0x78, BNSH-relative: six stage records vs, hs, ds, gs, fs, cs, each with the
/// dictionaries of inputs, outputs, samplers, uniform blocks and storage buffers at +0x00..+0x20, the first location
/// index of outputs / samplers / blocks / storage at +0x28..+0x34 and the location array at +0x38;
/// work/handover/tools/vfx_keys.py -r): (name, location) of one kind (0 inputs, 2 samplers, 3 uniform blocks, 4 storage)
/// of one stage (0 vs .. 4 fs); empty: none
std::vector<std::pair<std::string, int>> bnsh_reflection(const uint8_t* data, size_t n, uint32_t variation, int stage, int kind);
inline std::vector<std::pair<std::string, int>> bnsh_vertex_inputs(const uint8_t* data, size_t n, uint32_t variation) {
    return bnsh_reflection(data, n, variation, 0, 0);
}

class Bfsha {
public:
    bool parse(std::vector<uint8_t> bytes, std::string& error);
    /// The same over memory the caller keeps alive (a mapped file)
    bool parse_view(const uint8_t* data, size_t size, std::string& error);
    const ShadingModel* model(const std::string& name) const;
    std::vector<ShadingModel> models;

private:
    std::vector<uint8_t> own_;
    const uint8_t* d_ = nullptr;
    size_t n_ = 0;
};

}  // namespace hr
