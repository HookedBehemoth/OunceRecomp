#pragma once

#include "agl/agl_DrawHolder.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_Env.h"
#include "nn/os/os_Mutex.h"

namespace gsys {

class RenderPipeline;

/// A snapshot's camera: a sead look-at camera of the game's (its double eye and target as the update reads them)
struct GUEST_CLASS(vt_sead_look_at_camera, vt_sead_look_at_camera_b) SnapshotCamera {
    /// The view matrix from the eye, the target and the up vector (sead::Camera::doUpdateMatrix)
    GUEST_VIRTUAL(0x20) void DoUpdateMatrix(nn::util::MatrixRowMajor4x3f* pDst) const;

    const void* pVtable = nullptr;                 // +0x00
    nn::util::MatrixRowMajor4x3f viewMatrix{};     // +0x08
    nn::util::Float3 eye{};                        // +0x38
    nn::util::Float3 at{};                         // +0x44
    nn::util::Float3 up{};                         // +0x50
    u8 reserved5c[4] = {};
    f64 eyeDouble[3] = {};                         // +0x60
    f64 atDouble[3] = {};                          // +0x78
};
static_assert(NN_OFFSETOF(SnapshotCamera, eye) == 0x38);
static_assert(NN_OFFSETOF(SnapshotCamera, eyeDouble) == 0x60);
static_assert(sizeof(SnapshotCamera) == 0x90);

/// A snapshot of an actor: the texture it is drawn into, and how (made with the actor's Snapshot component)
struct Snapshot {
    static constexpr u16 Flag_Drawn = 1u << 0;
    static constexpr u16 Flag_On = 1u << 1;
    static constexpr u16 Flag_Strokes = 1u << 2;             // drawn like with a brush
    static constexpr u16 Flag_Copy = 1u << 4;                // the copy is asked for
    static constexpr u16 Flag_Copied = 1u << 5;
    static constexpr u16 Flag_BackgroundStrokes = 1u << 6;

    /// A length by the actor's size in the picture
    struct Range {
        f32 atFull = 0.0f;
        f32 atNone = 0.0f;

        f32 Get(f32 size) const;
    };

    u8 reserved000[8] = {};
    agl::TextureData texture;   // +0x008
    agl::TextureData copy;      // +0x0c8
    nn::util::Float3 eye{};               // +0x188: of the camera
    nn::util::Float3 at{};                // +0x194
    f32 nearZ = 0.0f;                     // +0x1a0: of the projection
    f32 farZ = 0.0f;                      // +0x1a4
    f32 fovy = 0.0f;                      // +0x1a8
    f32 clearColor[4] = {};               // +0x1ac
    u8 reserved1bc[4] = {};
    SnapshotCamera camera;                // +0x1c0
    u16 flags = 0;                        // +0x250: Flag_*
    u8 reserved252[0x2f0 - 0x252] = {};
    s32 kind = 0;                         // +0x2f0
    u8 reserved2f4[0x309 - 0x2f4] = {};
    u8 compositeMode = 0;                 // +0x309
    u8 showsFrustum = 0;                  // +0x30a: 1: its camera's frustum is drawn into the view (DrawFrustums)
    u8 reserved30b[5] = {};
    f32 compositeValue = 0.0f;            // +0x310
    Range strokeWidth;                    // +0x314
    f32 strokeValues[5] = {};             // +0x31c
    u8 reserved330[0x3c0 - 0x330] = {};
    Range backgroundWidth;                // +0x3c0
    Range blurWidth;                      // +0x3c8
    f32 strokeArea[4] = {};               // +0x3d0: x0, y0, x1, y1 of the picture's
    f32 strokePhase = 0.0f;               // +0x3e0
    f32 strokePhaseB = 0.0f;              // +0x3e4
    agl::TextureSamplerData strokeTexture;   // +0x3e8
    void* pActor = nullptr;               // +0x4e0
};
static_assert(NN_OFFSETOF(Snapshot, texture) == 0x008);
static_assert(NN_OFFSETOF(Snapshot, copy) == 0x0c8);
static_assert(NN_OFFSETOF(Snapshot, eye) == 0x188);
static_assert(NN_OFFSETOF(Snapshot, fovy) == 0x1a8);
static_assert(NN_OFFSETOF(Snapshot, clearColor) == 0x1ac);
static_assert(NN_OFFSETOF(Snapshot, camera) == 0x1c0);
static_assert(NN_OFFSETOF(Snapshot, showsFrustum) == 0x30a);
static_assert(NN_OFFSETOF(Snapshot, flags) == 0x250);
static_assert(NN_OFFSETOF(Snapshot, kind) == 0x2f0);
static_assert(NN_OFFSETOF(Snapshot, compositeMode) == 0x309);
static_assert(NN_OFFSETOF(Snapshot, compositeValue) == 0x310);
static_assert(NN_OFFSETOF(Snapshot, strokeValues) == 0x31c);
static_assert(NN_OFFSETOF(Snapshot, backgroundWidth) == 0x3c0);
static_assert(NN_OFFSETOF(Snapshot, strokeArea) == 0x3d0);
static_assert(NN_OFFSETOF(Snapshot, strokeTexture) == 0x3e8);
static_assert(NN_OFFSETOF(Snapshot, pActor) == 0x4e0);

/// The snapshots of a scene's actors, drawn into their textures (pass_snapshot; its first part). An actor's snapshot comes
/// into the list when its Snapshot component is made
struct SnapshotPass {
    static constexpr s32 FirstCamera = 10;   // the snapshots' cameras of the view

    struct Entry {
        s32 index = 0;                       // of the snapshot's camera, and its pass
        u8 reserved004[0xc] = {};
        nn::util::MatrixRowMajor4x3f viewMatrix{};   // +0x10: the snapshot's view (world to camera)
        u8 reserved040[0x168 - 0x40] = {};
        Snapshot* pSnapshot = nullptr;       // +0x168
        u8 cluster[0x600] = {};              // +0x170: the camera's light cluster
        u8 clusterIsNew = 0;                 // +0x770: 1
        u8 reserved771[7] = {};
    };
    static_assert(NN_OFFSETOF(Entry, viewMatrix) == 0x10);
    static_assert(NN_OFFSETOF(Entry, pSnapshot) == 0x168);
    static_assert(NN_OFFSETOF(Entry, clusterIsNew) == 0x770);
    static_assert(sizeof(Entry) == 0x778);
    /// The programs of the last draw
    struct Composite {
        u8 reserved00[8] = {};
        const agl::ShaderProgram* const* ppPrograms = nullptr;   // +0x08
    };

    /// Draws the snapshots that are on
    void Draw(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view);
    /// The frustums of the snapshots' cameras that show theirs, as red lines into the view (their cameras brought up
    /// to date first)
    GUEST_REPLACE(color_copy_last_draw) void DrawFrustums(agl::DrawHolder& holder, RmViewRecord& view);

    u8 reserved00[0x18] = {};
    s32 count = 0;                           // +0x18
    s32 capacity = 0;
    Entry** ppEntries = nullptr;             // +0x20
    nn::os::MutexType mutex;                 // +0x28
    u8 reserved48[0x10] = {};
    RenderQueue* pQueue = nullptr;           // +0x58
    const Composite* pComposite = nullptr;   // +0x60
    const agl::ShaderProgram* pStrokes = nullptr;            // +0x68
    const agl::ShaderProgram* pAlphaBlur = nullptr;          // +0x70
    const agl::ShaderProgram* pBackgroundStrokes = nullptr;  // +0x78
    const agl::UniformBlock* pBlock = nullptr;   // +0x80: a uniform block, null: the default

private:
    void DrawEntry(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view, Entry& entry,
                   const void* pPictureTexture);
    void DrawScene(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view, const Entry& entry,
                   agl::record::LocalBuffer& buffer, s32 table);
    void DrawVfx(agl::DrawHolder& holder, RmViewRecord& view, s32 camera, const agl::RenderBuffer& buffer);
    void DrawStrokes(agl::DrawHolder& holder, const RmViewRecord& view, const Entry& entry, agl::DynamicTexture& color);
    void DrawAlphaBlur(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                       const agl::DynamicTexture& target, f32 size);
    void DrawBackground(agl::DrawHolder& holder, Snapshot& snapshot, const agl::DynamicTexture& color,
                        const agl::DynamicTexture& blurred, const agl::DynamicTexture& target, f32 size);
    void DrawBrush(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                   const agl::DynamicTexture& target, f32 size);
    void DrawComposite(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                       const agl::DynamicTexture& strokes, const agl::DynamicTexture* pBackground);
};
static_assert(NN_OFFSETOF(SnapshotPass, mutex) == 0x28);
static_assert(NN_OFFSETOF(SnapshotPass, pQueue) == 0x58);
static_assert(NN_OFFSETOF(SnapshotPass, pBlock) == 0x80);

}  // namespace gsys
