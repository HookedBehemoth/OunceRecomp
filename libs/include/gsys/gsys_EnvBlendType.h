#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_EnvValues.h"
#include "settings/WmGlobalParam.h"

namespace gsys {

using game::wm::WmGlobalParam;

struct WmParamResource {
    u8 reserved000[0x150] = {};
    const void* pParam = nullptr;       // +0x150
};
static_assert(NN_OFFSETOF(WmParamResource, pParam) == 0x150);

/// The world manager's parameters ([g_84e8c7a8])
struct WmParamSet {
    /// The name hash of the global parameter
    static constexpr u32 Key_WmGlobalParam = 0x1a17bbc8;

    struct Item {
        u32 key = 0;
        u32 unk4 = 0;
        const WmParamResource* pResource = nullptr;   // +0x8
    };

    u8 reserved00[0x28] = {};
    const WmParamResource* pRoot = nullptr;           // +0x28
    u8 reserved30[0x10] = {};
    s32 itemCount = 0;                                // +0x40
    const Item* const* ppItems = nullptr;             // +0x48: by key

    static const WmParamSet* s_pInstance;

    const WmGlobalParam* FindGlobalParam() const;
    /// The set's, else a default one
    static const WmGlobalParam& GetGlobalParam();
};
static_assert(NN_OFFSETOF(WmParamSet, pRoot) == 0x28);
static_assert(NN_OFFSETOF(WmParamSet, itemCount) == 0x40);
static_assert(NN_OFFSETOF(WmParamSet, ppItems) == 0x48);

/// The global parameter when there is no set (the engine's static object)
const WmGlobalParam& GetStaticWmGlobalParam();
/// The default parameter object of a type (f_802d4280, not ported)
const void* FindDefaultParam(const char* const& typeName);

}  // namespace gsys
