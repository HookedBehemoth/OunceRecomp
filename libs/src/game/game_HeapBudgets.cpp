#include "game/game_HeapBudgets.h"

#include "agl/agl_Parameter.h"
#include "sead/sead_SafeString.h"

namespace game {

HeapBudget HeapBudgets::Read(const sead::SafeString& name) const {
    using agl::utl::BymlDict;
    using agl::utl::BymlIter;
    BymlIter heaps, heap;
    s32 kilobytes;
    if (!BymlDict::TryGetIter(BymlIter::GetRoot(pFile), &heaps, "Heaps") || !BymlDict::TryGetIter(heaps, &heap, name.cstr()) ||
        !BymlDict::TryGetInt(heap, &kilobytes, "Size")) {
        return {0, false};
    }
    return {kilobytes == HeapBudget::Unlimited ? HeapBudget::Unlimited : s64{kilobytes} << 10, true};
}

}  // namespace game
