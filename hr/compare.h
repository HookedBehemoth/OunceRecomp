// The in-process comparator's core (work/handover/compare.md): one frame's targets of the game and of hr, compared in
// pass order, stopping at the first divergence. Per target: the draw set (which draws, their order), the words each
// stage reads of the matched draws, then the image (an equal hash, else the pixels beyond both formats' rounding, as
// tools/verify/verify.py compare counts them). CPU only, no files: the caller writes the diverging pair when it fires.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace hr::cmp {

/// One image level in its native format (VkFormat), rows tightly packed. A depth format holds the depth aspect only
struct Image {
    uint32_t format = 0, width = 0, height = 0;
    std::vector<uint8_t> bytes;
};
/// A draw's uniform block (the trace's 'u' rows, the blockdump's constant banks)
struct Block {
    int stage = 0;
    uint32_t bank = 0;
    std::vector<uint8_t> bytes;
    uint64_t address = 0;   // (the game: the bound guest address, a key only; 0: not known (hr, the HRCMP files))
};
struct Draw {
    uint64_t keys[2] = {0, 0};   // (the VS (or mesh) and FS code keys)
    std::string label;           // (hr: model:shape; the game: ls/dn)
    uint32_t pass = 0;           // (hr: the trace's rendering number)
    std::string extent;          // (hr: the rendering's "WxH")
    uint32_t count = 0, instances = 0;   // (the game: the index (or vertex) count, the instances)
    uint32_t runs = 0;                   // (the draws taken as this one: a shape's submesh runs, compare_frame)
    bool counted = false;                // (hr: the trace had a count row for it)
    uint32_t seq = 0;                    // (hr: the trace number)
    std::vector<Block> blocks;
    /// hr: the texture handles each stage read (the trace's 't' rows): stage, sampler location (c2 + 0x20 + 8 x), handle
    struct Tex {
        int stage = 0;
        uint32_t location = 0, handle = 0;
    };
    std::vector<Tex> textures;
};
struct Target {
    std::string name;
    Image image;
    bool have_draws = false;
    std::vector<Draw> draws;     // (the game: the target's pass; hr: unused, Frame::draws holds them all)
    /// hr: per pixel the draw whose fragment lands on the target's final depth, its trace number + 1 (0: none), as
    /// Renderer::read_prepass_ids gives it; empty when not taken. The image attribution then uses it
    std::vector<uint32_t> ids;
};

/// The words each code key's stages read (tools/shaders/cbufreads, work/verify/reads.txt): per key, per bank, the
/// immediate reads (offset, bytes)
struct Reads {
    std::map<uint64_t, std::map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>>> read;
};
/// Loads the reads of `keys` only (the file has every key of the seed); false: unreadable
bool load_reads(const std::string& path, const std::vector<uint64_t>& keys, Reads& out, std::string& error);

/// hr's frame: its draws from the trace (Renderer::trace_begin_memory / trace_take), in trace order
bool parse_trace(const std::string& tsv, const std::string& bin, std::vector<Draw>& out, std::string& error);

/// A target as a file (HRCMP2, little-endian): "HRCMP2\0\0"; u32 name length, name; u32 format, width, height; u64 byte
/// count, the texels; u32 have_draws, draw count; per draw: u64 keys[2], u32 label length, label, u32 pass, u32 count,
/// u32 instances, u32 block count (HRCMP1: without count and instances); per block: i32 stage, u32 bank, u32 length, the bytes. The diverging pair's files and the offline check's input
bool write_target(const std::string& path, const Target& t, std::string& error);
bool read_target(const std::string& path, Target& t, std::string& error);
/// An HSTEX1 file's level 0, layer 0 (renderer/vk_dump.cpp's layout, as hrhost/mirror_draw.cpp writes them)
bool read_hstex(const std::string& path, Image& out, std::string& error);

/// XXH64 (seed 0), the engine side's hash
uint64_t hash(const std::vector<uint8_t>& bytes);

/// hr's rendering aligned with the game target's pass: the one of the target's extent sharing the most VS / FS key
/// pairs with the pass's draws; 0: none
uint32_t aligned_pass(const Target& game, const std::vector<Draw>& our_draws);

struct ImageResult {
    bool comparable = false;     // (both formats known and the extents equal)
    bool hash_equal = false;
    uint64_t beyond = 0, total = 0;
    double max = 0, mean = 0;
    int x = -1, y = -1;          // (the first pixel beyond rounding, row-major)
    float game[4] = {}, ours[4] = {};
    std::string why;             // (when not comparable)
};
/// verify.py compare: a pixel is beyond rounding when a channel's |d| exceeds the sum of both formats' rounding there
ImageResult compare_images(const Image& game, const Image& ours);

/// The comparison's result: one line per target in order up to the first divergence, then its class and detail
struct Report {
    std::vector<std::string> lines;
    bool diverged = false;
    std::string target;          // (the first diverging target)
    std::string klass;           // ("draw set", "draw set (world)", "draw order", "block word", "output")
    uint32_t pass = 0;           // (hr's rendering aligned with the diverging target's game pass; 0: none)
    std::vector<std::string> full;   // (the diverging target's full lists and the rest of the ranking: report.txt only)
};
/// The game's consecutive draws of the same keys, instances and world whose blocks are the same bound blocks (the same
/// guest addresses, known, and bytes) taken as one: one shape's submesh runs, their index counts summed. Two shapes
/// sharing a material and a bone bind their own shape blocks, so they stay apart
std::vector<Draw> merge_runs(const std::vector<Draw>& draws);

/// Compares the game's targets with hr's, in `order` (targets.json order); a name either side lacks is listed and
/// skipped (a game target with draws is still checked for its draws). A target with draws is analysed in full: the
/// matching (keys and world within 1 cm, then keys), the game-only and hr-only draws, the order, the words read, the
/// image, then a ranked list of the differences by the differing pixels attributed to them. reads: for the block words
/// (null: not compared). through: the substituted mode: every target is checked, past the first divergence; each
/// diverging target's line in `lines`, its ranked list and full lists in `full` under a heading of its name
Report compare_frame(const std::vector<std::string>& order, const std::map<std::string, Target>& game,
                     const std::map<std::string, Target>& ours, const std::vector<Draw>& our_draws, const Reads* reads,
                     bool through = false);

}  // namespace hr::cmp
