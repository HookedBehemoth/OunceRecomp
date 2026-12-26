#pragma once
// The scene's components: found by their number, by the thread that owns them alone unless the scene lets any thread

#include "engine/engine_Boundary.h"
#include "gsys/gsys_FrameTimer.h"
#include "nn/types.h"

namespace game {

struct GUEST_CLASS() SceneComponent {
    /// sead's run-time cast: the object as the type (engine::MakeTypeObject), else null
    GUEST_VIRTUAL(0x0) const void* Cast(const void* pType) const;
};

struct SceneComponents {
    enum Index : s32 {
        Index_Rooms = 29,
        Index_Unk31 = 31,
    };
    static constexpr u8 Flag_OwnerOnly = 1u << 5;

    struct Table {
        u8 reserved00[0x50];
        s32 count;                                      // +0x50
        const SceneComponent* const* ppItems;           // +0x58
    };
    struct Owner {
        u8 reserved00[0x18];
        const gsys::ThreadObject* pThread;              // +0x18
    };

    u8 reserved000[0x1f0];
    const Table* pTable;                                // +0x1f0
    u8 reserved1f8[0x430 - 0x1f8];
    const Owner* pOwner;                                // +0x430
    u8 reserved438[0x490 - 0x438];
    u8 flags;                                           // +0x490

    /// The component as the type; null: none, or another thread owns them
    const void* Get(Index index, const void* pType) const;
};
static_assert(NN_OFFSETOF(SceneComponents::Table, ppItems) == 0x58);
static_assert(NN_OFFSETOF(SceneComponents, pTable) == 0x1f0);
static_assert(NN_OFFSETOF(SceneComponents, pOwner) == 0x430);
static_assert(NN_OFFSETOF(SceneComponents, flags) == 0x490);

extern const SceneComponents* const s_pSceneComponents;
extern const void* const pSceneComponentTypeVtable[];

}  // namespace game
