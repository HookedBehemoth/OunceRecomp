#include "nn/util/util_Memory.h"
#include "ounce/ounce_Hud.h"
#include "ui2d/ui2d_Layout.h"

namespace ui2d {

void Layout::BuildPanes(const LayoutBuildArg& arg) {
    constexpr u8 kNothing = 0xff;
    const LayoutSource& source = *arg.pSource;
    const LayoutNames& file = *source.pNames;
    m_PaneCount = static_cast<u16>(file.paneCount);
    m_pPanes = static_cast<Pane*>(AllocateMemory(m_PaneCount * sizeof(Pane), alignof(Pane), source.pHeap));
    m_pTree = static_cast<TreeNode*>(AllocateMemory(m_PaneCount * sizeof(TreeNode), alignof(TreeNode), source.pHeap));
    nn::util::FillMemory(m_pTree, kNothing, m_PaneCount * sizeof(TreeNode));

    PaneBuildArg paneArg{&arg, this, m_Extensions};
    for (s32 i = 0; i < m_PaneCount; ++i) {
        const LayoutNames::PaneRecord& record = *file.ppPanes[i];
        m_pTree[i] = {static_cast<u16>(record.end), static_cast<u16>(record.parent), record.value3e, record.value40};
        Pane& pane = m_pPanes[i];
        nn::util::FillMemory(&pane, 0, sizeof(pane));
        pane.indexa4 = -1;
        paneArg.index = i;
        if (source.pTemplate != nullptr) paneArg.pTemplate = &source.pTemplate->pLayout->m_pPanes[i];
        BuildPane(&pane, paneArg);
        if (paneArg.pTemplate != nullptr) continue;   // (its place, too, is the template's)
        // DEVIATION(hud-shape)
        const nn::util::Float2 place = ounce::GetHud().GetPanePlace(pane, i, {pane.translate[0], pane.translate[1]});
        pane.translate[0] = place.x;
        pane.translate[1] = place.y;
    }
}

}  // namespace ui2d
