// The effects' draw methods: the list of the sets to draw, and the walk from a set to its renderers. No module of a renderer
// checks or prepares a draw.
#include <algorithm>
#include <cstdlib>
#include <iterator>

#include "engine/engine_Calls.h"
#include "engine/engine_System.h"
#include "gsys/gsys_VfxCallback.h"
#include "nn/util/util_Math.h"
#include "nn/util/util_Memory.h"
#include "nn/util/util_MinMax.h"
#include "nn/util/util_Sort.h"
#include "nn/vfx/vfx_EmitterCalc.h"
#include "nn/vfx/vfx_EmitterInit.h"
#include "nn/vfx/vfx_EngineHeap.h"
#include "nn/vfx/vfx_Curve.h"
#include "nn/vfx/vfx_GpuHeap.h"
#include "nn/vfx/vfx_ModuleFactory.h"
#include "nn/vfx/vfx_System.h"

#include "vfx_CurlNoiseData.h"

#include "nn/vfx/vfx_ResourceFile.h"
#include "nn/util/util_ContainerOf.h"

namespace nn::vfx {

EmitterSet* EmitterSetHandle::GetEmitterSet() const { return pSet; }

bool EmitterSetHandle::IsAlive() const {
    return pSet != nullptr && pSet->GetNumber() == number && pSet->IsAlive() && !pSet->IsFinished();
}
namespace {

constexpr f32 kAlphaEpsilon = 0x1p-23f;
// The pools' buffer count: the sizing struct's +0x10 (f_81279cc0), which System::Initialize leaves at 3
constexpr s32 PoolBufferCount = 3;

// The draw's callbacks (vfx_callback_eset_draw_check, vfx_callback_renderer_prepare, vfx_callback_renderer_check)

bool CheckEmitterSet(System& system, EmitterSet& emitterSet, EmitterSetInfo& info) {
    for (CallbackObject* pObj : system.EsetCheckCallbacksRef()) {
        if (!pObj->CheckEmitterSetDraw(&emitterSet, info)) return false;
    }
    return true;
}

void PrepareRenderer(System& system, Renderer& renderer, RenderInfo& info) {
    for (CallbackObject* pObj : system.RendererPrepareCallbacksRef()) pObj->OnRendererPrepare(&renderer, info);
}

bool CheckRenderer(System& system, Renderer& renderer, RenderInfo& info) {
    for (CallbackObject* pObj : system.RendererCheckCallbacksRef()) {
        if (!pObj->CheckRendererDraw(&renderer, info)) return false;
    }
    return true;
}

// vfx_callback_renderer_check_cmd: every object is asked
bool CheckRendererCommand(System& system, nn::gfx::CommandBuffer* pCmd, Renderer& renderer, RenderInfo& info) {
    bool isOk = true;
    for (CallbackObject* pObj : system.RendererCheckCmdCallbacksRef()) {
        isOk = pObj->CheckRendererCommand(pCmd, &renderer, info) && isOk;
    }
    return isOk;
}

}  // namespace

namespace {

// Makes one event's list: the objects that use it, in priority order (f_812b1720 and the 52 like it)
bool BuildCallbackList(CallbackList& list, Heap* pHeap, CallbackObject* const* ppObjects, u64 count,
                       bool (CallbackObject::*uses)() const) {
    s32 used = 0;
    for (u64 i = 0; i < count; ++i) {
        if (ppObjects[i] != nullptr && (ppObjects[i]->*uses)()) ++used;
    }
    Allocator* pAllocator = pHeap;
    CallbackObject** ppItems = nullptr;
    if (used != 0) {
        ppItems = static_cast<CallbackObject**>(pAllocator->Allocate(static_cast<u64>(used) * sizeof(CallbackObject*), 8));
        if (ppItems == nullptr) return false;
    }
    list.ppItems = ppItems;
    list.count = used;
    list.capacity = used;
    list.isFreeNeeded = pAllocator->IsFreeNeeded() ? 1 : 0;
    list.isSetUp = 1;
    s32 index = 0;
    for (u64 i = 0; i < count; ++i) {
        if ((ppObjects[i]->*uses)()) list.ppItems[index++] = ppObjects[i];
    }
    std::sort(list.ppItems, list.ppItems + list.count,
              [](const CallbackObject* pA, const CallbackObject* pB) { return pA->GetPriority() < pB->GetPriority(); });
    return true;
}

}  // namespace

bool System::RegisterCallbackObjects(CallbackObject* const* ppObjects, u64 count) {
    struct Event {
        CallbackList System::*pList;
        bool (CallbackObject::*uses)() const;
    };
    static constexpr Event kEvents[] = {
        {&System::m_PassBind, &CallbackObject::UsesPassBind},
        {&System::m_EsetInit, &CallbackObject::UsesEmitterSetInit},
        {&System::m_EsetValuesInit, &CallbackObject::UsesEmitterSetValuesInit},
        {&System::m_EsetEmittersInit, &CallbackObject::UsesEmitterSetEmittersInit},
        {&System::m_EsetInitEnd, &CallbackObject::UsesEmitterSetInitEnd},
        {&System::m_EsetDestroy, &CallbackObject::UsesEmitterSetDestroy},
        {&System::m_EmitterInit, &CallbackObject::UsesEmitterInit},
        {&System::m_EmitterModulesInit, &CallbackObject::UsesEmitterModulesInit},
        {&System::m_EmitterStart, &CallbackObject::UsesEmitterStart},
        {&System::m_EmitterAttributeBind, &CallbackObject::UsesEmitterAttributeBind},
        {&System::m_EmitterDestroy, &CallbackObject::UsesEmitterDestroy},
        {&System::m_ModuleCreate, &CallbackObject::UsesModuleCreate},
        {&System::m_ModuleInit, &CallbackObject::UsesModuleInit},
        {&System::m_ModuleStart, &CallbackObject::UsesModuleStart},
        {&System::m_ModuleAttributeBind, &CallbackObject::UsesModuleAttributeBind},
        {&System::m_ModuleDestroy, &CallbackObject::UsesModuleDestroy},
        {&System::m_RendererCreate, &CallbackObject::UsesRendererCreate},
        {&System::m_RendererInit, &CallbackObject::UsesRendererInit},
        {&System::m_RendererStart, &CallbackObject::UsesRendererStart},
        {&System::m_RendererAttributeBind, &CallbackObject::UsesRendererAttributeBind},
        {&System::m_RendererDestroy, &CallbackObject::UsesRendererDestroy},
        {&System::m_DrawModuleCreate, &CallbackObject::UsesDrawModuleCreate},
        {&System::m_DrawModuleDestroy, &CallbackObject::UsesDrawModuleDestroy},
        {&System::m_ParticleInit, &CallbackObject::UsesParticleInit},
        {&System::m_ParticleKill, &CallbackObject::UsesParticleKill},
        {&System::m_EsetState, &CallbackObject::UsesEmitterSetState},
        {&System::m_EmitterState, &CallbackObject::UsesEmitterState},
        {&System::m_Event27, &CallbackObject::UsesEvent27},
        {&System::m_EmitterGpuWrite, &CallbackObject::UsesEmitterGpuWrite},
        {&System::m_EsetCheck, &CallbackObject::UsesEmitterSetDrawCheck},
        {&System::m_EmitterCheck, &CallbackObject::UsesEmitterDrawCheck},
        {&System::m_RendererPrepare, &CallbackObject::UsesRendererPrepare},
        {&System::m_RendererCheck, &CallbackObject::UsesRendererDrawCheck},
        {&System::m_RendererCheckCmd, &CallbackObject::UsesRendererCommandCheck},
        {&System::m_ProgramBind, &CallbackObject::UsesProgramBind},
        {&System::m_RendererBind, &CallbackObject::UsesRendererBind},
        {&System::m_RendererPost, &CallbackObject::UsesRendererPost},
        {&System::m_ComputeCheck, &CallbackObject::UsesComputeCheck},
        {&System::m_ComputeProgram, &CallbackObject::UsesComputeProgram},
        {&System::m_ComputeBind, &CallbackObject::UsesComputeBind},
        {&System::m_ComputePost, &CallbackObject::UsesComputePost},
        {&System::m_EsetCalcBegin, &CallbackObject::UsesEmitterSetCalcBegin},
        {&System::m_EsetCalcEnd, &CallbackObject::UsesEmitterSetCalcEnd},
        {&System::m_EmitterCalcBegin, &CallbackObject::UsesEmitterCalcBegin},
        {&System::m_EmitterCalcEnd, &CallbackObject::UsesEmitterCalcEnd},
        {&System::m_EsetBegin, &CallbackObject::UsesEmitterSetDrawBegin},
        {&System::m_EsetEnd, &CallbackObject::UsesEmitterSetDrawEnd},
        {&System::m_EmitterBegin, &CallbackObject::UsesEmitterDrawBegin},
        {&System::m_EmitterEnd, &CallbackObject::UsesEmitterDrawEnd},
        {&System::m_Event49, &CallbackObject::UsesEvent49},
        {&System::m_Event50, &CallbackObject::UsesEvent50},
        {&System::m_ComputeBegin, &CallbackObject::UsesComputeBegin},
        {&System::m_ComputeEnd, &CallbackObject::UsesComputeEnd},
    };
    Heap* pHeap = GetHostHeap();
    for (const Event& event : kEvents) BuildCallbackList(this->*event.pList, pHeap, ppObjects, count, event.uses);
    return true;
}

DrawEntry& DrawEntryVector::Add(const DrawEntry& entry) {
    if (pEnd == pCapacity) {
        const usize count = size();
        const usize capacity = nn::util::Max(2 * static_cast<usize>(pCapacity - pBegin), count + 1);
        auto* pEntries = static_cast<DrawEntry*>(pHeap->Allocate(capacity * sizeof(DrawEntry), alignof(DrawEntry)));
        std::copy(pBegin, pEnd, pEntries);
        if (pBegin != nullptr) pHeap->Free(pBegin);
        pBegin = pEntries;
        pEnd = pEntries + count;
        pCapacity = pEntries + capacity;
    }
    *pEnd = entry;
    return *pEnd++;
}

void DrawEntryVector::Reserve(usize count) {
    if (count <= static_cast<usize>(pCapacity - pBegin)) return;
    const usize used = size();
    auto* pEntries = static_cast<DrawEntry*>(pHeap->Allocate(count * sizeof(DrawEntry), 8));
    if (pEntries == nullptr) return;
    std::copy(pBegin, pEnd, pEntries);
    if (pBegin != nullptr) pHeap->Free(pBegin);
    pBegin = pEntries;
    pEnd = pEntries + used;
    pCapacity = pEntries + count;
}

CallbackDrawArgs System::BuildCallbackDrawArgs(const RenderInfo& info) {
    CallbackDrawArgs a;
    nn::util::FillMemory(&a, 0, sizeof(a));
    a.textures = info.textures;
    a.pView = info.pView;
    a.pSystem = info.pSystem;
    a.pEmitterSet = info.pEmitterSet;
    a.pEmitter = info.pEmitter;
    a.pCamera = info.pCamera;
    a.cacheViewHash = info.cache.viewHash;
    a.methodMask = info.methodMask;
    a.drawPass = info.drawPass;
    a.cacheViewSlot0 = info.cache.viewSlot0;
    a.cacheViewSlot1 = info.cache.viewSlot1;
    a.core = info.core;
    a.zero = 0;
    a.pCoreRingBuffer = info.pCoreRingBuffer;
    a.pCoreCursor = info.pCoreCursor;
    a.bufferSlot = info.bufferSlot;
    return a;
}

bool System::HasGroupEmitters(s32 group, u64 methodMask) const {
    for (s32 i = 0; i < m_MaskEntryCount; ++i) {
        if ((m_pCoreCalcResults[i].pGroupMasks[group] & methodMask) != 0) {
            return true;
        }
    }
    return false;
}

void System::ResetDrawList(s32 core) {
    m_pDrawLists[core].pEntries->clear();
}

void System::SortDrawList(s32 core) {
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    if (pList->empty()) return;
    SortDrawEntries(pList->pBegin, pList->pEnd);
}

void System::WriteGroupGpuData(s32 group, s32 copy) {
    if (!m_pGroupRanges || !m_pGroupEsets || group < 0 || group >= m_GroupCount) return;
    const SetGpuWriteInfo info{this, 0};
    const GroupRange& range = m_pGroupRanges[group];
    EmitterSet* const* ppSets = m_pGroupEsets[group].ppEmitterSets;
    for (s32 i = range.begin; i < range.end; ++i) {
        EmitterSet* pSet = ppSets[i];
        if (!pSet || !pSet->IsAlive() || pSet->IsFinished()) continue;
        pSet->WriteEngineGpuData(copy, info);
    }
}

void EmitterSet::Draw(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, MethodInfo& mi, s32 core) {
    if ((m_IsInitPending & 1u) != 0) return;
    if ((m_IsFinished & 1u) != 0) return;
    if (m_OwnerGated == 1) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    if (nn::util::math::fabs(m_Color.w) <= kAlphaEpsilon) return;

    EmitterSetInfo ei;
    nn::util::FillMemory(&ei, 0, sizeof(ei));
    ei.textures = mi.textures;
    ei.methodMask = methodMask;
    ei.pView = mi.pView;
    ei.pSystem = mi.pSystem;
    ei.pCamera = mi.pCamera;
    ei.cacheViewHash = mi.cache.viewHash;
    ei.cacheViewSlot0 = mi.cache.viewSlot0;
    ei.cacheViewSlot1 = mi.cache.viewSlot1;
    ei.drawPass = pass;
    ei.core = core;
    ei.zero = 0;
    ei.pCoreRingBuffer = mi.pCoreRingBuffer;
    ei.pCoreCursor = mi.pCoreCursor;
    ei.bufferSlot = mi.bufferSlot;

    if (!CheckEmitterSet(*mi.pSystem, *this, ei)) return;

    engine::CountVfx(engine::VfxCount::EmitterSetDrawn, 1, GetName());
    EmitterInfo emi;
    nn::util::FillMemory(&emi, 0, sizeof(emi));
    emi.textures = mi.textures;
    emi.methodMask = methodMask;
    emi.pView = mi.pView;
    emi.pSystem = mi.pSystem;
    emi.pEmitterSet = this;
    emi.pCamera = mi.pCamera;
    emi.cache = mi.cache;
    emi.core = core;
    emi.drawPass = pass;
    emi.variation = mi.variation;
    emi.pCoreRingBuffer = mi.pCoreRingBuffer;
    emi.pCoreCursor = mi.pCoreCursor;
    emi.bufferSlot = mi.bufferSlot;
    emi.pSortRunStorage = mi.pSortRunStorage;

    if (m_EmitterCount >= 1) {
        for (s64 i = 0; i < static_cast<s64>(m_EmitterCount); ++i) {
            Emitter* pEm = m_ppEmitters[i];
            if (!pEm) break;
            if ((pEm->GetMethodMask() & methodMask) == 0) continue;
            pEm->Draw(pCmd, emi);
        }
    }
    mi.cache = emi.cache;
}

void Emitter::Draw(nn::gfx::CommandBuffer* pCmd, EmitterInfo& emi) {
    if (emi.pEmitterSet->IsOwnerGated()) {
        if (!m_pOwner || !m_pOwner->IsReady()) return;
    }
    // vfx_callback_emitter_begin
    for (CallbackObject* pObj : emi.pSystem->EmitterBeginCallbacksRef()) pObj->OnEmitterDrawBegin(pCmd, this, emi);

    RenderInfo ri;
    nn::util::FillMemory(&ri, 0, sizeof(ri));
    ri.textures = emi.textures;
    ri.methodMask = emi.methodMask;
    ri.pView = emi.pView;
    ri.pSystem = emi.pSystem;
    ri.pEmitterSet = emi.pEmitterSet;
    ri.pEmitter = this;
    ri.pEmitterField1f8 = &m_AttributeBuffer;
    ri.pEmitterField970 = &m_pLifeSlots;
    ri.pEmitterField988 = &m_pCpuSlots;
    ri.pCamera = emi.pCamera;
    ri.cache = emi.cache;
    ri.drawPass = emi.drawPass;
    ri.core = emi.core;
    ri.rendererPass = -1;
    ri.variation = 0;
    ri.pCoreRingBuffer = emi.pCoreRingBuffer;
    ri.pCoreCursor = emi.pCoreCursor;
    ri.bufferSlot = emi.bufferSlot;
    ri.pSortRunStorage = emi.pSortRunStorage;

    for (s32 i = 0; i < m_RendererCount; ++i) {
        Renderer* pR = m_ppRenderers[i];
        ri.variation = static_cast<s32>(emi.variation);
        ri.rendererPass = pR->GetDrawPass();
        if (!pR->HasVariation(ri.variation)) ri.variation = 0;
        pR->PrepareModules(ri);
        PrepareRenderer(*ri.pSystem, *pR, ri);
        if (pR->CheckModules(ri) && CheckRenderer(*ri.pSystem, *pR, ri) && pR->CheckCommandModules(pCmd, ri) &&
            CheckRendererCommand(*ri.pSystem, pCmd, *pR, ri)) {
            engine::CountVfx(engine::VfxCount::RendererDrawn, 1, emi.pEmitterSet != nullptr ? emi.pEmitterSet->GetName() : nullptr);
            pR->Draw(pCmd, ri);
        }
    }
    emi.cache = ri.cache;
    // vfx_callback_emitter_end
    for (CallbackObject* pObj : emi.pSystem->EmitterEndCallbacksRef()) pObj->OnEmitterDrawEnd(pCmd, this, emi);
}

void System::BuildDrawList(s32 group, u64 methodMask, u64 groupMask, const DrawContext& ctx, s32 core) {
    const GroupRange& range = m_pGroupRanges[group];
    if (range.begin >= range.end) return;

    const GroupEsets& groupEsets = m_pGroupEsets[group];
    DrawEntryVector* pList = m_pDrawLists[core].pEntries;
    const ViewParam* pView = ctx.pView;

    for (s32 i = range.begin; i < range.end; ++i) {
        EmitterSet* pEset = groupEsets.ppEmitterSets[i];
        if (!pEset || !pEset->IsAlive() || pEset->IsFinished()) continue;
        if ((pEset->GetGroupMask() & groupMask) == 0) continue;
        if ((pEset->GetMethodMask() & methodMask) == 0) continue;
        if (!pEset->IsShown()) continue;

        DrawEntry& entry = pList->Add({});
        entry.pEmitterSet = pEset;
        f32 key = 0.0f;
        if (m_pDrawKeyFunction != engine::GuestCode{}) {
            const DrawKeyArgs args{this, ctx.pView, ctx.pCamera};
            key = CallDrawKey(m_pDrawKeyFunction, pEset, args);
        } else {
            const f32* pAxis = pEset->GetSortAxis();
            // (the view's column 2, its w the offset)
            const nn::util::Float4& axis = pView->view.c[2];
            const f32 dot = pAxis[0] * axis.x + pAxis[1] * axis.y + pAxis[2] * axis.z + pAxis[3] * 0.0f;
            const f32 dist = dot + axis.w + pEset->GetSortOffset() + pEset->GetSortBias();
            key = dist > 0.0f ? 0.0f : dist;
        }

        entry.key = key;
        entry.zero = 0;
    }
}

void System::DrawMethod(nn::gfx::CommandBuffer* pCmd, s32 pass, u64 methodMask, const DrawContext& ctx, s32 core) {
    MethodInfo mi{};
    mi.textures.textureA = m_pCoreTexturesA[core];
    mi.textures.textureB = m_pCoreTexturesB[core];
    mi.textures.textureC = m_TextureC;
    mi.textures.samplerAB = m_SamplerAB;
    mi.textures.samplerC = m_SamplerC;
    mi.pView = ctx.pView;
    mi.pSystem = this;
    mi.pCamera = ctx.pCamera;
    mi.variation = ctx.variation;
    mi.pCoreRingBuffer = &m_pCoreRingBuffers[core].buffer;
    mi.pCoreCursor = m_pCoreCursors[core].pCursors + m_BufferSlot;
    mi.bufferSlot = static_cast<u32>(m_BufferSlot);
    mi.pSortRunStorage = &m_pCoreSortRunStorage[core];

    for (usize i = 0;; ++i) {
        DrawEntryVector* pList = m_pDrawLists[core].pEntries;
        if (i >= pList->size()) return;
        pList->pBegin[i].pEmitterSet->Draw(pCmd, pass, methodMask, mi, core);
    }
}

namespace {

// The curl noise's 3D texture: 32x32x32 signed RGBA8 (nn::gfx ImageFormat_R8_G8_B8_A8_Snorm, 0xb02), one level.
// TextureDesc takes NVN's value: the engine's table maps 0xb02 to RGBA8_SNORM
nn::gfx::TextureDesc MakeCurlNoiseDesc() {
    nn::gfx::TextureDesc desc{};
    desc.target = nn::gfx::NvnTextureTarget::Target3d;
    desc.width = CurlNoiseSize;
    desc.height = CurlNoiseSize;
    desc.depth = CurlNoiseSize;
    desc.levels = 1;
    desc.format = nn::gfx::NvnFormat::Rgba8sn;
    return desc;
}

// f_812abb60: the counts and the group masks cleared
void ResetCoreCalcResult(CoreCalcResult& result, s32 groupCount) {
    result.pCurveFunctions = nullptr;
    result.userData = 0;
    result.reserved10 = 0;
    result.emitterSetCount = result.emitterCount = 0;
    result.cpuParticleCount = result.computeParticleCount = result.gpuParticleCount = 0;
    result.emitterSetCalcCount = result.emitterCalcCount = 0;
    for (u64* pMasks : {result.pGroupMasks, result.pGroupRendererMasksA0, result.pGroupRendererMasksA8}) {
        if (pMasks != nullptr && groupCount > 0) std::memset(pMasks, 0, static_cast<u64>(groupCount) * sizeof(u64));
    }
}

GpuHeap* CreatePoolHeap(const nn::gfx::Device* pDev, Allocator& alloc, u32 flags, u64 size, s32 bufferCount) {
    if (size == 0) return nullptr;
    auto* pPool = std::construct_at(alloc.Allocate<DefaultMemoryPoolHeap>());
    if (pPool == nullptr) return nullptr;
    if (!pPool->Init(pDev, alloc, flags, size, 0x1000, static_cast<u8>(bufferCount))) return nullptr;
    return pPool;
}

void DestroyPoolHeap(GpuHeap*& pHeapSlot, Heap* pCpuHeap) {
    if (pHeapSlot == nullptr || pCpuHeap == nullptr) return;
    auto* pPool = static_cast<DefaultMemoryPoolHeap*>(pHeapSlot);
    std::destroy_at(pPool);
    pCpuHeap->Free(pPool);
    pHeapSlot = nullptr;
}

template <typename T>
T* AllocateAndConstruct(Allocator& alloc, s32 count) {
    T* pItems = alloc.Allocate<T>(count);
    if (pItems == nullptr) return nullptr;
    for (s32 i = 0; i < count; ++i) std::construct_at(&pItems[i]);
    return pItems;
}

u64* AllocateZeroedWords(Allocator& alloc, s32 count) {
    u64* pWords = alloc.Allocate<u64>(count);
    if (pWords != nullptr) std::fill_n(pWords, count, 0ull);
    return pWords;
}

}  // namespace

bool InitContext::Init(const nn::gfx::Device* pDev, Heap* pCpuHeap, Heap* pSetCpuHeap, const SystemInfo& info,
                       std::string_view /*name*/) {
    if (pCpuHeap == nullptr) return false;
    pDevice = pDev;
    pHeap = pCpuHeap;
    pSetHeap = pSetCpuHeap;
    random.Seed(0x12345678u);

    Allocator& alloc = *GetHostHeap();
    constexpr u32 kPoolFlags = nn::gfx::MemoryPoolProperty_CpuUncached | nn::gfx::MemoryPoolProperty_GpuCached;
    if (info.gpuHeapSize > 0) {
        pGpuHeap = CreatePoolHeap(pDev, alloc, kPoolFlags, info.gpuHeapSize, info.bufferCount);
        if (pGpuHeap == nullptr) return false;
    }
    if (info.gpuHeap2Size > 0) {
        pGpuHeap2 = CreatePoolHeap(pDev, alloc, 0xa4, info.gpuHeap2Size, info.bufferCount);
        if (pGpuHeap2 == nullptr) return false;
    }
    ready = 1;
    return true;
}

void InitContext::Finalize() {
    DestroyPoolHeap(pGpuHeap, GetHostHeap());
    DestroyPoolHeap(pGpuHeap2, GetHostHeap());
    ready = 0;
}

bool System::Initialize(const nn::gfx::Device* pDevice, Heap* pHeap, Heap* pSetHeap, const CalcResource* pCalcResource,
                        const SystemInfo& info, std::string_view name) {
    if (pHeap == nullptr) return false;
    std::copy(std::begin(info.values), std::end(info.values), m_InfoValues);
    m_pCalcResource = pCalcResource;
    std::memcpy(static_cast<void*>(&m_GpuInfo), &info, 0xc6);   // (the last two bytes stay)
    std::fill(std::begin(m_PassDrawEnabled), std::end(m_PassDrawEnabled), u8{0});

    // (f_812c58a0) The storage of a 32x32x32 RGBA8 3D texture (the curl noise's, nn::gfx format 0xb02); the second GPU
    // heap gets room for it
    const nn::gfx::TextureDesc curlNoiseDesc = MakeCurlNoiseDesc();
    u64 curlNoiseAlignment = 0;
    m_CurlNoiseStorageSize = 0;
    if (pDevice != nullptr) {
        const vk::TextureStorageSize storage = vk::MeasureTexture(curlNoiseDesc);
        m_CurlNoiseStorageSize = storage.size;
        curlNoiseAlignment = storage.alignment;
    }
    SystemInfo poolInfo = info;
    poolInfo.gpuHeap2Size = info.gpuHeap2Size + m_CurlNoiseStorageSize;
    if (!m_Context.Init(pDevice, pHeap, pSetHeap, poolInfo, name)) return false;

    Heap& heap = *GetHostHeap();
    Allocator& alloc = heap;

    // The emitters each core's calc hands to the compute pass
    if (info.coreCount > 0) {
        m_pComputeGroups = alloc.Allocate<ComputeGroup>(info.coreCount);
        if (m_pComputeGroups == nullptr) return false;
        m_ComputeGroupCount = info.coreCount;
        m_ComputeGroupCapacity = info.coreCount;
        for (s32 i = 0; i < info.coreCount; ++i) {
            ComputeGroup& group = *std::construct_at(&m_pComputeGroups[i]);
            if (info.maxEmitterSetCount > 0) {
                group.ppEmitters = alloc.Allocate<Emitter*>(info.maxEmitterSetCount);
                if (group.ppEmitters == nullptr) return false;
                std::fill_n(group.ppEmitters, info.maxEmitterSetCount, nullptr);
            }
            group.count = info.maxEmitterSetCount;
            group.capacity = info.maxEmitterSetCount;
            group.ready = 1;
            group.isFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;
        }
        m_pComputeCounts = alloc.Allocate<s32>(info.coreCount);   // (not cleared)
        if (m_pComputeCounts == nullptr) return false;
        m_ComputeCountCount = info.coreCount;
        m_ComputeCountCapacity = info.coreCount;
    }
    m_IsComputeGroupsReady = 1;
    m_IsComputeGroupsFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;
    m_IsComputeCountsReady = 1;
    m_IsComputeCountsFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;

    const s32 totalResources = info.maxResourceCount + info.internalResourceCount;
    m_ResourceTable.internalCount = info.internalResourceCount;
    if (totalResources > 0) {
        m_ResourceTable.pResources = AllocateAndConstruct<Resource>(alloc, totalResources);
        m_ResourceTable.pSlotMap = alloc.Allocate<s32>(totalResources);
        if (m_ResourceTable.pResources == nullptr || m_ResourceTable.pSlotMap == nullptr) return false;
        for (s32 i = 0; i < totalResources; ++i) m_ResourceTable.pSlotMap[i] = i;
        m_ResourceTable.count = totalResources;
        m_ResourceTable.capacity = totalResources;
        m_ResourceTable.mapCount = totalResources;
        m_ResourceTable.mapCapacity = totalResources;
    }
    m_ResourceTable.arrayReady = 1;
    m_ResourceTable.mapReady = 1;
    m_ResourceTable.ready = 1;

    // (f_812ba3e0) A queue for each of the pools' buffers, each room for two references per set; the entries are not
    // cleared
    constexpr s32 DeferredQueueCount = PoolBufferCount;
    const s32 entriesPerQueue = info.maxEmitterSetCount * 2;
    m_DeferredRefQueue.pQueues = alloc.Allocate<DeferredReferenceCountQueue::EntryArray>(DeferredQueueCount);
    if (m_DeferredRefQueue.pQueues == nullptr) return false;
    m_DeferredRefQueue.queueCount = DeferredQueueCount;
    m_DeferredRefQueue.queueCapacity = DeferredQueueCount;
    for (s32 i = 0; i < DeferredQueueCount; ++i) {
        DeferredReferenceCountQueue::EntryArray& queue = *std::construct_at(&m_DeferredRefQueue.pQueues[i]);
        if (entriesPerQueue > 0) {
            queue.pEntries = alloc.Allocate<u64>(entriesPerQueue);
            if (queue.pEntries == nullptr) return false;
            queue.count = entriesPerQueue;
            queue.capacity = entriesPerQueue;
        }
        queue.ready = 1;
        queue.isFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;
    }
    m_DeferredRefQueue.queuesReady = 1;
    m_DeferredRefQueue.queuesFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;
    m_DeferredRefQueue.pCounts = alloc.Allocate<s32>(DeferredQueueCount);
    if (m_DeferredRefQueue.pCounts == nullptr) return false;
    std::fill_n(m_DeferredRefQueue.pCounts, DeferredQueueCount, 0);
    m_DeferredRefQueue.count = DeferredQueueCount;
    m_DeferredRefQueue.capacity = DeferredQueueCount;
    m_DeferredRefQueue.countsReady = 1;
    m_DeferredRefQueue.countsFreeNeeded = alloc.IsFreeNeeded() ? 1 : 0;
    nn::os::InitializeMutex(&m_DeferredRefQueue.mutex, false, 0);
    m_DeferredRefQueue.writeIndex = 0;
    m_DeferredRefQueue.readIndex = static_cast<u8>(DeferredQueueCount - 1);
    m_DeferredRefQueue.ready = 1;

    m_EmitterSetPool.pHeap = pHeap;
    m_EmitterSetPool.ready = 1;
    m_EmitterSetPool.nextCursor = 0;
    if (info.maxEmitterSetCount > 0) {
        m_EmitterSetPool.pSets = AllocateAndConstruct<EmitterSet>(alloc, info.maxEmitterSetCount);
        if (m_EmitterSetPool.pSets == nullptr) return false;
        m_EmitterSetPool.count = info.maxEmitterSetCount;
        m_EmitterSetPool.capacity = info.maxEmitterSetCount;
    }
    m_EmitterSetPool.arrayReady = 1;

    if (info.maxEmitterSetCount > 0) {
        const s32 bitWordCount = (info.maxEmitterSetCount + 63) / 64;
        m_SetBitWordCount = bitWordCount;
        m_pCopiedSetBits = AllocateZeroedWords(alloc, bitWordCount);
        if (m_pCopiedSetBits == nullptr) return false;
        std::memset(m_pCopiedSetBits, 0xff, static_cast<u64>(bitWordCount) * sizeof(u64));
        m_pCalcedSetBits = AllocateZeroedWords(alloc, bitWordCount);
        if (m_pCalcedSetBits == nullptr) return false;
    }

    m_GroupCount = info.groupCount;
    if (info.groupCount > 0) {
        m_pGroupEsets = AllocateAndConstruct<GroupEsets>(alloc, info.groupCount);
        m_pGroupRanges = AllocateAndConstruct<GroupRange>(alloc, info.groupCount);
        if (m_pGroupEsets == nullptr || m_pGroupRanges == nullptr) return false;
        if (info.maxEmitterSetCount > 0) {
            for (s32 i = 0; i < info.groupCount; ++i) {
                m_pGroupEsets[i].ppEmitterSets = alloc.Allocate<EmitterSet*>(info.maxEmitterSetCount);
                if (m_pGroupEsets[i].ppEmitterSets == nullptr) return false;
                std::fill_n(m_pGroupEsets[i].ppEmitterSets, info.maxEmitterSetCount, nullptr);
            }
        }
    }

    // (1) The draw lists: a vector per core, room for every set
    m_MaskEntryCount = info.coreCount;
    if (info.coreCount > 0) {
        m_pDrawLists = AllocateAndConstruct<CoreDrawList>(alloc, info.coreCount);
        if (m_pDrawLists == nullptr) return false;
        for (s32 i = 0; i < info.coreCount; ++i) {
            m_pDrawLists[i].pHeap = &heap;
            auto* pVector = alloc.Allocate<DrawEntryVector>();
            if (pVector == nullptr) return false;
            std::construct_at(pVector);
            pVector->pHeap = &heap;
            pVector->Reserve(static_cast<usize>(nn::util::Max(info.maxEmitterSetCount, 0)));
            m_pDrawLists[i].pEntries = pVector;
            m_pDrawLists[i].pEntriesCopy = pVector;
        }
    }

    // The workers: R ring buffers (one per core of A and of B, or as many as the larger), S sort storages
    const s32 ringBufferCount = info.ringBuffersForBothCores != 0 ? info.coreCountA + info.coreCountB
                                                                  : nn::util::Max(info.coreCountA, info.coreCountB);
    const s32 sortStorageCount = info.sortStoragesForBothCores != 0 ? info.coreCountA + info.coreCountB
                                                                    : nn::util::Max(info.coreCount, ringBufferCount);

    // (2) The sort storages, cleared
    m_CoreSortRunStorageCount = sortStorageCount;
    if (sortStorageCount > 0) {
        m_pCoreSortRunStorage = AllocateAndConstruct<CoreSortRunStorage>(alloc, sortStorageCount);
        if (m_pCoreSortRunStorage == nullptr) return false;
        for (s32 i = 0; i < sortStorageCount; ++i) {
            auto* pMemory = static_cast<u8*>(alloc.Allocate(info.sortBufferSize, info.sortBufferAlignment));
            if (pMemory == nullptr) return false;
            std::memset(pMemory, 0, info.sortBufferSize);
            m_pCoreSortRunStorage[i] = {pMemory, info.sortBufferSize};
        }
    }

    // (3) The ring buffers, each in its own memory pool over the heap's memory, and their cursors (not cleared)
    m_CoreRingBufferCount = ringBufferCount;
    m_CorePoolMemoryCount = ringBufferCount;
    m_CoreCursorCount = ringBufferCount;
    if (ringBufferCount > 0) {
        m_pCoreRingBuffers = AllocateAndConstruct<CoreRingBuffer>(alloc, ringBufferCount);
        m_pCorePoolMemories = AllocateAndConstruct<CorePoolMemory>(alloc, ringBufferCount);
        m_pCoreCursors = AllocateAndConstruct<CoreCursorTable>(alloc, ringBufferCount);
        if (m_pCoreRingBuffers == nullptr || m_pCorePoolMemories == nullptr || m_pCoreCursors == nullptr) return false;
        const u32 property = static_cast<u32>(info.ringBufferPoolProperty);
        const u32 access = static_cast<u32>(info.ringBufferGpuAccess);
        for (s32 i = 0; i < ringBufferCount; ++i) {
            if (pDevice != nullptr) {   // (no device: the host tests)
                const u64 poolSize =
                    CalcPoolMemorySize(pDevice, property, info.temporaryBufferSize, info.bufferCount, access);
                const u64 alignment =
                    nn::util::Max<u64>(nn::gfx::MemoryPool::GetPoolMemoryAlignment(pDevice, property), 0x10);
                void* pMemory = alloc.Allocate(poolSize, alignment);
                if (pMemory == nullptr) return false;
                m_pCorePoolMemories[i] = {pMemory, poolSize};
                m_pCoreRingBuffers[i].Init(pDevice, property, pMemory, poolSize, info.temporaryBufferSize,
                                           info.bufferCount, access, "CoreRingBuffer");
            }
            CoreCursorTable& cursors = m_pCoreCursors[i];
            cursors.pCursors = alloc.Allocate<u64>(static_cast<u64>(nn::util::Max(info.bufferCount, 0)), 8);
            if (cursors.pCursors == nullptr) return false;
            cursors.count = cursors.capacity = info.bufferCount;
            cursors.isSetUp = 1;
            cursors.isFreeNeeded = alloc.IsFreeNeeded();
        }
    }

    // (4) The samplers
    m_SamplerInfoA.SetDefault();
    m_SamplerInfoA.addressU = m_SamplerInfoA.addressV = m_SamplerInfoA.addressW = 2;
    m_SamplerInfoA.filterMode = 0x2a;
    m_SamplerInfoB.SetDefault();
    m_SamplerInfoB.addressU = m_SamplerInfoB.addressV = m_SamplerInfoB.addressW = 1;
    m_SamplerInfoB.filterMode = 0x2a;

    // (5) The curl noise's texture in the second GPU heap, and (6) its texels from the table (A = 0)
    if (pDevice != nullptr && m_Context.pGpuHeap2 != nullptr) {
        m_CurlNoiseOffset = m_Context.pGpuHeap2->Allocate(m_CurlNoiseStorageSize, curlNoiseAlignment);
        if (m_CurlNoiseOffset < 0) return false;
        m_CurlNoiseTexture.GetStorage()->Initialize(curlNoiseDesc, m_Context.pGpuHeap2->GetMemoryPool()->GetHandle(), m_CurlNoiseOffset,
                                                    "vfx::System: the curl noise");
        m_CurlNoiseTexture.SetInitialized();
        vk::TextureView* pView = m_CurlNoiseTextureView.GetStorage();
        *pView = {};
        pView->SetTarget(curlNoiseDesc.target);
        pView->SetFormat(curlNoiseDesc.format);
        pView->SetLevels(0, 1);
        pView->SetLayers(0, 1);
        pView->SetSwizzle(nn::gfx::NvnTextureSwizzle::R, nn::gfx::NvnTextureSwizzle::G, nn::gfx::NvnTextureSwizzle::B,
                                         nn::gfx::NvnTextureSwizzle::A);
        pView->SetDepthStencilMode(nn::gfx::NvnTextureDepthStencilMode::Depth);
        m_CurlNoiseTextureView.SetInitialized(m_CurlNoiseTexture.GetNvnTexture());

        constexpr u64 TexelBytes = 4ull * CurlNoiseSize * CurlNoiseSize * CurlNoiseSize;   // 0x20000
        auto* pTexels = static_cast<u8*>(alloc.Allocate(TexelBytes, 0x10));
        if (pTexels == nullptr) return false;
        for (u64 texel = 0; texel < TexelBytes / 4; ++texel) {
            pTexels[texel * 4 + 0] = CurlNoiseRgb8[texel * 3 + 0];
            pTexels[texel * 4 + 1] = CurlNoiseRgb8[texel * 3 + 1];
            pTexels[texel * 4 + 2] = CurlNoiseRgb8[texel * 3 + 2];
            pTexels[texel * 4 + 3] = 0;
        }
        nn::gfx::CopyRegion region;
        region.width = region.height = region.depth = CurlNoiseSize;
        nn::gfx::Texture::WriteTexels(m_CurlNoiseTexture.GetNvnTexture(), nullptr, &region, pTexels);
        heap.Free(pTexels);
    }

    // (7) The cores' texture slots, all ones
    const s32 texSlotCount = nn::util::Max(info.coreCountA, info.coreCountB);
    if (texSlotCount > 0) {
        m_pCoreTexturesA = alloc.Allocate<nn::gfx::DescriptorSlot>(texSlotCount);
        m_pCoreTexturesB = alloc.Allocate<nn::gfx::DescriptorSlot>(texSlotCount);
        if (m_pCoreTexturesA == nullptr || m_pCoreTexturesB == nullptr) return false;
        std::memset(static_cast<void*>(m_pCoreTexturesA), 0xff, sizeof(nn::gfx::DescriptorSlot) * texSlotCount);
        std::memset(static_cast<void*>(m_pCoreTexturesB), 0xff, sizeof(nn::gfx::DescriptorSlot) * texSlotCount);
    }

    // (8) The calc results: a mask per group in each, cleared
    if (info.coreCount > 0) {
        m_pCoreCalcResults = AllocateAndConstruct<CoreCalcResult>(alloc, info.coreCount);
        if (m_pCoreCalcResults == nullptr) return false;
        if (info.groupCount > 0) {
            for (s32 i = 0; i < info.coreCount; ++i) {
                m_pCoreCalcResults[i].pGroupMasks = AllocateZeroedWords(alloc, info.groupCount);
                m_pCoreCalcResults[i].pGroupRendererMasksA0 = AllocateZeroedWords(alloc, info.groupCount);
                m_pCoreCalcResults[i].pGroupRendererMasksA8 = AllocateZeroedWords(alloc, info.groupCount);
                if (m_pCoreCalcResults[i].pGroupMasks == nullptr ||
                    m_pCoreCalcResults[i].pGroupRendererMasksA0 == nullptr ||
                    m_pCoreCalcResults[i].pGroupRendererMasksA8 == nullptr) {
                    return false;
                }
            }
        }
    }

    m_IsInitialized = 1;
    return true;
}

void System::DeferredReferenceCountQueue::Push(const Resource* pResource) {
    nn::os::LockMutex(&mutex);
    EntryArray& queue = pQueues[writeIndex];
    s32& entryCount = pCounts[writeIndex];
    if (entryCount < queue.count) {
        queue.pEntries[entryCount] = reinterpret_cast<u64>(pResource);
        ++entryCount;
    }
    nn::os::UnlockMutex(&mutex);
}

void System::DeferredReferenceCountQueue::Swap() {
    if (ready != 1) return;
    nn::os::LockMutex(&mutex);
    if (pQueues != nullptr && pCounts != nullptr && readIndex < queueCount && queueCount > 0) {
        EntryArray& queue = pQueues[readIndex];
        s32& entryCount = pCounts[readIndex];
        for (s32 i = 0; i < entryCount; ++i) {
            reinterpret_cast<const Resource*>(queue.pEntries[i])->ReleaseReference();
            queue.pEntries[i] = 0;
        }
        entryCount = 0;
        writeIndex = static_cast<u8>((writeIndex + 1) % queueCount);
        readIndex = static_cast<u8>((readIndex + 1) % queueCount);
    }
    nn::os::UnlockMutex(&mutex);
}

void System::Swap() {
    if (m_Context.pGpuHeap != nullptr) m_Context.pGpuHeap->Swap();
    if (m_Context.pGpuHeap2 != nullptr) m_Context.pGpuHeap2->Swap();
    m_DeferredRefQueue.Swap();

    // Every set's bits: the pool's words (+0x18), not the cores'
    const u64 byteCount = static_cast<u64>(m_SetBitWordCount) * sizeof(u64);
    if (m_pCopiedSetBits != nullptr) std::memset(m_pCopiedSetBits, 0xff, byteCount);
    if (m_pCalcedSetBits != nullptr) std::memset(m_pCalcedSetBits, 0, byteCount);

    EmitterSetDestroyInfo destroyInfo{};
    destroyInfo.pContext = &m_Context;
    destroyInfo.pSystem = this;

    for (s32 g = 0; g < m_GroupCount; ++g) {
        GroupEsets& group = m_pGroupEsets[g];
        GroupRange& range = m_pGroupRanges[g];
        if (group.ppEmitterSets == nullptr) continue;

        s32 newFirst = 0;
        s32 newEnd = 0;
        s32 aliveCount = 0;
        for (s32 i = range.begin; i < range.end; ++i) {
            EmitterSet* pSet = group.ppEmitterSets[i];
            if (pSet == nullptr) continue;
            ProcessPendingFinish(pSet);   // (f_812abbf0, inlined)
            if (!pSet->IsAlive() || pSet->IsFinished()) {
                pSet->Destroy(destroyInfo);
                group.ppEmitterSets[i] = nullptr;
                continue;
            }
            if (aliveCount == 0) newFirst = i;
            newEnd = i + 1;
            ++aliveCount;
        }
        range.begin = newFirst;
        range.end = newEnd;
        range.count = static_cast<u32>(aliveCount);

        // The sets still to be set up first (f_812ae300: std::sort, not stable)
        if (aliveCount > 1) {
            const auto isInitPending = [](const EmitterSet* pSet) {
                return pSet != nullptr && pSet->IsAlive() && pSet->IsInitPending();
            };
            const auto isBefore = [&](const EmitterSet* pA, const EmitterSet* pB) {
                return isInitPending(pA) && !isInitPending(pB);
            };
#ifdef _WIN32   // (MSVC's std::sort leaves equal sets in another order than libc++'s, the engine's)
            nn::util::Sort(group.ppEmitterSets + newFirst, group.ppEmitterSets + newEnd, isBefore);
#else
            std::sort(group.ppEmitterSets + newFirst, group.ppEmitterSets + newEnd, isBefore);
#endif
        }
    }

    if (m_ComputeCountCount != 0) {
        std::memset(m_pComputeCounts, 0, static_cast<u64>(m_ComputeCountCount) * sizeof(s32));
    }

    // The calc results start again (f_812abb60)
    for (s32 i = 0; i < m_MaskEntryCount && m_pCoreCalcResults != nullptr; ++i) {
        ResetCoreCalcResult(m_pCoreCalcResults[i], m_GroupCount);
    }
}

void System::FinishAllEmitterSets() {
    for (s32 g = 0; g < m_GroupCount; ++g) {
        const GroupRange& range = m_pGroupRanges[g];
        for (s32 i = range.begin; i < range.end; ++i) {
            EmitterSet* pSet = m_pGroupEsets[g].ppEmitterSets[i];
            if (pSet != nullptr && pSet->IsAlive() && !pSet->IsFinished()) pSet->Finish(true);
        }
    }
}

bool System::EntryResource(const void* pData, s32 id, const char* pName, u64 nameLength, u64 userData) {
    if (pData == nullptr || m_ResourceTable.pResources == nullptr || m_ResourceTable.pSlotMap == nullptr) return false;
    if (id < 0 || id >= m_ResourceTable.count - m_ResourceTable.internalCount) return false;

    const s32 slot = m_ResourceTable.pSlotMap[id];
    if (slot < 0 || slot >= m_ResourceTable.count) return false;
    Resource& resource = m_ResourceTable.pResources[slot];

    ResourceFactories factories{};
    if (m_pCalcResource != nullptr) {
        factories.pModuleFactory = m_pCalcResource->pModuleFactory;
        factories.pCurveFunctions = m_pCalcResource->pCurveFunctions;
    }

    // (f_812abd60: the system's own context, as every load)
    ResourceLoadInfo loadInfo{};
    loadInfo.pFactories = &factories;
    loadInfo.pSystem = this;
    loadInfo.pContext = &m_Context;
    loadInfo.userData = userData;

    if (resource.IsReady()) resource.Release(loadInfo);
    if (resource.Load(*static_cast<const ResourceData*>(pData), loadInfo, static_cast<u32>(id), pName != nullptr ? std::string_view(pName, nameLength) : std::string_view())) {
        // Its descriptor slots, through the registers the system was given (f_812abd60)
        if (m_InfoValues[0] != 0) resource.RegisterSamplers(engine::GuestCode{m_InfoValues[0]}, m_InfoValues[1]);
        if (m_InfoValues[2] != 0) resource.RegisterTextureViews(engine::GuestCode{m_InfoValues[2]}, m_InfoValues[3]);
        return true;
    }
    // What a failed load set up goes, as in the engine (f_812abd60: f_81273c00): a later entry sets it up again
    resource.Release(loadInfo);
    return false;
}

void System::ClearResource(s32 id, u64 userData) {
    if (m_ResourceTable.pResources == nullptr || m_ResourceTable.pSlotMap == nullptr) return;
    if (id < 0 || id >= m_ResourceTable.count) return;
    const s32 slot = m_ResourceTable.pSlotMap[id];
    if (slot < 0 || slot >= m_ResourceTable.count) return;
    Resource& resource = m_ResourceTable.pResources[slot];
    if (!resource.IsReady()) return;

    ResourceFactories factories{};
    if (m_pCalcResource != nullptr) {
        factories.pModuleFactory = m_pCalcResource->pModuleFactory;
        factories.pCurveFunctions = m_pCalcResource->pCurveFunctions;
    }

    ResourceLoadInfo loadInfo{};
    loadInfo.pFactories = &factories;
    loadInfo.pSystem = this;
    loadInfo.pContext = &m_Context;
    loadInfo.userData = userData;
    resource.Release(loadInfo);
}

EmitterSetHandle System::CreateEmitterSet(s32 resourceId, s32 emitterSetId, s32 groupIndex, u64 userData) {
    EmitterSetHandle handle{};
    if (m_ResourceTable.pResources == nullptr || m_ResourceTable.pSlotMap == nullptr) return handle;
    if (resourceId < 0 || resourceId >= m_ResourceTable.count) return handle;
    if (groupIndex < 0 || groupIndex >= m_GroupCount) return handle;

    const s32 resSlot = m_ResourceTable.pSlotMap[resourceId];
    if (resSlot < 0 || resSlot >= m_ResourceTable.count) return handle;
    const Resource& resource = m_ResourceTable.pResources[resSlot];
    const EmitterSetOwner* pOwner = resource.FindEmitterSetOwner(emitterSetId);
    if (pOwner == nullptr || pOwner->pState == nullptr) return handle;
    pOwner->pResource->AddReference();

    if (m_EmitterSetPool.pSets == nullptr || m_EmitterSetPool.count <= 0) {
        pOwner->pResource->ReleaseReference();
        return handle;
    }
    EmitterSet* pSet = nullptr;
    s32 setSlot = m_EmitterSetPool.nextCursor;
    for (s32 attempt = 0; attempt < m_EmitterSetPool.count; ++attempt) {
        const s32 candidate = (m_EmitterSetPool.nextCursor + attempt) % m_EmitterSetPool.count;
        if (!m_EmitterSetPool.pSets[candidate].IsAlive()) {
            pSet = &m_EmitterSetPool.pSets[candidate];
            setSlot = candidate;
            pSet->SetIndex(candidate);   // (the pool's take, f_812bae00: its slot is its bit in the copied and calced bits)
            break;
        }
    }
    if (pSet == nullptr) {
        pOwner->pResource->ReleaseReference();
        return handle;
    }
    m_EmitterSetPool.nextCursor = (setSlot + 1) % m_EmitterSetPool.count;

    EmitterSetCreateInfo createInfo{};
    createInfo.pContext = &m_Context;
    createInfo.pResource = &resource;
    createInfo.pSystem = this;
    createInfo.pCalcedSetBits = m_pCalcedSetBits;
    createInfo.userData = userData;
    createInfo.groupIndex = groupIndex;

    if (!pSet->Create(*pOwner, setSlot, createInfo)) {
        EmitterSetDestroyInfo destroyInfo{};
        destroyInfo.pContext = &m_Context;
        destroyInfo.pSystem = this;
        pSet->Destroy(destroyInfo);
        pOwner->pResource->ReleaseReference();
        return handle;
    }

    GroupEsets& group = m_pGroupEsets[groupIndex];
    GroupRange& range = m_pGroupRanges[groupIndex];
    if (group.ppEmitterSets != nullptr) {
        for (s32 i = 0; i < m_EmitterSetPool.count; ++i) {
            if (group.ppEmitterSets[i] == nullptr) {
                group.ppEmitterSets[i] = pSet;
                if (range.count == 0) {
                    range.begin = i;
                    range.end = i + 1;
                } else {
                    range.begin = nn::util::Min(range.begin, i);
                    range.end = nn::util::Max(range.end, i + 1);
                }
                ++range.count;
                break;
            }
        }
    }

    engine::CountVfx(engine::VfxCount::EmitterSetCreated, 1, pSet->GetName());
    handle.pSet = pSet;
    handle.number = setSlot;
    handle.groupIndex = groupIndex;
    handle.resourceId = resourceId;
    return handle;
}

EmitterSetHandle System::RecreateEmitterSet(EmitterSet* pSet, s32 resourceId, s32 emitterSetId) {
    EmitterSetHandle handle{};
    if (!pSet || m_ResourceTable.pResources == nullptr || m_ResourceTable.pSlotMap == nullptr) return handle;
    if (resourceId < 0 || resourceId >= m_ResourceTable.mapCapacity) return handle;
    const s32 resSlot = m_ResourceTable.pSlotMap[resourceId];
    if (resSlot < 0 || resSlot >= m_ResourceTable.capacity) return handle;

    const Resource& resource = m_ResourceTable.pResources[resSlot];
    const EmitterSetOwner* pOwner = resource.FindEmitterSetOwner(emitterSetId);
    if (pOwner == nullptr || pOwner->pState == nullptr) return handle;

    pOwner->pResource->AddReference();

    const nn::util::MatrixColumnMajor4x3f savedMatrix = pSet->GetMatrix();
    const s32 savedIndex = pSet->GetIndex();
    const s32 savedGroup = pSet->GetGroupIndex();
    const bool wasFading = pSet->IsFading();
    const s32 savedNumber = pSet->GetNumber();

    EmitterSetDestroyInfo destroyInfo{};
    destroyInfo.pContext = &m_Context;
    destroyInfo.pSystem = this;
    pSet->Destroy(destroyInfo);

    EmitterSetCreateInfo createInfo{};
    createInfo.pContext = &m_Context;
    createInfo.pCurveFunctions = m_pCalcResource != nullptr ? m_pCalcResource->pCurveFunctions : nullptr;
    createInfo.pResource = &resource;
    createInfo.pSystem = this;
    createInfo.pCalcedSetBits = m_pCalcedSetBits;
    createInfo.userData = (static_cast<u64>(static_cast<u32>(emitterSetId)) << 32) | static_cast<u32>(resourceId);
    createInfo.groupIndex = savedGroup;

    if (!pSet->Create(*pOwner, savedNumber, createInfo)) {
        pSet->Destroy(destroyInfo);
        pOwner->pResource->ReleaseReference();
        return handle;
    }

    pSet->SetIndex(savedIndex);
    if (wasFading) {
        const s32 idx = pSet->GetIndex();
        if (m_pCalcedSetBits != nullptr && idx >= 0) {
            m_pCalcedSetBits[idx >> 6] &= ~(1ull << (idx & 63));
        }
        pSet->Fade(true);
    }
    pSet->SetMatrix(savedMatrix);
    pSet->SetRecreated();

    engine::CountVfx(engine::VfxCount::EmitterSetCreated, 1, pSet->GetName());
    handle.pSet = pSet;
    handle.number = pSet->GetNumber();
    handle.groupIndex = savedGroup;
    handle.resourceId = resourceId;
    return handle;
}

void System::Finalize() {
    EmitterSetDestroyInfo destroyInfo{};
    destroyInfo.pContext = &m_Context;
    destroyInfo.pSystem = this;
    if (m_EmitterSetPool.pSets != nullptr) {
        for (s32 i = 0; i < m_EmitterSetPool.count; ++i) {
            if (m_EmitterSetPool.pSets[i].IsAlive()) m_EmitterSetPool.pSets[i].Destroy(destroyInfo);
        }
    }

    if (m_ResourceTable.pResources != nullptr) {
        ResourceLoadInfo loadInfo{};
        loadInfo.pSystem = this;
        loadInfo.pContext = &m_Context;
        for (s32 i = 0; i < m_ResourceTable.count; ++i) {
            if (m_ResourceTable.pResources[i].IsReady()) m_ResourceTable.pResources[i].Release(loadInfo);
            std::destroy_at(&m_ResourceTable.pResources[i]);
        }
    }

    if (m_DeferredRefQueue.ready == 1) {
        m_DeferredRefQueue.Swap();
        nn::os::FinalizeMutex(&m_DeferredRefQueue.mutex);
        m_DeferredRefQueue.ready = 0;
    }

    Heap* pHeap = GetHostHeap();
    if (pHeap != nullptr) {
        if (m_pGroupEsets != nullptr) {
            for (s32 i = 0; i < m_GroupCount; ++i) {
                if (m_pGroupEsets[i].ppEmitterSets != nullptr) pHeap->Free(m_pGroupEsets[i].ppEmitterSets);
            }
            pHeap->Free(m_pGroupEsets);
        }
        if (m_pGroupRanges != nullptr) pHeap->Free(m_pGroupRanges);
        if (m_pCopiedSetBits != nullptr) pHeap->Free(m_pCopiedSetBits);
        if (m_pCalcedSetBits != nullptr) pHeap->Free(m_pCalcedSetBits);
        if (m_pDrawLists != nullptr) {
            for (s32 i = 0; i < m_MaskEntryCount; ++i) {
                if (m_pDrawLists[i].pEntries != nullptr) {
                    if (m_pDrawLists[i].pEntries->pBegin != nullptr) pHeap->Free(m_pDrawLists[i].pEntries->pBegin);
                    pHeap->Free(m_pDrawLists[i].pEntries);
                }
            }
            pHeap->Free(m_pDrawLists);
        }
        if (m_pCoreCalcResults != nullptr) {
            for (s32 i = 0; i < m_MaskEntryCount; ++i) {
                if (m_pCoreCalcResults[i].pGroupMasks != nullptr) pHeap->Free(m_pCoreCalcResults[i].pGroupMasks);
                if (m_pCoreCalcResults[i].pGroupRendererMasksA0 != nullptr) pHeap->Free(m_pCoreCalcResults[i].pGroupRendererMasksA0);
                if (m_pCoreCalcResults[i].pGroupRendererMasksA8 != nullptr) pHeap->Free(m_pCoreCalcResults[i].pGroupRendererMasksA8);
            }
            pHeap->Free(m_pCoreCalcResults);
        }
        if (m_pCoreCursors != nullptr) {
            for (s32 i = 0; i < m_CoreCursorCount; ++i) {
                if (m_pCoreCursors[i].pCursors != nullptr) pHeap->Free(m_pCoreCursors[i].pCursors);
            }
            pHeap->Free(m_pCoreCursors);
        }
        if (m_pCoreRingBuffers != nullptr) {
            for (s32 i = 0; i < m_CoreRingBufferCount; ++i) {
                if (m_pCoreRingBuffers[i].buffer.IsValid()) m_pCoreRingBuffers[i].buffer.Finalize();
                if (m_pCoreRingBuffers[i].memory.pool.GetHandle() != nullptr) m_pCoreRingBuffers[i].memory.pool.Finalize();
            }
            pHeap->Free(m_pCoreRingBuffers);
        }
        if (m_pCorePoolMemories != nullptr) {
            for (s32 i = 0; i < m_CorePoolMemoryCount; ++i) {
                if (m_pCorePoolMemories[i].pMemory != nullptr) pHeap->Free(m_pCorePoolMemories[i].pMemory);
            }
            pHeap->Free(m_pCorePoolMemories);
        }
        if (m_pCoreSortRunStorage != nullptr) {
            for (s32 i = 0; i < m_CoreSortRunStorageCount; ++i) {
                if (m_pCoreSortRunStorage[i].pBuffer != nullptr) pHeap->Free(m_pCoreSortRunStorage[i].pBuffer);
            }
            pHeap->Free(m_pCoreSortRunStorage);
        }
        if (m_pCoreTexturesA != nullptr) pHeap->Free(m_pCoreTexturesA);
        if (m_pCoreTexturesB != nullptr) pHeap->Free(m_pCoreTexturesB);
        if (m_EmitterSetPool.pSets != nullptr) pHeap->Free(m_EmitterSetPool.pSets);
        if (m_ResourceTable.pResources != nullptr) pHeap->Free(m_ResourceTable.pResources);
        if (m_ResourceTable.pSlotMap != nullptr) pHeap->Free(m_ResourceTable.pSlotMap);
        if (m_DeferredRefQueue.pQueues != nullptr) {
            for (s32 i = 0; i < m_DeferredRefQueue.queueCount; ++i) {
                if (m_DeferredRefQueue.pQueues[i].pEntries != nullptr) pHeap->Free(m_DeferredRefQueue.pQueues[i].pEntries);
            }
            pHeap->Free(m_DeferredRefQueue.pQueues);
        }
        if (m_DeferredRefQueue.pCounts != nullptr) pHeap->Free(m_DeferredRefQueue.pCounts);
    }

    m_CurlNoiseTextureView.Finalize(m_Context.pDevice);
    if (m_CurlNoiseTexture.IsInitialized()) {
        m_CurlNoiseTexture.GetNvnTexture()->Finalize();
        m_CurlNoiseTexture.SetFinalized();
    }

    m_Context.Finalize();
    // (the wrappers go last: the context gave its pools back through them)
    delete[] m_pEngineHeaps;
    m_pEngineHeaps = nullptr;
    m_IsInitialized = 0;
}

bool RuntimeManager::Initialize(const RuntimeManagerInfo& info) {
    m_Info = info;
    if (m_pHeapMemory == nullptr || m_HeapMemorySize == 0) return false;
    std::destroy_at(&m_DefaultHeap);
    std::construct_at(&m_DefaultHeap);
    // (f_814e5540)
    m_DefaultHeap.primary.Initialize(m_pHeapMemory, m_HeapMemorySize);
    if (m_DefaultHeap.secondary.GetSize() != 0) {
        // the 0x48-byte object: only its place is ported (no user reads it)
        Allocator& secondary = m_DefaultHeap.secondary;
        void* pObject = secondary.Allocate(0x48, 8);
        if (pObject == nullptr) {
            m_DefaultHeap.pObject = nullptr;
            return false;
        }
        std::memset(pObject, 0, 0x48);
        m_DefaultHeap.pObject = pObject;
    }
    m_DefaultHeap.ready = 1;
    Heap& heap = m_DefaultHeap;

    m_Registry.pHeap = &heap;
    m_Registry.initFunc = "bool nn::vfx3::RuntimeManager::Initialize(const InfoType &)";
    m_Registry.pAllocator = &heap;
    // (f_814e52a0) its entry: only its place is ported (no user reads it): {0, 0, 0, vtable, &pAllocator}
    struct RegistryEntry {
        u64 reserved00[3] = {};
        const void* pVtable = nullptr;   // +0x18
        Allocator** ppAllocator = nullptr;   // +0x20
    };
    static_assert(sizeof(RegistryEntry) == 0x28);
    void* pEntryMemory = m_Registry.pAllocator->Allocate(sizeof(RegistryEntry), 8);
    if (pEntryMemory == nullptr) return false;
    RegistryEntry* pEntry = std::construct_at(static_cast<RegistryEntry*>(pEntryMemory));
    pEntry->ppAllocator = &m_Registry.pAllocator;
    m_Registry.pEntry = pEntry;
    m_Registry.ready = 1;

    // The engine's defaults: the standard module factory and the curve functions (the engine's vtables g_84882258, g_84898ce0)
    m_pModuleFactory = info.pModuleFactory;
    if (m_pModuleFactory == nullptr) {
        if (void* pMemory = heap.Allocate(sizeof(DefaultModuleFactory), 8)) {
            m_pModuleFactory = std::construct_at(static_cast<DefaultModuleFactory*>(pMemory));
        }
    }
    m_pCurveFunctions = info.pCurveFunctions;
    if (m_pCurveFunctions == nullptr) {
        if (void* pMemory = heap.Allocate(sizeof(CurveFunctionSource), 8)) {
            m_pCurveFunctions = std::construct_at(static_cast<CurveFunctionSource*>(pMemory));
        }
    }
    m_IsInitialized = 1;
    return true;
}

// The context keeps the game's heaps (the game reads them back from it: f_8087d9e0, f_80ba11b0); libs allocates through
// their wrappers, made once here and kept as long as the system
bool System::InitializeOverEngineHeaps(const nn::gfx::Device* pDevice, Heap* pGameHeap, Heap* pGameSetHeap,
                                       const CalcResource* pCalcResource, const SystemInfo& info, std::string_view name) {
    // (the game makes the system once, and its constructor clears only half of the pointer's place)
    m_pEngineHeaps = new EngineHeap[2]{EngineHeap(pGameHeap), EngineHeap(pGameSetHeap)};
    return Initialize(pDevice, pGameHeap, pGameSetHeap, pCalcResource, info, name);
}

Heap* System::GetHostHeap() const {
    if (m_pEngineHeaps != nullptr) return m_Context.pHeap != nullptr ? &m_pEngineHeaps[0] : nullptr;
    return m_Context.pHeap;
}

Heap* System::GetHostSetHeap() const {
    if (m_pEngineHeaps != nullptr) return m_Context.pSetHeap != nullptr ? &m_pEngineHeaps[1] : nullptr;
    return m_Context.pSetHeap;
}

System& System::FromContext(const InitContext& context) {
    return *nn::util::ContainerOf(const_cast<InitContext*>(&context), &System::m_Context);
}

Heap* InitContext::GetHostHeap() const { return System::FromContext(*this).GetHostHeap(); }
Heap* InitContext::GetHostSetHeap() const { return System::FromContext(*this).GetHostSetHeap(); }

void RuntimeManager::SetModuleFactory(ModuleFactory* pFactory) {
    if (m_Info.pModuleFactory == nullptr && m_pModuleFactory != nullptr) {
        m_DefaultHeap.Free(m_pModuleFactory);
    }
    m_pModuleFactory = pFactory;
}

void RuntimeManager::Finalize() {
    m_DefaultHeap.primary.Finalize();
    m_DefaultHeap.ready = 0;
    m_Registry = {};
    m_pCurveFunctions = nullptr;
    m_pModuleFactory = nullptr;
    m_IsInitialized = 0;
}

}  // namespace nn::vfx
