#include "nn/util/util_Math.h"
#include "nn/util/util_MinMax.h"
#include "ui2d/ui2d_Pane.h"

#include "ui2d/ui2d_Layout.h"

namespace ui2d {

namespace {

enum BasePosition : u32 { Base_LeftOrTop = 0, Base_Center = 1, Base_RightOrBottom = 2, Base_Count = 3 };

f32 NotNegative(f32 value) { return value < 0.0f ? 0.0f : value; }

}  // namespace

Material* Pane::GetMaterial() const {
    switch (GetKind()) {
    case PaneKind::Picture:
    case PaneKind::Text:
    case PaneKind::Capture: return pContent->pMaterial;
    default: return nullptr;
    }
}

s32 Pane::GetIndex() const { return pLayout->GetIndex(*this); }

s32 Pane::GetEnd() const { return pLayout->GetEnd(GetIndex()); }

Pane* Pane::GetParent() const {
    const s32 index = GetIndex();
    if (index == 0) return pLayout->GetRootParent();
    const s32 parent = pLayout->GetParent(index);
    return parent == -1 ? nullptr : &pLayout->GetPane(parent);
}

Rect Pane::GetRect() const {
    f32 width = size[0];
    f32 height = size[1];
    if ((flags & Flag_Extends) != 0) {
        if ((flags & Flag_ExtendsWidth) != 0) {
            width += extension;
        } else {
            height += extension;
        }
    }
    const u32 base = flags >> BasePositionShift & BasePositionMask;
    Rect rect;
    switch (base % Base_Count) {
    case Base_LeftOrTop: rect.x = 0.0f; break;
    case Base_Center: rect.x = width * -0.5f; break;
    case Base_RightOrBottom: rect.x = -width; break;
    }
    switch (base / Base_Count % Base_Count) {
    case Base_LeftOrTop: rect.y = -height; break;
    case Base_Center: rect.y = height * -0.5f; break;
    case Base_RightOrBottom: rect.y = 0.0f; break;
    }
    rect.width = NotNegative(width);
    rect.height = NotNegative(height);
    return rect;
}

Rect Pane::GetGlobalRect() const {
    const Rect rect = GetRect();
    const f32 xs[2] = {rect.x, rect.x + rect.width};
    const f32 ys[2] = {rect.y, rect.y + rect.height};
    f32 least[2];
    f32 most[2];
    for (s32 i = 0; i < 2; ++i) {
        const auto place = [&](f32 x, f32 y) {
            return globalMatrix.translation[i] + nn::util::math::fma(globalMatrix.axisY[i], y, globalMatrix.axisX[i] * x);
        };
        const f32 corners[4] = {place(xs[0], ys[0]), place(xs[1], ys[0]), place(xs[0], ys[1]), place(xs[1], ys[1])};
        least[i] = nn::util::Min(nn::util::Min(nn::util::Min(corners[0], corners[1]), corners[2]), corners[3]);
        most[i] = nn::util::Max(nn::util::Max(nn::util::Max(corners[0], corners[1]), corners[2]), corners[3]);
    }
    return {least[0], least[1], NotNegative(most[0] - least[0]), NotNegative(most[1] - least[1])};
}

}  // namespace ui2d
