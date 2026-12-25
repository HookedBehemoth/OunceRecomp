#include "audio_FixedPoint.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace nn::audio::detail::q14 {

namespace {

/// 256 steps, 30 bits of fraction
using Table = std::array<s32, 257>;
template <typename F>
Table MakeTable(F getValue) {
    Table table;
    for (int i = 0; i < 257; ++i) table[static_cast<std::size_t>(i)] = static_cast<s32>(1073741824.0 * getValue(i));
    return table;
}
/// at: q14 steps. Between two of them on a line
s32 Look(const Table& table, s32 at) {
    const std::size_t index = static_cast<std::size_t>(at >> 14);
    const s32 from = table[index];
    return (from + Multiply(table[index + 1] - from, at & (kOne - 1))) >> 16;
}

}  // namespace

s32 PowerOf10(s32 x) {
    constexpr s32 kLeast = -0x15332;
    static const Table s_Table = MakeTable([](int i) { return std::pow(10.0, -5.3 * i / 255); });
    if (x >= 0) return kOne;
    return x < kLeast ? 0 : Look(s_Table, static_cast<s32>((static_cast<s64>(x) * -791378) >> 14));   // (the steps for each 1 of x)
}

s32 Sine(s32 angle) {
    static const Table s_Table = MakeTable([](int i) { return static_cast<f64>(static_cast<f32>(std::sin(2 * 3.14159265358979323846 * i / 256))); });
    return Look(s_Table, angle & (4 * kQuarterTurn - 1));
}

s32 SquareRoot(s32 value) {
    if (value == 0) return 0;
    s32 root = value;
    if (value >= 2 * kOne) root = value >> 1;
    else if (value <= 0x10) root = value << 6;
    else if (value <= 0x40) root = value << 5;
    else if (value <= 0x100) root = value << 4;
    else if (value <= 0x400) root = value << 3;
    else if (value <= 0x1000) root = value << 2;
    else if (value <= 0x2000) root = value << 1;
    for (int i = 0; i < 7; ++i) {
        const s32 next = (Divide(value, root) + root) >> 1;
        if (next == root) break;
        root = next;
    }
    return root;
}

}  // namespace nn::audio::detail::q14
