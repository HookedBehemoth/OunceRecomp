#include "gsys/gsys_SnapshotModels.h"

#include "agl/agl_LocalTargets.h"
#include "agl/agl_RecordSampler.h"
#include "agl/agl_TextureDraw.h"
#include "gsys/gsys_ScenePhaseParts.h"

namespace gsys {

using namespace scene;
using engine::TexturePlace;

namespace {

constexpr u32 kFormat_Color = 0x1e;
constexpr u32 kFormat_Depth = 0x5c;
constexpr u32 kColorAndDepth = 0x101;

template <typename Target>
Target& AsTarget(u8* pTarget) { return reinterpret_cast<Target&>(*pTarget); }

agl::DynamicTexture& Allocate(agl::DrawHolder& holder, const char* pName, u32 format, u32 width, u32 height, TexturePlace place) {
    agl::DynamicTextureDesc desc;
    desc.pName = pName;
    desc.format = format;
    desc.width = width;
    desc.height = height;
    return agl::record::AllocateTexture(holder, desc, place);
}

void Free(const agl::DynamicTexture& texture) {
    void* pTexture = const_cast<agl::DynamicTexture*>(&texture);
    agl::record::FreeTexture(pTexture);
}

void SetSize(agl::RenderBuffer& buffer, u32 width, u32 height) {
    const f32 w = static_cast<f32>(width);
    const f32 h = static_cast<f32>(height);
    buffer.SetVirtualSize(w, h);
    buffer.SetPhysicalArea(0.0f, 0.0f, w, h);
}

agl::Viewport MakeViewport(const agl::RenderBuffer& buffer) {
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable) + agl::kVirtualTableHeader;
    viewport.bounds = agl::CalcViewportBounds(buffer.GetVirtualWidth(), buffer.GetVirtualHeight(),
                                              *static_cast<const s32*>(engine::GetAddresses().pViewportMode));
    return viewport;
}

/// Wait until what was drawn into the texture can be read
void WaitForTexture(agl::DrawHolder& holder, const agl::RegisteredTextureData& texture) {
    constexpr u32 kTargetWrites = 2;
    agl::record::Barrier(holder, reinterpret_cast<const agl::record::BarrierTarget&>(texture.memory), {kTargetWrites});
}

void SetPlainState(agl::DrawHolder& holder, agl::DrawState& state) {
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags &= ~1u;
    agl::record::Apply(holder, state);
}

agl::TextureSamplerData& GetData(agl::record::Sampler& sampler) { return reinterpret_cast<agl::TextureSamplerData&>(sampler.Get()); }

agl::record::TextureDraw MakeDraw(agl::record::Sampler& sampler, const agl::Viewport& viewport) {
    agl::record::TextureDraw draw;
    draw.pSampler = &GetData(sampler);
    draw.pViewport = &viewport;
    draw.pScale = static_cast<const f32*>(engine::GetAddresses().pBlitUnkA);      // 1, 1
    draw.pPosition = static_cast<const f32*>(engine::GetAddresses().pBlitUnkB);   // 0, 0
    return draw;
}

/// agl's program for the spread, among the system's
const agl::ShaderProgram& GetSpreadProgram() {
    struct Programs {
        u8 reserved00[0x40] = {};
        const u8* pList = nullptr;   // +0x40
    };
    constexpr usize kProgram = 0xa10;
    return *reinterpret_cast<const agl::ShaderProgram*>(GetObject<Programs>(engine::GetAddresses().pSystemPrograms).pList + kProgram);
}

}  // namespace

void SnapshotModels::Spread::Draw(agl::DrawHolder& holder, const agl::DynamicTexture& to, const agl::DynamicTexture& from) {
    constexpr u32 kPlaceCount = 9;
    sampler.Show(to);
    const u32 width = to.GetWidth();
    const u32 height = to.GetHeight();
    auto& color = AsTarget<agl::RenderTargetColor>(target);
    agl::record::SetTargetTexture(color, to);
    buffer.SetRenderTargetColor(0, &color);
    SetSize(buffer, width, height);
    agl::DrawState state;
    SetPlainState(holder, state);
    const agl::Viewport viewport = MakeViewport(buffer);
    agl::record::BeginTargets(holder, buffer, 0);
    agl::record::SetViewport(holder, viewport, buffer);

    const agl::ShaderProgram& program = GetSpreadProgram();
    agl::record::BindProgram(holder, program);
    agl::record::Sampler source(false);
    GetData(source).Show(from);
    const f32 x = 1.0f / static_cast<f32>(width);
    const f32 y = 1.0f / static_cast<f32>(height);
    const f32 texel[2] = {x, y};
    // a pixel and the eight around it
    const f32 places[kPlaceCount][2] = {{-x, -y}, {0.0f, -y}, {x, -y}, {-x, 0.0f}, {0.0f, 0.0f}, {x, 0.0f}, {-x, y}, {0.0f, y}, {x, y}};
    agl::record::SetConstant(holder, program, 0, texel, sizeof texel);
    agl::record::BindTexture(holder, program, 0, source.Get());
    for (u32 i = 0; i < kPlaceCount; ++i) agl::record::SetConstant(holder, program, i + 1, places[i], sizeof places[i]);
    const auto& arrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays);
    const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
    const auto& rectangle = reinterpret_cast<const agl::IndexStream&>(meshes.sphere);   // (as in DrawTexture)
    agl::record::BindVertexStates(holder, arrays.sphere);
    agl::record::BindVertexBuffers(holder, arrays.sphere);
    agl::record::DrawIndices(holder, rectangle, rectangle.primitive, 1);

    // the picture itself over it: its color, the alpha stays
    constexpr u8 kZero = 1;
    constexpr u8 kOne = 2;
    state.unk02 = 1;
    state.unk66 = 3;
    reinterpret_cast<f32&>(state.unk18) = 1.0f;
    state.blend[0].srcColor = kOne;
    state.blend[0].srcAlpha = kZero;
    state.blend[0].dstColor = kZero;
    state.blend[0].dstAlpha = kOne;
    state.flags |= 1u;
    agl::record::Apply(holder, state);
    agl::record::TextureDraw draw = MakeDraw(source, viewport);
    engine::GetCalls().blit_copy(&holder, &draw);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, agl::record::GetShown(color));
}

void SnapshotModels::DrawModels(agl::DrawHolder& holder, RmViewRecord& view, const agl::DynamicTexture& color,
                                const agl::DynamicTexture& depth) {
    constexpr u32 kItem = 1u << 30;
    constexpr u32 kCamera = 4;
    constexpr s32 kTable = 1;
    constexpr u64 kFlags_AlphaOnly = 0x80;
    const engine::Calls& calls = engine::GetCalls();
    auto& target = AsTarget<agl::RenderTargetColor>(colorTarget);
    auto& targetDepth = AsTarget<agl::RenderTargetDepth>(depthTarget);
    agl::record::SetTargetTexture(target, color);
    agl::record::SetTargetTexture(targetDepth, depth);
    buffer.SetRenderTargetColor(0, &target);
    buffer.SetRenderTargetDepth(&targetDepth);
    SetSize(buffer, color.GetWidth(), color.GetHeight());
    agl::RenderBufferClearValues values;
    for (auto& clear : values.colors) std::memcpy(clear, pRequest->clearColor, sizeof clear);
    values.depth = 1.0f;
    const agl::Viewport viewport = MakeViewport(buffer);
    agl::record::SetUpTargets(holder, buffer, viewport, kColorAndDepth, kColorAndDepth, values);
    agl::record::SetViewport(holder, viewport, buffer);
    reinterpret_cast<agl::SystemTextureTable&>(view).Write(kTable);

    PassCallKey key = MakeKey("Model(SnapShot/Opa+AlphaMask)", *pOpaque, kItem, 0, kTable, 0, kCamera);
    calls.pass_key_draw(&view, &holder, &key);
    key = MakeKey("Model(SnapShot/Xlu)", *pTranslucent, kItem, 0, kTable, 0, kCamera);
    calls.pass_key_draw(&view, &holder, &key);
    key = MakeKey("Model(SnapShot/Opa+AlphaMask/AlphaOnly)", *pOpaque, kItem, 0, kTable, kFlags_AlphaOnly, kCamera);
    calls.pass_key_draw(&view, &holder, &key);
    agl::record::PopTarget(holder);
}

void SnapshotModels::Reduce(agl::DrawHolder& holder, const agl::DynamicTexture& color, const agl::DynamicTexture& target) {
    WaitForTexture(holder, color);
    agl::record::Sampler source(false);
    GetData(source).Show(color);
    auto& reduced = AsTarget<agl::RenderTargetColor>(reducedTarget);
    agl::record::SetTargetTexture(reduced, target);
    reducedBuffer.SetRenderTargetColor(0, &reduced);
    reducedBuffer.SetRenderTargetDepth(nullptr);
    SetSize(reducedBuffer, pRequest->pTarget->GetWidth(), pRequest->pTarget->GetHeight());
    const agl::Viewport viewport = MakeViewport(reducedBuffer);
    agl::record::BeginTargets(holder, reducedBuffer, 1);
    agl::record::SetViewport(holder, viewport, reducedBuffer);
    agl::DrawState state;
    SetPlainState(holder, state);
    agl::record::DrawReducedTexture(holder, MakeDraw(source, viewport), 1, 1.0f);
    agl::record::PopTarget(holder);
    WaitForTexture(holder, target);
}

void SnapshotModels::Draw(agl::DrawHolder& holder, RmViewRecord& view) {
    const engine::Calls& calls = engine::GetCalls();
    if (drawsProbeObjects == 1) calls.probe_objects_draw(probeObjects, &holder, 0, 1);
    if (pRequest == nullptr) return;
    agl::DynamicTexture& target = *pRequest->pTarget;
    const u32 width = target.GetWidth();
    const u32 height = target.GetHeight();
    agl::DynamicTexture& color = Allocate(holder, "SnapshotColor", kFormat_Color, width * 2, height * 2, TexturePlace::PictureColor);
    agl::DynamicTexture& depth = Allocate(holder, "SnapshotDepth", kFormat_Depth, width * 2, height * 2, TexturePlace::PictureDepth);
    agl::DynamicTexture& expanded =
        Allocate(holder, "SnapshotColorExp", kFormat_Color, width * 2, height * 2, TexturePlace::PictureSpread);
    agl::DynamicTexture* pCopied = nullptr;
    if (pRequest->isCopied == 1) pCopied = &Allocate(holder, "copy_temp", kFormat_Color, width, height, TexturePlace::PictureCopy);

    DrawModels(holder, view, color, depth);
    spread.Draw(holder, expanded, color);
    Free(expanded);
    Reduce(holder, color, pCopied != nullptr ? *pCopied : target);
    if (pCopied != nullptr) {
        calls.texture_copy_levels(pCopied, &holder, &target);
        Free(*pCopied);
    }
    Free(color);
    Free(depth);
    pRequest->pShown->SetMemory(target.memory, false);
    if (pRequest->isRepeated == 1) {
        calls.snapshot_request_repeat(pRequest);
    } else {
        calls.snapshot_request_move(doneList, pRequest->listNode);
    }
    pRequest->isDrawn = 1;
    pRequest->isPending = 0;
    pRequest = nullptr;
}

}  // namespace gsys
