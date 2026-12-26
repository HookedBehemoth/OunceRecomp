#pragma once

#include "nn/types.h"
#include "nn/util/util_IntrusiveList.h"
#include "ui2d/ui2d_Pane.h"

namespace ui2d {

/// A layout file's names
struct LayoutResource {
    u8 reserved000[0x110] = {};
    const u64* pPartHashes = nullptr;   // +0x110: the hashes of the parts' names
};
static_assert(NN_OFFSETOF(LayoutResource, pPartHashes) == 0x110);

struct LayoutNames {
    struct PaneRecord {
        u8 reserved00[0x28] = {};
        u32 parent = 0;       // +0x28: 0xffff: none
        u8 reserved2c[8] = {};
        u32 end = 0;          // +0x34: the index after the last pane under it
        u8 reserved38[6] = {};
        u16 value3e = 0;      // +0x3e: into Layout::TreeNode
        u16 value40 = 0;      // +0x40: the same
    };

    u8 reserved00[0x18] = {};
    const char* pName = nullptr;                // +0x18: the layout's ("PlayerStatus_00")
    const char* const* ppPaneNames = nullptr;   // +0x20
    const PaneRecord* const* ppPanes = nullptr;   // +0x28
    u8 reserved30[8] = {};
    u32 paneCount = 0;                          // +0x38
};
static_assert(NN_OFFSETOF(LayoutNames, ppPaneNames) == 0x20);
static_assert(NN_OFFSETOF(LayoutNames, paneCount) == 0x38);
static_assert(NN_OFFSETOF(LayoutNames::PaneRecord, end) == 0x34);
static_assert(NN_OFFSETOF(LayoutNames::PaneRecord, value40) == 0x40);

/// A layout with the game's object around it
struct LayoutWrapper {
    u8 reserved00[0x60] = {};
    Layout* pLayout = nullptr;   // +0x60
};

/// The layouts that stand in a pane of another layout
struct EmbeddedPart {
    struct Entry {
        const LayoutWrapper* pWrapper = nullptr;
        u64 reserved08 = 0;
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

/// The memory a layout is made in (a heap of the game's behind its own interface)
struct LayoutHeap;
GUEST_CALL() void* AllocateMemory(u64 size, s32 alignment, LayoutHeap* pHeap);

/// What a layout is made from
struct LayoutSource {
    /// A layout made from the same file, whose panes are copied as they are now
    struct Template {
        u8 reserved00[0x40] = {};
        const Layout* pLayout = nullptr;   // +0x40
    };

    const LayoutNames* pNames = nullptr;   // +0x00: the file's
    u8 reserved08[0x20] = {};
    LayoutHeap* pHeap = nullptr;           // +0x28
    u8 reserved30[0x70] = {};
    const Template* pTemplate = nullptr;   // +0xa0: or null
};
static_assert(NN_OFFSETOF(LayoutSource, pHeap) == 0x28);
static_assert(NN_OFFSETOF(LayoutSource, pTemplate) == 0xa0);
struct LayoutBuildArg {
    const LayoutSource* pSource = nullptr;
};
struct PaneBuildArg {
    const LayoutBuildArg* pBuild = nullptr;   // +0x00
    Layout* pLayout = nullptr;                // +0x08
    void* pExtensions = nullptr;              // +0x10: the layout's +0x118
    const Pane* pTemplate = nullptr;          // +0x18: or null: made from the file
    s32 index = -1;                           // +0x20
};
static_assert(NN_OFFSETOF(PaneBuildArg, index) == 0x20);
/// A pane from its record in the file, or as its template is
GUEST_CALL() void BuildPane(Pane* pPane, const PaneBuildArg& arg);

class Layout {
public:
    static constexpr u8 Flag_Visible = 1u << 0;
    static constexpr u32 Flag_ConstantsAtDraw = 1u << 1;

    struct TreeNode {
        u16 end = 0;      // the index after the last pane under it; 0xffff: none
        u16 parent = 0;   // 0xffff: none
        u16 reserved4 = 0;
        u16 reserved6 = 0;
    };
    static constexpr u16 NoIndex = 0xffff;

    Pane& GetPane(s32 index) const { return m_pPanes[index]; }
    s32 GetPaneCount() const { return m_PaneCount; }
    /// The panes and their tree from the file. Those of the HUD's corners take their places in a frame that is not 16:9 (ounce::Hud)
    GUEST_REPLACE() void BuildPanes(const LayoutBuildArg& arg);
    s32 GetIndex(const Pane& pane) const { return static_cast<s32>(&pane - m_pPanes); }
    /// The index after the last pane under it, -1: no more
    s32 GetEnd(s32 index) const { return ToIndex(m_pTree[index].end); }
    s32 GetParent(s32 index) const { return ToIndex(m_pTree[index].parent); }
    Pane* GetRootParent() const { return m_pRootParent; }
    const LayoutNames* GetNames() const { return m_pNames; }
    const char* GetName() const { return m_pNames->pName; }
    const char* GetPaneName(s32 index) const { return m_pNames->ppPaneNames[index]; }
    const LayoutShared& GetShared() const { return m_Shared; }
    bool IsVisible() const { return (m_Flags & Flag_Visible) != 0; }
    bool HasConstantsAtDraw() const { return (m_Flags & Flag_ConstantsAtDraw) != 0; }

    /// The layouts that stand in the pane, in the list's order: function(layout)
    template <typename F>
    void ForEachChildLayout(s32 paneIndex, F&& function) const {
        auto it = m_Children.begin();
        const auto end = m_Children.end();
        while (it != end && it->m_ParentPane < paneIndex) ++it;
        for (; it != end && it->m_ParentPane == paneIndex; ++it) function(*it);
    }

private:
    static s32 ToIndex(u16 index) { return index == NoIndex ? -1 : index; }

    nn::util::IntrusiveListNode m_Node;   // +0x000: in the list of the layout whose pane it is in
    LayoutShared m_Shared;              // +0x010
    [[maybe_unused]] u8 m_Reserved0c8[0x30] = {};
    const LayoutNames* m_pNames = nullptr;   // +0x0f8
    Pane* m_pPanes = nullptr;           // +0x100
    Pane* m_pRootParent = nullptr;      // +0x108
    TreeNode* m_pTree = nullptr;        // +0x110
    u8 m_Extensions[0x10] = {};         // +0x118: the panes' (PaneBuildArg)
    nn::util::IntrusiveList<Layout, &Layout::m_Node> m_Children;   // +0x128: the layouts in its panes, by the pane's index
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
