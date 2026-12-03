#pragma once

#include "nn/types.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

struct LayoutListNode {
    LayoutListNode* pPrev = nullptr;
    LayoutListNode* pNext = nullptr;
};

/// A layout file's names
struct LayoutResource {
    u8 reserved000[0x110] = {};
    const u64* pPartHashes = nullptr;   // +0x110: the hashes of the parts' names
};
static_assert(NN_OFFSETOF(LayoutResource, pPartHashes) == 0x110);

struct LayoutNames {
    u8 reserved00[0x20] = {};
    const char* const* ppPaneNames = nullptr;   // +0x20
};

/// A layout with the game's object around it
struct LayoutWrapper {
    u8 reserved00[0x60] = {};
    Layout* pLayout = nullptr;   // +0x60
};

/// The layouts that stand in a pane of another layout
struct EmbeddedPart {
    struct Entry {
        const LayoutWrapper* pWrapper = nullptr;
        u64 unk08 = 0;
    };

    u8 reserved000[0x198] = {};
    const Entry* pEntries = nullptr;   // +0x198: up to the first without a layout
    s32 entryCount = 0;                // +0x1a0
    u8 reserved1a4[0x14] = {};
};
static_assert(sizeof(EmbeddedPart) == 0x1b8);

/// What a layout shares with the layouts in its panes
struct LayoutShared {
    const LayoutResource* pResource = nullptr;
    u8 reserved08[0x48] = {};
    const EmbeddedPart* pParts = nullptr;   // +0x50
    u8 reserved58[0x48] = {};
    void* pCanvas = nullptr;                // +0xa0
    Pane* pLastPane = nullptr;              // +0xa8: drawn after all of its siblings
    u8 isYDown = 0;                         // +0xb0
    u8 drawsOutsideCapture = 0;             // +0xb1: in another layout's pane it is drawn into what was the target before
};
static_assert(NN_OFFSETOF(LayoutShared, pParts) == 0x50);
static_assert(NN_OFFSETOF(LayoutShared, pLastPane) == 0xa8);

class Layout {
public:
    static constexpr u8 Flag_Visible = 1u << 0;
    static constexpr u32 Flag_ConstantsAtDraw = 1u << 1;

    struct TreeNode {
        u16 end = 0;      // the index after the last pane under it; 0xffff: none
        u16 parent = 0;   // 0xffff: none
        u16 unk4 = 0;
        u16 unk6 = 0;
    };
    static constexpr u16 NoIndex = 0xffff;

    Pane& GetPane(s32 index) const { return m_pPanes[index]; }
    s32 GetPaneCount() const { return m_PaneCount; }
    s32 GetIndex(const Pane& pane) const { return static_cast<s32>(&pane - m_pPanes); }
    /// The index after the last pane under it, -1: no more
    s32 GetEnd(s32 index) const { return ToIndex(m_pTree[index].end); }
    s32 GetParent(s32 index) const { return ToIndex(m_pTree[index].parent); }
    Pane* GetRootParent() const { return m_pRootParent; }
    const char* GetPaneName(s32 index) const { return m_pNames->ppPaneNames[index]; }
    const LayoutShared& GetShared() const { return m_Shared; }
    bool IsVisible() const { return (m_Flags & Flag_Visible) != 0; }
    bool HasConstantsAtDraw() const { return (m_Flags & Flag_ConstantsAtDraw) != 0; }

    /// The layouts that stand in the pane, in the list's order: function(layout)
    template <typename F>
    void ForEachChildLayout(s32 paneIndex, F&& function) const {
        const auto* pEnd = reinterpret_cast<const Layout*>(&m_Children);
        const Layout* pLayout = GetFirstChild();
        while (pLayout != pEnd && pLayout->m_ParentPane < paneIndex) pLayout = pLayout->GetNext();
        for (; pLayout != pEnd && pLayout->m_ParentPane == paneIndex; pLayout = pLayout->GetNext()) function(*pLayout);
    }

private:
    static s32 ToIndex(u16 index) { return index == NoIndex ? -1 : index; }
    const Layout* GetFirstChild() const { return reinterpret_cast<const Layout*>(m_Children.pNext); }
    const Layout* GetNext() const { return reinterpret_cast<const Layout*>(m_Node.pNext); }

    LayoutListNode m_Node;              // +0x000: in the list of the layout whose pane it is in
    LayoutShared m_Shared;              // +0x010
    [[maybe_unused]] u8 m_Reserved0c8[0x30] = {};
    const LayoutNames* m_pNames = nullptr;   // +0x0f8
    Pane* m_pPanes = nullptr;           // +0x100
    Pane* m_pRootParent = nullptr;      // +0x108
    const TreeNode* m_pTree = nullptr;  // +0x110
    [[maybe_unused]] u8 m_Reserved118[0x10] = {};
    LayoutListNode m_Children;          // +0x128: the layouts in its panes, by the pane's index
    u32 m_Flags = 0;                    // +0x138
    u16 m_PaneCount = 0;                // +0x13c
    s16 m_ParentPane = 0;               // +0x13e: the pane it is in

    friend struct LayoutLayoutAssert;
};
struct LayoutLayoutAssert {
    static_assert(NN_OFFSETOF(Layout, m_Shared) == 0x10);
    static_assert(NN_OFFSETOF(Layout, m_pNames) == 0xf8);
    static_assert(NN_OFFSETOF(Layout, m_pTree) == 0x110);
    static_assert(NN_OFFSETOF(Layout, m_Children) == 0x128);
    static_assert(NN_OFFSETOF(Layout, m_ParentPane) == 0x13e);
};

}  // namespace ui2d
