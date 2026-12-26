#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace sead {
class SafeString;
}  // namespace sead

namespace game {

/// A heap's size as the game's configuration has it (System/HeapSize)
struct HeapBudget {
    static constexpr s64 Unlimited = -1;

    s64 size;
    bool isThere;
};
struct HeapBudgets {
    const u8* pFile;   // (a BYML)

    /// The heap's of that name
    GUEST_REPLACE() HeapBudget Read(const sead::SafeString& name) const;
};
extern const HeapBudgets* const s_pHeapBudgets;

}  // namespace game
