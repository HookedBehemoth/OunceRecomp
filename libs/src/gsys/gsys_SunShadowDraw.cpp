// What the sun shadow's pass does with the game's textures and command buffers: the cascades' depth array, the targets,
// the scissor, the end of a view.
#include "agl/agl_DrawRecord.h"
#include "agl/agl_DynamicTextureAllocator.h"
#include "agl/agl_RecordTexture.h"
#include "agl/agl_TextureSampling.h"
#include "engine/engine_Calls.h"
#include "gsys/gsys_Env.h"
#include "gsys/gsys_RenderPipeline.h"
#include "gsys/gsys_SunShadow.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

constexpr usize kTargetInitializeSlot = 0x10 / 8;   // of a render target
constexpr usize kRenderBufferBeginSlot = 0x20 / 8;
constexpr usize kEntryKindSlot = 0xd8 / 8;
constexpr usize kInvokeSlot = 0;

constexpr u32 kFormatStencil = 0x5a;
constexpr u32 kFormatPlain = 0x5c;
constexpr u8 Flag_Reduced = 1u << 3;   // of SunShadowTarget::flags750
constexpr usize kReducedOffset = 0x758;   // of the reduced copy, in the target

const engine::Calls& Game() { return engine::GetCalls(); }

agl::DrawHolder& Draw(agl::JobHolder* pHolder) { return *reinterpret_cast<agl::DrawHolder*>(pHolder); }

agl::RenderBuffer& Buffer(void* pPassTarget) { return *static_cast<agl::RenderBuffer*>(pPassTarget); }

agl::Viewport MakeViewport(const ShadowViewport& from) {
    agl::Viewport viewport;
    viewport.vtable = reinterpret_cast<u64>(engine::GetAddresses().pViewportVtable);
    viewport.bounds = {from.minX, from.minY, from.maxX, from.maxY, from.rotation, from.minZ, from.maxZ};
    return viewport;
}

void FreeTexture(void* pTexture) {
    if (pTexture == nullptr) return;
    Game().dta_free(*static_cast<void**>(engine::GetAddresses().pDynamicTextures), pTexture);
}

void* GetReduced(SunShadowTarget& target) { return reinterpret_cast<u8*>(&target) + kReducedOffset; }

/// What the target holds besides the cascades' own depth array
void ReleaseBlocks(SunShadowTarget& target) {
    FreeTexture(target.pDepthBlock);
    target.pDepthBlock = nullptr;
    FreeTexture(target.pBlock4E0);
    target.pBlock4E0 = nullptr;
}

/// A depth target (agl's): its texture's view, as a sampler begins, and what is out of date
struct DepthTarget {
    static constexpr u32 Dirty_Level = 1u << 0;
    static constexpr u32 Dirty_Layer = 1u << 1;
    static constexpr u32 Dirty_Texture = 1u << 2;

    void* pVtable = nullptr;
    u8 view[0xd0] = {};   // +0x008
    u32 dirty = 0;        // +0x0d8
    u16 layer = 0;        // +0x0dc
    u8 level = 0;         // +0x0de
};
static_assert(NN_OFFSETOF(DepthTarget, dirty) == 0xd8);
static_assert(NN_OFFSETOF(DepthTarget, level) == 0xde);

void SetTexture(DepthTarget& target, const ShadowViewSource& source) {
    reinterpret_cast<ShadowTextureSampler*>(target.view)->ApplyView(source);
    target.dirty |= DepthTarget::Dirty_Texture;
    if (target.layer != 0) {
        target.dirty |= DepthTarget::Dirty_Layer;
        target.layer = 0;
    }
    if (target.level != 0) {
        target.dirty |= DepthTarget::Dirty_Level;
        target.level = 0;
    }
    Game().depth_target_changed(engine::GetVirtual(&target, kTargetInitializeSlot), &target);
}

}  // namespace

void SetShadowViewport(const ShadowViewport& viewport, agl::JobHolder* pHolder, void* pPassTarget) {
    agl::record::SetViewport(Draw(pHolder), MakeViewport(viewport), Buffer(pPassTarget));
}

void SetShadowScissor(const ShadowViewport& scissor, agl::JobHolder* pHolder, void* pPassTarget) {
    agl::record::SetScissor(Draw(pHolder), MakeViewport(scissor), Buffer(pPassTarget));
}

void SetupShadowRenderTarget(void* pPassTarget, agl::JobHolder* pHolder, const ShadowViewport& viewport, u32 targetFlags,
                             u32 clearFlags, const f32 clearValues[33]) {
    agl::Viewport view = MakeViewport(viewport);
    agl::RenderBufferClearValues values;
    const f32* pValue = clearValues;
    for (auto& color : values.colors) {
        for (f32& channel : color) channel = *pValue++;
    }
    values.depth = *pValue;
    agl::record::SetUpTargets(Draw(pHolder), Buffer(pPassTarget), view, targetFlags, clearFlags, values);
}

void FreeShadowBlock(void* pBlock) { FreeTexture(pBlock); }

u32 GetGraphicsSystemFlags() { return agl::GetRenderManager().barrierFlags; }

void PopShadowRenderTarget(agl::RenderTarget* pTarget, agl::JobHolder* pHolder) {
    Game().render_buffer_begin(engine::GetVirtual(pTarget, kRenderBufferBeginSlot), pTarget, pHolder);
}

void ShadowBarrier(agl::JobHolder* pHolder, u32 bits) {
    nvn::GetProcs().CommandBufferBarrier(Draw(pHolder).pCommands, bits);
}

s32 SunShadowTarget::GetNeededLayerCount() {
    const auto& shape = reinterpret_cast<const agl::DynamicTexture*>(depthArrayQuery)->shape;
    switch (shape.type) {
    case agl::DynamicTextureShape::Type_2dArray:
    case agl::DynamicTextureShape::Type_2dMultisampleArray:
    case agl::DynamicTextureShape::Type_Cube:
    case agl::DynamicTextureShape::Type_CubeArray:
        return shape.depth;
    }
    return 1;
}

void SunShadowTarget::Release() {
    FreeTexture(const_cast<ShadowDepthArray*>(pDepthArray));
    pDepthArray = nullptr;
    FreeTexture(pVsmTarget);
    pVsmTarget = nullptr;
    if ((flags750 & Flag_Reduced) != 0) Game().shadow_reduced_release(GetReduced(*this));
}

void AllocateSunShadowTarget(SunShadowTarget* pTarget, const void* pHolder, s32 cascadeCount, u32 allocArg) {
    SunShadowTarget& target = *pTarget;
    Game().sun_shadow_sizes_follow();
    target.layerCount = static_cast<u8>(cascadeCount);
    u32 layers = static_cast<u32>(cascadeCount);
    u32 levels = allocArg;
    if (target.layersPerSlice != 0 && (target.flags750 & ShadowTargetFlag::SliceByLayers) != 0) {
        layers = target.layersPerSlice;
        levels = 2;
    }
    agl::DynamicTextureDesc desc;
    desc.pName = "shadow_map_depth";
    desc.format = target.keyVariant == 0 ? kFormatPlain : kFormatStencil;
    desc.type = layers != 1 || target.viewDescriptorSync != 0 ? agl::DynamicTextureShape::Type_2dArray
                                                              : agl::DynamicTextureShape::Type_2d;
    desc.width = static_cast<u32>(target.mapWidth);
    desc.height = static_cast<u32>(target.mapHeight);
    desc.depth = layers;
    desc.mipLevels = levels;

    const bool isTransient = (target.viewOverride & 1) == 0;
    FreeTexture(const_cast<ShadowDepthArray*>(target.pDepthArray));
    target.pDepthArray = nullptr;
    auto& holder = *static_cast<agl::DrawHolder*>(const_cast<void*>(pHolder));
    agl::DynamicTexture* pTexture = &agl::record::AllocateTexture(holder, desc, engine::TexturePlace::SunShadow, isTransient);
    target.pDepthArray = reinterpret_cast<const ShadowDepthArray*>(pTexture);
    target.flags750 = static_cast<u8>((target.flags750 & ~ShadowTargetFlag::Dirty) | target.viewOverride);

    const auto& source = reinterpret_cast<const ShadowViewSource&>(*pTexture);
    SetTexture(reinterpret_cast<DepthTarget&>(target.reserved5E0), source);
    target.depthView.ApplyTextureData(source);
    if ((target.flags750 & Flag_Reduced) != 0) {
        Game().shadow_reduced_allocate(GetReduced(target), const_cast<void*>(pHolder), pTexture, 1);
    }
}

void ShadowCascadeCallback::Invoke(ShadowCascadeArg* pArg) const {
    Game().delegate_invoke(engine::GetVirtual(this, kInvokeSlot), this, pArg);
}

s32 ShadowEntryObject::GetKind() const {
    return static_cast<s32>(Game().shadow_entry_kind(engine::GetVirtual(this, kEntryKindSlot), this));
}

s32 ShadowEntryObject::GetBoundKind() { return **static_cast<const s16* const*>(engine::GetAddresses().pShadowEntryKind); }

void WritePassSystemTextureTable(RmViewRecord* pView, u32 mode) { reinterpret_cast<agl::SystemTextureTable*>(pView)->Write(mode); }

namespace {

constexpr usize kDebugProjectionOffset = 0x1a8;   // in the view's camera
constexpr usize kDebugRecordFlagOffset = 0x78;    // in a cascade's record
constexpr usize kDebugRecordMatrixOffset = 0x2a8;

/// The cascades the debug display is asked to show
void DrawDebug(SunShadow& shadow, agl::JobHolder* pHolder, const RmViewRecord& view) {
    const u32 shown = shadow.debugCascades;
    if (shown == 0 || shadow.cascadeCount <= 0) return;
    const auto* pCamera = reinterpret_cast<const u8*>(view.pCameras);
    const u8* pProjection = pCamera + kDebugProjectionOffset;
    for (u32 k = 0; k != static_cast<u32>(shadow.cascadeCount); k++) {
        ShadowCascadeRecord& record = shadow.pRecords[k < shadow.recordCount ? k : 0u];
        u8* pRecord = reinterpret_cast<u8*>(&record);
        const u32 bits = shadow.debugCascades;
        pRecord[kDebugRecordFlagOffset] = static_cast<u8>((bits >> (k & 31)) & 1u);
        if (((bits >> (k & 31)) & 1u) != 0) {
            Game().shadow_cascade_debug_draw(pRecord, pHolder, &shadow.fitState, pCamera, pProjection);
        }
        if (((shadow.debugCascades >> ((k + shadow.recordCount) & 31)) & 1u) != 0) {
            Game().shadow_target_debug_draw(&shadow.target, pHolder, k, pRecord + kDebugRecordMatrixOffset, pCamera,
                                            pProjection);
        }
    }
}

/// The frame's textures of a shadow given back
void EndFrame(SunShadowTarget& target) {
    target.Release();
    ReleaseBlocks(target);
}

}  // namespace

bool SunShadowModule::IsPassTranslated(const RmViewRecord& view) const {
    constexpr u32 FinishMode_VarianceShadowMap = 1;
    for (u32 i = 0; i < shadowCount; i++) {
        if (pShadows[i].target.finishMode == FinishMode_VarianceShadowMap) return false;
    }
    for (u32 i = 0; i < shadowEntryCount; i++) {
        const ShadowEntry& entry = pShadowEntries[i];
        if (entry.pObject == nullptr) continue;
        if (entry.pShadows[view.viewSlot < entry.shadowCount ? view.viewSlot : 0u].target.finishMode == FinishMode_VarianceShadowMap) return false;
    }
    return true;
}

void SunShadowModule::EndView(agl::JobHolder* pHolder, const RmViewRecord& view, bool releasesAll) {
    const u32 slot = view.viewSlot;
    const bool isOn = pParam->createDepthShadow == 1 && pParam->enableSunShadow == 1 && (pParam->disableFlags & 1) == 0;
    if (isOn && ((viewEnable >> (slot & 31)) & 1u) != 0) {
        SunShadow& shadow = pShadows[slot < shadowCount ? slot : 0u];
        DrawDebug(shadow, pHolder, view);
        if (releasesAll) {
            EndFrame(shadow.target);
        } else {
            Game().pass_shadow_reduce_depth(&shadow.target, pHolder);
            shadow.target.Release();
        }
    }
    const s32 entryCount = static_cast<s32>(shadowEntryCount);
    for (s32 i = 0; i < entryCount; i++) {
        const ShadowEntry& entry = pShadowEntries[i];
        if (entry.pObject == nullptr || static_cast<s32>(entry.pObject->viewMask & (1u << (slot & 31))) <= 0) continue;
        SunShadow& shadow = entry.pShadows[slot < entry.shadowCount ? slot : 0u];
        DrawDebug(shadow, pHolder, view);
        EndFrame(shadow.target);
    }
}

}  // namespace gsys
