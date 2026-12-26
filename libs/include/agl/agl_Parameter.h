#pragma once

#include "engine/engine_Boundary.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"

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

/// A parameter class's type object: the game's guarded static whose address its run-time cast compares (an image
/// alias), and the table of virtual functions the game stores in it at its first use. Empty for a class whose static
/// is not named yet (CastParameterObject's cast to it is fatal).
struct ParameterTypeId {
    const void** ppType = nullptr;
    const void* const* pTypeVtable = nullptr;
};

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
/// set in this object, else it is the `$parent`'s). The engine's virtual table at +0x0, the parent link at
/// +0x10. The parameter classes' root has no table of its own in the image (each class inlines its test in
/// its run-time cast): the class names the tables of the classes libs casts to
struct GUEST_CLASS(vt_game_banc_param, vt_param_bake_light, vt_param_light_exposure, vt_param_scene_lights, vt_param_water_surface,
                   vt_param_height_map, vt_param_foliage_stage, vt_param_render_size, vt_param_base_resolution,
                   vt_param_resolution_modes, vt_param_resolution_set, vt_param_resolution_level, vt_param_lod) ParameterObjHeader {
    /// The object as the class of the type object (a guarded static of the game's, only its table of virtual functions:
    /// the cast compares its address), that class or one derived from it, else null (+0x0)
    GUEST_VIRTUAL(0x0) const void* Cast(const void* pType) const;
    /// The class's name (+0x60)
    GUEST_VIRTUAL(0x60) const char* GetTypeName() const;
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

/// An angle as the files have it, in degrees; as a number it is in radians, as every other angle in libs
class Degree {
public:
    Degree() = default;
    explicit constexpr Degree(f32 degrees) : m_Degrees(degrees) {}
    /// (the game's factor, the float above pi / 180)
    constexpr operator f32() const { return m_Degrees * 0.017453294f; }
    constexpr f32 GetDegrees() const { return m_Degrees; }

private:
    f32 m_Degrees = 0.0f;
};
static_assert(sizeof(Degree) == 4);

/// An angle in degrees, as the files have it, and in radians, as the game reads it
class Angle {
public:
    f32 GetRadians() const { return m_Radians; }

private:
    f32 m_Degrees = 0.0f;
    f32 m_Radians = 0.0f;
};
static_assert(sizeof(Angle) == 8);

/// Three angles in degrees, as the files have them, and in radians, as the game reads them
class Degree3 {
public:
    const nn::util::Float3& GetRadians() const { return m_Radians; }

private:
    nn::util::Float3 m_Degrees{};
    nn::util::Float3 m_Radians{};
};
static_assert(sizeof(Degree3) == 0x18);

struct ParamInt2 {
    s32 x = 0, y = 0;
};
struct ParamInt3 {
    s32 x = 0, y = 0, z = 0;
};

/// A list of values: its own after the `$parent` list's. (its classes are not known: nothing checks the slot)
struct GUEST_CLASS() ParamValues {
    /// Its own value (the first one for an index past the end) (+0x78)
    GUEST_VIRTUAL(0x78) const void* GetOwnElement(s32 index) const;

    const void* pVtable = nullptr;         // +0x00
    u8 reserved08[8] = {};
    const ParamValues* pParent = nullptr;  // +0x10
    const void* pElements = nullptr;       // +0x18
    u8 reserved20[4] = {};
    s32 ownCount = 0;                      // +0x24

    s32 GetCount() const { return ownCount + (pParent != nullptr ? pParent->GetCount() : 0); }
    const void* GetElement(s32 index) const {
        const s32 first = pParent != nullptr ? pParent->GetCount() : 0;
        return index < first ? pParent->GetElement(index) : GetOwnElement(index - first);
    }
};
static_assert(NN_OFFSETOF(ParamValues, pParent) == 0x10);
static_assert(NN_OFFSETOF(ParamValues, ownCount) == 0x24);
static_assert(sizeof(ParamValues) == 0x28);

template <typename T>
struct ParamValueList : ParamValues {
    const T& At(s32 index) const { return *static_cast<const T*>(GetElement(index)); }
};

/// Values by the hash of their name: a tree, then the `$parent` map's
template <typename T>
struct ParamMap {
    struct Node {
        const Node* pLess = nullptr;      // +0x00
        const Node* pGreater = nullptr;   // +0x08
        u8 reserved10[8] = {};
        u64 hash = 0;                     // +0x18
        u8 reserved20[8] = {};
        T value{};                        // +0x28
    };

    u8 reserved00[8] = {};
    const Node* pRoot = nullptr;          // +0x08
    u8 reserved10[0x20] = {};
    const ParamMap* pNext = nullptr;      // +0x30

    /// The value of the name with the hash; null without one
    const T* Find(u64 hash) const {
        for (const ParamMap* pMap = this; pMap != nullptr; pMap = pMap->pNext) {
            const Node* pNode = pMap->pRoot;
            while (pNode != nullptr) {
                if (pNode->hash == hash) return &pNode->value;
                pNode = hash < pNode->hash ? pNode->pLess : pNode->pGreater;
            }
        }
        return nullptr;
    }
};
static_assert(sizeof(ParamMap<const char*>) == 0x38);

/// A number for each value of an enum, each inherited by itself
template <u32 CountValue>
struct ParamEnumTable {
    static constexpr u32 Count = CountValue;

    struct Entry {
        s32 value = 0;
        u8 isSet = 0;   // bit 0: the table's own, else the parent's counts
    };

    const void* pVtable = nullptr;             // +0x000
    Entry entries[Count];                      // +0x008
    u64 reservedEnd = 0;
    const ParamEnumTable* pParent = nullptr;

    /// (an index past the end reads the first entry)
    const Entry& GetEntry(u32 index) const { return entries[index < Count ? index : 0]; }
    s32 Get(u32 index) const {
        const ParamEnumTable* pTable = this;
        while ((pTable->GetEntry(index).isSet & 1) == 0 && pTable->pParent != nullptr) pTable = pTable->pParent;
        return pTable->GetEntry(index).value;
    }
};
static_assert(sizeof(ParamEnumTable<0x82>) == 0x428);

/// A list of parameter objects: its own after the `$parent` list's
template <typename T>
struct ParamObjGroup {
    u8 reserved00[8] = {};
    s32 count = 0;                          // +0x08: its own
    u8 pad0c[4] = {};
    const T* const* ppObjs = nullptr;       // +0x10
    const ParamObjGroup* pNext = nullptr;   // +0x18: the parent's
    u8 reserved20[8] = {};

    s32 GetCount() const { return count + (pNext != nullptr ? pNext->GetCount() : 0); }
    const T& At(s32 index) const {
        const s32 first = pNext != nullptr ? pNext->GetCount() : 0;
        return index < first ? pNext->At(index) : *ppObjs[index - first];
    }
};
static_assert(sizeof(ParamObjGroup<u8>) == 0x28);

/// A parameter object for each value of an enum: a table's own, or the `$parent` table's
template <typename T>
struct ParamObjTable {
    struct Entry {
        const T* pObj = nullptr;
        u8 isSet = 0;   // bit 0: the table's own
    };

    const void* pVtable = nullptr;          // +0x00
    u32 count = 0;                          // +0x08
    const Entry* pEntries = nullptr;        // +0x10
    u8 reserved18[8] = {};
    const ParamObjTable* pParent = nullptr; // +0x20
    u8 reserved28[8] = {};

    /// The object of the value (one that no table sets: the last table's; an index past the end reads the first entry)
    const T* Get(s32 index) const {
        const ParamObjTable* pTable = this;
        for (;;) {
            const Entry& entry = pTable->pEntries[static_cast<u32>(index) < pTable->count ? index : 0];
            if ((entry.isSet & 1) != 0 || pTable->pParent == nullptr) return entry.pObj;
            pTable = pTable->pParent;
        }
    }
};
static_assert(sizeof(ParamObjTable<u8>) == 0x30);

struct BymlIter {
    /// The file's root; an empty iterator without a file
    static BymlIter GetRoot(const u8* pFile);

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
    /// The value as a container (another value's: no container's iterator); without the key an empty iterator and false
    static bool TryGetIter(const BymlIter& iter, BymlIter* pOut, const char* pKey);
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
    /// An element as a container, likewise; without the element an empty iterator and false
    static bool TryGetIter(const BymlIter& iter, BymlIter* pOut, u32 index);
    static bool TryGetFloat(const BymlIter& iter, f32* pOut, u32 index);

private:
    /// An element's type and its word
    static bool TryGetValue(const BymlIter& iter, u8* pType, u32* pValue, u32 index);
};

}  // namespace agl::utl
