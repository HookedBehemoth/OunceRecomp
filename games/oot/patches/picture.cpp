// The picture's size and shape where the game's code has its own as constants (ounce_Picture.h), the field of view, and the memory that a larger
// picture needs. The widescreen sites come from NX2navi's recomp/patches-v111.txt, which credits them to Ivan0xFF (MIT, "The matrix-update, UI
// and movie sites: Copyright (c) 2026 Ivan0xFF")
#include "ounce/ounce_Picture.h"

#include <algorithm>
#include <cmath>

#include "ounce/ounce_Hud.h"
#include "ounce/ounce_RenderTargetPool.h"
#include "ounce/ounce_SettingKeys.h"
#include "patches.h"
#include "ui2d/ui2d_Pane.h"

namespace {

uint64_t Choose(ounce::PixelSize size, uint64_t game) { return size.width != 0 ? size.GetWord() : game; }

constexpr uint64_t kGraphicsHeap = 0x34900000, kGraphicsHeapInside = 0x348ffe20;   // (its size, and without the heap's own head)
bool IsGraphicsHeap(uint64_t size) { return size == kGraphicsHeap || size == kGraphicsHeapInside; }

}  // namespace

// ---- sizes (the width, and the height above it)

// (nnMain: the window's textures; the display settings' picture, and the scene that the upscaler takes in)
PATCH_AT(0x81222ee4, word(0xf2c0b408), after, x8, window_size, as(x8, size)) { return Choose(ounce::GetBootPictureSize(), size); }
PATCH_AT(0x832139f8, word(0xf2c0b408), after, x8, picture_size, as(x8, size)) { return Choose(ounce::GetWidePicture(), size); }
PATCH_AT(0x83213a04, word(0xf2c08708), after, x8, scene_size, as(x8, size)) { return Choose(ounce::GetWideScene(), size); }

// ---- the camera (camera_view_loop: only the main one passes; culling reads the same projection)

PATCH_AT(0x804e5334, word(0xbd414260), after, s0, camera_ratio, as(s0, ratio)) {
    const float frame = ounce::GetFrameShape().ratio;
    return frame > 0 && std::abs(ratio - 16.0f / 9.0f) <= 0.01f ? frame : ratio;
}
// (the tangent of the half angle is scaled)
PATCH_AT(0x804e52f8, word(0xbd413e60), after, s0, camera_angle, as(s0, fovy)) {
    constexpr float kScales[] = {0.8f, 0.9f, 1.0f, 1.1f, 1.2f, 1.3f, 1.4f};   // (field_of_view's choices)
    constexpr float kWidest = 3.0f;
    const float scale = kScales[host::GetSettings().Get(ounce::setting::FIELD_OF_VIEW)];
    return scale == 1.0f ? fovy : std::min(2.0f * std::atan(std::tan(fovy * 0.5f) * scale), kWidest);
}

// ---- movies, in the middle 16:9 of a wider picture (the movie layer's viewport in its draw's stack frame)

PATCH_AT(0x83b7c758, word(0xa941a269), after, none, movie_viewport, as(x29, frame)) {
    const float margin = ounce::GetFrameShape().margin;
    if (margin <= 0) return;
    float &left = At<float>(frame - 32), &right = At<float>(frame - 24);
    const float inset = (right - left) * margin;
    left += inset, right -= inset;
}

// ---- the HUD (ui_pane_build, a pane's translate about to be stored)

PATCH_AT(0x81549918, word(0xfc06c260), before, q0, pane_place, as(x19, pane), as(x21, index), as(q0, translate)) {
    nn::util::Float2 place;
    memcpy(&place, &translate, sizeof(place));
    place = ounce::GetHud().GetPanePlace(At<ui2d::Pane>(pane), static_cast<s32>(index), place);
    memcpy(&translate, &place, sizeof(place));
    return translate;
}

// ---- the heap that the render targets' pool lies in (f_83b7b340: its size, then its use against its budget; f_80b72340: a heap of what it can
// still give, which keeps the game's size)

PATCH_AT(0x83b7b438, word(0xaa1703e2), after, x0, graphics_heap_size, as(x0, size)) {
    return IsGraphicsHeap(size) ? size + ounce::GetRenderTargetPoolGrowth() : size;
}
PATCH_AT(0x83b7b4dc, word(0xd63f0100), after, x0, graphics_heap_use, as(x0, use), as(x21, budgets), as(x22, index)) {
    const uint64_t growth = ounce::GetRenderTargetPoolGrowth();
    return IsGraphicsHeap(At<uint64_t>(budgets + index * sizeof(uint64_t))) && use > growth ? use - growth : use;
}
PATCH_AT(0x80b723a4, word(0x52800024), after, x0, graphics_heap_rest, as(x0, size)) {
    const uint64_t growth = ounce::GetRenderTargetPoolGrowth();
    return size > growth ? size - growth : size;
}
