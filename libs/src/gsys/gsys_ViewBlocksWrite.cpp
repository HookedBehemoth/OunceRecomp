// The writes of a view's camera blocks: the frame's reset, the cameras and the setup.
#include <bit>
#include "agl/agl_OcclusionDepth.h"

#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_EnvUniformBlock.h"
#include "gsys/gsys_SunShadow.h"
#include "gsys/gsys_View.h"
#include "agl/agl_TextureSampling.h"
#include "gsys/gsys_ViewCreate.h"
#include "nn/util/util_Memory.h"

namespace gsys {

namespace {

constexpr u8 kNoIndex = 0xff;

// The members a view's other cameras take from its first: the clocks, the view's data, the frame, the setup, the last
constexpr s32 kFirstViewDataMember = 5;
constexpr s32 kLastViewDataMember = 13;
constexpr s32 kLastMember = 25;

// The primitive texture each slot of the texture table starts with
using agl::PrimitiveTexture;
constexpr PrimitiveTexture kDefaultTextures[RmViewRecord::TextureCount] = {
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadowArray, PrimitiveTexture::DepthShadowArray,
    PrimitiveTexture::DepthShadowArray, PrimitiveTexture::White2D,          PrimitiveTexture::White2D,
    PrimitiveTexture::Black2DArray,     PrimitiveTexture::White2D,          PrimitiveTexture::White2D,
    PrimitiveTexture::White2D,          PrimitiveTexture::Black2D,          PrimitiveTexture::Black2D,
    PrimitiveTexture::White2D,          PrimitiveTexture::White2D,          PrimitiveTexture::Black2D,
    PrimitiveTexture::Zero2D,           PrimitiveTexture::White2D,          PrimitiveTexture::Black2D,
    PrimitiveTexture::Black2D,          PrimitiveTexture::Depth32_1,        PrimitiveTexture::White2D,
    PrimitiveTexture::White2D,          PrimitiveTexture::BlackCube,        PrimitiveTexture::Zero2D,
    PrimitiveTexture::Black2D,          PrimitiveTexture::Black2D,          PrimitiveTexture::Black2D,
    PrimitiveTexture::Black2D,          PrimitiveTexture::Black2D,          PrimitiveTexture::Black2D,
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,
    PrimitiveTexture::DepthShadow,      PrimitiveTexture::DepthShadow,
};

const nn::util::Float4 kBlack = {0.0f, 0.0f, 0.0f, 1.0f};

template <typename T>
T* MemberOf(const agl::UniformBlock& block, s32 member) {
    return reinterpret_cast<T*>(block.GetMemberData(member));
}

/// One cell for the whole frustum (the header's words past +0x60 are left)
void WriteNoCluster(const agl::UniformBlock& block) {
    agl::ViewFrustumClusterHeader& header = *MemberOf<agl::ViewFrustumClusterHeader>(block, ViewBlockClusterMember);
    header.sizeX = header.sizeY = header.sizeZ = header.sizeXY = 1;
    header.listHead = header.listDataSize = header.elementHead = header.listTypeMax = 0;
    header.invSizeX = header.invSizeY = header.invSizeZ = 0.0f;
    header.invLogSliceRatio = 0.0f;
    header.negInvNear = 0.0f;
    header.sliceRatio = 0.0f;
    header.nearZ = 0.1f;
    header.reserved3c = 0;
    header.invProjX = header.invProjY = 1.0f;
    header.clusterCount = 1;
    header.listStride = 1;
    header.farZ = 10000.0f;
    header.nearClamped = 1.0f;
    header.farClamped = 1000.0f;
    header.flags3c = std::bit_cast<u32>(1.0f);
}

void WriteDefaultSetup(const agl::UniformBlock& block) {
    ViewBlockSetup& setup = *MemberOf<ViewBlockSetup>(block, ViewBlockSetupMember);
    for (s32& value : setup.values) value = 0;
    setup.matrix = sead::Frustum::kIdentity43;
    for (nn::util::Float4& color : setup.colors) color = kBlack;
    setup.unk140 = kBlack;
    setup.setupFlags = 0;
    setup.unk154 = 0;
    setup.point = {0.0f, 0.0f};
}

void CopyMembers(const agl::UniformBlock& src, const agl::UniformBlock& dst, s32 first, s32 last) {
    BlockMemberCopyArgs args;
    args.srcFirst = args.dstFirst = first;
    args.srcLast = last;
    CopyBlockMembers(src, dst, args);
}

/// The last frame's matrices, from the copy before
void CopyPreviousMatrices(const agl::UniformBlock& block) {
    BlockMemberCopyArgs args;
    args.srcFirst = args.srcLast = ViewBlockMatricesMember;
    args.dstFirst = ViewBlockPreviousMatricesMember;
    args.srcCopy = block.GetPreviousCopy();
    args.dstCopy = block.GetCurrentCopy();
    CopyBlockMembers(block, block, args);
}

/// No motion: this frame's matrices
void RepeatMatrices(const agl::UniformBlock& block) {
    BlockMemberCopyArgs args;
    args.srcFirst = args.srcLast = ViewBlockMatricesMember;
    args.dstFirst = ViewBlockPreviousMatricesMember;
    CopyBlockMembers(block, block, args);
}

/// What a view's other cameras take from its first
void CopyFirstCamera(const agl::UniformBlock& mainBlock, const agl::UniformBlock& block) {
    CopyViewClocks(mainBlock, block);
    CopyMembers(mainBlock, block, kFirstViewDataMember, kLastViewDataMember);
    CopyMembers(mainBlock, block, ViewBlockFrameMember, ViewBlockFrameMember);
    CopyMembers(mainBlock, block, ViewBlockSetupMember, ViewBlockSetupMember);
    CopyMembers(mainBlock, block, kLastMember, kLastMember);
}

void WriteClusterAndDepthGrid(const RenderViewCamera& camera) {
    const agl::UniformBlock& block = camera.viewBlock;
    if (camera.pCluster != nullptr) {
        *MemberOf<agl::ViewFrustumClusterHeader>(block, ViewBlockClusterMember) = camera.pCluster->header;
    }
    WriteViewCameraDepthGrid(block, camera.pOccluder, camera.pDepthGrid);
}

}  // namespace

void RmViewRecord::WriteSceneView(s32 copy) {
    viewFlags = 0;
    flags = 0;
    pViewport = nullptr;
    pViewport528 = nullptr;
    for (s32 i = 0; i < TextureCount; ++i) {
        pTextures[i] = GetPrimitiveTexture(kDefaultTextures[i]);
        textureStates[i].flags = textureStates[i].flags | RmViewTextureStateFlag::Stale;
        textureStates[i].pSaved = nullptr;
    }
    if (pInlineArg != nullptr) nn::util::FillMemory(pInlineArg, 0, sizeof(*pInlineArg));
    unk0e = kNoIndex;
    if (copy == NoCopy) return;

    const u32 weightSlot = viewSlot & 3u;
    for (u32 i = 0; i < cameraCount; ++i) {
        RenderViewCamera& camera = pCameras[i];
        camera.flags = camera.flags & ~agl::ViewCameraFlag::Used;
        agl::UniformBlock& block = camera.viewBlock;
        block.SetCurrentCopy(static_cast<u32>(copy));
        *MemberOf<ViewBlockViewId>(block, ViewBlockViewIdMember) = {viewSlot, i};
        *MemberOf<nn::util::Float4>(block, ViewBlockSlotWeightsMember) = {
            weightSlot == 0 ? 1.0f : 0.0f,
            weightSlot == 1 ? 1.0f : 0.0f,
            weightSlot == 2 ? 1.0f : 0.0f,
            weightSlot == 3 ? 1.0f : 0.0f,
        };
        WriteNoCluster(block);
        WriteDefaultSetup(block);
    }
    for (EnvUniformBlock& env : envBlocks) {
        env.fogSetA = EnvUniformBlock::NoFogSet;
        env.fogSetB = EnvUniformBlock::NoFogSet;
        env.fogBlend = 0.0f;
        env.block.SetCurrentCopy(static_cast<u32>(copy));
        env.writeClaimed = 0;
    }
    for (ViewTextureTable& table : textureTables) {
        table.copy = static_cast<u8>(copy);
        table.written = 0;
    }
}

void RmViewRecord::WriteCameras(bool cameraCut, bool rangeFlagSet) {
    for (s32 i = 0; i < static_cast<s32>(cameraCount); ++i) {
        RenderViewCamera& camera = pCameras[i];
        if (!NN_UTIL_HAS_ANY(camera.flags, agl::ViewCameraFlag::Used)) continue;
        const agl::UniformBlock& block = camera.viewBlock;
        if (!cameraCut) CopyPreviousMatrices(block);
        WriteViewCameraMembers(camera, viewMask, rangeFlagSet);
        if (cameraCut) RepeatMatrices(block);
        if (i != 0) CopyFirstCamera(pCameras[0].viewBlock, block);
        WriteClusterAndDepthGrid(camera);
        block.FlushCurrentCopy();
    }
}

void RmViewRecord::WriteViewPool(u32 index, const nn::util::MatrixRowMajor4x3f& view,
                                 const nn::util::MatrixRowMajor4x4f& projection, const sead::Frustum& depthFrustum,
                                 bool always, bool cameraCut) {
    RenderViewCamera& camera = pCameras[index < cameraCount ? index : 0];
    if (!always && !NN_UTIL_HAS_ANY(camera.flags, agl::ViewCameraFlag::Used)) return;
    const agl::UniformBlock& block = camera.viewBlock;
    if (!cameraCut) CopyPreviousMatrices(block);
    WriteViewCameraMembers(camera, view, projection, depthFrustum, viewMask, agl::s_GraphicsDepthMode != 0);
    if (cameraCut) RepeatMatrices(block);
    if (index != 0) CopyFirstCamera(pCameras[0].viewBlock, block);
    WriteClusterAndDepthGrid(camera);
    block.FlushCurrentCopy();
}

void RmViewRecord::WriteSetup(s32 value0, s32 value1, s32 value2, s32 value3, const nn::util::MatrixRowMajor4x3f& matrix,
                              const nn::util::Float2& point) {
    ViewBlockSetup setup;
    setup.values[0] = value0;
    setup.values[1] = value1;
    setup.values[2] = value2;
    setup.values[3] = value3;
    setup.matrix = matrix;
    const u32* pColors = GetViewSetupColors();
    for (s32 i = 0; i < ViewBlockSetup::ColorCount; ++i) {
        const u32 color = pColors[i];
        setup.colors[i] = {static_cast<f32>(color >> 24) / 255.0f, static_cast<f32>((color >> 16) & 0xff) / 255.0f,
                           static_cast<f32>((color >> 8) & 0xff) / 255.0f, static_cast<f32>(color & 0xff) / 255.0f};
    }
    setup.unk140 = kBlack;
    setup.setupFlags = setupFlags;
    setup.unk154 = 0;
    setup.point = point;
    *MemberOf<ViewBlockSetup>(pCameras[0].viewBlock, ViewBlockSetupMember) = setup;
}

}  // namespace gsys
