#pragma once

#include "agl/agl_DrawContext.h"
#include "agl/agl_GPUMemBlock.h"
#include "agl/agl_LayerList.h"
#include "agl/agl_TexData.h"
#include "engine/engine_Boundary.h"
#include "engine/engine_Resource.h"
#include "agl/agl_Parameter.h"
#include "nn/g3d/g3d_ResShaderProgram.h"
#include "nn/g3d/g3d_ShapeObj.h"
#include "nn/gfx/gfx_MemoryPool.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_ResDic.h"
#include "sead/sead_BoundBox.h"
#include "sead/sead_Buffer.h"
#include "sead/sead_Heap.h"
#include "sead/sead_SafeString.h"
#include "nn/util/util_EnumFlags.h"

namespace game::gfx {
struct ModelLodParam;
}  // namespace game::gfx

namespace nn::g3d {
class SkeletonObj;
}

namespace nn::g3d {
struct ResModel;
class ModelObj;
}

namespace gsys {

// ---- Model events -----------------------------------------------------------

enum class ModelEventKind : u32 {
    Model = 0,      // before the model is prepared
    Instance = 1,   // before an instance's matrix goes out
    Sphere = 2,     // the listener may move the sphere a view tests
    Box = 3,        // the same for the box
    Blocks = 5,     // after the blocks' update
};

struct ModelInstance;       // gsys_ModelViews.h
struct AnimController;      // gsys_ShapeCull.h
struct ModelUnit;

/// What a model's listener gets
struct ModelEvent {
    ModelEventKind kind = ModelEventKind::Model;  // +0x00
    u32 unk04 = 0;                                // +0x04
    const ModelUnit* pModel = nullptr;            // +0x08
    const ModelInstance* pInstance = nullptr;     // +0x10
    u64 unk18 = 0;                                // +0x18
    s32 viewIndex = 0;                            // +0x20: the view or the cube face, -1 for none
    u32 unk24 = 0;                                // +0x24
    const void* pCamera = nullptr;                // +0x28: the view's ViewCamera or the face's CubeFaceCamera
    f32* pSphere = nullptr;                       // +0x30
    f32* pBoxMin = nullptr;                       // +0x38
    f32* pBoxMax = nullptr;                       // +0x40
};
static_assert(sizeof(ModelEvent) == 0x48);
static_assert(NN_OFFSETOF(ModelEvent, pModel) == 0x08);
static_assert(NN_OFFSETOF(ModelEvent, pInstance) == 0x10);
static_assert(NN_OFFSETOF(ModelEvent, viewIndex) == 0x20);
static_assert(NN_OFFSETOF(ModelEvent, pCamera) == 0x28);
static_assert(NN_OFFSETOF(ModelEvent, pSphere) == 0x30);
static_assert(NN_OFFSETOF(ModelEvent, pBoxMax) == 0x40);

/// The model's part at +0x90: whether anyone listens to its events, and an event's delivery. The game's objects: the
/// model unit's own (vt_model_event_handler: none listens, an event is dropped) and the pre-actor model's delegate
/// (vt_model_event_delegate: an object and its member function, which an event is delivered to)
struct GUEST_CLASS(vt_model_event_handler, vt_model_event_delegate) ModelEventHandler {
    const void* pVirtuals = nullptr;          // +0x00: the game's vtable
    const void* pDelegateObject = nullptr;    // +0x08: a delegate's object (its member function's at +0x10)

    /// An event's delivery (not devirtualized: the cull templates call the slot)
    GUEST_VIRTUAL(0x0) void Invoke(ModelEvent& event) const;
    /// Whether anyone listens, devirtualized as the cull templates do it against gsys::ModelEventHandler::DelegateListens
    GUEST_VIRTUAL_DEFAULT(0x10, DelegateListens) bool HasListeners() const;
    /// The delegate's: gsys::ModelEventHandler::DelegateListens
    bool DelegateListens() const { return true; }   // f_800a8770
};
static_assert(sizeof(ModelEventHandler) == 0x10);

// ---- Material parameter & model unit ----------------------------------------

namespace MaterialDirtyFlag {
constexpr u8 SharedPending = 1u << 0;
}  // namespace MaterialDirtyFlag

struct MaterialParamRecord {
    u64 converter = 0;         // +0x00
    const char* pName = nullptr;  // +0x08
    u16 valueOffset = 0;       // +0x10
    u8 type = 0;               // +0x12
    u8 pad13[5] = {};          // +0x13
};
static_assert(sizeof(MaterialParamRecord) == 0x18);
static_assert(NN_OFFSETOF(MaterialParamRecord, valueOffset) == 0x10);
static_assert(NN_OFFSETOF(MaterialParamRecord, type) == 0x12);

struct MaterialParamTable {
    u8 reserved00[0x20] = {};                   // +0x00
    const MaterialParamRecord* pRecords = nullptr;  // +0x20
    u8 reserved28[0x22] = {};                   // +0x28
    u16 count = 0;                              // +0x4a
    u8 pad4c[4] = {};                           // +0x4c
};
static_assert(sizeof(MaterialParamTable) == 0x50);
static_assert(NN_OFFSETOF(MaterialParamTable, pRecords) == 0x20);
static_assert(NN_OFFSETOF(MaterialParamTable, count) == 0x4a);

/// The names of a shading model's render infos and options
struct ShadingInfo {
    u8 reserved00[0x18] = {};                          // +0x00
    const nn::util::ResDic* pRenderInfoDic = nullptr;  // +0x18
    u8 reserved20[8] = {};                             // +0x20
    const nn::util::ResDic* pParamDic = nullptr;       // +0x28: the parameters, in the order of MaterialParamTable
    const nn::util::ResDic* pAttributeDic = nullptr;   // +0x30: the vertex attributes the shape gives the shading model
    const nn::util::ResDic* pSamplerDic = nullptr;     // +0x38: the samplers the material gives it
    const nn::util::ResDic* pOptionDic = nullptr;      // +0x40
};
static_assert(NN_OFFSETOF(ShadingInfo, pParamDic) == 0x28);
static_assert(NN_OFFSETOF(ShadingInfo, pAttributeDic) == 0x30);
static_assert(NN_OFFSETOF(ShadingInfo, pOptionDic) == 0x40);

/// A material's own choices of its shading model's options: switches first, then texts
struct MaterialShadingData {
    static constexpr u16 NoChoice = 0xffff;
    static constexpr u8 NoAttribute = 0xff;
    static constexpr u8 NoSampler = 0xff;
    const ShadingInfo* pInfo = nullptr;                // +0x00
    const nn::util::ResString* const* ppAttributeNames = nullptr;   // +0x08: the shape's names of pAttributeDic's
    const u8* pAttributeIndices = nullptr;             // +0x10: an attribute's name, or NoAttribute; null: in order
    const nn::util::ResString* const* ppSamplerNames = nullptr;   // +0x18: the material's names of pSamplerDic's
    const u8* pSamplerIndices = nullptr;               // +0x20: a sampler's name, or NoSampler; null: in order
    const u32* pSwitches = nullptr;                    // +0x28: a bit per switch
    const nn::util::ResString* const* ppTexts = nullptr;   // +0x30
    const u16* pIndices = nullptr;                     // +0x38: an option's choice, or NoChoice; null: in order
    u8 reserved40[4] = {};                             // +0x40
    u8 firstAttribute = 0;                             // +0x44: of the attributes in pAttributeIndices
    u8 firstSampler = 0;                               // +0x45: of the samplers in pSamplerIndices
    u16 switchCount = 0;                               // +0x46
    u16 firstIndex = 0;                                // +0x48: of the options in pIndices
};
static_assert(NN_OFFSETOF(MaterialShadingData, pSwitches) == 0x28);
static_assert(NN_OFFSETOF(MaterialShadingData, firstAttribute) == 0x44);
static_assert(NN_OFFSETOF(MaterialShadingData, switchCount) == 0x46);
static_assert(NN_OFFSETOF(MaterialShadingData, firstIndex) == 0x48);

/// A sampler of a material's file
struct MaterialSamplerInfo {
    u8 reserved00[0x78] = {};
};

/// A material's file: its render infos (named strings) and samplers
struct MaterialRenderInfos {
    u8 reserved00[0x10] = {};                          // +0x00
    const MaterialShadingData* pShadingData = nullptr; // +0x10
    u8 reserved18[0x10] = {};                          // +0x18
    const MaterialSamplerInfo* pSamplerInfos = nullptr;   // +0x28
    u8 reserved30[8] = {};                             // +0x30
    const nn::util::ResDic* pSamplerDic = nullptr;     // +0x38: null without samplers
    const u8* pValues = nullptr;                       // +0x40: the values' string pointers
    const u16* pValueCounts = nullptr;                 // +0x48: by the dictionary's index
    const u16* pValueOffsets = nullptr;                // +0x50: each info's first value, in bytes
    u8 reserved58[0x38] = {};                          // +0x58
    const u64* pSamplerIds = nullptr;                  // +0x90: the low half a sampler's id
    u8 reserved98[0x18] = {};                          // +0x98

    /// The info's first value; null without one
    const nn::util::ResString* Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(MaterialRenderInfos, pShadingData) == 0x10);
static_assert(NN_OFFSETOF(MaterialRenderInfos, pSamplerDic) == 0x38);
static_assert(NN_OFFSETOF(MaterialRenderInfos, pValues) == 0x40);
static_assert(NN_OFFSETOF(MaterialRenderInfos, pSamplerIds) == 0x90);
static_assert(sizeof(MaterialRenderInfos) == 0xb0);

using ShadingOption = nn::g3d::ResShaderOption;

struct ModelShaderSet;
struct ModelShaderBuffers;
struct ModelResourceModel;

/// What a material gives a pass slot
struct MaterialPassShading {
    static constexpr s8 NoSet = -1;
    s8 assignType = 0;                                 // +0x00: the option gsys_assign_type's choice (ShapeAssignTypes)
    s8 firstSet = NoSet;                               // +0x01: the first of the material's sets that is tried
    s8 reserved02 = 0;                                 // +0x02
};
static_assert(sizeof(MaterialPassShading) == 3);
constexpr s32 ShapeProgramSlots = 23;

/// A material's shading: its options' cached answers and the indices of its parameters
struct MaterialResource {
    u8 reserved00[8] = {};                             // +0x000
    s16 sceneParam = -1;                               // +0x008: the parameter that gets the scene's number, or -1
    u8 reserved0a[2] = {};                             // +0x00a
    s16 viewParam = -1;                                // +0x00c: the per-view parameter's index, or -1
    u8 reserved0e[2] = {};                             // +0x00e
    s16 textureListInfo = -1;                          // +0x010: the render infos that name the textures, or -1
    s16 textureInfoA = -1;                             // +0x012
    s16 textureInfoB = -1;                             // +0x014
    u8 reserved16[2] = {};                             // +0x016
    const MaterialRenderInfos* pRenderInfos = nullptr; // +0x018
    u32 shadingModelCount = 0;                         // +0x020
    u8 reserved24[4] = {};                             // +0x024
    ModelShaderSet* const* ppShadingModels = nullptr;  // +0x028
    u8 reserved30[0x90] = {};                          // +0x030
    const char* pShadingName = nullptr;                // +0x0c0: "Model", "TerrainGround", ...
    u32 shadingNameLength = 0;                         // +0x0c8
    u32 shadingNameHash = 0;                           // +0x0cc: its CRC-32
    u8 reservedd0[0x10] = {};                          // +0x0d0
    u8 depthTest = 0;                                  // +0x0e0: of a custom state
    u8 depthWrite = 0;                                 // +0x0e1
    u8 reservede2[2] = {};                             // +0x0e2
    u32 blends = 0;                                    // +0x0e4
    u32 blendColor[4] = {};                            // +0x0e8
    u8 reservedf8[0x10] = {};                          // +0x0f8
    u8 blend[8][6] = {};                               // +0x108: by the target
    u8 reserved138[0x0c] = {};                         // +0x138
    u8 depthFunc = 0;                                  // +0x144
    u8 reserved145[0x0f] = {};                         // +0x145
    s32 stateId = 0;                                   // +0x154: the same for the same state
    u8 flags158 = 0;                                   // +0x158: bits 0..2 the blend mode: 2 turns the order around
    u8 stateMode = 0;                                  // +0x159: bits 0..2: MaterialStateMode
    u8 polygonState = 0;                               // +0x15a: GroupBits (gsys_JobRecord.h), into the items'
    u8 orderKind = 0;                                  // +0x15b: 0..7: its place in the layer (gsys_ShapeItemBindings.cpp); kFar: a far one
    s8 layer = 0;                                      // +0x15c: from -32
    u8 flags15d = 0;                                   // +0x15d
    u8 reserved15e[2] = {};                            // +0x15e
    u8 flags160 = 0;                                   // +0x160: bits 0..5 the cast options
    u8 flags161 = 0;                                   // +0x161
    u8 reserved162[0x46] = {};                         // +0x162
    const nn::gfx::Buffer* pBlockSource = nullptr;     // +0x1a8: the material block with the file's values
    u8 reserved1b0[0x58] = {};                         // +0x1b0
    u8 flags208 = 0;                                   // +0x208
    u8 flags209 = 0;                                   // +0x209
    u8 reserved20a[0x0a] = {};                         // +0x20a
    s8 textureMember = -1;                             // +0x214: of the named texture's set, or -1
    u8 reserved215 = 0;                                // +0x215
    u8 vertexInputCount = 0;                           // +0x216: the vertex inputs its sets take (ModelShaderSet::index)
    u8 reserved217 = 0;                                // +0x217
    MaterialPassShading passes[ShapeProgramSlots] = {};   // +0x218
    u8 reserved25d[0x268 - 0x25d] = {};                // +0x25d
    static constexpr u8 kFar = 3;
};
static_assert(NN_OFFSETOF(MaterialResource, sceneParam) == 0x08);
static_assert(NN_OFFSETOF(MaterialResource, viewParam) == 0x0c);
static_assert(NN_OFFSETOF(MaterialResource, pRenderInfos) == 0x18);
static_assert(NN_OFFSETOF(MaterialResource, ppShadingModels) == 0x28);
static_assert(NN_OFFSETOF(MaterialResource, pShadingName) == 0xc0);
static_assert(NN_OFFSETOF(MaterialResource, blend) == 0x108);
static_assert(NN_OFFSETOF(MaterialResource, stateId) == 0x154);
static_assert(NN_OFFSETOF(MaterialResource, pBlockSource) == 0x1a8);
static_assert(NN_OFFSETOF(MaterialResource, orderKind) == 0x15b);
static_assert(NN_OFFSETOF(MaterialResource, flags15d) == 0x15d);
static_assert(NN_OFFSETOF(MaterialResource, flags160) == 0x160);
static_assert(NN_OFFSETOF(MaterialResource, flags208) == 0x208);
static_assert(NN_OFFSETOF(MaterialResource, vertexInputCount) == 0x216);
static_assert(NN_OFFSETOF(MaterialResource, passes) == 0x218);
static_assert(sizeof(MaterialResource) == 0x268);

struct MaterialShading {
    u8 reserved00[0x10] = {};                          // +0x00
    const MaterialParamTable* const* ppTable = nullptr;  // +0x10
    u8 reserved18[0x20] = {};                          // +0x18
    const nn::util::ResDic* pSamplerDic = nullptr;     // +0x38: null without samplers
    u8 reserved40[0x20] = {};                          // +0x40
    const s32* pBlockOffsets = nullptr;                // +0x60
    u8 reserved68[0x18] = {};                          // +0x68
    const u32* pSharedMask = nullptr;                  // +0x80
    const MaterialResource* pParams = nullptr;        // +0x88
    u8 reserved90[0x10] = {};                          // +0x90
    u16 index = 0;                                     // +0xa0: in the model
    u8 reserveda2[2] = {};                             // +0xa2
    u16 alwaysWrite = 0;                               // +0xa4
    u8 padA6[2] = {};                                  // +0xa6
};
static_assert(NN_OFFSETOF(MaterialShading, ppTable) == 0x10);
static_assert(NN_OFFSETOF(MaterialShading, pSamplerDic) == 0x38);
static_assert(NN_OFFSETOF(MaterialShading, pBlockOffsets) == 0x60);
static_assert(NN_OFFSETOF(MaterialShading, index) == 0xa0);
static_assert(NN_OFFSETOF(MaterialShading, pSharedMask) == 0x80);
static_assert(NN_OFFSETOF(MaterialShading, pParams) == 0x88);
static_assert(NN_OFFSETOF(MaterialShading, alwaysWrite) == 0xa4);

struct MaterialDirty {
    u32* pShared = nullptr;  // +0x00
    u32* pCopies = nullptr;  // +0x08
    s32 copyCount = 0;       // +0x10
    s32 words = 0;           // +0x14
    s32 reserved18 = 0;      // +0x18
    u8 flags = 0;            // +0x1c
    u8 copyDirty = 0;        // +0x1d
    u8 pad1e[2] = {};        // +0x1e
};
static_assert(sizeof(MaterialDirty) == 0x20);
static_assert(NN_OFFSETOF(MaterialDirty, flags) == 0x1c);

struct MaterialTextureRef;

/// A material's textures: its samplers', and those it takes from the scene
struct MaterialTextures {
    static constexpr u8 HasA = 1u << 0;
    static constexpr u8 HasB = 1u << 1;
    ModelUnit* pModel = nullptr;                // +0x00
    MaterialTextureRef* pRefs = nullptr;        // +0x08: one per sampler
    u16 material = 0;                           // +0x10: its number in the model
    u8 flags = 0;                               // +0x12
    u8 reserved13[5] = {};
    const void* pTextureA = nullptr;            // +0x18
    const void* pTextureB = nullptr;            // +0x20
};
static_assert(NN_OFFSETOF(MaterialTextures, pTextureB) == 0x20);

/// A texture and its view's id
struct MaterialTextureView {
    u8 reserved00[0x90] = {};
    s32 id = -1;                                // +0x90
};
struct MaterialTextureEntry {
    u8 reserved00[0x40] = {};
    const MaterialTextureView* pView = nullptr; // +0x40

    /// The texture's description (pView read as the texture's file data)
    const agl::TexFileData* GetTexture() const { return reinterpret_cast<const agl::TexFileData*>(pView); }
};

struct Material {
    const MaterialShading* pShading = nullptr;  // +0x00
    u8 reserved08[0x08] = {};                   // +0x08
    MaterialDirty dirty{};                      // +0x10
    u8 reserved30[0x10] = {};                   // +0x30
    const void* pBuffers = nullptr;             // +0x40
    u8* pValues = nullptr;                      // +0x48
    const MaterialTextureEntry* const* ppTextures = nullptr;   // +0x50: by the sampler
    u8 reserved58[8] = {};                      // +0x58
    u64 blockSize = 0;                          // +0x60
    MaterialTextures* pTextures = nullptr;      // +0x68
    u8 reserved70[0x10] = {};                   // +0x70

    s32 FindParamIndex(const char* pName) const;
};
static_assert(sizeof(Material) == 0x80);
static_assert(NN_OFFSETOF(Material, dirty) == 0x10);
static_assert(NN_OFFSETOF(Material, pValues) == 0x48);
static_assert(NN_OFFSETOF(Material, blockSize) == 0x60);

struct ModelUnitParams;
struct PassMaterialSet;
struct ModelLodBlock;       // gsys_ModelViews.h
struct ModelInstanceSet;    // gsys_ModelViews.h
struct QueryBlock;          // gsys_ModelViews.h
struct SceneLodSettings;    // gsys_ModelViews.h
struct ShapeListItem;       // gsys_DrawList.h
struct ModelInstancing;     // gsys_ModelItems.h
struct SetupAllocContext;
struct SubmeshRun;          // gsys_DrawList.h
struct ModelManagerLink;    // gsys_ShapeCull.h
struct ShapeViewLocals;     // gsys_ShapeCull.h
struct ModelView;           // gsys_ModelViews.h
struct ModelCubeFaceSet;    // gsys_ModelViews.h
class RenderPipeline;       // gsys_RenderPipeline.h
struct ShapeSphere;         // gsys_ShapeCull.h
struct AnimController;      // gsys_ShapeCull.h

constexpr u32 ModelDirtyCopiesShift = 7u;
constexpr u32 ModelDirtyCopiesMask = 7u << ModelDirtyCopiesShift;
constexpr s32 NoMaterialParam = -1;

/// The state of a shape's block copies ([unit+0x160] + 0x10 k)
struct ShapeCopyRecord {
    u64 dirty = 0;                            // +0x00: the members a copy still needs (ShapeMemberTable's bits)
    u8 copyMask = 0;                          // +0x08: the copies whose instance list is out of date
    u8 pad09[7] = {};                         // +0x09
};
static_assert(sizeof(ShapeCopyRecord) == 0x10);

/// ModelUnitBase::flags16
enum class ModelUnitFlag16 : u8 {
    None = 0,
    Visible = 1u << 0,
};
NN_UTIL_ENUM_FLAGS(ModelUnitFlag16)

/// The fields of a model's unit in front of its event handler
struct ModelUnitBase {
    virtual ~ModelUnitBase() = default;

    static constexpr u16 State_SceneChanged = 1u << 6;
    static constexpr u16 PlacementFlag_Offset = 1u << 8;
    static constexpr u16 PlacementFlag_Translation = 1u << 11;


    u32 viewMask = 0;                         // +0x008: the views it is in; 0: it has no sphere to update
    u32 viewResult = 0;                       // +0x00c
    u16 cullFlags = 0;                        // +0x010
    u16 state = 0;                            // +0x012
    u16 ring = 0;                             // +0x014
    ModelUnitFlag16 flags16 = ModelUnitFlag16::None;  // +0x016
    u8 lodCount = 0;                          // +0x017
    u32 frame = 0;                            // +0x018: the frame its blocks were last updated in
    s32 baseItemCount = 0;                    // +0x01c: the items it draws of its own
    s32 drawItemCount = 0;                    // +0x020: with its shape items and its instances (the groups sort by it)
    u16 shapeIndexCount = 0;                  // +0x024
    u8 reserved26[0x02] = {};                 // +0x026
    u32 serial = 0;                           // +0x028: into its shape blocks
    u8 reserved2c[0x04] = {};                 // +0x02c
    const u16* pShapeIndices = nullptr;       // +0x030
    PassMaterialSet* pMaterialSet = nullptr;  // +0x038
    ModelLodBlock* pLodBlocks = nullptr;      // +0x040: one per view
    ModelInstanceSet* pInstanceSet = nullptr;  // +0x048
    QueryBlock* pQueryBlock = nullptr;        // +0x050
    QueryBlock* pPreviousQueryBlock = nullptr;  // +0x058: a pass can draw by its counts (meaning a guess)
    f32* pSphere = nullptr;                   // +0x060: its own (inlineSphere) or another's
    f32 inlineSphere[4] = {};                 // +0x068
    const ModelUnitParams* pParams = nullptr;  // +0x078
    ModelManagerLink* pManager = nullptr;     // +0x080: null: the model is in no shadow list
    const SceneLodSettings* pLodOwner = nullptr;   // +0x088
};
static_assert(sizeof(ModelUnitBase) == 0x90);

/// A model's unit: the engine's model object, its event handler at +0x90
struct GUEST_CLASS(vt_model_unit) ModelUnit : ModelUnitBase, ModelEventHandler {
    u8 reserveda0[0x38] = {};                 // +0x0a0: the rest of the listener's delegate among it
    u8 animTarget[0x18] = {};                 // +0x0d8: what its animations are applied to (AnimItem::Apply)
    u8 viewCount = 0;                         // +0x0f0
    u8 billboard = 0;                         // +0x0f1
    u8 reservedf2[0x02] = {};                 // +0x0f2
    u16 shapeCount = 0;                       // +0x0f4
    u16 materialCount = 0;                    // +0x0f6
    const nn::g3d::SkeletonObj* pSkeleton = nullptr;   // +0x0f8
    nn::g3d::ShapeObj* pShapeEntries = nullptr;   // +0x100
    Material* pMaterials = nullptr;           // +0x108
    Material* const* ppMaterials = nullptr;   // +0x110
    ShapeSphere* pSphereAccumulator = nullptr;  // +0x118: its shapes' spheres' union
    u8 reserved120[0x30] = {};                // +0x120
    u8 modelFlags = 0;                        // +0x150
    u8 reserved151[0x07] = {};                // +0x151
    ShapeListItem* const* ppShapes = nullptr;  // +0x158
    ShapeCopyRecord* pShapeRecords = nullptr;  // +0x160
    AnimController* pAnim = nullptr;          // +0x168
    const void* pPartVtable = nullptr;        // +0x170: a part's table (engine::pModelUnitVtable170, two slots; meaning unknown)
    u8 reserved178[0x18] = {};                // +0x178
    agl::GPUMemAddress blockMemory{};         // +0x190: its model object's blocks' GPU memory (its block: pBlock)
    nn::gfx::MemoryPool blockPool{};          // +0x1b0: a view of that memory's pool
    f32 offset[3] = {};                       // +0x2d0
    u8 reserved2dc[0x10] = {};                // +0x2dc
    f32 translation[3] = {};                  // +0x2ec
    u32 lodMask = 0;                          // +0x2f8
    u16 placementFlags = 0;                   // +0x2fc
    u8 pad2fe[2] = {};                        // +0x2fe
    u8 hasTextures = 0;                       // +0x300: bit 0: a material has a texture of the scene's (as SetupUnit)
    u8 pad301[7] = {};                        // +0x301

    static constexpr u8 Billboard_Model = 1;

    /// Its model object (nn::g3d's, from +0x0d8 to +0x158: viewCount, shapeCount and the others among it)
    nn::g3d::ModelObj& GetModelObj() { return *reinterpret_cast<nn::g3d::ModelObj*>(animTarget); }

    // (the game's virtual functions gsys::InitModelUnit calls on the unit it makes)
    /// The instance set of the request and its shapes' items (model_unit_instanced_items_create)
    GUEST_VIRTUAL(0x20) void CreateInstancedItems(const ModelInstancing* pInstancing, SetupAllocContext* pContext);
    /// A run buffer for one view's items (model_unit_run_buffer_alloc)
    GUEST_VIRTUAL(0x208) SubmeshRun* AllocViewRunBuffer(sead::Heap* pAllocator);
    /// Its LOD count (lodCount)
    GUEST_VIRTUAL(0x250) void SetLodCount(s32 count);
    /// Told it is made in its group (gsys::SetUpModelGroup; the model unit's does nothing)
    GUEST_VIRTUAL(0x280) void OnMadeInGroup();
    /// Its model object is made: the object's callbacks set
    GUEST_VIRTUAL(0x288) void OnModelObjMade();
    /// Its place in the world: the root's rows and its scale (model_world_matrix_set)
    GUEST_VIRTUAL(0x298) void SetWorldMatrix(const f32* pRows, const f32* pScale);
    /// The item of shape k, made (shape_item_create_default)
    GUEST_VIRTUAL(0x318) ShapeListItem* CreateShapeItem(s32 k, sead::Heap* pAllocator);

    /// The model's name
    GUEST_VIRTUAL(0x28) const char* GetName() const;
    /// Its count of materials, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0xc8, GetMaterialCountOwn) s32 GetMaterialCount() const;
    /// A material's name
    GUEST_VIRTUAL(0xd8) const char* GetMaterialName(s32 material) const;
    /// A material's parameter by name, NoMaterialParam without one, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0xe0, FindMaterialParamOwn) s32 FindMaterialParam(s32 material, const char* const* ppName) const;
    /// The class's own: gsys::ModelUnit::FindMaterialParamOwn
    s32 FindMaterialParamOwn(s32 material, const char* const* ppName) const { return GetMaterial(material)->FindParamIndex(*ppName); }
    /// A material's parameter written, every copy of the material blocks out of date, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x128, SetMaterialParamFloatOwn) void SetMaterialParamFloat(s32 material, s32 param, f32 value);
    GUEST_VIRTUAL_DEFAULT(0x158, SetMaterialParamFloat4Own)
    void SetMaterialParamFloat4(s32 material, s32 param, const nn::util::Float4& value);
    GUEST_VIRTUAL_DEFAULT(0x168, SetMaterialParamColorOwn)
    void SetMaterialParamColor(s32 material, s32 param, const nn::util::Float4& value);
    /// The class's own: gsys::ModelUnit::SetMaterialParamFloatOwn, ..Float4Own, ..ColorOwn
    void SetMaterialParamFloatOwn(s32 material, s32 param, f32 value);
    void SetMaterialParamFloat4Own(s32 material, s32 param, const nn::util::Float4& value);
    void SetMaterialParamColorOwn(s32 material, s32 param, const nn::util::Float4& value);
    /// The parameter of every material that has it
    void SetMaterialParams(const char* pName, f32 value);
    void SetMaterialParams(const char* pName, const nn::util::Float4& value);
    /// A material's setting +0x1c8 (meaning U; the build sets 0 for each material of the scene's material unit)
    GUEST_VIRTUAL(0x1c8) void SetMaterialUnk1c8(s32 index, u32 value);
    /// The class's own: gsys::ModelUnit::GetMaterialCountOwn
    s32 GetMaterialCountOwn() const { return materialCount; }
    /// Its count of shape items, as a count (GetShapeItemCount)
    s32 GetShapeCount() const { return static_cast<s32>(GetShapeItemCount()); }
    /// Its shape item k, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x1f0, GetShapeItemOwn) ShapeListItem* GetShapeItem(s32 k) const;
    /// The class's own: gsys::ModelUnit::GetShapeItemOwn
    ShapeListItem* GetShapeItemOwn(s32 k) const { return ppShapes[k]; }
    /// Whether GetShapeItem is the class's own (the cull asks for the next item ahead otherwise)
    GUEST_VIRTUAL_IS(0x1f0, gsys::ModelUnit::GetShapeItemOwn) bool HasOwnShapeItemGetter() const;
    bool HasInlineSphere() const { return pSphere == inlineSphere; }

    // (the game's virtual functions libs calls on the engine's units: its skeleton's bones and its scale)
    GUEST_VIRTUAL(0x30) s32 GetBoneCount() const;
    GUEST_VIRTUAL(0x40) s32 FindBone(const char* const* ppName) const;   // -1: none
    GUEST_VIRTUAL(0x78) void CalcBoneWorldMatrix(nn::util::MatrixRowMajor4x3f* pOut, s32 bone) const;   // model_bone_world_matrix_get
    /// A material's view parameter in a view (its shading's view parameter, the view's component; 1 without one),
    /// devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x190, GetViewParamOwn) f32 GetViewParam(s32 material, s32 view) const;
    /// The class's own: gsys::ModelUnit::GetViewParamOwn
    GUEST_REPLACE() f32 GetViewParamOwn(s32 material, s32 view) const;
    /// A material's view parameter in a view set: true when that changed it, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x198, SetViewParamOwn) bool SetViewParam(s32 material, s32 view, f32 value);
    /// The class's own: gsys::ModelUnit::SetViewParamOwn (SetUnitViewParamDefault)
    GUEST_REPLACE() bool SetViewParamOwn(s32 material, s32 view, f32 value);
    /// Its count of views, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x228, GetViewCountOwn) s32 GetViewCount() const;
    /// The class's own: gsys::ModelUnit::GetViewCountOwn
    s32 GetViewCountOwn() const { return viewCount; }
    /// Its count of shape items (a model without shapes: of its own items), as the record loop reads it
    GUEST_VIRTUAL_DEFAULT(0x1e8, GetShapeItemCountOwn) u32 GetShapeItemCount() const;
    /// The class's own: gsys::ModelUnit::GetShapeItemCountOwn
    u32 GetShapeItemCountOwn() const { return shapeCount; }
    Material* GetMaterial(s32 index) const {
        return ppMaterials ? ppMaterials[index] : (pMaterials + index);
    }
    /// Its material's shading's options
    const MaterialResource& GetMaterialResource(s32 material) const { return *GetMaterial(material)->pShading->pParams; }
    /// State bit bit of a material as its shading asks for it (bit 0 of the answer: the game's overrides return a bool,
    /// whose other bits mean nothing); bits without an option keep their state, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x230, GetMaterialStateOptionOwn) u32 GetMaterialStateOption(s32 material, u32 bit) const;
    /// The class's own: gsys::ModelUnit::GetMaterialStateOptionOwn
    GUEST_REPLACE() u32 GetMaterialStateOptionOwn(s32 material, u32 bit) const;
    /// Variant flag flag of a material in a view (bit 0 of the answer, as GetMaterialStateOption): flags 0 and 1 as its
    /// shading asks for them, the others the view entry's, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x238, GetMaterialViewFlagOwn) u32 GetMaterialViewFlag(s32 material, u32 flag, s32 view) const;
    /// The class's own: gsys::ModelUnit::GetMaterialViewFlagOwn
    GUEST_REPLACE() u32 GetMaterialViewFlagOwn(s32 material, u32 flag, s32 view) const;
    /// Its shape k's material, devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x200, GetShapeMaterialIndexOwn) s32 GetShapeMaterialIndex(s32 k) const;
    /// The class's own: gsys::ModelUnit::GetShapeMaterialIndexOwn
    GUEST_REPLACE() s32 GetShapeMaterialIndexOwn(s32 k) const;
    /// A material's flags and state class from its shading, the material listener told (true)
    GUEST_VIRTUAL(0x2d0) bool SetupMaterial(s32 material, sead::Heap* pAllocator);
    /// The model unit's: gsys::ModelUnit::SetupMaterialOwn
    GUEST_REPLACE() bool SetupMaterialOwn(s32 material, sead::Heap* pAllocator);

    // ---- the cull's (gsys::CullModel), devirtualized as it does it ----
    /// The model as the class of the type object (sead's run-time cast): itself, or null
    GUEST_VIRTUAL_DEFAULT(0x0, CastOwn) const ModelUnit* Cast(const void* pType) const;
    /// The class's own: gsys::ModelUnit::CastOwn (the model unit's type object or its base's)
    const ModelUnit* CastOwn(const void* pType) const;
    /// The model as the placement model the instance set's matrix mode is read from (Cast to the model unit's type)
    const ModelUnit* AsPlacementModel() const;
    /// The scale of the instance set's rows (pRows: the set's +0x40), the three columns' factors into pScale
    GUEST_VIRTUAL(0x68) void GetInstanceSetScale(const f32* pRows, f32* pScale, u32 unk) const;
    /// Its cube cull: its shapes' records for the faces its box (or sphere) is seen in
    GUEST_VIRTUAL_DEFAULT(0x258, CullCubeFacesOwn) u32 CullCubeFaces(ModelCubeFaceSet& set, bool viewTests);
    /// The class's own: gsys::ModelUnit::CullCubeFacesOwn
    u32 CullCubeFacesOwn(ModelCubeFaceSet& set, bool viewTests);
    /// Its animations' step (the controller's three lists)
    GUEST_VIRTUAL_DEFAULT(0x2a0, StepAnimOwn) void StepAnim(const RenderPipeline& pipeline, u32 flags,
                                                                             u32 viewMask, const ModelView* pViews,
                                                                             u32 viewCount);
    /// The class's own: gsys::ModelUnit::StepAnimOwn, on the pipeline's clock step
    void StepAnimOwn(const RenderPipeline& pipeline, u32 flags, u32 viewMask, const ModelView* pViews, u32 viewCount);
    /// Its blocks' update for the views (the billboard and LOD words, the units, the shapes' lists, the materials)
    GUEST_VIRTUAL(0x2a8) void UpdateBlocks(const RenderPipeline& pipeline, const ModelView* pViews, s32 count);
    /// Whether UpdateBlocks is the class's own, model_unit_blocks_update (the cull runs it inline then)
    GUEST_VIRTUAL_IS(0x2a8, model_unit_blocks_update) bool HasOwnBlocksUpdate() const;
    /// The update before the blocks' (once, when the state asks for it)
    GUEST_VIRTUAL(0x2b0) void PreUpdate(const RenderPipeline& pipeline);
    /// Its shapes' world spheres and boxes, their union its sphere
    /// The box around its shapes; min above max without one (model_bounds_get)
    GUEST_VIRTUAL(0x2f0) void GetBounds(sead::BoundBox3f* pBox, u32 unk) const;
    GUEST_VIRTUAL_DEFAULT(0x2e8, UpdateShapeSpheresOwn) void UpdateShapeSpheres();
    /// The class's own: gsys::ModelUnit::UpdateShapeSpheresOwn
    void UpdateShapeSpheresOwn();
    /// Its own sphere (not another's) is out of date
    bool NeedsShapeSpheres() const;
    /// Its units' update: the shapes' placement members, the skeleton's palette and the world units
    GUEST_VIRTUAL_DEFAULT(0x320, UpdateUnitsOwn) void UpdateUnits();
    /// The class's own: gsys::ModelUnit::UpdateUnitsOwn
    void UpdateUnitsOwn();
    /// Told when its group takes it out (ModelGroup::Clear), devirtualized as the game does it
    GUEST_VIRTUAL_DEFAULT(0x290, OnRemovedOwn) void OnRemoved();
    /// The class's own: gsys::ModelUnit::OnRemovedOwn
    void OnRemovedOwn() {}   // engine: empty (f_80809a40)
};
static_assert(sizeof(ModelUnit) == 0x308);   // gsys::InitSceneStages allocates 0x308 for model_unit_construct
static_assert(NN_OFFSETOF(ModelUnit, hasTextures) == 0x300);
static_assert(NN_OFFSETOF(ModelUnit, viewResult) == 0x00c);
static_assert(NN_OFFSETOF(ModelUnit, cullFlags) == 0x010);
static_assert(NN_OFFSETOF(ModelUnit, state) == 0x012);
static_assert(NN_OFFSETOF(ModelUnit, ring) == 0x014);
static_assert(NN_OFFSETOF(ModelUnit, lodCount) == 0x017);
static_assert(NN_OFFSETOF(ModelUnit, frame) == 0x018);
static_assert(NN_OFFSETOF(ModelUnit, shapeIndexCount) == 0x024);
static_assert(NN_OFFSETOF(ModelUnit, pShapeIndices) == 0x030);
static_assert(NN_OFFSETOF(ModelUnit, pMaterialSet) == 0x038);
static_assert(NN_OFFSETOF(ModelUnit, pLodBlocks) == 0x040);
static_assert(NN_OFFSETOF(ModelUnit, pInstanceSet) == 0x048);
static_assert(NN_OFFSETOF(ModelUnit, pQueryBlock) == 0x050);
static_assert(NN_OFFSETOF(ModelUnit, pSphere) == 0x060);
static_assert(NN_OFFSETOF(ModelUnit, inlineSphere) == 0x068);
static_assert(NN_OFFSETOF(ModelUnit, pParams) == 0x078);
static_assert(NN_OFFSETOF(ModelUnit, pManager) == 0x080);
static_assert(NN_OFFSETOF(ModelUnit, pLodOwner) == 0x088);
static_assert(NN_OFFSETOF(ModelUnit, pDelegateObject) == 0x098);
static_assert(NN_OFFSETOF(ModelUnit, billboard) == 0x0f1);
static_assert(NN_OFFSETOF(ModelUnit, shapeCount) == 0x0f4);
static_assert(NN_OFFSETOF(ModelUnit, materialCount) == 0x0f6);
static_assert(NN_OFFSETOF(ModelUnit, pSkeleton) == 0x0f8);
static_assert(NN_OFFSETOF(ModelUnit, pShapeEntries) == 0x100);
static_assert(NN_OFFSETOF(ModelUnit, pMaterials) == 0x108);
static_assert(NN_OFFSETOF(ModelUnit, ppMaterials) == 0x110);
static_assert(NN_OFFSETOF(ModelUnit, viewMask) == 0x008);
static_assert(NN_OFFSETOF(ModelUnit, pSphereAccumulator) == 0x118);
static_assert(NN_OFFSETOF(ModelUnit, pAnim) == 0x168);
static_assert(NN_OFFSETOF(ModelUnit, modelFlags) == 0x150);
static_assert(NN_OFFSETOF(ModelUnit, ppShapes) == 0x158);
static_assert(NN_OFFSETOF(ModelUnit, pShapeRecords) == 0x160);
static_assert(NN_OFFSETOF(ModelUnit, offset) == 0x2d0);
static_assert(NN_OFFSETOF(ModelUnit, pPartVtable) == 0x170);
static_assert(NN_OFFSETOF(ModelUnit, blockMemory) == 0x190);
static_assert(NN_OFFSETOF(ModelUnit, blockPool) == 0x1b0);
static_assert(NN_OFFSETOF(ModelUnit, translation) == 0x2ec);
static_assert(NN_OFFSETOF(ModelUnit, lodMask) == 0x2f8);
static_assert(NN_OFFSETOF(ModelUnit, placementFlags) == 0x2fc);


// ---- Pass bits, variant flags, cascade masks --------------------------------

struct PassUnit;
struct PassShape;

namespace ShadowQualityFlag {
constexpr u32 ThreeCascades = 1u << 8;
constexpr u32 OptionNoCast = 1u << 12;
constexpr u32 PerShape = 1u << 20;
constexpr u32 PerShapeClass1 = 1u << 22;
constexpr u32 PerShapeBox = 1u << 24;
}  // namespace ShadowQualityFlag

constexpr u8 ShadowQualityFarActors = 1u << 0;
constexpr s32 QualityCascadeCount = 4;

struct ShadowQuality {
    u8 unk20 = 0;
    u32 flags = 0;
    f32 minExtent[QualityCascadeCount] = {};
    f32 minRatio[QualityCascadeCount] = {};
    u8 flags8a = 0;
};

namespace MaterialState {
constexpr u32 CastMask = 0x3u;
constexpr u32 Cast0 = 1u << 0;
constexpr u32 Cast1 = 1u << 1;
constexpr u32 CubeMap = 1u << 2;      // drawn into the cube maps
constexpr u32 SkipCascades = 1u << 3;
constexpr u32 SoftEdgeBlend = 1u << 5;
constexpr u32 Fade = 1u << 22;
constexpr u32 DrawClear = 0xau;
constexpr u32 Summary20 = 0xcu;
constexpr s32 Summary2Bit = 4;
constexpr s32 SummaryExcludedBit = 6;
constexpr s32 CasterClassBit = 12;
constexpr s32 Summary40Bit = 24;
}  // namespace MaterialState

namespace MaterialFlag {
constexpr u32 Summary8 = 1u << 0;
constexpr u32 Rebuild = 1u << 1;
constexpr u32 PositiveParam = 1u << 2;
constexpr u32 Summary10 = 1u << 3;
constexpr s32 PassFirstBit = 6;   // bits 6..17: the special passes a material asks for
constexpr s32 PassLastBit = 17;
constexpr u32 InnerMaterial = 1u << 6;
constexpr u32 WaterVolume = 1u << 7;
constexpr u32 WaterVolumeSurface = 1u << 8;
constexpr u32 IndirectAfterOpa = 1u << 9;
constexpr u32 InnerMaterialProbe = 1u << 10;
constexpr u32 IndirectWaterCopyFull = 1u << 11;
constexpr u32 IndirectXluCopyFull = 1u << 12;
constexpr u32 SpecialBehave4 = 1u << 13;
constexpr u32 SpecialBehave4SoftEdge = 1u << 14;
constexpr u32 SpecialBehave5 = 1u << 15;
}  // namespace MaterialFlag

/// MaterialSetEntry::passFlags
namespace MaterialPassFlag {
constexpr u16 NoCast = 1u << 1;      // the model is a caster of the local shadow alone
constexpr u16 Occluder = 1u << 2;
constexpr u16 SmallViewList = 1u << 3;   // in the small views' shape list (ModelGroup::SetSmallViewList)
constexpr u16 WaterVolume = 1u << 4;
constexpr u16 Translucent = 1u << 5; // the model fades
constexpr u16 Unk6 = 1u << 6;
}  // namespace MaterialPassFlag

struct MaterialSetEntry {
    /// The bits of groupId the material groups are told apart by
    static constexpr u16 GroupIdMask = 0x1fff;

    u32 state = 0;         // +0x00
    u32 flags = 0;         // +0x04
    u32 passBits = 0;      // +0x08
    u16 groupId = 0;       // +0x0c
    u16 passFlags = 0;     // +0x0e
    u8 stateClass = 0;     // +0x10
    u8 viewMask = 0;       // +0x11
    u8 cascadeMask = 0;    // +0x12
    u8 pad13 = 0;          // +0x13
};
static_assert(sizeof(MaterialSetEntry) == 0x14);
static_assert(NN_OFFSETOF(MaterialSetEntry, passBits) == 0x08);
static_assert(NN_OFFSETOF(MaterialSetEntry, passFlags) == 0x0e);
static_assert(NN_OFFSETOF(MaterialSetEntry, stateClass) == 0x10);
static_assert(NN_OFFSETOF(MaterialSetEntry, cascadeMask) == 0x12);

namespace ViewEntryFlag {
constexpr u32 CastMask = 0x3u;
constexpr s32 ParamCast = 0;
constexpr s32 FarCast = 1;
constexpr s32 DrawClearBit = 1;
constexpr s32 Pass0Bit = 2;
constexpr s32 PassBit2Bit = 3;
constexpr s32 TranslucentBit = 4;
constexpr s32 PassFirstBit = 5;
constexpr s32 PassLastBit = 16;
}  // namespace ViewEntryFlag

namespace CastBits {
constexpr u8 CascadeMask = 0xfu;
constexpr u8 StaticCast = 0x10u;
constexpr u8 Cascades = 0x20u;
}  // namespace CastBits

struct MaterialViewEntry {
    u32 flags = 0;       // +0x00
    u8 drawFlags = 0;    // +0x04
    u8 castBits = 0;     // +0x05
    u8 pad06[2] = {};    // +0x06
    u32 passBits = 0;    // +0x08
};
static_assert(sizeof(MaterialViewEntry) == 0x0c);
static_assert(NN_OFFSETOF(MaterialViewEntry, drawFlags) == 0x04);
static_assert(NN_OFFSETOF(MaterialViewEntry, castBits) == 0x05);
static_assert(NN_OFFSETOF(MaterialViewEntry, passBits) == 0x08);

constexpr u8 MaterialSetRebuildFlag = 1u << 0;
constexpr s32 AllViews = -1;

struct ShapeListRecord;   // gsys_DrawList.h

struct ShapeListQueue {
    ShapeListRecord** ppRecords = nullptr;  // +0x00
    u16 count = 0;                          // +0x08
    u16 capacity = 0;                       // +0x0a
    u8 pad0c[4] = {};                       // +0x0c

    u16 size() const { return count; }
    bool empty() const { return count == 0; }
    void pushBack(ShapeListRecord* pRec) { ppRecords[count++] = pRec; }
    ShapeListRecord** begin() { return ppRecords; }
    ShapeListRecord** end() { return ppRecords + count; }
    ShapeListRecord* const* begin() const { return ppRecords; }
    ShapeListRecord* const* end() const { return ppRecords + count; }
};
static_assert(sizeof(ShapeListQueue) == 0x10);
static_assert(NN_OFFSETOF(ShapeListQueue, count) == 0x08);

namespace ShapeQueue {
constexpr s32 kCount = 6;
constexpr s32 kOpaque = 0;
constexpr s32 kXlu = 1;
constexpr s32 kReflectionOpaque = 2;
constexpr s32 kReflectionXlu = 3;
constexpr s32 kShadow = 4;
constexpr s32 kZPrePassAlt = 5;
}  // namespace ShapeQueue

namespace ShapeViewCacheFlag {
constexpr u8 kRebuild = 1u << 0;
}  // namespace ShapeViewCacheFlag

struct ShapeViewCache {
    ShapeListRecord* pRecords = nullptr;       // +0x00
    ShapeListQueue queues[ShapeQueue::kCount];  // +0x08
    u64 key = 0;                               // +0x68
    u32 word = 0;                              // +0x70
    u8 flags = 0;                              // +0x74
    u8 pad75[3] = {};                          // +0x75
};
static_assert(sizeof(ShapeViewCache) == 0x78);
static_assert(NN_OFFSETOF(ShapeViewCache, queues) == 0x08);
static_assert(NN_OFFSETOF(ShapeViewCache, key) == 0x68);
static_assert(NN_OFFSETOF(ShapeViewCache, word) == 0x70);
static_assert(NN_OFFSETOF(ShapeViewCache, flags) == 0x74);

struct PassMaterialSet {
    ShapeViewCache* pViewCaches = nullptr;  // +0x00: one per view
    MaterialSetEntry* pMaterials = nullptr; // +0x08
    MaterialViewEntry* pViews = nullptr;    // +0x10
    u32 queuesUsed = 0;                     // +0x18: a bit per queue its shapes are in
    u16 materialCount = 0;                  // +0x1c
    u16 shapeCount = 0;                     // +0x1e
    u8 viewCount = 0;                       // +0x20
    u8 flags = 0;                           // +0x21
    u8 cameraIndex = 0;                     // +0x22
    u8 lodBias = 0;                         // +0x23
    u32 summary = 0;                        // +0x24
    u16 recordCount = 0;                    // +0x28: of each view's cache
    u16 passFlagsAny = 0;                   // +0x2a
    u32 cullBits = 0;                       // +0x2c
    u8 cascadeMaskAny = 0;                  // +0x30
    u8 layerMask = 0;                       // +0x31: the layers the model is in
    u8 pad32[6] = {};                       // +0x32

    static constexpr s32 RecordsPerShape = 4;

    /// Every view's cached queues are built again
    void RebuildViewCaches() {
        for (u32 v = 0; v < viewCount; ++v) pViewCaches[v].flags |= ShapeViewCacheFlag::kRebuild;
    }
};
static_assert(sizeof(PassMaterialSet) == 0x38);
static_assert(NN_OFFSETOF(PassMaterialSet, materialCount) == 0x1c);
static_assert(NN_OFFSETOF(PassMaterialSet, viewCount) == 0x20);
static_assert(NN_OFFSETOF(PassMaterialSet, flags) == 0x21);
static_assert(NN_OFFSETOF(PassMaterialSet, cameraIndex) == 0x22);
static_assert(NN_OFFSETOF(PassMaterialSet, lodBias) == 0x23);
static_assert(NN_OFFSETOF(PassMaterialSet, summary) == 0x24);
static_assert(NN_OFFSETOF(PassMaterialSet, passFlagsAny) == 0x2a);
static_assert(NN_OFFSETOF(PassMaterialSet, cullBits) == 0x2c);
static_assert(NN_OFFSETOF(PassMaterialSet, cascadeMaskAny) == 0x30);
static_assert(NN_OFFSETOF(PassMaterialSet, layerMask) == 0x31);

namespace MaterialShadowOption {
constexpr u16 AllCascades = 1u << 0;
constexpr u16 LastOnly = 1u << 1;
constexpr u16 NotLast = 1u << 2;
constexpr u16 FarMaterial = 1u << 3;
constexpr u16 NoCast = 1u << 4;
constexpr u16 ModelShading = 1u << 5;
constexpr u16 FarModelMaterial = FarMaterial | ModelShading;
}  // namespace MaterialShadowOption

/// What the info keeps per material (0xc bytes)
struct ModelInfoRecord {
    f32 stunRatio = 1.0f; // +0x00: the material's part of the actor's (ModelGroup::SetStunRatio)
    u32 reserved04 = 0;   // +0x04
    u16 flags = 0;        // +0x08: MaterialShadowOption and the bits below
    u8 pad0a[2] = {};     // +0x0a
    static constexpr u32 CastShift = 12;               // two bits: view 0's cast flags before SetModelLocalShadowLight
    static constexpr u16 CastField = 3u << CastShift;
    static constexpr u16 WaterBehave = 1u << 6;        // o_special_material_behave 2 with o_water_type 1
    static constexpr u16 SpecialBehave5 = 1u << 7;
    static constexpr u16 OtherShadowBias = SpecialBehave5;   // the local shadow's casters take its other bias pair
    static constexpr u16 SpecialBehave7 = 1u << 8;
    static constexpr u16 OccluderAllowed = 1u << 9;
    static constexpr u16 Occluder = 1u << 10;   // set with the item's OccluderSubmeshes
    static constexpr u16 DeformShadowOnly = 1u << 11;
    static constexpr u16 SmallViewOnly = 1u << 14;   // in the small views' shape list and in no other
};
static_assert(sizeof(ModelInfoRecord) == 0x0c);
static_assert(NN_OFFSETOF(ModelInfoRecord, flags) == 0x08);

/// ModelInfo::flags
namespace ModelInfoFlag {
constexpr u32 LodTables = 1u << 0;              // WriteModelLodTables runs (without InvalidShapeLod)
constexpr u32 ControllerCoefficients = 1u << 6;   // startCoefficient and maxLevelScale are the controller's
constexpr u32 ActorFlags = 0x23u;           // SetModelActorInfo starts by clearing these
constexpr u32 LightTimeTable = 1u << 3;      // the model has a light time table
constexpr u32 LightTimeTableOff = 1u << 10;  // ... that is off: the actor is hidden
constexpr u32 LodRamp = 1u << 5;            // the LOD distance from the ramp instead of the size
constexpr u32 AllCascades = 1u << 7;
constexpr u32 AppearWithGlassTruth = 1u << 15;   // its IsAppearWithGlassTruth: the materials fade, p_shadow_alpha 0
constexpr u32 HasActorSwitches = 1u << 11;  // the actor's switches were taken
constexpr u32 DisappearWithGlassTruth = 1u << 14;   // the row's IsDisappearWithGlassTruth
constexpr u32 PassFlag0 = 0xc000u;          // every material's pass flags get bit 0
constexpr u32 ForceDepthShadow = 1u << 13;  // the ActorInfo's IsForceEnableStaticDepthShadow
constexpr u32 MaterialState24 = 1u << 16;   // the materials take MaterialState::Summary40Bit (meaning unknown)
constexpr u32 WaterBehave = 1u << 17;       // a WaterBehave material and no water volume
constexpr u32 WaterVolume = 1u << 18;       // a water volume material
constexpr u32 BakeCaster = 1u << 19;        // the ActorInfo's IsBakeCaster
constexpr u32 FarActor = 1u << 20;          // the ActorInfo's IsFarActor: every shape item is far
constexpr u32 Far = 1u << 21;               // a model large enough to be drawn far away
constexpr u32 CubeMapLod = 1u << 22;        // user data "has_only_cube_map_lod": the last LOD is the cube map's
constexpr u32 Handheld1080 = 1u << 23;      // user data "lod_ignore_low_resolutions_for_handheld"
constexpr u32 FovyRule = 1u << 24;          // user data "lod_ignore_fovy_scale_timeline"
constexpr u32 ForceIndoor = 1u << 25;       // the ActorInfo's: p_force_indoor / p_force_outdoor
constexpr u32 ForceOutdoor = 1u << 26;
constexpr u32 EnvRecord13 = 1u << 27;       // the environment record's kind is 13 (meaning unknown)
constexpr u32 InvalidShapeLod = 1u << 29;   // the row's IsInvalidShapeLod
constexpr u32 Unk30 = 1u << 30;             // the second set flags are left (meaning unknown)
constexpr u32 Attachment = 1u << 4;         // an actor of the model has environment objects
constexpr u32 SpecialBehave7 = 1u << 31;    // a SpecialBehave7 material
}  // namespace ModelInfoFlag

constexpr u32 MaxDeviationLods = 15u;

namespace ModelLodKind {
constexpr u8 Kind0 = 0;
constexpr u8 Kind1 = 1;
constexpr u8 Kind2 = 2;
constexpr u8 Kind3 = 3;
constexpr u32 Count = 4u;
constexpr u8 Skinned = Kind1;      // some shape's vertices take two bones or more
constexpr u8 SkinnedMany = Kind2;  // more than four
constexpr u8 NoDeviation = Kind3;  // the deviations are not used
}  // namespace ModelLodKind

/// ModelInfo::flags8c
enum class ModelInfoCastFlag : u32 {
    None = 0,
    // the model goes into the local shadow's casters' list of its second gate (LocalShadowManager::AddCastersByModeC); cleared after the stored maps drew
    CastersByModeC = 1u << 0,
    Unk1 = 1u << 1,
};
NN_UTIL_ENUM_FLAGS(ModelInfoCastFlag)

/// The model unit's info ([[unit+0x78]+0x18]): the ActorInfo row's and the model file's user data the setup, the LOD
/// choice and the cascade masks read. The defaults are its constructor's.
struct ModelInfo {
    const void* vtable = nullptr;                      // +0x00
    const char* pActorName = nullptr;                  // +0x08: "" without an actor
    u32 recordCount = 0;                               // +0x10
    ModelInfoRecord* pRecords = nullptr;               // +0x18: one per material
    f32 displayRadius = 0.0f;                          // +0x20: the ActorInfo's DisplayRadius, -1 without a row
    f32 halfDiagonal = 0.0f;                           // +0x24: half the ActorInfo's model box diagonal
    s32 localShadowLight = -1;                         // +0x28: the light's slot in the local shadow (-1: none)
    f32 shadowSign = 0.0f;                             // +0x2c: written by gsys::UpdateModelShadowSign; its sign picks the light's sign bits
    s32 shapeListSubIndex = -1;                        // +0x30: the sub-index of the model's records in the scene's shape list
    f32 lodDistance = 0.0f;                            // +0x34: WriteModelLodTables' distance
    s32 raisedStartLod = 0;                            // +0x38 (not set by the constructor)
    u8 raiseStart = 0;                                 // +0x3c
    u8 reserved3d[3] = {};                             // +0x3d
    f32 startCoefficient = 1.0f;                       // +0x40: LodStartDistCoef
    f32 maxLevelScale = 1.0f;                          // +0x44: LodMaxLevelDistScale
    f32 maxDeviation[MaxDeviationLods] = {};           // +0x48: user data "lod_max_deviation"
    u8 forcedLod = 0xff;                               // +0x84: read signed; NoForcedLod or the forced LOD
    u8 cubeMapLevel = 0xff;                            // +0x85: user data "lod_cube_map_level"
    u8 forceLevelRide = 0xff;                          // +0x86: user data "lod_force_level_ride"
    u8 kind = 0;                                       // +0x87: ModelLodKind
    u32 flags = 0;                                     // +0x88: ModelInfoFlag
    ModelInfoCastFlag flags8c = ModelInfoCastFlag::None;  // +0x8c
    s32 unk90 = -1;                                    // +0x90
    s32 envLodMode = 0;                                // +0x94: 1 or 2: the LOD offset's scale (EnvLodMode)
};
static_assert(sizeof(ModelInfo) == 0x98);
static_assert(NN_OFFSETOF(ModelInfo, recordCount) == 0x10);
static_assert(NN_OFFSETOF(ModelInfo, displayRadius) == 0x20);
static_assert(NN_OFFSETOF(ModelInfo, lodDistance) == 0x34);
static_assert(NN_OFFSETOF(ModelInfo, raisedStartLod) == 0x38);
static_assert(NN_OFFSETOF(ModelInfo, raiseStart) == 0x3c);
static_assert(NN_OFFSETOF(ModelInfo, startCoefficient) == 0x40);
static_assert(NN_OFFSETOF(ModelInfo, maxDeviation) == 0x48);
static_assert(NN_OFFSETOF(ModelInfo, forcedLod) == 0x84);
static_assert(NN_OFFSETOF(ModelInfo, kind) == 0x87);
static_assert(NN_OFFSETOF(ModelInfo, flags) == 0x88);
static_assert(NN_OFFSETOF(ModelInfo, envLodMode) == 0x94);

/// The actor's values the models take: a row of the actor values, its fields by the names of their columns
struct ActorInfoValues {
    const char* pRowName = "";       // +0x00: the rows are sorted by it
    const char* pActorName = "";     // +0x08: a file, named like the actor
    agl::utl::BymlIter animationResources;  // +0x10: AnimationResources
    agl::utl::BymlIter autoPlayBoneVisibilities;  // +0x20
    agl::utl::BymlIter autoPlayMaterials;  // +0x30
    agl::utl::BymlIter autoPlaySkeletals;  // +0x40
    const char* pClassName = "";     // +0x50: ClassName
    const char* pELinkUserName = ""; // +0x58
    const char* pFmdbName = "";      // +0x60
    const char* pModelProjectName = "";  // +0x68
    u8 reserved70[8] = {};           // +0x70
    const char* pSLinkUserName = "";  // +0x78
    u8 reserved80[4] = {};           // +0x80
    u32 calcPriority = 0;            // +0x84: CalcPriority
    u8 reserved88[8] = {};           // +0x88
    s32 coreUsedLevel = 0;           // +0x90: CoreUsedLevel
    u8 reserved94[4] = {};           // +0x94
    f32 debugModelScale[3] = {1.0f, 1.0f, 1.0f};  // +0x98
    u8 reserveda4[4] = {};           // +0xa4
    f32 displayRadius = 0.0f;        // +0xa8
    u8 reservedac[8] = {};           // +0xac
    f32 loadRadius = 0.0f;           // +0xb4
    u8 reservedb8[4] = {};           // +0xb8
    f32 modelAabbMax[3] = {};        // +0xbc: the model's box
    f32 modelAabbMin[3] = {};        // +0xc8
    u8 reservedd4[0xc] = {};         // +0xd4
    u8 isCalcNodePushBack = 0;       // +0xe0: these seven (bit 0): into ActorInfoRecord::flags
    u8 isFarActor = 0;               // +0xe1
    u8 isNotCreatePreActor = 0;      // +0xe2
    u8 isNotTurnToActor = 0;         // +0xe3
    u8 isSinglePreActorRender = 0;   // +0xe4
    u8 noUseIActorPresenceJudgeIfBanc = 0;  // +0xe5
    u8 usePreActorRenderer = 0;      // +0xe6
};
static_assert(NN_OFFSETOF(ActorInfoValues, autoPlaySkeletals) == 0x40);
static_assert(NN_OFFSETOF(ActorInfoValues, debugModelScale) == 0x98);
static_assert(NN_OFFSETOF(ActorInfoValues, loadRadius) == 0xb4);
static_assert(NN_OFFSETOF(ActorInfoValues, isCalcNodePushBack) == 0xe0);
static_assert(NN_OFFSETOF(ActorInfoValues, displayRadius) == 0xa8);
static_assert(NN_OFFSETOF(ActorInfoValues, modelAabbMin) == 0xc8);

/// The actor's switches the models take: a row too
struct ActorInfoSwitches {
    u8 reserved00[0x6c] = {};
    u8 isAppearWithGlassTruth = 0;   // +0x6c: 1: ModelInfoFlag::AppearWithGlassTruth
    u8 reserved6d = 0;
    u8 isBakeCaster = 0;   // +0x6e: IsBakeCaster
    u8 isCalcWaterVolumeXZFromModel = 0;   // +0x6f: 1: WaterVolumeItem's flag of that
    u8 reserved70 = 0;
    u8 isDisappearWithGlassTruth = 0;   // +0x71: bit 0: goes before isAppearWithGlassTruth
    u8 reserved72 = 0;
    u8 isFarActor = 0;   // +0x73: IsFarActor
    u8 isForceEnableStaticDepthShadow = 0;   // +0x74: IsForceEnableStaticDepthShadow
    u8 isForceIndoor = 0;   // +0x75
    u8 isForceOutdoor = 0;   // +0x76
    u8 reserved77 = 0;
    u8 isInvalidShapeLod = 0;   // +0x78
    u8 isInvalidWaterVolume = 0;   // +0x79: bit 0
    u8 reserved7a[2] = {};
    u8 isWaterFogTypeFairyFountain = 0;   // +0x7c: bit 0: the water volume's fog type; the first set wins
    u8 isWaterFogTypeFishing = 0;   // +0x7d: bit 0
    u8 isWaterFogTypeMisc0 = 0;   // +0x7e: bit 0
    u8 isWaterFogTypeMisc1 = 0;   // +0x7f: 1
};
static_assert(NN_OFFSETOF(ActorInfoSwitches, isDisappearWithGlassTruth) == 0x71);
static_assert(NN_OFFSETOF(ActorInfoSwitches, isCalcWaterVolumeXZFromModel) == 0x6f);
static_assert(NN_OFFSETOF(ActorInfoSwitches, isInvalidShapeLod) == 0x78);
static_assert(NN_OFFSETOF(ActorInfoSwitches, isWaterFogTypeMisc1) == 0x7f);

/// ActorInfoRecord::flags (game::ActorInfoFlag has the rest): the values' row's switches
enum class ActorInfoRecordFlag : u32 {
    None = 0,
    UsePreActorRenderer = 1u << 15,
    SinglePreActorRender = 1u << 16,
    FarActor = 1u << 17,
    PreActorAlways = 1u << 18,                      // (not the row's)
    NotCreatePreActor = 1u << 19,
    NotTurnToActor = 1u << 20,
    NoUseIActorPresenceJudgeIfBanc = 1u << 21,
    CalcNodePushBack = 1u << 22,
};
NN_UTIL_ENUM_FLAGS(ActorInfoRecordFlag)

struct ActorInfoRecord {
    const ActorInfoSwitches* pSwitches = nullptr;   // +0x00
    u8 reserved08[8] = {};                          // +0x08
    s32 index = 0;                                  // +0x10
    char name[0x40] = {};                           // +0x14
    char fileName[0x40] = {};                       // +0x54: ActorInfoValues::pActorName's, or the name
    u32 classNameHash = 0;                          // +0x94: crc32 of the class name (ActorBase: none)
    u32 calcPriority = 0;                           // +0x98: 3: none
    u8 coreUsedLevel = 0;                           // +0x9c: the row's: 1 or 0 (its level is 1)
    u8 reserved9d[3] = {};                          // +0x9d
    const char* pModelProjectName = "";             // +0xa0
    const char* pFmdbName = "";                     // +0xa8
    f32 debugModelScale[3] = {};                    // +0xb0
    ActorInfoRecordFlag flags = ActorInfoRecordFlag::None;  // +0xbc
    u32 hasLoadRadius = 0;                          // +0xc0: 0: the actor has ActorInfoValues and their loadRadius is 0
    u8 reservedc4[4] = {};                          // +0xc4
    const ActorInfoValues* pValues = nullptr;       // +0xc8
    s32 paramIndex = -1;                            // +0xd0: of its ActorParam file
    u8 reservedd4[4] = {};                          // +0xd4
};
static_assert(sizeof(ActorInfoRecord) == 0xd8);
static_assert(NN_OFFSETOF(ActorInfoRecord, pValues) == 0xc8);

/// The model unit's parameter holder ([unit+0x78])
struct ModelUnitParams {
    u8 reserved00[0x18] = {};      // +0x00
    ModelInfo* pInfo = nullptr;    // +0x18
};
static_assert(NN_OFFSETOF(ModelUnitParams, pInfo) == 0x18);

struct ShapeRecord {
    u8 reserved00[0x38] = {};           // +0x00
    const f32* pWorldSphere = nullptr;  // +0x38
    u8 reserved40[0x30] = {};           // +0x40
};
static_assert(sizeof(ShapeRecord) == 0x70);
static_assert(NN_OFFSETOF(ShapeRecord, pWorldSphere) == 0x38);

constexpr u16 ShapeKindMask = 0xc000u;
constexpr u16 ShapeKindKeep = 0x3fffu;
constexpr u16 ShapeKindFar = 0x8000u;
constexpr u16 ShapeKindMain = 0x4000u;

/// A material option's name (the engine's {text, length} pairs)
struct MaterialOptionName {
    const char* pText = nullptr;
    u32 length = 0;
};
constexpr MaterialOptionName FarMaterialOption = {"o_far_material", 14};
/// A water volume's materials: its own and its surface's
constexpr MaterialOptionName WaterVolumeOption = {"o_water_volume", 14};
constexpr MaterialOptionName WaterVolumeSurfaceOption = {"o_water_volume_surface", 22};

/// The material's option (material_option_bool): its text read as a number: 1 when it is one and not 0
u32 GetMaterialOptionBool(const MaterialResource* pMaterial, const MaterialOptionName& name);
/// material m's fade: the view parameter in every view (0..1), the Fade state, translucent when it needs to be
void SetModelMaterialFade(PassUnit& unit, s32 material, u32 flag, f32 value);

struct PassShape {
    PassUnit* pUnit = nullptr;
    u16 record = 0;
    u16 material = 0;
    u16 flags = 0;
    const MaterialResource* pMaterialResource = nullptr;

    void GetSphere(f32 out[4]) const;
};

struct PassUnit {
    virtual ~PassUnit() = default;
    PassMaterialSet* pMaterialSet = nullptr;
    const f32* pSphereOverride = nullptr;
    ModelInfo* pInfo = nullptr;         // [+0x78]+0x18
    const ActorInfoRecord* pActorInfo = nullptr;   // [+0x78]+0x08: the actor's record, when it is known
    u16 queryFlags = 0;                 // +0x10: see SetupQueryFlag
    u16 visibleCount = 0;               // +0x24
    const void* pSetupLink = nullptr;   // +0x80: the setup's +8 when a material needs it (meaning unknown)
    u16 shapeCount = 0;
    const ShapeRecord* pShapeRecords = nullptr;
    const Material* pMaterials = nullptr;
    const Material* const* ppMaterials = nullptr;
    PassShape* const* ppShapes = nullptr;

    virtual s32 GetShapeCount() const { return static_cast<s32>(shapeCount); }
    PassShape* GetShape(s32 index) const { return ppShapes[index]; }
    virtual s32 GetMaterialCount() const {
        return pMaterialSet ? static_cast<s32>(pMaterialSet->materialCount) : 0;
    }
    /// The unit as a ModelUnit (a runtime type cast: itself, or null)
    virtual PassUnit* AsModelUnit() { return this; }
    f32 GetViewParam(s32 material, s32 view) const;
    virtual s32 GetViewCount() const { return pMaterialSet ? static_cast<s32>(pMaterialSet->viewCount) : 0; }
    /// A material's view parameter (+0x198): true when that changed it (a ModelUnit's: SetUnitViewParamDefault)
    virtual bool SetViewParam(s32 material, s32 view, f32 value) { return false; }
    /// Variant flag `flag` of a material in a view (+0x238): flags 0 and 1 as the material's shading asks for them, the
    /// others the view entry's
    virtual u32 GetMaterialViewFlag(s32 material, u32 flag, s32 view) const;
    /// State bit `bit` of a material as its shading asks for it (+0x230); bits without an option keep their state
    virtual u32 GetMaterialStateOption(s32 material, u32 bit) const;
    /// The box of the unit's visible shapes: min, max
    virtual void GetBounds(f32 box[6]) const {}
    /// A material parameter's index, or NoMaterialParam
    virtual s32 FindMaterialParam(s32 material, const char* pName) const { return NoMaterialParam; }
    virtual void SetMaterialParamBool(s32 material, s32 param, bool value) {}
    virtual void SetMaterialParamFloat(s32 material, s32 param, f32 value) {}
    const MaterialResource& GetMaterialResource(s32 m) const {
        return *(ppMaterials ? ppMaterials[m] : &pMaterials[m])->pShading->pParams;
    }
    /// The cast that keeps a unit out of the setup (its type is not known; not a ModelUnit's)
    virtual bool SkipsInstanceSetup() const { return false; }
};

/// A material's state bit `bit` as its options ask for it (0 or 1); a bit without an option as it is in state
u32 GetStateOption(const MaterialResource& options, u32 state, u32 bit);
GUEST_REPLACE() void SetModelVariantFlag(PassMaterialSet& set, s32 material, u32 flag, u32 value, s32 view);
/// State bits of a material
void SetMaterialState(PassMaterialSet& set, s32 material, u32 mask, bool isOn);
/// The material is rebuilt with its set's next update
void MarkMaterialChanged(PassMaterialSet& set, s32 material);
u64 GetParamTypeSize(u32 type);
f32 GetUnitViewParamDefault(const PassUnit& unit, s32 material, s32 view);
/// The ModelUnit's SetViewParam: the parameter's component of the view
bool SetUnitViewParamDefault(ModelUnit& unit, s32 material, s32 view, f32 value);
/// The same on a model unit (its SetViewParam)
GUEST_REPLACE() void SetModelViewAlpha(PassMaterialSet* pSet, ModelUnit* pUnit, s32 material, s32 view, f32 value);
constexpr s32 AllMaterials = -1;
void BuildModelShapePassBits(PassMaterialSet& set, PassUnit& unit);
void BuildModelCascadeMask(const ShadowQuality& q, PassUnit& unit, const f32 box[6]);

// ---- Instance setup (gsys_ModelSetup.cpp) -----------------------------------

struct SetupUnit;
struct SetupShapeItem;
struct ModelLodBlock;

struct ShapeResource;

/// The shape's resource
/// A program of a shape in one of the pass slots, 0x40 bytes
/// The samplers a program reads: the place of each, or -1
struct ProgramSamplers {
    u8 reserved00[8] = {};
    s32 places[1] = {};                       // +0x08: one per sampler
};
struct ProgramObject {
    u8 reserved00[0x10] = {};
    const ProgramSamplers* pSamplers = nullptr;   // +0x10
};

/// ShapeProgramSlot::flags
enum class ShapeSlotFlag : u8 {
    None = 0,
    OwnsTextures = 1u << 1,   // pTextures was made for this slot, and is deleted with the shape; else it is an earlier slot's
};
NN_UTIL_ENUM_FLAGS(ShapeSlotFlag)

struct ShapeProgramSlot {
    static constexpr s8 NoShaderSet = -1;
    const ModelShaderBuffers* pShaderBuffers = nullptr;   // +0x00: its set's
    const nn::g3d::ResShaderProgram* pProgram = nullptr;   // +0x08
    const void* pProgramObject = nullptr;     // +0x10
    agl::lyr::OwnControlList* pVertexList = nullptr;   // +0x18: the vertex input recorded ahead (ShapeResource::BuildVertexLists)
    const void* pTextures = nullptr;          // +0x20: the textures the program reads (gsys_MaterialBind.cpp)
    u32 passWord = 0;                         // +0x28: the sort key's pass word of the slot (gsys::ShapeItemOfGame::GetPassWordOwn)
    ShapeSlotFlag flags = ShapeSlotFlag::None;   // +0x2c
    u8 owner = 0;                             // +0x2d: the slot whose entry this one shares (its own index: none)
    u8 vertexListOwner = 0;                   // +0x2e: the slot whose vertex list this one calls (its own index: it records one)
    s8 shaderSet = NoShaderSet;               // +0x2f: its set, of the material's
    u16 cacheListSize = 0;                    // +0x30: not 0: its binds are recorded ahead (SetupShapeItem::RecordBindingCaches)
    s16 reserved32 = -1;                      // +0x32: (an id given back to a registry that does nothing: never anything but -1)
    u32 cacheListOffset = 0;                  // +0x34: what the slots before took of an entry's caches
    u8 vertexInput = 0;                       // +0x38: among ShapeResource::ppVertexInputs
    u8 reserved39[7] = {};                    // +0x39
};
static_assert(sizeof(ShapeProgramSlot) == 0x40);
static_assert(NN_OFFSETOF(ShapeProgramSlot, pVertexList) == 0x18);
static_assert(NN_OFFSETOF(ShapeProgramSlot, flags) == 0x2c);
static_assert(NN_OFFSETOF(ShapeProgramSlot, owner) == 0x2d);
static_assert(NN_OFFSETOF(ShapeProgramSlot, vertexListOwner) == 0x2e);
static_assert(NN_OFFSETOF(ShapeProgramSlot, cacheListSize) == 0x30);

/// A whole LOD's draw of a shape, recorded ahead (ShapeResource::BuildDrawLists; 0x270 bytes): a command list with its
/// own control memory, the LOD's triangles behind it
struct ShapeLodCommands : agl::lyr::OwnControlList {
    s32 triangleCount = 0;     // +0x268
    u32 reserved26c = 0;
};
static_assert(NN_OFFSETOF(ShapeLodCommands, triangleCount) == 0x268);
static_assert(sizeof(ShapeLodCommands) == 0x270);

/// What a shape's set-up is given, as far as its lists read it
struct ShapeSetupArg {
    u8 reserved00[8] = {};
    sead::Heap* pHeap = nullptr;   // +0x08: what its lists are made on (none: the thread's current heap)
};
static_assert(NN_OFFSETOF(ShapeSetupArg, pHeap) == 0x08);

/// A shape of the same part as another (one of a list)
struct ShapeLink {
    const nn::g3d::ResShape* pTarget = nullptr;   // +0x00
    const ShapeLink* pNext = nullptr;             // +0x08
};

/// A vertex input of a shape (a program's: gsys_MaterialBind.cpp)
struct ShapeVertexInput {
    struct Buffer {
        const nn::gfx::Buffer* pBuffer = nullptr;   // +0x00
        s32 stride = 0;                             // +0x08
        u32 size = 0;                               // +0x0c
        u8 bufferIndex = 0;                         // +0x10: among the shape's vertex buffers
        u8 reserved11[7] = {};
    };
    struct State {
        u8 isMade = 0;                              // +0x00
        u8 reserved01[3] = {};
        s32 streamCount = 0;                        // +0x04
        s32 attributeCount = 0;                     // +0x08
        u32 memorySize = 0;                         // +0x0c: of pStreams, the memory it was given
        const nn::gfx::VertexStreamState* pStreams = nullptr;      // +0x10: its memory
        const nn::gfx::VertexAttribState* pAttributes = nullptr;   // +0x18
    };

    Buffer buffers[16];          // +0x000
    State state;                 // +0x180
    /// A vertex attribute as it is bound
    struct Attribute {
        u16 format = 0;                             // +0x00: nn::gfx::AttributeFormat
        u16 vertexFormat = 0;                       // +0x02: as the vertex state has it; -1: it has none
        u16 offset = 0;                             // +0x04: in the vertex
        s8 location = 0;                            // +0x06
        u8 buffer = 0;                              // +0x07: among buffers
    };
    static constexpr s32 AttributeMax = 16;
    Attribute attributes[AttributeMax];             // +0x1a0
    u8 bufferCount = 0;          // +0x220
    u8 attributeLimit = 0;       // +0x221: the attributes that it was made for
    u16 stateSizeLimit = 0;      // +0x222: the bytes that it was given for its state
    u8 programAttributeCount = 0;   // +0x224: the attributes that its program names
    u8 attributeCount = 0;       // +0x225: those of them that the shape has; 0: nothing is bound
    u16 stateSize = 0;           // +0x226: the bytes behind state

    /// Empty, for a number of attributes; stateSize: what its state takes at most (f_80020220)
    void Construct(s32 attributeCountLimit);
    /// The attributes that the material names for the shading model's, of the shape's vertex data: their buffers, formats and
    /// locations, and the vertex state of them. pProgram: only what it reads. Nothing for a material without a shader
    GUEST_REPLACE() void Setup(const MaterialRenderInfos* pMaterial, const nn::g3d::ResShape* pShape,
                               const nn::g3d::ResShadingModelData* pModel, const nn::g3d::ResShaderProgram* pProgram);
};
static_assert(NN_OFFSETOF(ShapeVertexInput, state) == 0x180);
static_assert(sizeof(ShapeVertexInput) == 0x228);
static_assert(NN_OFFSETOF(ShapeVertexInput, attributes) == 0x1a0);
static_assert(NN_OFFSETOF(ShapeVertexInput, bufferCount) == 0x220);
static_assert(NN_OFFSETOF(ShapeVertexInput, attributeCount) == 0x225);

/// ShapeResource::listFlags
enum class ShapeListFlag : u8 {
    None = 0,
    NoLodLists = 1u << 0,   // no LOD draw is recorded ahead
    VertexInputsMoved = 1u << 2,   // pVertexInputMemory was made again for more
};
NN_UTIL_ENUM_FLAGS(ShapeListFlag)

struct ShapeResource {
    u8 reserved00[8] = {};                    // +0x000
    const nn::g3d::ResShape* pFile = nullptr; // +0x008: the file that owns it
    ShapeProgramSlot slots[ShapeProgramSlots];   // +0x010
    s8 slotEntries[ShapeProgramSlots] = {};   // +0x5d0: each slot's binding entry, or SetupShapeItem::NoEntry
    u8 reserved5e7 = 0;                       // +0x5e7
    s32 vertexInputCount = 0;                 // +0x5e8
    s32 vertexInputLimit = 0;                 // +0x5ec: of ppVertexInputs
    ShapeVertexInput** ppVertexInputs = nullptr;   // +0x5f0
    u8 reserved5f8[0x638 - 0x5f8] = {};       // +0x5f8
    ShapeLodCommands* pLodDrawLists = nullptr;   // +0x638: one for each LOD (lodLimit)
    const ShapeLink* pLinks = nullptr;        // +0x640: the shapes its world sphere takes in as well
    u8 reserved648[0x20] = {};                // +0x648
    u32 recordedVertexLists = 0;              // +0x668: the slots' vertex lists that are recorded (the engine's: their bytes)
    u32 passTextures = 0;                     // +0x66c: the pass's textures that its programs read (TextureLocations::mask),
                                              // but NoVertexListSlot's
    u32 cacheCommandSize = 0;                 // +0x670: an entry's caches' commands (its slots' cacheListSize, for each copy)
    u16 cacheControlSize = 0;                 // +0x674: ... the most control memory of one
    u8 entryCount = 0;                        // +0x676
    u8 cacheCount = 0;                        // +0x677: the caches of an entry
    u8 vertexListCount = 0;                   // +0x678: the slots that own a vertex list (SetupVertexLists)
    u8 reserved679[7] = {};                   // +0x679
    const char* pName = nullptr;              // +0x680: "<mesh>__<material>"
    u8 reserved688[8] = {};                   // +0x688
    void* pVertexInputMemory = nullptr;       // +0x690: ppVertexInputs' objects and behind them their states' data, one
                                              // allocation of bytes
    u16 vertexInputMemorySize = 0;            // +0x698
    u8 reserved69a[2] = {};                   // +0x69a
    u8 lodLimit = 0;                          // +0x69c: into the item's LOD limit bits
    ShapeListFlag listFlags = ShapeListFlag::None;   // +0x69d
    u8 geometryMode = 0;                      // +0x69e
    u8 meshKind = 0;                          // +0x69f
    u8 meshletAttributeBits[4] = {};          // +0x6a0: the options gsys_meshlet_vertex_attribute_bitmask_0..2
    u32 meshTaskCount = 0;                    // +0x6a4
    u32 unk6a8 = 0;                           // +0x6a8: an id given back to a registry whose function does nothing; the game
                                              // only ever writes -1 (meaning unknown)
    u8 reserved6ac[0xc] = {};                 // +0x6ac
    sead::FixedSafeString<0x80> debugName;    // +0x6b8: "<model>/<material>/<shape>", for a log that is not there

    /// Its vertex inputs, one for each that the material's sets take, and each pass slot's program: the first of the
    /// material's sets with a program for the options the shape gives, the locations it binds and the material's textures it
    /// reads. A slot with an earlier one's program takes its entry
    GUEST_REPLACE() void SetupPrograms(ModelResourceModel* pModel, ShapeListFlag flags, const ShapeSetupArg& arg);
    /// Its destructor (its table's slot 0): the LODs' lists emptied, its vertex inputs' states cleared and their memory
    /// given back, each slot's textures and the vertex lists of the slots that own one deleted, the file's pointer to it
    /// cleared
    GUEST_REPLACE() void Destruct();
    /// The vertex lists of the slots that record their own (a program, a list, and the slot its own vertex list owner):
    /// each on a holder of its own, the list begun, the slot's vertex input recorded, the list ended
    GUEST_REPLACE() void BuildVertexLists();
    /// The LODs' whole draws recorded ahead, each list on a holder of its own, then the slots' vertex lists. The
    /// memory the game gives for them (the operands) is not used: the bytes taken of it, returned, are 0
    GUEST_REPLACE() u64 BuildDrawLists(const agl::GPUMemAddress& memory, u64 size);
    /// The bytes the game is to give BuildDrawLists: it records none when they are 0 for every shape of the file, so this is
    /// the count of its lists
    GUEST_REPLACE() u64 CalcDrawListSize() const;
    /// Each slot's vertex list owner (its own, or an earlier slot's whose program binds the object block and the mesh
    /// indices at the same locations, whose list it shares) and each owner's list, made on the heap when it has none; the
    /// first time they are only counted (BuildDrawLists records them), later recorded, or marked not recorded when no slot
    /// has one
    GUEST_REPLACE() void SetupVertexLists(const ShapeSetupArg& arg);
    /// The bytes of a slot's binding cache (SetupShapeItem::RecordBindingCaches) as the game keeps them: the first the slot's
    /// cacheListSize, 1 when it records one (not without a program, for NoVertexListSlot or with ShapeListFlag::NoLodLists)
    struct BindingCacheSize {
        u64 commandSize;
        u64 controlSize;
    };
    GUEST_REPLACE() BindingCacheSize CalcBindingCacheSize(s32 slot) const;
    static constexpr s32 NoVertexListSlot = 10;   // a slot that records no vertex list (meaning unknown)
    /// What a slot's vertex list holds: its vertex input and buffers, its blocks
    GUEST_CALL() void RecordVertexList(agl::DrawHolder& holder, s32 slot) const;
    /// The renderer makes what the slots' programs need to draw the shape's vertex formats
    void PreparePrograms() const;
};
static_assert(NN_OFFSETOF(ShapeResource, slotEntries) == 0x5d0);
static_assert(NN_OFFSETOF(ShapeResource, vertexInputCount) == 0x5e8);
static_assert(NN_OFFSETOF(ShapeResource, ppVertexInputs) == 0x5f0);
static_assert(NN_OFFSETOF(ShapeResource, pVertexInputMemory) == 0x690);
static_assert(NN_OFFSETOF(ShapeResource, pLodDrawLists) == 0x638);
static_assert(NN_OFFSETOF(ShapeResource, pLinks) == 0x640);
static_assert(NN_OFFSETOF(ShapeResource, recordedVertexLists) == 0x668);
static_assert(NN_OFFSETOF(ShapeResource, passTextures) == 0x66c);
static_assert(NN_OFFSETOF(ShapeResource, vertexListCount) == 0x678);
static_assert(NN_OFFSETOF(ShapeResource, pName) == 0x680);
static_assert(NN_OFFSETOF(ShapeResource, listFlags) == 0x69d);
static_assert(NN_OFFSETOF(ShapeResource, lodLimit) == 0x69c);
static_assert(NN_OFFSETOF(ShapeResource, geometryMode) == 0x69e);
static_assert(NN_OFFSETOF(ShapeResource, meshKind) == 0x69f);
static_assert(NN_OFFSETOF(ShapeResource, meshTaskCount) == 0x6a4);
static_assert(NN_OFFSETOF(ShapeResource, unk6a8) == 0x6a8);
static_assert(NN_OFFSETOF(ShapeResource, vertexInputMemorySize) == 0x698);
static_assert(NN_OFFSETOF(ShapeResource, debugName) == 0x6b8);
static_assert(sizeof(ShapeResource) == 0x748);

/// A user data of the model file
struct ModelUserData {
    const nn::util::ResString* pName = nullptr;   // +0x00
    const void* pValues = nullptr;                // +0x08: 32-bit integers or floats
    s32 count = 0;                                // +0x10
    u8 reserved14[0x2c] = {};                     // +0x14

    s32 GetInt(s32 k) const { return static_cast<const s32*>(pValues)[k]; }
    f32 GetFloat(s32 k) const { return static_cast<const f32*>(pValues)[k]; }
};
static_assert(sizeof(ModelUserData) == 0x40);

/// The model's file (the bfres FMDL) as far as the setup reads it
struct ModelFile {
    const ModelUserData* pUserData = nullptr;         // +0x50: by the dictionary's index
    const nn::util::ResDic* pUserDataDic = nullptr;   // +0x58: null without user data

    const ModelUserData* FindUserData(const char* pName) const;
};

struct ModelInstancing;
struct ModelInstanceSet;

/// gsys::InitModelUnit's record
struct ModelInitRecord {
    const nn::g3d::ResModel* pRes = nullptr;  // +0x00: its pUserPtr the gsys::ModelResourceModel
    s32 viewCount = 1;                        // +0x08
    s32 copyCount = -1;                       // +0x0c: the unit's block copies; -1 keeps them
    AnimController* pAnim = nullptr;          // +0x10: another unit's animations; null: its own
    u8 autoAnims = 0;                         // +0x18: 1: the model file's animations, when there are any
    u8 reserved19 = 0;                        // +0x19: a group's ModelGroupFlag::Unk1 (gsys::InitModelUnit does not read it)
    u8 viewLists = 0;                         // +0x1a: the items' view lists and the per-view run buffers
    u8 previousBlocks = 0;                    // +0x1b: 1: its items bind the shape block of the copy before too
    u32 reserved1c = 0;                       // +0x1c
    const ModelInstancing* pInstancing = nullptr;   // +0x20: non-null: the unit's instance set
};
static_assert(sizeof(ModelInitRecord) == 0x28);
static_assert(NN_OFFSETOF(ModelInitRecord, viewLists) == 0x1a);

/// The allocation context (+8 the allocator, null the thread's default heap)
struct SetupAllocContext {
    const void* pVtable = nullptr;   // +0x00: the game's table (engine::pSetupAllocContextVtable)
    sead::Heap* pAllocator = nullptr;   // +0x08
    sead::Heap* pGpuHeap = nullptr;     // +0x10: the GPU memory's
    void* pDebugHeap = nullptr;      // +0x18: the system task's debug heap, else the scratch heap's (agl::ScratchHeap's +0x80)

    /// The engine's context on the stack: the thread's current heap, the texture work's scratch
    static SetupAllocContext OfCurrentHeap();
};
static_assert(NN_OFFSETOF(SetupAllocContext, pAllocator) == 0x08);
static_assert(NN_OFFSETOF(SetupAllocContext, pGpuHeap) == 0x10);
static_assert(sizeof(SetupAllocContext) == 0x20);

/// The unit's flags (+0x2fc) the setup writes
namespace SetupUnitFlag {
constexpr u16 Unk3 = 1u << 3;             // cleared by the unit's making (meaning unknown)
constexpr u16 ModelSetting = 1u << 6;     // its model resource's setting (ModelResource::Flag_UnitSetting; meaning unknown)
constexpr u16 CellOffsetOff = 1u << 7;    // no material took the info records' bit 9
constexpr u16 SubmeshPaths = 1u << 10;    // an item took SubmeshesA, or a record bit 9
constexpr u16 PreviousBlocks = 1u << 13;  // its items bind the shape block of the copy before too (ModelInitRecord)
}  // namespace SetupUnitFlag

/// The unit's state (+0x12) bits the setup writes
namespace SetupUnitState {
constexpr u16 CellOffsetChanged = 1u << 8;   // CellOffsetOff changed (meaning unknown)
constexpr u16 SceneUpdated = 1u << 10;       // by UpdateUnitFromScene (meaning unknown)
}  // namespace SetupUnitState

/// The unit's query flags (+0x10) the setup writes
namespace SetupQueryFlag {
constexpr u16 Unk3 = 1u << 3;             // clear: the model counts as far (meaning unknown)
constexpr u16 Unk4 = 1u << 4;             // (meaning unknown)
constexpr u16 ViewLists = 1u << 6;        // the per-view run lists were allocated
constexpr u16 OcclusionQuery = 1u << 8;   // some item has an occlusion query
}  // namespace SetupQueryFlag

/// The shape items' path flags (+0x54) the setup writes
enum class ItemPathFlag : u32 {
    None = 0,
    SubmeshesA = 1u << 0,
    ViewList = 1u << 1,
    PerViewShapeBlocks = 1u << 2,   // the shape's blocks are per view (nn::g3d::ShapeObj::IsPerView)
    IndexStream = 3u << 3,          // drawn from the indices its occlusion query's culling leaves (both bits)
    SubmeshesB = 1u << 6,
    Occluder = 1u << 7,
    PreviousShapeBlock = 1u << 9,   // the shape block of the copy before bound too (as shapeBefore)
    OccluderSubmeshes = SubmeshesA | SubmeshesB | Occluder,
};
NN_UTIL_ENUM_FLAGS(ItemPathFlag)

struct ItemSubmeshRuns;
struct SubmeshRun;

/// A view of a shape's query: the block of its index stream (the draw's arguments first) and where a LOD's indices
/// begin (GeometryCullingMgr::AllocPart; f_83608670 makes them empty)
struct ShapeOcclusionQueryView {
    const agl::UniformBlock* pBlock = nullptr;   // +0x00
    u64 offset = 0;                              // +0x08
    u64 lodSize = 0;                             // +0x10
    u32 frame = 0;                               // +0x18: GeometryCullingMgr::frame of the part
    u32 reserved1c;
};
static_assert(sizeof(ShapeOcclusionQueryView) == 0x20);

/// The program that draws a shape in a pass, as the shape item keeps it. The caches follow the entry, one per
/// ShapeResource::cacheCount: each the binds of one copy of the item's blocks, recorded ahead
/// (SetupShapeItem::RecordBindingCaches)
struct ShapeBindingCache {
    nn::gfx::CommandListRef recorded;   // +0x00: none: the item's binds are not recorded for the copy
    u8 reserved08[8] = {};              // (the engine's flags of the same)
};
static_assert(sizeof(ShapeBindingCache) == 0x10);

struct ShapeBindingEntry {
    const nn::g3d::ResShaderProgram* pProgram = nullptr;   // +0x00
    const void* pProgramObject = nullptr;                  // +0x08

    ShapeBindingCache* GetCaches() { return reinterpret_cast<ShapeBindingCache*>(this + 1); }
};
static_assert(sizeof(ShapeBindingEntry) == 0x10);

/// The shape's occlusion query: a shape drawn from the indices its geometry culling leaves
struct ShapeOcclusionQuery {
    ShapeOcclusionQuery() = default;
    virtual ~ShapeOcclusionQuery();
    void Init(sead::Heap* pAllocator, const SetupShapeItem& item, s32 viewCount);
    /// Takes the program's block for the index stream; false when it has none
    bool ResolveIndexStream(const ShapeBindingEntry& entry);
    /// The view's culled indices (the first LOD's) in one indirect draw, the primitive restart on around it; nothing
    /// when the view has no block
    GUEST_REPLACE() void DrawIndexStream(agl::DrawHolder& holder, u32 view) const;

    sead::Buffer<ShapeOcclusionQueryView> views{};   // +0x08
    sead::Buffer<u64> lodIndexBufferSizes{};         // +0x18: each LOD's, in bytes
    s32 indexFormat = 0;                             // +0x28: 0, 1, 2: 8, 16, 32 bits
    u32 indexStreamLocation = agl::LocationWord::kNone;   // +0x2c
    u32 restartIndex = 0xffffffffu;                  // +0x30
};
static_assert(sizeof(ShapeOcclusionQuery) == 0x38);
static_assert(NN_OFFSETOF(ShapeOcclusionQuery, lodIndexBufferSizes) == 0x18);
static_assert(NN_OFFSETOF(ShapeOcclusionQuery, indexStreamLocation) == 0x2c);

/// ... as the engine's class
struct GUEST_CLASS(vt_shape_occlusion_query) ShapeOcclusionQueryOfGame {
    /// The deleting destructor
    GUEST_VIRTUAL(0x8) void Delete();
};

constexpr s32 ItemPassSlots = 15;

/// The runs a shape's item takes in a view's run buffer (and one more), see gsys_ModelSetup.cpp
u32 GetShapeRunCount(const nn::g3d::ResShape& shape);

/// SetupShapeItem::bindingFlags
enum class ItemBindingFlag : u8 {
    None = 0,
    HasEntries = 1u << 0,        // the entries are allocated
    FixedEntries = 1u << 1,      // the entries are not touched
    VertexListEnded = 1u << 2,   // a program slot's vertex list was recorded (agl::lyr::CommandListFlag::Ended)
};
NN_UTIL_ENUM_FLAGS(ItemBindingFlag)

/// The shape item as the setup sees it
struct SetupShapeItem {
    SetupShapeItem();
    virtual ~SetupShapeItem() = default;
    /// The item of shape k: its material, resource and path flags, and an occlusion query for a triangle list whose
    /// material has geometry culling
    virtual void Init(SetupUnit& unit, s32 k, sead::Heap* pAllocator);
    /// The shape's material and bone are visible
    virtual bool IsVisible() const;
    /// LOD lod's submesh count (1 when the shape has no LODs; the default gsys::ShapeItemOfGame::GetPartCountOwn)
    virtual s32 GetSubmeshCount(s32 lod) const;

    /// The item's program bindings, from its resource and material as they are now: the entries made the first time, their
    /// caches emptied the next, each program slot's program taken; its pass slots, layer and order
    GUEST_REPLACE() void InitBindings(SetupAllocContext* pCtx);
    /// The items' destructor (its table's slot 0, which the other classes' end in): the entries with their caches' lists
    /// (but fixed ones), the view lists, the occlusion query
    GUEST_REPLACE() void Destruct();

    /// What each program slot binds of the item's copy recorded ahead into its entry's cache of the copy, for a slot that
    /// owns its entry and has a program and a cacheListSize: a list (named after the item) of the slot's vertex list and the
    /// item's textures and blocks (BindItemResources). Nothing with FixedEntries or without entries
    GUEST_REPLACE() void RecordBindingCaches(s32 copy);

    SetupUnit* pModel = nullptr;              // +0x08
    u32 passTextures = 0;                     // +0x10: ShapeResource::passTextures
    u16 viewParamMask = 0;                    // +0x14: view 0's ModelLodBlock::viewParamMask
    u16 viewParamMaskAny = 0;                 // +0x16: any view's, with two views or more
    u16 shapeIndex = 0;                       // +0x18
    u16 materialIndex = 0;                    // +0x1a
    u16 unk1c = 0xffff;                       // +0x1c: ShapeResource::unk6a8's low half
    u16 lodLimitBits = 0x110;                 // +0x1e: bits 4..7 the LOD limit
    u8 addressHash = 0;                       // +0x20: of the item's own address
    u8 reserved21 = 0;                        // +0x21
    u16 kindFlags = ShapeKindMain;            // +0x22: bits 14..15 the shape's kind
    u32 reserved24 = 0;                       // +0x24
    u32 reserved28 = 0;                       // +0x28
    u8 passSlots[ItemPassSlots] = {};         // +0x2c (not set by the constructor)
    s8 slotEntries[ShapeProgramSlots] = {};   // +0x3b: each program slot's binding entry, or NoEntry
    u8 reserved52[2] = {};                    // +0x52
    ItemPathFlag pathFlags = ItemPathFlag::None;   // +0x54
    u8 polygonState = 0;                      // +0x58: GroupBits: the material's, but FlipCull, which is the item's own
    ItemBindingFlag bindingFlags = ItemBindingFlag::None;   // +0x59
    u8 textureListIndex = 0;                  // +0x5a: of the scene's list the material's textureListInfo names
    u8 reserved5b = 0;                        // +0x5b
    u16 instanceCount = 1;                    // +0x5c
    u8 entryCount = 0;                        // +0x5e
    u8 entryStride = 0;                       // +0x5f
    u8* pEntries = nullptr;                   // +0x60: the program bindings (ShapeBindingEntry)
    const ShapeResource* pShape = nullptr;    // +0x68
    const MaterialResource* pMaterialResource = nullptr;   // +0x70
    ItemSubmeshRuns* pViewLists = nullptr;       // +0x78
    ShapeOcclusionQuery* pOcclusionQuery = nullptr;   // +0x80

    static constexpr s32 LodLimitShift = 4;
    static constexpr u32 LodLimitField = 0xf0u;
    static constexpr s8 NoEntry = -1;
    /// kindFlags: the layer in the low 6 bits, the order in it in the next 4, the middle one 8
    static constexpr u32 KindLayerField = 0x3fu;
    static constexpr s32 KindOrderShift = 6;
    static constexpr u32 KindOrderField = 0x3c0u;

    ShapeBindingEntry& GetEntry(s32 index) const { return *reinterpret_cast<ShapeBindingEntry*>(pEntries + entryStride * index); }
};
static_assert(sizeof(SetupShapeItem) == 0x88);
static_assert(NN_OFFSETOF(SetupShapeItem, shapeIndex) == 0x18);
static_assert(NN_OFFSETOF(SetupShapeItem, lodLimitBits) == 0x1e);
static_assert(NN_OFFSETOF(SetupShapeItem, kindFlags) == 0x22);
static_assert(NN_OFFSETOF(SetupShapeItem, passSlots) == 0x2c);
static_assert(NN_OFFSETOF(SetupShapeItem, pathFlags) == 0x54);
static_assert(NN_OFFSETOF(SetupShapeItem, instanceCount) == 0x5c);
static_assert(NN_OFFSETOF(SetupShapeItem, pShape) == 0x68);
static_assert(NN_OFFSETOF(SetupShapeItem, pOcclusionQuery) == 0x80);

/// The engine's shape items as their classes' virtual functions see them
struct GUEST_CLASS(vt_shape_item, vt_instanced_shape_item, vt_delegate_shape_item, vt_owner_shape_item) ShapeItemOfGame {
    /// Its end, and its memory back to its heap
    GUEST_VIRTUAL(0x8) void Delete();
    /// The name of what it draws, terminated (a model's item: its shape resource's; shape_item_name_get)
    GUEST_VIRTUAL(0x18) const char* const* GetName() const;
    /// Whether it is drawn: its material and its bone visible (an owner's item: its flag)
    GUEST_VIRTUAL(0x20) bool IsVisible() const;
    /// The parts (submeshes) at lod: the shape's LOD mesh's submesh count, 1 without LOD meshes
    /// (gsys::ShapeItemOfGame::GetPartCountOwn)
    GUEST_VIRTUAL_DEFAULT(0x30, GetPartCountOwn) s32 GetPartCount(s32 lod) const;
    s32 GetPartCountOwn(s32 lod) const;
    /// Part part's box (shape_item_part_box_get)
    /// @return whether it has one
    GUEST_VIRTUAL(0x38) bool GetPartBox(u32 unk, s32 part, f32 box[6]) const;
    /// The world sphere when the model's is not inline: the cull entry's (gsys::ShapeItemOfGame::GetSphereOwn)
    GUEST_VIRTUAL_DEFAULT(0x40, GetSphereOwn) void GetSphere(f32 sph[4]) const;
    void GetSphereOwn(f32 sph[4]) const;
    /// Its program bindings from its resource and material as they are now
    GUEST_VIRTUAL(0x48) void InitBindings(SetupAllocContext* pContext);
    /// A view's LOD test, whether the item is drawn: the near and side planes, the parts' submesh runs against the
    /// view's occluder and cull volume, and the geometry slot's allocation (gsys::ShapeItemOfGame::TestLodOwn)
    GUEST_VIRTUAL_DEFAULT(0x50, TestLodOwn) bool TestLod(ShapeViewLocals& locals) const;
    bool TestLodOwn(ShapeViewLocals& locals) const;
    /// The pass word k: the program slot k's (gsys::ShapeItemOfGame::GetPassWordOwn)
    GUEST_VIRTUAL_DEFAULT(0x60, GetPassWordOwn) u32 GetPassWord(s32 k) const;
    u32 GetPassWordOwn(s32 k) const;
};

/// Whether an engine object is of the class Kind (Kind::IsKind: the game's test of a slot of its vtable)
template <typename Kind>
bool IsOfKind(const void* pObject) {
    return static_cast<const Kind*>(pObject)->IsKind();
}

// The engine's classes of shape item, each by its draw (+0x58): a model's shape, an instanced model's, a callback's (a
// delegate in the engine), one its model draws (DrawOwnerItem)
struct GUEST_CLASS(vt_shape_item) ShapeItemOfModel {
    GUEST_VIRTUAL_IS(0x58, gsys::DrawShapeItem) bool IsKind() const;
};
struct GUEST_CLASS(vt_instanced_shape_item) ShapeItemOfInstances {
    GUEST_VIRTUAL_IS(0x58, gsys::DrawInstancedItem) bool IsKind() const;
};
struct GUEST_CLASS(vt_delegate_shape_item) ShapeItemOfCallback {
    GUEST_VIRTUAL_IS(0x58, gsys::DrawDelegateItem) bool IsKind() const;
};
struct GUEST_CLASS(vt_owner_shape_item) ShapeItemOfOwner {
    GUEST_VIRTUAL_IS(0x58, gsys::DrawOwnerItem) bool IsKind() const;
};

// The models of the items their models draw (ShapeItemOfOwner), each by its item draw (+0x308). DrawOwnerItem runs three
// inline, as the game does: the scene's effects, a model whose item draws nothing, a render pipeline
struct GUEST_CLASS(vt_effect_model) EffectsAsModel {
    GUEST_VIRTUAL_IS(0x308, model_effect_draw) bool IsKind() const;
};
struct GUEST_CLASS(vt_pipeline_model) PipelineAsModel {
    GUEST_VIRTUAL_IS(0x308, gsys::DrawPipelineItem) bool IsKind() const;
};
struct GUEST_CLASS(vt_stub_model_b) EmptyStubModelB {
    GUEST_VIRTUAL_IS(0x308, model_stub_draw_nothing_b) bool IsKind() const;
};

struct JobContext;   // gsys_JobRecord.h

/// Any model of an item its model draws: the others are a model without shapes whose item sets the blend state of the
/// items after it (model_stub_blend_draw) and those whose item draws nothing (model_stub_draw_nothing_a, _c: it takes
/// and drops a read lock, _d)
struct GUEST_CLASS(vt_effect_model, vt_pipeline_model, vt_stub_model_blend, vt_stub_model_a, vt_stub_model_b,
                   vt_stub_model_c, vt_stub_model_d) ItemDrawingModel {
    /// The item's draw: kind is the item's +0x1a
    GUEST_VIRTUAL(0x308) void DrawItem(u32 kind, JobContext& ctx);
};

/// The class of an instanced model's items (it draws the visible instances)
struct SetupInstancedShapeItem : SetupShapeItem {};

/// The unit's shape item k, replacing the old one; null when another shape owns the resource (the unit's +0x318)
SetupShapeItem* CreateModelShapeItem(SetupUnit& unit, s32 k, sead::Heap* pAllocator);
/// The unit's instance set and an instanced item per shape (the unit's +0x20; returns the set)
ModelInstanceSet* CreateModelInstancing(SetupUnit& unit, const ModelInstancing& instancing, SetupAllocContext* pCtx);
/// The unit's per-view run buffer (vfunc +0x208)
SubmeshRun* AllocModelViewRunBuffer(SetupUnit& unit, sead::Heap* pAllocator);

/// The model unit as the setup sees it
struct SetupUnit {
    virtual ~SetupUnit() = default;
    /// The unit as a ModelUnit (a runtime type cast: itself, or null)
    virtual SetupUnit* AsModelUnit() { return this; }
    /// The name the unit's allocations go by
    virtual const char* GetHeapName() const { return nullptr; }
    virtual s32 GetShapeItemCount() const { return shapeCount; }
    virtual SetupShapeItem* GetShapeItem(s32 k) const { return ppItems[k]; }
    /// The second getter (+0x1f8; the same default)
    virtual SetupShapeItem* GetShapeItemB(s32 k) const { return ppItems[k]; }
    virtual s32 GetViewCount() const { return viewCount; }
    virtual s32 GetMaterialCount() const { return materialCount; }
    /// A material's four-component parameter (+0x158; not ported)
    virtual void SetMaterialParamFloat4(s32 material, s32 param, const f32 (&value)[4]) {}
    /// The material of shape k (the default reads the shape file)
    virtual s32 GetShapeMaterialIndex(s32 k) const { return pShapeEntries[k].GetResource()->materialIndex; }
    virtual void SetLodLimit(u32 limit) { lodCount = static_cast<u8>(limit); }
    virtual SetupShapeItem* CreateShapeItem(s32 k, sead::Heap* pAllocator) { return CreateModelShapeItem(*this, k, pAllocator); }
    virtual void CreateInstancing(const ModelInstancing& instancing, SetupAllocContext* pCtx) {
        CreateModelInstancing(*this, instancing, pCtx);
    }
    /// A view parameter changed (the class's reaction, not ported)
    /// Of the first view: every copy of the blocks is out of date
    virtual void OnViewParamChanged(s32 slot, u64 value, s32 view) {
        if (view == 0) MarkBlockCopies();
    }
    /// Its model object is made (+0x288: the engine sets the object's callbacks here)
    virtual void OnModelObjMade() {}
    /// Its place in the world (+0x298; not ported)
    virtual void SetWorldMatrix(const f32 (&rMatrix)[3][4], const f32 (&rScale)[3]) {}
    virtual SubmeshRun* AllocViewRunBuffer(sead::Heap* pAllocator) { return AllocModelViewRunBuffer(*this, pAllocator); }

    u32 GetCopyCount() const { return (ring >> 2) & 3u; }
    u32 GetAllCopiesMask() const { return (1u << GetCopyCount()) - 1u; }
    static constexpr u32 RingCopyMaskShift = 4;
    static constexpr u32 RingCopyMaskField = 0x70u;
    /// Every copy is out of date: in the ring state, and in the shapes' records too
    void MarkRingCopies() { ring = static_cast<u16>((ring & ~RingCopyMaskField) | (GetAllCopiesMask() << RingCopyMaskShift)); }
    /// ... and the materials'
    static constexpr u32 MaterialCopyMaskShift = 7;
    static constexpr u32 MaterialCopyMaskField = 0x380u;
    void MarkMaterialCopies() {
        ring = static_cast<u16>((ring & ~MaterialCopyMaskField) | (GetAllCopiesMask() << MaterialCopyMaskShift));
    }
    void MarkBlockCopies() {
        MarkRingCopies();
        const s32 count = GetShapeItemCount();
        for (s32 k = 0; k < count; ++k) pCopyRecords[k].copyMask = static_cast<u8>(GetAllCopiesMask());
    }
    const Material* GetMaterial(u16 m) const { return ppMaterials ? ppMaterials[m] : &pMaterials[m]; }

    u16 queryFlags = 0;                       // +0x010: see SetupQueryFlag
    u16 state = 0;                            // +0x012: see SetupUnitState
    u16 ring = 0;                             // +0x014: bits 2..3 the block copies, bits 4..6 a bit per copy
    u8 lodCount = 0;                          // +0x017
    s32 baseItemCount = 0;                    // +0x01c
    s32 drawItemCount = 0;                    // +0x020: with the shapes and the instances
    u16 visibleCount = 0;                     // +0x024
    u16* pVisibleShapes = nullptr;            // +0x030
    PassMaterialSet* pMaterialSet = nullptr;  // +0x038
    ModelLodBlock* pLodBlocks = nullptr;      // +0x040: one per view
    ModelInstanceSet* pInstanceSet = nullptr; // +0x048
    ModelUnitParams* pParams = nullptr;       // +0x078
    u32 sceneChangeHash = 0;                  // +0x0b0: the scene's number at +0x3c00
    const ModelFile* pFile = nullptr;         // [[+0x0d8]+0x60]+0x10
    const char* pFileName = nullptr;          // [[+0x0d8]+0x60]+0x3d0
    const u32* pBoneVisibility = nullptr;     // +0x0e0: a bit per bone
    const u32* pMaterialVisibility = nullptr; // +0x0e8: a bit per material
    u8 viewCount = 0;                         // +0x0f0
    u16 shapeCount = 0;                       // +0x0f4
    u16 materialCount = 0;                    // +0x0f6
    const nn::g3d::ShapeObj* pShapeEntries = nullptr;   // +0x100
    const Material* pMaterials = nullptr;        // +0x108
    const Material* const* ppMaterials = nullptr;   // +0x110
    SetupShapeItem** ppItems = nullptr;       // +0x158
    ShapeCopyRecord* pCopyRecords = nullptr;  // +0x160
    u8 hasTextures = 0;                       // +0x300: bit 0: a material has a texture of the scene's
    f32 unk2dc = 0.0f;                        // +0x2dc: 0.1 from the setup (meaning unknown)
    u16 unitFlags = 0;                        // +0x2fc: see SetupUnitFlag
};

/// The model manager ([scene+0x1e0]) as far as the LOD tables read it; the defaults are its constructor's
struct ModelManager {
    u8 reserved000[0x168] = {};      // +0x000
    f32 lodFar = 500.0f;             // +0x168
    f32 lodRadiusScale = 0.1f;       // +0x16c
    f32 lodRamp = 0.1f;              // +0x170
    f32 lodAreaScale = 0.02f;        // +0x174
    f32 lodRampLimit = 2000.0f;      // +0x178
    f32 lodOffset = 20.0f;           // +0x17c
    f32 lodScale = 0.6f;             // +0x180
    u8 lodOffsetByEnv = 0;           // +0x184: 1: the offset's scale by ModelInfo::envLodMode
    u8 reserved185[3] = {};          // +0x185
    f32 farExtent = 0.0f;            // +0x188: a model at least this large is far (the constructor's value unknown)
    u32 reserved18c = 0;             // +0x18c
    u32 occluderTriangles = 0;       // +0x190: the fewest triangles of an occluder (the constructor's value unknown)
    u8 bakeDevelop = 0;              // +0x194: 1: p_bake_develop from o_enable_bake_texture
    u8 reserved195[3] = {};          // +0x195
    u8 flags198 = 0;                 // +0x198: bit 3: the actors' models do not fade
    u8 reserved199[7] = {};          // +0x199
    u8 deform0[0x90] = {};           // +0x1a0: the parameters of the models with vertex deformation 0 ...
    u8 deform1[0x10] = {};           // +0x230: ... and 1 (only their addresses are used here)
};
static_assert(NN_OFFSETOF(ModelManager, lodFar) == 0x168);
static_assert(NN_OFFSETOF(ModelManager, lodOffsetByEnv) == 0x184);
static_assert(NN_OFFSETOF(ModelManager, occluderTriangles) == 0x190);
static_assert(NN_OFFSETOF(ModelManager, flags198) == 0x198);
static_assert(NN_OFFSETOF(ModelManager, deform0) == 0x1a0);
static_assert(NN_OFFSETOF(ModelManager, deform1) == 0x230);

namespace EnvLodMode {
constexpr s32 Near = 1;
constexpr s32 Middle = 2;
}  // namespace EnvLodMode

/// model_lod_table_write: the model's LOD distance (by its size, or a ramp from its radius to the limit) into the info
/// and every view's table. Units without ModelInfoFlag::LodTables keep their tables
void WriteModelLodTables(const ModelManager& manager, SetupUnit& unit);

/// The setup's step with the model's skinning and user data: the info's LOD kind, flags, deviations and levels
void SetupModelUserData(SetupUnit& unit, ModelInfo& info);
/// The setup's step after the material options: every material's MaterialState::Summary40Bit, from its shading with
/// ModelInfoFlag::MaterialState24, else off
void SetupMaterialState24(PassUnit& unit, u32 infoFlags);
/// model_view_param_set: a view's parameter word and its presence bit, the shape items' copies of the bits
void SetModelViewParam(SetupUnit& unit, s32 slot, u64 value, s32 view);

/// The actor's values and switches into the unit's info (model_unit_actor_info_flags)
void SetModelActorInfo(PassUnit& unit);
/// f_80519aa0: every material's state bit from its shading's option (PassUnit::GetMaterialStateOption)
void SyncMaterialStateOption(PassUnit& unit, u32 bit);
/// model_instance_setup's entry, up to the options: the ActorInfo flags, the state bits the shading sets, the view
/// entries' variant flags, the materials' pass requests cleared. False: the unit takes no setup
bool BeginModelInstanceSetup(PassUnit& unit);

/// The model's inner-material options
constexpr MaterialOptionName InnerMaterialOption = {"o_inner_material", 16};
constexpr MaterialOptionName InnerMaterialProbeOption = {"o_inner_material_probe", 22};

/// model_instance_setup's occluder step (model the setup's model, unit its ModelUnit cast): every item loses
/// OccluderSubmeshes and gets it back when its shape is not skinned, the model's item has two submeshes or more in
/// LOD 0, its info record allows it, neither inner-material option is set and LOD 0 has at least 3 x indexBound
/// indices; then the unit's CellOffsetOff / SubmeshPaths from recordBit9Set
void SetupModelOccluderFlags(u32 indexBound, SetupUnit& model, SetupUnit& unit, ModelInfo& info, bool recordBit9Set);

/// The setup's step with the cascade masks (when the shadow env asks for them): the masks; with the info flags'
/// PassFlag0 every material's pass flags bit 0 (the set and the material marked for the rebuild), and with AppearWithGlassTruth
/// every material faded and p_shadow_alpha 0
void SetupModelCascadeMasks(PassUnit& unit, ModelUnit& model, bool cascadeMasks, const ShadowQuality& q,
                            const f32 box[6]);
/// The setup's end (f_80513080): the pass bits when a material asked for the rebuild, the unit's link to the setup
/// (pSetup + 8), the far shape items
void FinishModelInstanceSetup(const u8* pSetup, PassUnit& unit);
void FinishModelInstanceSetup(ModelManager& manager, ModelUnit& unit);
/// SetModelMaterialFade on a model unit: the alpha of a material in every view, and whether it fades
void SetModelMaterialFade(ModelUnit& unit, s32 material, bool isFading, f32 alpha);
struct LocalShadowLight;
/// The model casts in the light's local shadow (the slot, NoLight: none): its materials no longer ask for the casts they
/// have in the passes; without a light they ask for them again
void SetModelLocalShadowLight(ModelUnit& unit, const LocalShadowLight& light);
void ClearModelLocalShadowLight(ModelUnit& unit);
/// The model's materials drawn as translucent while the actor's shown kind asks for it (those that cast nowhere else)
void SetModelTranslucent(ModelManager& manager, ModelUnit& unit, bool isOn);

// ---- Instance LOD selection -------------------------------------------------

namespace LodViewMask {
constexpr u32 View = 1u << 0;
constexpr s32 Cascade0Bit = 5;
constexpr u32 Cascade0 = 1u << Cascade0Bit;
constexpr u32 Cascades = 0xfu << Cascade0Bit;
}  // namespace LodViewMask

namespace LodViewRecordFlag {
constexpr u8 KeepLod = 1u << 0;
}  // namespace LodViewRecordFlag

struct InstanceViewRecord;
struct LodQuery;

/// The scene as its models' LOD owner ([model+0x88]): the first part of a RmScene, whose fields the rule reads
struct SceneLodSettings {
    /// The scene's rule for the LOD of one subject in one view: the gates, then the screen-size rule or the distance
    /// rule; the LOD before the minimum clamp
    GUEST_REPLACE() s32 CalcLod(InstanceViewRecord& rec, const LodQuery& query) const;
    /// What the cull calls
    GUEST_REPLACE() s32 SelectLod(InstanceViewRecord& rec, const LodQuery& query) const { return CalcLod(rec, query); }

    u64 gameVtable = 0;   // +0x00
};

constexpr s32 NoForcedLod = -1;

/// A model resource's handle: the model once loaded, the model file's handle and its dependencies' handles
struct ResourceHandle {
    const ModelUnit* pUnit = nullptr;              // +0x00
    engine::res::Handle handle;                    // +0x08
    s32 dependencyCount = 0;                       // +0x30
    u8 pad34[4] = {};                              // +0x34
    const engine::res::Handle* pDependencies = nullptr;  // +0x38
};
static_assert(sizeof(ResourceHandle) == 0x40);
static_assert(NN_OFFSETOF(ResourceHandle, handle) == 0x08);
static_assert(NN_OFFSETOF(ResourceHandle, dependencyCount) == 0x30);
static_assert(NN_OFFSETOF(ResourceHandle, pDependencies) == 0x38);

struct ResourceOwner {
    u8 reserved00[0xa0] = {};    // +0x00
    const u8* pLoaded = nullptr;  // +0xa0: non-zero once the resource is loaded
};
static_assert(NN_OFFSETOF(ResourceOwner, pLoaded) == 0xa0);

constexpr u32 ResourceSlotReady = 1u << 16;

struct ResourceSlot {
    /// Its model; null: not loaded
    const ModelUnit* GetReadyUnit() const;
    /// The same without the owner's part
    const ModelUnit* GetLoadedUnit() const;

    const ResourceOwner* pOwner = nullptr;    // +0x00
    const ResourceHandle* pHandle = nullptr;  // +0x08
    u8 reserved10[0x28] = {};                 // +0x10
    s32 unk38 = 0;                            // +0x38
    u32 status = 0;                           // +0x3c
};
static_assert(sizeof(ResourceSlot) == 0x40);
static_assert(NN_OFFSETOF(ResourceSlot, pHandle) == 0x08);
static_assert(NN_OFFSETOF(ResourceSlot, status) == 0x3c);

/// LodInstanceResource::flags
enum class LodInstanceResourceFlag : u32 {
    None = 0,
    LodSeedWritten = 1u << 20,          // WriteShapeBlockLodSeed's (game::ActorSlot::flags)
};
NN_UTIL_ENUM_FLAGS(LodInstanceResourceFlag)

/// The instance's model resource ([instance+0x18]).
struct LodInstanceResource {
    u8 reserved00[8] = {};              // +0x00
    u32 placementHash = 0;              // +0x08
    u8 reserved0c[8] = {};              // +0x0c
    LodInstanceResourceFlag flags = LodInstanceResourceFlag::None;  // +0x14
    nn::util::Float3 position = {};     // +0x18
    u8 reserved24[0x58 - 0x24] = {};    // +0x24
    const ActorInfoRecord* pActorInfo = nullptr;   // +0x58
    u8 reserved60[8] = {};              // +0x60
    const ResourceSlot* pSlot = nullptr;  // +0x68
    u8 reserved70[0xb0 - 0x70] = {};    // +0x70
    agl::utl::BymlIter controllerParams;   // +0xb0: its GameModelController_* values and WaterFogType
};
static_assert(NN_OFFSETOF(LodInstanceResource, flags) == 0x14);
static_assert(NN_OFFSETOF(LodInstanceResource, pActorInfo) == 0x58);
static_assert(NN_OFFSETOF(LodInstanceResource, pSlot) == 0x68);
static_assert(NN_OFFSETOF(LodInstanceResource, controllerParams) == 0xb0);

struct QueryBlock;

struct InstanceViewRecord {
    const u8* pLodSource = nullptr;           // +0x00: &lod (the computed LOD), or a byte holding a forced LOD
    u32 visibilityMask = 0;                   // +0x08: bit 0 the view, bits 5..8 the shadow cascades
    f32 screenSize = 0.0f;                    // +0x0c
    f32 viewDepth = 0.0f;                     // +0x10
    u8 lod = 0;                               // +0x14
    u8 occluderBits = 0;                      // +0x15
    u8 flags = 0;                             // +0x16: LodViewRecordFlag
    u8 pad17 = 0;                             // +0x17
    QueryBlock* pQueryBlock = nullptr;        // +0x18
    const QueryBlock* pPreviousBlock = nullptr;  // +0x20
    u32 querySlotCount = 0;                   // +0x28
    u32 previousSlotCount = 0;                // +0x2c
    u64 resultSum = 0;                        // +0x30
    f32 resultRatio = 0.0f;                   // +0x38
    u32 readbackFrame = 0;                    // +0x3c
};
static_assert(sizeof(InstanceViewRecord) == 0x40);
static_assert(NN_OFFSETOF(InstanceViewRecord, visibilityMask) == 0x08);
static_assert(NN_OFFSETOF(InstanceViewRecord, screenSize) == 0x0c);
static_assert(NN_OFFSETOF(InstanceViewRecord, viewDepth) == 0x10);
static_assert(NN_OFFSETOF(InstanceViewRecord, lod) == 0x14);
static_assert(NN_OFFSETOF(InstanceViewRecord, occluderBits) == 0x15);
static_assert(NN_OFFSETOF(InstanceViewRecord, flags) == 0x16);
static_assert(NN_OFFSETOF(InstanceViewRecord, pQueryBlock) == 0x18);
static_assert(NN_OFFSETOF(InstanceViewRecord, pPreviousBlock) == 0x20);
static_assert(NN_OFFSETOF(InstanceViewRecord, querySlotCount) == 0x28);
static_assert(NN_OFFSETOF(InstanceViewRecord, previousSlotCount) == 0x2c);
static_assert(NN_OFFSETOF(InstanceViewRecord, resultSum) == 0x30);
static_assert(NN_OFFSETOF(InstanceViewRecord, resultRatio) == 0x38);
static_assert(NN_OFFSETOF(InstanceViewRecord, readbackFrame) == 0x3c);

/// The occluder test's bits 1..2 (LodQuery::occluderBits): with either set, the instance counts as in the cascades
/// only if its record has LodViewMask::Cascade0.
constexpr u32 LodOccluderTestBits = 0x6u;

/// The model's per-view LOD table (the first 0x50 bytes of its 0x100-byte LOD block).
struct LodTable {
    f32 distance = 0.0f;           // +0x00: the distance the rules start from
    f32 unk04 = 0.0f;              // +0x04
    f32 stepScale = 0.0f;          // +0x08: scales the distance into LOD steps
    f32 sizeThresholds[16] = {};   // +0x0c: the size rule: LOD k + 1 below threshold k
    u8 cascadeCut = 0;             // +0x4c: from this LOD on the instance drops its cascade bits
    u8 pad4d[3] = {};              // +0x4d
};
static_assert(sizeof(LodTable) == 0x50);
static_assert(NN_OFFSETOF(LodTable, stepScale) == 0x08);
static_assert(NN_OFFSETOF(LodTable, sizeThresholds) == 0x0c);
static_assert(NN_OFFSETOF(LodTable, cascadeCut) == 0x4c);

struct ViewCamera;

/// What the cull hands the LOD choice for one subject (an instance or the model unit) and view.
struct LodQuery {
    const LodTable* pLodTable = nullptr;      // +0x00: the model's table of the view
    const ViewCamera* pCamera = nullptr;      // +0x08
    const f32* pSphere = nullptr;             // +0x10: the sphere the record was tested with
    const SceneLodSettings* pOwner = nullptr;  // +0x18: null runs the owner-less rule
    u32 viewIndex = 0;                        // +0x20
    u32 occluderBits = 0;                     // +0x24
    s32 minLod = 0;                           // +0x28
    s32 lodCount = 0;                         // +0x2c
    f32 viewDepthLimit = 0.0f;                // +0x30: the owner-less rule's depth limit
    const void* pSubject = nullptr;           // +0x38: the ModelInstance (subjectIsInstance) or the ModelUnit
    u32 subjectIsInstance = 0;                // +0x40
};

extern const u8 s_OwnerlessDistanceRule;

/// A texture of the scene's pool, or a member of one's set
struct SceneTexture {
    char* pName = nullptr;                    // +0xa0: a buffer
    s32 nameSize = 0;                         // +0xa8
    u8 object[1] = {};                        // +0x1a8: what the material gets (its type is not read)
    u8 poolIndex = 0;                         // +0x361
    s32 memberCount = 0;                      // +0x6f0
    SceneTexture* const* ppMembers = nullptr; // +0x6f8
};

/// The scene's pool ([+0x3108])
struct SceneTexturePool {
    s32 count = 0;                            // +0x1c0
    SceneTexture* pTextures = nullptr;        // +0x1c8
};

/// The scene as the materials' textures read it
struct SceneTextures {
    u32 unk3b0 = 0;                           // +0x3b0: for the materials' scene parameter
    SceneTexturePool* pPool = nullptr;        // +0x3108
    s32 listCount = 0;                        // +0x3af0
    SceneTexture* const* ppList = nullptr;    // +0x3af8: only their names
    u32 sceneChangeHash = 0;                  // +0x3c00
};

/// The materials' textures of the scene's pool, for the shapes whose programs read them (gsys_ModelTextures.cpp)
void UpdateMaterialTextures(SetupUnit& unit, const SceneTextures& scene);
/// Writes the scene's number (its meaning is unknown) into the materials' scene parameter as (number, 0, 0, 1), and
/// updates their textures. A virtual function of the model units.
void UpdateUnitFromScene(SetupUnit& unit, const SceneTextures& scene);
/// The unit's update before the cull: the textures again, while a material has one
void PreUpdateModelUnit(SetupUnit& unit, const SceneTextures& scene);
/// Whether a program of the shape reads sampler `index`
bool HasSampler(const ShapeResource& shape, s32 index);

}  // namespace gsys
