// The local shadows' depth maps, and the draws of those that stay

#include <algorithm>
#include <cstring>
#include <iterator>
#include <mutex>
#include <unordered_map>

#include "agl/agl_LocalTargets.h"
#include "agl/agl_TextureSampling.h"
#include "nn/gfx/gfx_Texture.h"
#include "nn/gfx/gfx_Device.h"
#include "engine/engine_Calls.h"
#include "engine/engine_Deviation.h"
#include "engine/engine_System.h"
#include "gsys/gsys_LocalShadow.h"
#include "gsys/gsys_ModelUnit.h"
#include "gsys/gsys_PassJobs.h"
#include "gsys/gsys_RenderJob.h"
#include "gsys/gsys_JobRecord.h"
#include "gsys/gsys_RenderPassKey.h"
#include "gsys/gsys_ScenePhaseParts.h"
#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_BitUtil.h"
#include "nn/os/os_Atomic.h"

namespace gsys {

namespace {

constexpr u32 kDepthTarget = 0x100;   // (SetUpTargets' targets)

/// A member function of the game's as a pass key's delegate
struct GameMemberCall {
    const void* pVirtuals = nullptr;
    const void* pObject = nullptr;
    const void* pFunction = nullptr;
    u64 adjustment = 0;
};
static_assert(sizeof(GameMemberCall) == sizeof(RenderPassKey::perShapeDraw));

// ---- The models whose shapes went into the maps. The names are guesses
/// A query's flags (CasterQuery::flags, set atomically)
enum class CasterQueryFlag : u32 {
    None = 0,
    Drawn = 1u << 19,
    Updatable = 3u << 20,   // (both bits)
};
NN_UTIL_ENUM_FLAGS(CasterQueryFlag)

/// An item's flags (CasterItem::flags)
enum class CasterItemFlag : u16 {
    None = 0,
    Query = 1u << 0,   // it has a query
};
NN_UTIL_ENUM_FLAGS(CasterItemFlag)

struct CasterQuery {
    u8 reserved00[0x14] = {};
    CasterQueryFlag flags = CasterQueryFlag::None;   // +0x14
};
struct CasterItem {
    u8 reserved00[0x18] = {};
    CasterQuery* pQuery = nullptr;   // +0x18
    u8 reserved20[0x50] = {};
    u32 viewMask = 0;                // +0x70
    u8 reserved74[0x12] = {};
    CasterItemFlag flags = CasterItemFlag::None;   // +0x86
};
static_assert(NN_OFFSETOF(CasterItem, viewMask) == 0x70);
static_assert(NN_OFFSETOF(CasterItem, flags) == 0x86);
struct CasterItems {
    u8 unk00[0x10] = {};
    CasterItem* const* ppItems = nullptr;   // +0x10
    u8 reserved18[0xa] = {};
    u16 count = 0;                          // +0x22
};
static_assert(NN_OFFSETOF(CasterItems, count) == 0x22);
struct CasterUnit {
    struct ParamsHolder {
        u8 unk00[0x18] = {};
        ModelInfo* pParams = nullptr;   // +0x18
    };
    u8 unk00[0x48] = {};
    const CasterItems* pItems = nullptr;             // +0x48
    u8 reserved50[0x28] = {};
    const ParamsHolder* pParamsHolder = nullptr;     // +0x78

    ModelInfo* GetParams() const { return pParamsHolder != nullptr ? pParamsHolder->pParams : nullptr; }
};
static_assert(NN_OFFSETOF(CasterUnit, pItems) == 0x48);
static_assert(NN_OFFSETOF(CasterUnit, pParamsHolder) == 0x78);

/// The shapes' queries get CasterQueryFlag::Drawn. With onlyUpdatable: only of those that have both updatable flags
void MarkDrawn(const CasterUnit& unit, u32 viewSlot, bool onlyUpdatable) {
    const CasterItems* pItems = unit.pItems;
    ModelInfo* pParams = unit.GetParams();
    if (pItems == nullptr) {
        pParams->flags |= ModelShadowFlag::kSkipCasters;
    } else {
        for (u32 i = 0; i < pItems->count; i++) {
            CasterItem& item = *pItems->ppItems[i];
            if (!NN_UTIL_HAS_ANY(item.flags, CasterItemFlag::Query)) continue;
            if ((item.viewMask & (1u << (viewSlot & 31u))) == 0 || item.pQuery == nullptr) continue;
            const bool isUpdatable = NN_UTIL_HAS_ALL(item.pQuery->flags, CasterQueryFlag::Updatable);
            if (onlyUpdatable && !isUpdatable) continue;
            __atomic_fetch_or(reinterpret_cast<u32*>(&item.pQuery->flags), nn::util::ToUnderlying(CasterQueryFlag::Drawn), __ATOMIC_RELAXED);
        }
    }
    nn::os::AtomicRef<ModelInfoCastFlag>(pParams->flags8c)
        .fetch_and(~ModelInfoCastFlag::CastersByModeC, nn::os::MemoryOrder_Relaxed);
}

/// The polygon state of a pass key's job with another offset
void ApplyPolygonOffset(JobContext& ctx, f32 factor, f32 units) {
    ctx.offsetFactor = __builtin_bit_cast(u32, factor);
    ctx.offsetUnits = __builtin_bit_cast(u32, units);
    ctx.offsetClamp = 0;
    NvnCommandBufferObject* pCommands = ctx.job->pCommands;
    nn::gfx::CommandBuffer cmd(pCommands);
    cmd.BindPolygon({static_cast<nn::gfx::Face>(ctx.cullFace), nn::gfx::FrontFace::Ccw, static_cast<nn::gfx::PolygonMode>(ctx.polygonMode),
                     (ctx.polygonOffsetEnables & 1u) != 0 ? nn::gfx::PolygonOffset::All : nn::gfx::PolygonOffset::None});
    cmd.SetPolygonOffsetClamp(factor, units, 0.0f);
}

const ModelInfo& GetParams(const PassShapeDraw& draw) { return *reinterpret_cast<const CasterUnit*>(draw.pItem->pModel)->GetParams(); }

// DEVIATION(local-shadow-size-classes)
// ---- (ours, not the game's) The sizes of the maps' textures. The game sizes a map by its light's distance, anew most
// frames while the light moves. Here a map has one of a few sizes and keeps it for long, so the same texture is used again.

constexpr u32 kMinSize = 16;
constexpr u32 kMaxSize = 4096;
constexpr u32 kSizeClasses[] = {256, 384, 512, 640, 768, 1024, 1280, 1536, 2048, 2432, 3072, kMaxSize};

/// The maps' size classes. A map goes to a smaller class only when it wants at most 90% of the class under its own
class MapSizes {
public:
    u32 Choose(const LocalShadowMap& map, u32 wanted) {
        const u32* pClass = std::lower_bound(std::begin(kSizeClasses), std::end(kSizeClasses), wanted);
        const std::lock_guard lock(m_Mutex);
        u32& current = m_Sizes[&map];
        if (*pClass < current) {
            const u32 below = *(std::lower_bound(std::begin(kSizeClasses), std::end(kSizeClasses), current) - 1);
            if (wanted * 10 > below * 9) return current;
        }
        current = *pClass;
        return current;
    }

private:
    std::mutex m_Mutex;
    std::unordered_map<const LocalShadowMap*, u32> m_Sizes;   // (a map's memory used again: the old map's class at first)
};
MapSizes s_MapSizes;

/// The size of a map's texture for the size the game gives it
u32 GetTextureSize(const LocalShadowMap& map, u32 size) {
    if (size < kMinSize || size > kMaxSize) return size;
    const f32 scaled = static_cast<f32>(size) * engine::LocalShadowScale();
    return s_MapSizes.Choose(map, static_cast<u32>(nn::util::Clamp(scaled, f32(kMinSize), f32(kMaxSize))));
}

}  // namespace

void LocalShadowMap::WriteTextureHandle() {
    if (pTextureHandle == nullptr) return;
    sampler.Refresh();
    *pTextureHandle = nn::gfx::GetTextureHandle(sampler.textureId, sampler.samplerId);
}

void LocalShadowMap::SetMemory(const agl::GPUMemAddress& memory) {
    auto& texture = *reinterpret_cast<agl::TextureData*>(ownTexture);
    texture.format = static_cast<agl::TextureFormat>(format);
    const u16 textureSize = static_cast<u16>(size);
    texture.SetUpShape(agl::DynamicTextureShape::Type_2d, textureSize, textureSize, 1, 1, agl::DynamicTextureShapeFlag::None, 0);
    texture.Place(memory, 0);
    sampler.Show(texture);
    // DEVIATION(local-shadow-target-let-go): the game's target names the map drawn last until the next draw, which costs it nothing
    OUNCE_DEVIATION(local-shadow-target-let-go);
    auto& target = *reinterpret_cast<agl::RenderTargetDepth*>(targetData);
    if (target.texture.textureId != agl::TextureData::NoTexture) target.texture.Unregister();
    state = (state & ~(LocalShadowMapState::Dynamic | LocalShadowMapState::Pending)) | LocalShadowMapState::Pending;
}

void LocalShadowMap::Begin(agl::DrawHolder& holder, bool isCleared) {
    const agl::record::ShownTexture* pShown = reinterpret_cast<const agl::record::ShownTexture*>(ownTexture);
    if (NN_UTIL_HAS_ANY(state, LocalShadowMapState::Dynamic)) {
        agl::DynamicTextureDesc desc;
        desc.pName = "local_shadow_depth";
        desc.format = static_cast<agl::TextureFormat>(format);
        desc.width = desc.height = GetTextureSize(*this, static_cast<u32>(size));
        desc.flags = agl::DynamicTextureDescFlag::Unk2;
        agl::DynamicTexture& texture = agl::record::AllocateTexture(holder, desc, engine::TexturePlace::LocalShadowDepth);
        pDynamicTexture = &texture;
        pShown = &agl::record::GetShown(texture);
        sampler.Show(*pShown);
    }
    auto& target = *reinterpret_cast<agl::RenderTargetDepth*>(targetData);
    agl::record::SetTargetTexture(target, *pShown);
    auto& buffer = *reinterpret_cast<agl::RenderBuffer*>(bufferData);
    buffer.SetRenderTargetDepth(&target);
    const agl::record::Size targetSize = agl::record::GetSize(target);
    buffer.SetVirtualSize(targetSize.width, targetSize.height);
    buffer.SetPhysicalArea(0.0f, 0.0f, targetSize.width, targetSize.height);
    const agl::Viewport viewport = agl::record::MakeViewport(targetSize.width, targetSize.height);
    agl::record::SetViewport(viewport, holder, buffer);
    agl::RenderBufferClearValues values;
    for (auto& color : values.colors) color[3] = 1.0f;
    values.depth = 1.0f;
    agl::record::SetUpTargets(buffer, holder, viewport, kDepthTarget, isCleared ? kDepthTarget : 0u, values);
}

void LocalShadowMap::End(agl::DrawHolder& holder) {
    agl::record::PopTarget(holder);
    state = state & ~LocalShadowMapState::Pending;
    if (pTextureHandle == nullptr) return;
    agl::TextureSamplerData& shown = sampler;
    shown.Refresh();
    *pTextureHandle = shown.GetHandle();
}

namespace {

/// The key of the casters' pass
PassCallKey MakeCastersKey(const char* pName, LocalShadowManager& shadows, RenderQueue& queue, u32 viewSlot, u32 instanceMask, const void* pBias) {
    constexpr u32 kPassByte = 8;
    PassCallKey call = scene::MakeKey(pName, queue, 0xffffffffu, kPassByte, 0, PassWord::PassGroupUnk4, viewSlot);
    call.key.subIndex = viewSlot;
    call.key.instanceMask = instanceMask;
    call.key.unk28 = 0;
    const GameMemberCall delegate = {engine::pMemberShapeDraw, &shadows, pBias, 0};
    std::memcpy(static_cast<void*>(&call.key.perShapeDraw), &delegate, sizeof(delegate));
    return call;
}

}  // namespace

void LocalShadowManager::DrawCasters(agl::DrawHolder& holder, LocalShadowMap& map, const char* pName, bool isCleared) {
    constexpr u32 kStatic = 0x8000;
    map.Begin(holder, isCleared);
    PassCallKey call = MakeCastersKey(pName, *this, *pCasterQueue, 0, kStatic, engine::addresses.pStaticShadowBias);
    DrawPassKey(*pCasterView, holder, call);
    map.End(holder);
}

void LocalShadowManager::DrawLightMap(agl::DrawHolder& holder, const LocalShadowLightSlot& slot) {
    LocalShadowLight& light = *slot.pLight;
    if (KeepsMap(light)) return;
    const nn::util::Float2& bias = GetCasterBias(light);
    const s32 perList = kLocalShadowLightsPerList[lightsPerListIndex];
    const s32 list = slot.lightIndex / perList;
    const LightPassListEntry& entry = pPassList[static_cast<u32>(list) < passListCount ? list : 0];
    const u32 viewSlot = static_cast<u32>(slot.lightIndex - list * perList);
    entry.pView->depthBias[0] = bias.y;
    entry.pView->depthBias[1] = bias.x;
    light.GetMap().Begin(holder, true);
    PassCallKey call = MakeCastersKey("LocalDepthShadow::drawDepth", *this, *entry.pQueue, viewSlot, 0, engine::addresses.pShadowBias);
    DrawPassKey(*entry.pView, holder, call);
    light.GetMap().End(holder);
}

void LocalShadowManager::MarkCastersDrawn(u32 viewSlot, bool onlyUpdatable) {
    for (s32 i = 0; i < casterModelCount; i++) MarkDrawn(*reinterpret_cast<const CasterUnit*>(ppCasterModels[i]), viewSlot, onlyUpdatable);
}

void LocalShadowManager::DrawUpdatableMaps(agl::DrawHolder& holder, u32 viewSlot) {
    if (!NN_UTIL_HAS_ANY(flags, LocalManagerFlag::kPostPass) || modeC != 1 || (modeD & 1) != 0) return;
    if (pCasterQueue->recordCount <= 0) return;
    constexpr const char* kName = "LocalDepthShadow::drawUpdatableStaticDepth";
    DrawCasters(holder, depthMap, kName, false);
    DrawCasters(holder, smallDepthMap, kName, false);
    MarkCastersDrawn(viewSlot, true);
}

void LocalShadowManager::DrawStaticMaps(agl::DrawHolder& holder, u32 viewSlot) {
    constexpr LocalManagerFlag kNeeded = LocalManagerFlag::kPostPass | LocalManagerFlag::kCasterCameraSet;
    if ((flags & kNeeded) != kNeeded) return;
    WritePassSystemTextureTable(pCasterView, 0);
    constexpr const char* kName = "LocalDepthShadow::drawStaticDepth";
    DrawCasters(holder, depthMap, kName, true);
    DrawCasters(holder, smallDepthMap, kName, true);
    flags = (flags & ~LocalManagerFlag::kCasterCameraSet) | LocalManagerFlag::kOff;
    MarkCastersDrawn(viewSlot, false);
}

void ShadowBiasCall::Invoke(const PassShapeDraw& draw) const { pShadows->DrawBiasPerShape(draw); }

void LocalShadowManager::DrawBiasPerShape(const PassShapeDraw& draw) {
    if (draw.phase != PassShapeDraw::Phase::BeforeItem) return;
    const ModelInfo& params = GetParams(draw);
    const u32 material = draw.pItem->materialIndex;
    const ModelInfoRecord& entry = params.pRecords[material < params.recordCount ? material : 0u];
    JobContext& ctx = *draw.pContext;
    const bool hasOther = (entry.flags & ModelInfoRecord::OtherShadowBias) != 0;
    constexpr u32 kBiasMode = 1;   // (the casters' view's depthBias)
    if (hasOther) {
        ApplyPolygonOffset(ctx, otherBias.x, otherBias.y);
    } else {
        f32 units = 0.0f;
        f32 factor = 0.0f;
        ctx.pPass->GetPolygonOffset(kBiasMode, units, factor);
        ApplyPolygonOffset(ctx, factor, units);
    }
}

void LocalShadowManager::DrawStaticBiasPerShape(const PassShapeDraw& draw) {
    if (draw.phase != PassShapeDraw::Phase::BeforeItem) return;
    const bool isThin = (GetParams(draw).flags & ModelShadowFlag::kOtherStaticBias) != 0;
    const LocalManagerFlag overwriteFlag =
        isThin ? LocalManagerFlag::kOverwriteTerrainPolygonOffset : LocalManagerFlag::kOverwritePolygonOffset;
    const bool isSet = NN_UTIL_HAS_ANY(flags, overwriteFlag);
    const nn::util::Float4& bias = isSet ? overwritePolygonOffset : staticBias;
    if (isThin) ApplyPolygonOffset(*draw.pContext, bias.z, bias.w);
    else ApplyPolygonOffset(*draw.pContext, bias.x, bias.y);
}

}  // namespace gsys
