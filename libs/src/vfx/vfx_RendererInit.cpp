// A renderer's setup from its resource (Renderer::Init, f_80c32140), its modules, and what the particle renderer takes
// from its resource and its emitter.
#include <algorithm>
#include <iterator>
#include <memory>
#include <string>

#include "nn/vfx/vfx_Channel.h"
#include "nn/vfx/vfx_DrawModule.h"
#include "nn/vfx/vfx_Emission.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_Renderer.h"
#include "nn/vfx/vfx_StatefulModules.h"
#include "nn/vfx/vfx_System.h"
#include "vfx_RendererResources.h"

namespace nn::vfx {
namespace {

// vfx_channel_path_join: "<prefix>/<name>"
std::string JoinChannelPath(std::string_view prefix, std::string_view name) {
    std::string path(prefix);
    path.append("/").append(name);
    return path;
}

// One list of modules: count entries from the allocator, set up (f_81251c80 with a heap). false: no room
bool InitModuleList(ModuleList& list, Allocator& allocator, s32 count, bool isLinear) {
    u8* pIndices = nullptr;
    if (count != 0) {
        pIndices = static_cast<u8*>(allocator.Allocate(static_cast<u64>(count), 1));
        if (pIndices == nullptr) return false;
    }
    list.pIndices = pIndices;
    list.count = count;
    list.capacity = count;
    list.isCountKept = 1;
    list.unk11 = isLinear ? 0 : (allocator.IsFreeNeeded() ? 1 : 0);
    return true;
}

}  // namespace

// ---- DrawModule ----------------------------------------------------------------------------------------------------

std::string_view DrawModule::GetName() const { return m_pResource->GetName(); }

FindResult DrawModule::FindFloat(const f32** ppOut, std::string_view name) {
    return m_pRenderer->FindFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult DrawModule::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return m_pRenderer->FindFloat3(ppOut, JoinChannelPath(GetName(), name));
}
FindResult DrawModule::FindInt(const s32** ppOut, std::string_view name) {
    return m_pRenderer->FindInt(ppOut, JoinChannelPath(GetName(), name));
}
FindResult DrawModule::FindBool(const u8** ppOut, std::string_view name) {
    return m_pRenderer->FindBool(ppOut, JoinChannelPath(GetName(), name));
}

u64 DrawModule::CollectEvents() {
    const bool events[] = {HasStartEvent(),        HasCalcEvent(),         HasPostCalcEvent(),
                           HasList2Event(),        HasGpuWriteEvent(),     HasList4Event(),
                           HasPrepareEvent(),      HasCheckEvent(),        HasCheckCommandEvent(),
                           HasProgramBindEvent(),  HasDrawSetupEvent(),    HasAfterDrawEvent(),
                           HasPrimitiveOverrideEvent(), HasInstanceCountEvent()};
    u64 mask = 0;
    for (u32 i = 0; i < std::size(events); ++i) mask |= u64(events[i]) << (DrawModuleEvent_Start + i);
    m_EventMask = mask;
    return mask;
}

DrawModule* DefaultDrawModuleResource::CreateModule(DrawModuleCreateInfo& info) {
    void* pMemory = info.pContext->GetHostSetHeap()->Allocate(sizeof(DefaultDrawModule), 8);
    if (pMemory == nullptr) return nullptr;
    DefaultDrawModule* pModule = std::construct_at(static_cast<DefaultDrawModule*>(pMemory));
    pModule->Init(this, info);
    return pModule;
}

// ---- Module and ModuleResource -----------------------------------------------------------------------------------

bool Module::Init(ModuleResource& resource, ModuleCreateInfo& info) {
    m_pEmitter = info.pEmitter;
    m_pResource = &resource;
    m_Unk10 = 0;
    m_IsAllocatorGiven = info.pAllocator != nullptr ? 1 : 0;
    m_IsInitialized = OnCreate(resource, info) ? 1 : 0;
    return m_IsInitialized != 0;
}

void Module::Finalize(const ModuleDestroyInfo& info) {
    m_IsInitialized = 0;
    OnFinalize(info);
    m_pEmitter = nullptr;
    m_pResource = nullptr;
    m_Unk10 = 0;
}

std::string_view Module::GetName() const { return m_pResource->GetName(); }

s32 Module::GetPriority() const {
    const u64 word = *reinterpret_cast<const u64*>(m_pResource->GetData() + 0x18);
    return static_cast<s32>(word >> 33 & 0xffffff);
}

FindResult Module::FindFloat(const f32** ppOut, std::string_view name) {
    return m_pEmitter->FindFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult Module::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return m_pEmitter->FindFloat3(ppOut, JoinChannelPath(GetName(), name));
}
FindResult Module::FindInt(const s32** ppOut, std::string_view name) {
    return m_pEmitter->FindInt(ppOut, JoinChannelPath(GetName(), name));
}
FindResult Module::FindBool(const u8** ppOut, std::string_view name) {
    return m_pEmitter->FindBool(ppOut, JoinChannelPath(GetName(), name));
}
void Module::FindFloatChannel(FloatChannelRef* pOut, u64 id) {
    const AttributeChannel* pChannel = nullptr;
    if (m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float) != FindResult::Found) return;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloatRange(pOut->range, *pChannel->pDesc);
}
void Module::FindFloat3Channel(Float3ChannelRef* pOut, u64 id) {
    const AttributeChannel* pChannel = nullptr;
    if (m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float3) != FindResult::Found) return;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloat3Range(pOut->range, *pChannel->pDesc);
}
FindResult Module::FindFloat3Channel(Float3ChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const u64 id = m_pEmitter->CalcChannelId(JoinChannelPath(GetName(), name));
    const FindResult result = m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float3);
    if (result != FindResult::Found) return result;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloat3Range(pOut->range, *pChannel->pDesc);
    return result;
}
void Module::FindIntChannel(IntChannelRef* pOut, u64 id) {
    const AttributeChannel* pChannel = nullptr;
    if (m_pEmitter->FindChannel(&pChannel, id, AttributeType::Int) != FindResult::Found) return;
    pOut->pChannel = reinterpret_cast<const IntChannel*>(&pChannel->value.animation);
    ReadIntRange(pOut->range, *pChannel->pDesc);
}
void Module::FindParticleInt(ParticleAttributeRef* pOut, u64 id) {
    m_pEmitter->FindParticleInt(pOut, id);
}
FindResult Module::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    return m_pEmitter->FindParticleInt(pOut, JoinChannelPath(GetName(), name));
}

FindResult Module::FindWritableFloat(f32** ppOut, std::string_view name) {
    return m_pEmitter->FindWritableFloat(ppOut, JoinChannelPath(GetName(), name));
}

FindResult Module::FindWritableFloat4(nn::util::Float4** ppOut, std::string_view name) {
    return m_pEmitter->FindWritableFloat4(ppOut, JoinChannelPath(GetName(), name));
}

FindResult Module::FindParticleValue(ParticleAttributeRef* pOut, std::string_view name, AttributeType type) {
    return m_pEmitter->FindParticleValue(pOut, JoinChannelPath(GetName(), name), type);
}

bool ModuleResource::Init(const char* pData, ModuleResourceInitInfo& info) {
    m_pData = pData;
    m_pOwner = info.pOwner;
    const bool isInitialized = OnInit(pData, info);
    if (isInitialized) m_IsInitialized = 1;
    return isInitialized;
}

void ModuleResource::Finalize(const ModuleFinalizeInfo& info) {
    m_IsInitialized = 0;
    OnFinalize(info);
}

FindResult ModuleResource::FindFloat(const f32** ppOut, std::string_view name) {
    return m_pOwner->FindFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return m_pOwner->FindFloat3(ppOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindInt(const s32** ppOut, std::string_view name) {
    return m_pOwner->FindInt(ppOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindBool(const u8** ppOut, std::string_view name) {
    return m_pOwner->FindBool(ppOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindWritableFloat(f32** ppOut, std::string_view name) {
    return m_pOwner->FindWritableFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindFloatChannel(FloatChannelRef* pOut, std::string_view name) {
    return m_pOwner->FindFloatChannel(pOut, JoinChannelPath(GetName(), name));
}
FindResult ModuleResource::FindIntChannel(IntChannelRef* pOut, std::string_view name) {
    return m_pOwner->FindIntChannel(pOut, JoinChannelPath(GetName(), name));
}
u64 ModuleResource::CalcChannelId(std::string_view name) const { return m_pOwner->CalcChannelId(JoinChannelPath(GetName(), name)); }

std::string_view ModuleResource::GetName() const { return *reinterpret_cast<const char* const*>(m_pData + 0x20); }

// ---- The resources' values -----------------------------------------------------------------------------------------

// The base resource's finders (f_81255340, f_812557a0, ...): "<its class>/<name>" among its owner's values
FindResult RendererResource::FindFloat(const f32** ppOut, std::string_view name) {
    return GetOwner()->FindFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return GetOwner()->FindFloat3(ppOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindInt(const s32** ppOut, std::string_view name) {
    return GetOwner()->FindInt(ppOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindBool(const u8** ppOut, std::string_view name) {
    return GetOwner()->FindBool(ppOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindWritableFloat(f32** ppOut, std::string_view name) {
    return GetOwner()->FindWritableFloat(ppOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindParticleFloat(ParticleAttributeRef* pOut, std::string_view name) {
    return GetOwner()->FindParticleFloat(pOut, JoinChannelPath(GetName(), name));
}
FindResult RendererResource::FindParticleInt(ParticleAttributeRef* pOut, std::string_view name) {
    return GetOwner()->FindParticleInt(pOut, JoinChannelPath(GetName(), name));
}

namespace {

// f_81290b20 / f_81290c00: a module says so, or a variation has the buffer's slot in a shader
template <typename UsesFn>
bool UsesBuffer(const ShaderResourceBase& resource, UsesFn uses, s32 slotOffset) {
    for (s32 i = 0; i < resource.modules.count; ++i) {
        if ((resource.modules.pItems[i]->*uses)()) return true;
    }
    for (s32 i = 0; i < resource.variations.count; ++i) {
        const auto* pSlots = reinterpret_cast<const s8*>(&resource.variations.pItems[i]) + slotOffset;
        if (static_cast<s8>(pSlots[0] & pSlots[1]) > -1) return true;   // one of the shaders reads it
    }
    return false;
}

}  // namespace

bool ShaderResourceBase::UsesFrameBuffer() const {
    return UsesBuffer(*this, &DrawModuleResource::UsesFrameBuffer, NN_OFFSETOF(VariationRecord, frameBufferSlots));
}
bool ShaderResourceBase::UsesDepthBuffer() const {
    return UsesBuffer(*this, &DrawModuleResource::UsesDepthBuffer, NN_OFFSETOF(VariationRecord, depthBufferSlots));
}

// ---- Renderer ------------------------------------------------------------------------------------------------------

s32 Renderer::GetPriority() const {
    const u64 word = *reinterpret_cast<const u64*>(&GetRendererData(*m_pResource)->reserved18);
    return static_cast<s32>(word >> 33 & 0xffffff);
}

FindResult Renderer::FindFloat(const f32** ppOut, std::string_view name) {
    return m_pEmitter->FindFloat(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
FindResult Renderer::FindFloat2(const nn::util::Float2** ppOut, std::string_view name) {
    return m_pEmitter->FindFloat2(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
FindResult Renderer::FindFloat3(const nn::util::Float3** ppOut, std::string_view name) {
    return m_pEmitter->FindFloat3(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
FindResult Renderer::FindInt(const s32** ppOut, std::string_view name) {
    return m_pEmitter->FindInt(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
FindResult Renderer::FindBool(const u8** ppOut, std::string_view name) {
    return m_pEmitter->FindBool(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
void Renderer::FindParticleFloat3(ParticleAttributeRef* pOut, u64 id) { m_pEmitter->FindParticleFloat3(pOut, id); }
FindResult Renderer::FindFloatChannel(FloatChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const u64 id = m_pEmitter->CalcChannelId(JoinChannelPath(m_pResource->GetName(), name));
    const FindResult result = m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float);
    if (result != FindResult::Found) return result;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloatRange(pOut->range, *pChannel->pDesc);
    return result;
}
FindResult Renderer::FindFloat2Channel(Float2ChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const u64 id = m_pEmitter->CalcChannelId(JoinChannelPath(m_pResource->GetName(), name));
    const FindResult result = m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float2);
    if (result != FindResult::Found) return result;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloat2Range(pOut->range, *pChannel->pDesc);
    return result;
}
FindResult Renderer::FindWritableFloat2(nn::util::Float2** ppOut, std::string_view name) {
    return m_pEmitter->FindWritableFloat2(ppOut, JoinChannelPath(m_pResource->GetName(), name));
}
FindResult Renderer::FindFloat3Channel(Float3ChannelRef* pOut, std::string_view name) {
    const AttributeChannel* pChannel = nullptr;
    const u64 id = m_pEmitter->CalcChannelId(JoinChannelPath(m_pResource->GetName(), name));
    const FindResult result = m_pEmitter->FindChannel(&pChannel, id, AttributeType::Float3);
    if (result != FindResult::Found) return result;
    pOut->pAnimation = &pChannel->value.animation;
    ReadFloat3Range(pOut->range, *pChannel->pDesc);
    return result;
}

// The draw modules are freed without their destructors, as in the engine
void Renderer::Finalize(const ModuleDestroyInfo& info) {
    m_IsInitialized = 0;
    Heap& heap = *info.pContext->GetHostSetHeap();
    if (m_IsModuleArraySetUp == 1) {
        const ModuleDestroyInfo local = info;
        for (s32 i = 0; i < m_ModuleCount; ++i) {
            DrawModule* pModule = m_ppModules[i];
            if (pModule == nullptr) continue;
            if (info.pSystem->HasDrawModuleDestroyCallbacks()) info.pSystem->InvokeDrawModuleDestroy(pModule, local);
            pModule->Finalize(local);
            heap.Free(pModule);
        }
        if (m_IsModuleArraySetUp == 1) {
            DrawModule** ppModules = m_ppModules;
            m_ppModules = nullptr;
            m_ModuleCount = 0;
            m_ModuleCapacity = 0;
            if (ppModules != nullptr) heap.Free(ppModules);
            m_IsModuleArraySetUp = 0;
            m_IsModuleArrayFreeNeeded = 0;
        }
    }
    for (ModuleList& list : m_ModuleLists) {
        if (list.isCountKept != 1) continue;
        u8* pIndices = list.pIndices;
        list.pIndices = nullptr;
        list.count = 0;
        list.capacity = 0;
        if ((m_IsAllocatorGiven & 1) == 0) {
            if (pIndices != nullptr) heap.Free(pIndices);
            list.unk11 = 0;
        }
        list.isCountKept = 0;
    }
    m_ModuleEventMask = 0;
    OnFinalize(info);
    m_pEmitter = nullptr;
    m_pResource = nullptr;
    m_MethodMask = 0;
    m_VariationBits = 0;
    m_FlagBits = 0;
    m_DrawPass = -1;
}

bool Renderer::Init(RendererResource& resource, RendererCreateInfo& info) {
    m_pEmitter = info.pEmitter;
    m_pResource = &resource;
    m_FlagBits = 0;
    m_IsAllocatorGiven = info.pAllocator != nullptr ? 1 : 0;
    Allocator& heap = *info.pContext->GetHostSetHeap();
    if (!OnCreate(resource, info)) return false;

    DrawModuleCreateInfo create;
    create.pContext = info.pContext;
    create.pResource = info.pResource;
    create.pSystem = info.pSystem;
    create.pEmitterSet = info.pEmitterSet;
    create.pEmitter = info.pEmitter;
    create.pRenderer = this;
    create.unk38 = info.unk30;

    const s32 count = resource.GetModuleCount();
    DrawModule** ppModules = nullptr;
    if (count != 0) {
        ppModules = static_cast<DrawModule**>(heap.Allocate(static_cast<u64>(count) * sizeof(DrawModule*), 8));
        if (ppModules == nullptr) return false;
    }
    m_ppModules = ppModules;
    m_ModuleCount = count;
    m_ModuleCapacity = count;
    m_IsModuleArrayFreeNeeded = heap.IsFreeNeeded() ? 1 : 0;
    m_IsModuleArraySetUp = 1;

    // The lists come from the emitter's memory when it gives some, else from the heap
    Allocator& listAllocator = info.pAllocator != nullptr ? static_cast<Allocator&>(*info.pAllocator) : heap;
    for (ModuleList& list : m_ModuleLists) {
        if (!InitModuleList(list, listAllocator, count, info.pAllocator != nullptr)) return false;
    }
    System& system = *info.pSystem;
    for (s32 i = 0; i < count; ++i) {
        DrawModuleResource* pModuleResource = resource.GetModule(i);
        if (pModuleResource == nullptr) return false;
        DrawModule* pModule = pModuleResource->CreateModule(create);
        if (pModule == nullptr) return false;
        m_ppModules[i] = pModule;
        if (system.HasDrawModuleCreateCallbacks() && !system.InvokeDrawModuleCreate(pModule, pModuleResource, create)) {
            return false;
        }
    }

    m_ModuleEventMask = 0;
    for (s32 i = 0; i < m_ModuleCount; ++i) m_ModuleEventMask |= m_ppModules[i]->CollectEvents();
    s32 counts[13] = {};
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        for (u32 list = 0; list < 13; ++list) {
            if (!m_ppModules[i]->HasEvent(DrawModuleEvent(DrawModuleListEvent + list))) continue;
            m_ModuleLists[list].pIndices[counts[list]++] = static_cast<u8>(i);
        }
    }
    for (u32 list = 0; list < 13; ++list) {
        if (m_ModuleLists[list].isCountKept == 1) m_ModuleLists[list].count = counts[list];
    }

    m_UsesFrameBuffer = resource.UsesFrameBuffer() ? 1 : 0;
    m_UsesDepthBuffer = resource.UsesDepthBuffer() ? 1 : 0;
    m_DrawPass = resource.GetDrawPass();
    if (m_DrawPass >= 0) m_MethodMask |= 1ull << (static_cast<u32>(m_DrawPass) & 63u);
    m_VariationBits = 0;
    for (s32 variation = 0; variation < ParticleResource::MaxVariations; ++variation) {
        if (resource.HasVariation(variation)) m_VariationBits |= 1u << variation;
    }
    bool hasModuleGpuWrite = false;
    for (s32 i = 0; i < m_ModuleCount && !hasModuleGpuWrite; ++i) hasModuleGpuWrite = m_ppModules[i]->HasGpuWriteEvent();
    m_HasModuleGpuWrite = hasModuleGpuWrite ? 1 : 0;
    m_IsInitialized = 1;
    return true;
}

// f_812527c0
bool Renderer::StartModules(RendererSecondStartInfo& info) {
    if ((m_ModuleEventMask >> DrawModuleEvent_Start & 1) == 0) return true;
    for (s32 i = 0; i < m_ModuleCount; ++i) {
        if (m_ppModules[i]->HasEvent(DrawModuleEvent_Start) && !m_ppModules[i]->OnStart(info)) return false;
    }
    return true;
}

// f_81252860
void Renderer::CalcModules(f32 step, RendererCalcInfo& info) {
    for (const u8 index : m_ModuleLists[DrawModuleEvent_Calc - DrawModuleListEvent]) m_ppModules[index]->OnCalc(step, info);
}

// f_812528e0
void Renderer::PostCalcModules(f32 step, RendererPostCalcInfo& info) {
    for (const u8 index : m_ModuleLists[DrawModuleEvent_PostCalc - DrawModuleListEvent]) {
        m_ppModules[index]->OnPostCalc(step, info);
    }
}

// f_812529e0
void Renderer::WriteModules(GpuWriteInfo& info) {
    for (const u8 index : m_ModuleLists[DrawModuleEvent_GpuWrite - DrawModuleListEvent]) m_ppModules[index]->OnGpuWrite(info);
}

// ---- ParticleRenderer ----------------------------------------------------------------------------------------------

bool ParticleRenderer::OnCreate(RendererResource& resource, RendererCreateInfo&) {
    m_pPrimitive = static_cast<ParticleResource&>(resource).pPrimitive;   // f_81290720
    return true;
}

// The values it reads: the resource's when it has them, else its emitter's
bool ParticleRenderer::OnStart(RendererStartInfo& info) {
    const ParticleResource& resource = static_cast<const ParticleResource&>(*m_pResource);
    FindParticleFloat3(&m_RotateAttribute, resource.initialRotationId);
    if (resource.pInitialRotation == nullptr) FindFloat3(&m_pParticleRotate, "ParticleRotation/ParticleInitialRotation");
    else m_pParticleRotate = resource.pInitialRotation;
    FindParticleFloat3(&m_ScaleAttribute, resource.scaleId);
    if (resource.pScale == nullptr) FindFloat3(&m_pParticleScale, "ParticleScaleBasic/ParticleScaleBaseValue");
    else m_pParticleScale = resource.pScale;
    if (resource.pScaleRandomness == nullptr) {
        FindFloat3(&m_pParticleScaleRandomPercent, "ParticleScaleBasic/ParticleScaleRandomness");
    } else {
        m_pParticleScaleRandomPercent = resource.pScaleRandomness;
    }
    if (resource.pIsEnabled == nullptr) {
        FindBool(&m_pIsRenderingEnabled, "ParticleRenderingEnabled/IsParticleRenderingEnabled");
    } else {
        m_pIsRenderingEnabled = resource.pIsEnabled;
    }
    if (resource.pRepeatCount == nullptr) {
        FindInt(&m_pRepeatCount, "LoopInRange/RepeatCount");
        m_HasRepeatCount = m_pRepeatCount != nullptr ? 1 : 0;
    } else {
        m_pRepeatCount = resource.pRepeatCount;
        m_HasRepeatCount = 1;
    }
    if (resource.pSortType == nullptr) {
        FindInt(reinterpret_cast<const s32**>(&m_pSortEnabled), "ParticleSortType/ParticleSortType");
    } else {
        m_pSortEnabled = reinterpret_cast<const u32*>(resource.pSortType);
    }
    if (resource.pShapeType == nullptr) {
        FindInt(reinterpret_cast<const s32**>(&m_pMeshReady), "ParticleSettings/ParticleShapeType");
    } else {
        m_pMeshReady = reinterpret_cast<const u32*>(resource.pShapeType);
    }
    Emitter& emitter = *info.pEmitter;
    if (emitter.GetOwner()->pFollowType == nullptr) emitter.FindInt(&m_pFollowType, "ParticleFollowType/ParticleFollowType");
    else m_pFollowType = emitter.GetOwner()->pFollowType;
    return true;
}

}  // namespace nn::vfx
