#include "ounce/ounce_Hud.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "nn/util/util_ContainerOf.h"
#include "ounce/ounce_Picture.h"
#include "ui2d/ui2d_Layout.h"
#include "ui2d/ui2d_View.h"

namespace ounce {

namespace {

using nn::util::Float2;

constexpr f32 kGridWidth = 3840, kGridHeight = 2160, kGridRatio = kGridWidth / kGridHeight;
constexpr u32 kTranslateChanged = 1u << 6;   // (of a pane's changes)

constinit Hud s_Hud;

/// (screen, pane, the corner: x -1 left, 1 right; y -1 bottom, 1 top.) With pShown or pHidden the pane is moved only while that one of
/// its layout is shown, and is not
struct Anchor {
    const char *pLayout, *pPane;
    f32 x, y;
    const char *pShown = nullptr, *pHidden = nullptr;

    bool IsGated() const { return pShown != nullptr || pHidden != nullptr; }
};
constexpr Anchor kAnchors[] = {
    {"PlayerStatus_00", "N_ScaleL_00", -1, 1},   // the hearts, the magic, the guide to the directional buttons
    {"PlayerStatus_00", "N_ScaleR_00", 1, 1},    // the item buttons
    {"PlayerStatus_00", "N_SubItemBaseFishing_00", 1, 1},
    {"PlayerStatus_00", "N_VRS_00", 1, 1},
    // The minimap's own nodes are placed by the game's code; what they hang on is not. Its icons are one tree with those of the
    // pause menu's map (N_Common_00, N_LocalMap_00)
    {"MapMenu_00", "N_MiniMap_00", 1, -1, nullptr, "N_LocalMap_00"},      // its art and its edges
    {"MapMenu_00", "N_MiniMapCap_00", 1, -1, nullptr, "N_LocalMap_00"},   // (its edges' captures)
    {"MapMenu_00", "N_EventEndIn_01", 1, -1, nullptr, "N_LocalMap_00"},   // its frame and the floor
    {"MapMenu_00", "N_VRS_00", 1, -1},
    {"MapMenu_00", "N_Common_00", 1, -1, "N_MiniMap_00", "N_LocalMap_00"},   // its icons
    {"SaveLoadIcon_00", "N_InOut_00", -1, -1},
};

/// What the grid keeps of a frame's width and of its height
Float2 GetGridShare() {
    const f32 ratio = GetFrameShape().ratio;
    if (ratio <= 0) return {1, 1};
    return {std::min(1.0f, kGridRatio / ratio), std::min(1.0f, ratio / kGridRatio)};
}
/// From the grid's middle to a corner of the frame, beyond the grid's own
Float2 GetCornerOffset(const Anchor& anchor) {
    const Float2 share = GetGridShare();
    constexpr f32 kHalfWidth = kGridWidth / 2, kHalfHeight = kGridHeight / 2;
    return {(kHalfWidth / share.x - kHalfWidth) * anchor.x, (kHalfHeight / share.y - kHalfHeight) * anchor.y};
}

/// The part of a screen that is used here
struct Screen {
    const void* pVirtuals;
    u8 reserved008[0x1b0];
    ui2d::View canvas;   // +0x1b8
};
static_assert(NN_OFFSETOF(Screen, canvas) == 0x1b8);
const void* GetScreenVirtuals(const ui2d::View& canvas) { return nn::util::ContainerOf(&canvas, &Screen::canvas)->pVirtuals; }
bool ShowsWholePicture(const ui2d::View& canvas) {
    const void* const pVirtuals = GetScreenVirtuals(canvas);
    return pVirtuals == ui2d::pWholePictureScreenVirtuals0 || pVirtuals == ui2d::pWholePictureScreenVirtuals1 || pVirtuals == ui2d::pWholePictureScreenVirtuals2 ||
           pVirtuals == ui2d::pWholePictureScreenVirtuals3;
}

const ui2d::Pane* FindPane(const ui2d::Layout& layout, const char* pName) {
    if (pName == nullptr) return nullptr;
    for (s32 i = 0; i < layout.GetPaneCount(); ++i) {
        if (std::strcmp(layout.GetPaneName(i), pName) == 0) return &layout.GetPane(i);
    }
    return nullptr;
}
bool IsShown(const ui2d::Pane* pPane) { return pPane != nullptr && (pPane->flags & ui2d::Pane::Flag_Visible) != 0; }

}  // namespace

Float2 Hud::GetCanvasScale(ui2d::View& canvas, const f32 (&projection)[4][4]) {
    if (projection[0][0] != 2 / kGridWidth || projection[1][1] != 2 / kGridHeight || ShowsWholePicture(canvas)) return {1, 1};
    const Float2 scale = GetGridShare();
    const host::ScopedLock lock(m_Mutex);
    Canvas* pPlace = std::ranges::find(m_Canvases, &canvas, &Canvas::pView);
    if (pPlace == std::end(m_Canvases)) pPlace = std::ranges::find(m_Canvases, nullptr, &Canvas::pView);
    if (pPlace != std::end(m_Canvases)) *pPlace = {&canvas, GetScreenVirtuals(canvas), scale};
    return scale;
}

bool Hud::IsAlive(const AnchoredPane& pane) {
    return pane.pPane != nullptr && pane.pPane->pLayout == pane.pLayout && pane.pLayout->GetNames() == pane.pNames && &pane.pLayout->GetPane(pane.index) == pane.pPane;
}

void Hud::Place(AnchoredPane& pane) {
    const Anchor& anchor = kAnchors[pane.anchor];
    const bool isMoved = (anchor.pShown == nullptr || IsShown(pane.pShown)) && !IsShown(pane.pHidden);
    const Float2 offset = isMoved ? GetCornerOffset(anchor) : Float2{0, 0};
    if (offset.x == pane.offset.x && offset.y == pane.offset.y) return;
    ui2d::Pane& moved = *pane.pPane;
    moved.translate[0] += offset.x - pane.offset.x, moved.translate[1] += offset.y - pane.offset.y;
    moved.changed |= moved.watched & kTranslateChanged;
    pane.offset = offset;
}

Float2 Hud::GetPanePlace(ui2d::Pane& pane, s32 index, Float2 translate) {
    ui2d::Layout& layout = *pane.pLayout;
    const Anchor* const pAnchor = std::ranges::find_if(kAnchors, [&](const Anchor& anchor) {
        return std::strcmp(layout.GetName(), anchor.pLayout) == 0 && std::strcmp(layout.GetPaneName(index), anchor.pPane) == 0;
    });
    if (pAnchor == std::end(kAnchors)) return translate;
    // (a gated one's gates may not be made yet: it is moved by the next frame)
    const Float2 offset = pAnchor->IsGated() ? Float2{0, 0} : GetCornerOffset(*pAnchor);
    const host::ScopedLock lock(m_Mutex);
    AnchoredPane* const pPlace = std::ranges::find_if(m_Panes, [&](const AnchoredPane& kept) { return kept.pPane == &pane || !IsAlive(kept); });
    if (pPlace == std::end(m_Panes)) return translate;
    *pPlace = {&pane, &layout, layout.GetNames(), index, static_cast<int>(pAnchor - kAnchors), offset, FindPane(layout, pAnchor->pShown), FindPane(layout, pAnchor->pHidden)};
    return {translate.x + offset.x, translate.y + offset.y};
}

void Hud::Reshape() {
    const Float2 scale = GetGridShare();
    const host::ScopedLock lock(m_Mutex);
    for (Canvas& canvas : m_Canvases) {
        if (canvas.pView == nullptr) continue;
        if (GetScreenVirtuals(*canvas.pView) != canvas.pScreenVirtuals) {
            canvas.pView = nullptr;
            continue;
        }
        const f32 x = scale.x / canvas.scale.x, y = scale.y / canvas.scale.y;
        for (auto* pMatrix : {&canvas.pView->block.viewProjection, &canvas.pView->block.viewProjectionYDown}) {
            for (f32(&column)[4] : *pMatrix) column[0] *= x, column[1] *= y;
        }
        canvas.scale = scale;
    }
    for (AnchoredPane& pane : m_Panes) {
        if (IsAlive(pane)) Place(pane);
    }
}

void Hud::Follow() {
    const host::ScopedLock lock(m_Mutex);
    for (AnchoredPane& pane : m_Panes) {
        if (IsAlive(pane) && kAnchors[pane.anchor].IsGated()) Place(pane);
    }
}

Hud& GetHud() { return s_Hud; }

}  // namespace ounce
