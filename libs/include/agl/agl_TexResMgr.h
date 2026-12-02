#pragma once

#include <limits>
#include <new>

#include "agl/agl_TexData.h"
#include "agl/agl_TexNameLock.h"
#include "agl/agl_TextureData.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/util/util_ResDic.h"
#include "sead/sead_SafeString.h"

namespace agl {

struct ResString {
    u16 length;
    char text[2];
};

struct ResMaterialTex {
    u8 unk00[0x18] = {};
    const nn::gfx::TextureView** ppViews = nullptr;
    const ResString* const* ppTextureNames = nullptr;
    u8 unk28[0x70] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;
    u8 unkA0[2] = {};
    u8 textureCount = 0;
    u8 unkA3[0x0d] = {};
};
static_assert(NN_OFFSETOF(ResMaterialTex, ppViews) == 0x18);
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
    const nn::util::ResString* pName = nullptr;   // +0x00: the sampler's
    static constexpr u16 kConstant = 0xffff;   // curveIndex: a constant
    u16 curveIndex = 0;
    u16 constantIndex = 0;
    s8 samplerIndex = -1;                      // +0x0c: the sampler in the model the file was made for, or -1
    u8 unk0d[3] = {};
};
static_assert(NN_OFFSETOF(ResPatternInfo, curveIndex) == 0x08);
static_assert(NN_OFFSETOF(ResPatternInfo, constantIndex) == 0x0a);
static_assert(sizeof(ResPatternInfo) == 0x10);

struct ResPatternConstant {
    u32 targetOffset = 0;   // +0x00: in the parameter's values
    s32 value = 0;
};
static_assert(NN_OFFSETOF(ResPatternConstant, value) == 0x04);
static_assert(sizeof(ResPatternConstant) == 0x08);

struct CurveCache;

/// A curve over the frames of an animation
struct ResAnimCurve {
    enum FrameType : u32 { FrameType_Float, FrameType_Fixed, FrameType_Byte };
    enum KeyType : u32 { KeyType_Word, KeyType_Half, KeyType_Byte };
    enum CurveType : u32 { CurveType_Cubic, CurveType_Linear, CurveType_BakedFloat, CurveType_StepFloat, CurveType_StepInt, CurveType_BakedInt, CurveType_StepBool, CurveType_BakedBool, CurveType_Slerp, CurveType_Nlerp, CurveType_Squad };
    enum WrapMode : u32 { WrapMode_Clamp, WrapMode_Repeat, WrapMode_Mirror, WrapMode_RelativeRepeat };

    const void* pFrames = nullptr;   // +0x00: the keys' frames (FrameType)
    const void* pKeys = nullptr;     // +0x08: their values (KeyType, or a bit each)
    u16 flags = 0;                   // +0x10: see the getters
    u16 keyCount = 0;                // +0x12
    u32 targetOffset = 0;            // +0x14: in the parameter's values; a bone's number
    f32 startFrame = 0.0f;           // +0x18
    f32 endFrame = 0.0f;             // +0x1c
    union {
        f32 frameScale = 1.0f;       // +0x20: of scaled key frames
        f32 resultScale;             // +0x20: of a float curve's value (no cached one)
    };
    union {
        s32 offset = 0;              // +0x24: added to every value
        f32 resultOffset;            // +0x24: of a float curve's scaled value
        f32 valueScale;              // +0x24: of a value-cached curve's half and byte keys
    };
    union {
        s32 delta = 0;               // +0x28: the change over the whole curve (WrapMode_RelativeRepeat)
        f32 resultDelta;             // +0x28: of a float curve, the change over the whole curve
        f32 valueOffset;             // +0x28: of a value-cached curve's half and byte keys
    };
    f32 cachedDelta = 0.0f;          // +0x2c: a value-cached curve's change over the whole curve

    FrameType GetFrameType() const { return static_cast<FrameType>(flags & 3u); }
    KeyType GetKeyType() const { return static_cast<KeyType>(flags >> 2 & 3u); }
    CurveType GetCurveType() const { return static_cast<CurveType>(flags >> 4 & 0xfu); }
    WrapMode GetPreWrap() const { return static_cast<WrapMode>(flags >> 8 & 3u); }
    WrapMode GetPostWrap() const { return static_cast<WrapMode>(flags >> 12 & 3u); }
    bool HasScaledFrames() const { return (flags >> 10 & 1u) != 0; }
    bool IsRotation() const { return GetCurveType() >= CurveType_Slerp; }
    bool IsValueCached() const { return (flags >> 14 & 1u) != 0; }

    /// The curve at a frame (agl_AnimCurve.cpp)
    s32 EvalInt(CurveCache& cache, f32 frame) const;
    f32 EvalFloat(CurveCache& cache, f32 frame) const;
    /// A rotation curve, a quaternion (agl_AnimCurveRotation.cpp)
    nn::util::Float4 EvalRotation(CurveCache& cache, f32 frame) const;
    /// The frame within a value-cached curve, and what the turns add to its value (agl_AnimCurveCached.cpp)
    f32 WrapFrameCached(f32 frame, f32& offset) const;
    f32 WrapFrameCached(f32 frame, s32& repeats) const;

private:
    /// The frame on the curve; of a relative repeat, how often the change over the whole curve is added
    f32 WrapFrame(f32 frame, s32& repeats) const;
    /// Of a curve whose values the cache keeps (agl_AnimCurveCached.cpp)
    s32 EvalIntCached(CurveCache& cache, f32 frame) const;
    f32 EvalFloatCached(CurveCache& cache, f32 frame) const;
    /// The key a frame follows, into the cache, as the two kinds of curves search it
    void UpdateKey(CurveCache& cache, f32 frame) const;
    void UpdateKeyCached(CurveCache& cache, f32 frame) const;
    /// A rotation curve's change over the whole curve: the pointer in place of the last two words
    const nn::util::Float4& GetRotationDelta() const;
};
static_assert(sizeof(ResAnimCurve) == 0x30);

/// A shader parameter's animation
struct ResParamAnim {
    const nn::util::ResString* pName = nullptr;   // +0x00
    u16 firstCurve = 0;                 // +0x08: its curves: the integer ones, then the float ones
    u16 floatCurveCount = 0;            // +0x0a
    u16 intCurveCount = 0;              // +0x0c
    u16 firstConstant = 0;              // +0x0e
    u16 constantCount = 0;              // +0x10
    u16 paramIndex = 0;                 // +0x12: the parameter in the model the file was made for, or 0xffff
    u8 unk14[4] = {};
};
static_assert(sizeof(ResParamAnim) == 0x18);
static_assert(NN_OFFSETOF(ResParamAnim, paramIndex) == 0x12);

struct ResPerMaterialAnim {
    static constexpr u16 kNone = 0xffff;
    const ResString* pName = nullptr;          // +0x00: the material's
    const ResParamAnim* pParamAnims = nullptr; // +0x08
    const ResPatternInfo* pPatternInfos = nullptr;
    const ResAnimCurve* pCurves = nullptr;
    const ResPatternConstant* pConstants = nullptr;
    u16 firstParamResult = 0;                  // +0x28: where its results begin, or kNone
    u16 firstPatternResult = 0;                // +0x2a
    u16 visibilityResult = 0;                  // +0x2c
    u16 visibilityCurve = 0;                   // +0x2e: or kNone
    u16 visibilityConstant = 0;                // +0x30: or kNone
    u16 paramCount = 0;                        // +0x32
    u16 patternCount = 0;
    u8 unk36[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pPatternInfos) == 0x10);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pCurves) == 0x18);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pConstants) == 0x20);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, firstParamResult) == 0x28);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, patternCount) == 0x34);
static_assert(sizeof(ResPerMaterialAnim) == 0x40);

struct ResMaterialAnim {
    u8 unk00[8] = {};
    const ResString* pName = nullptr;
    u8 unk10[0x18] = {};
    const ResPerMaterialAnim* pPerMaterial = nullptr;
    const nn::gfx::TextureView** ppViews = nullptr;     // +0x30
    const ResString* const* ppTextureNames = nullptr;   // +0x38
    u8 unk40[0x10] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;          // +0x50
    u8 unk58[0xa] = {};
    u16 perMaterialCount = 0;
    u8 unk64[8] = {};
    u16 textureCount = 0;
    u8 unk6e[2] = {};

    static constexpr s32 kMaxUnique = 0x44;   // (the engine's array; it has no check)
    s32 CollectTextures(s32 (&textures)[kMaxUnique], f32 frame) const;
};
static_assert(NN_OFFSETOF(ResMaterialAnim, pName) == 0x08);
static_assert(NN_OFFSETOF(ResMaterialAnim, pPerMaterial) == 0x28);
static_assert(NN_OFFSETOF(ResMaterialAnim, ppViews) == 0x30);
static_assert(NN_OFFSETOF(ResMaterialAnim, ppTextureNames) == 0x38);
static_assert(NN_OFFSETOF(ResMaterialAnim, pSlots) == 0x50);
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

struct BindTexturesArg;
struct TextureRetry;
struct TexResMgr;

struct TexRequest {
    const char* pPrefix = nullptr;          // +0x00: the folder; the manager's when empty
    const char* pName = nullptr;            // +0x08
    TextureListener* pListener = nullptr;   // +0x10
    u8 second = 0;                          // +0x18: bit 0: not one in memory, its file
    u8 unk19[7] = {};
    u64 arg40 = 0;                          // +0x20
    u64 dummyOwner = 0;                     // +0x28
};
static_assert(sizeof(TexRequest) == 0x30);

struct TextureRequestResult {
    static constexpr u32 Status_Ready = 2;
    static constexpr u32 Status_Default = static_cast<u32>(-2);   // its texels are the default texture's
    TexData* pTexture = nullptr;
    u32 status = 0;
};

/// What the manager calls for a texture it is to get in any way: a bound member function, the graphics system's retry
struct TextureRetryCall {
    virtual TextureRequestResult Request(const TexRequest& req);
    virtual bool IsSet() const { return true; }

    TextureRetry* pOwner = nullptr;   // +0x08
    u64 method[2] = {};               // +0x10
    ~TextureRetryCall() = default;
};
static_assert(sizeof(TextureRetryCall) == 0x20);

/// A file of the resource system, held open
struct TextureFileHandle {
    u8 flags = 1;       // +0x00
    u8 unk01 = 0;
    u8 unk02[2] = {};
    u32 error = 0;      // +0x04
    u8 unk08[0x20] = {};
};
static_assert(sizeof(TextureFileHandle) == 0x28);

/// What a loaded file is registered for
struct TextureFileRequest {
    TexResMgr* pMgr;
    const TexNameKey* pFileKey;     // the name in the unify table, or the request's
    const TexNameKey* pNameKey;
    const TexRequest* pRequest;
};

/// The textures that replace others, by name (UnifyTex)
struct UnifyTexTable {
    struct Node {
        Node* pNext = nullptr;
        u32 hash = 0;                  // +0x08: murmur3 of the name
        const char* pName = nullptr;   // +0x10
        const char* pTarget = nullptr; // +0x18
    };
    u32 bucketCount = 0;               // +0x00
    Node** ppBuckets = nullptr;        // +0x08: the node before a bucket's first, or null
    u8 unk10[0x20] = {};
    u32 hashCount = 0;                 // +0x30: a power of two

    /// The texture a name stands for; null for itself
    const char* Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(UnifyTexTable, hashCount) == 0x30);

/// A texture as a bound view names it
struct BoundTexture {
    u8 unk00[0x60] = {};
    const ResString* pName = nullptr;
};
struct BoundTextureView {
    u8 unk00[0x40] = {};
    const BoundTexture* pTexture = nullptr;
};

struct TexResMgr {
    u8 unk08[0x08] = {};
    char* pPath = nullptr;
    s32 pathCap = 0;
    u32 reserved1c = 0;
    u8 unk20[0x100] = {};
    TexNameLocks nameLocks{};                     // +0x120
    const UnifyTexTable* pUnifyTable = nullptr;   // +0x190
    u8 retryCall[sizeof(TextureRetryCall)] = {};  // +0x198: a TextureRetryCall of any class, see GetRetryCall
    u8 unk1b8[0x38] = {};
    TexNameKey defaultTexture;                    // +0x1f0: never released
    u8 unk200[0x18] = {};
    const TexData* pDefaultTexture = nullptr;     // +0x218
    u8 unk220[0x89] = {};
    u8 useUnifyTable = 0;                         // +0x2a9: 1
    u8 unk2aa[6] = {};

    virtual bool IsNameResolverEnabled() const;
    virtual void ResolveName(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                             const ResFileTex* pFile);
    virtual TexData* RequestTexture(const TexRequest& req, u32 flags);
    TextureRetryCall& GetRetryCall() { return *std::launder(reinterpret_cast<TextureRetryCall*>(retryCall)); }
    /// A texture by name: one in memory, or its file, loaded and registered. With the flag a failure is not the last
    /// word: the retry call makes the request.
    static constexpr u32 RequestFlag_Retry = 1u << 0;
    TextureRequestResult Request(const TexRequest& req, u32 flags);
    virtual void ReleaseTexture(const TexNameKey& key, TextureListener* pListener);
    virtual u32 BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, TextureListener* pListener,
                                        u8 secondRequest, u64 arg40, u64 dummyOwner);
    /// Releases what a bind bound, and the texture that failed (agl_TextureRollback.cpp; the engine passes a copy of the
    /// argument's first 0x38 bytes)
    virtual void Rollback(const BindTexturesArg& arg, s32 bound);

    /// g3d_res_bind_textures: 1, or 0 after a texture that could not be bound (and the rollback)
    u32 BindResTextures(const BindTexturesArg& arg);

    ~TexResMgr() = default;

private:
    const char* FindUnifiedName(const char* pName) const;
    /// A named texture of the file into the tables' entry
    bool BindNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView** ppView,
                          nn::gfx::DescriptorSlot* pSlot);
    bool BindMaterialTexture(const BindTexturesArg& arg, ResMaterialTex& material, u32 index);
    bool BindMaterialTextures(const BindTexturesArg& arg, s32& bound);
    bool BindAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture, s32& bound);
    bool BindListedAnimTextures(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32& bound);
    bool BindAnimTextures(const BindTexturesArg& arg, s32& bound);
    void ReleaseNamedTexture(const BindTexturesArg& arg, const ResString& textureName, const nn::gfx::TextureView* pView);
    void ReleaseMaterialTextures(const BindTexturesArg& arg, s32& released, s32 bound);
    void ReleaseAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture);
    void ReleaseAnimTextures(const BindTexturesArg& arg, s32& released, s32 bound);
};
static_assert(NN_OFFSETOF(TexResMgr, pPath) == 0x10);
static_assert(NN_OFFSETOF(TexResMgr, pathCap) == 0x18);
static_assert(NN_OFFSETOF(TexResMgr, nameLocks) == 0x120);
static_assert(NN_OFFSETOF(TexResMgr, pUnifyTable) == 0x190);
static_assert(NN_OFFSETOF(TexResMgr, retryCall) == 0x198);
static_assert(NN_OFFSETOF(TexResMgr, pDefaultTexture) == 0x218);
static_assert(NN_OFFSETOF(TexResMgr, defaultTexture) == 0x1f0);
static_assert(NN_OFFSETOF(TexResMgr, useUnifyTable) == 0x2a9);

struct CurveCache {
    static constexpr f32 NoFrame = std::numeric_limits<f32>::infinity();
    f32 start;       // +0x00: the first frame of the key found last, or NoFrame
    f32 end;         // +0x04: the first frame behind it
    s32 key;         // +0x08
    f32 value;       // +0x0c: the key's value, when valid
    f32 change[3];   // +0x10: to the next key: the cubic's factors of t, t^2, t^3; the linear one's of t
    u8 valid;        // +0x1c
    u8 unk1d[3];
};
static_assert(sizeof(CurveCache) == 0x20);

/// Holds the lock of a texture's name
class TexNameLockGuard {
public:
    TexNameLockGuard(TexResMgr& mgr, const TexNameKey& key);
    ~TexNameLockGuard();
    TexNameLockGuard(const TexNameLockGuard&) = delete;
    TexNameLockGuard& operator=(const TexNameLockGuard&) = delete;

    void Release();

private:
    TexNameLock* m_pLock;
    TexResMgr* m_pMgr;
};
static_assert(sizeof(TexNameLockGuard) == 0x10);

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
    TextureListener* pListener = nullptr;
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

u32 BindResTextures(TexResMgr& mgr, const BindTexturesArg& arg);

// ---- engine calls (not ported) ----

/// Loads a file through the resource system. The engine makes the load's options in place: the manager's name, and
/// the request's second byte. The first texture of the file, or null.
const TexData* LoadTextureFile(TextureFileHandle& handle, const sead::SafeString& path, u8 second, s32& error);
void ReleaseTextureFile(TextureFileHandle& handle);
TextureRequestResult RegisterTextureFile(const TextureFileRequest& request, const TexData* pDescription, s32 error);

}  // namespace agl
