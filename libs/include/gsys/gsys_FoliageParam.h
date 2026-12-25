// The foliage parameter resources (the game's reflected parameter objects) and the GPU records packed from them
#pragma once

#include "agl/agl_Parameter.h"
#include "gsys/gsys_Foliage.h"
#include "nn/util/util_EnumFlags.h"
#include "nn/util/util_MathTypes.h"

namespace gsys {

// A reflected array: its own elements after the `$parent` array's
// (its classes are not known: nothing checks the slot)
struct GUEST_CLASS() FoliageParamArray {
    /// Its own element (the first one for an index past the end) (+0x78)
    GUEST_VIRTUAL(0x78) const void* GetOwnElement(s32 index) const;

    const void* pVtable = nullptr;               // +0x00
    u8 reserved08[8] = {};
    const FoliageParamArray* pParent = nullptr;  // +0x10
    const void* pElements = nullptr;             // +0x18
    u8 reserved20[4] = {};
    s32 ownCount = 0;                            // +0x24

    s32 GetCount() const { return ownCount + (pParent != nullptr ? pParent->GetCount() : 0); }
    const void* GetElement(s32 index) const;
};
static_assert(NN_OFFSETOF(FoliageParamArray, pParent) == 0x10);
static_assert(NN_OFFSETOF(FoliageParamArray, ownCount) == 0x24);
static_assert(sizeof(FoliageParamArray) == 0x28);

struct FoliageNameArray : FoliageParamArray {
    const char* At(s32 index) const { return *static_cast<const char* const*>(GetElement(index)); }
};

struct FoliagePoint {
    f32 x = 0.0f;
    f32 y = 0.0f;
};

struct FoliagePointArray : FoliageParamArray {
    const FoliagePoint& At(s32 index) const { return *static_cast<const FoliagePoint*>(GetElement(index)); }
};

// The foliage parameter classes' common head: the parameter object's header, then bytes these functions do not read
struct FoliageParamObj : agl::utl::ParameterObjHeader {
    u8 reserved28[0x38 - 0x28] = {};
};
static_assert(sizeof(FoliageParamObj) == 0x38);

// A modulation colour (game::foliage::ResModColor)
struct FoliageResModColor : agl::utl::InheritedParameterObj<FoliageResModColor, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    f32 ageGrad = 0.0f;                           // +0x38: AgeGrad
    f32 ageRange = 0.0f;                          // +0x3c: AgeRange
    f32 albExtractBias = 0.0f;                    // +0x40: AlbExtractBias
    nn::util::Float4 color;                       // +0x44: Color
    u8 albExtractReverse = 0;                     // +0x54: AlbExtractReverse
    u8 ownColor = 0;                              // +0x55
    u8 ownAlbExtractBias = 0;                     // +0x56
    u8 ownAlbExtractReverse = 0;                  // +0x57
    u8 ownAgeRange = 0;                           // +0x58
    u8 ownAgeGrad = 0;                            // +0x59
};
static_assert(NN_OFFSETOF(FoliageResModColor, ageGrad) == 0x38);
static_assert(NN_OFFSETOF(FoliageResModColor, albExtractBias) == 0x40);
static_assert(NN_OFFSETOF(FoliageResModColor, ownAgeRange) == 0x58);
static_assert(NN_OFFSETOF(FoliageResModColor, ownAgeGrad) == 0x59);
/// FoliageResModColor's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResModColor::TypeId,
                                 agl::utl::Inherit<&FoliageResModColor::color, &FoliageResModColor::ownColor>,
                                 agl::utl::Inherit<&FoliageResModColor::albExtractBias,
                                                   &FoliageResModColor::ownAlbExtractBias>,
                                 agl::utl::Inherit<&FoliageResModColor::albExtractReverse,
                                                   &FoliageResModColor::ownAlbExtractReverse>,
                                 agl::utl::Inherit<&FoliageResModColor::ageRange, &FoliageResModColor::ownAgeRange>,
                                 agl::utl::Inherit<&FoliageResModColor::ageGrad, &FoliageResModColor::ownAgeGrad>>
InheritedValues(const FoliageResModColor*) { return {}; }

// The bounding sphere of a shape (a ShapeParamEx)
struct FoliageResShapeParamEx : agl::utl::InheritedParameterObj<FoliageResShapeParamEx, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    nn::util::Float3 boundingSphereCenter;        // +0x38: BoundingSphereCenter
    f32 boundingSphereRadius = 0.0f;              // +0x44: BoundingSphereRadius
    u8 ownBoundingSphereRadius = 0;               // +0x48
    u8 ownBoundingSphereCenter = 0;               // +0x49
};
static_assert(NN_OFFSETOF(FoliageResShapeParamEx, boundingSphereCenter) == 0x38);
static_assert(NN_OFFSETOF(FoliageResShapeParamEx, ownBoundingSphereRadius) == 0x48);
static_assert(NN_OFFSETOF(FoliageResShapeParamEx, ownBoundingSphereCenter) == 0x49);
/// FoliageResShapeParamEx's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResShapeParamEx::TypeId,
                                 agl::utl::Inherit<&FoliageResShapeParamEx::boundingSphereRadius,
                                                   &FoliageResShapeParamEx::ownBoundingSphereRadius>,
                                 agl::utl::Inherit<&FoliageResShapeParamEx::boundingSphereCenter,
                                                   &FoliageResShapeParamEx::ownBoundingSphereCenter>>
InheritedValues(const FoliageResShapeParamEx*) { return {}; }

// A low tree's branches (game::foliage::ResShootBranch)
struct FoliageResShootBranch : agl::utl::InheritedParameterObj<FoliageResShootBranch, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const char* boneTexName = nullptr;            // +0x38: BoneTexName
    const char* resNodeTree = nullptr;            // +0x40: ResNodeTree
    u8 reserved48[0x50 - 0x48] = {};
    FoliageNameArray shootLeafList;               // +0x50: ShootLeafList
    f32 boneBendScale = 0.0f;                     // +0x78: BoneBendScale
    f32 boneLengthScale = 0.0f;                   // +0x7c: BoneLengthScale
    f32 boneThinningLen = 0.0f;                   // +0x80: BoneThinningLen
    f32 boneThinningRange = 0.0f;                 // +0x84: BoneThinningRange
    f32 boneThinningRate = 0.0f;                  // +0x88: BoneThinningRate
    f32 boneTransRate = 0.0f;                     // +0x8c: BoneTransRate
    f32 boneWidthLeafClamp = 0.0f;                // +0x90: BoneWidthLeafClamp
    f32 boneWidthScale = 0.0f;                    // +0x94: BoneWidthScale
    f32 boneWindScale = 0.0f;                     // +0x98: BoneWindScale
    u8 reserved9c[0xa4 - 0x9c] = {};
    f32 rootSizeScale = 0.0f;                     // +0xa4: RootSizeScale
    f32 sizeScale = 0.0f;                         // +0xa8: SizeScale
    u8 disableDepthShadow = 0;                    // +0xac: DisableDepthShadow
    u8 reservedad[0xae - 0xad] = {};
    u8 disableTrunkExtend = 0;                    // +0xae: DisableTrunkExtend
    u8 enableGrassCut = 0;                        // +0xaf: EnableGrassCut
    u8 enableImpostor = 0;                        // +0xb0: EnableImpostor
    u8 extendBounding = 0;                        // +0xb1: ExtendBounding
    u8 frost = 0;                                 // +0xb2: Frost
    u8 reservedb3[0xb4 - 0xb3] = {};
    u8 isDekuTree2 = 0;                           // +0xb4: IsDekuTree2
    u8 isNotGrounded = 0;                         // +0xb5: IsNotGrounded
    u8 shootLeafCorrectOrient = 0;                // +0xb6: ShootLeaf_CorrectOrient
    u8 ownEnableGrassCut = 0;                     // +0xb7
    u8 ownDisableDepthShadow = 0;                 // +0xb8
    u8 ownDisableTrunkExtend = 0;                 // +0xb9
    u8 ownIsNotGrounded = 0;                      // +0xba
    u8 reservedbb[0xbc - 0xbb] = {};
    u8 ownIsDekuTree2 = 0;                        // +0xbc
    u8 ownFrost = 0;                              // +0xbd
    u8 ownExtendBounding = 0;                     // +0xbe
    u8 ownResNodeTree = 0;                        // +0xbf
    u8 ownRootSizeScale = 0;                      // +0xc0
    u8 ownBoneTexName = 0;                        // +0xc1
    u8 ownBoneTransRate = 0;                      // +0xc2
    u8 ownSizeScale = 0;                          // +0xc3
    u8 ownBoneLengthScale = 0;                    // +0xc4
    u8 ownBoneWidthScale = 0;                     // +0xc5
    u8 ownBoneThinningRate = 0;                   // +0xc6
    u8 ownBoneThinningLen = 0;                    // +0xc7
    u8 ownBoneThinningRange = 0;                  // +0xc8
    u8 ownBoneWidthLeafClamp = 0;                 // +0xc9
    u8 ownBoneBendScale = 0;                      // +0xca
    u8 ownBoneWindScale = 0;                      // +0xcb
    u8 ownShootLeafList = 0;                      // +0xcc
    u8 ownShootLeafCorrectOrient = 0;             // +0xcd
    u8 ownEnableImpostor = 0;                     // +0xce
};
static_assert(NN_OFFSETOF(FoliageResShootBranch, boneTexName) == 0x38);
static_assert(NN_OFFSETOF(FoliageResShootBranch, resNodeTree) == 0x40);
static_assert(NN_OFFSETOF(FoliageResShootBranch, shootLeafList) == 0x50);
static_assert(NN_OFFSETOF(FoliageResShootBranch, boneBendScale) == 0x78);
static_assert(NN_OFFSETOF(FoliageResShootBranch, boneThinningLen) == 0x80);
static_assert(NN_OFFSETOF(FoliageResShootBranch, boneThinningRate) == 0x88);
static_assert(NN_OFFSETOF(FoliageResShootBranch, boneWidthLeafClamp) == 0x90);
static_assert(NN_OFFSETOF(FoliageResShootBranch, ownEnableImpostor) == 0xce);
/// FoliageResShootBranch's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResShootBranch::TypeId,
                                 agl::utl::Inherit<&FoliageResShootBranch::enableGrassCut,
                                                   &FoliageResShootBranch::ownEnableGrassCut>,
                                 agl::utl::Inherit<&FoliageResShootBranch::disableDepthShadow,
                                                   &FoliageResShootBranch::ownDisableDepthShadow>,
                                 agl::utl::Inherit<&FoliageResShootBranch::disableTrunkExtend,
                                                   &FoliageResShootBranch::ownDisableTrunkExtend>,
                                 agl::utl::Inherit<&FoliageResShootBranch::isNotGrounded,
                                                   &FoliageResShootBranch::ownIsNotGrounded>,
                                 agl::utl::Inherit<&FoliageResShootBranch::isDekuTree2,
                                                   &FoliageResShootBranch::ownIsDekuTree2>,
                                 agl::utl::Inherit<&FoliageResShootBranch::frost, &FoliageResShootBranch::ownFrost>,
                                 agl::utl::Inherit<&FoliageResShootBranch::extendBounding,
                                                   &FoliageResShootBranch::ownExtendBounding>,
                                 agl::utl::Inherit<&FoliageResShootBranch::resNodeTree,
                                                   &FoliageResShootBranch::ownResNodeTree>,
                                 agl::utl::Inherit<&FoliageResShootBranch::rootSizeScale,
                                                   &FoliageResShootBranch::ownRootSizeScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneTexName,
                                                   &FoliageResShootBranch::ownBoneTexName>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneTransRate,
                                                   &FoliageResShootBranch::ownBoneTransRate>,
                                 agl::utl::Inherit<&FoliageResShootBranch::sizeScale,
                                                   &FoliageResShootBranch::ownSizeScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneLengthScale,
                                                   &FoliageResShootBranch::ownBoneLengthScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneWidthScale,
                                                   &FoliageResShootBranch::ownBoneWidthScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneThinningRate,
                                                   &FoliageResShootBranch::ownBoneThinningRate>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneThinningLen,
                                                   &FoliageResShootBranch::ownBoneThinningLen>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneThinningRange,
                                                   &FoliageResShootBranch::ownBoneThinningRange>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneWidthLeafClamp,
                                                   &FoliageResShootBranch::ownBoneWidthLeafClamp>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneBendScale,
                                                   &FoliageResShootBranch::ownBoneBendScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::boneWindScale,
                                                   &FoliageResShootBranch::ownBoneWindScale>,
                                 agl::utl::Inherit<&FoliageResShootBranch::shootLeafList,
                                                   &FoliageResShootBranch::ownShootLeafList>,
                                 agl::utl::Inherit<&FoliageResShootBranch::shootLeafCorrectOrient,
                                                   &FoliageResShootBranch::ownShootLeafCorrectOrient>,
                                 agl::utl::Inherit<&FoliageResShootBranch::enableImpostor,
                                                   &FoliageResShootBranch::ownEnableImpostor>>
InheritedValues(const FoliageResShootBranch*) { return {}; }

// Leaves and grass blades (game::foliage::ResShootLeaf)
struct FoliageResShootLeaf : agl::utl::InheritedParameterObj<FoliageResShootLeaf, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const FoliageResModColor* boneModColor = nullptr; // +0x38: BoneModColor
    const char* boneTexName = nullptr;            // +0x40: BoneTexName
    const FoliageResModColor* boneWitherColor = nullptr; // +0x48: BoneWitherColor
    const char* flower = nullptr;                 // +0x50: Flower
    const FoliageResModColor* leafModColor = nullptr; // +0x58: LeafModColor
    const char* leafTexName = nullptr;            // +0x60: LeafTexName
    const FoliageResModColor* leafWitherColor = nullptr; // +0x68: LeafWitherColor
    const char* resNodeTree = nullptr;            // +0x70: ResNodeTree
    u8 reserved78[0x80 - 0x78] = {};
    f32 boneBendScale = 0.0f;                     // +0x80: BoneBendScale
    f32 boneLengthScale = 0.0f;                   // +0x84: BoneLengthScale
    f32 boneLieScale = 0.0f;                      // +0x88: BoneLieScale
    f32 boneThinningLen = 0.0f;                   // +0x8c: BoneThinningLen
    f32 boneThinningRange = 0.0f;                 // +0x90: BoneThinningRange
    f32 boneThinningRate = 0.0f;                  // +0x94: BoneThinningRate
    f32 boneTransRate = 0.0f;                     // +0x98: BoneTransRate
    f32 boneWidthLeafClamp = 0.0f;                // +0x9c: BoneWidthLeafClamp
    f32 boneWidthScale = 0.0f;                    // +0xa0: BoneWidthScale
    f32 boneWindScale = 0.0f;                     // +0xa4: BoneWindScale
    f32 flowerScale = 0.0f;                       // +0xa8: FlowerScale
    f32 flowerWind = 0.0f;                        // +0xac: FlowerWind
    f32 grassCutEffectEmitRate = 0.0f;            // +0xb0: GrassCutEffectEmitRate
    u8 reservedb4[0xb8 - 0xb4] = {};
    f32 impostorShadowOfs = 0.0f;                 // +0xb8: ImpostorShadowOfs
    u8 reservedbc[0xc0 - 0xbc] = {};
    f32 impostorWindDetail = 0.0f;                // +0xc0: ImpostorWindDetail
    f32 leafAgeRandRange = 0.0f;                  // +0xc4: LeafAgeRandRange
    f32 leafAspect = 0.0f;                        // +0xc8: LeafAspect
    f32 leafDangleScale = 0.0f;                   // +0xcc: LeafDangleScale
    f32 leafFeature = 0.0f;                       // +0xd0: LeafFeature
    nn::util::Float3 leafRootOfsV3;               // +0xd4: LeafRootOfsV3
    f32 leafSizeScale = 0.0f;                     // +0xe0: LeafSizeScale
    f32 leafWindScale = 0.0f;                     // +0xe4: LeafWindScale
    f32 maxWither = 0.0f;                         // +0xe8: MaxWither
    f32 minGrowth = 0.0f;                         // +0xec: MinGrowth
    f32 rootSizeScale = 0.0f;                     // +0xf0: RootSizeScale
    s32 soundType = 0;                            // +0xf4: SoundType
    u8 reservedf8[0x104 - 0xf8] = {};
    s32 windType = 0;                             // +0x104: WindType
    u8 boneModColorEnable = 0;                    // +0x108: BoneModColorEnable
    u8 boneWitherColorEnable = 0;                 // +0x109: BoneWitherColorEnable
    u8 disableDepthShadow = 0;                    // +0x10a: DisableDepthShadow
    u8 disableStalk = 0;                          // +0x10b: DisableStalk
    u8 enableGrassCut = 0;                        // +0x10c: EnableGrassCut
    u8 enableImpostor = 0;                        // +0x10d: EnableImpostor
    u8 reserved10e[0x10f - 0x10e] = {};
    u8 extendBounding = 0;                        // +0x10f: ExtendBounding
    u8 extendDrawDist = 0;                        // +0x110: ExtendDrawDist
    u8 extendShadow = 0;                          // +0x111: ExtendShadow
    u8 flipUpsideDown = 0;                        // +0x112: FlipUpsideDown
    u8 frost = 0;                                 // +0x113: Frost
    u8 grassCutBoost = 0;                         // +0x114: GrassCutBoost
    u8 ignoreCamera = 0;                          // +0x115: IgnoreCamera
    u8 ignoreVfocForShadow = 0;                   // +0x116: IgnoreVfocForShadow
    u8 impostorBend = 0;                          // +0x117: ImpostorBend
    u8 reserved118[0x119 - 0x118] = {};
    u8 isDekuTree = 0;                            // +0x119: IsDekuTree
    u8 isDekuTree2 = 0;                           // +0x11a: IsDekuTree2
    u8 isLeafBlade = 0;                           // +0x11b: IsLeafBlade
    u8 isNotGrounded = 0;                         // +0x11c: IsNotGrounded
    u8 isWheatField = 0;                          // +0x11d: IsWheatField
    u8 jabuJabu = 0;                              // +0x11e: JabuJabu
    u8 leafDangleNormalize = 0;                   // +0x11f: LeafDangleNormalize
    u8 leafModColorEnable = 0;                    // +0x120: LeafModColorEnable
    u8 leafWaterPlane = 0;                        // +0x121: LeafWaterPlane
    u8 leafWitherColorEnable = 0;                 // +0x122: LeafWitherColorEnable
    u8 maybeUnderwater = 0;                       // +0x123: MaybeUnderwater
    u8 noDrop = 0;                                // +0x124: NoDrop
    u8 onWall = 0;                                // +0x125: OnWall
    u8 ownEnableGrassCut = 0;                     // +0x126
    u8 ownGrassCutEffectEmitRate = 0;             // +0x127
    u8 ownGrassCutBoost = 0;                      // +0x128
    u8 ownNoDrop = 0;                             // +0x129
    u8 ownOnWall = 0;                             // +0x12a
    u8 ownIsNotGrounded = 0;                      // +0x12b
    u8 ownIsDekuTree = 0;                         // +0x12c
    u8 ownIsDekuTree2 = 0;                        // +0x12d
    u8 ownIsWheatField = 0;                       // +0x12e
    u8 ownMaybeUnderwater = 0;                    // +0x12f
    u8 ownFrost = 0;                              // +0x130
    u8 ownIgnoreCamera = 0;                       // +0x131
    u8 ownDisableDepthShadow = 0;                 // +0x132
    u8 ownDisableStalk = 0;                       // +0x133
    u8 ownResNodeTree = 0;                        // +0x134
    u8 ownWindType = 0;                           // +0x135
    u8 ownRootSizeScale = 0;                      // +0x136
    u8 ownBoneTexName = 0;                        // +0x137
    u8 ownBoneTransRate = 0;                      // +0x138
    u8 ownBoneLengthScale = 0;                    // +0x139
    u8 ownBoneWidthScale = 0;                     // +0x13a
    u8 ownBoneThinningRate = 0;                   // +0x13b
    u8 ownBoneThinningLen = 0;                    // +0x13c
    u8 ownBoneThinningRange = 0;                  // +0x13d
    u8 ownBoneWidthLeafClamp = 0;                 // +0x13e
    u8 ownBoneBendScale = 0;                      // +0x13f
    u8 ownBoneWindScale = 0;                      // +0x140
    u8 ownBoneLieScale = 0;                       // +0x141
    u8 ownLeafTexName = 0;                        // +0x142
    u8 ownIsLeafBlade = 0;                        // +0x143
    u8 ownLeafSizeScale = 0;                      // +0x144
    u8 ownLeafAspect = 0;                         // +0x145
    u8 ownLeafRootOfsV3 = 0;                      // +0x146
    u8 ownLeafFeature = 0;                        // +0x147
    u8 ownLeafDangleScale = 0;                    // +0x148
    u8 ownLeafWindScale = 0;                      // +0x149
    u8 ownLeafDangleNormalize = 0;                // +0x14a
    u8 ownLeafWaterPlane = 0;                     // +0x14b
    u8 ownFlower = 0;                             // +0x14c
    u8 ownFlowerScale = 0;                        // +0x14d
    u8 ownFlowerWind = 0;                         // +0x14e
    u8 ownMinGrowth = 0;                          // +0x14f
    u8 ownMaxWither = 0;                          // +0x150
    u8 ownBoneModColorEnable = 0;                 // +0x151
    u8 ownBoneModColor = 0;                       // +0x152
    u8 ownBoneWitherColorEnable = 0;              // +0x153
    u8 ownBoneWitherColor = 0;                    // +0x154
    u8 ownLeafAgeRandRange = 0;                   // +0x155
    u8 ownLeafModColorEnable = 0;                 // +0x156
    u8 ownLeafModColor = 0;                       // +0x157
    u8 ownLeafWitherColorEnable = 0;              // +0x158
    u8 ownLeafWitherColor = 0;                    // +0x159
    u8 ownEnableImpostor = 0;                     // +0x15a
    u8 reserved15b[0x15f - 0x15b] = {};
    u8 ownFlipUpsideDown = 0;                     // +0x15f
    u8 ownImpostorShadowOfs = 0;                  // +0x160
    u8 ownImpostorBend = 0;                       // +0x161
    u8 ownImpostorWindDetail = 0;                 // +0x162
    u8 ownSoundType = 0;                          // +0x163
    u8 reserved164[0x166 - 0x164] = {};
    u8 ownExtendDrawDist = 0;                     // +0x166
    u8 ownExtendShadow = 0;                       // +0x167
    u8 ownIgnoreVfocForShadow = 0;                // +0x168
    u8 ownExtendBounding = 0;                     // +0x169
    u8 ownJabuJabu = 0;                           // +0x16a
};
static_assert(NN_OFFSETOF(FoliageResShootLeaf, boneModColor) == 0x38);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, boneTexName) == 0x40);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, boneWitherColor) == 0x48);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, flower) == 0x50);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, leafModColor) == 0x58);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, leafTexName) == 0x60);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, leafWitherColor) == 0x68);
static_assert(NN_OFFSETOF(FoliageResShootLeaf, ownJabuJabu) == 0x16a);
/// FoliageResShootLeaf's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResShootLeaf::TypeId,
                                 agl::utl::Inherit<&FoliageResShootLeaf::enableGrassCut,
                                                   &FoliageResShootLeaf::ownEnableGrassCut>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::grassCutEffectEmitRate,
                                                   &FoliageResShootLeaf::ownGrassCutEffectEmitRate>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::grassCutBoost,
                                                   &FoliageResShootLeaf::ownGrassCutBoost>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::noDrop, &FoliageResShootLeaf::ownNoDrop>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::onWall, &FoliageResShootLeaf::ownOnWall>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::isNotGrounded,
                                                   &FoliageResShootLeaf::ownIsNotGrounded>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::isDekuTree,
                                                   &FoliageResShootLeaf::ownIsDekuTree>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::isDekuTree2,
                                                   &FoliageResShootLeaf::ownIsDekuTree2>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::isWheatField,
                                                   &FoliageResShootLeaf::ownIsWheatField>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::maybeUnderwater,
                                                   &FoliageResShootLeaf::ownMaybeUnderwater>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::frost, &FoliageResShootLeaf::ownFrost>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::ignoreCamera,
                                                   &FoliageResShootLeaf::ownIgnoreCamera>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::disableDepthShadow,
                                                   &FoliageResShootLeaf::ownDisableDepthShadow>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::disableStalk,
                                                   &FoliageResShootLeaf::ownDisableStalk>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::resNodeTree,
                                                   &FoliageResShootLeaf::ownResNodeTree>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::windType, &FoliageResShootLeaf::ownWindType>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::rootSizeScale,
                                                   &FoliageResShootLeaf::ownRootSizeScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneTexName,
                                                   &FoliageResShootLeaf::ownBoneTexName>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneTransRate,
                                                   &FoliageResShootLeaf::ownBoneTransRate>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneLengthScale,
                                                   &FoliageResShootLeaf::ownBoneLengthScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneWidthScale,
                                                   &FoliageResShootLeaf::ownBoneWidthScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneThinningRate,
                                                   &FoliageResShootLeaf::ownBoneThinningRate>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneThinningLen,
                                                   &FoliageResShootLeaf::ownBoneThinningLen>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneThinningRange,
                                                   &FoliageResShootLeaf::ownBoneThinningRange>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneWidthLeafClamp,
                                                   &FoliageResShootLeaf::ownBoneWidthLeafClamp>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneBendScale,
                                                   &FoliageResShootLeaf::ownBoneBendScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneWindScale,
                                                   &FoliageResShootLeaf::ownBoneWindScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneLieScale,
                                                   &FoliageResShootLeaf::ownBoneLieScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafTexName,
                                                   &FoliageResShootLeaf::ownLeafTexName>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::isLeafBlade,
                                                   &FoliageResShootLeaf::ownIsLeafBlade>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafSizeScale,
                                                   &FoliageResShootLeaf::ownLeafSizeScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafAspect,
                                                   &FoliageResShootLeaf::ownLeafAspect>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafRootOfsV3,
                                                   &FoliageResShootLeaf::ownLeafRootOfsV3>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafFeature,
                                                   &FoliageResShootLeaf::ownLeafFeature>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafDangleScale,
                                                   &FoliageResShootLeaf::ownLeafDangleScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafWindScale,
                                                   &FoliageResShootLeaf::ownLeafWindScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafDangleNormalize,
                                                   &FoliageResShootLeaf::ownLeafDangleNormalize>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafWaterPlane,
                                                   &FoliageResShootLeaf::ownLeafWaterPlane>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::flower, &FoliageResShootLeaf::ownFlower>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::flowerScale,
                                                   &FoliageResShootLeaf::ownFlowerScale>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::flowerWind,
                                                   &FoliageResShootLeaf::ownFlowerWind>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::minGrowth, &FoliageResShootLeaf::ownMinGrowth>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::maxWither, &FoliageResShootLeaf::ownMaxWither>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneModColorEnable,
                                                   &FoliageResShootLeaf::ownBoneModColorEnable>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneModColor,
                                                   &FoliageResShootLeaf::ownBoneModColor>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneWitherColorEnable,
                                                   &FoliageResShootLeaf::ownBoneWitherColorEnable>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::boneWitherColor,
                                                   &FoliageResShootLeaf::ownBoneWitherColor>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafAgeRandRange,
                                                   &FoliageResShootLeaf::ownLeafAgeRandRange>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafModColorEnable,
                                                   &FoliageResShootLeaf::ownLeafModColorEnable>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafModColor,
                                                   &FoliageResShootLeaf::ownLeafModColor>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafWitherColorEnable,
                                                   &FoliageResShootLeaf::ownLeafWitherColorEnable>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::leafWitherColor,
                                                   &FoliageResShootLeaf::ownLeafWitherColor>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::enableImpostor,
                                                   &FoliageResShootLeaf::ownEnableImpostor>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::flipUpsideDown,
                                                   &FoliageResShootLeaf::ownFlipUpsideDown>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::impostorShadowOfs,
                                                   &FoliageResShootLeaf::ownImpostorShadowOfs>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::impostorBend,
                                                   &FoliageResShootLeaf::ownImpostorBend>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::impostorWindDetail,
                                                   &FoliageResShootLeaf::ownImpostorWindDetail>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::soundType, &FoliageResShootLeaf::ownSoundType>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::extendDrawDist,
                                                   &FoliageResShootLeaf::ownExtendDrawDist>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::extendShadow,
                                                   &FoliageResShootLeaf::ownExtendShadow>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::ignoreVfocForShadow,
                                                   &FoliageResShootLeaf::ownIgnoreVfocForShadow>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::extendBounding,
                                                   &FoliageResShootLeaf::ownExtendBounding>,
                                 agl::utl::Inherit<&FoliageResShootLeaf::jabuJabu, &FoliageResShootLeaf::ownJabuJabu>>
InheritedValues(const FoliageResShootLeaf*) { return {}; }

// A grown leaf of a default kind (game::foliage::ResDefault4Leaf and ResDefault8Leaf)
struct FoliageResDefaultLeaf : agl::utl::InheritedParameterObj<FoliageResDefaultLeaf, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const char* shootLeafName = nullptr;   // +0x38
    s32 numBone = 0;                         // +0x40: to 4, as the next two
    s32 numFlower = 0;
    s32 numLeaf = 0;
    f32 scaleMax = 0.0f;                      // +0x4c: of 2
    f32 scaleMin = 0.0f;                      // +0x50: of 2
    u8 ownShootLeafName = 0;               // +0x54
    u8 ownScaleMin = 0;
    u8 ownScaleMax = 0;
    u8 ownNumBone = 0;                       // +0x57
    u8 ownNumLeaf = 0;
    u8 ownNumFlower = 0;
};
static_assert(NN_OFFSETOF(FoliageResDefaultLeaf, scaleMin) == 0x50);
static_assert(NN_OFFSETOF(FoliageResDefaultLeaf, ownNumFlower) == 0x59);
/// FoliageResDefaultLeaf's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResDefaultLeaf::TypeId,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::shootLeafName,
                                                   &FoliageResDefaultLeaf::ownShootLeafName>,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::scaleMin, &FoliageResDefaultLeaf::ownScaleMin>,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::scaleMax, &FoliageResDefaultLeaf::ownScaleMax>,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::numBone, &FoliageResDefaultLeaf::ownNumBone>,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::numLeaf, &FoliageResDefaultLeaf::ownNumLeaf>,
                                 agl::utl::Inherit<&FoliageResDefaultLeaf::numFlower, &FoliageResDefaultLeaf::ownNumFlower>>
InheritedValues(const FoliageResDefaultLeaf*) { return {}; }

// A flower
struct FoliageResFlower : agl::utl::InheritedParameterObj<FoliageResFlower, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const char* flowerTexName = nullptr;          // +0x38: FlowerTexName
    f32 flowerHeight = 0.0f;                      // +0x40: FlowerHeight
    f32 flowerWidth = 0.0f;                       // +0x44: FlowerWidth
    f32 rootOfsX = 0.0f;                          // +0x48: RootOfsX
    f32 rootOfsY = 0.0f;                          // +0x4c: RootOfsY
    s32 shapeType = 0;                            // +0x50: ShapeType
    u8 isWheatField = 0;                          // +0x54: IsWheatField
    u8 ownFlowerTexName = 0;                      // +0x55
    u8 ownShapeType = 0;                          // +0x56
    u8 ownFlowerWidth = 0;                        // +0x57
    u8 ownFlowerHeight = 0;                       // +0x58
    u8 ownRootOfsY = 0;                           // +0x59
    u8 ownRootOfsX = 0;                           // +0x5a
    u8 ownIsWheatField = 0;                       // +0x5b
};
static_assert(NN_OFFSETOF(FoliageResFlower, flowerTexName) == 0x38);
static_assert(NN_OFFSETOF(FoliageResFlower, flowerHeight) == 0x40);
static_assert(NN_OFFSETOF(FoliageResFlower, rootOfsX) == 0x48);
static_assert(NN_OFFSETOF(FoliageResFlower, shapeType) == 0x50);
static_assert(NN_OFFSETOF(FoliageResFlower, ownFlowerHeight) == 0x58);
static_assert(NN_OFFSETOF(FoliageResFlower, ownIsWheatField) == 0x5b);
/// FoliageResFlower's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResFlower::TypeId,
                                 agl::utl::Inherit<&FoliageResFlower::flowerTexName,
                                                   &FoliageResFlower::ownFlowerTexName>,
                                 agl::utl::Inherit<&FoliageResFlower::shapeType, &FoliageResFlower::ownShapeType>,
                                 agl::utl::Inherit<&FoliageResFlower::flowerWidth, &FoliageResFlower::ownFlowerWidth>,
                                 agl::utl::Inherit<&FoliageResFlower::flowerHeight, &FoliageResFlower::ownFlowerHeight>,
                                 agl::utl::Inherit<&FoliageResFlower::rootOfsY, &FoliageResFlower::ownRootOfsY>,
                                 agl::utl::Inherit<&FoliageResFlower::rootOfsX, &FoliageResFlower::ownRootOfsX>,
                                 agl::utl::Inherit<&FoliageResFlower::isWheatField, &FoliageResFlower::ownIsWheatField>>
InheritedValues(const FoliageResFlower*) { return {}; }

// A texture of a texture set
struct FoliageResTexture : agl::utl::InheritedParameterObj<FoliageResTexture, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const char* tex = nullptr;                    // +0x38: Tex
    nn::util::Float4 colorScale;                  // +0x40: ColorScale
    f32 weight = 0.0f;                            // +0x50: Weight
    u8 ownTex = 0;                                // +0x54
    u8 ownColorScale = 0;                         // +0x55
    u8 ownWeight = 0;                             // +0x56
};
static_assert(NN_OFFSETOF(FoliageResTexture, tex) == 0x38);
static_assert(NN_OFFSETOF(FoliageResTexture, colorScale) == 0x40);
static_assert(NN_OFFSETOF(FoliageResTexture, weight) == 0x50);
static_assert(NN_OFFSETOF(FoliageResTexture, ownWeight) == 0x56);
/// FoliageResTexture's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResTexture::TypeId,
                                 agl::utl::Inherit<&FoliageResTexture::tex, &FoliageResTexture::ownTex>,
                                 agl::utl::Inherit<&FoliageResTexture::colorScale, &FoliageResTexture::ownColorScale>,
                                 agl::utl::Inherit<&FoliageResTexture::weight, &FoliageResTexture::ownWeight>>
InheritedValues(const FoliageResTexture*) { return {}; }

// A texture set's textures: its own after the `$parent` list's
struct FoliageTexSetList {
    u8 reserved00[8] = {};
    s32 ownCount = 0;                               // +0x08
    const FoliageResTexture* const* ppTextures = nullptr;   // +0x10
    const FoliageTexSetList* pParent = nullptr;     // +0x18
    u8 reserved20[8] = {};

    s32 GetCount() const { return ownCount + (pParent != nullptr ? pParent->GetCount() : 0); }
    const FoliageResTexture& At(s32 index) const;
};
static_assert(NN_OFFSETOF(FoliageTexSetList, ppTextures) == 0x10);
static_assert(sizeof(FoliageTexSetList) == 0x28);

// A texture set
struct FoliageResTexSet : agl::utl::InheritedParameterObj<FoliageResTexSet, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    FoliageTexSetList texList;                    // +0x38: TexList
    u8 ownTexList = 0;                            // +0x60
};
static_assert(NN_OFFSETOF(FoliageResTexSet, texList) == 0x38);
static_assert(NN_OFFSETOF(FoliageResTexSet, ownTexList) == 0x60);
/// FoliageResTexSet's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResTexSet::TypeId,
                                 agl::utl::Inherit<&FoliageResTexSet::texList, &FoliageResTexSet::ownTexList>>
InheritedValues(const FoliageResTexSet*) { return {}; }

// A stone (game::foliage::ResStone)
struct FoliageResStone : agl::utl::InheritedParameterObj<FoliageResStone, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    const char* stoneTexName = nullptr;           // +0x38: StoneTexName
    nn::util::Float3 colorAdjust;                 // +0x40: ColorAdjust
    u8 reserved4c[4] = {};
    f32 colorDiffMinus = 0.0f;                    // +0x50: ColorDiffMinus
    f32 colorDiffPlus = 0.0f;                     // +0x54: ColorDiffPlus
    f32 colorScale = 0.0f;                        // +0x58: ColorScale
    f32 heightRate = 0.0f;                        // +0x5c: HeightRate
    f32 heightRateRange = 0.0f;                   // +0x60: HeightRateRange
    f32 metalness = 0.0f;                         // +0x64: Metalness
    f32 rghScale = 0.0f;                          // +0x68: RghScale
    f32 vtxTransRange = 0.0f;                     // +0x6c: VtxTransRange
    f32 widthRate = 0.0f;                         // +0x70: WidthRate
    f32 widthRateRange = 0.0f;                    // +0x74: WidthRateRange
    u8 ownStoneTexName = 0;                       // +0x78
    u8 ownColorScale = 0;                         // +0x79
    u8 ownColorAdjust = 0;                        // +0x7a
    u8 ownColorDiffPlus = 0;                      // +0x7b
    u8 ownColorDiffMinus = 0;                     // +0x7c
    u8 ownRghScale = 0;                           // +0x7d
    u8 ownMetalness = 0;                          // +0x7e
    u8 ownWidthRate = 0;                          // +0x7f
    u8 ownWidthRateRange = 0;                     // +0x80
    u8 ownHeightRate = 0;                         // +0x81
    u8 ownHeightRateRange = 0;                    // +0x82
    u8 ownVtxTransRange = 0;                      // +0x83
};
static_assert(NN_OFFSETOF(FoliageResStone, colorAdjust) == 0x40);
static_assert(NN_OFFSETOF(FoliageResStone, widthRateRange) == 0x74);
static_assert(NN_OFFSETOF(FoliageResStone, ownVtxTransRange) == 0x83);
/// FoliageResStone's inherited values with their own bytes (in the order of its field visitor, the own bytes' order)
constexpr agl::utl::InheritTable<&FoliageResStone::TypeId,
                                 agl::utl::Inherit<&FoliageResStone::stoneTexName, &FoliageResStone::ownStoneTexName>,
                                 agl::utl::Inherit<&FoliageResStone::colorScale, &FoliageResStone::ownColorScale>,
                                 agl::utl::Inherit<&FoliageResStone::colorAdjust, &FoliageResStone::ownColorAdjust>,
                                 agl::utl::Inherit<&FoliageResStone::colorDiffPlus, &FoliageResStone::ownColorDiffPlus>,
                                 agl::utl::Inherit<&FoliageResStone::colorDiffMinus, &FoliageResStone::ownColorDiffMinus>,
                                 agl::utl::Inherit<&FoliageResStone::rghScale, &FoliageResStone::ownRghScale>,
                                 agl::utl::Inherit<&FoliageResStone::metalness, &FoliageResStone::ownMetalness>,
                                 agl::utl::Inherit<&FoliageResStone::widthRate, &FoliageResStone::ownWidthRate>,
                                 agl::utl::Inherit<&FoliageResStone::widthRateRange, &FoliageResStone::ownWidthRateRange>,
                                 agl::utl::Inherit<&FoliageResStone::heightRate, &FoliageResStone::ownHeightRate>,
                                 agl::utl::Inherit<&FoliageResStone::heightRateRange,
                                                   &FoliageResStone::ownHeightRateRange>,
                                 agl::utl::Inherit<&FoliageResStone::vtxTransRange, &FoliageResStone::ownVtxTransRange>>
InheritedValues(const FoliageResStone*) { return {}; }

// A moss (game::foliage::ResMoss)
struct FoliageResMoss : agl::utl::InheritedParameterObj<FoliageResMoss, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    FoliageNameArray mossTexNameList;             // +0x38: MossTexNameList
    u8 disableDuplicate = 0;                      // +0x60: DisableDuplicate
    u8 disableGatherContact = 0;                  // +0x61: DisableGatherContact
    u8 disableWind = 0;                           // +0x62: DisableWind
    u8 ownDisableWind = 0;                        // +0x63
    u8 ownDisableGatherContact = 0;               // +0x64
    u8 ownDisableDuplicate = 0;                   // +0x65
    u8 ownMossTexNameList = 0;                    // +0x66
};
static_assert(NN_OFFSETOF(FoliageResMoss, mossTexNameList) == 0x38);
static_assert(NN_OFFSETOF(FoliageResMoss, disableDuplicate) == 0x60);
static_assert(NN_OFFSETOF(FoliageResMoss, ownMossTexNameList) == 0x66);
/// FoliageResMoss's inherited values with their own bytes
constexpr agl::utl::InheritTable<&FoliageResMoss::TypeId,
                                 agl::utl::Inherit<&FoliageResMoss::disableWind, &FoliageResMoss::ownDisableWind>,
                                 agl::utl::Inherit<&FoliageResMoss::disableGatherContact,
                                                   &FoliageResMoss::ownDisableGatherContact>,
                                 agl::utl::Inherit<&FoliageResMoss::disableDuplicate,
                                                   &FoliageResMoss::ownDisableDuplicate>,
                                 agl::utl::Inherit<&FoliageResMoss::mossTexNameList, &FoliageResMoss::ownMossTexNameList>>
InheritedValues(const FoliageResMoss*) { return {}; }

// A turf (game::foliage::ResTurf): a texture set's list, of textures of a class of the turf's own with a texture set
// texture's values (Tex, ColorScale, Weight at the same offsets); their `$parent` casts take TextureTypeId
struct FoliageResTurf : agl::utl::InheritedParameterObj<FoliageResTurf, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;
    static const agl::utl::ParameterTypeId TextureTypeId;

    FoliageTexSetList texList;                    // +0x38: TexList
    u8 ownTexList = 0;                            // +0x60
};
static_assert(NN_OFFSETOF(FoliageResTurf, texList) == 0x38);
static_assert(NN_OFFSETOF(FoliageResTurf, ownTexList) == 0x60);
/// FoliageResTurf's inherited values with their own bytes
constexpr agl::utl::InheritTable<&FoliageResTurf::TypeId,
                                 agl::utl::Inherit<&FoliageResTurf::texList, &FoliageResTurf::ownTexList>>
InheritedValues(const FoliageResTurf*) { return {}; }

// A texture table's list file: its textures' paths
struct FoliageResTexList : agl::utl::InheritedParameterObj<FoliageResTexList, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    FoliageNameArray texList;                     // +0x38: TexList
    u8 ownTexList = 0;                            // +0x60
};
static_assert(NN_OFFSETOF(FoliageResTexList, texList) == 0x38);
static_assert(NN_OFFSETOF(FoliageResTexList, ownTexList) == 0x60);
constexpr agl::utl::InheritTable<&FoliageResTexList::TypeId,
                                 agl::utl::Inherit<&FoliageResTexList::texList, &FoliageResTexList::ownTexList>>
InheritedValues(const FoliageResTexList*) { return {}; }

// A foliage texture (game::foliage::ResTexArray)
struct FoliageResTexArray : agl::utl::InheritedParameterObj<FoliageResTexArray, FoliageParamObj> {
    static const agl::utl::ParameterTypeId TypeId;

    FoliagePointArray poly1;                      // +0x38: Poly1 (three points)
    FoliagePointArray poly2;                      // +0x60: Poly2 (four points)
    nn::util::Float3 averageColor;                // +0x88: AverageColor
    u8 reserved94[4] = {};
    f32 maskRate1 = 0.0f;                         // +0x98: MaskRate1
    f32 maskRate2 = 0.0f;                         // +0x9c: MaskRate2
    f32 maskRateQuad = 0.0f;                      // +0xa0: MaskRateQuad
    u8 ownAverageColor = 0;                       // +0xa4
    u8 ownMaskRateQuad = 0;                       // +0xa5
    u8 ownMaskRate1 = 0;                          // +0xa6
    u8 ownMaskRate2 = 0;                          // +0xa7
    u8 ownPoly1 = 0;                              // +0xa8
    u8 ownPoly2 = 0;                              // +0xa9
};
static_assert(NN_OFFSETOF(FoliageResTexArray, poly1) == 0x38);
static_assert(NN_OFFSETOF(FoliageResTexArray, poly2) == 0x60);
static_assert(NN_OFFSETOF(FoliageResTexArray, averageColor) == 0x88);
static_assert(NN_OFFSETOF(FoliageResTexArray, maskRate1) == 0x98);
static_assert(NN_OFFSETOF(FoliageResTexArray, maskRateQuad) == 0xa0);
static_assert(NN_OFFSETOF(FoliageResTexArray, ownAverageColor) == 0xa4);
static_assert(NN_OFFSETOF(FoliageResTexArray, ownPoly1) == 0xa8);
static_assert(NN_OFFSETOF(FoliageResTexArray, ownPoly2) == 0xa9);
/// FoliageResTexArray's inherited values with their own bytes (in the order of its field visitor, the own bytes' order; a
/// comment: the engine's getter of the value)
constexpr agl::utl::InheritTable<&FoliageResTexArray::TypeId,
                                 agl::utl::Inherit<&FoliageResTexArray::averageColor, &FoliageResTexArray::ownAverageColor>,
                                 agl::utl::Inherit<&FoliageResTexArray::maskRateQuad, &FoliageResTexArray::ownMaskRateQuad>,
                                 agl::utl::Inherit<&FoliageResTexArray::maskRate1, &FoliageResTexArray::ownMaskRate1>,
                                 agl::utl::Inherit<&FoliageResTexArray::maskRate2, &FoliageResTexArray::ownMaskRate2>,
                                 agl::utl::Inherit<&FoliageResTexArray::poly1, &FoliageResTexArray::ownPoly1>,
                                 agl::utl::Inherit<&FoliageResTexArray::poly2, &FoliageResTexArray::ownPoly2>>
InheritedValues(const FoliageResTexArray*) { return {}; }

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
    u8 defaultLeafNumFlower = 0;      // +0x1b: a default leaf's (FoliageResDefaultLeaf), as the next four (the shaders'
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
