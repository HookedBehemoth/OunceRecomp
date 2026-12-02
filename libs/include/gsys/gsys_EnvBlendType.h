#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_EnvValues.h"

namespace gsys {

/// The blend types by value index, inherited one by one
struct EnvBlendTypeArray {
    static constexpr u32 Count = 0x82;

    struct Entry {
        EnvBlendType type = EnvBlendType::Linear;
        u8 isSet = 0;        // bit 0: the array's own, else the parent's counts
    };

    const void* pVtable = nullptr;                  // +0x000
    Entry entries[Count];                           // +0x008
    u64 unk418 = 0;
    const EnvBlendTypeArray* pParent = nullptr;     // +0x420

    /// (an index past the end reads the first entry)
    const Entry& GetEntry(u32 index) const { return entries[index < Count ? index : 0]; }
    EnvBlendType Get(u32 index) const;
};
static_assert(sizeof(EnvBlendTypeArray::Entry) == 8);
static_assert(NN_OFFSETOF(EnvBlendTypeArray, pParent) == 0x420);

extern const agl::utl::ParameterTypeId WmGlobalParamTypeId;

/// game::wm::WmGlobalParam
struct WmGlobalParam : agl::utl::ParameterObjHeader {
    u8 reserved028[0x3c8] = {};
    EnvBlendTypeArray blendTypes;       // +0x3f0
    u8 reserved818[0xc6] = {};
    u8 ownBlendTypes = 0;               // +0x8de
};
static_assert(NN_OFFSETOF(WmGlobalParam, blendTypes) == 0x3f0);
static_assert(NN_OFFSETOF(WmGlobalParam, ownBlendTypes) == 0x8de);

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
};
static_assert(NN_OFFSETOF(WmParamSet, pRoot) == 0x28);
static_assert(NN_OFFSETOF(WmParamSet, itemCount) == 0x40);
static_assert(NN_OFFSETOF(WmParamSet, ppItems) == 0x48);

/// The default parameter object of a type (f_802d4280, not ported)
const void* FindDefaultParam(const char* const& typeName);

}  // namespace gsys
