// A copy's or clear's region cut to its texture's level. The game makes regions that reach past it: ui2d::CopyRegion::FromRect
// rounds a pane's place and gives it at least one texel, so a pane at x 1919.7 of a target of 1920 is copied from x 1920, width 1
#pragma once

#include <algorithm>
#include <cstdint>
#include <utility>

#include "nn/gfx/gfx_Enum.h"

namespace hsd {

struct LevelSize {
    int width, height;
};

/// One axis of both sides of a copy, each cut to its limit, and the other side by as much (scaled: rounded up to whole texels).
/// mirrored: the one's start is the other's end. false: nothing is left
inline bool cut_axis(int& from, int& from_size, int from_limit, int& to, int& to_size, int to_limit, bool mirrored) {
    if (from_size <= 0 || to_size <= 0) return true;   // (an empty or a wrong region: image_sub's to say)
    const auto start = [](int at) { return std::max(0, -at); };
    const auto end = [](int at, int size, int limit) { return (int)std::max<int64_t>(0, (int64_t)at + size - limit); };
    int from_start = start(from), from_end = end(from, from_size, from_limit), to_start = start(to), to_end = end(to, to_size, to_limit);
    if (mirrored) std::swap(to_start, to_end);
    const auto scaled = [](int cut, int size, int other) { return (int)(((int64_t)cut * other + size - 1) / size); };
    const int from_start_cut = std::max(from_start, scaled(to_start, to_size, from_size));
    const int from_end_cut = std::max(from_end, scaled(to_end, to_size, from_size));
    to_start = std::max(to_start, scaled(from_start, from_size, to_size));
    to_end = std::max(to_end, scaled(from_end, from_size, to_size));
    if (mirrored) std::swap(to_start, to_end);
    if ((int64_t)from_start_cut + from_end_cut >= from_size || (int64_t)to_start + to_end >= to_size) return false;
    from += from_start_cut, from_size -= from_start_cut + from_end_cut;
    to += to_start, to_size -= to_start + to_end;
    return true;
}

/// Both sides of a copy; false: nothing is left of it
inline bool cut_copy(nn::gfx::CopyRegion& from, LevelSize from_level, nn::gfx::CopyRegion& to, LevelSize to_level, bool mirror_x, bool mirror_y) {
    return cut_axis(from.xoffset, from.width, from_level.width, to.xoffset, to.width, to_level.width, mirror_x) &&
           cut_axis(from.yoffset, from.height, from_level.height, to.yoffset, to.height, to_level.height, mirror_y);
}
/// A clear's region; false: nothing is left of it
inline bool cut_clear(nn::gfx::CopyRegion& region, LevelSize level) {
    nn::gfx::CopyRegion same = region;
    return cut_copy(region, level, same, level, false, false);
}

}  // namespace hsd
