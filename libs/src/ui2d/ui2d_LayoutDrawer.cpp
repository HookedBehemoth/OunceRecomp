#include "ui2d/ui2d_LayoutDrawer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "engine/engine_Calls.h"
#include "engine/engine_Virtual.h"
#include "nn/util/util_Hash.h"
#include "ui2d/ui2d_Effects.h"
#include "ui2d/ui2d_TextBox.h"

namespace ui2d {

namespace {

constexpr usize kVirtual_WriteConstants = 0x20 / 8;

/// The layouts that stand in a pane without content: found by its name
const EmbeddedPart& FindEmbeddedPart(const Pane& pane) {
    const LayoutShared& shared = pane.pLayout->GetShared();
    const char* pName = pane.pLayout->GetPaneName(pane.GetIndex());
    const u64 hash = nn::util::CalculateFarmHashXo64(pName, pName != nullptr ? std::strlen(pName) : 0);
    s32 index = 0;
    while (shared.pResource->pPartHashes[index] != hash) ++index;
    return shared.pParts[index];
}

}  // namespace

// ---- Targets --------------------------------------------------------------------

void TargetEntry::Restore(DrawState& state, Framebuffer& framebuffer, bool isForced) const {
    if (isForced || !isTargetKept) {
        if (pTexture != nullptr) {
            state.SetTarget(framebuffer, *pTexture);
        } else if (pBinder != nullptr) {
            state.SetTarget(pBinder);
        } else if (pColorView != nullptr) {
            state.SetTarget(pColorView);
        }
        if (hasViewport) {
            Viewport all;
            all.rect = viewport;
            state.SetViewport(all);
        }
    }
    if (hasScissor) {
        Scissor part;
        part.x = scissor.x;
        part.y = scissor.y;
        part.width = scissor.width;
        part.height = scissor.height;
        state.SetScissor(part);
    }
}

TargetEntry LayoutDrawer::Place::MakeEntry() const {
    TargetEntry entry;
    entry.pColorView = pColorView;
    entry.pBinder = pBinder;
    entry.pView = pView;
    entry.pCapturePane = pCapturePane;
    entry.hasViewport = hasViewport;
    if (hasViewport) entry.viewport = viewport.rect;
    entry.hasScissor = hasScissor;
    if (hasScissor) entry.scissor = scissor;
    return entry;
}

// ---- Layouts --------------------------------------------------------------------

LayoutDrawer::LayoutDrawer(const Setting& setting) : m_Setting(setting), m_State(setting.commands) {}

void LayoutDrawer::Draw(const Layout& layout, const Place& place) {
    m_State.BindQuadVertices(m_Setting.resource);
    m_State.SetTarget(place.pBinder);
    if (place.hasViewport) m_State.SetViewport(place.viewport);
    if (place.hasScissor) m_State.SetScissor(place.scissor);
    TargetEntry entry = place.MakeEntry();
    entry.pLayout = &layout.GetShared();
    m_Stack.Reset(entry);
    m_HasConstantsAtDraw = place.hasConstantsAtDraw;
    DrawLayout(layout, place);
    m_State.Finish();
    place.pBinder->Begin();
}

void LayoutDrawer::DrawLayout(const Layout& layout, const Place& place) {
    if (!layout.IsVisible()) return;
    const TargetEntry entry = place.MakeEntry();
    Walk walk{layout, layout.GetShared(), place, place.pView, PaneIterator(layout)};
    for (;;) {
        const s32 index = walk.iterator.Next();
        LeaveTargets(walk);
        if (index == PaneIterator::End) break;
        const Pane& pane = layout.GetPane(index);
        if (!pane.IsDrawn()) continue;
        DrawWalkedPane(walk, pane);
        DrawLayoutsIn(pane);
    }
    if (place.hasConstantsAtDraw) FreeTextures(layout);
    entry.Restore(m_State, m_Setting.framebuffer, true);
}

void LayoutDrawer::DrawLayoutsIn(const Pane& pane) {
    if (pane.GetKind() == PaneKind::Embedded) {
        const EmbeddedPart& part = pane.pContent != nullptr ? *pane.pContent->pEmbedded : FindEmbeddedPart(pane);
        for (s32 i = 0; i < part.entryCount; ++i) {
            const LayoutWrapper* pWrapper = part.pEntries[i].pWrapper;
            if (pWrapper == nullptr) break;
            DrawInPane(*pWrapper->pLayout);
        }
    } else if (pane.GetKind() == PaneKind::Part) {
        if (const LayoutWrapper* pWrapper = *pane.pContent->ppPart) DrawInPane(*pWrapper->pLayout);
    }
    if ((pane.flags & Pane::Flag_HasChildLayouts) != 0) {
        pane.pLayout->ForEachChildLayout(pane.GetIndex(), [this](const Layout& layout) { DrawInPane(layout); });
    }
}

void LayoutDrawer::DrawInPane(const Layout& layout) {
    if (layout.GetShared().drawsOutsideCapture != 1) {
        DrawWithTop(layout);
        return;
    }
    const TargetEntry top = m_Stack.Top();
    m_Stack.Pop();
    m_Stack.Top().Restore(m_State, m_Setting.framebuffer, false);
    DrawWithTop(layout);
    m_Stack.Push(top);
    m_Stack.Top().Restore(m_State, m_Setting.framebuffer, false);
}

void LayoutDrawer::DrawWithTop(const Layout& layout) {
    const TargetEntry& top = m_Stack.Top();
    Place place;
    place.pView = top.pView;
    place.pColorView = top.pColorView;
    place.pBinder = top.pBinder;
    place.pCapturePane = top.pCapturePane;
    place.hasConstantsAtDraw = m_HasConstantsAtDraw;
    place.hasViewport = top.hasViewport;
    if (top.hasViewport) place.viewport.rect = top.viewport;
    place.hasScissor = top.hasScissor;
    if (top.hasScissor) place.scissor = top.scissor;
    DrawLayout(layout, place);
}

/// The captures and clips whose last pane was drawn
void LayoutDrawer::LeaveTargets(Walk& walk) {
    const TargetEntry* pTop = &m_Stack.Top();
    while (pTop->pLayout == &walk.shared && pTop->firstPane != TargetEntry::NoPane && pTop->lastPane != TargetEntry::NoPane) {
        const s32 index = walk.iterator.GetIndex();
        if (pTop->firstPane <= index && index <= pTop->lastPane) return;
        const TargetEntry left = *pTop;
        m_Stack.Pop();
        pTop = &m_Stack.Top();
        if (left.kind == TargetEntry::Kind::Capture) {
            m_State.MakeReadable();
            CapturePicture& capture = *left.pCapturePane->pContent->pCapture;
            if (capture.HasFilter()) {
                capture.Filter(m_State, m_Setting.holder, m_Setting.buffer, *left.pCapturePane);
                m_State.MakeReadable();
                m_State.BindQuadVertices(m_Setting.resource);
                m_State.Restore();
            }
        }
        pTop->Restore(m_State, m_Setting.framebuffer, false);
        if (pTop->pView != nullptr) walk.pView = pTop->pView;
    }
}

// ---- Panes ----------------------------------------------------------------------

void LayoutDrawer::WriteConstants(const Pane& pane) const {
    struct Arguments {
        ConstantsAtDraw::Objects objects;
        void* pUnk28 = nullptr;
        s32 bufferIndex = 0;
        f32 values[2] = {};
        u8 isAtDraw = 1;
        u8 unk3d = 0;
        u8 unk3e = 1;
        u8 unk3f = 0;
    };
    static_assert(sizeof(Arguments) == 0x40);
    const ConstantsAtDraw& constants = m_Setting.constants;
    Arguments arguments;
    arguments.objects = constants.objects;
    arguments.bufferIndex = static_cast<s32>(m_Setting.bufferIndex);
    arguments.values[0] = constants.values[0];
    arguments.values[1] = constants.values[1];
    struct Info {
        const Pane* pPane;
        const Layout* pLayout;
        const Arguments* pArguments;
    };
    const Info info{&pane, pane.pLayout, &arguments};
    engine::CallVirtual<void>("ui_pane_constants", kVirtual_WriteConstants, pane.pContent, &info);
}

void LayoutDrawer::DrawWalkedPane(Walk& walk, const Pane& pane) {
    const Material* pMaterial = pane.GetMaterial();
    Framebuffer& framebuffer = m_Setting.framebuffer;
    Effects* pEffects = pMaterial != nullptr ? pMaterial->GetActiveEffects() : nullptr;
    if (pEffects != nullptr) {
        if (!pMaterial->IsDrawn()) return;
        if (pane.GetKind() == PaneKind::Text && !pane.pContent->pTextBox->IsReady()) return;
        if (walk.place.hasConstantsAtDraw) WriteConstants(pane);
        pEffects->Draw(m_State, m_Setting.resource, framebuffer, pane, *pMaterial, *walk.pView, m_Setting.bufferIndex, m_Stack.Top());
        return;
    }
    const s32 lastPane = walk.layout.GetEnd(pane.GetIndex()) - 1;
    if (pane.GetKind() == PaneKind::Capture) {
        if (walk.place.hasConstantsAtDraw) WriteConstants(pane);
        m_Stack.Top().isTargetKept = false;
        CapturePicture& capture = *pane.pContent->pCapture;
        TargetEntry entry;
        if (capture.TakeDraw()) {
            walk.pView = &capture.view;
            entry = BeginCapture(walk, pane);
        } else {
            entry.kind = TargetEntry::Kind::SkippedCapture;
            entry.pCapturePane = &pane;
        }
        entry.pLayout = &walk.shared;
        entry.firstPane = pane.GetIndex();
        entry.lastPane = lastPane;
        m_Stack.Push(entry);
        if (entry.kind == TargetEntry::Kind::SkippedCapture) walk.iterator.SetIndex(lastPane);
        return;
    }
    if ((pane.flags & Pane::Flag_Clips) != 0) {
        m_Stack.Top().isTargetKept = true;
        TargetEntry entry = m_Stack.Top();
        entry.scissor = CalcClip(walk, pane, entry);
        entry.hasScissor = true;
        m_State.SetScissor(entry.scissor);
        entry.pLayout = &walk.shared;
        entry.firstPane = pane.GetIndex();
        entry.lastPane = lastPane;
        entry.kind = TargetEntry::Kind::Clip;
        m_Stack.Push(entry);
    }
    if (pMaterial == nullptr || !pMaterial->IsDrawn()) return;
    DrawPane(pane, {m_State, m_Setting.resource, *walk.pView, m_Setting.bufferIndex, pMaterial->pBlend});
}

Scissor LayoutDrawer::CalcClip(const Walk& walk, const Pane& pane, const TargetEntry& top) const {
    const Rect rect = pane.GetGlobalRect();
    f32 left;
    f32 right;
    f32 upper;
    f32 lower;
    if (top.pCapturePane != nullptr) {
        const Rect captured = top.pCapturePane->GetRect();
        const f32 scale = top.pCapturePane->pContent->pCapture->scale;
        const f32 x = rect.x - captured.x;
        const f32 y = rect.y - captured.y;
        const f32 height = captured.height * scale;
        left = scale * x;
        right = scale * (x + rect.width);
        upper = height - scale * (y + rect.height);
        lower = height - scale * y;
    } else {
        const Rect shown = ProjectRect(rect, walk.place.pView->block.viewProjection, walk.place.viewport, walk.shared.isYDown != 0);
        left = shown.x;
        right = shown.x + shown.width;
        upper = shown.y;
        lower = shown.y + shown.height;
    }
    const auto toPixel = [](f32 value) { return static_cast<s32>(std::ceil(value - 0.5f)); };
    const Scissor& within = top.scissor;
    const s32 x0 = std::max(std::max(toPixel(left), within.x), 0);
    const s32 y0 = std::max(std::max(toPixel(upper), within.y), 0);
    const s32 x1 = std::max(std::min(within.x + within.width, toPixel(right)), x0);
    const s32 y1 = std::max(std::min(within.y + within.height, toPixel(lower)), y0);
    Scissor clip;
    clip.x = x0;
    clip.y = y0;
    clip.width = x1 - x0;
    clip.height = y1 - y0;
    return clip;
}

TargetEntry LayoutDrawer::BeginCapture(const Walk& walk, const Pane& pane) {
    const CapturePicture& capture = *pane.pContent->pCapture;
    const CaptureTexture& texture = capture.drawn;
    Framebuffer& framebuffer = m_Setting.framebuffer;
    const bool clearsFromFramebuffer = pane.GetMaterial()->ClearsFromFramebuffer();
    const Rect rect = pane.GetGlobalRect();
    texture.Clear(m_State, framebuffer, capture.clearColor);
    if (clearsFromFramebuffer && texture.hasOwnTexture == 1) {
        const Rect shown = ProjectRect(rect, walk.place.pView->block.viewProjection, walk.place.viewport, true);
        m_State.EndTarget();
        texture.CopyFrom(m_State, m_Setting.target, shown, walk.shared.isYDown != 0);
        m_State.BarrierAfterCopy();
    } else if (clearsFromFramebuffer) {
        framebuffer.CopyTo(*texture.pDynamicTexture, rect);
    }
    texture.SetTarget(m_State, framebuffer);

    TargetEntry entry;
    if (texture.hasOwnTexture == 1) {
        entry.pColorView = &texture.colorView;
    } else {
        entry.pTexture = texture.pDynamicTexture;
    }
    entry.pView = &capture.view;
    entry.pCapturePane = &pane;
    entry.viewport = texture.viewport.rect;
    entry.scissor = texture.scissor;
    entry.hasViewport = true;
    entry.hasScissor = true;
    entry.kind = TargetEntry::Kind::Capture;
    return entry;
}

void LayoutDrawer::FreeTextures(const Layout& layout) const {
    PaneIterator iterator(layout);
    for (s32 index = iterator.Next(); index != PaneIterator::End; index = iterator.Next()) {
        const Pane& pane = layout.GetPane(index);
        if (!pane.IsDrawn()) continue;
        switch (pane.GetKind()) {
        case PaneKind::Picture:
        case PaneKind::Text:
            if (Effects* pEffects = pane.GetMaterial()->GetActiveEffects()) pEffects->FreeTextures();
            break;
        case PaneKind::Capture: {
            CapturePicture& capture = *pane.pContent->pCapture;
            if (capture.IsUsedEveryFrame()) {
                capture.FreeTextures();
            } else {
                iterator.SetIndex(layout.GetEnd(index) - 1);
            }
            break;
        }
        default: break;
        }
    }
}

}  // namespace ui2d
