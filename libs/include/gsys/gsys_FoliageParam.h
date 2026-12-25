// The foliage parameter resources (the game's reflected parameter objects) and the GPU records packed from them
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Foliage.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"
#include "settings/ResFlower.h"
#include "settings/ResForest.h"
#include "settings/ResForestTex.h"
#include "settings/ResModColor.h"
#include "settings/ResMoss.h"
#include "settings/ResShapeParamExtra.h"
#include "settings/ResShootBranch.h"
#include "settings/ResShootLeaf.h"
#include "settings/ResShootLeafUndergrowth.h"
#include "settings/ResStone.h"
#include "settings/ResTexArray.h"
#include "settings/ResTexName.h"
#include "settings/ResTurf.h"
#include "settings/ResTurfTex.h"

namespace gsys {

struct FoliagePoint {
    f32 x = 0.0f;
    f32 y = 0.0f;
};

using game::foliage::ResModColor;
using game::foliage::ResShapeParamExtra;
using game::foliage::ResShootBranch;
using game::foliage::ResShootLeaf;
using game::foliage::ResShootLeafUndergrowth;
using game::foliage::ResFlower;
using game::foliage::ResForestTex;

using game::foliage::ResForest;
using game::foliage::ResStone;
using game::foliage::ResMoss;
using game::foliage::ResTurf;
using game::foliage::ResTurfTex;
using game::foliage::ResTexArray;
using game::foliage::ResTexName;

// ---- The GPU records. A u8 not said to be flags or an index is a 0..1 value times 255. ----

// UboShootBranchParam
struct FoliageShootBranchRecord {
    u16 nodeTree = 0;                 // +0x00
    u8 flags = 0;                     // +0x02: FoliageShootBranchFlag
    u8 rootSizeScale = 0;             // +0x03: of 4
    u8 sizeScale = 0;                 // +0x04: of 4
    u8 boneLengthScale = 0;           // +0x05: of 4
    u8 boneWidthScale = 0;            // +0x06: of 0.1
    u8 boneBendScale = 0;             // +0x07: from -1 to 1
    u8 boneWindScale = 0;             // +0x08: of 4
    u8 boneTexture = 0;               // +0x09: an index
    u8 boneThinningLen = 0;           // +0x0a: of 4
    u8 boneThinningRange = 0;         // +0x0b: of 4
    u16 shootLeaf = 0;                // +0x0c
    u8 boneThinningRate = 0;          // +0x0e
    u8 boneWidthLeafClamp = 0;        // +0x0f: of the width scale
    f32 boundingRadius = 0.0f;        // +0x10
    nn::util::Float3 boundingCenter;  // +0x14
    f32 boneTransRate = 0.0f;         // +0x20
    u8 reserved24[0xc] = {};
};
static_assert(NN_OFFSETOF(FoliageShootBranchRecord, shootLeaf) == 0x0c);
static_assert(NN_OFFSETOF(FoliageShootBranchRecord, boneTransRate) == 0x20);
static_assert(sizeof(FoliageShootBranchRecord) == 0x30);

// UboShootLeafParam (cShootLeaf_Param; the members' names in the reflection are the param file's, snake case)
struct FoliageShootLeafRecord {
    u16 nodeTree = 0;                 // +0x00
    u8 flags02 = 0;                   // +0x02: windType, isNotGrounded, isDekuTree2, ...
    u8 flags03 = 0;                   // +0x03
    u8 rootSizeScale = 0;             // +0x04: of 4
    u8 boneLengthScale = 0;           // +0x05
    u8 boneWidthScale = 0;            // +0x06: of 0.1
    u8 boneBendScale = 0;             // +0x07: from -1 to 1
    u8 boneWindScale = 0;             // +0x08: of 4
    u8 flags09 = 0;                   // +0x09
    u8 leafAgeRandRange = 0;          // +0x0a
    u8 flower = 0;                    // +0x0b: an index, 0xff for none
    u8 leafSizeScale = 0;             // +0x0c: of 2
    u8 leafWidth = 0;                 // +0x0d: of 2
    u8 leafDangleScale = 0;           // +0x0e: from -1 to 1
    u8 leafWindScale = 0;             // +0x0f: of 4
    u8 minGrowth = 0;                 // +0x10
    u8 maxWither = 0;                 // +0x11
    u8 boneThinningLen = 0;           // +0x12: of 4
    u8 boneThinningRange = 0;         // +0x13: of 4
    u8 boneThinningRate = 0;          // +0x14
    u8 boneWidthLeafClamp = 0;        // +0x15: of the width scale
    u8 boneLieScale = 0;              // +0x16: of 2
    u8 flowerScale = 0;               // +0x17: of 4
    u8 impostorShadowOfs = 0;         // +0x18
    u8 impostorWindDetail = 0;        // +0x19
    u8 grassCutEffectEmitRate = 0;    // +0x1a: the shaders' fallen_leaf_rate
    u8 defaultLeafNumFlower = 0;      // +0x1b: a default leaf's (ResShootLeafUndergrowth), as the next four (the shaders'
                                      // reflection calls the five _073, _080, _081, _082, _083)
    u8 defaultLeafNumBone = 0;        // +0x1c
    u8 defaultLeafNumLeaf = 0;        // +0x1d
    u8 defaultLeafScaleMin = 0;       // +0x1e: of 2
    u8 defaultLeafScaleMax = 0;       // +0x1f: of 2
    nn::util::Float3 leafRootOffset;  // +0x20
    f32 flowerWind = 0.0f;            // +0x2c
    f32 boundingRadius = 0.0f;        // +0x30
    nn::util::Float3 boundingCenter;  // +0x34
};
static_assert(NN_OFFSETOF(FoliageShootLeafRecord, leafRootOffset) == 0x20);
static_assert(NN_OFFSETOF(FoliageShootLeafRecord, boundingCenter) == 0x34);
static_assert(sizeof(FoliageShootLeafRecord) == 0x40);

struct FoliageModColorRecord {
    nn::util::Float3 color;           // +0x00: squared (linear)
    f32 alpha = 0.0f;                 // +0x0c: 0 when the colour is off
    f32 albExtractBias = 0.0f;        // +0x10
    f32 ageRange = 0.0f;              // +0x14
    f32 ageGradInverse = 0.0f;        // +0x18
};
static_assert(sizeof(FoliageModColorRecord) == 0x1c);

// The leaves' second record: what their drawing reads
struct FoliageShootLeafDrawRecord {
    u8 flags = 0;                     // +0x00
    u8 reserved01[3] = {};
    u8 boneTexture = 0;               // +0x04: an index
    u8 leafTexture = 0;               // +0x05: an index
    u8 leafFeature = 0;               // +0x06
    u8 leafDangleScale = 0;           // +0x07: from -1 to 1
    u8 reserved08[8] = {};
    nn::util::Float3 leafRootOffset;  // +0x10
    f32 boneTransRate = 0.0f;         // +0x1c
    FoliageModColorRecord leafModColor;      // +0x20
    FoliageModColorRecord leafWitherColor;   // +0x3c
    FoliageModColorRecord boneModColor;      // +0x58
    FoliageModColorRecord boneWitherColor;   // +0x74
};
static_assert(NN_OFFSETOF(FoliageShootLeafDrawRecord, leafModColor) == 0x20);
static_assert(NN_OFFSETOF(FoliageShootLeafDrawRecord, boneWitherColor) == 0x74);
static_assert(sizeof(FoliageShootLeafDrawRecord) == 0x90);

// A texture's record: the points' x from 0..1 to -1..1
struct FoliageTexRecord {
    nn::util::Float3 averageColor;    // +0x00: the texture's AverageColor ({1, 1, 1}: none)
    f32 reserved0c = 0.0f;            // +0x0c
    FoliagePoint poly2[4];            // +0x10: its Poly2, x from 0..1 to -1..1
    FoliagePoint poly1[3];            // +0x30: its Poly1, the same
    u8 reserved48[0x80 - 0x48] = {};
};
static_assert(NN_OFFSETOF(FoliageTexRecord, poly1) == 0x30);
static_assert(sizeof(FoliageTexRecord) == 0x80);

struct FoliageFlowerRecord {
    u32 texture = 0;                  // +0x00
    f32 width = 0.0f;                 // +0x04
    f32 height = 0.0f;                // +0x08
    s32 shapeType = 0;                // +0x0c
    f32 rootOffsetY = 0.0f;           // +0x10
    f32 rootOffsetX = 0.0f;           // +0x14
    u32 isWheatField = 0;             // +0x18
    u32 reserved1c = 0;
    FoliagePoint points[4];           // +0x20
};
static_assert(NN_OFFSETOF(FoliageFlowerRecord, points) == 0x20);
static_assert(sizeof(FoliageFlowerRecord) == 0x40);

struct FoliageTexSetRecord {
    u32 count = 0;                    // +0x00
    u32 textures = 0;                 // +0x04: a byte each
    u32 weights = 0;                  // +0x08: a byte each, the largest 255
    f32 weightSum = 0.0f;             // +0x0c: of the bytes
    nn::util::Float4 colors[4];       // +0x10
};
static_assert(NN_OFFSETOF(FoliageTexSetRecord, colors) == 0x10);
static_assert(sizeof(FoliageTexSetRecord) == 0x50);

// A stone's record (cStoneParam's member 0)
struct FoliageStoneRecord {
    u32 texture = 0;                  // +0x00: in the stone textures' table
    f32 vtxTransRange = 0.0f;         // +0x04
    u8 reserved08[8] = {};
    f32 heightRate = 0.0f;            // +0x10
    f32 heightRateRange = 0.0f;       // +0x14
    f32 widthRate = 0.0f;             // +0x18
    f32 widthRateRange = 0.0f;        // +0x1c
    f32 colorScale = 0.0f;            // +0x20
    f32 colorDiffPlus = 0.0f;         // +0x24
    f32 colorDiffMinus = 0.0f;        // +0x28
    f32 rghScale = 0.0f;              // +0x2c
    nn::util::Float3 colorAdjust;     // +0x30
    f32 metalness = 0.0f;             // +0x3c
};
static_assert(NN_OFFSETOF(FoliageStoneRecord, colorAdjust) == 0x30);
static_assert(sizeof(FoliageStoneRecord) == 0x40);

// A moss's record flags: the moss's flags at bits 0..2
enum class FoliageMossFlag : u32 {
    None = 0,
    DisableWind = 1u << 0,
    DisableGatherContact = 1u << 1,
    DisableDuplicate = 1u << 2,
};
NN_UTIL_ENUM_FLAGS(FoliageMossFlag)

// A moss's record (the moss block's member 0)
struct FoliageMossRecord {
    FoliageMossFlag flags = FoliageMossFlag::None;   // +0x00
    u32 count = 0;                    // +0x04: of its textures, at most 4
    u32 textures = 0;                 // +0x08: a byte each, in the moss textures' table
    u8 reserved0c[0x20 - 0xc] = {};
};
static_assert(sizeof(FoliageMossRecord) == 0x20);

// Packs a texture's record (index past the table: its first; no texture: the default, white)
GUEST_REPLACE(vegetation_tex_record_pack) void PackFoliageTexRecord(const FoliageTexTable& table, FoliageTexRecord* pOut, u32 index);

}  // namespace gsys
