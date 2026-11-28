#pragma once

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/types.h"

namespace agl {

namespace GeometryMode {
constexpr u8 kMode1 = 1;
}  // namespace GeometryMode

namespace ContextFlag {
constexpr s32 kPrecompiledListsBit = 5;
constexpr u32 kGeometryMode1 = 1u << 14;
constexpr u32 kMaskSel40 = 1u << 16;
constexpr u32 kMaskSel20 = 1u << 17;
constexpr u32 kMaskSel80 = 1u << 18;
constexpr u32 kMaskSels = kMaskSel40 | kMaskSel20 | kMaskSel80;
}  // namespace ContextFlag

struct JobHolder {
    u64 reserved00 = 0;
    nn::gfx::CommandBuffer commandBuffer{};
};
static_assert(NN_OFFSETOF(JobHolder, commandBuffer) == 0x08);
static_assert(sizeof(JobHolder) == 0xe0);

struct ShapeResource {
    u8 reserved00[0x08] = {};
    const void* pFshp = nullptr;
    u8 reserved10[0x638 - 0x10] = {};
    const void* pLodDrawLists = nullptr;
    u8 reserved640[0x69e - 0x640] = {};
    u8 geometryMode = 0;
    u8 meshKind = 0;
    u32 reserved6a0 = 0;
    u32 meshTaskCount = 0;
};
static_assert(NN_OFFSETOF(ShapeResource, pFshp) == 0x08);
static_assert(NN_OFFSETOF(ShapeResource, pLodDrawLists) == 0x638);
static_assert(NN_OFFSETOF(ShapeResource, geometryMode) == 0x69e);
static_assert(NN_OFFSETOF(ShapeResource, meshKind) == 0x69f);
static_assert(NN_OFFSETOF(ShapeResource, meshTaskCount) == 0x6a4);
static_assert(sizeof(ShapeResource) == 0x6a8);

struct DrawContext {
    u64 passWord = 0;
    u8 reserved08[0x10] = {};
    const void* pRenderPass = nullptr;
    u8 reserved20[0x08] = {};
    JobHolder* pJob = nullptr;
    u8 reserved30[0x08] = {};
    u8 viewSlot = 0;
    u8 passByte = 0;
    u8 reserved3a = 0;
    u8 geometryMode = 0;
    u8 reserved3c[0x14] = {};
    s32 triangleCount = 0;
    s32 occluderIndexThreshold = 0;
    u8 reserved58[2] = {};
    u8 stateClass = 0xff;
    s8 stateGroup = -1;
    u32 flags = 0;
    u8 reserved60 = 0;
    u8 unk61 = 0;
    u8 slotOverride = 0xff;
    u8 viewIndex = 0xff;
    u32 reserved64 = 0;
    u32 stateClassMask = 0;
    u8 reserved6c[0xe8 - 0x6c] = {};
    const void* pOccluder = nullptr;
    u8 reservedF0[0x168 - 0xf0] = {};
    u8* pScratch = nullptr;
    u32 scratchSize = 0;
    u32 reserved174 = 0;

    static constexpr u32 kNoSlot = 0xff;

    bool SetGeometryMode(const ShapeResource& shape);
};
static_assert(NN_OFFSETOF(DrawContext, pRenderPass) == 0x18);
static_assert(NN_OFFSETOF(DrawContext, pJob) == 0x28);
static_assert(NN_OFFSETOF(DrawContext, viewSlot) == 0x38);
static_assert(NN_OFFSETOF(DrawContext, passByte) == 0x39);
static_assert(NN_OFFSETOF(DrawContext, geometryMode) == 0x3b);
static_assert(NN_OFFSETOF(DrawContext, triangleCount) == 0x50);
static_assert(NN_OFFSETOF(DrawContext, occluderIndexThreshold) == 0x54);
static_assert(NN_OFFSETOF(DrawContext, stateClass) == 0x5a);
static_assert(NN_OFFSETOF(DrawContext, stateGroup) == 0x5b);
static_assert(NN_OFFSETOF(DrawContext, flags) == 0x5c);
static_assert(NN_OFFSETOF(DrawContext, unk61) == 0x61);
static_assert(NN_OFFSETOF(DrawContext, slotOverride) == 0x62);
static_assert(NN_OFFSETOF(DrawContext, viewIndex) == 0x63);
static_assert(NN_OFFSETOF(DrawContext, stateClassMask) == 0x68);
static_assert(NN_OFFSETOF(DrawContext, pOccluder) == 0xe8);
static_assert(NN_OFFSETOF(DrawContext, pScratch) == 0x168);
static_assert(NN_OFFSETOF(DrawContext, scratchSize) == 0x170);
static_assert(sizeof(DrawContext) == 0x178);

bool SetGeometryMode(DrawContext& ctx, const ShapeResource& shape);

enum class ShaderStage : s32 {
    kVertex = 0,
    kFragment = 1,
    kGeometry = 2,
    kCompute = 5,
    kTask = 6,
    kMesh = 7,
    kStage8 = 8,
};

nn::gfx::ShaderStage ToGfxShaderStage(ShaderStage stage);

namespace LocationWord {
constexpr u32 kNone = 0xffffffffu;
constexpr u32 kNoSlot = 0xffu;
constexpr s32 kSlot1Shift = 8;
constexpr s32 kSlot2Shift = 16;
constexpr s32 kModeShift = 24;
constexpr s32 kModeHighShift = 25;
constexpr u32 kModeHigh = 0x7fu;
}  // namespace LocationWord

enum class LocationMode : u8 {
    kGraphics = 0xff,
    kMesh = 0xfe,
    kAllStages = 0xfb,
    kCompute = 0xfd,
    kStage8 = 0xfc,
};

constexpr u32 kUniformBlockAlignment = 0x100;

class UniformBlock {
public:
    static constexpr s32 kCurrentCopyShift = 4;

    virtual u32 GetAlignment() const { return kUniformBlockAlignment; }
    virtual void BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, usize size) const;

    bool Bind(nn::gfx::CommandBuffer* pCmd, u32 location, s32 element) const;
    bool Bind(JobHolder& job, u32 location, s32 element) const { return Bind(&job.commandBuffer, location, element); }

    void SetSize(u32 size) { m_Size = size; }
    u32 GetSize() const { return m_Size; }
    void SetElementCount(u16 count) { m_ElementCount = count; }
    u16 GetElementCount() const { return m_ElementCount; }
    void SetCopies(u8 copies) { m_Copies = copies; }
    u8 GetCopies() const { return m_Copies; }
    void SetBaseAddress(u64 address) { m_BaseAddress = address; }
    u64 GetBaseAddress() const { return m_BaseAddress; }
    void SetStorageAlignment(u32 alignment) { m_StorageAlignment = alignment; }
    u32 GetStorageAlignment() const { return m_StorageAlignment; }

protected:
    ~UniformBlock() = default;

    u8 m_Reserved08[0x40 - 0x08] = {};
    u32 m_Size = 0;
    u32 m_Reserved44 = 0;
    u16 m_ElementCount = 0;
    u8 m_Copies = 0;
    u8 m_Reserved4b[0x80 - 0x4b] = {};
    u64 m_BaseAddress = 0;
    u32 m_StorageAlignment = 0;
    u32 m_Reserved8c = 0;

    friend struct UniformBlockLayoutAssert;
};
static_assert(sizeof(UniformBlock) == 0x90);

class ShaderStorageBlock : public UniformBlock {
public:
    u32 GetAlignment() const override { return m_StorageAlignment; }
    void BindStage(nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address, usize size) const override;

protected:
    ~ShaderStorageBlock() = default;
};
static_assert(sizeof(ShaderStorageBlock) == 0x90);

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
struct UniformBlockLayoutAssert {
    static_assert(NN_OFFSETOF(UniformBlock, m_Size) == 0x40);
    static_assert(NN_OFFSETOF(UniformBlock, m_ElementCount) == 0x48);
    static_assert(NN_OFFSETOF(UniformBlock, m_Copies) == 0x4a);
    static_assert(NN_OFFSETOF(UniformBlock, m_BaseAddress) == 0x80);
    static_assert(NN_OFFSETOF(UniformBlock, m_StorageAlignment) == 0x88);
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

bool BindTextureLocation(nn::gfx::CommandBuffer* pCmd, u32 location, const nn::gfx::DescriptorSlot& textureSlot,
                         const nn::gfx::DescriptorSlot& samplerSlot);

struct ResString {
    u16 length;
    char text[2];
};

struct ResMaterialTex {
    u8 unk00[0x18] = {};
    u64* pViews = nullptr;
    const ResString* const* ppTextureNames = nullptr;
    u8 unk28[0x70] = {};
    u64* pSlots = nullptr;
    u8 unkA0[2] = {};
    u8 textureCount = 0;
    u8 unkA3[0x0d] = {};
};
static_assert(NN_OFFSETOF(ResMaterialTex, pViews) == 0x18);
static_assert(NN_OFFSETOF(ResMaterialTex, ppTextureNames) == 0x20);
static_assert(NN_OFFSETOF(ResMaterialTex, pSlots) == 0x98);
static_assert(NN_OFFSETOF(ResMaterialTex, textureCount) == 0xa2);
static_assert(sizeof(ResMaterialTex) == 0xb0);

struct ResModelTex {
    u8 unk00[0x38] = {};
    ResMaterialTex* pMaterials = nullptr;
    u8 unk40[0x2c] = {};
    u16 materialCount = 0;
    u8 unk6e[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResModelTex, pMaterials) == 0x38);
static_assert(NN_OFFSETOF(ResModelTex, materialCount) == 0x6c);
static_assert(sizeof(ResModelTex) == 0x78);

struct ResPatternInfo {
    u8 unk00[8] = {};
    u16 curveIndex = 0;
    u16 constantIndex = 0;
    u8 unk0c[4] = {};
};
static_assert(NN_OFFSETOF(ResPatternInfo, curveIndex) == 0x08);
static_assert(NN_OFFSETOF(ResPatternInfo, constantIndex) == 0x0a);
static_assert(sizeof(ResPatternInfo) == 0x10);

struct ResPatternConstant {
    u8 unk00[4] = {};
    s32 value = 0;
};
static_assert(NN_OFFSETOF(ResPatternConstant, value) == 0x04);
static_assert(sizeof(ResPatternConstant) == 0x08);

struct CurveCache;

struct ResAnimCurve {
    u8 bytes[0x30] = {};

    s32 EvalInt(CurveCache& cache, f32 frame) const;
};
static_assert(sizeof(ResAnimCurve) == 0x30);

struct ResPerMaterialAnim {
    u8 unk00[0x10] = {};
    const ResPatternInfo* pPatternInfos = nullptr;
    const ResAnimCurve* pCurves = nullptr;
    const ResPatternConstant* pConstants = nullptr;
    u8 unk28[0x0c] = {};
    u16 patternCount = 0;
    u8 unk36[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pPatternInfos) == 0x10);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pCurves) == 0x18);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pConstants) == 0x20);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, patternCount) == 0x34);
static_assert(sizeof(ResPerMaterialAnim) == 0x40);

struct ResMaterialAnim {
    u8 unk00[8] = {};
    const ResString* pName = nullptr;
    u8 unk10[0x18] = {};
    const ResPerMaterialAnim* pPerMaterial = nullptr;
    u8 unk30[0x32] = {};
    u16 perMaterialCount = 0;
    u8 unk64[8] = {};
    u16 textureCount = 0;
    u8 unk6e[2] = {};
};
static_assert(NN_OFFSETOF(ResMaterialAnim, pName) == 0x08);
static_assert(NN_OFFSETOF(ResMaterialAnim, pPerMaterial) == 0x28);
static_assert(NN_OFFSETOF(ResMaterialAnim, perMaterialCount) == 0x62);
static_assert(NN_OFFSETOF(ResMaterialAnim, textureCount) == 0x6c);
static_assert(sizeof(ResMaterialAnim) == 0x70);

struct ResFileTex {
    u8 unk00[0x20] = {};
    const ResString* pName = nullptr;
    ResModelTex* pModels = nullptr;
    u8 unk30[0x38] = {};
    const ResMaterialAnim* pMaterialAnims = nullptr;
    u8 unk70[0x6c] = {};
    u16 modelCount = 0;
    u8 unkDe[6] = {};
    u16 materialAnimCount = 0;
    u8 unkE6[2] = {};
};
static_assert(NN_OFFSETOF(ResFileTex, pName) == 0x20);
static_assert(NN_OFFSETOF(ResFileTex, pModels) == 0x28);
static_assert(NN_OFFSETOF(ResFileTex, pMaterialAnims) == 0x68);
static_assert(NN_OFFSETOF(ResFileTex, modelCount) == 0xdc);
static_assert(NN_OFFSETOF(ResFileTex, materialAnimCount) == 0xe4);
static_assert(sizeof(ResFileTex) == 0xe8);

struct TexData {
    u8 unk00[0x88] = {};
    u64 view = 0;
    u64 slot = 0;
};
static_assert(NN_OFFSETOF(TexData, view) == 0x88);
static_assert(NN_OFFSETOF(TexData, slot) == 0x90);
static_assert(sizeof(TexData) == 0x98);

struct TexRequest;
struct NameBuffer;
struct TexNameKey;
union TexHandle;
struct BindTexturesArg;
struct BindTexturesArgHead;

struct TexResMgr {
    u8 unk08[0x08] = {};
    char* pPath = nullptr;
    s32 pathCap = 0;
    u32 reserved1c = 0;

    virtual bool IsNameResolverEnabled() const;
    virtual void ResolveName(NameBuffer& buf, const char** ppFileName, const char** ppTextureName,
                             const ResFileTex* pFile);
    virtual TexData* RequestTexture(const TexRequest& req, u32 flags);
    virtual void FindHandle(TexHandle& out, const TexNameKey& key);
    virtual void ReleaseHandle(TexHandle& handle);
    virtual u32 BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, u64 arg28,
                                        u8 secondRequest, u64 arg40, u64 dummyOwner);
    virtual void Rollback(const BindTexturesArgHead& head, s32 bound);

    u32 BindResTextures(const BindTexturesArg& arg);

    ~TexResMgr() = default;
};
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif
static_assert(NN_OFFSETOF(TexResMgr, pPath) == 0x10);
static_assert(NN_OFFSETOF(TexResMgr, pathCap) == 0x18);
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif
static_assert(sizeof(TexResMgr) == 0x20);

struct TexRequest {
    const char* pPrefix = nullptr;
    const char* pName = nullptr;
    u64 arg28 = 0;
    u8 second = 0;
    u8 unk19[7] = {};
    u64 arg40 = 0;
    u64 dummyOwner = 0;
};
static_assert(sizeof(TexRequest) == 0x30);

struct CurveCache {
    u32 frameBits;
    u8 unk04[0x18];
    u8 valid;
    u8 unk1d[0x13];
};
static_assert(sizeof(CurveCache) == 0x30);

union RequestArea {
    TexRequest request;
    CurveCache cache;
    RequestArea() : request() {}
};
static_assert(sizeof(RequestArea) == 0x30);

struct NameBuffer {
    char* pPtr = nullptr;
    s32 cap = 0;
    char text[0x7e] = {};
};
static_assert(NN_OFFSETOF(NameBuffer, pPtr) == 0x00);
static_assert(NN_OFFSETOF(NameBuffer, cap) == 0x08);
static_assert(NN_OFFSETOF(NameBuffer, text) == 0x0c);

struct TexNameKey {
    u32 hash = 0;
    u32 unk04 = 0;
    const char* pName = nullptr;
};
static_assert(NN_OFFSETOF(TexNameKey, pName) == 0x08);
static_assert(sizeof(TexNameKey) == 0x10);

union TexHandle {
    const char* pTextureName;
    u64 words[2];
    TexHandle() : words{0, 0} {}
};
static_assert(sizeof(TexHandle) == 0x10);

struct BindTexturesArg {
    const ResFileTex* pFile = nullptr;
    u8 bindMaterials = 0;
    u8 bindAnims = 0;
    u8 listedOnly = 0;
    u8 unk0b[5] = {};
    const char* const* ppAnimNames = nullptr;
    const f32* pAnimFrames = nullptr;
    s32 animCount = 0;
    u8 unk24[4] = {};
    u64 arg28 = 0;
    u64 arg30 = 0;
    u8 secondRequest = 0;
    u8 unk39[7] = {};
    u64 arg40 = 0;
    u64 dummyOwner = 0;
};
static_assert(NN_OFFSETOF(BindTexturesArg, pFile) == 0x00);
static_assert(NN_OFFSETOF(BindTexturesArg, bindMaterials) == 0x08);
static_assert(NN_OFFSETOF(BindTexturesArg, ppAnimNames) == 0x10);
static_assert(NN_OFFSETOF(BindTexturesArg, animCount) == 0x20);
static_assert(NN_OFFSETOF(BindTexturesArg, secondRequest) == 0x38);
static_assert(NN_OFFSETOF(BindTexturesArg, dummyOwner) == 0x48);
static_assert(sizeof(BindTexturesArg) == 0x50);

struct BindTexturesArgHead {
    u8 bytes[0x38] = {};
};
static_assert(sizeof(BindTexturesArgHead) == 0x38);

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg);

inline u32 Crc32bStep(u32 crc, u8 byte) {
    crc ^= byte;
    for (s32 i = 0; i < 8; ++i) {
        crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return crc;
}

inline u32 CalcTextureNameHash(const char* pStr) {
    if (!pStr) return 0;
    u8 c = static_cast<u8>(pStr[0]);
    if (c == 0) return 0;
    u32 crc = 0xffffffffu;
    const char* p = pStr + 1;
    do {
        crc = Crc32bStep(crc, c);
        c = static_cast<u8>(*p++);
    } while (c != 0);
    return ~crc;
}

}  // namespace agl
