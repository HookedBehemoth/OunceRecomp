#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_GameScene.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_Snapshot.h"
#include "nn/util/util_MinMax.h"

#include "agl/agl_OcclusionDepth.h"
#include "agl/agl_PrimitiveDraw.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "agl/agl_ViewCamera.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"
#include "engine/engine_System.h"
#include "nn/os/os_Mutex.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Matrix.h"
#include "sead/sead_Frustum.h"
#include "sead/sead_Projection.h"
#include "sead/sead_OffsetList.h"

namespace gsys {

using namespace scene;
using engine::TexturePlace;

namespace {

constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kColorAndDepth = 0x101;
constexpr u32 kAlphaReduction = 3;  // an eighth of the size
constexpr s32 kTexture_Picture = 22;

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, agl::TextureFormat format, u32 width, u32 height,
                              TexturePlace place) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    desc.unk30 = kTextureOption;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(const agl::DynamicTexture* pConst) {
    void* pTexture = const_cast<agl::DynamicTexture*>(pConst);
    agl::record::FreeTexture(pTexture);
}

constexpr u32 kTargetOrder = 1;
constexpr u32 kTargetWrites = 2;
void WaitForTexture(agl::DrawHolder& holder, const agl::TextureData& texture, u32 stages) {
    agl::record::Barrier(texture.memory, holder, {stages});
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return sampler.Get(); }

/// A sampler that shows a texture
struct TextureSource {
    explicit TextureSource(const agl::TextureData& texture) { GetData(sampler).Show(texture); }

    agl::record::Sampler sampler{false};
};

/// A buffer whose one target is a texture
struct TextureTarget {
    TextureTarget(const agl::TextureData& texture, u32 width, u32 height) {
        agl::record::SetTargetTexture(target.Get(), texture);
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        buffer.SetSize({static_cast<f32>(width), static_cast<f32>(height)});
    }
    void SetViewport(agl::DrawHolder& holder) { agl::record::SetViewport(buffer.viewport, holder, buffer.buffer); }

    agl::record::LocalColorTarget target;
    agl::record::LocalBuffer buffer;
};

void ApplyState(agl::DrawHolder& holder, bool isBlended) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = isBlended ? state.flags | 1u : state.flags & ~1u;
    agl::record::Apply(state, holder);
}

void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, const void* pValues, u64 size) {
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(pValues, size);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(block, holder, program.GetUniformBlockLocation(0), 0);
}

void DrawScreenQuad(agl::DrawHolder& holder) {
    const auto& quad = agl::s_pPrimitiveVertexArrays->screenQuad;
    agl::record::BindVertexStates(quad, holder);
    agl::record::BindVertexBuffers(quad, holder);
    const auto& meshes = *agl::s_pPrimitiveMeshes;
    const auto& mesh = meshes.screenQuad.triangles;
    agl::record::DrawIndices(mesh, holder, mesh.primitive, 1);
}

/// The strokes are made by mesh shaders
void DrawMesh(agl::DrawHolder& holder) {
    constexpr u32 kMode_Vertices = 0;
    constexpr u32 kMode_Mesh = 1;
    nn::gfx::CommandBuffer(holder.pCommands).SetGeometryMode(kMode_Mesh);
    nn::gfx::CommandBuffer(holder.pCommands).DrawMeshTasks(0, 1);
    nn::gfx::CommandBuffer(holder.pCommands).SetGeometryMode(kMode_Vertices);
}

/// What the programs of the strokes read
struct StrokeValues {
    StrokeValues(const Snapshot& snapshot, f32 strokeWidth, u32 strokeCount)
        : phase(snapshot.strokePhase), width(strokeWidth), count(strokeCount) {
        valuesA[0] = snapshot.strokeValues[2];
        valuesA[1] = snapshot.strokeValues[3];
        valuesB[0] = snapshot.strokeValues[0];
        valuesB[1] = snapshot.strokeValues[1];
        valuesB[2] = snapshot.strokeValues[4];
    }

    f32 phase;
    f32 width;
    f32 valuesA[2] = {};
    u32 count;
    u32 unused14[3] = {};
    f32 valuesB[3] = {};
    u32 unused2c = 0;
    f32 area[4] = {};   // +0x30: x, y (from below), width, height
};
static_assert(NN_OFFSETOF(StrokeValues, count) == 0x10);
static_assert(NN_OFFSETOF(StrokeValues, valuesB) == 0x20);
static_assert(sizeof(StrokeValues) == 0x40);

/// A sphere, as the models' functions give it
struct Sphere {
    f32 center[3] = {};
    f32 radius = 0.0f;
};

/// A list of models (its first part)
struct ModelListWithSphere {
    u8 reserved00[0x70] = {};
    const Sphere* pSphere = nullptr;   // +0x70: null: it is to be calculated
};
static_assert(NN_OFFSETOF(ModelListWithSphere, pSphere) == 0x70);

/// How much of the picture the actor fills, from 0 to 1
f32 CalcSize(const RmViewRecord& view, s32 cameraIndex, const Snapshot& snapshot) {
    constexpr s32 kKindA = 1;
    constexpr s32 kKindB = 6;
    Sphere sphere;
    auto* pModels = reinterpret_cast<ModelListWithSphere*>(GetActorModels(snapshot.pActor));
    if (pModels->pSphere != nullptr) {
        sphere = *pModels->pSphere;
    } else {
        CalcModelListSphere(pModels, &sphere);
    }
    const sead::Frustum& frustum = view.pCameras[cameraIndex].frustum;
    const auto& row = frustum.view.m[2];
    f32 depth = nn::util::math::fma(sphere.center[0], row[0], row[3]);
    depth = nn::util::math::fma(sphere.center[1], row[1], depth);
    depth = nn::util::math::fma(sphere.center[2], row[2], depth);
    const f32 size = depth != 0.0f ? nn::util::math::fabs(frustum.invTanHalfFovy / depth) * sphere.radius : 1.0f;
    if (snapshot.kind == kKindA || snapshot.kind == kKindB) return nn::util::math::fmin(size * 4.0f, 1.0f);
    return nn::util::Clamp(nn::util::math::fma(size, 2.5f, -0.75f), 0.0f, 1.0f);
}

/// The picture the snapshots' scene reads meanwhile: of the third of the cameras' entries
const void* GetPictureTexture(const RenderPipeline& pipeline) {
    struct Entry {
        u8 reserved00[0x10] = {};
        const void* pTexture = nullptr;   // +0x10: a texture sampler
    };
    struct Capture {
        u8 reserved000[0x228] = {};
        sead::OffsetList<Entry> entries{};   // +0x228
    };
    struct CaptureOwner {
        u8 reserved000[0x848] = {};
        Capture capture;       // +0x848
    };
    struct ProbeCapture {
        u8 reserved000[0x1f0] = {};
        const CaptureOwner* pOwner = nullptr;   // +0x1f0
    };
    constexpr u32 kEntry = 2;
    const auto& probes = *reinterpret_cast<const ProbeCapture*>(pipeline.probeCapture);
    const Capture& capture = probes.pOwner->capture;
    // (the game reads the list without the count test and asks for an entry behind it)
    const Entry* const pEntry = capture.entries.nth(kEntry);
    return pEntry != nullptr ? pEntry->pTexture : nullptr;
}

/// The slot's own texture again
void RestoreTexture(RmViewRecord& view, s32 slot) { view.RestoreTexture(slot); }

/// The frames' count: the strokes move every fourth snapshot
u64 g_SnapshotCount = 0;

/// The frustum of the view matrix and projection matrix in lines of the colour, drawn into the view's camera (the
/// corners: the depth range's box by the depth mode, unprojected, near first when the projection's depth term is not
/// positive)
void DrawFrustumLines(agl::DrawHolder& holder, const nn::util::MatrixRowMajor4x3f& viewMatrix,
                      const nn::util::MatrixRowMajor4x4f& projection, const RenderViewCamera& camera,
                      const nn::util::Float4& color, u32 depthMode) {
    agl::DrawState state;
    agl::record::Initialize(state);
    agl::record::Apply(state, holder);
    nn::util::MatrixRowMajor4x3f inverseView = sead::Frustum::kIdentity43;
    nn::util::MatrixInverse(&inverseView, viewMatrix);
    nn::util::MatrixRowMajor4x4f inverse = sead::Frustum::kIdentity44;
    nn::util::MatrixInverse(&inverse, projection);
    const f32 nearZ = depthMode != 0 ? 0.0f : -1.0f;
    const f32 farZ = depthMode > 1 ? 0.0f : 1.0f;
    const f32 depthTerm = projection.m[3][2] < -0.5f ? projection.m[2][3] : projection.m[2][2];
    const bool isPositive = depthTerm > 0.0f;
    const f32 firstZ = isPositive ? farZ : nearZ;
    const f32 secondZ = isPositive ? nearZ : farZ;
    constexpr f32 kCorners[4][2] = {{-1.0f, -1.0f}, {1.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 1.0f}};
    const auto unproject = [&](f32 x, f32 y, f32 z) {
        const nn::util::MatrixRowMajor4x4f& p = inverse;
        const f32 w = p.m[3][3] + p.m[3][1] * y + x * p.m[3][0] + z * p.m[3][2];
        if (__builtin_fabsf(w) > 1.1920929e-07f) {
            const f32 r = 1.0f / w;
            const f32 vx = (p.m[0][3] + p.m[0][1] * y + x * p.m[0][0] + z * p.m[0][2]) * r;
            const f32 vy = (p.m[1][3] + p.m[1][1] * y + x * p.m[1][0] + z * p.m[1][2]) * r;
            const f32 vz = (p.m[2][3] + p.m[2][1] * y + x * p.m[2][0] + z * p.m[2][2]) * r;
            x = vx;
            y = vy;
            z = vz;
        }
        const nn::util::MatrixRowMajor4x3f& v = inverseView;
        return nn::util::Float3{v.m[0][3] + v.m[0][1] * y + x * v.m[0][0] + z * v.m[0][2],
                                v.m[1][3] + v.m[1][1] * y + x * v.m[1][0] + z * v.m[1][2],
                                v.m[2][3] + v.m[2][1] * y + x * v.m[2][0] + z * v.m[2][2]};
    };
    nn::util::Float3 first[4];
    nn::util::Float3 second[4];
    for (s32 i = 0; i < 4; i++) {
        first[i] = unproject(kCorners[i][0], kCorners[i][1], firstZ);
        second[i] = unproject(kCorners[i][0], kCorners[i][1], secondZ);
    }
    agl::record::SetImmMatrices(holder, camera.viewMatrix, camera.frustum.projection);
    for (s32 i = 0; i < 4; i++) agl::record::DrawImmLine(1.0f, holder, first[i], first[(i + 1) % 4], color);
    for (s32 i = 0; i < 4; i++) agl::record::DrawImmLine(1.0f, holder, second[i], second[(i + 1) % 4], color);
    for (s32 i = 0; i < 4; i++) agl::record::DrawImmLine(1.0f, holder, first[i], second[i], color);
}

}  // namespace

f32 Snapshot::Range::Get(f32 size) const { return nn::util::math::fma(atFull - atNone, size, atNone); }

void SnapshotPass::Draw(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view) {
    nn::os::LockMutex(&mutex);
    if (count != 0 && pQueue->recordCount > 0) {
        const void* pPicture = GetPictureTexture(pipeline);
        ShowMeanwhile(view, kTexture_Picture, pPicture);
        view.WriteTextureTable(1);
        RestoreTexture(view, kTexture_Picture);
        view.pBlocks538[1] = pBlock != nullptr ? pBlock : agl::GetRenderManager().pDefaultBlock;
        for (s32 i = 0; i < count; ++i) {
            if (NN_UTIL_HAS_ANY(ppEntries[i]->pSnapshot->flags, SnapshotFlag::On)) DrawEntry(holder, pipeline, view, *ppEntries[i], pPicture);
        }
    }
    nn::os::UnlockMutex(&mutex);
}

void SnapshotPass::DrawEntry(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view, Entry& entry, const void* pPicture) {
    constexpr s32 kTable_Strokes = 1;
    constexpr s32 kTable_Plain = 0xf;
    Snapshot& snapshot = *entry.pSnapshot;
    if (entry.clusterIsNew == 1) {
        agl::DispatchViewFrustumCluster(reinterpret_cast<agl::ViewFrustumCluster&>(entry.cluster), holder);
        entry.clusterIsNew = 0;
    }
    const bool hasStrokes = NN_UTIL_HAS_ANY(snapshot.flags, SnapshotFlag::Strokes);
    if (hasStrokes) ShowMeanwhile(view, kTexture_Picture, pPicture);
    const u32 width = snapshot.texture.GetWidth();
    const u32 height = snapshot.texture.GetHeight();
    agl::DynamicTexture* pColor = nullptr;
    if (hasStrokes) pColor = &Allocate(holder, "SnapshotColor", agl::TextureFormat::R8_G8_B8_A8_Unorm, width, height, TexturePlace::SnapshotColor);
    const agl::DynamicTexture& depth = Allocate(holder, "SnapshotDepth", agl::TextureFormat::D32_Float, width, height, TexturePlace::SnapshotDepth);
    const agl::TextureData& drawn = hasStrokes ? *pColor : snapshot.texture;
    {
        agl::record::LocalDepthTarget depthTarget;
        TextureTarget target(drawn, width, height);
        depthTarget.SetTexture(&depth);
        target.buffer.buffer.SetRenderTargetDepth(&depthTarget.Get());
        DrawScene(holder, pipeline, view, entry, target.buffer, hasStrokes ? kTable_Strokes : kTable_Plain);
        if (hasStrokes) RestoreTexture(view, kTexture_Picture);
        WaitForTexture(holder, drawn, kTargetOrder);
        if (hasStrokes) {
            DrawStrokes(holder, view, entry, *pColor);
            Free(pColor);
        }
        Free(&depth);

        if ((g_SnapshotCount++ & 3) == 0) {
            constexpr f32 kStep = 0.015f;
            snapshot.strokePhase = nn::util::math::fmod(snapshot.strokePhase + kStep, 1.0f);
            snapshot.strokePhaseB = nn::util::math::fmod(snapshot.strokePhaseB + kStep, 1.0f);
        }
        if (NN_UTIL_HAS_ANY(snapshot.flags, SnapshotFlag::Copy)) {
            CopyTexture(reinterpret_cast<const agl::DynamicTexture&>(snapshot.texture), holder,
                        reinterpret_cast<const agl::DynamicTexture&>(snapshot.copy));
            snapshot.flags = (snapshot.flags & ~SnapshotFlag::Copy) | SnapshotFlag::Copied;
        }
        snapshot.flags = snapshot.flags | SnapshotFlag::Drawn;
    }
}

void SnapshotPass::DrawScene(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view, const Entry& entry,
                             agl::record::LocalBuffer& buffer, s32 table) {
    constexpr u32 kAllItems = 0xffffffffu;
    constexpr s32 kSlot = 0x12;
    constexpr s32 kSlot_Debug = 10;
    const s32 camera = entry.index + FirstCamera;
    agl::RenderBufferClearValues values;
    for (auto& clear : values.colors) std::memcpy(clear, entry.pSnapshot->clearColor, sizeof clear);
    values.depth = 1.0f;
    buffer.Begin(holder, kColorAndDepth, kColorAndDepth, values);

    PassCallKey key = MakeKey("Model(SnapShot)", *pQueue, kAllItems, 0, table, PassWord::None, static_cast<u32>(camera));
    key.key.subIndex = static_cast<u32>(entry.index);
    const ViewWorkEnd* pDebug = pipeline.pObject32f0;
    const bool isDebug = pDebug != nullptr && NN_UTIL_HAS_ANY(pDebug->flags, ViewWorkEndFlag::Visualize);
    key.key.slotOverride = isDebug ? kSlot_Debug : kSlot;
    DrawPassKey(view, holder, key);
    DrawVfx(holder, view, camera, buffer.buffer);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawVfx(agl::DrawHolder& holder, RmViewRecord& view, s32 camera, const agl::RenderBuffer& buffer) {
    constexpr u32 kMethod = 0x1e;
    if (!HasVfxMethod(&view, kMethod)) return;

    /// What the effects' callbacks read of the pass
    struct VfxPass {
        u64 unk00 = 0;
        const RmViewRecord* pView = nullptr;   // +0x08
        u8 unk10[0x68] = {};
        u8 unset[0x80];
        u32 unkf8 = 0;
        u32 unkfc = 0;
        const s32* pCamera = nullptr;          // +0x100
    } pass;
    static_assert(NN_OFFSETOF(VfxPass, unkf8) == 0xf8);
    std::memset(pass.unset, 0xff, sizeof pass.unset);
    pass.pView = &view;
    pass.pCamera = &camera;

    nn::vfx::CameraBlock block{};
    CopyCameraToVfxBlock(view.pCameras[camera], block);
    const f32* pArea = buffer.GetPhysicalArea();
    block.width = pArea[2] - pArea[0];
    block.height = pArea[3] - pArea[1];
    block.pGfxContext = &holder;
    block.viewIndex = view.viewSlot;
    block.method = kMethod;
    block.texture = GetVfxTableSlot(view.textureTables[0]);
    block.targetD0 = -1;
    block.targetD4 = -1;
    block.pGroups = &pass;
    const VfxGroupSet& groups = *view.pShadowHolder;
    s_pVfxManager->DrawMethodDispatch(&holder.GetJobHolder(), groups.vfxGroups, groups.vfxGroupCount, 1u << kMethod, block,
                                                              (view.vfxFlags & RmViewRecord::Flag_IncludeLastGroup) != 0);
}

void SnapshotPass::DrawStrokes(agl::DrawHolder& holder, const RmViewRecord& view, const Entry& entry, agl::DynamicTexture& color) {
    Snapshot& snapshot = *entry.pSnapshot;
    const u32 width = color.GetWidth();
    const u32 height = color.GetHeight();
    const f32 size = CalcSize(view, entry.index + FirstCamera, snapshot);
    const bool hasBackground = NN_UTIL_HAS_ANY(snapshot.flags, SnapshotFlag::BackgroundStrokes);
    agl::DynamicTexture* pBlurred = nullptr;
    if (hasBackground) {
        pBlurred = &Allocate(holder, "AlphaDiffTexture", agl::TextureFormat::R8_Unorm, width >> kAlphaReduction, height >> kAlphaReduction,
                             TexturePlace::SnapshotAlpha);
        DrawAlphaBlur(holder, snapshot, color, *pBlurred, size);
    }
    agl::DynamicTexture& strokes =
        Allocate(holder, "SnapshotStrokeTexture", agl::TextureFormat::R8_G8_B8_A8_Unorm, width, height, TexturePlace::SnapshotStrokes);
    agl::DynamicTexture* pBackground = nullptr;
    if (hasBackground) {
        pBackground = &Allocate(holder, "SnapshotBackgroundStrokeTexture", agl::TextureFormat::R8_G8_B8_A8_Unorm, width, height,
                                TexturePlace::SnapshotBackground);
        DrawBackground(holder, snapshot, color, *pBlurred, *pBackground, size);
    }
    DrawBrush(holder, snapshot, color, strokes, size);
    DrawComposite(holder, snapshot, color, strokes, pBackground);
    Free(pBlurred);
    Free(&strokes);
    Free(pBackground);
}

void SnapshotPass::DrawAlphaBlur(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                                 const agl::DynamicTexture& output, f32 size) {
    const agl::ShaderProgram& program = *pAlphaBlur;
    agl::record::BindProgram(program, holder);
    const u32 width = color.GetWidth() >> kAlphaReduction;
    const u32 height = color.GetHeight() >> kAlphaReduction;
    TextureTarget target(output, width, height);
    target.SetViewport(holder);

    // a Gauss blur's weights, by the squares of the distances 0, 1, 2, 4, 5 (the game uses an expf of its own)
    const f32 deviation = snapshot.blurWidth.Get(size);
    const f32 falloff = 0.5f / (deviation * deviation);
    const f32 at1 = nn::util::math::exp(-falloff);
    const f32 at2 = nn::util::math::exp(falloff * -2.0f);
    const f32 at4 = nn::util::math::exp(falloff * -4.0f);
    const f32 at5 = nn::util::math::exp(falloff * -5.0f);
    const f32 scale = 1.0f / nn::util::math::fma(at2 + at1 + at4, 4.0f, nn::util::math::fma(at5, 8.0f, 1.0f));
    const f32 values[8] = {1.0f / static_cast<f32>(width), 1.0f / static_cast<f32>(height), scale, at1 * scale, at2 * scale,
                           at4 * scale, at5 * scale};
    BindValues(holder, program, values, sizeof values);
    TextureSource source(color);
    agl::record::BindTexture(program, holder, 0, source.sampler.Get());
    ApplyState(holder, false);
    agl::record::BeginTargets(target.buffer.buffer, holder, 0);
    DrawScreenQuad(holder);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawBackground(agl::DrawHolder& holder, Snapshot& snapshot, const agl::DynamicTexture& color,
                                  const agl::DynamicTexture& blurred, const agl::DynamicTexture& output, f32 size) {
    constexpr u32 kStrokeCount = 5000;
    WaitForTexture(holder, blurred, kTargetOrder);
    const agl::ShaderProgram& program = *pBackgroundStrokes;
    agl::record::BindProgram(program, holder);
    TextureTarget target(output, color.GetWidth(), color.GetHeight());
    target.SetViewport(holder);
    const StrokeValues values(snapshot, snapshot.backgroundWidth.Get(size), kStrokeCount);
    BindValues(holder, program, &values, sizeof values);
    TextureSource blurredSource(blurred);
    agl::record::BindTexture(program, holder, 0, snapshot.strokeTexture);
    agl::record::BindTexture(program, holder, 1, blurredSource.sampler.Get());
    ApplyState(holder, true);
    agl::RenderBufferClearValues clear;
    clear.depth = 1.0f;
    agl::record::SetUpTargets(target.buffer.buffer, holder, target.buffer.viewport, kColorAndDepth, kColorAndDepth, clear);
    DrawMesh(holder);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawBrush(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                             const agl::DynamicTexture& output, f32 size) {
    constexpr u32 kStrokeCount = 12000;
    const u32 width = color.GetWidth();
    const u32 height = color.GetHeight();
    {
        constexpr f32 kNothing[4] = {};
        TextureTarget target(output, width, height);
        target.SetViewport(holder);
        agl::record::BeginTargets(target.buffer.buffer, holder, 0);
        agl::record::ClearTarget(target.buffer.buffer, holder, 0, agl::record::ClearFlag::Color, kNothing, 0,
                                 target.buffer.viewport, 1.0f);
        agl::record::PopTarget(holder);
    }
    const agl::ShaderProgram& program = *pStrokes;
    agl::record::BindProgram(program, holder);
    TextureTarget target(output, width, height);
    const f32 fullWidth = static_cast<f32>(width);
    const f32 fullHeight = static_cast<f32>(height);
    const f32* pArea = snapshot.strokeArea;
    const f32 x = pArea[0] * fullWidth;
    const f32 y = pArea[1] * fullHeight;
    const f32 right = (pArea[2] - pArea[0]) * fullWidth + x;
    const f32 bottom = (pArea[3] - pArea[1]) * fullHeight + y;
    agl::ViewportBounds& bounds = target.buffer.viewport.bounds;
    bounds.x0 = nn::util::Min(x, right);
    bounds.y0 = nn::util::Min(y, bottom);
    bounds.x1 = nn::util::Max(x, right);
    bounds.y1 = nn::util::Max(y, bottom);
    target.SetViewport(holder);

    StrokeValues values(snapshot, snapshot.strokeWidth.Get(size), kStrokeCount);
    values.area[0] = pArea[0];
    values.area[1] = 1.0f - pArea[3];
    values.area[2] = pArea[2] - pArea[0];
    values.area[3] = pArea[3] - pArea[1];
    BindValues(holder, program, &values, sizeof values);
    TextureSource source(color);
    agl::record::BindTexture(program, holder, 0, source.sampler.Get());
    ApplyState(holder, false);
    agl::record::BeginTargets(target.buffer.buffer, holder, 0);
    DrawMesh(holder);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawComposite(agl::DrawHolder& holder, const Snapshot& snapshot, const agl::DynamicTexture& color,
                                 const agl::DynamicTexture& strokes, const agl::DynamicTexture* pBackground) {
    constexpr u32 kProgram = 2;
    constexpr u32 kProgram_Background = 4;
    WaitForTexture(holder, strokes, kTargetWrites);
    if (pBackground != nullptr) WaitForTexture(holder, *pBackground, kTargetWrites);
    const agl::ShaderProgram& program = *pComposite->ppPrograms[pBackground != nullptr ? kProgram_Background : kProgram];
    agl::record::BindProgram(program, holder);
    TextureTarget target(snapshot.texture, color.GetWidth(), color.GetHeight());
    target.SetViewport(holder);
    struct Values {
        f32 value = 0.0f;
        u32 mode = 0;
        u32 unused[2] = {};
    } values;
    values.value = snapshot.compositeValue;
    values.mode = snapshot.compositeMode;
    BindValues(holder, program, &values, sizeof values);
    TextureSource source(color);
    agl::record::BindTexture(program, holder, 0, source.sampler.Get());
    TextureSource strokeSource(strokes);
    agl::record::BindTexture(program, holder, 1, strokeSource.sampler.Get());
    if (pBackground != nullptr) {
        TextureSource background(*pBackground);
        agl::record::BindTexture(program, holder, 2, background.sampler.Get());
    }
    ApplyState(holder, false);
    agl::record::BeginTargets(target.buffer.buffer, holder, 0);
    DrawScreenQuad(holder);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawFrustums(agl::DrawHolder& holder, RmViewRecord& view) {
    constexpr nn::util::Float4 kRed = {1.0f, 0.0f, 0.0f, 1.0f};
    nn::os::LockMutex(&mutex);
    for (s32 i = 0; i < count; i++) {
        Entry& entry = *ppEntries[i];
        Snapshot& snapshot = *entry.pSnapshot;
        if (snapshot.showsFrustum != 1) continue;
        SnapshotCamera& camera = snapshot.camera;
        camera.eye = snapshot.eye;
        camera.at = snapshot.at;
        camera.eyeDouble[0] = snapshot.eye.x;
        camera.eyeDouble[1] = snapshot.eye.y;
        camera.eyeDouble[2] = snapshot.eye.z;
        camera.atDouble[0] = snapshot.at.x;
        camera.atDouble[1] = snapshot.at.y;
        camera.atDouble[2] = snapshot.at.z;
        camera.DoUpdateMatrix(&camera.viewMatrix);
        const agl::DynamicTextureShape& shape = snapshot.texture.shape;
        const f32 width = static_cast<f32>(shape.width > 1 ? shape.width : 1u);
        const f32 aspect = width / static_cast<f32>(shape.GetShownHeight());
        sead::PerspectiveProjection projection;
        projection.Set(snapshot.nearZ, snapshot.farZ, snapshot.fovy, aspect);
        const nn::util::MatrixRowMajor4x4f& matrix = projection.GetProjectionMatrix(agl::GetGraphicsDepthMode());
        DrawFrustumLines(holder, entry.viewMatrix, matrix, *view.pCameras, kRed, agl::s_GraphicsDepthMode);
    }
    nn::os::UnlockMutex(&mutex);
}

}  // namespace gsys
