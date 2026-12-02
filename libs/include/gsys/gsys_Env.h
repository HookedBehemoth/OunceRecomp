#pragma once

#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_Memory.h"

namespace gsys {

// ---- Parameter node walk (env/types.h, env/param_walk.h) --------------------

enum class StageMode : u32 {
    Mode1 = 1,
    Mode2 = 2,
    Mode3 = 3,
    FromParam = 4,
};

enum class ParamType : u8 {
    EnvParam,
    StageParam,
    ShadowCaster,
};

struct ParamNode;

struct ParamLink {
    const ParamNode* pParent = nullptr;  // +0x00
    u8 reserved08[4] = {};               // +0x08
    u32 generation = 0;                  // +0x0c
};
static_assert(NN_OFFSETOF(ParamLink, generation) == 0x0c);

struct ParamGroup {
    u8 reserved00[8] = {};              // +0x00
    u32 count = 0;                      // +0x08
    u8 pad0c[4] = {};                   // +0x0c
    ParamNode* const* ppNodes = nullptr;// +0x10
    const ParamGroup* pNext = nullptr;  // +0x18
};
static_assert(NN_OFFSETOF(ParamGroup, count) == 0x08);
static_assert(NN_OFFSETOF(ParamGroup, ppNodes) == 0x10);
static_assert(NN_OFFSETOF(ParamGroup, pNext) == 0x18);

namespace EnvParamOwn {
constexpr u32 Entries = 0x1bcu;
constexpr u32 WaterFog = 0x1d6u;
constexpr u32 StaticShadowEndDist = 0x1dbu;
constexpr u32 BakeShadowStartDist = 0x1dcu;
constexpr u32 ShadowOffsetViewzScale = 0x1eau;
constexpr u32 RainFallIntensity = 0x1f1u;
}  // namespace EnvParamOwn

namespace StageOwn {
constexpr u32 Children = 0x3aau;
constexpr u32 Unk346 = 0x3abu;
constexpr u32 HeightMap = 0x3c5u;
constexpr u32 Mode = 0x3ccu;
}  // namespace StageOwn

struct WaterFogEntry {
    u8 reserved00[0x38] = {};
    f32 unk38 = 0.0f;
    f32 color[4] = {};
    f32 unk4c[4] = {};
    f32 unk5c = 0.0f;
    f32 unk60 = 0.0f;
    f32 unk64 = 0.0f;
    f32 farDensity = 0.0f;
    f32 unk6c = 0.0f;
    f32 mulColor[4] = {};
    f32 unk80 = 0.0f;
    f32 unk84 = 0.0f;
    f32 unk88 = 0.0f;
    s32 type = 0;
};
static_assert(NN_OFFSETOF(WaterFogEntry, color) == 0x3c);
static_assert(NN_OFFSETOF(WaterFogEntry, farDensity) == 0x68);
static_assert(NN_OFFSETOF(WaterFogEntry, mulColor) == 0x70);
static_assert(NN_OFFSETOF(WaterFogEntry, type) == 0x8c);

struct EnvParam {
    u8 reserved00[0xa0] = {};
    f32 bakeShadowStartDist = 0.0f;
    f32 causticsColor[4] = {};
    u8 reservedB4[0x8] = {};
    f32 causticsDir[3] = {};
    f32 causticsFrameCycle = 0.0f;
    f32 causticsReflectionDir[3] = {};
    f32 causticsReflectionFrameCycle = 0.0f;
    f32 causticsReflectionUvScale = 0.0f;
    f32 causticsUvScale = 0.0f;
    u8 reservedE4[0xc] = {};
    f32 unkF0 = 0.0f;
    u8 reservedF4[0x2c] = {};
    f32 unk120 = 0.0f;
    f32 unk124 = 0.0f;
    f32 unk128 = 0.0f;
    f32 unk12c = 0.0f;
    u8 reserved130[0x4] = {};
    f32 unk134 = 0.0f;
    u8 reserved138[0x24] = {};
    f32 rainFallIntensity = 0.0f;
    f32 unk160 = 0.0f;
    f32 unk164 = 0.0f;
    f32 unk168 = 0.0f;
    f32 unk16c = 0.0f;
    f32 unk170 = 0.0f;
    f32 shadowOffsetViewzScale = 0.0f;
    u8 reserved178[0x8] = {};
    f32 unk180 = 0.0f;
    u8 reserved184[0x18] = {};
    f32 staticShadowEndDist = 0.0f;
};
static_assert(NN_OFFSETOF(EnvParam, bakeShadowStartDist) == 0xa0);
static_assert(NN_OFFSETOF(EnvParam, causticsDir) == 0xbc);
static_assert(NN_OFFSETOF(EnvParam, rainFallIntensity) == 0x15c);
static_assert(NN_OFFSETOF(EnvParam, shadowOffsetViewzScale) == 0x174);
static_assert(NN_OFFSETOF(EnvParam, staticShadowEndDist) == 0x19c);

struct StageParam {
    u8 reserved00[0x334] = {};
    StageMode mode = StageMode::Mode1;
    u8 reserved338[0xe] = {};
    u8 unk346 = 0;
    u8 reserved347[0x1] = {};
};
static_assert(NN_OFFSETOF(StageParam, mode) == 0x334);
static_assert(NN_OFFSETOF(StageParam, unk346) == 0x346);

struct alignas(16) ParamNode {
    union {
        u8 bytes[0x400] = {};
        WaterFogEntry waterFogEntry;
        EnvParam env;
        StageParam stage;
    };
    u64 hasParent = 0;
    const ParamLink* pParentLink = nullptr;
    u32 parentGeneration = 0;
    const ParamNode* pWaterFog = nullptr;
    ParamGroup entries{};
    const void* pHeightMapParam = nullptr;
    ParamGroup children{};
};

const ParamNode* GetParamParent(const ParamNode* pNode);
const ParamNode* WalkParamNode(const ParamNode* pNode, u32 ownOffset);

inline const ParamGroup* GetEnvParamEntries(const ParamNode* pNode) {
    return &WalkParamNode(pNode, EnvParamOwn::Entries)->entries;
}

inline const ParamGroup* GetStageParamChildren(const ParamNode* pNode) {
    return &WalkParamNode(pNode, StageOwn::Children)->children;
}

template <typename F>
void ForEachParamGroupLastToFirst(const ParamGroup* pHead, F&& fn) {
    s32 n = 0;
    for (const ParamGroup* g = pHead; g; g = g->pNext) ++n;
    for (s32 k = n - 1; k >= 0; --k) {
        const ParamGroup* g = pHead;
        for (s32 i = 0; i < k && g; ++i) g = g->pNext;
        if (!g) return;
        if (g->count == 0) continue;
        fn(g);
    }
}

// ---- Rendering mode & banc shadow settings (env/rendering_mode.h) -----------
//
// ApplySceneRenderingMode runs when bit 1 of the scene's render flags is set (docs/graphics/shadows.md "The rendering
// mode"): from the rendering mode it resets the sun shadow quality, gates the cascades, sets the skies' ground colour,
// the cube cull far distance, the exposure and the depth shadow parameters, then copies the stage's GameBancParam
// SceneShadowSetting into the scene (ApplySceneBancShadowSetting).

/// The rendering mode b[graphics+0x2e5]: the stage's GameBancParam RenderingMode, stored as the index of its name's
/// murmur3 hash among seven (gamebancparam_rendering_mode_parse). Names found for 0..2 only; the game uses MainField
/// (Hyrule Field, Kokiri Forest, Kakariko, the Sage Room) and Dungeon (the Deku Tree, Dodongo's Cavern).
enum class RenderingMode : u8 {
    MainField = 0,
    Dungeon = 1,
    Viewer = 2,
    Unnamed3 = 3,
    Unnamed4 = 4,
    Unnamed5 = 5,
    Unnamed6 = 6,
};

/// The sun shadow quality class ResetSunShadowQuality stores: 1 in the modes Dungeon and 6, 2 in the modes 4 and 5, 0
/// otherwise. What the classes select is not known.
enum class ShadowQualityClass : u8 {
    Class0 = 0,
    Class1 = 1,
    Class2 = 2,
};

struct RmGate968 {
    u8 reserved00[8] = {};
    u32 value = 0;  // +0x08
};
static_assert(NN_OFFSETOF(RmGate968, value) == 0x08);

// A shader parameter object ([scene+0x978]); its virtual functions are the engine's.
struct RmParamSet {
    const void* pVtable = nullptr;

    s32 FindParam(s32 context, const char* pName) const;  // vtable +0xe0: the parameter's index, -1: none
    void SetParam(s32 context, s32 index, f32 value);     // vtable +0x128
};

struct RmShadowParams {
    u8 reserved00[0x4e0] = {};
    u8 cascadesOn = 0;  // +0x4e0
};
static_assert(NN_OFFSETOF(RmShadowParams, cascadesOn) == 0x4e0);

struct RmL19c0 {
    u8 reserved00[0x5c4] = {};
    f32 unk5c4 = 0.0f;  // +0x5c4
    f32 unk5c8 = 0.0f;  // +0x5c8
};
static_assert(NN_OFFSETOF(RmL19c0, unk5c4) == 0x5c4);

struct RmL1a70 {
    u8 reserved00[0x1d0] = {};
    u32 unk1d0 = 0;  // +0x1d0
};
static_assert(NN_OFFSETOF(RmL1a70, unk1d0) == 0x1d0);

struct RmL2ed8 {
    u8 reserved00[8] = {};
    u8 flags = 0;  // +0x08
};
static_assert(NN_OFFSETOF(RmL2ed8, flags) == 0x08);

struct RmCubeCull {
    u8 reserved00[0x14] = {};
    f32 farDistance = 0.0f;  // +0x14
};
static_assert(NN_OFFSETOF(RmCubeCull, farDistance) == 0x14);

struct RmViewShadowWords {
    u8 reserved00[0x40] = {};
    f32 scale = 0.0f;   // +0x40
    f32 offset = 0.0f;  // +0x44
};
static_assert(NN_OFFSETOF(RmViewShadowWords, scale) == 0x40);
static_assert(NN_OFFSETOF(RmViewShadowWords, offset) == 0x44);

struct RmViewShadowHolder {
    u8 reserved00[0x100] = {};
    RmViewShadowWords* pWords = nullptr;  // +0x100
};
static_assert(NN_OFFSETOF(RmViewShadowHolder, pWords) == 0x100);

struct RmViewRecord {
    u8 reserved00[0x5f8] = {};
    const RmViewShadowHolder* pShadowHolder = nullptr;  // +0x5f8
    u8 reserved600[0x5548 - 0x600] = {};
};
static_assert(NN_OFFSETOF(RmViewRecord, pShadowHolder) == 0x5f8);
static_assert(sizeof(RmViewRecord) == 0x5548);

// The main ModelScene. GetViewCount is the engine's virtual function (vtable +0x228).
struct RmModelScene {
    const void* pVtable = nullptr;
    u8 reserved08[0x128] = {};
    u32 viewRecordCount = 0;                  // +0x130
    u8 pad134[4] = {};
    RmViewRecord* pViewRecords = nullptr;     // +0x138
    u8 reserved140[0x28] = {};
    RmShadowParams* pShadowParams = nullptr;  // +0x168
    u8 reserved170[0x19c0 - 0x170] = {};
    RmL19c0* pObj19c0 = nullptr;              // +0x19c0
    u8 reserved19c8[0x1a70 - 0x19c8] = {};
    RmL1a70* pObj1a70 = nullptr;              // +0x1a70
    u8 reserved1a78[0x2ed8 - 0x1a78] = {};
    RmL2ed8* pObj2ed8 = nullptr;              // +0x2ed8
    u8 reserved2ee0[0x30f0 - 0x2ee0] = {};
    RmCubeCull* pCubeCull = nullptr;          // +0x30f0

    s32 GetViewCount() const;
};
static_assert(NN_OFFSETOF(RmModelScene, viewRecordCount) == 0x130);
static_assert(NN_OFFSETOF(RmModelScene, pViewRecords) == 0x138);
static_assert(NN_OFFSETOF(RmModelScene, pShadowParams) == 0x168);
static_assert(NN_OFFSETOF(RmModelScene, pObj19c0) == 0x19c0);
static_assert(NN_OFFSETOF(RmModelScene, pObj1a70) == 0x1a70);
static_assert(NN_OFFSETOF(RmModelScene, pObj2ed8) == 0x2ed8);
static_assert(NN_OFFSETOF(RmModelScene, pCubeCull) == 0x30f0);

struct RmRoot {
    u8 reserved00[0x58] = {};
    RmModelScene* const* ppMainScene = nullptr;  // +0x58
};
static_assert(NN_OFFSETOF(RmRoot, ppMainScene) == 0x58);

struct RmGsys {
    u8 reserved00[0xeea0] = {};
    u32 unkEea0 = 0;  // +0xeea0
};
static_assert(NN_OFFSETOF(RmGsys, unkEea0) == 0xeea0);

// The sun shadow quality object [scene+0xb30]. The words +0x28..+0x60 fall into three groups of five (+0x28, +0x3c,
// +0x50), one per cascade; the third word of each is the cascade's margin (env 0x410..0x418).
struct RmShadowQuality {
    u8 reserved00[0x20] = {};
    ShadowQualityClass qualityClass = ShadowQualityClass::Class0;  // +0x20
    u8 reserved21[7] = {};
    f32 unk28 = 0.0f;             // +0x28
    f32 unk2c = 0.0f;             // +0x2c
    f32 cascadeMargin0 = 0.0f;    // +0x30
    f32 unk34 = 0.0f;             // +0x34
    f32 unk38 = 0.0f;             // +0x38
    f32 unk3c = 0.0f;             // +0x3c
    f32 unk40 = 0.0f;             // +0x40
    f32 cascadeMargin1 = 0.0f;    // +0x44
    f32 unk48 = 0.0f;             // +0x48
    f32 unk4c = 0.0f;             // +0x4c
    f32 unk50 = 0.0f;             // +0x50
    f32 unk54 = 0.0f;             // +0x54
    f32 cascadeMargin2 = 0.0f;    // +0x58
    f32 unk5c = 0.0f;             // +0x5c
    u32 unk60 = 0;                // +0x60
    f32 unk64 = 0.0f;             // +0x64
    f32 unk68 = 0.0f;             // +0x68
    f32 unk6c = 0.0f;             // +0x6c
    f32 unk70 = 0.0f;             // +0x70
    f32 unk74 = 0.0f;             // +0x74
    u8 reserved78[0x12] = {};
    u8 unk8a = 0;                 // +0x8a
    u8 reserved8b[0x25] = {};
    f32 depthShadowFadeOutEnd = 0.0f;    // +0xb0 (env 0x420 / 0x424)
    f32 depthShadowFadeOutStart = 0.0f;  // +0xb4 (env 0x420)
    f32 unkB8 = 0.0f;             // +0xb8
    u8 reservedBc[4] = {};
    f32 unkC0 = 0.0f;             // +0xc0
    u8 reservedC4[0x18] = {};
    f32 unkDc = 0.0f;             // +0xdc
};
static_assert(NN_OFFSETOF(RmShadowQuality, qualityClass) == 0x20);
static_assert(NN_OFFSETOF(RmShadowQuality, unk28) == 0x28);
static_assert(NN_OFFSETOF(RmShadowQuality, cascadeMargin1) == 0x44);
static_assert(NN_OFFSETOF(RmShadowQuality, cascadeMargin2) == 0x58);
static_assert(NN_OFFSETOF(RmShadowQuality, unk60) == 0x60);
static_assert(NN_OFFSETOF(RmShadowQuality, unk6c) == 0x6c);
static_assert(NN_OFFSETOF(RmShadowQuality, unk74) == 0x74);
static_assert(NN_OFFSETOF(RmShadowQuality, unk8a) == 0x8a);
static_assert(NN_OFFSETOF(RmShadowQuality, depthShadowFadeOutEnd) == 0xb0);
static_assert(NN_OFFSETOF(RmShadowQuality, unkC0) == 0xc0);
static_assert(NN_OFFSETOF(RmShadowQuality, unkDc) == 0xdc);

struct RmCascadeRecord {
    u8 reserved00[0x7364] = {};
    f32 splitRatio = 0.0f;  // +0x7364
    u8 reserved7368[0x7408 - 0x7368] = {};
};
static_assert(NN_OFFSETOF(RmCascadeRecord, splitRatio) == 0x7364);
static_assert(sizeof(RmCascadeRecord) == 0x7408);

struct RmCascadeOwner {
    u8 reserved00[0x10] = {};
    u32 count = 0;                        // +0x10
    u8 pad14[4] = {};
    RmCascadeRecord* pRecords = nullptr;  // +0x18
};
static_assert(NN_OFFSETOF(RmCascadeOwner, pRecords) == 0x18);

// The cube far parameter owner ([cube far+0x28]); the fade range is a parameter of its node +0x150.
struct RmCubeFarParamOwner {
    u8 reserved00[0x150] = {};
    const void* pNode = nullptr;  // +0x150
};
static_assert(NN_OFFSETOF(RmCubeFarParamOwner, pNode) == 0x150);

// The engine's parameter getter: the fade range of the cube far parameter node.
const f32& GetCubeFarFadeRange(const void* pNode);

struct RmCubeFar {
    u8 reserved00[0x1c] = {};
    f32 nearFade = 0.0f;                             // +0x1c
    f32 farFade = 0.0f;                              // +0x20
    u8 pad24[4] = {};
    const RmCubeFarParamOwner* pParamOwner = nullptr;  // +0x28
};
static_assert(NN_OFFSETOF(RmCubeFar, nearFade) == 0x1c);
static_assert(NN_OFFSETOF(RmCubeFar, pParamOwner) == 0x28);

struct RmUint3 {
    u32 x = 0;
    u32 y = 0;
    u32 z = 0;
};
static_assert(sizeof(RmUint3) == 0xc);

// A shadow box record of [scene+0xb60]'s list. The list's records are copied into by assignment, which keeps their
// own vtable.
struct RmShadowBox {
    s32 unk08 = -1;                        // +0x08
    u32 unk0c = 0;                         // +0x0c
    u32 unk10 = 0;                         // +0x10
    RmUint3 value14;                       // +0x14
    f32 value20 = 0.0f;                    // +0x20
    nn::util::MatrixRowMajor4x3f matrix{}; // +0x24
    nn::util::Float3 extent{};             // +0x54
    u32 unk60 = 0;                         // +0x60
    f32 unk64 = 1.0f;                      // +0x64
    u32 unk68 = 0;                         // +0x68
    f32 unk6c = -1.0f;                     // +0x6c

    virtual ~RmShadowBox() = default;
};
static_assert(sizeof(RmShadowBox) == 0x70);

struct RmShadowBoxList {
    u8 reserved00[0xe8] = {};
    u32 unkE8 = 0;  // +0xe8

    void Reset();              // the engine's: empties the list
    RmShadowBox* AllocBox();   // the engine's: a record from the list's pool (+0x88), null: none
};
static_assert(NN_OFFSETOF(RmShadowBoxList, unkE8) == 0xe8);

struct RmLocalShadow {
    static constexpr u32 Flag_Bit14 = 1u << 14;
    static constexpr u32 Flag_Bit19 = 1u << 19;
    static constexpr u32 Flag_Bit20 = 1u << 20;
    static constexpr u32 Flag_Bit21 = 1u << 21;

    u8 reserved00[0xbac] = {};
    f32 unkBac = 0.0f;  // +0xbac
    f32 unkBb0 = 0.0f;  // +0xbb0
    f32 unkBb4 = 0.0f;  // +0xbb4
    f32 unkBb8 = 0.0f;  // +0xbb8
    u8 reservedBbc[0x42] = {};
    u8 unkBfe = 0;    // +0xbfe
    u8 unkBff = 0;
    u8 unkC00 = 0;    // +0xc00
    u8 padC01[3] = {};
    u32 unkC04 = 0;   // +0xc04
    u8 padC08[4] = {};
    u32 flags = 0;    // +0xc0c
    u8 reservedC10[0x1c] = {};
    u32 unkC2c = 0;   // +0xc2c
};
static_assert(NN_OFFSETOF(RmLocalShadow, unkBac) == 0xbac);
static_assert(NN_OFFSETOF(RmLocalShadow, unkBfe) == 0xbfe);
static_assert(NN_OFFSETOF(RmLocalShadow, unkC04) == 0xc04);
static_assert(NN_OFFSETOF(RmLocalShadow, flags) == 0xc0c);
static_assert(NN_OFFSETOF(RmLocalShadow, unkC2c) == 0xc2c);

struct RmBf0Inner {
    u8 reserved00[0xb] = {};
    u8 unkB = 0;
};

struct RmBf0 {
    RmBf0Inner* pInner = nullptr;  // +0x00
    u8 reserved08[0x10] = {};
    f32 unk18 = 0.0f;              // +0x18
    f32 unk1c = 0.0f;              // +0x1c
    u8 reserved20[0x18] = {};
    u8 level = 0;                  // +0x38
    u8 reserved39[7] = {};
    u32 flags = 0;                 // +0x40
};
static_assert(NN_OFFSETOF(RmBf0, unk18) == 0x18);
static_assert(NN_OFFSETOF(RmBf0, level) == 0x38);
static_assert(NN_OFFSETOF(RmBf0, flags) == 0x40);

// A counted word array of [scene+0xc00].
struct RmWordList {
    s32 count = 0;              // +0x00
    u8 pad04[4] = {};
    u32* pWords = nullptr;      // +0x08
    u32 unk10 = 0;              // +0x10
    u32 unk14 = 0;              // +0x14
    u16 unk18 = 0;              // +0x18
    u8 pad1a[6] = {};
};
static_assert(sizeof(RmWordList) == 0x20);

struct RmC00 {
    u8 reserved00[0x2fc] = {};
    f32 ev2fc = 0.0f;           // +0x2fc
    u8 reserved300[0x18] = {};
    RmWordList list318;         // +0x318
    RmWordList list338;         // +0x338
    RmWordList list358;         // +0x358
    f32 ev378 = 0.0f;           // +0x378
    u8 reserved37c[0x1c] = {};
    u32 unk398 = 0;             // +0x398
    u8 pad39c[4] = {};
    u8 flags3a0 = 0;            // +0x3a0
    u8 pad3a1[3] = {};
    u32 flags3a4 = 0;           // +0x3a4
};
static_assert(NN_OFFSETOF(RmC00, ev2fc) == 0x2fc);
static_assert(NN_OFFSETOF(RmC00, list318) == 0x318);
static_assert(NN_OFFSETOF(RmC00, list358) == 0x358);
static_assert(NN_OFFSETOF(RmC00, ev378) == 0x378);
static_assert(NN_OFFSETOF(RmC00, unk398) == 0x398);
static_assert(NN_OFFSETOF(RmC00, flags3a0) == 0x3a0);
static_assert(NN_OFFSETOF(RmC00, flags3a4) == 0x3a4);

// A sky (env::Sky): its ground colour.
struct RmSkyGround {
    u8 reserved00[0xa48] = {};
    nn::util::Float4 groundColor{};  // +0xa48
};
static_assert(NN_OFFSETOF(RmSkyGround, groundColor) == 0xa48);

struct RmB00 {
    u8 reserved00[8] = {};
    u8 value = 0;  // +0x08
};

struct RmB88 {
    u8 reserved00[0x11] = {};
    u8 flags = 0;  // +0x11
};

struct RmC08 {
    u8 reserved00[0x318] = {};
    u8 flags = 0;  // +0x318: bit 0 the screen-space shadow
};

struct RmC28 {
    u8 reserved00[0x1e8] = {};
    u8 enable = 0;  // +0x1e8
};

struct RmC60 {
    u8 reserved00[0x290] = {};
    u32 flags = 0;  // +0x290
};
static_assert(NN_OFFSETOF(RmC60, flags) == 0x290);

struct RmItem {
    u8 reserved00[0x190] = {};
    f32 exposure[4] = {};  // +0x190: env 0x380..0x38c, the scene's +0xdb0, +0xdac, their ratio, the EV
    u8 reserved1a0[0x8d0 - 0x1a0] = {};
};
static_assert(NN_OFFSETOF(RmItem, exposure) == 0x190);
static_assert(sizeof(RmItem) == 0x8d0);

// The mutex that guards the scene's shader parameters (an OS mutex; the engine's functions).
struct RmMutex {
    u8 storage[0xb0] = {};

    void Lock();
    void Unlock();
};

struct RmScene {
    static constexpr u64 RenderFlag_ApplyRenderingMode = 1u << 1;
    static constexpr u64 RenderFlag_UseExposureScale = 1u << 12;
    static constexpr u64 RenderFlag_Bit20 = 1ull << 20;
    static constexpr u64 RenderFlag_Bits20And21 = 3ull << 20;

    u8 reserved00[0x968] = {};
    RmGate968* pGate968 = nullptr;           // +0x968
    u8 reserved970[8] = {};
    RmParamSet* pParams978 = nullptr;        // +0x978
    RmParamSet* pParams980 = nullptr;        // +0x980
    u32 itemCount = 0;                       // +0x988
    u8 pad98c[4] = {};
    RmItem* pItems = nullptr;                // +0x990
    u8 reserved998[0xb00 - 0x998] = {};
    RmB00* pB00 = nullptr;                   // +0xb00
    u8 reservedB08[8] = {};
    RmCubeFar* pCubeFar = nullptr;           // +0xb10
    u8 reservedB18[0x10] = {};
    RmCascadeOwner* pCascades = nullptr;     // +0xb28
    RmShadowQuality* pQuality = nullptr;     // +0xb30
    u8 reservedB38[0x28] = {};
    RmShadowBoxList* pShadowBoxes = nullptr; // +0xb60
    u8 reservedB68[0x20] = {};
    RmB88* pB88 = nullptr;                   // +0xb88
    u8 reservedB90[0x18] = {};
    RmLocalShadow* pLocalShadow = nullptr;   // +0xba8
    u8 reservedBb0[0x40] = {};
    RmBf0* pBf0 = nullptr;                   // +0xbf0
    u8 reservedBf8[8] = {};
    RmC00* pC00 = nullptr;                   // +0xc00
    RmC08* pC08 = nullptr;                   // +0xc08
    u8 reservedC10[0x18] = {};
    RmC28* pC28 = nullptr;                   // +0xc28
    u8 reservedC30[0x30] = {};
    RmC60* pC60 = nullptr;                   // +0xc60
    u8 reservedC68[0x30] = {};
    RmSkyGround* pSkySource = nullptr;       // +0xc98
    RmSkyGround* pSky = nullptr;             // +0xca0
    u8 reservedCa8[0x50] = {};
    RmMutex paramMutex;                      // +0xcf8
    f32 ev = 0.0f;                           // +0xda8
    f32 exposureDac = 0.0f;                  // +0xdac
    f32 exposureDb0 = 0.0f;                  // +0xdb0
    f32 unkDb4 = 0.0f;                       // +0xdb4
    u8 reservedDb8[0x10] = {};
    f32 unkDc8 = 0.0f;                       // +0xdc8 (env 0x4cc = min(+0xdc4, +0xdc8))
    f32 rainExposureRate = 0.0f;             // +0xdcc
    u8 reservedDd0[4] = {};
    f32 blendWeight = 0.0f;                  // +0xdd4
    u8 reservedDd8[0x48] = {};
    u64 renderFlags = 0;                     // +0xe20
    u8 reservedE28[4] = {};
    u32 flagsE2c = 0;                        // +0xe2c
    u32 lodFlags = 0;                        // +0xe30
    u8 reservedE34[0x30] = {};
    s8 paramContext = 0;                     // +0xe64
    u8 reservedE65[0x1b] = {};
    u8 causticsOverride = 0;                 // +0xe80
    u8 padE81[3] = {};
    u32 causticsFrameCycleOverride = 0;      // +0xe84
    RmUint3 causticsDirOverride;             // +0xe88
    u8 reservedE94[0x1178 - 0xe94] = {};
    u8 flags1178 = 0;                        // +0x1178
    u8 reserved1179[0x11bc - 0x1179] = {};
    RmUint3 unk11bc;                         // +0x11bc
    RmUint3 unk11c8;                         // +0x11c8
    u8 unk11d4 = 0;                          // +0x11d4
    u8 staticDepthShadowOn = 0;              // +0x11d5
    u8 reserved11d6[0x1528 - 0x11d6] = {};
    f32 cloudShadowFadeInStart = 0.0f;       // +0x1528
    f32 cloudShadowFadeInRange = 0.0f;       // +0x152c
    u8 reserved1530[0x25] = {};
    u8 unk1555 = 0;                          // +0x1555: 1 in rendering mode 1
    u8 reserved1556[0x15f1 - 0x1556] = {};
    u8 unk15f1 = 0;                          // +0x15f1
};
static_assert(NN_OFFSETOF(RmScene, pGate968) == 0x968);
static_assert(NN_OFFSETOF(RmScene, itemCount) == 0x988);
static_assert(NN_OFFSETOF(RmScene, pItems) == 0x990);
static_assert(NN_OFFSETOF(RmScene, pB00) == 0xb00);
static_assert(NN_OFFSETOF(RmScene, pCubeFar) == 0xb10);
static_assert(NN_OFFSETOF(RmScene, pCascades) == 0xb28);
static_assert(NN_OFFSETOF(RmScene, pQuality) == 0xb30);
static_assert(NN_OFFSETOF(RmScene, pShadowBoxes) == 0xb60);
static_assert(NN_OFFSETOF(RmScene, pB88) == 0xb88);
static_assert(NN_OFFSETOF(RmScene, pLocalShadow) == 0xba8);
static_assert(NN_OFFSETOF(RmScene, pBf0) == 0xbf0);
static_assert(NN_OFFSETOF(RmScene, pC00) == 0xc00);
static_assert(NN_OFFSETOF(RmScene, pC08) == 0xc08);
static_assert(NN_OFFSETOF(RmScene, pC28) == 0xc28);
static_assert(NN_OFFSETOF(RmScene, pC60) == 0xc60);
static_assert(NN_OFFSETOF(RmScene, pSkySource) == 0xc98);
static_assert(NN_OFFSETOF(RmScene, pSky) == 0xca0);
static_assert(NN_OFFSETOF(RmScene, paramMutex) == 0xcf8);
static_assert(NN_OFFSETOF(RmScene, ev) == 0xda8);
static_assert(NN_OFFSETOF(RmScene, unkDb4) == 0xdb4);
static_assert(NN_OFFSETOF(RmScene, unkDc8) == 0xdc8);
static_assert(NN_OFFSETOF(RmScene, blendWeight) == 0xdd4);
static_assert(NN_OFFSETOF(RmScene, renderFlags) == 0xe20);
static_assert(NN_OFFSETOF(RmScene, flagsE2c) == 0xe2c);
static_assert(NN_OFFSETOF(RmScene, lodFlags) == 0xe30);
static_assert(NN_OFFSETOF(RmScene, paramContext) == 0xe64);
static_assert(NN_OFFSETOF(RmScene, causticsOverride) == 0xe80);
static_assert(NN_OFFSETOF(RmScene, causticsDirOverride) == 0xe88);
static_assert(NN_OFFSETOF(RmScene, flags1178) == 0x1178);
static_assert(NN_OFFSETOF(RmScene, unk11bc) == 0x11bc);
static_assert(NN_OFFSETOF(RmScene, staticDepthShadowOn) == 0x11d5);
static_assert(NN_OFFSETOF(RmScene, cloudShadowFadeInStart) == 0x1528);
static_assert(NN_OFFSETOF(RmScene, unk1555) == 0x1555);
static_assert(NN_OFFSETOF(RmScene, unk15f1) == 0x15f1);

// ---- The stage's GameBancParam (the SceneShadowSetting copy) ----------------
//
// The parameter getters are the engine's: each returns the field of the first object of the $parent chain that sets
// it, else the object's default.

// A shadow box item of the stage's list.
struct ShadowBoxParam {
    const RmUint3& GetValue14() const;
    const f32& GetValue20() const;
    const nn::util::Float3& GetTranslation() const;
    const nn::util::Float3& GetRotation() const;
    const nn::util::Float3& GetHalfExtent() const;
};

struct ShadowBoxParamGroup {
    u8 reserved00[8] = {};
    s32 count = 0;                                   // +0x08
    u8 pad0c[4] = {};
    const ShadowBoxParam* const* ppItems = nullptr;  // +0x10
    const ShadowBoxParamGroup* pNext = nullptr;      // +0x18
};
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, count) == 0x08);
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, ppItems) == 0x10);
static_assert(NN_OFFSETOF(ShadowBoxParamGroup, pNext) == 0x18);

struct SceneShadowSetting {
    const u8& GetSsEnable() const;
    const u8& GetQuality8a() const;
    const f32& GetCloudShadowFadeInStart() const;
    const f32& GetCloudShadowFadeInRange() const;
    const u8& GetLodBit0() const;
    const u8& GetLodBit2() const;
    const u8& GetUnk11d4() const;
    const RmUint3& GetUnk11bc() const;
    const RmUint3& GetUnk11c8() const;
    const u8& GetIsEnableStaticDepthShadow() const;
    const u8& GetLocalBit20() const;
    const f32& GetLocalBb8() const;
    const f32& GetLocalBb4() const;
    const u8& GetLocalBit21() const;
    const f32& GetLocalBb0() const;
    const f32& GetLocalBac() const;
    const u32& GetLocalC2c() const;
    const u8& GetLocalBit19() const;
    const u8& GetLocalBit14() const;
};

struct GameBancParam {
    u8 reserved00[0x240] = {};
    const SceneShadowSetting* pSceneShadowSetting = nullptr;  // +0x240
    u8 reserved248[0x3c0 - 0x248] = {};
    u8 sceneShadowSettingOwn = 0;                             // +0x3c0: bit 0 set: this object holds the setting

    const GameBancParam* GetParent() const;  // the $parent, null: none

    const ShadowBoxParamGroup* GetShadowBoxGroups() const;
    const u32& GetUnkE8() const;
    const u8& GetUnk15f1() const;
    const u8& GetB00() const;
    const u8& GetCausticsOverride() const;
    const u32& GetCausticsFrameCycle() const;
    const RmUint3& GetCausticsDir() const;
};
static_assert(NN_OFFSETOF(GameBancParam, pSceneShadowSetting) == 0x240);
static_assert(NN_OFFSETOF(GameBancParam, sceneShadowSettingOwn) == 0x3c0);

// The stage parameter resource: +0x150 the stage's GameBancParam.
struct GameBancParamResource {
    u8 reserved00[0x150] = {};
    const GameBancParam* pParam = nullptr;  // +0x150
};
static_assert(NN_OFFSETOF(GameBancParamResource, pParam) == 0x150);

// The stage parameter owner: +0x38 the slot its resource handle is acquired from.
struct StageParamOwner {
    u8 reserved00[0x38] = {};
    u8 bancParamSlot[8] = {};  // +0x38
};

// The engine's handle functions: a referenced resource (null: none) and its release.
const GameBancParamResource* AcquireGameBancParam(const void* pSlot);
void ReleaseGameBancParam(const GameBancParamResource* pResource);

struct RmGraphicsState {
    u8 reserved00[0x2e5] = {};
    RenderingMode renderingMode = RenderingMode::MainField;  // +0x2e5
};
static_assert(NN_OFFSETOF(RmGraphicsState, renderingMode) == 0x2e5);

// The engine globals the apply reads.
struct RenderingModeGlobals {
    const RmGraphicsState* pGraphics = nullptr;
    const RmRoot* pRoot = nullptr;
    RmGsys* pGsys = nullptr;
    const StageParamOwner* pStageOwner = nullptr;
};

void ResetSunShadowQuality(RmShadowQuality* pQuality, ShadowQualityClass qualityClass);
void CalcEulerRotation(nn::util::MatrixRowMajor4x3f& out, const nn::util::Float3& angles);
void SetExposureEnv(RmScene* pScene, f32 ev, f32 exposureDac, f32 exposureDb0, const RenderingModeGlobals& globals);
void ApplySceneBancShadowSetting(RmScene* pScene, const RenderingModeGlobals& globals);
void ApplySceneRenderingMode(RmScene* pScene, const RenderingModeGlobals& globals);

// ---- Shadow cascade pass keys (shadow/cascade_pass_key.h) -------------------

struct CascadePassKey {
    u32 itemMask = 0;          // +0x00
    u32 passByte = 0;          // +0x04
    u32 viewIndex = 0;         // +0x08
    u32 unk0c = 0;             // +0x0c
    u32 unk10 = 0;             // +0x10
    u32 unk14 = 0;             // +0x14
    u64 passFlags = 0;         // +0x18
    u64 queueIndex = 0;        // +0x20
    u64 unk28 = 0;             // +0x28
    s32 unk30 = 0;             // +0x30
    s32 passKind = 0;          // +0x34
    s32 cascade = 0;           // +0x38
    f32 unk3c[4] = {};         // +0x3c
    u32 registeredMask = 0;    // +0x4c
    u64 maskFunction = 0;      // +0x50
    u64 unk58 = 0;             // +0x58
    u64 unk60 = 0;             // +0x60
    u64 unk68 = 0;             // +0x68
    u64 name = 0;              // +0x70
    f32 scissor[4] = {};       // +0x78
    u64 unk88 = 0;             // +0x88
    f32 viewport[4] = {};      // +0x90
    u32 unkA0 = 0;             // +0xa0
    f32 depthNear = 0.0f;      // +0xa4
    f32 depthFar = 0.0f;       // +0xa8
    u32 unkAc = 0;             // +0xac
    u64 unkB0 = 0;             // +0xb0
    u8 unkB8 = 0;              // +0xb8
    u8 unkB9 = 0;              // +0xb9
    u16 unkBa = 0;             // +0xba
    u32 jobHintMode = 0;       // +0xbc
};
static_assert(sizeof(CascadePassKey) == 0xc0);
static_assert(NN_OFFSETOF(CascadePassKey, name) == 0x70);
static_assert(NN_OFFSETOF(CascadePassKey, jobHintMode) == 0xbc);

namespace ShadowKeyPassFlag {
constexpr u64 RegisterQueue = 1u << 0;
constexpr u64 DepthClamp = 1u << 4;
constexpr s32 Bit19 = 19;
constexpr u64 CascadeBase = 0x400000ull;
}  // namespace ShadowKeyPassFlag

namespace ShadowJobHintMode {
constexpr u32 Half = 1u;
constexpr u32 Tenth = 2u;
constexpr u32 Times10 = 3u;
}  // namespace ShadowJobHintMode

namespace ShadowModuleFlag {
constexpr u16 AllCascades = 1u << 9;
constexpr s32 KeyBit19Source = 12;
constexpr u16 NoDepthClamp = 1u << 14;
}  // namespace ShadowModuleFlag

constexpr s32 ShadowPassEntryCount = 0x23;

struct ShadowPassQueue {
    u32 requiredMask = 0;
    u32 presentMask = 0;
    u32 registeredMask = 0;
    s32 recordCount = 0;
};

struct ShadowQueueSet {
    ShadowPassQueue queues[6];
};

struct ShadowPassEntry {
    static constexpr u8 Flag_On = 1u << 0;

    u8 flags = 0;
    CascadePassKey key{};
    u32 out = 0;
};

struct ShadowViewElement {
    static constexpr u16 Flag_Queue5ForIndices5And6 = 1u << 11;

    u8 viewSlot = 0;
    ShadowPassEntry passes[ShadowPassEntryCount];
    u16 unk54dc = 0;
    s8 queueSet = 0;
};

struct SunShadowPassInfo {
    s32 mapWidth = 0;
    s32 mapHeight = 0;
    u8 unk488 = 0;
};

struct ShadowModule {
    u16 flags = 0;
    u32 shadowCount = 0;
    SunShadowPassInfo* pShadows = nullptr;
};

struct ShadowJobEntry {
    ShadowViewElement* pView = nullptr;
    ShadowPassQueue* pQueue = nullptr;
    const CascadePassKey* pKey = nullptr;
    s32 start = 0;
    s32 count = 0;
    u32 hint = 0;
};

struct ShadowPipeline {
    static constexpr u8 Flag_Register = 1u << 0;
    static constexpr u8 Flag_Jobs = 1u << 1;
    static constexpr s32 JobsOnBit3b15 = 6;
    static constexpr s32 JobsOnBit3b19 = 1;

    u8 passEnable[ShadowPassEntryCount] = {};
    u32 queueSetCount = 0;
    ShadowQueueSet* pQueueSets = nullptr;
    u8 unk3b15 = 0;
    u8 unk3b19 = 0;
    u64 jobList = 0;
    u32 entryLimit = 0;
    ShadowJobEntry* pEntries = nullptr;
    u32 entryCounter = 0;
    u32 pointerCounter = 0;
    s32 pointerLimit = 0;
    ShadowJobEntry** ppPointers = nullptr;
    u32 recordsPerJob = 0;
    s32 maxJobs = 0;
};

struct PassKeyConstants {
    u64 name = 0;
    u64 maskVtable = 0;
    u64 keyVtable = 0;
    u32 unkA0 = 0;
};

u32 GetPassQueueIndex(s32 index, u16 viewUnk54dc);
void InitDepthShadowCascadePassKey(const ShadowModule& mod, CascadePassKey& key, const ShadowViewElement& view,
                                   u32 cascadeIndex, u32 flags, const PassKeyConstants& constants);
void InitRenderPassDescCascade(ShadowPipeline& pipeline, const ShadowModule& mod, ShadowViewElement& view,
                               s32 index, const PassKeyConstants& constants);

// ---- Shadow cascade light basis (shadow/cascade_light_basis.h) --------------

struct CascadeFitState {
    f32 view[12] = {};  // +0x00
    f32 proj[16] = {};  // +0x30
    u8 fitType = 0;     // +0x70
    u8 pad71[3] = {};
};
static_assert(NN_OFFSETOF(CascadeFitState, proj) == 0x30);
static_assert(NN_OFFSETOF(CascadeFitState, fitType) == 0x70);

struct LookAtInput {
    f32 up[3] = {};
    f64 eye[3] = {};
    f64 at[3] = {};
};

void UpdateLookAtCamera(const LookAtInput& cam, f32 outView[12]);
void BuildLightViewLookAt(f32 out[12], const f32 eye[3], const f32 dir[3], const f32 up[3]);
void CalcCascadeLightBasis(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                           const f32 cameraView[12]);
void CalcCascadeLightBasisType2(const CascadeFitState& state, f32 lightView[12], f32 lightProj[16],
                                const f32 upVec[3]);

}  // namespace gsys
