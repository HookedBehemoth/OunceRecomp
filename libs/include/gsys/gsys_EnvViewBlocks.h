// The small views (mirrors and other views drawn into a texture).
#pragma once

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_Env.h"
#include "sead/sead_Camera.h"
#include "sead/sead_Projection.h"
#include "nn/util/util_EnumFlags.h"

namespace gsys {

/// A mirror's plane (game logic).
struct SmallViewPlane {
    virtual ~SmallViewPlane() = default;
    /// A point on it
    virtual void GetPoint(nn::util::Float3* pOut) const = 0;
};

/// SmallViewSource::flags
enum class SmallViewSourceFlag : u16 {
    None = 0,
    MainCamera = 1u << 7,                         // it looks through the main camera
    Mirrored = 1u << 8,                           // ... mirrored at the plane's height
};
NN_UTIL_ENUM_FLAGS(SmallViewSourceFlag)

/// What a small view shows, and the size of its texture.
struct SmallViewSource {
    static constexpr u16 Dimension3D = 3;

    u8 reserved000[0x48] = {};
    u16 width = 0;                                // +0x48
    u16 height = 0;                               // +0x4a
    u8 reserved04c[6] = {};
    u16 dimension = 0;                            // +0x52
    u8 reserved054[0x14c] = {};
    f32 nearZ = 0.0f;                             // +0x1a0
    f32 farZ = 0.0f;                              // +0x1a4
    f32 fovy = 0.0f;                              // +0x1a8
    u8 reserved1ac[0x1c] = {};
    nn::util::MatrixRowMajor4x3f view{};          // +0x1c8
    u8 reserved1f8[0x58] = {};
    SmallViewSourceFlag flags = SmallViewSourceFlag::None;  // +0x250
    u8 reserved252[0xa6] = {};
    const SmallViewPlane* pPlane = nullptr;       // +0x2f8: null: the height is 0

    /// The texture's size, at least 1
    nn::util::Float2 GetSize() const;
};
static_assert(NN_OFFSETOF(SmallViewSource, dimension) == 0x52);
static_assert(NN_OFFSETOF(SmallViewSource, nearZ) == 0x1a0);
static_assert(NN_OFFSETOF(SmallViewSource, view) == 0x1c8);
static_assert(NN_OFFSETOF(SmallViewSource, flags) == 0x250);
static_assert(NN_OFFSETOF(SmallViewSource, pPlane) == 0x2f8);

/// A small view: its slot among the small views, its camera and its light cluster.
struct EnvSmallViewBlock {
    static constexpr s32 FirstView = 10;   // the pipeline's view of slot 0

    s32 slot = 0;                                // +0x0
    u8 pad4[4] = {};
    sead::DirectCamera camera;                   // +0x8
    sead::DirectProjection projection;           // +0x70
    SmallViewSource* pSource = nullptr;          // +0x168
    agl::ViewFrustumCluster cluster;             // +0x170
    u8 updated = 0;                              // +0x770

    /// The camera and projection from the source (f_831f94e0)
    void UpdateCamera();
};

/// EnvViewBlocks with the light clusters' data (the update's).
struct EnvClusterViewBlocks : EnvViewBlocks {
    u8 reserved60[0x20] = {};
    agl::ShaderStorageBlock* pClusterData = nullptr;   // +0x80
};

}  // namespace gsys
