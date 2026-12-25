#pragma once

#include "engine/engine_Boundary.h"
#include <limits>
#include <new>

#include "agl/agl_TexData.h"
#include "agl/agl_TexNameLock.h"
#include "agl/agl_TextureData.h"
#include "engine/engine_Resource.h"
#include "nn/gfx/gfx_GpuAddress.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/os/os_Atomic.h"
#include "nn/types.h"
#include "nn/util/util_MathTypes.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_ResDic.h"
#include "sead/sead_Heap.h"
#include "sead/sead_MemberFunction.h"
#include "sead/sead_SafeString.h"

namespace agl {

struct ResString {
    u16 length;
    char text[2];
};

struct ResMaterialTex {
    u8 reserved00[0x18] = {};
    const nn::gfx::TextureView** ppViews = nullptr;
    const ResString* const* ppTextureNames = nullptr;
    u8 reserved28[0x70] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;
    u8 reservedA0[2] = {};
    u8 textureCount = 0;
    u8 reservedA3[0x0d] = {};
};
static_assert(NN_OFFSETOF(ResMaterialTex, ppViews) == 0x18);
static_assert(NN_OFFSETOF(ResMaterialTex, ppTextureNames) == 0x20);
static_assert(NN_OFFSETOF(ResMaterialTex, pSlots) == 0x98);
static_assert(NN_OFFSETOF(ResMaterialTex, textureCount) == 0xa2);
static_assert(sizeof(ResMaterialTex) == 0xb0);

struct ResModelTex {
    u8 reserved00[0x38] = {};
    ResMaterialTex* pMaterials = nullptr;
    u8 reserved40[0x2c] = {};
    u16 materialCount = 0;
    u8 reserved6e[0x0a] = {};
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
    u8 reserved0d[3] = {};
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
    /// The frame within a value-cached curve, and what the turns add to its value (agl_AnimCurve.cpp)
    f32 WrapFrameCached(f32 frame, f32& offset) const;
    f32 WrapFrameCached(f32 frame, s32& repeats) const;

private:
    /// The frame on the curve; of a relative repeat, how often the change over the whole curve is added
    f32 WrapFrame(f32 frame, s32& repeats) const;
    /// Of a curve whose values the cache keeps (agl_AnimCurve.cpp)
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
    u8 reserved14[4] = {};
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
    u8 reserved36[0x0a] = {};
};
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pPatternInfos) == 0x10);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pCurves) == 0x18);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, pConstants) == 0x20);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, firstParamResult) == 0x28);
static_assert(NN_OFFSETOF(ResPerMaterialAnim, patternCount) == 0x34);
static_assert(sizeof(ResPerMaterialAnim) == 0x40);

struct ResMaterialAnim {
    u8 reserved00[8] = {};
    const ResString* pName = nullptr;
    u8 reserved10[0x18] = {};
    const ResPerMaterialAnim* pPerMaterial = nullptr;
    const nn::gfx::TextureView** ppViews = nullptr;     // +0x30
    const ResString* const* ppTextureNames = nullptr;   // +0x38
    u8 reserved40[0x10] = {};
    nn::gfx::DescriptorSlot* pSlots = nullptr;          // +0x50
    u8 reserved58[0xa] = {};
    u16 perMaterialCount = 0;
    u8 reserved64[8] = {};
    u16 textureCount = 0;
    u8 reserved6e[2] = {};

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
    u8 reserved00[0x20] = {};
    const ResString* pName = nullptr;
    ResModelTex* pModels = nullptr;
    const nn::util::ResDic* pModelDic = nullptr;     // +0x30: the models' names
    u8 reserved38[0x20] = {};
    u8* pSkeletalAnims = nullptr;                    // +0x58: 0x50 bytes each (nn::g3d's ResSkeletalAnim)
    u8 reserved60[8] = {};
    const ResMaterialAnim* pMaterialAnims = nullptr;
    u8 reserved70[0x6c] = {};
    u16 modelCount = 0;
    u8 reservedDe[4] = {};
    u16 skeletalAnimCount = 0;                       // +0xe2
    u16 materialAnimCount = 0;
    u8 reservedE6[2] = {};
};
static_assert(NN_OFFSETOF(ResFileTex, pName) == 0x20);
static_assert(NN_OFFSETOF(ResFileTex, pModels) == 0x28);
static_assert(NN_OFFSETOF(ResFileTex, pMaterialAnims) == 0x68);
static_assert(NN_OFFSETOF(ResFileTex, modelCount) == 0xdc);
static_assert(NN_OFFSETOF(ResFileTex, pSkeletalAnims) == 0x58);
static_assert(NN_OFFSETOF(ResFileTex, skeletalAnimCount) == 0xe2);
static_assert(NN_OFFSETOF(ResFileTex, materialAnimCount) == 0xe4);
static_assert(sizeof(ResFileTex) == 0xe8);

struct BindTexturesArg;
struct TextureRetry;
struct TexResMgr;

struct TexRequest {
    const char* pPrefix = nullptr;          // +0x00: the folder; the manager's when empty
    const char* pName = nullptr;            // +0x08
    TextureListener* pListener = nullptr;   // +0x10
    u8 second = 0;                          // +0x18: bit 0: not one in memory, its file; 1: a Replace of the one in memory
    u8 reserved19[7] = {};
    u64 arg40 = 0;                          // +0x20: who asks; the manager's own owner (TexResMgr::selfOwner) counts the replaced bytes
    u64 dummyOwner = 0;                     // +0x28
};
static_assert(sizeof(TexRequest) == 0x30);

struct TextureRequestResult {
    static constexpr u32 Status_Registered = 1;   // made of its file, or a Replace started
    static constexpr u32 Status_Ready = 2;
    static constexpr u32 Status_Default = static_cast<u32>(-2);   // its texels are the fallback texture's
    static constexpr u32 Status_Failed = static_cast<u32>(-1);    // the default texture, or none, in its place
    TexData* pTexture = nullptr;
    u32 status = 0;
    u32 statusHigh = 0;   // (x1's high half: the game's result is two registers)
};
static_assert(sizeof(TextureRequestResult) == 0x10);

/// A bound member function of the engine (a sead delegate: an object of the engine's class, its table of virtual
/// functions first): the call is its function 0
struct GUEST_CLASS(vt_texres_member_call, vt_texres_retry_call_none, vt_texres_retry_call) TextureMemberCall {
    /// Whether it is set (+0x8: the none's false)
    GUEST_VIRTUAL(0x8) bool IsSet() const;

    const void* pVirtuals = nullptr;  // +0x00
    void* pOwner = nullptr;           // +0x08
    sead::MemberFunction method;      // +0x10: the owner's member function
};
static_assert(sizeof(TextureMemberCall) == 0x20);

/// What the manager calls for a texture it is to get in any way. The engine binds the graphics system's retry
/// (gfx_system_init), and its code takes that member function in place of the call.
struct TextureRetryCall : TextureMemberCall {
    TextureRequestResult Invoke(const TexRequest& req) const;
};

/// What the bind asks for the names of a file's textures, when it is set (the manager's own is none)
struct GUEST_CLASS(vt_texres_member_call) TextureNameResolverCall : TextureMemberCall {
    /// The names of the file's texture (g3d_res_unbind_textures)
    GUEST_VIRTUAL(0x0) void Resolve(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                                    const ResFileTex* pFile) const;
};

/// A file of the resource system, held open
using TextureFileHandle = engine::res::Handle;

/// How the resource system is asked for a texture file: owner "shaftTextureResourceMgr", settings +0x18 the
/// request's, +0x1e 0, +0x24 0x1000, the target s_TextureLoadTarget
struct TextureFileLoadArg : engine::res::FileLoadArg {
    TextureFileLoadArg(u8 secondRequest);
};
static_assert(sizeof(TextureFileLoadArg) == 0x68);

/// What a loaded file is registered for
struct TextureFileRequest {
    TexResMgr* pMgr;
    const TexNameKey* pFileKey;     // the name in the unify table, or the request's
    const TexNameKey* pNameKey;
    const TexRequest* pRequest;
};

/// A texture the manager keeps by name: its key, and the texture made of it at the start
struct SystemTexture {
    TexNameKey key;                          // +0x00: no texture when the name is empty
    const TexData* pTexture = nullptr;       // +0x10

    bool HasName() const { return key.pName[0] != '\0'; }
};
static_assert(sizeof(SystemTexture) == 0x18);

/// The manager's own asker: a request with it counts the bytes a Replace brings (TexResMgr::replacedBytes)
struct GUEST_CLASS(vt_texres_owner_base, vt_texres_owner) TexResOwner : ReplaceOwner {
    /// Before it is set again (texres_init: the constructor's table's, which does nothing)
    GUEST_VIRTUAL(0x18) void Reset();

    const void* pVirtuals = nullptr;   // +0x00
    TexResMgr* pMgr = nullptr;         // +0x08
};

/// A texture a system texture is made of without a file (an engine texture's info)
struct SystemTextureSource {
    u64 texelsBase = 0;              // +0x00: with the first pool's offset
    u8 reserved08[0x10] = {};
    const void* pPool = nullptr;     // +0x18: its +0x10, then that's +0x100: the offset
    u64 texelsBase2 = 0;             // +0x20
    u8 reserved28[0x10] = {};
    const void* pPool2 = nullptr;    // +0x38
    u16 width = 0;                   // +0x40
    u16 height = 0;                  // +0x42
    u16 depth = 0;                   // +0x44
    u8 reserved46[2] = {};
    u8 sampleCount = 0;              // +0x48
    u8 mipCount = 0;                 // +0x49
    u16 dimension = 0;               // +0x4a
    u8 reserved4c[4] = {};
    u64 imageSize = 0;               // +0x50
    u32 alignment = 0;               // +0x58
    u8 reserved5c[4] = {};
    u8 swizzle[4] = {};              // +0x60
    u8 flags64 = 0;                  // +0x64: bit 0: linear
    u8 reserved65[0x53] = {};
    u8 format = 0;                   // +0xb8: an agl TextureFormat
};
static_assert(NN_OFFSETOF(SystemTextureSource, width) == 0x40);
static_assert(NN_OFFSETOF(SystemTextureSource, dimension) == 0x4a);
static_assert(NN_OFFSETOF(SystemTextureSource, alignment) == 0x58);
static_assert(NN_OFFSETOF(SystemTextureSource, flags64) == 0x64);
static_assert(NN_OFFSETOF(SystemTextureSource, format) == 0xb8);

/// What texres_init makes a system texture of (texres_make_system_texture's argument)
struct SystemTextureArg {
    const char* pName = nullptr;      // +0x00
    const SystemTextureSource* pInfo = nullptr;   // +0x08: a texture to make it of; else its file is loaded
};
static_assert(sizeof(SystemTextureArg) == 0x10);

/// texres_init's argument (gfx_system_init's)
struct TexResMgrArg {
    sead::Heap* pHeap = nullptr;                  // +0x00: the name-lock pools'; the develop heap's parent without one
    void* pDevice = nullptr;                      // +0x08
    sead::Heap* pDevelopParent = nullptr;         // +0x10
    const char* pPath = nullptr;                  // +0x18
    SystemTextureArg errorTexture;                // +0x20
    SystemTextureArg defaultTexture;              // +0x30
    SystemTextureArg fallbackTexture;             // +0x40
    u8 reserved50[4] = {};
    s32 nameLockCount = 0;                        // +0x54
    s32 missingNameCount = 0;                     // +0x58: the ring's entries (develop)
    s32 retryThreadPriority = 0;                  // +0x5c
    u32 retryThreadCores = 0;                     // +0x60: sead::CoreIdMask
};
static_assert(NN_OFFSETOF(TexResMgrArg, errorTexture) == 0x20);
static_assert(NN_OFFSETOF(TexResMgrArg, nameLockCount) == 0x54);
static_assert(NN_OFFSETOF(TexResMgrArg, retryThreadCores) == 0x60);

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
    u8 reserved10[0x20] = {};
    u32 hashCount = 0;                 // +0x30: a power of two

    /// The texture a name stands for; null for itself
    const char* Find(const char* pName) const;
};
static_assert(NN_OFFSETOF(UnifyTexTable, hashCount) == 0x30);

/// A texture as a bound view names it
struct BoundTexture {
    u8 reserved00[0x60] = {};
    const ResString* pName = nullptr;
};
struct BoundTextureView {
    u8 reserved00[0x40] = {};
    const BoundTexture* pTexture = nullptr;
};

/// agl's TextureResourceMgr: textures by name, each from its file (Tex/<name>.bntx, or the name UnifyTex gives it),
/// counted in the texture data manager (agl_TextureData.h). The graphics system has one.
struct TexResMgr {
    void* pDevice = nullptr;                      // +0x00: what a Replace is made with
    sead::Heap* pDevelopHeap = nullptr;           // +0x08: develop only
    char* pPath = nullptr;                        // +0x10: the folder of a request without one
    s32 pathCap = 0;                              // +0x18
    u32 reserved1c = 0;
    u8 reserved20[0x100] = {};
    TexNameLocks nameLocks{};                     // +0x120
    const UnifyTexTable* pUnifyTable = nullptr;   // +0x190
    TextureRetryCall retryCall;                   // +0x198
    TextureNameResolverCall nameResolver;         // +0x1b8
    SystemTexture errorTexture;                   // +0x1d8: for a file the resource system could not load
    SystemTexture defaultTexture;                 // +0x1f0: for a texture there is no memory for; never released
    SystemTexture fallbackTexture;                // +0x208: aliased for a missing file (develop: names are empty in retail)
    nn::os::MutexType missingNamesMutex;          // +0x220
    sead::FixedSafeString<0x100>* pMissingNames = nullptr;   // +0x240: a ring of the names that took the fallback
    s32 missingNamesCap = 0;                      // +0x248: 0 without the ring
    s32 missingNamesStart = 0;                    // +0x24c
    s32 missingNamesCount = 0;                    // +0x250
    u8 reserved254[4] = {};
    TextureMemberCall retryThreadCall;            // +0x258: the retry thread's member function (develop)
    sead::Thread* pRetryThread = nullptr;         // +0x278: the retry thread, told of each missing name
    nn::os::Atomic<u32> retryBusy{0};                // +0x280: the retry thread's request runs (left set when it made one)
    u8 reserved284[4] = {};
    TexResOwner selfOwner;                        // +0x288
    u8 reserved298[0x10] = {};
    u8 isInitialized = 0;                         // +0x2a8
    u8 useUnifyTable = 0;                         // +0x2a9: 1
    u8 retryNoWait = 0;                           // +0x2aa: bit 0: the retry thread does not wait for the Replaces
    u8 reserved2ab = 0;
    u32 retryByteLimit = 0;                       // +0x2ac: the bytes of Replaces the retry thread waits under
    nn::os::Atomic<u32> replacedBytes{0};            // +0x2b0: what the Replaces of selfOwner's requests brought
    u8 reserved2b4[4] = {};

    /// A texture by name: one in memory, or its file, loaded and registered. With the flag a failure is not the last
    /// word: the retry call makes the request.
    static constexpr u32 RequestFlag_Retry = 1u << 0;
    GUEST_REPLACE(texres_request) TextureRequestResult Request(const TexRequest& req, u32 flags);
    TexData* RequestTexture(const TexRequest& req, u32 flags) { return Request(req, flags).pTexture; }
    /// The alias of a missing texture to the fallback texture; notes the name for the retry thread when it keeps them
    TexData* FindFallbackAlias(const TexNameKey& key);
    /// texres_release on the texture data manager
    void ReleaseTexture(const TexNameKey& key, TextureListener* pListener);
    /// A texture given back with the one the unify table gives its name, when that is another; whether both were known
    GUEST_REPLACE(texres_release_with_unified) bool ReleaseWithUnified(const TexNameKey& key, TextureListener* pListener);
    GUEST_REPLACE(texres_bind_anim_texture) u32 BindMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, TextureListener* pListener,
                                u8 secondRequest, u64 arg40, u64 dummyOwner);
    /// Releases what a bind bound, and the texture that failed (agl_TextureRollback.cpp; the engine passes a copy of the
    /// argument's first 0x38 bytes)
    /// argument's first 0x38 bytes). bound is unsigned: the engine's unbinds of a whole file pass -1
    GUEST_REPLACE(g3d_res_unbind_textures) void Rollback(const BindTexturesArg& arg, u32 bound);
    /// texres_anim_texture_release: the texture an animation's entry was bound to
    GUEST_REPLACE(texres_anim_texture_release) void ReleaseMaterialAnimTexture(const ResMaterialAnim* pAnim, s32 index, const ResFileTex* pFile, TextureListener* pListener);
    /// texres_init: the device, the folder, the system textures, the develop heap, retry thread and ring (with a
    /// fallback name) and the name-lock pools
    GUEST_REPLACE(texres_init) void Initialize(const TexResMgrArg& arg);

    /// g3d_res_bind_textures: 1, or 0 after a texture that could not be bound (and the rollback)
    GUEST_REPLACE(g3d_res_bind_textures) u32 BindResTextures(const BindTexturesArg& arg);
    /// The retry thread's member function (f_83ad18e0, a sead delegate's: the thread, then its message): on a missing name's message, the oldest missing name requested
    /// again as a Replace (agl_TextureRetry.cpp)
    GUEST_REPLACE(texres_retry_thread) void OnRetryMessage(sead::Thread* pThread, s64 message);

private:
    bool IsNameResolverEnabled() const;
    void ResolveName(sead::BufferedSafeString& name, const char** ppFileName, const char** ppTextureName,
                     const ResFileTex* pFile);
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
    void ReleaseMaterialTextures(const BindTexturesArg& arg, u32& released, u32 bound);
    void ReleaseAnimTexture(const BindTexturesArg& arg, const ResMaterialAnim& anim, s32 texture);
    void ReleaseAnimTextures(const BindTexturesArg& arg, u32& released, u32 bound);
};
static_assert(NN_OFFSETOF(TexResMgr, pDevelopHeap) == 0x08);
static_assert(NN_OFFSETOF(TexResMgr, pPath) == 0x10);
static_assert(NN_OFFSETOF(TexResMgr, pathCap) == 0x18);
static_assert(NN_OFFSETOF(TexResMgr, nameLocks) == 0x120);
static_assert(NN_OFFSETOF(TexResMgr, pUnifyTable) == 0x190);
static_assert(NN_OFFSETOF(TexResMgr, retryCall) == 0x198);
static_assert(NN_OFFSETOF(TexResMgr, nameResolver) == 0x1b8);
static_assert(NN_OFFSETOF(TexResMgr, errorTexture) == 0x1d8);
static_assert(NN_OFFSETOF(TexResMgr, defaultTexture) == 0x1f0);
static_assert(NN_OFFSETOF(TexResMgr, fallbackTexture) == 0x208);
static_assert(NN_OFFSETOF(TexResMgr, missingNamesMutex) == 0x220);
static_assert(NN_OFFSETOF(TexResMgr, pMissingNames) == 0x240);
static_assert(NN_OFFSETOF(TexResMgr, missingNamesCap) == 0x248);
static_assert(NN_OFFSETOF(TexResMgr, missingNamesCount) == 0x250);
static_assert(NN_OFFSETOF(TexResMgr, retryThreadCall) == 0x258);
static_assert(NN_OFFSETOF(TexResMgr, pRetryThread) == 0x278);
static_assert(NN_OFFSETOF(TexResMgr, retryBusy) == 0x280);
static_assert(NN_OFFSETOF(TexResMgr, retryNoWait) == 0x2aa);
static_assert(NN_OFFSETOF(TexResMgr, retryByteLimit) == 0x2ac);
static_assert(NN_OFFSETOF(TexResMgr, selfOwner) == 0x288);
static_assert(NN_OFFSETOF(TexResMgr, isInitialized) == 0x2a8);
static_assert(NN_OFFSETOF(TexResMgr, useUnifyTable) == 0x2a9);
static_assert(NN_OFFSETOF(TexResMgr, replacedBytes) == 0x2b0);
static_assert(sizeof(sead::FixedSafeString<0x100>) == 0x110);

struct CurveCache {
    static constexpr f32 NoFrame = std::numeric_limits<f32>::infinity();
    f32 start;       // +0x00: the first frame of the key found last, or NoFrame
    f32 end;         // +0x04: the first frame behind it
    s32 key;         // +0x08
    f32 value;       // +0x0c: the key's value, when valid
    f32 change[3];   // +0x10: to the next key: the cubic's factors of t, t^2, t^3; the linear one's of t
    u8 valid;        // +0x1c
    u8 reserved1d[3];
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
    u8 reserved0b[5] = {};
    const char* const* ppAnimNames = nullptr;
    const f32* pAnimFrames = nullptr;
    s32 animCount = 0;
    u8 reserved24[4] = {};
    TextureListener* pListener = nullptr;
    u64 arg30 = 0;
    u8 secondRequest = 0;
    u8 reserved39[7] = {};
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

/// What holds the graphics system's texture manager (an object of 0xa0 bytes that f_83ad4580 deletes)
struct TexResMgrHolder {
    u8 reserved00[8] = {};
    TexResMgr* pMgr = nullptr;   // +0x08
};
static_assert(NN_OFFSETOF(TexResMgrHolder, pMgr) == 0x08);

/// The holder of the graphics system's texture manager
__attribute__((weak)) extern TexResMgrHolder* s_pTexResMgrHolder;

/// A texture given back by its name (the name's key made, then TexResMgr::ReleaseWithUnified); whether it was
GUEST_REPLACE(texres_release_by_name) bool ReleaseTextureByName(TexResMgr* pMgr, const char* const& pName, TextureListener* pListener);

/// The loaded file's texture into the texture data manager, for the request's name (agl_TextureRequest.cpp). error is
/// the resource system's: 1 to 4 a file; 7 and 0xc the fallback texture; 0xf nothing; any other the error texture.
TextureRequestResult RegisterTextureFile(const TextureFileRequest& request, const TexFileData* pDescription, engine::res::HandleStatus loadStatus);
/// texres_make_system_texture: the texture made of the info, else of its file; for an empty name none, its hash -1
SystemTexture MakeSystemTexture(const SystemTextureArg& arg);

/// The engine's object a texture file's load targets (TextureFileLoadArg)
__attribute__((weak)) extern const engine::res::Factory s_TextureLoadTarget;

// ---- engine calls (not ported) ----

/// sead's operator new on a heap
GUEST_CALL(heap_alloc_ptr) void* AllocateObject(u64 size, sead::Heap* pHeap, s32 alignment);
/// sead::Thread's constructor (thread_sead_construct)
GUEST_CALL(thread_sead_construct) void ConstructThread(void* pThread, const sead::SafeString& name, sead::Heap* pHeap, s32 priority, s32 blockType, s64 quitMessage,
                     s32 stackSize, s32 messageQueueSize);
/// sead::Thread::setAffinity
GUEST_CALL(sead_thread_set_affinity) void SetThreadAffinity(void* pThread, const u32& cores);
/// The code of the retry thread's call (a code pointer: f_83ad18e0, which is OnRetryMessage)
const void* GetRetryThreadFunction();

/// The engine's objects texres_init names: the retry thread's member call's table, the thread's table
/// (sead::DelegateThread) and the manager's owner's table
__attribute__((weak)) extern const u8 s_RetryThreadCallVirtuals[];
__attribute__((weak)) extern const u8 s_DelegateThreadVirtuals[];
__attribute__((weak)) extern const u8 s_TexResOwnerVirtuals[];

}  // namespace agl
