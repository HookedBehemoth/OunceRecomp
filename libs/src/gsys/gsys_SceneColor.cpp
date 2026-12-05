#include "gsys/gsys_SceneColor.h"

#include "agl/agl_DrawRecord.h"
#include "agl/agl_RecordTexture.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "nn/gfx/gfx_CommandBuffer.h"

namespace gsys {

namespace {

constexpr u32 kTargetBarrier = 0x12;
constexpr u32 kL2Cache = 0x100;

/// The half color's kinds: from the view's own rectangle, from its own buffer's
constexpr u32 kKind_View = 0;
constexpr u32 kKindCount = 2;

agl::RenderTarget& GetTarget(u8 (&storage)[0x108]) { return reinterpret_cast<agl::RenderTarget&>(storage); }

void WaitForTargets(agl::DrawHolder& holder) {
    const bool takesL2 = (agl::GetRenderManager().barrierFlags & agl::RenderManager::BarrierFlag_L2Cache) != 0;
    nn::gfx::CommandBuffer(holder.pCommands).Barrier(takesL2 ? kTargetBarrier | kL2Cache : kTargetBarrier);
}

template <typename T>
T& GetObject(const void* pAddress) { return **static_cast<T* const*>(pAddress); }

/// The graphics programs of the whole system (their first part)
struct SystemPrograms {
    struct List {
        u8 reserved000[0x8a8] = {};
        const agl::ShaderProgramVariations* pReduce = nullptr;   // +0x8a8
    };
    static_assert(NN_OFFSETOF(List, pReduce) == 0x8a8);

    u8 reserved00[0x40] = {};
    const List* pList = nullptr;   // +0x40
};
static_assert(NN_OFFSETOF(SystemPrograms, pList) == 0x40);

const agl::ShaderProgram& GetReduceProgram() {
    constexpr u32 kVariation = 3;
    const auto& variations = *GetObject<SystemPrograms>(engine::GetAddresses().pSystemPrograms).pList->pReduce;
    return *variations.GetVariation(variations.GetOptionStride(0) * kVariation);
}

const agl::RenderBuffer& GetViewBuffer(const RenderPassConfigEntry& entry) {
    return reinterpret_cast<const agl::RenderBuffer&>(entry.targetViewport);
}

agl::RenderBuffer& GetHalfBuffer(RenderPassConfigEntry& entry) { return reinterpret_cast<agl::RenderBuffer&>(entry.halfColorBuffer); }

struct Size {
    u32 width = 0;
    u32 height = 0;
};

Size GetSize(const agl::RenderBuffer& buffer) {
    const f32* pArea = buffer.GetPhysicalArea();
    return {static_cast<u32>(pArea[2] - pArea[0]), static_cast<u32>(pArea[3] - pArea[1])};
}

void PrepareHalfColor(const RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry, Size size) {
    const agl::record::ShownTexture& shown = agl::record::GetShown(entry.halfColor);
    if (entry.pHalfColorTexture != nullptr && shown.GetWidth() == size.width && shown.GetHeight() == size.height) return;
    agl::DynamicTextureDesc desc;
    desc.pName = "gsys::RenderBuffer::Color(half)";
    desc.format = config.halfColorFormat;
    desc.width = size.width;
    desc.height = size.height;
    agl::record::FreeTexture(entry.pHalfColorTexture);
    const agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::HalfColor);
    entry.pHalfColorTexture = const_cast<agl::DynamicTexture*>(&texture);
    agl::record::SetTargetTexture(GetTarget(entry.halfColorTarget), agl::record::GetShown(texture));
    agl::record::SetSamplerTexture(entry.halfColor, agl::record::GetShown(texture));
}

void DrawReduced(const RenderPassConfig& config, agl::DrawHolder& holder, RenderPassConfigEntry& entry) {
    constexpr u32 kFlag_NoDraw = 1u << 10;
    constexpr u32 kColor0Channels = 0xf;
    constexpr u32 kBeginFlags = 1;
    agl::DrawState state;
    agl::record::Initialize(state);
    state.depthTest = 0;
    state.depthWrite = 0;
    state.flags = 0;
    state.colorMask = kColor0Channels;
    agl::record::Apply(holder, state);
    if (agl::record::GetShown(entry.blurTextureA).memory.pPool != nullptr) WaitForTargets(holder);

    agl::RenderBuffer& buffer = GetHalfBuffer(entry);
    agl::record::SetViewport(holder, entry.viewportB, buffer);
    agl::record::BeginTargets(holder, buffer, kBeginFlags);
    const agl::ShaderProgram& program = GetReduceProgram();
    agl::record::BindProgram(holder, program);
    agl::record::ResolveProgram(program.state.lock, program);
    agl::record::BindBlock(holder, entry.halfColorBlock, program.pUniformLocations[0].location, 0);
    agl::record::BindTexture(holder, program, 0, reinterpret_cast<agl::TextureSampler&>(entry.blurTextureA));
    const auto& quadArrays = GetObject<agl::PrimitiveShapeVertexArrays>(engine::GetAddresses().pPrimitiveVertexArrays).screenQuad;
    agl::record::BindVertexStates(holder, quadArrays);
    agl::record::BindVertexBuffers(holder, quadArrays);
    if ((config.flags & kFlag_NoDraw) == 0) {
        const auto& meshes = GetObject<agl::PrimitiveShapeMeshes>(engine::GetAddresses().pPrimitiveMeshes);
        const auto& quad = reinterpret_cast<const agl::IndexStream&>(meshes.screenQuad);
        agl::record::DrawIndices(holder, quad, quad.primitive, 1);
    }
    agl::record::PopTarget(holder);
}

}  // namespace

void BeginAntiAliasingColor(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot) {
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    agl::RenderTarget& target = GetTarget(entry.colorTarget);
    const agl::record::ShownTexture& shown = agl::record::GetShown(target);
    agl::DynamicTextureDesc desc;
    desc.pName = "gsys::RenderBuffer::color(AA)";
    desc.format = reinterpret_cast<const RenderChannelObject&>(entry.preToneColorTarget).keyByte;
    desc.width = shown.GetWidth();
    desc.height = shown.GetHeight();
    agl::record::FreeTexture(entry.pAntiAliasingTexture);
    const agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::AntiAliasingColor);
    entry.pAntiAliasingTexture = const_cast<agl::DynamicTexture*>(&texture);
    agl::record::SetTargetTexture(target, agl::record::GetShown(texture));
}

void EndAntiAliasingColor(RenderPassConfig& config, u32 viewSlot) {
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    if (entry.pAntiAliasingTexture == nullptr) return;
    agl::record::SetSamplerTexture(entry.blurTextureA, agl::record::GetShown(GetTarget(entry.colorTarget)));
    if ((entry.flags & RenderPassConfigEntry::Flag_ToneMappedTarget) == 0) return;
    agl::record::FreeTexture(entry.pColorTexture);
    entry.pColorTexture = entry.pAntiAliasingTexture;
    entry.pAntiAliasingTexture = nullptr;
}

void DrawHalfColor(RenderPassConfig& config, agl::DrawHolder& holder, u32 viewSlot, u32 kind) {
    if (kind >= kKindCount) return;
    RenderPassConfigEntry& entry = config.GetEntry(viewSlot);
    agl::RenderBuffer& buffer = GetHalfBuffer(entry);
    PrepareHalfColor(config, holder, entry, GetSize(kind == kKind_View ? GetViewBuffer(entry) : buffer));

    const f32 size[2] = {buffer.GetVirtualWidth(), buffer.GetVirtualHeight()};
    const f32* pArea = buffer.GetPhysicalArea();
    const f32 area[4] = {pArea[0], pArea[1], pArea[2], pArea[3]};
    const agl::ViewportBounds bounds = entry.viewportB.bounds;
    if (kind == kKind_View) {
        const agl::RenderBuffer& view = GetViewBuffer(entry);
        const f32* pView = view.GetPhysicalArea();
        buffer.SetPhysicalArea(pView[0], pView[1], pView[2], pView[3]);
        buffer.SetVirtualSize(view.GetVirtualWidth(), view.GetVirtualHeight());
        entry.viewportB.bounds = entry.viewport.bounds;
    }
    entry.pHalfColorDepthTarget = nullptr;
    DrawReduced(config, holder, entry);
    if (kind == kKind_View) {
        buffer.SetPhysicalArea(area[0], area[1], area[2], area[3]);
        buffer.SetVirtualSize(size[0], size[1]);
        entry.viewportB.bounds = bounds;
    }
    const agl::record::ShownTexture& drawn = agl::record::GetShown(GetTarget(entry.halfColorTarget));
    if (drawn.memory.pPool != nullptr) WaitForTargets(holder);
}

}  // namespace gsys
