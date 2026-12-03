#include "ui2d/ui2d_LayoutDrawer.h"

namespace ui2d {

PaneIterator::PaneIterator(const Layout& layout)
    : m_Layout(layout), m_pLastPane(layout.GetShared().pLastPane), m_PaneCount(layout.GetPaneCount()) {
    if (m_pLastPane == nullptr || m_pLastPane->GetIndex() == 0) return;
    m_State = LastPane::Before;
    const Pane* pParent = m_pLastPane->GetParent();
    if (pParent->GetKind() == PaneKind::Group && pParent->pContent->pGroup->pOrder != nullptr) m_State = LastPane::GroupBefore;
}

s32 PaneIterator::GetEndOf(const Pane& pane) const {
    const s32 end = pane.GetEnd();
    return end == -1 ? m_PaneCount : end;
}

s32 PaneIterator::Next() {
    for (;;) {
        Advance();
        ++m_Index;
        if (m_Index >= m_PaneCount) return End;
        m_pGroup = m_GroupDepth >= 0 ? &m_Groups[m_GroupDepth] : nullptr;
        if (LeaveGroup() || EnterGroup()) continue;
        const Pane& pane = m_Layout.GetPane(m_Index);
        if ((pane.flags & Pane::Flag_Visible) == 0) {
            m_Index = m_Layout.GetEnd(m_Index) - 1;
        } else if ((pane.flags & Pane::Flag_Drawn) != 0) {
            return m_Index;
        }
    }
}

s32 PaneIterator::SkipLastPane(Place& group) {
    m_State = LastPane::GroupSiblings;
    m_SkippedPlace = group.place;
    ++group.place;
    return group.pOrder->GetIndex(group.place) - 1;
}

void PaneIterator::AdvanceGroup() {
    Place& group = *m_pGroup;
    if (group.place + 1 < group.pOrder->count) {
        ++group.place;
        const s32 index = group.pOrder->GetIndex(group.place);
        m_Index = index - 1;
        if (m_State != LastPane::GroupBefore || GetLastPaneIndex() != index) return;
        if (group.place == group.pOrder->count - 1) {
            m_State = LastPane::GroupItself;
        } else {
            m_Index = SkipLastPane(group);
        }
    } else if (m_State == LastPane::GroupSiblings && IsLastPanesGroup(group)) {
        m_State = LastPane::GroupItself;
        group.place = m_SkippedPlace;
        m_Index = group.pOrder->GetIndex(group.place) - 1;
    }
}

void PaneIterator::Advance() {
    if (m_Index + 1 == m_PaneCount && m_pGroup != nullptr && m_State != LastPane::GroupItself) AdvanceGroup();
    switch (m_State) {
    case LastPane::Before: {
        if (m_Index + 1 != GetLastPaneIndex()) return;
        const s32 end = GetEndOf(*m_pLastPane);
        if (end == GetEndOf(*m_pLastPane->GetParent())) {
            m_State = LastPane::None;   // (it is the last one)
            return;
        }
        m_State = LastPane::Siblings;
        m_Index = end - 1;
        return;
    }
    case LastPane::Siblings:
        if (m_Index + 1 != GetEndOf(*m_pLastPane->GetParent())) return;
        m_State = LastPane::Itself;
        m_Index = GetLastPaneIndex() - 1;
        return;
    case LastPane::Itself:
        if (m_Index + 1 != GetEndOf(*m_pLastPane)) return;
        m_State = LastPane::Done;
        m_Index = GetEndOf(*m_pLastPane->GetParent()) - 1;
        return;
    default: return;
    }
}

bool PaneIterator::LeaveGroup() {
    if (m_pGroup == nullptr) return false;
    Place& group = *m_pGroup;
    if (m_Index < m_Layout.GetEnd(group.pOrder->GetIndex(group.place))) return false;
    const bool isDone = m_State == LastPane::GroupItself && IsLastPanesGroup(group);
    if (isDone) {
        m_State = LastPane::GroupDone;
    } else if (group.place + 1 < group.pOrder->count) {
        ++group.place;
        const s32 index = group.pOrder->GetIndex(group.place);
        m_Index = index;
        if (m_State != LastPane::GroupBefore || GetLastPaneIndex() != index) return false;
        if (group.place == group.pOrder->count - 1) {
            m_State = LastPane::GroupItself;
            return false;
        }
        m_Index = SkipLastPane(group);
        return true;
    } else if (m_State == LastPane::GroupSiblings && IsLastPanesGroup(group)) {
        m_State = LastPane::GroupItself;
        group.place = m_SkippedPlace;
        m_Index = group.pOrder->GetIndex(group.place) - 1;
        return true;
    }
    --m_GroupDepth;
    m_pGroup = m_GroupDepth >= 0 ? &m_Groups[m_GroupDepth] : nullptr;
    m_Index = group.pOrder->pOwner->GetEnd() - 1;
    return true;
}

bool PaneIterator::EnterGroup() {
    const Pane& pane = m_Layout.GetPane(m_Index);
    if (!pane.IsDrawn() || pane.GetKind() != PaneKind::Group) return false;
    const DrawOrder* pOrder = pane.pContent->pGroup->pOrder;
    if (pOrder == nullptr || pOrder->count == 0) return false;
    ++m_GroupDepth;
    m_pGroup = &m_Groups[m_GroupDepth];
    *m_pGroup = {pOrder, 0};
    const s32 index = pOrder->GetIndex(0);
    m_Index = index - 1;
    if (m_State == LastPane::GroupBefore && GetLastPaneIndex() == index) {
        if (pOrder->count == 1) {
            m_State = LastPane::GroupItself;
        } else {
            m_Index = SkipLastPane(*m_pGroup);
        }
    }
    return true;
}

}  // namespace ui2d
