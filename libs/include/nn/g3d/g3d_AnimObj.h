#pragma once

#include "agl/agl_TexResMgr.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_ShapeCull.h"
#include "nn/g3d/g3d_MemoryBlock.h"
#include "nn/g3d/g3d_ModelObj.h"
#include "nn/types.h"

namespace nn::g3d {

// ---- The animations' files ----------------------------------------------------

struct ResBoneAnim {
    static constexpr u32 Flag_Scale = 1u << 3;         // what the base values hold, one behind the other
    static constexpr u32 Flag_Rotation = 1u << 4;
    static constexpr u32 Flag_Translation = 1u << 5;
    static constexpr u32 Flag_RotationCurves = 0xfu << 9;      // which parts have curves
    static constexpr u32 Flag_TranslationCurves = 7u << 13;
    static constexpr u32 RotationModeMask = 3u << 20;  // 0: Euler angles, else a quaternion
    static constexpr u32 TransformMask = 0x1fu << 23;  // BoneBillboardState::flags

    const nn::util::ResString* pName = nullptr;        // +0x00: the bone's
    const agl::ResAnimCurve* pCurves = nullptr;        // +0x08: a rotation curve first, if it has one
    const f32* pBaseValues = nullptr;                  // +0x10
    u8 reserved18[0x10] = {};                          // +0x18
    u32 flags = 0;                                     // +0x28
    u8 reserved2c[0x02] = {};                          // +0x2c
    u8 curveCount = 0;                                 // +0x2e
    u8 baseTranslation = 0;                            // +0x2f: where the translation is in the base values
    u8 reserved30[0x08] = {};                          // +0x30
};
static_assert(sizeof(ResBoneAnim) == 0x38);
static_assert(NN_OFFSETOF(ResBoneAnim, flags) == 0x28);
static_assert(NN_OFFSETOF(ResBoneAnim, curveCount) == 0x2e);

/// A bone's pose: the curves write into it (ResAnimCurve::targetOffset)
struct BoneAnimResult {
    u32 flags = 0;                    // +0x00: ResBoneAnim's mode and transform bits
    nn::util::Float3 scale = {};      // +0x04
    nn::util::Float3 translation = {};   // +0x10
    u32 pad1c = 0;                    // +0x1c
    nn::util::Float4 rotation = {};   // +0x20: Euler angles or a quaternion
};
static_assert(sizeof(BoneAnimResult) == 0x30);
static_assert(NN_OFFSETOF(BoneAnimResult, scale) == 0x04);
static_assert(NN_OFFSETOF(BoneAnimResult, translation) == 0x10);
static_assert(NN_OFFSETOF(BoneAnimResult, rotation) == 0x20);

struct ResSkeletalAnim {
    u8 reserved00[4] = {};                   // +0x00
    u32 flags = 0;                           // +0x04: AnimFlag
    u8 reserved08[0x18] = {};                // +0x08
    const u16* pBindIndices = nullptr;       // +0x20: the bones in the model it was made for
    const ResBoneAnim* pBoneAnims = nullptr; // +0x28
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
    u8 reserved06[0x1a] = {};                // +0x06
    const u16* pBindIndices = nullptr;       // +0x20: the materials in the model it was made for
    const agl::ResPerMaterialAnim* pMaterialAnims = nullptr;   // +0x28
    const nn::gfx::TextureView* const* ppTextures = nullptr;   // +0x30
    const nn::util::ResString* const* ppTextureNames = nullptr;   // +0x38
    u8 reserved40[0x10] = {};                // +0x40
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
    u8 reserved06[0x1a] = {};                // +0x06
    const u16* pBindIndices = nullptr;       // +0x20: the bones in the model it was made for
    const agl::ResAnimCurve* pCurves = nullptr;   // +0x28: each of the animation its targetOffset names
    const u32* pBaseValues = nullptr;        // +0x30: a bit per animation
    const nn::util::ResString* const* ppBoneNames = nullptr;   // +0x38
    u8 reserved40[0x10] = {};                // +0x40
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

/// The play policies: the next frame from the stepped one (the game's code, called through gsys::CallAnimCurve)
inline engine::GuestCode PlayPolicyOnetime() {
    return static_cast<engine::GuestCode>(reinterpret_cast<uintptr_t>(engine::addresses.pPlayPolicyOnetime));
}
inline engine::GuestCode PlayPolicyLoop() {
    return static_cast<engine::GuestCode>(reinterpret_cast<uintptr_t>(engine::addresses.pPlayPolicyLoop));
}

/// The frame an animation is at
struct AnimFrameCtrl : gsys::AnimParam {
    AnimFrameCtrl() {
        step = 1.0f;
        pFunction = PlayPolicyOnetime();
    }
    /// From the first of the frames on
    void Initialize(s32 frameCount, bool loop);
    f32 GetEndFrame() const { return unk08; }
    void SetFrame(f32 frame) { value = gsys::CallAnimCurve(pFunction, frame, unk04, unk08, functionArg); }
};
static_assert(sizeof(AnimFrameCtrl) == 0x20);

struct AnimContextTable {
    void Initialize(agl::CurveCache* pBuffer, s32 bufferCount) {
        pContexts = pBuffer;
        capacity = pBuffer ? bufferCount : 0;
        count = 0;
    }
    /// A place for every curve of the file
    bool IsUsed() const { return count > 0 && count <= capacity; }
    /// The curves' places and the last frame are forgotten
    void Reset();

    agl::CurveCache* pContexts = nullptr;   // +0x00
    s32 capacity = 0;                        // +0x08
    s32 count = 0;                           // +0x0c
    f32 lastFrame = 0.0f;                    // +0x10
    u8 pad14[4] = {};                        // +0x14
};

/// What became of a bind: any of these bits
namespace AnimBindResult {
constexpr u32 Bound = 1u << 0;      // something is bound
constexpr u32 NotFound = 1u << 16;  // something is not
}  // namespace AnimBindResult

/// Which of the model's parts (targets) each of the file's animations drives. Two tables in one: of entry i bits 0..14 are
/// animation i's target, bits 15..29 target i's animation, all ones for none; bits 30 and 31 hold animation i still
struct AnimBindTable {
    static constexpr u32 TargetMask = 0x7fffu;
    static constexpr u32 AnimShift = 15;
    static constexpr u32 AnimMask = 0x7fffu << AnimShift;
    static constexpr u32 NoCalculation = 1u << 30;
    static constexpr u32 NoApply = 1u << 31;
    static constexpr u32 NoTarget = TargetMask;

    void Initialize(u32* pBuffer, s32 bufferCount) {
        pTable = pBuffer;
        isBound = 0;
        capacity = static_cast<u16>(bufferCount);
        animCount = 0;
        targetCount = 0;
    }
    /// Nothing is bound, to a model with this many targets
    void Clear(u32 targets);
    void Bind(u32 anim, u32 target) {
        pTable[anim] = (pTable[anim] & ~TargetMask) | target;
        pTable[anim] &= ~(NoCalculation | NoApply);
        pTable[target] = (pTable[target] & ~AnimMask) | (anim << AnimShift);
    }
    void Unbind(u32 anim) {
        const u32 target = GetTarget(anim);
        pTable[anim] |= TargetMask | NoCalculation | NoApply;
        pTable[target] |= AnimMask;
    }
    /// The file's own targets
    void BindAll(const u16* pTargets);
    u32 GetTarget(u32 anim) const { return pTable[anim] & TargetMask; }
    /// NoTarget: none drives it
    u32 GetAnim(u32 target) const { return (pTable[target] & AnimMask) >> AnimShift; }
    /// Which of the two steps leave a bound animation out
    void SetHeld(u32 anim, bool isCalculated, bool isApplied) {
        if (GetTarget(anim) == NoTarget) return;
        pTable[anim] &= ~(NoCalculation | NoApply);
        if (!isCalculated) pTable[anim] |= NoCalculation;
        if (!isApplied) pTable[anim] |= NoApply;
    }
    bool IsCalculated(u32 anim) const { return (pTable[anim] & NoCalculation) == 0; }
    bool IsApplied(u32 anim) const { return (pTable[anim] & NoApply) == 0; }

    u32* pTable = nullptr;   // +0x00
    u8 isBound = 0;          // +0x08
    u8 pad09 = 0;            // +0x09
    u16 capacity = 0;        // +0x0a
    u16 animCount = 0;       // +0x0c
    u16 targetCount = 0;     // +0x0e
};
static_assert(sizeof(AnimBindTable) == 0x10);

/// What the animations of a model have in common
class ModelAnimObj : public gsys::AnimItem {
public:
    ModelAnimObj() { pParam = &m_FrameCtrl; }
    /// The results of a file without curves (+0x10)
    virtual void ClearResult() = 0;
    /// The curves at the frame (+0x18)
    virtual void Calculate() = 0;
    /// The parts of the model it drives, found by their names (+0x20, +0x28); see AnimBindResult
    virtual u32 Bind(const ResModel& res) = 0;
    virtual u32 BindModel(ModelObj& model) = 0;
    /// The parts the file itself names by their numbers (+0x30)
    virtual void BindFast(const ResModel& res) = 0;
    /// The results into the model (+0x38)
    virtual void ApplyTo(ModelObj& model) const = 0;


    AnimFrameCtrl& GetFrameCtrl() { return m_FrameCtrl; }
    AnimBindTable& GetBind() { return m_Bind; }
    const AnimBindTable& GetBind() const { return m_Bind; }

protected:
    static s32 GetBindCount(s32 targets, s32 anims) { return targets > anims ? targets : anims; }
    void InitializeTables(const MemoryBlock& bind, s32 bindCount, const MemoryBlock& context, s32 curveCount, const MemoryBlock& result,
                          void* pMemory);
    /// The end of a bind
    void SetBound() {
        m_Bind.isBound = 1;
        m_Contexts.Reset();
    }
    bool IsFrameCalculated() const { return m_Contexts.lastFrame == m_FrameCtrl.value; }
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

    struct BindArgument {
        const ResSkeleton* pSkeleton = nullptr;        // +0x00
        const ResSkeleton* pMadeFor = nullptr;         // +0x08: the one the animation was made for
        bool isRetargeted = false;                     // +0x10: to the skeleton, if that is another one
        bool isMirrored = false;                       // +0x11
    };

    void Initialize(const InitializeArgument& arg, void* pMemory);
    void SetResource(const ResSkeletalAnim& res);
    void ClearResult() override;
    void Calculate() override;
    u32 Bind(const ResModel& res) override;
    u32 BindModel(ModelObj& model) override;
    void BindFast(const ResModel& res) override;
    u32 Bind(const BindArgument& arg);
    void ApplyTo(ModelObj& model) const override;
    void ApplyTo(SkeletonObj& skeleton) const;
    const ResSkeletalAnim* GetResource() const { return m_pRes; }
    /// Not 0: another skeleton's animation (bit 0), or mirrored (bit 1)
    /// The skeleton it is bound to
    const ResSkeleton* GetSkeleton() const { return m_pSkeleton; }
    /// The pose of the bone animation i drives
    BoneAnimResult& GetResult(u32 i) { return GetResults()[i]; }
    const BoneAnimResult& GetResult(u32 i) const { return GetResults()[i]; }
    /// Whether that pose's rotation is three Euler angles, else a quaternion
    bool IsEuler(u32 i) const;
    u32 GetRetargetMode() const { return m_Modes & RetargetModeMask; }

private:
    static constexpr u32 RetargetMode_Retargeted = 1u << 0;   // in m_Modes: another skeleton's
    static constexpr u32 RetargetMode_Mirrored = 1u << 1;
    static constexpr u32 RetargetModeMask = 3u;
    static constexpr s32 RotationKindShift = 2;      // in m_Modes
    static constexpr u32 RotationKindMask = 3u << RotationKindShift;
    enum RotationKind : u32 { RotationKind_Quaternion, RotationKind_Euler, RotationKind_PerBone };
    /// The poses the file starts from, of a bone it does not have those of the skeleton
    void InitResult(const ResSkeleton& skeleton);
    bool IsRetargeted() const { return (m_Modes & RetargetMode_Retargeted) != 0; }
    /// Whether the bone takes its other side's pose
    bool IsMirrored(u32 bone) const { return (m_Modes & RetargetMode_Mirrored) != 0 && m_pSkeleton->GetMirrorBone(bone) >= 0; }
    u32 MakeRetargets(const ResSkeleton& madeFor);
    void RetargetTranslation(u32 i);
    /// Parts of a pose as on the other side
    void Mirror(u32 i, u32 bone, bool rotation, bool translation);
    void CalculateAnim(u32 i, agl::CurveCache* pCaches);
    nn::util::Float4* GetRetargets() const { return static_cast<nn::util::Float4*>(m_pRetargets); }
    BoneAnimResult* GetResults() const { return static_cast<BoneAnimResult*>(m_pResult); }
    u32 BindBones(const ResSkeleton& skeleton);
    static constexpr usize ResultSize = 0x30;      // a bone's pose
    static constexpr usize RetargetSize = 0x10;

    const ResSkeletalAnim* m_pRes = nullptr;   // +0x68
    const ResBoneAnim* m_pBoneAnims = nullptr; // +0x70
    s32 m_ResultCount = 0;                     // +0x78
    u32 m_Modes = 0;                           // +0x7c: bits 0..1 how it is retargeted, 2..3 the rotations' form
    void* m_pRetargets = nullptr;              // +0x80: per animation a quaternion that turns and scales the translation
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
    void ClearResult() override;
    void Calculate() override;
    u32 Bind(const ResModel& res) override;
    u32 BindModel(ModelObj& model) override;
    void BindFast(const ResModel& res) override;
    void ApplyTo(ModelObj& model) const override;
    /// Part way from the model's values to the results; what is not a number, and the textures, at once
    void ApplyTo(ModelObj& model, f32 weight) const;
    const ResMaterialAnim* GetResource() const { return m_pRes; }
    /// The sampler texture pattern i of material animation materialAnim drives, -1 for none
    s32 GetPatternSampler(u32 materialAnim, u32 i) const;
    /// Which of the file's textures it is at
    s32 GetPatternTexture(u32 materialAnim, u32 i) const;

private:
    /// A result: a float, or an integer
    union Result {
        s32 integer;
        f32 real;
    };
    static constexpr u16 NoIndex = 0xffff;   // in m_pSubBind

    u32 BindMaterial(u32 anim, s32 target, const ResMaterial& material, u32 firstSub);
    u32 BindParams(const agl::ResPerMaterialAnim& anim, const ResMaterial& material, u32 firstSub);
    void CalculateParams(const agl::ResPerMaterialAnim& anim, u32 firstSub);
    void CalculatePatterns(const agl::ResPerMaterialAnim& anim, u32 firstSub);
    void ApplyParams(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub) const;
    void ApplyParams(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub, f32 weight) const;
    void ApplyVisibility(const agl::ResPerMaterialAnim& anim, ModelObj& model, u32 target) const;
    void ApplyPatterns(const agl::ResPerMaterialAnim& anim, MaterialObj& material, u32 firstSub) const;
    s32 EvalInt(const agl::ResAnimCurve& curve, u32 context);
    f32 EvalFloat(const agl::ResAnimCurve& curve, u32 context);
    Result* GetResults() const { return static_cast<Result*>(m_pResult); }

    const ResMaterialAnim* m_pRes = nullptr;   // +0x68
    const agl::ResPerMaterialAnim* m_pMaterialAnims = nullptr;   // +0x70
    s32 m_MaterialAnimCount = 0;               // +0x78
    s32 m_SubBindCount = 0;                    // +0x7c
    s32 m_TextureCount = 0;                    // +0x80
    s32 m_CurveCount = 0;                      // +0x84
    u16* m_pSubBind = nullptr;                 // +0x88
    const nn::gfx::TextureView** m_ppTextures = nullptr;   // +0x90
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
    void ClearResult() override;
    void Calculate() override;
    u32 Bind(const ResModel& res) override;
    u32 BindModel(ModelObj& model) override;
    void BindFast(const ResModel& res) override;
    void ApplyTo(ModelObj& model) const override;
    const ResBoneVisibilityAnim* GetResource() const { return m_pRes; }

private:
    u32* GetResults() const { return static_cast<u32*>(m_pResult); }

    const ResBoneVisibilityAnim* m_pRes = nullptr;   // +0x68
    u16 m_AnimCount = 0;                             // +0x70
    u8 m_Unk72 = 0;                                  // +0x72: cleared by a bind
    u8 m_Pad73 = 0;                                  // +0x73
    s32 m_CurveCount = 0;                            // +0x74
    const agl::ResAnimCurve* m_pCurves = nullptr;    // +0x78
};
static_assert(sizeof(BoneVisibilityAnimObj) == 0x80);

// ---- not ported ----

}  // namespace nn::g3d
