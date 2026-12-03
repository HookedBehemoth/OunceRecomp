#include "agl/agl_ViewFrustumCluster.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_Snapshot.h"

#include <algorithm>
#include <cmath>

#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "agl/agl_UniformRing.h"
#include "agl/agl_ViewCamera.h"
#include "gsys/gsys_SceneDispatch.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "gsys/gsys_VfxDraw.h"

namespace gsys {

using namespace scene;
using engine::TexturePlace;

namespace {

constexpr u32 kFormat_Alpha = 1;
constexpr u32 kFormat_Color = 0x1e;
constexpr u32 kFormat_Depth = 0x5c;
constexpr u32 kTextureOption = 4;   // (DynamicTextureDesc::unk30, meaning unknown)
constexpr u32 kColorAndDepth = 0x101;
constexpr u32 kAlphaReduction = 3;  // an eighth of the size
constexpr s32 kTexture_Picture = 22;

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, u32 format, u32 width, u32 height, TexturePlace place) {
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
void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture, u32 stages) {
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture.memory), {stages});
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

/// A sampler that shows a texture
struct TextureSource {
    explicit TextureSource(const agl::RegisteredTextureData& texture) { GetData(sampler).Show(texture); }

    agl::record::Sampler sampler{false};
};

/// A buffer whose one target is a texture
struct TextureTarget {
    TextureTarget(const agl::RegisteredTextureData& texture, u32 width, u32 height) {
        agl::record::SetTargetTexture(target.Get(), texture);
        buffer.buffer.SetRenderTargetColor(0, &target.Get());
        buffer.SetSize({static_cast<f32>(width), static_cast<f32>(height)});
    }
    void SetViewport(agl::DrawHolder& holder) { agl::record::SetViewport(holder, buffer.viewport, buffer.buffer); }

    agl::record::LocalColorTarget target;
    agl::record::LocalBuffer buffer;
};

void ApplyState(agl::DrawHolder& holder, bool isBlended) {
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = isBlended ? state.flags | 1u : state.flags & ~1u;
    agl::record::Apply(holder, state);
}

void BindValues(agl::DrawHolder& holder, const agl::ShaderProgram& program, const void* pValues, u64 size) {
    const agl::UniformBlock& block = agl::GetUniformRing().Allocate(pValues, size);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, block, program.GetUniformBlockLocation(0), 0);
}

void DrawScreenQuad(agl::DrawHolder& holder) {
    const auto& quad = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, quad);
    agl::record::BindVertexBuffers(holder, quad);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& mesh = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
    agl::record::DrawIndices(holder, mesh, mesh.primitive, 1);
}

/// The strokes are made by mesh shaders
void DrawMesh(agl::DrawHolder& holder) {
    constexpr u32 kMode_Vertices = 0;
    constexpr u32 kMode_Mesh = 1;
    nvn::GetProcs().CommandBufferSetGeometryProcessingMode(holder.pCommands, kMode_Mesh);
    nvn::GetProcs().CommandBufferDrawMeshTasks(holder.pCommands, 0, 1);
    nvn::GetProcs().CommandBufferSetGeometryProcessingMode(holder.pCommands, kMode_Vertices);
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
    const engine::Calls& calls = engine::GetCalls();
    Sphere sphere;
    auto* pModels = reinterpret_cast<ModelListWithSphere*>(calls.actor_model_list(snapshot.pActor));
    if (pModels->pSphere != nullptr) {
        sphere = *pModels->pSphere;
    } else {
        calls.model_list_point_calc(pModels, &sphere);
    }
    const sead::Frustum& frustum = view.pCameras[cameraIndex].frustum;
    const auto& row = frustum.view.m[2];
    f32 depth = std::fma(sphere.center[0], row[0], row[3]);
    depth = std::fma(sphere.center[1], row[1], depth);
    depth = std::fma(sphere.center[2], row[2], depth);
    const f32 size = depth != 0.0f ? std::fabs(frustum.invTanHalfFovy / depth) * sphere.radius : 1.0f;
    if (snapshot.kind == kKindA || snapshot.kind == kKindB) return std::fmin(size * 4.0f, 1.0f);
    return std::clamp(std::fma(size, 2.5f, -0.75f), 0.0f, 1.0f);
}

/// The picture the snapshots' scene reads meanwhile: of the third of the cameras' entries
const void* GetPictureTexture(const RenderPipeline& pipeline) {
    struct Node {
        const Node* pPrevious = nullptr;
        const Node* pNext = nullptr;
    };
    struct Capture {
        u8 reserved000[0x228] = {};
        Node list;             // +0x228
        u32 count = 0;         // +0x238
        s32 nodeOffset = 0;    // +0x23c
    };
    struct CaptureOwner {
        u8 reserved000[0x848] = {};
        Capture capture;       // +0x848
    };
    struct Entry {
        u8 reserved00[0x10] = {};
        const void* pTexture = nullptr;   // +0x10: a texture sampler
    };
    struct ProbeCapture {
        u8 reserved000[0x1f0] = {};
        const CaptureOwner* pOwner = nullptr;   // +0x1f0
    };
    constexpr u32 kEntry = 2;
    const auto& probes = *reinterpret_cast<const ProbeCapture*>(pipeline.probeCapture);
    const Capture& capture = probes.pOwner->capture;
    const Node* pNode = &capture.list;
    // (the game reads the list without this test and asks for an entry behind it)
    if (capture.count <= kEntry) return nullptr;
    for (u32 i = 0; i <= kEntry; ++i) pNode = pNode->pNext;
    return reinterpret_cast<const Entry*>(reinterpret_cast<const u8*>(pNode) - capture.nodeOffset)->pTexture;
}

/// The slot's own texture again
void RestoreTexture(RmViewRecord& view, s32 slot) {
    auto& table = reinterpret_cast<agl::SystemTextureTable&>(view);
    auto*& pSaved = reinterpret_cast<agl::TextureSamplerData*&>(table.slots[slot].unk00);
    if (pSaved == nullptr) return;
    SetTexture(view, slot, pSaved);
    pSaved = nullptr;
}

/// The frames' count: the strokes move every fourth snapshot
u64 g_SnapshotCount = 0;

}  // namespace

f32 Snapshot::Range::Get(f32 size) const { return std::fma(atFull - atNone, size, atNone); }

void SnapshotPass::Draw(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view) {
    const engine::Calls& calls = engine::GetCalls();
    calls.lock_mutex(&mutex);
    if (count != 0 && pQueue->recordCount > 0) {
        const void* pPicture = GetPictureTexture(pipeline);
        ShowMeanwhile(view, kTexture_Picture, pPicture);
        reinterpret_cast<agl::SystemTextureTable&>(view).Write(1);
        RestoreTexture(view, kTexture_Picture);
        view.pBlocks538[1] = pBlock != nullptr ? pBlock : agl::GetRenderManager().pDefaultBlock;
        for (s32 i = 0; i < count; ++i) {
            if ((ppEntries[i]->pSnapshot->flags & Snapshot::Flag_On) != 0) DrawEntry(holder, pipeline, view, *ppEntries[i], pPicture);
        }
    }
    calls.unlock_mutex(&mutex);
}

void SnapshotPass::DrawEntry(agl::DrawHolder& holder, RenderPipeline& pipeline, RmViewRecord& view, Entry& entry, const void* pPicture) {
    constexpr s32 kTable_Strokes = 1;
    constexpr s32 kTable_Plain = 0xf;
    Snapshot& snapshot = *entry.pSnapshot;
    if (entry.clusterIsNew == 1) {
        agl::DispatchViewFrustumCluster(reinterpret_cast<agl::ViewFrustumCluster&>(entry.cluster), holder);
        entry.clusterIsNew = 0;
    }
    const bool hasStrokes = (snapshot.flags & Snapshot::Flag_Strokes) != 0;
    if (hasStrokes) ShowMeanwhile(view, kTexture_Picture, pPicture);
    const u32 width = snapshot.texture.GetWidth();
    const u32 height = snapshot.texture.GetHeight();
    agl::DynamicTexture* pColor = nullptr;
    if (hasStrokes) pColor = &Allocate(holder, "SnapshotColor", kFormat_Color, width, height, TexturePlace::SnapshotColor);
    const agl::DynamicTexture& depth = Allocate(holder, "SnapshotDepth", kFormat_Depth, width, height, TexturePlace::SnapshotDepth);
    const agl::RegisteredTextureData& drawn = hasStrokes ? *pColor : snapshot.texture;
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
            snapshot.strokePhase = std::fmod(snapshot.strokePhase + kStep, 1.0f);
            snapshot.strokePhaseB = std::fmod(snapshot.strokePhaseB + kStep, 1.0f);
        }
        if ((snapshot.flags & Snapshot::Flag_Copy) != 0) {
            CopyTexture(holder, reinterpret_cast<const agl::DynamicTexture&>(snapshot.texture),
                        reinterpret_cast<const agl::DynamicTexture&>(snapshot.copy));
            snapshot.flags = static_cast<u16>((snapshot.flags & ~Snapshot::Flag_Copy) | Snapshot::Flag_Copied);
        }
        snapshot.flags |= Snapshot::Flag_Drawn;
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

    PassCallKey key = MakeKey("Model(SnapShot)", *pQueue, kAllItems, 0, table, 0, static_cast<u32>(camera));
    key.key.unk0c = static_cast<u32>(entry.index);
    const ViewWorkEnd* pDebug = pipeline.pObject32f0;
    const bool isDebug = pDebug != nullptr && (pDebug->flags & ViewWorkEnd::Flag_NoFrameOverride) != 0;
    key.key.slotOverride = isDebug ? kSlot_Debug : kSlot;
    DrawPassKey(view, holder, key);
    DrawVfx(holder, view, camera, buffer.buffer);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawVfx(agl::DrawHolder& holder, RmViewRecord& view, s32 camera, const agl::RenderBuffer& buffer) {
    constexpr u32 kMethod = 0x1e;
    const engine::Calls& calls = engine::GetCalls();
    if ((calls.vfx_view_has_method(&view, kMethod) & 1) == 0) return;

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

    const auto& vfxView = reinterpret_cast<const VfxDrawView&>(view);
    nn::vfx::CameraBlock block{};
    vfxView.pCameras[camera].CopyToCameraBlock(block);
    const f32* pArea = buffer.GetPhysicalArea();
    block.width = pArea[2] - pArea[0];
    block.height = pArea[3] - pArea[1];
    block.pGfxContext = &holder;
    block.viewIndex = view.viewSlot;
    block.method = kMethod;
    block.texture = vfxView.textureTables[0].GetCurrentTexture();
    block.targetD0 = -1;
    block.targetD4 = -1;
    block.pGroups = &pass;
    const VfxGroupSet& groups = *vfxView.pGroups;
    static_cast<VfxManager*>(GetVfxManager())->DrawMethodDispatch(reinterpret_cast<VfxGfxContext*>(&holder), groups.groups, groups.count, 1u << kMethod, block,
                                                              (vfxView.flags & VfxDrawView::Flag_IncludeLastGroup) != 0);
}

void SnapshotPass::DrawStrokes(agl::DrawHolder& holder, const RmViewRecord& view, const Entry& entry, agl::DynamicTexture& color) {
    Snapshot& snapshot = *entry.pSnapshot;
    const u32 width = color.GetWidth();
    const u32 height = color.GetHeight();
    const f32 size = CalcSize(view, entry.index + FirstCamera, snapshot);
    const bool hasBackground = (snapshot.flags & Snapshot::Flag_BackgroundStrokes) != 0;
    agl::DynamicTexture* pBlurred = nullptr;
    if (hasBackground) {
        pBlurred = &Allocate(holder, "AlphaDiffTexture", kFormat_Alpha, width >> kAlphaReduction, height >> kAlphaReduction,
                             TexturePlace::SnapshotAlpha);
        DrawAlphaBlur(holder, snapshot, color, *pBlurred, size);
    }
    agl::DynamicTexture& strokes =
        Allocate(holder, "SnapshotStrokeTexture", kFormat_Color, width, height, TexturePlace::SnapshotStrokes);
    agl::DynamicTexture* pBackground = nullptr;
    if (hasBackground) {
        pBackground = &Allocate(holder, "SnapshotBackgroundStrokeTexture", kFormat_Color, width, height,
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
    agl::record::BindProgram(holder, program);
    const u32 width = color.GetWidth() >> kAlphaReduction;
    const u32 height = color.GetHeight() >> kAlphaReduction;
    TextureTarget target(output, width, height);
    target.SetViewport(holder);

    // a Gauss blur's weights, by the squares of the distances 0, 1, 2, 4, 5 (the game uses an expf of its own)
    const f32 deviation = snapshot.blurWidth.Get(size);
    const f32 falloff = 0.5f / (deviation * deviation);
    const f32 at1 = std::exp(-falloff);
    const f32 at2 = std::exp(falloff * -2.0f);
    const f32 at4 = std::exp(falloff * -4.0f);
    const f32 at5 = std::exp(falloff * -5.0f);
    const f32 scale = 1.0f / std::fma(at2 + at1 + at4, 4.0f, std::fma(at5, 8.0f, 1.0f));
    const f32 values[8] = {1.0f / static_cast<f32>(width), 1.0f / static_cast<f32>(height), scale, at1 * scale, at2 * scale,
                           at4 * scale, at5 * scale};
    BindValues(holder, program, values, sizeof values);
    TextureSource source(color);
    agl::record::BindTexture(holder, program, 0, source.sampler.Get());
    ApplyState(holder, false);
    agl::record::BeginTargets(holder, target.buffer.buffer, 0);
    DrawScreenQuad(holder);
    agl::record::PopTarget(holder);
}

void SnapshotPass::DrawBackground(agl::DrawHolder& holder, Snapshot& snapshot, const agl::DynamicTexture& color,
                                  const agl::DynamicTexture& blurred, const agl::DynamicTexture& output, f32 size) {
    constexpr u32 kStrokeCount = 5000;
    WaitForTexture(holder, blurred, kTargetOrder);
    const agl::ShaderProgram& program = *pBackgroundStrokes;
    agl::record::BindProgram(holder, program);
    TextureTarget target(output, color.GetWidth(), color.GetHeight());
    target.SetViewport(holder);
    const StrokeValues values(snapshot, snapshot.backgroundWidth.Get(size), kStrokeCount);
    BindValues(holder, program, &values, sizeof values);
    TextureSource blurredSource(blurred);
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(snapshot.strokeTexture));
    agl::record::BindTexture(holder, program, 1, blurredSource.sampler.Get());
    ApplyState(holder, true);
    agl::RenderBufferClearValues clear;
    clear.depth = 1.0f;
    agl::record::SetUpTargets(holder, target.buffer.buffer, target.buffer.viewport, kColorAndDepth, kColorAndDepth, clear);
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
        agl::record::BeginTargets(holder, target.buffer.buffer, 0);
        agl::record::ClearTarget(holder, target.buffer.buffer, 0, agl::record::ClearFlag::Color, {kNothing, 1.0f, 0},
                                 target.buffer.viewport);
        agl::record::PopTarget(holder);
    }
    const agl::ShaderProgram& program = *pStrokes;
    agl::record::BindProgram(holder, program);
    TextureTarget target(output, width, height);
    const f32 fullWidth = static_cast<f32>(width);
    const f32 fullHeight = static_cast<f32>(height);
    const f32* pArea = snapshot.strokeArea;
    const f32 x = pArea[0] * fullWidth;
    const f32 y = pArea[1] * fullHeight;
    const f32 right = (pArea[2] - pArea[0]) * fullWidth + x;
    const f32 bottom = (pArea[3] - pArea[1]) * fullHeight + y;
    agl::ViewportBounds& bounds = target.buffer.viewport.bounds;
    bounds.x0 = std::min(x, right);
    bounds.y0 = std::min(y, bottom);
    bounds.x1 = std::max(x, right);
    bounds.y1 = std::max(y, bottom);
    target.SetViewport(holder);

    StrokeValues values(snapshot, snapshot.strokeWidth.Get(size), kStrokeCount);
    values.area[0] = pArea[0];
    values.area[1] = 1.0f - pArea[3];
    values.area[2] = pArea[2] - pArea[0];
    values.area[3] = pArea[3] - pArea[1];
    BindValues(holder, program, &values, sizeof values);
    TextureSource source(color);
    agl::record::BindTexture(holder, program, 0, source.sampler.Get());
    ApplyState(holder, false);
    agl::record::BeginTargets(holder, target.buffer.buffer, 0);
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
    agl::record::BindProgram(holder, program);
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
    agl::record::BindTexture(holder, program, 0, source.sampler.Get());
    TextureSource strokeSource(strokes);
    agl::record::BindTexture(holder, program, 1, strokeSource.sampler.Get());
    if (pBackground != nullptr) {
        TextureSource background(*pBackground);
        agl::record::BindTexture(holder, program, 2, background.sampler.Get());
    }
    ApplyState(holder, false);
    agl::record::BeginTargets(holder, target.buffer.buffer, 0);
    DrawScreenQuad(holder);
    agl::record::PopTarget(holder);
}

}  // namespace gsys
