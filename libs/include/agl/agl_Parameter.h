#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"

namespace agl::utl {

constexpr u8 kOwnParameterValue = 1u << 0;

struct ParameterNodeLink {
    const void* pObject = nullptr;
    u32 reserved08 = 0;
    u32 generation = 0;
};
static_assert(NN_OFFSETOF(ParameterNodeLink, pObject) == 0x00);
static_assert(NN_OFFSETOF(ParameterNodeLink, generation) == 0x0c);
static_assert(sizeof(ParameterNodeLink) == 0x10);

struct ParameterNode {
    u8 reserved00[0x10] = {};
    u64 hasParent = 0;
    const ParameterNodeLink* pParentLink = nullptr;
    u32 linkGeneration = 0;
    u8 reserved24[0x40 - 0x24] = {};
    f32 fovyScale = 0.0f;
    u8 reserved44[0x50 - 0x44] = {};
    f32 maxLevelDistScale = 0.0f;
    f32 staticOffset = 0.0f;
    u8 reserved58[2] = {};
    u8 ownStaticOffset = 0;
    u8 ownFovyScale = 0;
    u8 reserved5c = 0;
    u8 ownMaxLevelDistScale = 0;
    u8 reserved5e[2] = {};
};
static_assert(NN_OFFSETOF(ParameterNode, hasParent) == 0x10);
static_assert(NN_OFFSETOF(ParameterNode, pParentLink) == 0x18);
static_assert(NN_OFFSETOF(ParameterNode, linkGeneration) == 0x20);
static_assert(NN_OFFSETOF(ParameterNode, fovyScale) == 0x40);
static_assert(NN_OFFSETOF(ParameterNode, maxLevelDistScale) == 0x50);
static_assert(NN_OFFSETOF(ParameterNode, staticOffset) == 0x54);
static_assert(NN_OFFSETOF(ParameterNode, ownStaticOffset) == 0x5a);
static_assert(NN_OFFSETOF(ParameterNode, ownFovyScale) == 0x5b);
static_assert(NN_OFFSETOF(ParameterNode, ownMaxLevelDistScale) == 0x5d);
static_assert(sizeof(ParameterNode) == 0x60);

/// A parameter class's type object: the game's guarded static whose address its run-time cast compares (an image
/// alias), and the table of virtual functions the game stores in it at its first use. Empty for a class whose static
/// is not named yet (CastParameterObject's cast to it is fatal).
struct ParameterTypeId {
    const void** ppType = nullptr;
    const void* const* pTypeVtable = nullptr;
};

using ParameterCastFn = const ParameterNode* (*)(const void* pObject, const ParameterTypeId& type);

const ParameterNode* GetParentNode(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedStaticOffset(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedFovyScale(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedMaxLevelDistScale(const ParameterNode* pNode, const ParameterTypeId& type,
                                         ParameterCastFn castFn);

/// A value that is a curve
struct ParameterCurve {
    const void* pVtable = nullptr;    // +0x00
    u32 type = 0;                     // +0x08
    f32 range = 0.0f;                 // +0x0c
    u8 valueCount = 0;                // +0x10
    u8 reserved11[7] = {};
    const f32* pValues = nullptr;     // +0x18
};
static_assert(sizeof(ParameterCurve) == 0x20);

/// The header of a reflected parameter object: every value has an own byte (bit 0, kOwnParameterValue: the value is
/// set in this object, else it is the `$parent`'s). The engine's virtual table at +0x0, the parent link at +0x10 (as
/// ParameterNode's). The parameter classes' root has no table of its own in the image (each class inlines its test in
/// its run-time cast): the class names the tables of the classes libs casts to
struct GUEST_CLASS(vt_game_banc_param, vt_param_bake_light, vt_param_light_exposure, vt_param_scene_lights, vt_param_water_surface,
                   vt_param_height_map, vt_param_foliage_stage, vt_param_render_size, vt_param_base_resolution,
                   vt_param_resolution_modes, vt_param_resolution_set, vt_param_resolution_level, vt_param_lod) ParameterObjHeader {
    /// The object as the class of the type object (a guarded static of the game's, only its table of virtual functions:
    /// the cast compares its address), that class or one derived from it, else null (+0x0)
    GUEST_VIRTUAL(0x0) const void* Cast(const void* pType) const;
    /// A parameter object of the game's (a link's, a resource's)
    static const ParameterObjHeader& Of(const void* pObject) { return *static_cast<const ParameterObjHeader*>(pObject); }

    const void* pVtable = nullptr;                   // +0x00
    u8 reserved08[8] = {};                           // +0x08
    u64 hasParent = 0;                               // +0x10
    const ParameterNodeLink* pParentLink = nullptr;  // +0x18
    u32 linkGeneration = 0;                          // +0x20
    u8 pad24[4] = {};                                // +0x24
};
static_assert(NN_OFFSETOF(ParameterObjHeader, hasParent) == 0x10);
static_assert(NN_OFFSETOF(ParameterObjHeader, pParentLink) == 0x18);
static_assert(NN_OFFSETOF(ParameterObjHeader, linkGeneration) == 0x20);
static_assert(sizeof(ParameterObjHeader) == 0x28);

/// The object's virtual cast (its vtable +0x0, called with a type id): the object as that type, null when it is not
/// one. The engine's.
const void* CastParameterObject(const void* pObject, const ParameterTypeId& type);

/// The `$parent` of a parameter object: present when the object has a link whose generation is the object's and whose
/// object casts to the type.
template <typename T>
const T* GetParentObject(const T* pObj, const ParameterTypeId& type) {
    if (pObj->hasParent == 0) return nullptr;
    const ParameterNodeLink* pLink = pObj->pParentLink;
    if (!pLink) return nullptr;
    if (pLink->generation != pObj->linkGeneration) return nullptr;
    if (!pLink->pObject) return nullptr;
    const auto* pParent = static_cast<const T*>(pLink->pObject);
    if (pParent->pVtable != nullptr && pParent->pVtable == pObj->pVtable) return pParent;   // (of the same type: its cast gives it)
    return static_cast<const T*>(CastParameterObject(pLink->pObject, type));
}

/// The object of the `$parent` chain that holds a value: the first whose own byte is set, else the last.
template <typename T>
const T* FindParameterOwner(const T* pObj, u8 T::*pOwn, const ParameterTypeId& type) {
    while (!(pObj->*pOwn & kOwnParameterValue)) {
        const T* pParent = GetParentObject(pObj, type);
        if (!pParent) break;
        pObj = pParent;
    }
    return pObj;
}

/// An inherited value: the value of the object of the chain that holds it.
template <typename T, typename V>
const V& GetInheritedValue(const T* pObj, V T::*pValue, u8 T::*pOwn, const ParameterTypeId& type) {
    return FindParameterOwner(pObj, pOwn, type)->*pValue;
}

struct BymlIter {
    const u8* pFile = nullptr;
    u32 nodeOffset = 0;
    u8 type = 0;
    u8 reserved0d[3] = {};
};
static_assert(NN_OFFSETOF(BymlIter, pFile) == 0x00);
static_assert(NN_OFFSETOF(BymlIter, nodeOffset) == 0x08);
static_assert(NN_OFFSETOF(BymlIter, type) == 0x0c);
static_assert(sizeof(BymlIter) == 0x10);

namespace BymlType {
constexpr u8 kDict = 0xc1;
constexpr u8 kDictAlt = 0xc4;
constexpr u8 kHashFirst = 0x20;          // 0x20..0x2f, and 0x30..0x3f with an order; the low bits: the key's words - 1
constexpr u8 kHashMask = 0xe0;
constexpr u8 kOrderedHash = 0x30;
constexpr u8 kArray = 0xc0;
constexpr u8 kArrayAlt = 0xc8;
constexpr u8 kKeyTableBased = 0xc5;
constexpr u8 kString = 0xa0;
constexpr u8 kBool = 0xd0;
constexpr u8 kInt = 0xd1;
constexpr u8 kFloat = 0xd2;
}  // namespace BymlType

constexpr u16 kBymlBigEndianMagic = 0x5942;

class BymlDict {
public:
    static bool Find(const BymlIter& iter, const char* pKey, u32& outEntryWord, u32& outValue);
    static bool TryGetInt(const BymlIter& iter, s32* pOutValue, const char* pKey);
    static bool TryGetFloat(const BymlIter& iter, f32* pOutValue, const char* pKey);
    static bool TryGetBool(const BymlIter& iter, bool* pOutValue, const char* pKey);
    static u32 GetFloatBitsOrOne(const BymlIter& iter, const char* pKey);
    static f32 GetFloatOrOne(const BymlIter& iter, const char* pKey);
};

class BymlArray {
public:
    /// 0 for what is not an array
    static u32 GetCount(const BymlIter& iter);
    /// Of dictionaries and hash arrays, too
    static u32 GetElementCount(const BymlIter& iter);
    /// An element's text; "" for what is none. Of arrays, dictionaries and hash arrays (in their order).
    static const char* GetString(const BymlIter& iter, u32 index);
};

}  // namespace agl::utl
