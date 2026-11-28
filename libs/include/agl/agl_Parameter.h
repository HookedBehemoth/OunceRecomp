#pragma once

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

struct ParameterTypeId {
    const void* pId = nullptr;
};
static_assert(sizeof(ParameterTypeId) == 0x08);

using ParameterCastFn = const ParameterNode* (*)(const void* pObject, const ParameterTypeId& type);

const ParameterNode* GetParentNode(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedStaticOffset(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedFovyScale(const ParameterNode* pNode, const ParameterTypeId& type, ParameterCastFn castFn);
const f32* GetInheritedMaxLevelDistScale(const ParameterNode* pNode, const ParameterTypeId& type,
                                         ParameterCastFn castFn);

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
constexpr u8 kKeyTableBased = 0xc5;
constexpr u8 kInt = 0xd1;
constexpr u8 kFloat = 0xd2;
}  // namespace BymlType

constexpr u16 kBymlBigEndianMagic = 0x5942;

class BymlDict {
public:
    static bool Find(const BymlIter& iter, const char* pKey, u32& outEntryWord, u32& outValue);
    static bool TryGetInt(const BymlIter& iter, s32* pOutValue, const char* pKey);
    static u32 GetFloatBitsOrOne(const BymlIter& iter, const char* pKey);
    static f32 GetFloatOrOne(const BymlIter& iter, const char* pKey);
};

}  // namespace agl::utl
