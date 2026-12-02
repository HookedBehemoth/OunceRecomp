#pragma once

#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/types.h"

namespace nn::g3d {

// ---- The animations' files ----------------------------------------------------

struct ResSkeletalAnim {
    u8 reserved00[4] = {};                   // +0x00
    u32 flags = 0;                           // +0x04: AnimFlag
    u8 reserved08[0x20] = {};                // +0x08
    const void* pBoneAnimArray = nullptr;    // +0x28
    u8 reserved30[0x10] = {};                // +0x30
    s32 frameCount = 0;                      // +0x40
    s32 curveCount = 0;                      // +0x44
    u8 reserved48[4] = {};                   // +0x48
    u16 boneAnimCount = 0;                   // +0x4c
};
static_assert(NN_OFFSETOF(ResSkeletalAnim, frameCount) == 0x40);
static_assert(NN_OFFSETOF(ResSkeletalAnim, boneAnimCount) == 0x4c);

struct ResMaterialAnim {
    u8 reserved00[4] = {};                   // +0x00
    u16 flags = 0;                           // +0x04: AnimFlag
    u8 reserved06[0x22] = {};                // +0x06
    const void* pMaterialAnimArray = nullptr;   // +0x28
    const void* const* ppTextures = nullptr;    // +0x30
    u8 reserved38[0x18] = {};                // +0x38
    const u64* pTextureDescriptors = nullptr;   // +0x50
    s32 frameCount = 0;                      // +0x58
    u8 reserved5c[6] = {};                   // +0x5c
    u16 materialAnimCount = 0;               // +0x62
    u16 curveCount = 0;                      // +0x64
    u16 paramAnimCount = 0;                  // +0x66: of all the materials
    u16 patternAnimCount = 0;                // +0x68
    u8 reserved6a[2] = {};                   // +0x6a
    u16 textureCount = 0;                    // +0x6c
};
static_assert(NN_OFFSETOF(ResMaterialAnim, pTextureDescriptors) == 0x50);
static_assert(NN_OFFSETOF(ResMaterialAnim, materialAnimCount) == 0x62);
static_assert(NN_OFFSETOF(ResMaterialAnim, textureCount) == 0x6c);

struct ResBoneVisibilityAnim {
    u8 reserved00[4] = {};                   // +0x00
    u16 flags = 0;                           // +0x04: AnimFlag
    u8 reserved06[0x22] = {};                // +0x06
    const void* pBindIndexArray = nullptr;   // +0x28
    u8 reserved30[0x20] = {};                // +0x30
    s32 frameCount = 0;                      // +0x50
    u8 reserved54[4] = {};                   // +0x54
    u16 animCount = 0;                       // +0x58
    u16 curveCount = 0;                      // +0x5a
};
static_assert(NN_OFFSETOF(ResBoneVisibilityAnim, frameCount) == 0x50);
static_assert(NN_OFFSETOF(ResBoneVisibilityAnim, animCount) == 0x58);

/// The files' flags
namespace AnimFileFlag {
constexpr u32 Baked = 1u << 0;   // its curves keep no place (the context)
constexpr u32 Loop = 1u << 2;
}  // namespace AnimFileFlag

// ---- The animations -----------------------------------------------------------

/// The next frame from the stepped one (gsys::AnimCurveFunc)
f32 PlayOnce(f32 frame, f32 start, f32 end, u64 arg);
f32 PlayLoop(f32 frame, f32 start, f32 end, u64 arg);

/// The frame an animation is at
struct AnimFrameCtrl : gsys::AnimParam {
    AnimFrameCtrl() {
        step = 1.0f;
        pFunction = PlayOnce;
    }
    /// From the first of the frames on
    void Initialize(s32 frameCount, bool loop);
    f32 GetEndFrame() const { return unk08; }
    void SetFrame(f32 frame) { value = pFunction(frame, unk04, unk08, functionArg); }
};
static_assert(sizeof(AnimFrameCtrl) == 0x20);

/// A curve's place
struct AnimCurveContext {
    f32 frame = 0.0f;          // +0x00: infinity: none
    u8 reserved04[0x18] = {};  // +0x04
    u8 flags = 0;              // +0x1c
    u8 pad1d[3] = {};          // +0x1d
};
static_assert(sizeof(AnimCurveContext) == 0x20);

struct AnimContextTable {
    void Initialize(AnimCurveContext* pBuffer, s32 bufferCount) {
        pContexts = pBuffer;
        capacity = pBuffer ? bufferCount : 0;
        count = 0;
    }
    /// The curves' places and the last frame are forgotten
    void Reset();

    AnimCurveContext* pContexts = nullptr;   // +0x00
    s32 capacity = 0;                        // +0x08
    s32 count = 0;                           // +0x0c
    f32 lastFrame = 0.0f;                    // +0x10
    u8 pad14[4] = {};                        // +0x14
};

/// Which of the model's parts each of the file's animations drives
struct AnimBindTable {
    void Initialize(u32* pBuffer, s32 bufferCount) {
        pTable = pBuffer;
        isBound = 0;
        capacity = static_cast<u16>(bufferCount);
        animCount = 0;
        targetCount = 0;
    }

    u32* pTable = nullptr;   // +0x00
    u8 isBound = 0;          // +0x08
    u8 pad09 = 0;            // +0x09
    u16 capacity = 0;        // +0x0a
    u16 animCount = 0;       // +0x0c
    u16 targetCount = 0;     // +0x0e
};
static_assert(sizeof(AnimBindTable) == 0x10);

/// What the animations of a model have in common. (Not ported: their calculation, StepOwner and Apply.)
class ModelAnimObj : public gsys::AnimItem {
public:
    ModelAnimObj() { pParam = &m_FrameCtrl; }
    /// The parts of the model it drives (+0x28)
    virtual void BindModel(ModelObj& model) = 0;

    AnimFrameCtrl& GetFrameCtrl() { return m_FrameCtrl; }

protected:
    static s32 GetBindCount(s32 targets, s32 anims) { return targets > anims ? targets : anims; }
    void InitializeTables(const MemoryBlock& bind, s32 bindCount, const MemoryBlock& context, s32 curveCount, const MemoryBlock& result,
                          void* pMemory);
    void SetFile(s32 frameCount, bool loop, u16 animCount, s32 curveCount);

    AnimFrameCtrl m_FrameCtrl;       // +0x10
    AnimContextTable m_Contexts;     // +0x30
    void* m_pResult = nullptr;       // +0x48
    void* m_pMemory = nullptr;       // +0x50
    AnimBindTable m_Bind;            // +0x58
};

class SkeletalAnimObj : public ModelAnimObj {
public:
    struct InitializeArgument {
        void CalculateMemorySize();

        s32 boneCount = 0;              // +0x00
        s32 boneAnimCount = 0;          // +0x04
        s32 curveCount = 0;             // +0x08
        bool context = true;            // +0x0c
        bool contextAllowed = false;    // +0x0d
        bool retarget = false;          // +0x0e
        u8 pad0f = 0;                   // +0x0f
        MemoryLayout layout;            // +0x10
        MemoryBlock result;             // +0x20
        MemoryBlock bind;               // +0x40
        MemoryBlock contexts;           // +0x60
        MemoryBlock retargets{0x10};    // +0x80
    };

    void Initialize(const InitializeArgument& arg, void* pMemory);
    void SetResource(const ResSkeletalAnim& res);
    void BindModel(ModelObj& model) override;

private:
    static constexpr usize ResultSize = 0x30;      // a bone's pose
    static constexpr usize RetargetSize = 0x10;

    const ResSkeletalAnim* m_pRes = nullptr;   // +0x68
    const void* m_pBoneAnims = nullptr;        // +0x70
    s32 m_ResultCount = 0;                     // +0x78
    u32 m_Reserved7c = 0;                      // +0x7c
    void* m_pRetargets = nullptr;              // +0x80
    const ResSkeleton* m_pSkeleton = nullptr;  // +0x88
};
static_assert(sizeof(SkeletalAnimObj) == 0x90);

class MaterialAnimObj : public ModelAnimObj {
public:
    struct InitializeArgument {
        void CalculateMemorySize();

        s32 materialCount = 0;          // +0x00
        s32 materialAnimCount = 0;      // +0x04
        s32 subBindCount = 0;           // +0x08: the parameters and texture patterns
        s32 textureCount = 0;           // +0x0c
        s32 curveCount = 0;             // +0x10
        bool context = true;            // +0x14
        bool contextAllowed = false;    // +0x15
        u8 pad16[2] = {};               // +0x16
        MemoryLayout layout;            // +0x18
        MemoryBlock result;             // +0x28
        MemoryBlock bind;               // +0x48
        MemoryBlock subBind;            // +0x68
        MemoryBlock contexts;           // +0x88
        MemoryBlock textures;           // +0xa8
        MemoryBlock textureDescriptors; // +0xc8
    };

    void Initialize(const InitializeArgument& arg, void* pMemory);
    void SetResource(const ResMaterialAnim& res);
    void BindModel(ModelObj& model) override;

private:
    const ResMaterialAnim* m_pRes = nullptr;   // +0x68
    const void* m_pMaterialAnims = nullptr;    // +0x70
    s32 m_MaterialAnimCount = 0;               // +0x78
    s32 m_SubBindCount = 0;                    // +0x7c
    s32 m_TextureCount = 0;                    // +0x80
    s32 m_CurveCount = 0;                      // +0x84
    u16* m_pSubBind = nullptr;                 // +0x88
    const void** m_ppTextures = nullptr;       // +0x90
    u64* m_pTextureDescriptors = nullptr;      // +0x98
};
static_assert(sizeof(MaterialAnimObj) == 0xa0);

class BoneVisibilityAnimObj : public ModelAnimObj {
public:
    struct InitializeArgument {
        void CalculateMemorySize();

        s32 boneCount = 0;              // +0x00
        s32 animCount = 0;              // +0x04
        s32 curveCount = 0;             // +0x08
        bool context = true;            // +0x0c
        bool contextAllowed = false;    // +0x0d
        u8 pad0e[2] = {};               // +0x0e
        MemoryLayout layout;            // +0x10
        MemoryBlock result;             // +0x20: a bit per animation
        MemoryBlock bind;               // +0x40
        MemoryBlock contexts;           // +0x60
    };

    void Initialize(const InitializeArgument& arg, void* pMemory);
    void SetResource(const ResBoneVisibilityAnim& res);
    void BindModel(ModelObj& model) override;

private:
    const ResBoneVisibilityAnim* m_pRes = nullptr;   // +0x68
    u16 m_AnimCount = 0;                             // +0x70
    u8 m_Reserved72[2] = {};                         // +0x72
    s32 m_CurveCount = 0;                            // +0x74
    const void* m_pBindIndices = nullptr;            // +0x78
};
static_assert(sizeof(BoneVisibilityAnimObj) == 0x80);

// ---- not ported ----

namespace detail {
/// The animations' own BindModel
void BindSkeletalAnim(SkeletalAnimObj& anim, ModelObj& model);
void BindMaterialAnim(MaterialAnimObj& anim, ModelObj& model);
void BindBoneVisibilityAnim(BoneVisibilityAnimObj& anim, ModelObj& model);
}  // namespace detail

}  // namespace nn::g3d
