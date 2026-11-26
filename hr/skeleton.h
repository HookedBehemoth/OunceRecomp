// The skeleton's world pass: a model's bone world matrices from its root matrix and its bones' local records, as the
// engine's pass computes them (f_815001c0 0x815001c0, the variants of the table at 0x8489aad0)
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace hr {

struct Skeleton;

/// A bone's local record ([SK+0x18] + 0x60 bone): flags +0 (bits 24 and 25 both set: no scale; 26 and 27 both set: the
/// local is the identity), scale +0x10, the 3x4 as rows (the record holds its columns at +0x20..+0x5f)
struct BoneLocal {
    uint32_t flags = 0;
    float scale[3] = {1, 1, 1};
    float rows[12] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

/// The world matrices (3x4 rows, the engine's [SK+0x20] + 0x40 bone) of a skeleton whose bones have the locals `local`
/// (one per bone), under the root matrix `root` (rows: model_world_matrix_set's: the world rows times diag(scale), the
/// translation less the cell offset). mode: the scale mode, b[SK+9] & 3 (the FSKL flags' bits 8-9: 0 none, 1 standard,
/// 2 with segment scale compensation). The table's entries 3..5 (h[SK+0x4a] != 0xffff and [SK+0x50] != 0) are the same
/// passes with a calculator object's virtual +0x10 called at bone h[SK+0x4a]; it writes world matrices from game logic,
/// which this pass does not have (STOPGAP skeleton-calculator). false: a mode outside 0..2, or a parent after its child
bool skeleton_world(const Skeleton& sk, int mode, const float root[12], const std::vector<BoneLocal>& local,
                    std::vector<std::array<float, 12>>& out);

/// The skeleton palette from the bone worlds (12 floats an entry, 3x4 rows): smooth entry i the world of bone
/// matrix_to_bone[i] times the inverse model matrix i, a rigid entry its bone's world (I: the engine's matrix buffer
/// write is not traced; the multiply is the pass's)
void skeleton_palette(const Skeleton& sk, const std::vector<std::array<float, 12>>& world, std::vector<float>& out);

}  // namespace hr
