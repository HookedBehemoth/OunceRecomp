#include "gsys/gsys_InstanceDraw.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace gsys {

namespace {

inline u32 AddU32(u32 a, u32 b) { return a + b; }
inline s32 AddTriangles(s32 a, s32 b) { return static_cast<s32>(static_cast<u32>(a) + static_cast<u32>(b)); }

inline nn::gfx::CommandBuffer* CmdOf(const JobHolder* pJob) {
    return pJob ? pJob->pCommandBuffer : nullptr;
}

inline nn::gfx::CommandBuffer* CmdOf(const JobDrawContext& ctx) {
    return CmdOf(ctx.pJob);
}

inline nn::gfx::ShaderStage ToGfxStage(ShaderStage stage) {
    switch (stage) {
    case ShaderStage::kVertex:   return nn::gfx::ShaderStage_Vertex;
    case ShaderStage::kFragment: return nn::gfx::ShaderStage_Pixel;
    case ShaderStage::kGeometry: return nn::gfx::ShaderStage_Geometry;
    case ShaderStage::kCompute:  return nn::gfx::ShaderStage_Compute;
    case ShaderStage::kTask:     return static_cast<nn::gfx::ShaderStage>(7);
    case ShaderStage::kMesh:     return static_cast<nn::gfx::ShaderStage>(8);
    case ShaderStage::kStage8:   return static_cast<nn::gfx::ShaderStage>(6);
    }
    return nn::gfx::ShaderStage_Vertex;
}

inline f32 Max4PropagateNaN(const f32 v[4]) {
    auto max2 = [](f32 a, f32 b) -> f32 {
        if (std::isnan(a)) return a;
        if (std::isnan(b)) return b;
        return a > b ? a : b;
    };
    return max2(max2(v[0], v[1]), max2(v[2], v[3]));
}

const ModelVisibleList& ViewVisibleList(const ModelInstanceSet& set, const JobDrawContext& ctx) {
    const u32 view = ctx.viewSlot;
    return set.pVisibleLists[set.viewCount > view ? view : 0u];
}

void SetContextGeometryMode(JobDrawContext& ctx, const JobShapeResource& shape) {
    const u8 mode = shape.geometryMode;
    if (mode != ctx.geometryMode) {
        ctx.geometryMode = mode;
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetGeometryMode(mode);
        if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1)) {
            ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                        (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
        }
    }
}

bool FirstInstanceSetup(JobDrawContext& ctx, const JobShapeItem& item, u32& location) {
    SetContextGeometryMode(ctx, *item.pShape);
    if (!(item.BindMaterial(&ctx) & 1u)) return false;
    const auto* pProg = static_cast<const BoundProgram*>(ctx.pBoundProgram);
    location = pProg->pLocations->instanceLocation;
    return true;
}

void BindStage(const UniformObject& obj, nn::gfx::CommandBuffer* pCmd, ShaderStage stage, s32 slot, u64 address,
               u64 size, const UniformObjectDefaults& defaults) {
    const u64 function = obj.pVtable ? obj.pVtable->bind : 0;
    if (function == defaults.uniformBlockBind) {
        if (pCmd) pCmd->SetConstantBuffer(slot, ToGfxStage(stage), nn::gfx::GpuAddress{address}, static_cast<usize>(size));
    } else if (function == defaults.storageBlockBind) {
        if (pCmd) pCmd->SetUnorderedAccessBuffer(slot, ToGfxStage(stage), nn::gfx::GpuAddress{address}, static_cast<usize>(size));
    } else {
        obj.BindStage(pCmd, stage, slot, address, size);
    }
}

u32 BlocksPerView(const JobDrawModel& model, const InstanceDrawerDefaults& defaults) {
    if (model.blocksPerViewFunction == defaults.modelShapeItemCount) return model.blocksPerView;
    return model.GetBlocksPerView();
}

void QueryReport(nn::gfx::CommandBuffer* pCmd, QueryReportBlock& block, u32 index) {
    u32 flag = static_cast<u32>(block.slotsPerRow) * block.row + index;
    u8* pFlags = block.pSlotFlags;
    flag = flag < block.flagCount ? flag : 0u;
    pFlags[static_cast<s64>(static_cast<s32>(flag))] |= QueryReportBlock::kSlotIssued;
    const u64 base = block.GetBufferAddress();
    const u32 slot = static_cast<u32>(block.slotsPerRow) * block.row + index;
    if (pCmd) pCmd->ReportCounter(base + (static_cast<u64>(slot) << kReportShift));
}

u32 InstanceElement(const ModelInstance& inst) {
    const u32 bits = inst.unk88;
    return ((bits >> 2) & 3u) * static_cast<u32>(inst.unk84) + (bits & 3u);
}

bool InstanceSphereInCamera(const PassViewCamera& c, const f32* pSphere) {
    const f32 x = pSphere[0], y = pSphere[1];
    const f32 z = pSphere[2], r = pSphere[3];
    f32 view[3];
    for (s32 i = 0; i < 3; ++i) {
        view[i] = c.viewColumns[3][i] +
                  std::fma(c.viewColumns[2][i], z, std::fma(c.viewColumns[1][i], y, c.viewColumns[0][i] * x));
    }
    const f32 depth = -view[2];
    if (c.nearDistance - r > depth) return false;
    if (c.farDistance < depth - r) return false;
    f32 m[4];
    for (s32 j = 0; j < 4; ++j) {
        m[j] = std::fma(c.sidePlanes[j][2], view[2],
                        std::fma(c.sidePlanes[j][1], view[1], c.sidePlanes[j][0] * view[0])) -
               c.sidePlanes[j][3];
    }
    return Max4PropagateNaN(m) < r;
}

void InstanceConditional(JobDrawContext& ctx, const InstanceConditionalBlock* pBlock) {
    const auto* pCurrent = static_cast<const QueryReportBlock*>(ctx.pConditionalBlock);
    const s32 currentIndex = ctx.conditionalIndex;
    if (pBlock == pCurrent && currentIndex == 0) return;
    if (pCurrent != nullptr) {
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetRenderEnable(true);
    }
    s32 index = JobDrawContext::kNoConditionalIndex;
    if (pBlock != nullptr) {
        if (!((static_cast<u32>(pBlock->nearViews) >> (ctx.viewSlot & 31)) & 1u)) return;
        const u64 base = pBlock->GetBufferAddress();
        const u64 first = static_cast<u64>(pBlock->row) * static_cast<u64>(pBlock->slotsPerRow);
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
            pCmd->SetRenderEnableConditional(kConditionalRenderMode, base + (first << kReportShift));
        }
        index = 0;
    }
    ctx.pConditionalBlock = pBlock;
    ctx.conditionalIndex = index;
}

void QueryConditional(JobDrawContext& ctx, const QueryReportBlock* pBlock, u32 index) {
    const auto* pCurrent = static_cast<const QueryReportBlock*>(ctx.pConditionalBlock);
    if (pBlock == pCurrent && static_cast<s32>(index) == ctx.conditionalIndex) return;
    if (pCurrent != nullptr) {
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetRenderEnable(true);
    }
    s32 stored = JobDrawContext::kNoConditionalIndex;
    if (pBlock != nullptr) {
        const u64 base = pBlock->GetBufferAddress();
        const u32 slot = static_cast<u32>(pBlock->slotsPerRow) * pBlock->row + index;
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
            pCmd->SetRenderEnableConditional(kConditionalRenderMode, base + (static_cast<u64>(slot) << kReportShift));
        }
        stored = static_cast<s32>(index);
    }
    ctx.pConditionalBlock = pBlock;
    ctx.conditionalIndex = stored;
}

// ---- Per-instance draw template (keys 0..63) --------------------------------

template <u32 K>
struct InstanceDrawKeyTraits {
    static constexpr u32 kSelects = (K >> 2) << 5;
    static constexpr bool kGate = (K & 1u) != 0;
    static constexpr bool kList = (K & 2u) != 0;
    static constexpr bool kQueryConditional = (kSelects & DrawerIndex::kMaskSel20) != 0;
    static constexpr bool kInstanceConditional = (kSelects & DrawerIndex::kPassQueueBit0) != 0 && !kQueryConditional;
    static constexpr bool kCounted = (kSelects & DrawerIndex::kMaskSel40) != 0;
    static constexpr bool kCountedOffset = (kSelects & DrawerIndex::kMaskSel80) != 0;
    static constexpr bool kQueried = kCounted || kCountedOffset;
};

template <u32 K>
void InstanceDrawTemplate(const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx,
                          const InstanceDrawCall& call) {
    using Key = InstanceDrawKeyTraits<K>;
    if constexpr (Key::kGate) {
        if (item.pOcclusionQuery) item.pOcclusionQuery->BeginInstanceGate(pJob, ctx.viewSlot, call.index);
    }
    const JobShapeResource& shape = *item.pShape;
    const u32 shapeIndex = item.shapeIndex;
    const u32 viewSlot = ctx.viewSlot;
    const u32 perView = item.pModel ? item.pModel->GetBlocksPerView() : 0u;
    if (call.lod >= static_cast<s32>(shape.lodCount)) return;
    const u32 index = perView * viewSlot + shapeIndex;
    (void)index;

    QueryReportBlock* pQuery = nullptr;
    if constexpr (Key::kQueryConditional || Key::kQueried) {
        pQuery = call.pQueryBlock;
    }
    if constexpr (Key::kQueried) {
        if (pQuery != nullptr) {
            if constexpr (Key::kCounted) {
                if (nn::gfx::CommandBuffer* pCmd = CmdOf(pJob)) pCmd->ResetCounter();
            }
            if constexpr (Key::kCountedOffset) {
                if (nn::gfx::CommandBuffer* pCmd = CmdOf(pJob)) pCmd->ResetCounter();
                pQuery->slotTotal = ctx.unk4c;
            }
        }
    }
    if constexpr (Key::kInstanceConditional) {
        InstanceConditional(ctx, call.pConditionalBlock);
    } else if constexpr (Key::kQueryConditional) {
        QueryConditional(ctx, pQuery, index);
    }

    if constexpr (Key::kList) {
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(pJob)) {
            pCmd->CallCommands(&shape.pLodDrawLists[static_cast<s64>(call.lod)].commandList);
        }
    } else {
        DrawShapeLod(shape, pJob, call.lod, 1);
    }

    if constexpr (Key::kQueried) {
        if (pQuery != nullptr) {
            if constexpr (Key::kCounted) QueryReport(CmdOf(pJob), *pQuery, index);
            if constexpr (Key::kCountedOffset) {
                QueryReport(CmdOf(pJob), *pQuery, index + call.querySlotCount);
            }
        }
    }

    ctx.triangleCount = AddTriangles(ctx.triangleCount, shape.pLodDrawLists[static_cast<s64>(call.lod)].triangleCount);
}

using InstanceDrawFn = void (*)(const JobShapeItem&, const JobHolder*, JobDrawContext&, const InstanceDrawCall&);

template <u32 K>
void InstanceDrawDispatchEntry(const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx,
                               const InstanceDrawCall& call) {
    if constexpr (K < 2) {
        // Keys 0 and 1 are inlined in the instance loop.
    } else if constexpr (K == 2) {
        DrawInstanceLodList(item, pJob, ctx, call.lod);
    } else {
        InstanceDrawTemplate<K>(item, pJob, ctx, call);
    }
}

template <std::size_t... K>
constexpr std::array<InstanceDrawFn, sizeof...(K)> MakeInstanceDrawTable(std::index_sequence<K...>) {
    return {&InstanceDrawDispatchEntry<static_cast<u32>(K)>...};
}

constexpr auto kInstanceDrawTable = MakeInstanceDrawTable(std::make_index_sequence<kInstanceDrawKeys>{});

// ---- Instance loop template (indices 0..511) --------------------------------

enum class InstanceLoopTail {
    kStoredList,
    kShapeLod,
    kPerInstance,
};

template <u32 E>
struct InstanceDrawerTraits {
    static constexpr bool kStoredList = (E & DrawerIndex::kStoredList) != 0;
    static constexpr bool kGate = (E & DrawerIndex::kGateA) != 0;
    static constexpr bool kVisibleList = (E & DrawerIndex::kContextBit8) != 0;
    static constexpr bool kList = (E & DrawerIndex::kPrecompiledList) != 0;
    static constexpr bool kSecondBind = (E & DrawerIndex::kPathBit9) != 0;
    static constexpr u32 kSelects = E & (DrawerIndex::kPassQueueBit0 | DrawerIndex::kMaskSel20 |
                                         DrawerIndex::kMaskSel40 | DrawerIndex::kMaskSel80);
    static constexpr InstanceLoopTail kTail =
        kStoredList ? InstanceLoopTail::kStoredList
                    : ((kSelects == 0 && !kList) ? InstanceLoopTail::kShapeLod : InstanceLoopTail::kPerInstance);
    static constexpr bool kArgIndex = kGate;
    static constexpr bool kArgConditionalBlock =
        (E & DrawerIndex::kPassQueueBit0) != 0 && (E & DrawerIndex::kMaskSel20) == 0;
    static constexpr bool kArgQueryBlock =
        (E & (DrawerIndex::kMaskSel20 | DrawerIndex::kMaskSel40 | DrawerIndex::kMaskSel80)) != 0;
    static constexpr bool kArgSlotCount = (E & DrawerIndex::kMaskSel80) != 0;
};

u32 StoredListBegin(const JobShapeItem& item, JobDrawContext& ctx, u32* pLocation, u32* pSecondLocation, u32 second) {
    SetContextGeometryMode(ctx, *item.pShape);
    const u32 result = item.BindMaterial(&ctx);
    if (result & 1u) {
        const auto* pProg = static_cast<const BoundProgram*>(ctx.pBoundProgram);
        *pLocation = pProg->pLocations->instanceLocation;
        if (second & 1u) {
            const auto* pProg2 = static_cast<const BoundProgram*>(ctx.pBoundProgram);
            *pSecondLocation = pProg2->pLocations->secondLocation;
        }
        if (item.pOcclusionQuery) item.pOcclusionQuery->SetPrimitiveRestart(ctx.pJob, 1u);
    }
    return result & 1u;
}

template <u32 E>
bool InstanceLoopBegin(JobDrawContext& ctx, const JobShapeItem& item, u32& location, u32& secondLocation) {
    using Traits = InstanceDrawerTraits<E>;
    if constexpr (Traits::kStoredList) {
        u32 first = location;
        if (!(StoredListBegin(item, ctx, &first, &secondLocation, Traits::kSecondBind ? 1u : 0u) & 1u)) {
            return false;
        }
        location = first;
    } else {
        SetContextGeometryMode(ctx, *item.pShape);
        if (!(item.BindMaterial(&ctx) & 1u)) return false;
        const auto* pProg = static_cast<const BoundProgram*>(ctx.pBoundProgram);
        location = pProg->pLocations->instanceLocation;
        if constexpr (Traits::kSecondBind) secondLocation = pProg->pLocations->secondLocation;
    }
    return true;
}

template <u32 E>
void InstanceLoopDraw(JobDrawContext& ctx, const JobShapeItem& item, const JobHolder* pJob, u32 index,
                      const InstanceDrawCall& call) {
    using Traits = InstanceDrawerTraits<E>;
    if constexpr (Traits::kTail == InstanceLoopTail::kStoredList) {
        const u8 viewSlot = ctx.viewSlot;
        if constexpr (Traits::kGate) {
            if (item.pOcclusionQuery) item.pOcclusionQuery->BeginInstanceGate(pJob, viewSlot, index);
        }
        if (item.pOcclusionQuery) item.pOcclusionQuery->DrawIndirect(pJob, viewSlot, index);
    } else if constexpr (Traits::kTail == InstanceLoopTail::kShapeLod) {
        if constexpr (Traits::kGate) {
            if (item.pOcclusionQuery) item.pOcclusionQuery->BeginInstanceGate(pJob, ctx.viewSlot, index);
        }
        const JobShapeResource& shape = *item.pShape;
        if (item.pModel) (void)item.pModel->GetBlocksPerView();
        if (call.lod < static_cast<s32>(shape.lodCount)) {
            DrawShapeLod(shape, pJob, call.lod, 1);
            ctx.triangleCount =
                AddTriangles(ctx.triangleCount, shape.pLodDrawLists[static_cast<s64>(call.lod)].triangleCount);
        }
    } else {
        constexpr u32 kKey = ComputeInstanceDrawKey(E);
        if constexpr (kKey == 2) {
            DrawInstanceLodList(item, pJob, ctx, call.lod);
        } else {
            InstanceDrawTemplate<kKey>(item, pJob, ctx, call);
        }
    }
}

template <u32 E>
s32 DrawInstanceLoopTemplate(const InstanceDrawSet& set, JobDrawContext& ctx, const JobShapeItem& item, s32 lod,
                             u32 mask) {
    using Traits = InstanceDrawerTraits<E>;
    const JobHolder* pJob = ctx.pJob;
    u32 location = LocationWord::kNone;
    u32 secondLocation = LocationWord::kNone;
    s32 drawn = 0;

    if constexpr (!Traits::kVisibleList) {
        const u32 count = set.drawCount;
        if (count == 0) return 0;
        const u32 instanceMask = mask & 0xffffu;
        const PassViewCamera* pCamera = ctx.pPass ? ctx.pPass->GetPassViewCamera(ctx.viewIndex) : nullptr;
        for (u64 k = 0; k < count; ++k) {
            const ModelInstance& inst = *set.ppInstances[k];
            if (!(inst.flags & ModelInstanceFlag::kDraw)) continue;
            if (!((inst.viewMask >> (ctx.viewSlot & 31)) & 1u)) continue;
            if ((inst.unk80 & instanceMask) != 0) continue;
            if (set.pParams != nullptr && ((set.pParams->flags >> InstanceSetParams::kSphereTestBit) & 1u) &&
                pCamera != nullptr && !InstanceSphereInCamera(*pCamera, inst.pWorldSphere)) {
                continue;
            }
            if (drawn == 0 && !InstanceLoopBegin<E>(ctx, item, location, secondLocation)) return -1;
            if (inst.pUniformObject) inst.pUniformObject->BindElement(pJob, location, InstanceElement(inst));
            if constexpr (Traits::kSecondBind) {
                if (inst.pUniformObject) inst.pUniformObject->BindElement(pJob, secondLocation, InstanceElement(inst));
            }
            InstanceDrawCall call{};
            if constexpr (Traits::kArgIndex) call.index = static_cast<u32>(k);
            if constexpr (Traits::kTail == InstanceLoopTail::kPerInstance) {
                if constexpr (Traits::kArgConditionalBlock) {
                    call.pConditionalBlock = (inst.flags & ModelInstanceFlag::kEntryFrom90) ? inst.pConditionalBlock : nullptr;
                }
                if constexpr (Traits::kArgQueryBlock) {
                    const InstanceViewRecord& record = inst.pViewRecords[ctx.viewSlot];
                    call.pQueryBlock = reinterpret_cast<QueryReportBlock*>(static_cast<std::uintptr_t>(record.queryBlock));
                    if constexpr (Traits::kArgSlotCount) call.querySlotCount = record.querySlotCount;
                }
            }
            call.lod = lod;
            InstanceLoopDraw<E>(ctx, item, pJob, static_cast<u32>(k), call);
            drawn = drawn + 1;
        }
    } else {
        const ModelVisibleList& list = ViewVisibleList(set, ctx);
        const ModelVisibleEntry* pEntries = list.pEntries;
        if (pEntries == nullptr) return 0;
        const s32 count = list.count;
        if (count < 1) return 0;
        const u32 instanceMask = mask & 0xffffu;
        const u32 viewBit = 1u << (ctx.viewIndex & 31);
        for (u64 k = 0; k < static_cast<u64>(static_cast<u32>(count)); ++k) {
            const ModelVisibleEntry& e = pEntries[k];
            if ((e.visibilityMask & viewBit) == 0 || (e.unk20 & instanceMask) != 0) continue;
            if (drawn == 0 && !InstanceLoopBegin<E>(ctx, item, location, secondLocation)) return -1;
            if (e.pUniformObject) e.pUniformObject->BindElement(pJob, location, e.slot);
            if constexpr (Traits::kSecondBind) {
                if (e.pUniformObject) e.pUniformObject->BindElement(pJob, secondLocation, e.slot);
            }
            InstanceDrawCall call{};
            if constexpr (Traits::kArgIndex) call.index = static_cast<u32>(k);
            if constexpr (Traits::kTail == InstanceLoopTail::kPerInstance) {
                if constexpr (Traits::kArgConditionalBlock) call.pConditionalBlock = e.pConditionalBlock;
                if constexpr (Traits::kArgQueryBlock) call.pQueryBlock = e.pQueryBlock;
                if constexpr (Traits::kArgSlotCount) call.querySlotCount = e.querySlotCount;
            }
            call.lod = e.lod;
            InstanceLoopDraw<E>(ctx, item, pJob, static_cast<u32>(k), call);
            drawn = drawn + 1;
        }
    }

    if constexpr (Traits::kStoredList) {
        if (drawn >= 1 && item.pOcclusionQuery) {
            item.pOcclusionQuery->SetPrimitiveRestart(pJob, 0u);
        }
    }
    return drawn;
}

using LoopFn = s32 (*)(const InstanceDrawSet&, JobDrawContext&, const JobShapeItem&, s32, u32);

template <u32... I>
constexpr std::array<LoopFn, sizeof...(I)> MakeLoopTable(std::integer_sequence<u32, I...>) {
    return {&DrawInstanceLoopTemplate<I>...};
}

constexpr auto kLoopTable = MakeLoopTable(std::make_integer_sequence<u32, kDrawerTableEntries>{});

}  // namespace

// ---- Public functions -------------------------------------------------------

void BindUniformObjectLocation(const UniformObject& obj, nn::gfx::CommandBuffer* pCmd, u32 element, u32 location,
                               const UniformObjectDefaults& defaults) {
    const u32 copies = obj.copies;
    const u64 base = obj.baseAddress;
    const u32 elements = obj.elementCount;
    const u32 size = obj.size;
    u64 function = obj.pVtable ? obj.pVtable->alignment : 0;
    u32 padded = 0;
    u32 alignment = 0;
    if (function == defaults.uboAlignmentGet) {
        padded = AddU32(size, kUboAlignment - 1u);
        alignment = kUboAlignment;
    } else {
        u32 first = 0;
        if (function == defaults.ssbAlignmentGet) {
            first = obj.storageAlignment;
        } else {
            first = obj.GetAlignment();
            function = obj.pVtable ? obj.pVtable->alignment : 0;
        }
        padded = AddU32(size, first) - 1u;
        if (function == defaults.uboAlignmentGet) {
            alignment = kUboAlignment;
        } else if (function == defaults.ssbAlignmentGet) {
            alignment = obj.storageAlignment;
        } else {
            alignment = obj.GetAlignment();
        }
    }
    if (location == LocationWord::kNone) return;

    const u64 index = static_cast<u64>(elements) * static_cast<u64>(copies >> UniformObject::kCurrentCopyShift) + element;
    const u32 member = padded & (0u - alignment);
    const u64 address = static_cast<u64>(static_cast<u32>(index)) * static_cast<u64>(member) + base;
    const u64 boundSize = obj.size;
    const u32 mode = location >> LocationWord::kModeShift;
    const u32 b0 = location & 0xffu;
    const s32 slot0 = static_cast<s8>(static_cast<u8>(location));
    const s32 slot1 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot1Shift));
    const s32 slot2 = static_cast<s8>(static_cast<u8>(location >> LocationWord::kSlot2Shift));
    const bool b1Set = ((location >> LocationWord::kSlot1Shift) & 0xffu) != LocationWord::kNoSlot;
    const bool fragment = (location >> LocationWord::kModeHighShift) >= LocationWord::kModeHigh &&
                          ((location >> LocationWord::kSlot2Shift) & 0xffu) <= 0xfeu;

    switch (static_cast<LocationMode>(mode)) {
    case LocationMode::kGraphics:
        if (b0 != LocationWord::kNoSlot) BindStage(obj, pCmd, ShaderStage::kVertex, slot0, address, boundSize, defaults);
        if (fragment) BindStage(obj, pCmd, ShaderStage::kFragment, slot2, address, boundSize, defaults);
        if (b1Set) BindStage(obj, pCmd, ShaderStage::kGeometry, slot1, address, boundSize, defaults);
        return;
    case LocationMode::kMesh:
        if (fragment) BindStage(obj, pCmd, ShaderStage::kFragment, slot2, address, boundSize, defaults);
        if (b0 != LocationWord::kNoSlot) BindStage(obj, pCmd, ShaderStage::kTask, slot0, address, boundSize, defaults);
        if (b1Set) BindStage(obj, pCmd, ShaderStage::kMesh, slot1, address, boundSize, defaults);
        return;
    case LocationMode::kAllStages:
        if (b0 == LocationWord::kNoSlot) return;
        BindStage(obj, pCmd, ShaderStage::kVertex, slot0, address, boundSize, defaults);
        BindStage(obj, pCmd, ShaderStage::kFragment, slot0, address, boundSize, defaults);
        BindStage(obj, pCmd, ShaderStage::kGeometry, slot0, address, boundSize, defaults);
        BindStage(obj, pCmd, ShaderStage::kCompute, slot0, address, boundSize, defaults);
        BindStage(obj, pCmd, ShaderStage::kTask, slot0, address, boundSize, defaults);
        BindStage(obj, pCmd, ShaderStage::kMesh, slot0, address, boundSize, defaults);
        return;
    default:
        break;
    }
    if (fragment) BindStage(obj, pCmd, ShaderStage::kFragment, slot2, address, boundSize, defaults);
    if (static_cast<LocationMode>(mode) == LocationMode::kCompute) {
        if (b0 != LocationWord::kNoSlot) BindStage(obj, pCmd, ShaderStage::kCompute, slot0, address, boundSize, defaults);
    } else if (static_cast<LocationMode>(mode) == LocationMode::kStage8 && b0 != LocationWord::kNoSlot) {
        BindStage(obj, pCmd, ShaderStage::kStage8, slot0, address, boundSize, defaults);
    }
}

void DrawVisibleListQueried(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                            const InstanceDrawerDefaults& defaults) {
    const ModelVisibleList& list = ViewVisibleList(set, ctx);
    const ModelVisibleEntry* pEntries = list.pEntries;
    if (pEntries == nullptr) return;
    const s32 count = list.count;
    if (count < 1) return;
    const u32 instanceMask = mask & 0xffffu;
    const u32 viewBit = 1u << (ctx.viewIndex & 31);
    u32 location = LocationWord::kNone;
    s32 drawn = 0;

    for (s64 k = 0; k < static_cast<s64>(static_cast<u32>(count)); ++k) {
        const ModelVisibleEntry& e = pEntries[k];
        if ((e.visibilityMask & viewBit) == 0 || (e.unk20 & instanceMask) != 0) continue;
        if (drawn == 0 && !FirstInstanceSetup(ctx, item, location)) return;
        nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
        if (e.pUniformObject != nullptr) {
            BindUniformObjectLocation(*e.pUniformObject, pCmd, e.slot, location, defaults.uniform);
        }
        QueryReportBlock* pBlock = e.pQueryBlock;
        const u32 lod = e.lod;
        const u32 view = ctx.viewSlot;
        const JobDrawModel& model = *item.pModel;
        const JobShapeResource& shape = *item.pShape;
        const u32 shapeIndex = item.shapeIndex;
        const u32 perView = BlocksPerView(model, defaults);
        if (lod < shape.lodCount) {
            const JobLodDrawList& lodList = shape.pLodDrawLists[lod];
            if (pBlock == nullptr) {
                if (pCmd) pCmd->CallCommands(&lodList.commandList);
            } else {
                if (pCmd) {
                    pCmd->ResetCounter();
                    pCmd->CallCommands(&lodList.commandList);
                }
                QueryReport(pCmd, *pBlock, perView * view + shapeIndex);
            }
            ctx.triangleCount = AddTriangles(ctx.triangleCount, shape.pLodDrawLists[lod].triangleCount);
        }
        drawn = drawn + 1;
    }
}

void DrawVisibleListGated(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                          const InstanceDrawerDefaults& defaults) {
    const ModelVisibleList& list = ViewVisibleList(set, ctx);
    const ModelVisibleEntry* pEntries = list.pEntries;
    if (pEntries == nullptr) return;
    const s32 count = list.count;
    if (count < 1) return;
    const u32 instanceMask = mask & 0xffffu;
    const u32 viewBit = 1u << (ctx.viewIndex & 31);
    u32 location = LocationWord::kNone;
    s32 drawn = 0;

    for (s64 k = 0; k < static_cast<s64>(static_cast<u32>(count)); ++k) {
        const ModelVisibleEntry& e = pEntries[k];
        if ((e.visibilityMask & viewBit) == 0 || (e.unk20 & instanceMask) != 0) continue;
        if (drawn == 0 && !FirstInstanceSetup(ctx, item, location)) return;
        nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
        if (e.pUniformObject != nullptr) {
            BindUniformObjectLocation(*e.pUniformObject, pCmd, e.slot, location, defaults.uniform);
        }
        QueryReportBlock* pBlock = e.pQueryBlock;
        const u32 slotCount = e.querySlotCount;
        const u32 lod = e.lod;
        const JobDrawModel& model = *item.pModel;
        const JobShapeResource& shape = *item.pShape;
        const u32 shapeIndex = item.shapeIndex;
        const u32 view = ctx.viewSlot;
        const u32 perView = BlocksPerView(model, defaults);
        if (lod < shape.lodCount) {
            const u32 index = perView * view + shapeIndex;
            const JobLodDrawList* pLists = shape.pLodDrawLists;
            if (pBlock != nullptr) {
                if (pCmd) pCmd->ResetCounter();
                pBlock->slotTotal = ctx.unk4c;
                const bool same = index == static_cast<u32>(ctx.conditionalIndex) && pBlock == ctx.pConditionalBlock;
                if (!same) {
                    if (ctx.pConditionalBlock != nullptr && pCmd) pCmd->SetRenderEnable(true);
                    const u64 base = pBlock->GetBufferAddress();
                    const u32 slot = static_cast<u32>(pBlock->slotsPerRow) * pBlock->row + index;
                    if (pCmd) {
                        pCmd->SetRenderEnableConditional(kConditionalRenderMode,
                                                         base + (static_cast<u64>(slot) << kReportShift));
                    }
                    ctx.pConditionalBlock = pBlock;
                    ctx.conditionalIndex = static_cast<s32>(index);
                }
            } else {
                const void* pCurrent = ctx.pConditionalBlock;
                if (pCurrent != nullptr || index != static_cast<u32>(ctx.conditionalIndex)) {
                    if (pCurrent != nullptr && pCmd) pCmd->SetRenderEnable(true);
                    ctx.pConditionalBlock = nullptr;
                    ctx.conditionalIndex = JobDrawContext::kNoConditionalIndex;
                }
            }
            if (pCmd) pCmd->CallCommands(&pLists[lod].commandList);
            if (pBlock != nullptr) QueryReport(pCmd, *pBlock, index + slotCount);
            ctx.triangleCount = AddTriangles(ctx.triangleCount, shape.pLodDrawLists[lod].triangleCount);
        }
        drawn = drawn + 1;
    }
}

void DrawVisibleListLoop(const ModelInstanceSet& set, JobDrawContext& ctx, const JobShapeItem& item, u32 mask,
                         const InstanceDrawerDefaults& defaults) {
    const ModelVisibleList& list = ViewVisibleList(set, ctx);
    const ModelVisibleEntry* pEntries = list.pEntries;
    if (pEntries == nullptr) return;
    const s32 count = list.count;
    if (count < 1) return;
    const u32 instanceMask = mask & 0xffffu;
    const u32 viewBit = 1u << (ctx.viewIndex & 31);
    u32 location = LocationWord::kNone;
    s32 drawn = 0;

    for (s64 k = 0; k < static_cast<s64>(static_cast<u32>(count)); ++k) {
        const ModelVisibleEntry& e = pEntries[k];
        if ((e.visibilityMask & viewBit) == 0 || (e.unk20 & instanceMask) != 0) continue;
        if (drawn == 0 && !FirstInstanceSetup(ctx, item, location)) return;
        nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
        if (e.pUniformObject != nullptr) {
            BindUniformObjectLocation(*e.pUniformObject, pCmd, e.slot, location, defaults.uniform);
        }
        const u32 lod = e.lod;
        const JobDrawModel& model = *item.pModel;
        const JobShapeResource& shape = *item.pShape;
        if (model.blocksPerViewFunction != defaults.modelShapeItemCount) {
            (void)model.GetBlocksPerView();
        }
        if (lod < shape.lodCount) {
            if (pCmd) pCmd->CallCommands(&shape.pLodDrawLists[lod].commandList);
            ctx.triangleCount = AddTriangles(ctx.triangleCount, shape.pLodDrawLists[lod].triangleCount);
        }
        drawn = drawn + 1;
    }
}

u32 ComputeDrawerIndex(const JobShapeItem& item, const JobDrawContext& ctx, u32 drawFlags) {
    const u32 queueFlags = ctx.pPass->queueFlags;
    const u32 flags = ctx.flags;
    u64 precompiled = 0;
    if ((flags >> InstanceContextFlag::kPrecompiledBit) & 1u) {
        precompiled = static_cast<u64>(item.pShape->pLodDrawLists[0].flags & JobLodDrawList::kValid)
                      << DrawerIndex::kPrecompiledShift;
    }
    const u32 path = drawFlags & item.pathFlags;
    u32 context = (flags >> DrawerIndex::kContextBit8Shift) & DrawerIndex::kContextBit8;
    context = (context & ~DrawerIndex::kPassQueueBit0) | ((queueFlags & 1u) << DrawerIndex::kPassQueueBit);
    const u32 selects = ((flags >> DrawerIndex::kMaskSel20Shift) & DrawerIndex::kMaskSel20) |
                        ((flags >> DrawerIndex::kMaskSel40Shift) & DrawerIndex::kMaskSel40) |
                        ((flags >> DrawerIndex::kMaskSel80Shift) & DrawerIndex::kMaskSel80);
    const u64 stored = (path >> SubmeshPathFlag::kStoredListBit) & 1u;
    const u64 gate = (path & SubmeshPathFlag::kGateA) ? DrawerIndex::kGateA : 0u;
    const u64 bit9 = (path & kPathBit9) ? DrawerIndex::kPathBit9 : 0u;
    return static_cast<u32>(((precompiled | stored) | gate) | bit9 | (context | selects));
}

void DrawOcclusionGated(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags,
                        const DrawerEntry* pTable, const InstanceDrawerDefaults& defaults) {
    const u32 index = ComputeDrawerIndex(item, ctx, drawFlags);
    const ModelInstanceSet* pSet = item.pModel ? item.pModel->pInstanceSet : nullptr;
    if (!pSet) return;
    const DrawerEntry& entry = pTable[index];
    const s64 thisAdjust = entry.adjust >> 1;
    u64 function = entry.function;
    if (entry.adjust & DrawerEntry::kVirtual) {
        function = pSet->ResolveVirtualDrawer(thisAdjust, function);
    }
    const u32 mask = ctx.instanceMask != 0 ? ctx.instanceMask : 1u;
    if (function == defaults.drawVisibleListGated) {
        DrawVisibleListGated(*pSet, ctx, item, mask, defaults);
    } else if (function == defaults.drawVisibleListQueried) {
        DrawVisibleListQueried(*pSet, ctx, item, mask, defaults);
    } else if (function == defaults.drawVisibleListLoop) {
        DrawVisibleListLoop(*pSet, ctx, item, mask, defaults);
    } else {
        pSet->CallDrawer(function, thisAdjust, &ctx, &item, lod, mask);
    }
}

void DrawShapeLod(const JobShapeResource& shape, const JobHolder* pJob, s32 lod, s32 instances) {
    nn::gfx::CommandBuffer* pCmd = CmdOf(pJob);
    const JobMeshKind kind = shape.meshKind;
    if (kind == JobMeshKind::kIndexed) {
        const LodMesh& mesh = shape.pFshp->pLodMeshes[static_cast<s64>(lod)];
        DrawMeshSubmeshRange(mesh, pCmd, 0, mesh.submeshCount, instances, 0,
                             nn::gfx::GpuAddress{reinterpret_cast<u64>(mesh.pIndexBuffer)});
        return;
    }
    if (kind == JobMeshKind::kMeshTaskGroups) {
        if (pCmd) pCmd->DrawMeshTasks(0, (shape.meshTaskCount + 0x1fu) >> 5);
    } else if (kind == JobMeshKind::kMeshTasks) {
        if (pCmd) pCmd->DrawMeshTasks(0, shape.meshTaskCount);
    }
}

void DrawInstanceLodList(const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx, s32 lod) {
    const JobShapeResource& shape = *item.pShape;
    if (item.pModel) (void)item.pModel->GetBlocksPerView();
    if (lod >= static_cast<s32>(shape.lodCount)) return;
    if (nn::gfx::CommandBuffer* pCmd = CmdOf(pJob)) {
        pCmd->CallCommands(&shape.pLodDrawLists[static_cast<s64>(lod)].commandList);
    }
    ctx.triangleCount = AddTriangles(ctx.triangleCount, shape.pLodDrawLists[static_cast<s64>(lod)].triangleCount);
}

void CallInstanceDrawByKey(u32 key, const JobShapeItem& item, const JobHolder* pJob, JobDrawContext& ctx,
                           const InstanceDrawCall& call) {
    if (key >= kInstanceDrawKeys) return;
    kInstanceDrawTable[key](item, pJob, ctx, call);
}

s32 CallInstanceDrawer(u32 index, const InstanceDrawSet& set, JobDrawContext& ctx, const JobShapeItem& item, s32 lod,
                       u32 mask) {
    index &= kDrawerTableEntries - 1u;
    if (index == DrawerIndex::kListLoop || index == DrawerIndex::kListLoopQueried ||
        index == DrawerIndex::kListLoopGated) {
        return set.DrawElsewhere(index, &ctx, &item, lod, mask);
    }
    return kLoopTable[index](set, ctx, item, lod, mask);
}

}  // namespace gsys
