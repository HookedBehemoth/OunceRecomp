#include "gsys/gsys_RenderJob.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "engine/engine_Calls.h"
#include "gsys/gsys_MaterialBind.h"
#include "gsys/gsys_ModelViews.h"
#include "gsys/gsys_PassKeyDraw.h"
#include "nvn/nvn_Enum.h"
#include "nvn/nvn_Procs.h"

namespace gsys {

namespace {

using QueueRecord = ShapeListRecord;
using DrawObserver = sead::AnyDelegate1<const PassDrawEvent&>;

constexpr s32 kDrawSlot = 11;               // a shape item's draw
constexpr s32 kUnitShapeCountSlot = 61;     // a model's count of shapes
constexpr s32 kInvokeSlot = 0;
constexpr s32 kIsNoDummySlot = 2;

constexpr u32 kCounterSamplesPassed = 1;
constexpr u32 kCounterTimestamp = 0;
constexpr u32 kCounterTimestampTop = 0x10;
constexpr u32 kRenderEnableNotEqual = 1;
constexpr u32 kReportBytes = 0x20;

const engine::Calls& Game() { return engine::GetCalls(); }

/// What an address of the game's image holds: a pointer to the object
template <typename T>
T* GetObject(void* pAddress) {
    return *static_cast<T* const*>(pAddress);
}

bool IsBound(const void* pCallback) {
    return (Game().delegate_is_bound(engine::GetVirtual(pCallback, kIsNoDummySlot), pCallback) & 1u) != 0;
}
void Invoke(const void* pCallback, const void* pArgument) {
    Game().delegate_invoke(engine::GetVirtual(pCallback, kInvokeSlot), pCallback, pArgument);
}

// ---- NVN ----------------------------------------------------------------------

const nvn::Procs& Nvn() { return nvn::GetProcs(); }

/// The word the engine's inlined NVN code sets in a command buffer before a counter, a list or a conditional draw
/// (meaning unknown)
void* Marked(void* pCmd) {
    static_cast<u8*>(pCmd)[0x10] = 1;
    return pCmd;
}

void* CommandBufferOf(const JobContext& ctx) {
    return reinterpret_cast<const RecordingHolder*>(ctx.job)->pCommandBuffer;
}

void SetRenderEnable(const JobContext& ctx) {
    Nvn().CommandBufferSetRenderEnable(Marked(CommandBufferOf(ctx)), true);
}

/// nn::gfx's command buffer over the NVN functions: the indexed draws of the submesh code
class ProcsBackend final : public nn::gfx::CommandBufferBackend {
public:
    void DrawElementsInstanced(void* pCmd, u32 nvnPrimitive, u32 nvnIndexType, u64 indexBufferAddress, s32 indexCount,
                               s32 baseVertex, s32 instanceCount, s32 baseInstance) override {
        Nvn().CommandBufferDrawElementsInstanced(pCmd, nvnPrimitive, nvnIndexType, indexCount, indexBufferAddress,
                                                 baseVertex, baseInstance, instanceCount);
    }

    void BindBlendState(void*, const nn::gfx::BlendTargetState*) override { Unused(); }
    void BindChannelMaskState(void*, const void*) override { Unused(); }
    void BindColorState(void*, const void*) override { Unused(); }
    void SetBlendColor(void*, const f32*) override { Unused(); }
    void BindDepthStencilState(void*, const void*) override { Unused(); }
    void SetStencilValueMask(void*, u32, u32) override { Unused(); }
    void SetStencilMask(void*, u32, u32) override { Unused(); }
    void SetStencilRef(void*, u32, u32) override { Unused(); }
    void SetDepthBounds(void*, bool, f32, f32) override { Unused(); }
    void BindPolygonState(void*, const void*) override { Unused(); }
    void SetPolygonOffsetClamp(void*, f32, f32, f32) override { Unused(); }
    void BindMultisampleState(void*, const void*) override { Unused(); }
    void SetSampleMask(void*, u32) override { Unused(); }
    void SetDepthClamp(void*, bool) override { Unused(); }
    void SetRasterizerDiscard(void*, bool) override { Unused(); }
    void SetConservativeRasterEnable(void*, bool) override { Unused(); }
    void BindProgram(void*, const void*, u32) override { Unused(); }
    void BindVertexAttribState(void*, s32, const void*) override { Unused(); }
    void BindVertexStreamState(void*, s32, const void*) override { Unused(); }
    void BindVertexBuffer(void*, s32, u64, usize) override { Unused(); }
    void BindUniformBuffer(void*, u32, s32, u64, usize) override { Unused(); }
    void BindStorageBuffer(void*, u32, s32, u64, usize) override { Unused(); }
    u64 GetTextureHandle(void*, u32, u32) override { Unused(); }
    void BindTexture(void*, u32, s32, u64) override { Unused(); }

private:
    [[noreturn]] static void Unused() {
        std::fputs("gsys::ProcsBackend: a call the submesh draws do not make\n", stderr);
        std::abort();
    }
};

nn::gfx::CommandBuffer MakeDrawCommandBuffer(const JobContext& ctx) {
    static ProcsBackend backend;
    nn::gfx::CommandBuffer cmd;
    cmd.SetBackend(&backend);
    cmd.SetNativeCommandBuffer(CommandBufferOf(ctx));
    return cmd;
}

/// A vertex or index buffer: its NVN buffer
struct GfxBuffer {
    u64 unk00 = 0;
    const void* pNvnBuffer = nullptr;   // +0x08
};

nn::gfx::GpuAddress GetIndexAddress(const LodMesh& mesh) {
    return nn::gfx::GpuAddress{Nvn().BufferGetAddress(static_cast<const GfxBuffer*>(mesh.pIndexBuffer)->pNvnBuffer)};
}

u64 GetReportAddress(const QueryBlock& block, u32 slot) {
    const u32 index = static_cast<u32>(block.slotsPerRow) * block.row + slot;
    return Nvn().BufferGetAddress(&block.buffer) + static_cast<u64>(index) * kReportBytes;
}

// ---- The pass's draw observer ---------------------------------------------------

void NotifyObserver(const JobContext& ctx, JobPass& pass, s32 kind, const void* pState) {
    if (!IsBound(pass.observer)) return;
    JobObserverEvent event;
    event.pHolder = reinterpret_cast<const void*>(ctx.job);
    event.kind = kind;
    event.passKind = static_cast<s32>(ctx.passKind);
    event.pContext = &ctx;
    event.pState = pState;
    event.pPass = &pass;
    event.pPass2 = nullptr;
    Invoke(pass.observer, &event);
}

namespace ObserverEvent {
constexpr s32 Begin = 1;
constexpr s32 StateClass = 2;
constexpr s32 End = 3;
}  // namespace ObserverEvent

// ---- State ----------------------------------------------------------------------

namespace Word {
constexpr u64 DepthWrite = 1u << 2;
constexpr u64 NoDepthWrite = 1u << 3;
constexpr u64 DepthClamp = 1u << 4;
constexpr u64 NoDepthTest = 1u << 5;
constexpr u64 ReverseDepth = 1u << 6;
constexpr u64 BlendSources = 0x1f000;
constexpr u64 NoStateWrites = 1u << 17;
constexpr u64 NoBlendClass = 1u << 18;
constexpr u64 QueueMask = 1u << 23;
constexpr u64 Sel40 = 1u << 24;
constexpr u64 Sel20 = 1u << 25;
constexpr u64 Sel80 = 1u << 26;
constexpr u64 OccluderOnly = 1u << 29;
constexpr u64 GateA = 1u << 30;
constexpr u64 FirstView = 1u << 31;
constexpr u64 Bit33 = 1ull << 33;
}  // namespace Word

namespace ClassBits {
constexpr u8 Blend = 0x06;
constexpr u8 PolygonOffset3 = 0x08;
constexpr u8 BlendSource = 0x46;
constexpr u8 EqualDepth = 0x80;
}  // namespace ClassBits

namespace ContextBits {
constexpr u32 BlendClass = 1u << 0;
constexpr u32 DefaultDepthWrite = 1u << 1;
constexpr u32 PrecompiledLists = 1u << 5;
constexpr u32 NoCull = 1u << 9;
constexpr u32 GroupCleared = 0xb000;
constexpr u32 MeshShaders = 1u << 14;
}  // namespace ContextBits

namespace GroupBits {
constexpr u32 Cull = 0x3;
constexpr u32 PolygonOffset = 0x4;
constexpr u32 FlipCull = 0x8;
}  // namespace GroupBits

constexpr u8 kPassByteEqualOnly = 4;
constexpr u8 kPassByteDepthOnly = 5;
constexpr u8 kPassByteShadow = 8;

template <typename E>
constexpr u32 Value(E value) {
    return static_cast<u32>(value);
}

/// The end of a conditional draw, if one is open
void EndConditionalRender(JobContext& ctx) {
    if (ctx.renderDisabled == 0 && ctx.unkC8 == 0) return;
    if (ctx.renderDisabled != 0) SetRenderEnable(ctx);
    ctx.renderDisabled = 0;
    ctx.unkC8 = -1;
}

}  // namespace

void WriteDrawState(const JobContext& ctx) {
    void* pCmd = CommandBufferOf(ctx);
    const nvn::Procs& nvn = Nvn();

    u64 blend = 0;
    u32 color = 0;
    nvn.BlendStateSetDefaults(&blend);
    nvn.ColorStateSetDefaults(&color);
    for (s32 i = 0; i < 8; ++i) {
        if (((ctx.blendTargets >> i) & 1u) == 0) continue;
        const u8* pTarget = ctx.blend[i];
        nvn.ColorStateSetBlendEnable(&color, i, true);
        nvn.BlendStateSetBlendTarget(&blend, i);
        nvn.BlendStateSetBlendFunc(&blend, pTarget[0], pTarget[2], pTarget[1], pTarget[3]);
        nvn.BlendStateSetBlendEquation(&blend, pTarget[4], pTarget[5]);
        nvn.CommandBufferBindBlendState(pCmd, &blend);
    }
    nvn.ColorStateSetLogicOp(&color, Value(nvn::LogicOp::Copy));
    nvn.CommandBufferBindColorState(pCmd, &color);
    nvn.CommandBufferSetBlendColor(pCmd, reinterpret_cast<const f32*>(ctx.blendColor));

    u32 channels = 0;
    for (s32 i = 0; i < 8; ++i) {
        const u32 mask = static_cast<u32>(ctx.boundChannelMask) >> (4 * i);
        nvn.ChannelMaskStateSetChannelMask(&channels, i, (mask & 1u) != 0, (mask & 2u) != 0, (mask & 4u) != 0,
                                           (mask & 8u) != 0);
    }
    nvn.CommandBufferBindChannelMaskState(pCmd, &channels);

    u64 depth = 0;
    const u32 bothFaces = Value(nvn::Face::FrontAndBack);
    nvn.DepthStencilStateSetDepthTestEnable(&depth, ctx.depthTest != 0);
    nvn.DepthStencilStateSetDepthWriteEnable(&depth, ctx.depthWrite != 0);
    nvn.DepthStencilStateSetDepthFunc(&depth, ctx.depthFunc);
    nvn.DepthStencilStateSetStencilTestEnable(&depth, ctx.stencilTest != 0);
    nvn.DepthStencilStateSetStencilFunc(&depth, bothFaces, ctx.stencil[3]);
    nvn.DepthStencilStateSetStencilOp(&depth, bothFaces, ctx.stencil[0], ctx.stencil[1], ctx.stencil[2]);
    nvn.CommandBufferBindDepthStencilState(pCmd, &depth);
    if (ctx.stencilTest == 1) {
        nvn.CommandBufferSetStencilValueMask(pCmd, bothFaces, static_cast<u32>(ctx.stencilValueMask));
        nvn.CommandBufferSetStencilMask(pCmd, bothFaces, 0xff);
        nvn.CommandBufferSetStencilRef(pCmd, bothFaces, ctx.stencilRef);
    }

    u32 polygon = 0;
    nvn.PolygonStateSetCullFace(&polygon, ctx.cullFace);
    nvn.PolygonStateSetFrontFace(&polygon, Value(nvn::FrontFace::Ccw));
    nvn.PolygonStateSetPolygonMode(&polygon, ctx.polygonMode);
    nvn.PolygonStateSetPolygonOffsetEnables(&polygon, (ctx.polygonOffsetEnables & 1u) != 0 ? 7u : 0u);
    nvn.CommandBufferBindPolygonState(pCmd, &polygon);
    f32 offset[3];
    const u32 offsetWords[3] = {ctx.offsetFactor, ctx.offsetUnits, ctx.offsetClamp};
    std::memcpy(offset, offsetWords, sizeof(offset));
    nvn.CommandBufferSetPolygonOffsetClamp(pCmd, offset[0], offset[1], offset[2]);
    nvn.CommandBufferSetDepthClamp(pCmd, ctx.depthClamp != 0);
}

namespace {

// ---- The record loop --------------------------------------------------------------

u32 GetUnitShapeCount(const ModelUnit& unit) {
    void* pCode = engine::GetVirtual(&unit, kUnitShapeCountSlot);
    if (pCode == engine::GetAddresses().pUnitShapeCount) return unit.shapeCount;
    return Game().unit_shape_count(pCode, &unit);
}

/// The state class of a record: its low bits, and for the pass's state class mask the context's
u8 GetStateClass(const JobContext& ctx, const QueueRecord& record) {
    u32 stateClass = record.state & RecordState::kClassMask;
    if ((ctx.stateClassMask & record.mask) != 0) {
        if (((record.state >> RecordState::kClassAdjustBit) & 1u) == 0) {
            stateClass |= StateClass::kUnadjusted;
        } else {
            stateClass |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
        }
    }
    return static_cast<u8>(stateClass);
}

/// The draws that follow are drawn when the block's slot has passed samples
void BeginConditionalRender(JobContext& ctx, const QueryBlock* pBlock, s32 slot) {
    if (pBlock == reinterpret_cast<const QueryBlock*>(ctx.renderDisabled) && slot == ctx.unkC8) return;
    if (ctx.renderDisabled != 0) SetRenderEnable(ctx);
    s32 index = -1;
    if (pBlock != nullptr) {
        const u64 address = GetReportAddress(*pBlock, static_cast<u32>(slot));
        Nvn().CommandBufferSetRenderEnableConditional(Marked(CommandBufferOf(ctx)), kRenderEnableNotEqual, address);
        index = slot;
    }
    ctx.renderDisabled = reinterpret_cast<u64>(pBlock);
    ctx.unkC8 = index;
}

/// The same by the model's own block, of the previous frames (the near views' bits choose)
void BeginUnitConditionalRender(JobContext& ctx, const QueryBlock* pBlock) {
    if (pBlock == reinterpret_cast<const QueryBlock*>(ctx.renderDisabled) && ctx.unkC8 == 0) return;
    if (ctx.renderDisabled != 0) SetRenderEnable(ctx);
    s32 index = -1;
    if (pBlock != nullptr) {
        if (((pBlock->nearViews >> ctx.viewSlot) & 1u) == 0) return;
        Nvn().CommandBufferSetRenderEnableConditional(Marked(CommandBufferOf(ctx)), kRenderEnableNotEqual,
                                                      GetReportAddress(*pBlock, 0));
        index = 0;
    }
    ctx.renderDisabled = reinterpret_cast<u64>(pBlock);
    ctx.unkC8 = index;
}

void ReportSamples(const JobContext& ctx, QueryBlock& block, u32 slot) {
    u32 index = static_cast<u32>(block.slotsPerRow) * block.row + slot;
    if (index >= block.flagCount) index = 0;
    block.pSlotFlags[static_cast<s32>(index)] |= kQuerySlotIssued;
    void* pCmd = CommandBufferOf(ctx);
    Nvn().CommandBufferReportCounter(Marked(pCmd), kCounterSamplesPassed, GetReportAddress(block, slot));
}

void ResetSamples(const JobContext& ctx) {
    Nvn().CommandBufferResetCounter(Marked(CommandBufferOf(ctx)), kCounterSamplesPassed);
}

using RecordLoop = void (*)(QueueRecord* const* ppRecords, s32 count, JobContext& ctx, u32 itemMask, u32 subIndex,
                            u32 drawFlags, const void* pShapeDraw);

constexpr u32 kDrawFlagClass6c = 0x10;
constexpr u32 kDrawFlagBit33 = 0x200;

/// The records' draws, for one value of the job mask
template <u32 Mask>
void RunRecords(QueueRecord* const* ppRecords, s32 count, JobContext& ctx, u32 itemMask, u32 subIndex, u32 drawFlags,
                const void* pShapeDraw) {
    PassShapeDraw event;
    if constexpr ((Mask & JobMask::kFunction) != 0) {
        event.pContext = &ctx;
        event.count = count;
        event.index = -1;
        Invoke(pShapeDraw, &event);
    }
    for (s32 i = 0; i < count; ++i) {
        const QueueRecord& record = *ppRecords[i];
        if ((record.mask & itemMask) == 0) continue;
        if constexpr ((Mask & JobMask::kUnk0c) != 0) {
            if (record.subIndex != subIndex) continue;
        }
        const u8 group = (record.state >> RecordState::kGroupBit) & 1u;
        if (group != ctx.stateGroup) {
            ctx.stateGroup = group;
            BindStateGroup(ctx);
        }
        const u8 stateClass = GetStateClass(ctx, record);
        if (stateClass != ctx.stateClass) BindStateClass(ctx, stateClass);

        const auto& item = *reinterpret_cast<const SetupShapeItem*>(record.pItem);
        const auto& unit = *reinterpret_cast<const ModelUnit*>(item.pModel);

        // (the engine asks for the model's shape count in every loop; it has no effect where nothing uses it)
        QueryBlock* pBlock = nullptr;
        u32 slot = 0;
        u32 secondSlot = 0;
        bool counts = false;
        if constexpr ((Mask & (JobMask::kSel20 | JobMask::kSel40 | JobMask::kSel80)) != 0) {
            const u32 view = ctx.viewSlot;
            const InstanceViewRecord& viewRecord = unit.pLodBlocks[view].record;
            pBlock = viewRecord.pQueryBlock;
            slot = item.shapeIndex + GetUnitShapeCount(unit) * view;
            secondSlot = viewRecord.querySlotCount + slot;
            counts = pBlock != nullptr && unit.pInstanceSet == nullptr;
        }
        if constexpr ((Mask & JobMask::kSel40) != 0) {
            if (counts) ResetSamples(ctx);
        }
        if constexpr ((Mask & JobMask::kSel80) != 0) {
            if (counts) {
                ResetSamples(ctx);
                pBlock->slotTotal = ctx.rectArea;
            }
        }
        if constexpr ((Mask & JobMask::kSel20) != 0) {
            if ((ctx.stateClassMask & record.mask) != 0) BeginConditionalRender(ctx, pBlock, static_cast<s32>(slot));
        } else if constexpr ((Mask & JobMask::kQueue) != 0) {
            if ((ctx.pPass->queueFlags & 1u) != 0) BeginUnitConditionalRender(ctx, unit.pPreviousQueryBlock);
        }

        u32 itemDrawFlags = drawFlags;
        if constexpr ((Mask & JobMask::kFirstView) != 0) {
            if ((ctx.unk6c & record.mask) != 0) itemDrawFlags |= kDrawFlagClass6c;
        }
        if constexpr ((Mask & JobMask::kPassBit33) != 0) itemDrawFlags |= kDrawFlagBit33;
        const u32 lod = (record.state >> RecordState::kLodShift) & RecordState::kLodMask;
        if constexpr ((Mask & JobMask::kFunction) != 0) {
            event.pItem = &item;
            event.lod = lod;
            event.phase = PassShapeDraw::Phase::BeforeItem;
            event.index = i;
            Invoke(pShapeDraw, &event);
        }
        void* pDraw = engine::GetVirtual(&item, kDrawSlot);
        if (pDraw == engine::GetAddresses().pDrawShapeItem) {
            DrawShapeItem(item, ctx, lod, itemDrawFlags);
        } else {
            Game().shape_item_draw(pDraw, &item, &ctx, lod, itemDrawFlags);
        }
        if constexpr ((Mask & JobMask::kSel40) != 0) {
            if (counts && unit.pInstanceSet == nullptr) ReportSamples(ctx, *pBlock, slot);
        }
        if constexpr ((Mask & JobMask::kSel80) != 0) {
            if (counts && unit.pInstanceSet == nullptr) ReportSamples(ctx, *pBlock, secondSlot);
        }
        if constexpr ((Mask & JobMask::kFunction) != 0) {
            event.phase = PassShapeDraw::Phase::AfterItem;
            Invoke(pShapeDraw, &event);
        }
    }
    if constexpr ((Mask & JobMask::kFunction) != 0) {
        event.pItem = nullptr;
        event.phase = PassShapeDraw::Phase::End;
        event.index = count;
        Invoke(pShapeDraw, &event);
    }
}

struct RecordLoops {
    RecordLoop loops[0x100];
};

template <u32... Masks>
constexpr RecordLoops MakeRecordLoops(std::integer_sequence<u32, Masks...>) {
    return RecordLoops{{&RunRecords<Masks>...}};
}

constexpr RecordLoops kRecordLoops = MakeRecordLoops(std::make_integer_sequence<u32, 0x100>{});

// ---- A job's set-up and draws -------------------------------------------------------

struct JobDraw {
    u32 mask = 0;
    u32 drawFlags = 0;
};

/// The record loop of a key's draws and the items' draw flags
JobDraw CalcJobDraw(JobContext& ctx, JobPass& pass, const RenderPassKey& key, const RenderQueue& queue) {
    const u64 word = ctx.passWord;
    JobDraw draw;
    if ((pass.flags & RmViewRecord::Flag_NoQueueBuildA) == 0) {
        draw.drawFlags = SubmeshPathFlag::kOccluder;
        if ((word & Word::OccluderOnly) == 0) draw.drawFlags |= SubmeshPathFlag::kPerSubmesh;
        if (static_cast<s32>(ctx.viewIndex) == pass.mainViewIndex) draw.drawFlags |= SubmeshPathFlag::kViewList;
    }
    void* pCmd = CommandBufferOf(ctx);
    Nvn().CommandBufferSetLineWidth(pCmd, pass.lineWidth);
    Nvn().CommandBufferSetPointSize(pCmd, pass.pointSize);

    if ((word & Word::GateA) != 0) {
        draw.drawFlags |= SubmeshPathFlag::kGateA;
        if (pass.firstView == -1) pass.firstView = static_cast<s8>(key.viewIndex);
    }
    if (static_cast<s32>(key.viewIndex) == pass.firstView && (word & Word::FirstView) != 0) {
        draw.mask |= JobMask::kFirstView;
    }
    if ((word & Word::Bit33) != 0) draw.mask |= JobMask::kPassBit33;

    u32 selected = 0;
    if ((pass.flags & RmViewRecord::Flag_Option6a0) != 0) {
        if ((word & Word::Sel40) != 0) {
            draw.mask |= JobMask::kSel40;
            selected |= ContextFlag::kMaskSel40;
        }
        if ((word & Word::Sel20) != 0) {
            draw.mask |= JobMask::kSel20;
            selected |= ContextFlag::kMaskSel20;
        }
    }
    if ((pass.flags & RmViewRecord::Flag_Option6c0) != 0 && (word & Word::Sel80) != 0) {
        draw.mask |= JobMask::kSel80;
        selected |= ContextFlag::kMaskSel80;
    }
    ctx.flags = (ctx.flags & ~ContextFlag::kMaskSels) | selected;

    if ((word & Word::QueueMask) != 0) {
        if ((pass.queueFlags & PassQueueFlag::kForceMaskQueue) != 0 || (queue.flags & QueueFlag::kMaskQueue) != 0) {
            draw.mask |= JobMask::kQueue;
        }
    }
    if (key.unk0c != RenderPassKey::NoUnk0c) draw.mask |= JobMask::kUnk0c;
    if (IsBound(&key.perShapeDraw)) draw.mask |= JobMask::kFunction;
    return draw;
}

/// Draws a key's records of the range into the holder's command buffer; the context holds what they counted
void DrawRecords(JobContext& ctx, RenderQueue& queue, RecordingHolder& holder, const RenderPassKey& key, JobPass& pass,
                 const RenderJobRange& range, bool flag80, PassInlineArg* pInlineArg) {
    JobContextInputs inputs;
    inputs.job = reinterpret_cast<u64>(&holder);
    inputs.unkC0 = reinterpret_cast<u64>(pInlineArg);
    inputs.pSlots = GetObject<const ArenaSlot>(engine::GetAddresses().pArenaSlots);
    inputs.coreIndex = Game().worker_index();
    inputs.sizeCoreIndex = Game().worker_index();
    inputs.flag80 = flag80;
    SetupJobContext(ctx, pass, key, inputs);
    NotifyObserver(ctx, pass, ObserverEvent::Begin, nullptr);

    const JobDraw draw = CalcJobDraw(ctx, pass, key, queue);
    const s32 count = range.count == RenderJobRange::ToEnd ? queue.recordCount - range.start : range.count;
    kRecordLoops.loops[draw.mask](queue.ppRecords + range.start, count, ctx, key.itemMask, key.unk0c, draw.drawFlags,
                                  &key.perShapeDraw);
    NotifyObserver(ctx, pass, ObserverEvent::End, nullptr);
}

/// The command buffer's state as the next draws expect it
void EndRecords(JobContext& ctx) {
    EndConditionalRender(ctx);
    if (ctx.geometryMode != 0) {
        ctx.geometryMode = 0;
        Nvn().CommandBufferSetGeometryProcessingMode(CommandBufferOf(ctx), 0);
    }
}

// ---- An item's draw -------------------------------------------------------------------

void SetGeometryMode(JobContext& ctx, const agl::ShapeResource& shape) {
    const u8 mode = shape.geometryMode;
    if (mode == ctx.geometryMode) return;
    ctx.geometryMode = mode;
    Nvn().CommandBufferSetGeometryProcessingMode(CommandBufferOf(ctx), mode);
    if (mode == GeometryMode::kMode1) {
        ctx.flags |= ContextBits::MeshShaders;
    } else {
        ctx.flags &= ~ContextBits::MeshShaders;
    }
}

constexpr u8 kMeshKindIndexed = 0;
constexpr u8 kMeshKindTasks = 1;
constexpr u8 kMeshKindTaskGroups = 2;

s32 DrawWholeShape(const SetupShapeItem& item, const agl::ShapeResource& shape, const JobContext& ctx, u32 lod) {
    void* pCmd = CommandBufferOf(ctx);
    const ShapeLodCommands& commands = static_cast<const ShapeLodCommands*>(shape.pLodDrawLists)[lod];
    const s32 instances = std::max<s32>(item.instanceCount, 1);
    if (item.instanceCount < 2 && (commands.flags & ShapeLodCommands::Flag_Valid) != 0 &&
        (ctx.flags & ContextBits::PrecompiledLists) != 0) {
        Nvn().CommandBufferCallCommands(Marked(pCmd), 1, &commands.handle);
    } else if (shape.meshKind == kMeshKindIndexed) {
        const LodMesh& mesh = static_cast<const nn::g3d::ResShape*>(shape.pFshp)->pMeshArray[lod];
        nn::gfx::CommandBuffer cmd = MakeDrawCommandBuffer(ctx);
        DrawMeshSubmeshRange(mesh, &cmd, 0, mesh.submeshCount, instances, 0, GetIndexAddress(mesh));
    } else if (shape.meshKind == kMeshKindTaskGroups) {
        Nvn().CommandBufferDrawMeshTasks(pCmd, 0, (shape.meshTaskCount + 0x1fu) >> 5);
    } else if (shape.meshKind == kMeshKindTasks) {
        Nvn().CommandBufferDrawMeshTasks(pCmd, 0, shape.meshTaskCount);
    }
    return commands.triangleCount;
}

s32 DrawRuns(const SubmeshRun* pRuns, const nn::g3d::ResShape& resource, const JobContext& ctx) {
    nn::gfx::CommandBuffer cmd = MakeDrawCommandBuffer(ctx);
    s32 triangles = 0;
    for (const SubmeshRun* pRun = pRuns; pRun->count != 0; ++pRun) {
        const LodMesh& mesh = resource.pMeshArray[pRun->lod];
        triangles += DrawMeshSubmeshRangeTris(mesh, &cmd, pRun->first, pRun->count, 1, 1, GetIndexAddress(mesh));
    }
    return triangles;
}

/// The submeshes the view's cull chose, and with a second list those in both
s32 DrawViewRuns(const ItemSubmeshRuns& list, const nn::g3d::ResShape& resource, const JobContext& ctx, u32 lod) {
    if (list.pSecondRuns == nullptr) return DrawRuns(list.pRuns, resource, ctx);
    const s32 bound = GetRunListIntersectBound(resource.meshCount, resource.pMeshArray[lod].submeshCount);
    if (static_cast<u64>(static_cast<s64>(bound) * static_cast<s64>(sizeof(SubmeshRun))) > ctx.scratchSize) return 0;
    auto* pRuns = reinterpret_cast<SubmeshRun*>(ctx.scratch);
    IntersectSubmeshRunLists(pRuns, list.pRuns, list.pSecondRuns);
    return DrawRuns(pRuns, resource, ctx);
}

/// The submeshes the view's volume has, and that its occluder does not hide
s32 DrawVisibleRuns(const SetupShapeItem& item, const JobContext& ctx, u32 lod, u32 path) {
    const JobPassView& view = ctx.pPass->pViews[ctx.viewIndex];
    const auto& unit = *reinterpret_cast<const ModelUnit*>(item.pModel);
    const nn::g3d::ShapeObj& shape = unit.pShapeEntries[item.shapeIndex];
    const nn::gfx::GpuAddress indices = GetIndexAddress(shape.GetResource()->pMeshArray[lod]);
    nn::gfx::CommandBuffer cmd = MakeDrawCommandBuffer(ctx);
    if ((path & SubmeshPathFlag::kOccluder) == 0 || ctx.pOccluder == nullptr) {
        return DrawVisibleSubmeshRuns(&cmd, view.cullVolume, shape, lod, indices);
    }
    return DrawUnoccludedSubmeshRuns(&cmd, view.cullVolume, *ctx.pOccluder, ctx.occluderIndexThreshold, shape, lod, indices);
}

// ---- A job's command list -----------------------------------------------------------------

/// The key's record of the queue, made when the queue has none
PassKeyRecord& GetKeyRecord(RenderQueue& queue, const RenderPassKey& key) {
    constexpr usize kMatchedBytes = 0x70;
    const u32 checksum = CalcPassKeyChecksum(key);
    Game().lock_mutex(queue.keyMutex);
    PassKeyRecord* pRecord = nullptr;
    for (s32 i = 0; i < queue.keyRecordCount; ++i) {
        PassKeyRecord& record = queue.pKeyRecords[static_cast<u32>(i) < queue.keyRecordCapacity ? i : 0];
        if (record.checksum != checksum || std::memcmp(record.key, &key, kMatchedBytes) != 0) continue;
        pRecord = &record;
        break;
    }
    if (pRecord == nullptr) {
        const u32 index = static_cast<u32>(queue.keyRecordCount);
        queue.keyRecordCount += 1;
        pRecord = &queue.pKeyRecords[index < queue.keyRecordCapacity ? index : 0];
        pRecord->checksum = checksum;
        std::memcpy(static_cast<void*>(pRecord), &key, sizeof(RenderPassKey));
        // (the copy ends where the checksum is)
        pRecord->jobCount = 0;
        pRecord->outValue = 0;
    }
    Game().unlock_mutex(queue.keyMutex);
    return *pRecord;
}

/// Takes the rest of an arena's command and control memory for the list
void TakeMemory(RenderCommandPool& pool, RenderCommandList& list, const RecordingHolder& holder) {
    Game().lock_mutex(pool.mutex);
    const u8 arenaIndex =
        (pool.flags & RenderCommandPool::Flag_FreestArena) != 0 ? pool.FindFreestArena() : holder.arenaIndex;
    list.arena = arenaIndex;
    list.commandFrame = pool.commandFrame;
    list.controlFrame = pool.controlFrame;
    const RenderCommandArena& arena = pool.GetArena(arenaIndex);
    RenderCommandMemory& command = arena.GetCommand(list.commandFrame);
    RenderControlMemory& control = arena.GetControl(list.controlFrame);
    const u32 commandUsed = command.used;
    const u32 controlUsed = control.used;
    command.free = 0;
    control.free = 0;
    Game().unlock_mutex(pool.mutex);

    constexpr u32 kMaxCommandSize = 0x2000000;
    list.commandOffset = 0;
    list.unk10 = 0;
    list.pCommandPool = nullptr;
    list.unk20 = 0;
    if (arena.commandSize != 0) {
        list.commandOffset = command.offset + commandUsed;
        list.unk10 = command.unk08;
        list.pCommandPool = command.pPool;
        list.unk20 = command.unk18;
    }
    u32 commandSize = std::min(arena.commandSize - commandUsed, kMaxCommandSize);
    if (list.pCommandPool == nullptr) commandSize = 0;
    list.commandSize = commandSize;
    list.commandUsed = 0;
    list.flags &= static_cast<u8>(~(RenderCommandList::Flag_Recorded | RenderCommandList::Flag_Ended));
    if (list.controlUsed != 0) list.flags |= RenderCommandList::Flag_Recorded;
    if (control.pBase != nullptr && arena.controlSize != controlUsed) {
        list.flags |= RenderCommandList::Flag_HasControl;
        list.pControl = control.pBase + controlUsed;
        list.controlSize = arena.controlSize - controlUsed;
        list.controlUsed = 0;
    }
}

/// Gives the arena back what the list did not use
void ReturnMemory(RenderCommandPool& pool, const RenderCommandList& list) {
    const RenderCommandArena& arena = pool.GetArena(list.arena);
    RenderCommandMemory& command = arena.GetCommand(list.commandFrame);
    RenderControlMemory& control = arena.GetControl(list.controlFrame);
    const u32 commandUsed = list.commandUsed;
    Game().lock_mutex(pool.mutex);
    command.used = (commandUsed + command.used + 3u) & ~3u;
    command.free = arena.commandSize - command.used;
    control.used = (control.used + list.controlUsed + 7u) & ~7u;
    control.free = arena.controlSize - control.used;
    Game().unlock_mutex(pool.mutex);
}

void BeginList(RenderCommandList& list, RecordingHolder& holder, const PassKeyRecord& keyRecord) {
    const nvn::Procs& nvn = Nvn();
    constexpr u32 kMinCommandSize = 0x200;

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    list.pHolder = &holder;
    holder.pList = &list;
    holder.pFirstList = &list;
    holder.unk180 = 0xffff;

    list.commandUsed = 0;
    const u32 controlUsed = list.controlUsed;
    list.controlUsed = 0;
    list.flags &= static_cast<u8>(~(RenderCommandList::Flag_Recorded | RenderCommandList::Flag_Ended));
    if (controlUsed != 0) list.flags |= RenderCommandList::Flag_Recorded;

    holder.pCommandBuffer = holder.ownCommandBuffer;
    void* pCmd = holder.pCommandBuffer;
    nvn.CommandBufferInitialize(pCmd, GetObject<GraphicsDevice>(engine::GetAddresses().pGraphicsDevice)->pNvnDevice);
    __atomic_fetch_add(&GetObject<RenderManager>(engine::GetAddresses().pRenderManager)->recordingCount, 1, __ATOMIC_RELAXED);
    nvn.CommandBufferAddControlMemory(pCmd, list.pControl, list.controlSize);
    nvn.CommandBufferAddCommandMemory(pCmd, list.pCommandPool, list.commandOffset,
                                      std::max(list.commandSize, kMinCommandSize));
    Game().name_job_list(&keyRecord);
    nvn.CommandBufferBeginRecording(Marked(pCmd));
    if ((GetObject<RecordOptions>(engine::GetAddresses().pRecordOptions)->flags & RecordOptions::Flag_MemoryCallback) != 0) {
        nvn.CommandBufferSetMemoryCallback(pCmd, engine::GetAddresses().pMemoryCallback);
        nvn.CommandBufferSetMemoryCallbackData(pCmd, &list);
        if ((list.flags & RenderCommandList::Flag_NoMemoryCallback) != 0) {
            nvn.CommandBufferSetCommandMemoryCallbackEnabled(pCmd, false);
        }
    }
    holder.pName = list.pName;
    holder.savedFlags |= RecordingHolder::Flag_Recording;
    holder.stateFlags |= RecordingHolder::Flag_Recording;
    list.flags |= RenderCommandList::Flag_Recording;
}

void EndList(RenderCommandList& list) {
    const nvn::Procs& nvn = Nvn();
    RecordingHolder& holder = *list.pHolder;
    if ((holder.savedFlags & 3u) != 0) {
        const u8 saved = holder.savedFlags;
        holder.savedFlags = saved & static_cast<u8>(~RecordingHolder::Flag_Recording);
        holder.stateFlags &= static_cast<u8>(~RecordingHolder::Flag_Recording);
        if ((saved & 1u) != 0) holder.stateFlags |= RecordingHolder::Flag_Recording;
    }
    void* pCmd = holder.pCommandBuffer;
    list.handle = nvn.CommandBufferEndRecording(pCmd);
    list.controlUsed = static_cast<u32>(nvn.CommandBufferGetControlMemoryUsed(pCmd));
    const u64 commandUsed = nvn.CommandBufferGetCommandMemoryUsed(pCmd);
    list.commandUsed = static_cast<u32>(commandUsed);
    list.flags &= static_cast<u8>(~RenderCommandList::Flag_Recorded);
    if (commandUsed != 0 || list.controlUsed != 0) list.flags |= RenderCommandList::Flag_Recorded;
    nvn.CommandBufferFinalize(pCmd);
    __atomic_fetch_sub(&GetObject<RenderManager>(engine::GetAddresses().pRenderManager)->recordingCount, 1, __ATOMIC_RELAXED);

    if (list.pCommandPool != nullptr &&
        (nvn.MemoryPoolGetFlags(list.pCommandPool) & nvn::MemoryPoolFlags_CpuCached) != 0) {
        constexpr u64 kLineMask = 0x3f;
        const u64 first = list.commandOffset & ~kLineMask;
        const u64 end = (list.commandOffset + list.commandUsed + kLineMask) & ~kLineMask;
        nvn.MemoryPoolFlushMappedRange(list.pCommandPool, first, end - first);
    }
    list.flags &= static_cast<u8>(~RenderCommandList::Flag_Recording);
    list.flags |= RenderCommandList::Flag_Ended;
}

/// A float as the engine converts it: towards zero, held to the range
s32 ToU32(f32 value) {
    if (!(value > 0.0f)) return 0;
    if (value >= 4294967296.0f) return -1;
    return static_cast<s32>(static_cast<u32>(value));
}

/// The key's viewport, its scissor the same: turned by the target's rotation (agl's viewport bounds)
void SetKeyViewport(const RenderPassKey& key, const RecordingHolder& holder) {
    void* pCmd = holder.pCommandBuffer;
    const agl::ViewportBounds& bounds = key.viewport.bounds;
    if (!(bounds.x0 < bounds.x1) || !(bounds.y0 < bounds.y1)) return;
    const f32 width = bounds.x1 - bounds.x0;
    const f32 height = bounds.y1 - bounds.y0;
    f32 x = bounds.x0;
    f32 y = bounds.y0;
    switch (bounds.mode) {
        case 1:
            y = height - bounds.x1;
            x = bounds.y0;
            break;
        case 2:
            x = width - bounds.y1;
            y = bounds.x0;
            break;
        case 3:
            x = -bounds.x0;
            y = -bounds.y0;
            break;
        case 4:
            x = -bounds.x0;
            break;
        case 5:
            y = -bounds.y0;
            break;
        default:
            break;
    }
    f32 spanX = bounds.x1 - bounds.x0;
    f32 spanY = bounds.y1 - bounds.y0;
    if (bounds.mode == 1 || bounds.mode == 2) std::swap(spanX, spanY);

    const f32 targetWidth = key.scissor[2] - key.scissor[0];
    const f32 targetHeight = key.scissor[3] - key.scissor[1];
    const f32 left = x * targetWidth / width + key.scissor[0];
    const f32 bottom = std::fma(key.scissor[1], -2.0f, key.scissor[3]) - y * targetHeight / height;
    const f32 top = bottom - spanY * targetHeight / height;
    const s32 left32 = static_cast<s32>(left);
    const s32 top32 = static_cast<s32>(top);
    const s32 width32 = ToU32((left - static_cast<f32>(left32)) + spanX * targetWidth / width);
    const s32 height32 = ToU32(bottom - static_cast<f32>(top32));
    Nvn().CommandBufferSetScissor(pCmd, left32, top32, width32, height32);
    Nvn().CommandBufferSetViewport(pCmd, left32, top32, width32, height32);
    Nvn().CommandBufferSetDepthRange(pCmd, bounds.depthNear, bounds.depthFar);
    Game().job_viewport_set(&holder);
}

}  // namespace

const u64* RenderReportRing::Take() {
    const u32 taken = __atomic_fetch_add(&next, 1, __ATOMIC_RELAXED);
    const u32 turns = count != 0 ? taken / count : 0;
    return &pEntries[static_cast<s32>(taken - turns * count)].address;
}

u8 RenderCommandPool::FindFreestArena() const {
    s32 freest = -1;
    u32 room = 0;
    for (s32 i = 0; i < arenaCount; ++i) {
        const u32 free = pArenas[i].GetCommand(commandFrame).free;
        if (free <= room) continue;
        freest = i;
        room = free;
    }
    return static_cast<u8>(freest);
}

bool SetGroupBits(JobContext& ctx, u32 bits) {
    bool changed = false;
    const bool offset = (bits & GroupBits::PolygonOffset) != 0;
    const u8 enables = ctx.polygonOffsetEnables;
    if (((enables & 1u) != 0) != offset || ((enables & 2u) != 0) != offset || ((enables & 4u) != 0) != offset) {
        changed = true;
        ctx.polygonOffsetEnables = static_cast<u8>((enables & 0xfeu) | (offset ? 1u : 0u));
    }

    nvn::Face cull = nvn::Face::None;
    const bool flip = (bits & GroupBits::FlipCull) != 0;
    switch (bits & GroupBits::Cull) {
        case 0:
            cull = nvn::Face::FrontAndBack;
            break;
        case 1:
            cull = flip ? nvn::Face::Front : nvn::Face::Back;
            break;
        case 2:
            cull = flip ? nvn::Face::Back : nvn::Face::Front;
            break;
        default:
            break;
    }
    if (ctx.cullFace != static_cast<u8>(cull)) changed = true;
    ctx.cullFace = static_cast<u8>(cull);

    const u32 polygon = (bits >> 4) & 3u;
    const u8 mode = polygon == 2 ? 0 : polygon == 1 ? 1 : 2;
    if (ctx.polygonMode != mode || ctx.polygonModeLast != mode) changed = true;
    ctx.polygonMode = mode;
    ctx.polygonModeLast = mode;
    return changed;
}

void BindStateGroup(JobContext& ctx) {
    EndConditionalRender(ctx);

    u32 bits = ctx.groupBits;
    if ((ctx.flags & ContextBits::NoCull) != 0) bits |= GroupBits::Cull;
    bits |= ctx.unk3a;

    SetGroupBits(ctx, bits);

    ctx.vertexState = 0;
    ctx.pBoundProgram = nullptr;
    ctx.boundPassBlocks = 0;
    ctx.polygonOffsetMode = 8;
    ctx.stateClass = 0xff;
    ctx.boundEnv = 0xff;
    ctx.viewLocation = ctx.materialLocation = ctx.envLocation = ~0u;
    ctx.passLocations[0] = ctx.passLocations[1] = ~0u;
    ctx.textureTable = ctx.uniformTable = ctx.storageTable = ~0u;
    ctx.materialState = -1;
    ctx.flags &= ~ContextBits::GroupCleared;
}

void BindStateClass(JobContext& ctx, u8 stateClass) {
    const u64 word = ctx.passWord;
    ctx.stateClass = stateClass;
    const bool blendClass = (stateClass & ClassBits::Blend) != 0;
    const bool equalDepth = (stateClass & ClassBits::EqualDepth) != 0;

    ctx.flags &= ~(ContextBits::BlendClass | ContextBits::DefaultDepthWrite);
    if ((word & Word::NoBlendClass) == 0 && blendClass) ctx.flags |= ContextBits::BlendClass;
    if ((word & (Word::DepthWrite | Word::NoDepthWrite)) == 0) ctx.flags |= ContextBits::DefaultDepthWrite;

    const bool reverse = (word & Word::ReverseDepth) != 0;
    const nvn::DepthFunc orEqual = reverse ? nvn::DepthFunc::Gequal : nvn::DepthFunc::Lequal;
    const nvn::DepthFunc strict = reverse ? nvn::DepthFunc::Greater : nvn::DepthFunc::Less;
    nvn::DepthFunc func = equalDepth ? nvn::DepthFunc::Equal : orEqual;
    bool write = !blendClass && !equalDepth;
    if (ctx.passByte == kPassByteDepthOnly) {
        func = ctx.channelMask != 0 ? orEqual : strict;
        write = true;
    } else {
        if (ctx.passByte == kPassByteEqualOnly) {
            func = nvn::DepthFunc::Notequal;
            write = false;
        }
        if (ctx.channelMask == 0) func = strict;
    }
    const bool test = (word & Word::NoDepthTest) == 0;
    if (!test) func = nvn::DepthFunc::Always;
    write = (test && write) || (word & Word::DepthWrite) != 0;
    if ((word & Word::NoDepthWrite) != 0) write = false;

    ctx.blendColor[0] = ctx.blendColorSource[0];
    ctx.blendColor[1] = ctx.blendColorSource[1];
    ctx.boundChannelMask = static_cast<s32>(ctx.channelMask);
    ctx.depthTest = test;
    ctx.depthWrite = write;
    ctx.depthFunc = static_cast<u8>(func);
    ctx.depthClamp = (word & Word::DepthClamp) != 0;
    const bool blends = (word & Word::BlendSources) != 0 || (stateClass & ClassBits::BlendSource) != 0;
    ctx.blendTargets = blends ? ctx.unk61 : 0;
    ctx.blendColor[2] = ctx.blendColorSource[2];
    ctx.blendColor[3] = ctx.blendColorSource[3];

    // (the pass object is the recording's own; the observer may change)
    NotifyObserver(ctx, *const_cast<JobPass*>(ctx.pPass), ObserverEvent::StateClass, &ctx.depthTest);

    u32 mode = blendClass ? 2 : 1;
    if ((stateClass & ClassBits::PolygonOffset3) != 0) mode = 3;
    if (ctx.passByte == kPassByteShadow) mode = ctx.cascade + 4u;
    if (mode != ctx.polygonOffsetMode) {
        ctx.polygonOffsetMode = static_cast<u8>(mode);
        const u32* pOffset = ctx.pPass->polygonOffsets[mode];
        ctx.offsetClamp = 0;
        ctx.offsetFactor = pOffset[1];
        ctx.offsetUnits = pOffset[0];
    }
    if ((word & Word::NoStateWrites) == 0) WriteDrawState(ctx);
    ctx.materialState = -1;
}

void DrawShapeItem(const SetupShapeItem& item, JobContext& ctx, u32 lod, u32 drawFlags) {
    if (((item.lodLimitBits & SetupShapeItem::LodLimitField) >> SetupShapeItem::LodLimitShift) <= lod) return;
    const auto& shape = *reinterpret_cast<const agl::ShapeResource*>(item.pShape);
    SetGeometryMode(ctx, shape);
    void* pCmd = CommandBufferOf(ctx);
    if (!BindMaterial(ctx, item)) return;

    if ((drawFlags & item.pathFlags & SubmeshPathFlag::kGateA) != 0) {
        if (!BindIndexStream(*item.pOcclusionQuery, pCmd, ctx.viewSlot, 0)) return;
    }
    if ((item.pathFlags & SubmeshPathFlag::kGateB) != 0) BindBlendShapeBuffers(item, ctx);

    const u32 path = item.pathFlags & drawFlags;
    const auto& resource = *static_cast<const nn::g3d::ResShape*>(shape.pFshp);
    s32 triangles = 0;
    if ((path & SubmeshPathFlag::kNotWholeMesh) == 0) {
        triangles = DrawWholeShape(item, shape, ctx, lod);
    } else if ((path & SubmeshPathFlag::kStoredList) != 0) {
        DrawIndexStream(*item.pOcclusionQuery, pCmd, ctx.viewSlot);
        triangles = static_cast<const ShapeLodCommands*>(shape.pLodDrawLists)[lod].triangleCount;
    } else if ((path & SubmeshPathFlag::kPerSubmesh) != 0) {
        const ItemSubmeshRuns* pList = nullptr;
        if ((path & SubmeshPathFlag::kViewList) != 0 && item.pViewLists != nullptr) {
            pList = &item.pViewLists[ctx.viewSlot];
            if (static_cast<s32>(lod) != static_cast<s8>(pList->lod)) pList = nullptr;
        }
        if (pList != nullptr) {
            triangles = DrawViewRuns(*pList, resource, ctx, lod);
        } else {
            triangles = DrawVisibleRuns(item, ctx, lod, path);
        }
    }
    ctx.triangleCount += triangles;
}

void RecordRenderJob(RenderQueue& queue, RecordingHolder& holder, RenderCommandPool& pool, const RenderPassKey& key,
                     JobPass& pass, const RenderJobRange& range, PassInlineArg* pInlineArg) {
    if (queue.recordCount < 1 || (queue.presentMask & key.itemMask) == 0) return;
    if ((pass.flags & RmViewRecord::Flag_NoJobs) != 0) return;

    PassKeyRecord& keyRecord = GetKeyRecord(queue, key);
    const auto& recordKey = *reinterpret_cast<const RenderPassKey*>(keyRecord.key);

    const s32 taken = __atomic_fetch_add(&pool.listsTaken, 1, __ATOMIC_RELAXED);
    RenderCommandList& list = pool.GetList(taken);
    TakeMemory(pool, list, holder);
    list.order = range.start;
    list.unk60 = 0;
    list.pName = recordKey.pName;
    list.flags &= static_cast<u8>(~RenderCommandList::Flag_Unk4);
    list.pBeginTime = nullptr;
    list.pBeginCounter = nullptr;
    list.pEndCounter = nullptr;
    if (pool.pReports != nullptr) {
        list.pBeginTime = pool.pReports->beginTime.Take();
        list.pBeginCounter = pool.pReports->beginCounter.Take();
        list.pEndCounter = pool.pReports->endCounter.Take();
    }

    BeginList(list, holder, keyRecord);
    if ((pool.recordFlags & RenderCommandPool::Flag_KeepRecordingMode) == 0) {
        Nvn().CommandBufferSetRecordingMode(holder.ownCommandBuffer, 0);
        holder.recordingMode = 0;
    }
    const bool reports = (pool.recordFlags & RenderCommandPool::Flag_NoReports) == 0;
    if (reports && list.pBeginTime != nullptr) {
        Nvn().CommandBufferReportCounter(holder.pCommandBuffer, kCounterTimestampTop, *list.pBeginTime);
    }
    if (reports && list.pBeginCounter != nullptr) {
        Nvn().CommandBufferReportCounter(holder.pCommandBuffer, kCounterTimestamp, *list.pBeginCounter);
    }
    SetKeyViewport(recordKey, holder);

    JobContext ctx;
    DrawRecords(ctx, queue, holder, recordKey, pass, range, true, pInlineArg);
    EndRecords(ctx);
    __atomic_fetch_add(&keyRecord.outValue, static_cast<u32>(ctx.triangleCount), __ATOMIC_RELAXED);

    RenderCommandList& ended = pool.GetList(taken);
    if ((pool.recordFlags & RenderCommandPool::Flag_NoReports) == 0 && ended.pEndCounter != nullptr) {
        Nvn().CommandBufferReportCounter(holder.pCommandBuffer, kCounterTimestamp, *ended.pEndCounter);
    }
    EndList(ended);
    ReturnMemory(pool, ended);

    if (holder.pList != nullptr) holder.pList->pHolder = nullptr;
    holder.pList = nullptr;
    holder.pFirstList = nullptr;
    holder.pCommandBuffer = GetObject<GraphicsDevice>(engine::GetAddresses().pGraphicsDevice)->pDefaultCommandBuffer;
    holder.unk180 = 0xffff;
    if ((ended.flags & RenderCommandList::Flag_Recorded) != 0) {
        const s32 index = __atomic_fetch_add(&keyRecord.jobCount, 1, __ATOMIC_RELAXED);
        if (index < static_cast<s32>(keyRecord.jobCapacity)) {
            keyRecord.ppJobs[index] = reinterpret_cast<PassKeyJob*>(&ended);
        }
    }
}

void RecordPassInline(RenderQueue& queue, RecordingHolder& holder, const RenderPassKey& key, JobPass& pass,
                      const RenderJobRange& range, u32 flags, u32* pOutTriangles, PassInlineArg* pInlineArg) {
    JobContext ctx;
    DrawRecords(ctx, queue, holder, key, pass, range, (flags & 1u) != 0, pInlineArg);
    if (pOutTriangles != nullptr) *pOutTriangles = static_cast<u32>(ctx.triangleCount);
    EndRecords(ctx);
}

}  // namespace gsys
