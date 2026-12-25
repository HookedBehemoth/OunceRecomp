#pragma once

#include <array>

#include "nn/types.h"
#include "ui2d/ui2d_Capture.h"
#include "ui2d/ui2d_DrawState.h"
#include "ui2d/ui2d_Layout.h"
#include "ui2d/ui2d_Material.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

/// What a pane is drawn with
struct PaneDrawInfo {
    DrawState& state;
    const GraphicsResource& resource;
    const View& view;
    u32 bufferIndex = 0;                          // the frame's
    const nn::gfx::BlendState* pBlend = nullptr;
};
/// Draws what the pane itself shows
void DrawPane(const Pane& pane, const PaneDrawInfo& info);

/// What is drawn into, in which part of it, for which panes of a layout
struct TargetEntry {
    enum class Kind : u32 {
        Capture = 0,          // a capture's texture
        SkippedCapture = 1,   // a capture that is not drawn now: nothing under it is walked
        Clip = 2,             // a pane's rectangle
    };
    static constexpr s32 NoPane = -1;

    const ColorView* pColorView = nullptr;
    TargetBinder* pBinder = nullptr;
    const agl::TextureData* pTexture = nullptr;
    const View* pView = nullptr;
    const Pane* pCapturePane = nullptr;
    const LayoutShared* pLayout = nullptr;
    Rect viewport;
    Scissor scissor;
    s32 firstPane = NoPane;
    s32 lastPane = NoPane;
    Kind kind = Kind::Clip;
    bool hasViewport = false;
    bool hasScissor = false;
    bool isTargetKept = false;   // only the scissor is bound again: what is pushed over it has the same target

    /// It is bound again. (isForced: the target and viewport in any case)
    void Restore(DrawState& state, Framebuffer& framebuffer, bool isForced) const;
};

class TargetStack {
public:
    static constexpr s32 Capacity = 0x40;

    void Reset(const TargetEntry& entry) {
        m_Top = 0;
        m_Entries[0] = entry;
    }
    void Push(const TargetEntry& entry) { m_Entries[++m_Top] = entry; }
    void Pop() { --m_Top; }
    TargetEntry& Top() { return m_Entries[m_Top]; }

private:
    std::array<TargetEntry, Capacity> m_Entries;
    s32 m_Top = 0;
};

/// Walks the panes of a layout in the order they are drawn in: the tree's, but groups have their own order, and one pane may
/// come after all its siblings
class PaneIterator {
public:
    static constexpr s32 End = -1;

    explicit PaneIterator(const Layout& layout);
    /// The next pane that is drawn
    s32 Next();
    s32 GetIndex() const { return m_Index; }
    /// The walk goes on after the pane
    void SetIndex(s32 index) { m_Index = index; }

private:
    static constexpr s32 MaxGroups = 5;

    enum class LastPane : s32 {
        None = 0,
        // among the panes of the tree
        Before = 1,
        Siblings = 2,   // it was left out, what comes after it is walked
        Itself = 3,
        Done = 4,
        // in a group's order
        GroupBefore = 5,
        GroupSiblings = 6,
        GroupItself = 7,
        GroupDone = 8,
    };
    struct Place {
        const DrawOrder* pOrder = nullptr;
        s32 place = 0;
    };

    s32 GetEndOf(const Pane& pane) const;
    s32 GetLastPaneIndex() const { return m_pLastPane != nullptr ? m_pLastPane->GetIndex() : -1; }
    bool IsLastPanesGroup(const Place& group) const { return m_pLastPane->GetParent() == group.pOrder->pOwner; }
    // DEVIATION(ui2d-last-pane-skipped)
    /// The order's last pane is left out for now: the index before the one that comes instead
    s32 SkipLastPane(Place& group);
    void Advance();
    void AdvanceGroup();
    bool LeaveGroup();
    bool EnterGroup();

    const Layout& m_Layout;
    const Pane* m_pLastPane;
    s32 m_PaneCount;
    s32 m_Index = -1;
    s32 m_GroupDepth = -1;
    Place m_Groups[MaxGroups];
    Place* m_pGroup = nullptr;
    LastPane m_State = LastPane::None;
    s32 m_SkippedPlace = -1;
};

/// For layouts whose constants are written as they are drawn: what the panes' functions take
struct ConstantsAtDraw {
    struct Objects {
        void* pDevice = nullptr;
        void* pAllocator = nullptr;
        void* pCallback = nullptr;
        void* pRing = nullptr;
        void* pUnk20 = nullptr;
    };

    Objects objects;
    f32 values[2] = {};
};

/// What a pane's content writes its constants with, as the layout is drawn (PaneContent::WriteConstants)
struct PaneConstantsInfo {
    struct Arguments {
        ConstantsAtDraw::Objects objects;
        void* pUnk28 = nullptr;
        s32 bufferIndex = 0;
        f32 values[2] = {};
        u8 isAtDraw = 1;
        u8 reserved3d = 0;
        u8 unk3e = 1;
        u8 reserved3f = 0;
    };
    static_assert(sizeof(Arguments) == 0x40);

    const Pane* pPane;
    const Layout* pLayout;
    const Arguments* pArguments;
};

/// Draws a layer's layouts
class LayoutDrawer {
public:
    struct Setting {
        nn::gfx::CommandBuffer& commands;
        agl::DrawHolder& holder;
        agl::RenderBuffer& buffer;
        Framebuffer& framebuffer;
        const GraphicsResource& resource;
        u32 bufferIndex;
        RenderTargetInfo target;
        ConstantsAtDraw constants;
    };
    /// How a layout is drawn
    struct Place {
        const View* pView = nullptr;
        const ColorView* pColorView = nullptr;
        TargetBinder* pBinder = nullptr;
        const Pane* pCapturePane = nullptr;
        Viewport viewport;
        Scissor scissor;
        bool hasViewport = false;
        bool hasScissor = false;
        bool hasConstantsAtDraw = false;

        TargetEntry MakeEntry() const;
    };

    explicit LayoutDrawer(const Setting& setting);
    void Draw(const Layout& layout, const Place& place);

private:
    /// A layout's walk
    struct Walk {
        const Layout& layout;
        const LayoutShared& shared;
        const Place& place;
        const View* pView;
        PaneIterator iterator;
    };

    void DrawLayout(const Layout& layout, const Place& place);
    void DrawInPane(const Layout& layout);
    void DrawWithTop(const Layout& layout);
    void DrawWalkedPane(Walk& walk, const Pane& pane);
    void DrawLayoutsIn(const Pane& pane);
    void LeaveTargets(Walk& walk);
    TargetEntry BeginCapture(const Walk& walk, const Pane& pane);
    Scissor CalcClip(const Walk& walk, const Pane& pane, const TargetEntry& top) const;
    void WriteConstants(const Pane& pane) const;
    void FreeTextures(const Layout& layout) const;

    const Setting& m_Setting;
    DrawState m_State;
    TargetStack m_Stack;
    bool m_HasConstantsAtDraw = false;
};

}  // namespace ui2d
