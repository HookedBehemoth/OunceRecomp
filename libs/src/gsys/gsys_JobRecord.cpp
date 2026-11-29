#include "gsys/gsys_JobRecord.h"

#include <cstdint>
#include <cstring>

namespace gsys {

namespace {

constexpr s32 kReportSlotShift = 5;
constexpr s64 kRunBytes = 6;

u32 FloatToU32Trunc(f32 x) {
    if (!(x > -1.0f)) return 0u;
    if (x >= 4294967296.0f) return 0xffffffffu;
    return x < 0.0f ? 0u : static_cast<u32>(x);
}

f32 F32FromBits(u32 u) {
    f32 f = 0.0f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

u32 BitsFromF32(f32 f) {
    u32 u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

u64 ViewAddress(const JobPass& p, u64 index) {
    return reinterpret_cast<u64>(p.pViews) + 0x480ull * index;
}

JobPassView& ViewAt(u64 address) {
    return *reinterpret_cast<JobPassView*>(static_cast<std::uintptr_t>(address));
}

inline nn::gfx::CommandBuffer* CmdOf(const JobDrawContext& ctx) {
    return ctx.pJob ? ctx.pJob->pCommandBuffer : nullptr;
}

s32 DrawWholeMesh(const JobDrawContext& ctx, const JobShapeItem& item, u32 lod) {
    const JobShapeResource& shape = *item.pShape;
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const u32 count = item.instanceCount;
    const s32 instances = static_cast<s32>(count > 1u ? count : 1u);
    bool listed = false;
    if (!(count > 1u)) {
        const JobLodDrawList& list = shape.pLodDrawLists[lod];
        if ((list.flags & JobLodDrawList::kValid) != 0 && ((ctx.flags >> ContextFlag::kPrecompiledListsBit) & 1u) != 0) {
            if (pCmd) pCmd->CallCommands(&list.commandList);
            listed = true;
        }
    }
    if (!listed) {
        const JobMeshKind kind = shape.meshKind;
        if (kind == JobMeshKind::kIndexed) {
            const LodMesh& mesh = shape.pFshp->pLodMeshes[lod];
            DrawMeshSubmeshRange(mesh, pCmd, 0, mesh.submeshCount, instances, 0,
                                 nn::gfx::GpuAddress{reinterpret_cast<u64>(mesh.pIndexBuffer)});
        } else if (kind == JobMeshKind::kMeshTaskGroups) {
            if (pCmd) pCmd->DrawMeshTasks(0, (shape.meshTaskCount + 0x1fu) >> 5);
        } else if (kind == JobMeshKind::kMeshTasks) {
            if (pCmd) pCmd->DrawMeshTasks(0, shape.meshTaskCount);
        }
    }
    return shape.pLodDrawLists[lod].triangleCount;
}

s32 DrawViewSubmeshList(const JobDrawContext& ctx, const JobViewSubmeshList& list, const JobShapeResource& shape,
                        u32 lod) {
    const JobShapeFshp& fshp = *shape.pFshp;
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const SubmeshRun* pRuns = list.pRuns;
    s32 triangles = 0;

    if (list.pSecondRuns == nullptr) {
        if (pRuns->count == 0) return 0;
        for (const SubmeshRun* pRun = pRuns; pRun->count != 0; ++pRun) {
            const LodMesh& mesh = fshp.pLodMeshes[pRun->lod];
            triangles += DrawMeshSubmeshRangeTris(mesh, pCmd, pRun->first, pRun->count, 1, 1,
                                                  nn::gfx::GpuAddress{reinterpret_cast<u64>(mesh.pIndexBuffer)});
        }
        return triangles;
    }

    const s32 bound = GetRunListIntersectBound(fshp.lodCount, fshp.pLodMeshes[lod].submeshCount);
    if (!(static_cast<u64>(static_cast<s64>(bound) * kRunBytes) <= static_cast<u64>(ctx.scratchSize))) return 0;
    SubmeshRun* pOut = reinterpret_cast<SubmeshRun*>(ctx.pScratch);
    IntersectSubmeshRunLists(pOut, pRuns, list.pSecondRuns);
    if (pOut->count == 0) return 0;
    for (const SubmeshRun* pRun = pOut; pRun->count != 0; ++pRun) {
        const LodMesh& mesh = fshp.pLodMeshes[pRun->lod];
        triangles += DrawMeshSubmeshRangeTris(mesh, pCmd, pRun->first, pRun->count, 1, 1,
                                              nn::gfx::GpuAddress{reinterpret_cast<u64>(mesh.pIndexBuffer)});
    }
    return triangles;
}

void QueryReportWrite(const JobDrawContext& ctx, JobViewBlockList* pBlocks, const JobDrawModel& model, u32 perView,
                      u32 view, u32 shapeIndex, u32 base) {
    if (pBlocks == nullptr || model.unk48 != 0) return;
    const u32 index = perView * view + shapeIndex + base;
    u32 dirty = static_cast<u32>(pBlocks->unk0c) * pBlocks->unk0f + index;
    if (!(dirty < pBlocks->dirtyCount)) dirty = 0;
    pBlocks->pDirty[static_cast<s64>(static_cast<s32>(dirty))] |= JobViewBlockList::kDirty;
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const u64 addr = pBlocks->GetBufferAddress();
    const u32 slot = static_cast<u32>(pBlocks->unk0c) * pBlocks->unk0f + index;
    if (pCmd) pCmd->ReportCounter(addr + (static_cast<u64>(slot) << kReportSlotShift));
}

// ---- Plain clone state binds ------------------------------------------------

namespace StateWord {
constexpr u64 kDepthWriteOn = 1u << 2;
constexpr u64 kNoDepthWrite = 1u << 3;
constexpr u64 kDepthWriteBits = kDepthWriteOn | kNoDepthWrite;
constexpr s32 kDepthWriteOnBit = 2;
constexpr s32 kDepthClampBit = 4;
constexpr s32 kNoDepthTestBit = 5;
constexpr u64 kNoDepthTest = 1u << kNoDepthTestBit;
constexpr s32 kReverseDepthBit = 6;
constexpr u64 kBlendSources = 0x1f000;
constexpr u64 kNoClassBit0 = 1u << 18;
}  // namespace StateWord

namespace ClassBit {
constexpr u32 kClassBit0Source = 0x6;
constexpr u32 kNotDefaultDepthWrite = 0xffffff86u;
constexpr u32 kBlendSources = 0x46;
constexpr s32 kOffsetMode3Bit = 3;
constexpr s32 kEqualDepthBit = 31;
}  // namespace ClassBit

namespace BindFlag {
constexpr u32 kClassBit0 = 1u << 0;
constexpr u32 kClassBit1 = 1u << 1;
constexpr u32 kClassBits = kClassBit0 | kClassBit1;
constexpr s32 kNoCullBit = 9;
constexpr u32 kGroupCleared = 0xb000;
}  // namespace BindFlag

namespace GroupBit {
constexpr u32 kCullBits = 0x3;
constexpr u32 kOffset = 0x4;
constexpr s32 kOffsetBit = 2;
constexpr u32 kFlipCull = 0x8;
constexpr s32 kPolygonModeShift = 4;
constexpr u32 kPolygonModeMask = 0x3;
}  // namespace GroupBit

void ObserverStateClassEvent(const JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                             const JobObserverDefaults& defaults) {
    const JobPassObserver& obs = pass.observer;
    const u64 enabled = obs.enabledFunction;
    if (enabled == defaults.noObserver) return;
    if (enabled != defaults.alwaysEnabled) {
        if (!obs.IsEnabled()) return;
    }
    JobObserverEvent event{};
    event.pPass = ctx.pPass;
    event.pPass2 = nullptr;
    event.pContext = &ctx;
    event.pHolder = ctx.pJob;
    event.kind = 2;
    event.passKind = sb.passKind;
    event.pState = &sb.depthTest;

    const u64 notify = obs.notifyFunction;
    if (notify != defaults.defaultNotify) {
        obs.Notify(event);
        return;
    }
    if (obs.pTarget == nullptr) return;
    const s64 adjust = obs.memberAdjust;
    u64 fn = obs.memberFunction;
    const u64 isVirtual = static_cast<u64>(adjust) & 1u;
    if ((isVirtual | fn) == 0) return;
    if (isVirtual) fn = obs.memberVfunction;
    if (fn == defaults.noMember) return;
    obs.InvokeMember(event);
}

void BindStateGroupPlain(JobDrawContext& ctx, JobStateBindContext& sb, u32 group) {
    const s32 c8 = sb.unkC8;
    const u64 disabled = sb.renderDisabled;
    ctx.stateGroup = static_cast<s8>(static_cast<u8>(group));
    u32 nothing = c8 == 0 ? 1u : 0u;
    if (disabled != 0) nothing = 0;
    if ((nothing & 1u) == 0) {
        if (disabled != 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetRenderEnable(true);
        }
        sb.renderDisabled = 0;
        sb.unkC8 = -1;
    }
    u32 bits = sb.groupBits;
    const u32 flags = ctx.flags;
    if (((flags >> BindFlag::kNoCullBit) & 1u) != 0) bits |= GroupBit::kCullBits;
    bits |= sb.unk3a;
    const u32 offset = bits & GroupBit::kOffset;
    const u32 enables = sb.polygonOffsetEnables;
    bool update = ((enables ^ (offset >> GroupBit::kOffsetBit)) & 1u) != 0;
    if (!update) update = ((static_cast<u32>(offset != 0) ^ ((enables & 2u) >> 1)) & 1u) != 0;
    if (!update) update = static_cast<u32>(offset != 0) != ((enables & 4u) >> 2);
    if (update) sb.polygonOffsetEnables = static_cast<u8>((enables & 0xfeu) | (offset >> GroupBit::kOffsetBit));

    u32 cull = 0;
    const u32 c = bits & GroupBit::kCullBits;
    if (c == 0) cull = 3;
    else if (c == 3) cull = 0;
    else if (c == 1) cull = (bits & GroupBit::kFlipCull) == 0 ? 2u : 1u;
    else cull = (bits & GroupBit::kFlipCull) != 0 ? 2u : 1u;
    if (cull != sb.cullFace) sb.cullFace = static_cast<u8>(cull);

    const u32 m = (bits >> GroupBit::kPolygonModeShift) & GroupBit::kPolygonModeMask;
    u32 mode = 2;
    if (m == 1) mode = 1;
    else if (m == 2) mode = 0;
    bool same = (mode == sb.polygonModeLast) && (mode == sb.polygonMode);
    if (!same) {
        sb.polygonMode = static_cast<u8>(mode);
        sb.polygonModeLast = static_cast<u8>(mode);
    }

    sb.unkB2 = 0;
    sb.polygonOffsetMode = 8;
    ctx.stateClass = 0xff;
    sb.unk60 = 0xff;
    sb.unkD0 = 0;
    sb.unkD8 = 0;
    sb.unk78[0] = ~0ull;
    sb.unk78[1] = ~0ull;
    sb.unk88[0] = ~0ull;
    sb.unk88[1] = ~0ull;
    sb.unk98 = -1;
    ctx.flags = flags & ~BindFlag::kGroupCleared;
}

void BindStateClassPlain(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                         const JobObserverDefaults& observer, u32 stateClass) {
    const u64 word = ctx.passWord;
    const u32 bit0Source = stateClass & ClassBit::kClassBit0Source;
    ctx.stateClass = static_cast<u8>(stateClass);
    u32 bit0 = bit0Source != 0 ? 1u : 0u;
    if ((word & StateWord::kNoClassBit0) != 0) bit0 = 0;
    const u32 bit1 = (word & StateWord::kDepthWriteBits) != 0 ? 0u : BindFlag::kClassBit1;
    ctx.flags = (bit1 | (ctx.flags & ~BindFlag::kClassBits)) | bit0;

    u32 func = ((word >> StateWord::kReverseDepthBit) & 1u) != 0 ? 7u : 4u;
    u32 write = (stateClass & ClassBit::kNotDefaultDepthWrite) == 0 ? 1u : 0u;
    if (((stateClass >> ClassBit::kEqualDepthBit) & 1u) != 0) func = 3u;
    const u8 passByte = ctx.passByte;
    const u32 channels = sb.channelMask;
    if (passByte == 5u) {
        u32 with = 4u, without = 2u;
        if (((word >> StateWord::kReverseDepthBit) & 1u) != 0) {
            with = 7u;
            without = 5u;
        }
        func = channels == 0 ? without : with;
        write = 1u;
    } else {
        if (passByte == 4u) {
            func = 6u;
            write = 0u;
        }
        func = channels != 0 ? func : 2u;
        if (((word >> StateWord::kReverseDepthBit) & 1u) != 0 && channels == 0) func = 5u;
    }
    if ((word & StateWord::kNoDepthTest) != 0) write = 0u;
    const u32 test = (word & StateWord::kNoDepthTest) == 0 ? 1u : 0u;
    write |= static_cast<u32>((word & StateWord::kDepthWriteOn) >> StateWord::kDepthWriteOnBit);
    sb.depthTest = static_cast<u8>(test);
    if ((word & StateWord::kNoDepthWrite) != 0) write = 0u;
    sb.depthWrite = static_cast<u8>(write);
    if (((word >> StateWord::kNoDepthTestBit) & 1u) != 0) func = 8u;

    const u32 clamp = static_cast<u32>((word >> StateWord::kDepthClampBit) & 1u);
    const bool blendWord = (word & StateWord::kBlendSources) != 0;
    const u8 targets = ctx.unk61;
    sb.boundChannelMask = channels;
    sb.depthFunc = static_cast<u8>(func);
    sb.depthClamp = static_cast<u8>(clamp);
    const bool blend = blendWord || (stateClass & ClassBit::kBlendSources) != 0;
    sb.blendTargets = blend ? targets : 0u;
    for (s32 i = 0; i < 4; ++i) sb.blendColor[i] = sb.blendColorSource[i];

    ObserverStateClassEvent(ctx, sb, pass, observer);

    s32 mode = 0;
    if (passByte == 8u) {
        mode = static_cast<s32>(sb.cascade) + 4;
    } else {
        mode = (bit0Source & 0xffu) != 0 ? 2 : 1;
        if (((stateClass >> ClassBit::kOffsetMode3Bit) & 1u) != 0) mode = 3;
    }
    if (static_cast<u32>(mode) != static_cast<u32>(sb.polygonOffsetMode)) {
        sb.polygonOffsetMode = static_cast<u8>(mode);
        if (pass.pPolygonOffsets) {
            const JobPolygonOffset& o = pass.pPolygonOffsets[mode];
            sb.offsetClamp = 0.0f;
            sb.offsetFactor = o.factor;
            sb.offsetUnits = o.units;
        }
    }
    sb.unk98 = -1;
}

}  // namespace

u64 SetupJobContext(JobContext& c, const JobPass& p, const JobKey& k, const JobContextInputs& in) {
    u64 flags = k.passFlags;
    u32 mode = (static_cast<u32>(flags) >> 20 & 4u) | (static_cast<u32>(flags) >> 16 & 8u);
    const u32 select = ((flags >> 21) & 1u) != 0 ? 1u : p.modeSelect;
    if (select == 1u) mode |= 0x10u;
    else if (select == 2u) mode |= 0x20u;
    const u32* pColorSource = ((flags >> 15) & 1u) != 0 ? k.blendColor : p.blendColor;
    if ((mode & 0x30u) == 0x20u || (mode & 0x30u) == 0x10u) flags |= 0x8000u;
    if (((p.flags >> 3) & 1u) != 0) flags |= 0x50000u;

    const u32 vi = k.viewIndex < p.viewCount ? k.viewIndex : 0u;
    const JobPassView& view = ViewAt(ViewAddress(p, static_cast<u64>(static_cast<s64>(static_cast<s32>(vi)))));
    const u64 word = flags | ((static_cast<u64>(view.flags) << 4) & 0x40u);
    const u64 maskWord = ((k.channelMask >> 32) & 1u) != 0 ? k.channelMask : p.channelMask;

    c.unk3a = static_cast<u8>(mode);
    c.passByte = static_cast<u8>(k.passByte);
    c.itemMask = k.itemMask;
    c.unk0c = k.unk10;
    c.pass = reinterpret_cast<u64>(&p);
    c.pass20 = reinterpret_cast<u64>(&p) + 0x20u;
    c.passWord = word;
    c.unk10 = k.unk2c;
    c.rectArea = 0;
    c.triangleCount = 0;
    c.occluderIndexThreshold = 0;
    c.polygonOffsetMode = 0;
    c.groupBits = 0;
    c.stateClass = 0;
    c.viewSlot = p.viewSlot;
    c.flags = 0;
    c.unk60 = 0xff;
    c.unk61 = 0;
    c.slotOverride = 0xff;
    c.viewIndex = 0xff;
    for (u64& u : c.unk78) u = ~0ull;
    c.unk98 = -1;
    c.passKind = 0xffffffffu;
    c.blendColorSource[0] = c.blendColorSource[1] = 0;
    c.stateGroup = 0xff;
    c.cascade = 0xff;
    c.stateClassMask = 0;
    c.unk6c = 0;
    c.channelMask = 0xffffffffu;
    c.unk74 = 0;
    c.unkC8 = -1;
    c.unk160 = -1;
    c.boundChannelMask = -1;
    c.job = in.job;
    c.viewBlock = 0;
    c.geometryMode = 0;
    c.blendColorSource[2] = c.blendColorSource[3] = 0;
    c.unkB2 = 0;
    c.tableItem = 0;
    c.renderDisabled = 0;
    c.unkD0[0] = c.unkD0[1] = c.unkD0[2] = 0;
    c.occluder = 0;
    c.unkF2 = 0;
    c.stencilTest = 0;
    c.offsetFactor = c.offsetUnits = 0;
    c.offsetClamp = 0;
    c.polygonOffsetEnables = 0;
    c.depthClamp = 0;
    c.scratch = 0;
    c.unkB0 = p.unk4c0;
    c.unk178 = in.unkC0;
    c.depthTest = 1;
    c.depthWrite = 1;
    c.blendTargets = 0xff;
    c.blendColor[0] = c.blendColor[1] = c.blendColor[2] = c.blendColor[3] = 0x3f800000u;
    c.unk108 = 0;
    c.stencilRef = 0;
    c.stencilValueMask = -1;
    c.scratchSize = 0;
    c.unk174 = 0xffffffffu;
    c.cullFace = 2;
    c.unk156 = 5;
    c.stencil[0] = c.stencil[1] = c.stencil[2] = c.stencil[3] = 1;
    c.polygonMode = c.polygonModeLast = 2;

    c.depthFunc = ((word >> 6) & 1u) != 0 ? 7u : 4u;
    c.blendTargets = 0;
    c.unkF2 = 0;

    u8 s = 5, d = 6;
    if (((flags >> 15) & 1u) != 0) {
        c.blend[0][0] = c.blend[0][1] = 0x61;
        c.blend[0][2] = c.blend[0][3] = 0x64;
        s = 0x61;
        d = 0x64;
    } else if (((flags >> 14) & 1u) != 0) {
        c.blend[0][0] = c.blend[0][1] = c.blend[0][2] = c.blend[0][3] = 2;
        s = 2;
        d = 2;
    } else if (((flags >> 13) & 1u) != 0) {
        c.blend[0][0] = c.blend[0][1] = 9;
        c.blend[0][2] = c.blend[0][3] = 1;
        s = 9;
        d = 1;
    } else {
        c.blend[0][0] = 5;
        c.blend[0][1] = ((flags >> 16) & 1u) != 0 ? 1u : 5u;
        c.blend[0][2] = 6;
        c.blend[0][3] = 6;
    }
    c.blend[0][4] = c.blend[0][5] = 1;
    for (s32 t = 1; t < 8; ++t) {
        c.blend[t][0] = c.blend[t][1] = s;
        c.blend[t][2] = c.blend[t][3] = d;
        c.blend[t][4] = c.blend[t][5] = 1;
    }

    u32 a = (flags & 0x80u) == 0 ? 1u : 0u;
    u32 b = 1u;
    const u32 pb = c.passByte;
    if (pb - 1u < 2u || pb == 8u) {
        a = 0;
        b = 0;
    } else if (pb == 4u) {
        b = 0;
    }
    if (((flags >> 8) & 1u) != 0) a = 1u;
    if (((flags >> 11) & 1u) != 0) {
        a = 0;
        b = 0;
    } else {
        b |= static_cast<u32>((flags >> 9) & 1u);
    }
    const u64 on = (b & 1u) != 0 ? 0xffffffffull : 0x77777777ull;
    const u64 off = (b & 1u) != 0 ? 0x88888888ull : 0ull;
    const u64 channel = ((a & 1u) != 0 ? on : off) & maskWord;
    c.channelMask = static_cast<u32>(channel);
    c.unk74 = 1;

    u32 f = c.flags;
    if (((word >> 32) & 1u) == 0 && ((p.queueFlags >> 2) & 1u) == 0) f |= 0x7cu;
    u32 g = f | 0x80u;
    c.flags = g;
    if (((word >> 20) & 1u) != 0 || ((p.flags >> 2) & 1u) != 0) c.flags = g = f | 0x280u;
    if (((p.flags >> 8) & 1u) != 0) c.flags = g | 0x80000u;

    c.stateClass = 0xff;
    if (k.viewIndex != c.viewIndex) {
        c.viewIndex = static_cast<u8>(k.viewIndex);
        const u32 vb = c.viewIndex;
        ViewAt(ViewAddress(p, vb < p.viewCount ? vb : 0u)).flags |= 1u;
        c.viewBlock = ViewAddress(p, vb < p.viewCount ? vb : 0u) + 0x3e0u;
        c.unk78[3] |= 0xffffffffull;
        bool bit = false;
        if (((p.flags >> 1) & 1u) != 0) {
            const u32 i = k.viewIndex < p.viewCount ? k.viewIndex : 0u;
            const JobPassView& v = ViewAt(ViewAddress(p, static_cast<u64>(static_cast<s64>(static_cast<s32>(i)))));
            bit = ((v.flags468 >> 4) & 1u) != 0 && ((word >> 28) & 1u) == 0;
        }
        c.flags = bit ? (c.flags | 0x100u) : (c.flags & ~0x100u);
        const u32 vb2 = c.viewIndex;
        if (((p.flags >> 4) & 1u) != 0) {
            c.occluder = ViewAt(ViewAddress(p, vb2 < p.viewCount ? vb2 : 0u)).occluder;
        } else {
            c.occluder = 0;
        }
        c.occluderIndexThreshold = ViewAt(ViewAddress(p, vb2 < p.viewCount ? vb2 : 0u)).occluderIndexThreshold;
    }

    const f32 w = F32FromBits(pColorSource[3]);
    for (s32 i = 0; i < 3; ++i) c.blendColorSource[i] = BitsFromF32(F32FromBits(pColorSource[i]) * w);
    c.blendColorSource[3] = pColorSource[3];

    if (in.pSlots) {
        const ArenaSlot& e = in.pSlots[in.coreIndex];
        const u32 nextWord = static_cast<u32>(in.pSlots[in.coreIndex + 1].cursor);
        c.scratch = e.cursor;
        c.scratchSize = nextWord + (e.unk08 - static_cast<u32>(e.cursor));
    }

    c.unk61 = static_cast<u8>(k.unk28);
    c.slotOverride = static_cast<u8>(k.slotOverride);
    c.passKind = k.passKind;
    for (s32 i = 0; i < 4; ++i) c.rect[i] = k.rect[i];
    const f32 x0 = F32FromBits(k.rect[0]);
    const f32 y0 = F32FromBits(k.rect[1]);
    const f32 x1 = F32FromBits(k.rect[2]);
    const f32 y1 = F32FromBits(k.rect[3]);
    if (x0 > x1 || y0 > y1) c.rectArea = 0;
    else c.rectArea = FloatToU32Trunc(y1 - y0) * FloatToU32Trunc(x1 - x0);

    c.cascade = static_cast<u8>(k.cascade);
    if (k.tableIndex != -1 && p.pTable) {
        const u32 ti = static_cast<u32>(k.tableIndex) < p.tableCount ? static_cast<u32>(k.tableIndex) : 0u;
        const JobPassTableEntry& te = p.pTable[ti];
        const u64 ii = te.count > te.index ? te.index : 0u;
        c.tableItem = te.pItems[ii];
    }

    if (((flags >> 1) & 1u) == 0) c.stateClassMask = k.stateClassMask;
    if (((flags >> 31) & 1u) != 0) c.unk6c = k.stateClassMask;
    return flags;
}

void CopyDrawContextValues(JobDrawContext& out, const JobContext& c) {
    out.passWord = c.passWord;
    out.viewSlot = c.viewSlot;
    out.passByte = c.passByte;
    out.geometryMode = c.geometryMode;
    out.triangleCount = c.triangleCount;
    out.occluderIndexThreshold = c.occluderIndexThreshold;
    out.stateClass = c.stateClass;
    out.stateGroup = static_cast<s8>(c.stateGroup);
    out.flags = c.flags;
    out.unk61 = c.unk61;
    out.slotOverride = c.slotOverride;
    out.viewIndex = c.viewIndex;
    out.stateClassMask = c.stateClassMask;
    out.scratchSize = c.scratchSize;
}

JobMaskResult ComputeJobMask(JobDrawContext& ctx, JobRenderPass& pass, const JobPassKey& key, const JobDrawQueue& queue,
                             const JobMaskFunctions& functions) {
    const u64 word = ctx.passWord;
    u32 drawFlags = 0;
    if (((pass.flags >> PassFlag::kNoDrawFlagsBit) & 1u) != 0) {
        drawFlags = 0;
    } else {
        const u32 occluderOnly = SubmeshPathFlag::kOccluder;
        const u32 fullJob = SubmeshPathFlag::kOccluder | SubmeshPathFlag::kSubmeshesB | SubmeshPathFlag::kSubmeshesA;
        const u32 job = ((word >> PassWord::kOccluderOnlyBit) & 1u) != 0 ? occluderOnly : fullJob;
        drawFlags = static_cast<u32>(ctx.viewIndex) == static_cast<u32>(static_cast<s32>(pass.mainViewIndex))
                        ? (job | SubmeshPathFlag::kViewList)
                        : job;
    }

    const u64 gate = word & PassWord::kGateA;
    const u32 gateFlags = ((word >> PassWord::kGateABit) & 1u) != 0 ? SubmeshPathFlag::kGateA : 0u;
    u32 firstView = static_cast<u8>(pass.firstView);
    if (gate != 0 && firstView == JobRenderPass::kNoFirstView) {
        firstView = key.viewIndex;
        pass.firstView = static_cast<s8>(static_cast<u8>(firstView));
    }
    u64 firstViewBit = 0;
    if (static_cast<s32>(key.viewIndex) == static_cast<s32>(static_cast<s8>(static_cast<u8>(firstView)))) {
        firstViewBit = (word & PassWord::kFirstView) >> 30;
    }

    const u32 select = (pass.flags >> PassFlag::kMaskSelectBit) & 1u;
    const u32 sel40 = select & static_cast<u32>((word >> PassWord::kMaskSel40Bit) & 1u);
    const u32 sel20 = select & static_cast<u32>((word >> PassWord::kMaskSel20Bit) & 1u);
    const u32 sel80 = static_cast<u32>((word >> PassWord::kMaskSel80Bit) & 1u) &
                      (static_cast<u32>(pass.flags) >> PassFlag::kMaskSelect80Bit);
    ctx.flags = (ctx.flags & ~ContextFlag::kMaskSels) | (sel40 ? ContextFlag::kMaskSel40 : 0u) |
                (sel20 ? ContextFlag::kMaskSel20 : 0u) | (sel80 ? ContextFlag::kMaskSel80 : 0u);

    u64 queueBit = 0;
    if (((word >> PassWord::kMaskQueueBit) & 1u) != 0) {
        if ((pass.queueFlags & PassQueueFlag::kForceMaskQueue) != 0) {
            queueBit = JobMask::kQueue;
        } else {
            queueBit = static_cast<u64>(queue.flags & QueueFlag::kMaskQueue) << 4;
        }
    }

    u64 functionBit = 0;
    if (key.maskFunction == functions.givesZero) functionBit = 0;
    else if (key.maskFunction == functions.givesOne) functionBit = 1;
    else functionBit = key.ComputeMask() & 1u;

    const u64 unk0cBit = key.unk0c != JobPassKey::kNoUnk0c ? JobMask::kUnk0c : 0u;

    JobMaskResult m{};
    m.drawFlags = drawFlags | gateFlags;
    u64 mask = firstViewBit | ((word >> PassWord::kMask8Shift) & JobMask::kPassBit33);
    mask |= (sel20 & 1u) ? JobMask::kSel20 : 0u;
    mask |= (sel40 & 1u) ? JobMask::kSel40 : 0u;
    mask |= ((sel80 & 1u) ? JobMask::kSel80 : 0u) | queueBit;
    m.mask = static_cast<u32>(mask | unk0cBit | functionBit);
    return m;
}

void DispatchJobRecords(JobDrawContext& ctx, const JobPassKey& key, const JobDrawQueue& queue,
                        const JobQueueRange& range, const JobMaskResult& mask, const JobRecordDefaults& defaults) {
    const s32 start = range.start;
    s32 count = range.count;
    const JobQueueRecord* const* ppRecords = queue.ppRecords + static_cast<s64>(start);
    if (count == JobQueueRange::kToEnd) {
        count = static_cast<s32>(static_cast<u32>(queue.recordCount) - static_cast<u32>(start));
    }
    const u32 itemMask = key.itemMask;
    if (mask.mask == JobMask::kInlineLoop) {
        if (count < 1) return;
        RunInlineRecordLoop(ctx, ppRecords, 0, static_cast<s64>(static_cast<u32>(count)), itemMask, mask.drawFlags,
                            defaults);
        return;
    }
    if (ctx.pPass) {
        ctx.pPass->RunSpecialisedLoop(mask.mask, ppRecords, count, &ctx, itemMask, key.unk0c, mask.drawFlags);
    }
}

bool DrawPathChoose(const JobDrawContext& ctx, const JobShapeItem& item, u32 lod, u32 drawFlags, s32* pTriangles) {
    u32 path = item.pathFlags;
    if ((drawFlags & SubmeshPathFlag::kGateA & path) != 0) {
        if (!item.pOcclusionQuery || (item.pOcclusionQuery->BeginGate(ctx.pJob, ctx.viewSlot) & 1u) == 0) {
            return false;
        }
        path = item.pathFlags;
    }
    if (((path >> SubmeshPathFlag::kGateBBit) & 1u) != 0) {
        if (item.pOcclusionQuery) item.pOcclusionQuery->OnGatedDraw(&item, &ctx);
        path = item.pathFlags;
    }

    const JobShapeResource& shape = *item.pShape;
    const u32 chosen = path & drawFlags;
    if ((chosen & SubmeshPathFlag::kNotWholeMesh) == 0) {
        *pTriangles = DrawWholeMesh(ctx, item, lod);
        return true;
    }
    if (((chosen >> SubmeshPathFlag::kStoredListBit) & 1u) != 0) {
        if (item.pOcclusionQuery) item.pOcclusionQuery->EndGate(ctx.pJob, ctx.viewSlot);
        *pTriangles = shape.pLodDrawLists[lod].triangleCount;
        return true;
    }
    if ((chosen & SubmeshPathFlag::kPerSubmesh) == 0) {
        *pTriangles = 0;
        return true;
    }
    if (((chosen >> SubmeshPathFlag::kViewListBit) & 1u) != 0 && item.pViewLists != nullptr) {
        const JobViewSubmeshList& list = item.pViewLists[ctx.viewSlot];
        if (static_cast<s32>(lod) == static_cast<s32>(static_cast<s8>(list.lod))) {
            *pTriangles = DrawViewSubmeshList(ctx, list, shape, lod);
            return true;
        }
    }

    const JobPassViewDesc& passView = ctx.pPass->pViews[ctx.viewIndex];
    const ShapeCullEntry& entry = item.pModel->pShapeEntries[item.shapeIndex];
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const nn::gfx::GpuAddress ibAddr{reinterpret_cast<u64>(entry.pFshp->pLodMeshes[lod].pIndexBuffer)};
    if (((chosen >> SubmeshPathFlag::kOccluderBit) & 1u) == 0 || ctx.pOccluder == nullptr) {
        *pTriangles = DrawVisibleSubmeshRuns(pCmd, *passView.pCullVolume, entry, lod, ibAddr);
    } else {
        *pTriangles = DrawUnoccludedSubmeshRuns(pCmd, *passView.pCullVolume, *ctx.pOccluder,
                                                ctx.occluderIndexThreshold, entry, lod, ibAddr);
    }
    return true;
}

void DrawOcclusionHelper(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags) {
    if (!(lod < static_cast<u32>((item.lodLimitBits >> JobShapeItem::kLodLimitShift) & JobShapeItem::kLodLimitMask))) {
        return;
    }
    const u8 mode = item.pShape->geometryMode;
    if (mode != ctx.geometryMode) {
        ctx.geometryMode = mode;
        if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetGeometryMode(mode);
        if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1) != 0) {
            ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                        (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
        }
    }
    if ((item.BindMaterial(&ctx) & 1u) != 0) {
        s32 triangles = 0;
        if (DrawPathChoose(ctx, item, lod, drawFlags, &triangles)) {
            ctx.triangleCount += triangles;
        }
    }
}

void RunInlineRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s64 first, s64 end,
                         u32 itemMask, u32 drawFlags, const JobRecordDefaults& defaults) {
    for (s64 i = first; i != end;) {
        const JobQueueRecord& record = *ppRecords[i];
        if ((record.passMask & itemMask) == 0) {
            ++i;
            continue;
        }
        const u32 state = record.state;
        const u32 group = (state >> RecordState::kGroupBit) & 1u;
        if (static_cast<s32>(group) != static_cast<s32>(ctx.stateGroup)) {
            if (ctx.pPass) ctx.pPass->BindStateGroup(ctx, record, group);
        }
        u32 stateClass = state & RecordState::kClassMask;
        if ((ctx.stateClassMask & record.passMask) != 0) {
            if (((state >> RecordState::kClassAdjustBit) & 1u) != 0) {
                stateClass |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
            } else {
                stateClass |= StateClass::kUnadjusted;
            }
        }
        if (ctx.stateClass != static_cast<u8>(stateClass)) {
            if (ctx.pPass) ctx.pPass->BindStateClass(ctx, record, stateClass);
        }

        const JobShapeItem& item = *record.pItem;
        const u32 view = ctx.viewSlot;
        const JobDrawModel& model = *item.pModel;
        JobViewBlockList* pBlocks = model.ppViewBlockLists[view];
        const u32 perView = model.blocksPerViewFunction == defaults.blocksPerViewFunction ? model.blocksPerView
                                                                                         : model.GetBlocksPerView();
        const u32 shapeIndex = item.shapeIndex;
        if (pBlocks != nullptr && model.unk48 == 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->ResetCounter();
        }
        ++i;

        const u32 lod = (state >> RecordState::kLodShift) & RecordState::kLodMask;
        if (item.drawer != defaults.itemDrawer) {
            item.DrawSelf(&ctx, lod, drawFlags);
        } else {
            DrawOcclusionHelper(item, ctx, lod, drawFlags);
        }
        QueryReportWrite(ctx, pBlocks, model, perView, view, shapeIndex, 0u);
    }
}

void RunPlainRecordLoop(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                        const JobObserverDefaults& observer, const JobQueueRecord* const* ppRecords, s32 count,
                        u32 itemMask, u32 drawFlags, const JobRecordDefaults& defaults) {
    if (count < 1) return;
    const s64 end = static_cast<s64>(static_cast<u32>(count));
    for (s64 i = 0; i != end;) {
        const JobQueueRecord& record = *ppRecords[i];
        if ((record.passMask & itemMask) == 0) {
            ++i;
            continue;
        }
        u32 state = record.state;
        const u32 group = (state >> RecordState::kGroupBit) & 1u;
        u32 passMask = record.passMask;
        if (static_cast<s32>(group) != static_cast<s32>(ctx.stateGroup)) {
            BindStateGroupPlain(ctx, sb, group);
            state = record.state;
            passMask = record.passMask;
        }
        u32 stateClass = state & RecordState::kClassMask;
        if ((ctx.stateClassMask & passMask) != 0) {
            if (((state >> RecordState::kClassAdjustBit) & 1u) != 0) {
                stateClass |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
            } else {
                stateClass |= StateClass::kUnadjusted;
            }
        }
        if (ctx.stateClass != static_cast<u8>(stateClass)) {
            BindStateClassPlain(ctx, sb, pass, observer, stateClass);
        }
        const JobShapeItem& item = *record.pItem;
        const JobDrawModel& model = *item.pModel;
        if (model.blocksPerViewFunction != defaults.blocksPerViewFunction) {
            (void)model.GetBlocksPerView();
        }
        ++i;

        const u32 lod = (record.state >> RecordState::kLodShift) & RecordState::kLodMask;
        if (item.drawer != defaults.itemDrawer) {
            item.DrawSelf(&ctx, lod, drawFlags);
        } else {
            DrawOcclusionHelper(item, ctx, lod, drawFlags);
        }
    }
}

void RunHelperRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                         u32 drawFlags, const JobRecordDefaults& defaults, const JobHelperDefaults& more) {
    if (count < 1) return;
    const s64 end = static_cast<s64>(static_cast<u32>(count));
    for (s64 i = 0; i != end;) {
        const JobQueueRecord& record = *ppRecords[i];
        if ((record.passMask & itemMask) == 0) {
            ++i;
            continue;
        }
        const u32 state = record.state;
        const u32 group = (state >> RecordState::kGroupBit) & 1u;
        if (static_cast<s32>(group) != static_cast<s32>(ctx.stateGroup)) {
            if (ctx.pPass) ctx.pPass->BindStateGroup(ctx, record, group);
        }
        u32 stateClass = state & RecordState::kClassMask;
        if ((ctx.stateClassMask & record.passMask) != 0) {
            if (((state >> RecordState::kClassAdjustBit) & 1u) != 0) {
                stateClass |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
            } else {
                stateClass |= StateClass::kUnadjusted;
            }
        }
        if (ctx.stateClass != static_cast<u8>(stateClass)) {
            if (ctx.pPass) ctx.pPass->BindStateClass(ctx, record, stateClass);
        }

        const JobShapeItem& item = *record.pItem;
        const u32 view = ctx.viewSlot;
        const JobDrawModel& model = *item.pModel;
        JobViewBlockList* pBlocks = model.ppViewBlockLists[view];
        u32 perView = 0;
        if (model.blocksPerViewFunction == defaults.blocksPerViewFunction) perView = model.blocksPerView;
        else if (model.blocksPerViewFunction == more.blocksPerViewFunction) perView = model.unkC8;
        else perView = model.GetBlocksPerView();
        const u32 base = model.pViewBlockBases[view];
        const u32 shapeIndex = item.shapeIndex;
        if (pBlocks != nullptr && model.unk48 == 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->ResetCounter();
            pBlocks->unk28 = ctx.unk4c;
        }
        ++i;

        const u32 lod = (record.state >> RecordState::kLodShift) & RecordState::kLodMask;
        if (item.drawer == defaults.itemDrawer) {
            DrawOcclusionHelper(item, ctx, lod, drawFlags);
        } else {
            item.DrawSelf(&ctx, lod, drawFlags);
        }
        QueryReportWrite(ctx, pBlocks, model, perView, view, shapeIndex, base);
    }
}

void RunGatedRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                        u32 drawFlags, const JobRecordDefaults& defaults) {
    if (count < 1) return;
    const u64 end = static_cast<u64>(static_cast<u32>(count));
    for (u64 i = 0; i != end;) {
        const JobQueueRecord& record = *ppRecords[i];
        if ((record.passMask & itemMask) == 0) {
            ++i;
            continue;
        }
        const u32 group = (static_cast<u32>(record.state) >> RecordState::kGroupBit) & 1u;
        if (static_cast<s32>(group) != static_cast<s32>(ctx.stateGroup)) {
            if (ctx.pConditionalBlock != nullptr || ctx.conditionalIndex != 0) {
                if (ctx.pConditionalBlock != nullptr) {
                    if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetRenderEnable(true);
                }
                ctx.pConditionalBlock = nullptr;
                ctx.conditionalIndex = JobDrawContext::kNoConditionalIndex;
            }
            if (ctx.pPass) ctx.pPass->BindStateGroup(ctx, record, group);
        }
        const u32 state = record.state;
        u32 stateClass = state & RecordState::kClassMask;
        if ((ctx.stateClassMask & record.passMask) != 0) {
            if (((state >> RecordState::kClassAdjustBit) & 1u) != 0) {
                stateClass |= (ctx.flags >> StateClass::kAdjustShift) & StateClass::kAdjust;
            } else {
                stateClass |= StateClass::kUnadjusted;
            }
        }
        if (ctx.stateClass != static_cast<u8>(stateClass)) {
            if (ctx.pPass) ctx.pPass->BindStateClass(ctx, record, stateClass);
        }

        const JobShapeItem& item = *record.pItem;
        const u32 view = ctx.viewSlot;
        const JobDrawModel& model = *item.pModel;
        JobViewBlockList* pBlocks = model.ppViewBlockLists[view];
        const u32 perView = model.blocksPerViewFunction == defaults.blocksPerViewFunction ? model.blocksPerView
                                                                                         : model.GetBlocksPerView();
        const u32 shapeIndex = item.shapeIndex;
        const u32 base = model.pViewBlockBases[view];
        if (pBlocks != nullptr && model.unk48 == 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->ResetCounter();
            pBlocks->unk28 = ctx.unk4c;
        }

        const u32 index = perView * view + shapeIndex;
        if ((ctx.stateClassMask & record.passMask) != 0 &&
            (pBlocks != ctx.pConditionalBlock || static_cast<s32>(index) != ctx.conditionalIndex)) {
            if (ctx.pConditionalBlock != nullptr) {
                if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetRenderEnable(true);
            }
            s32 conditional = JobDrawContext::kNoConditionalIndex;
            if (pBlocks != nullptr) {
                const u64 addr = pBlocks->GetBufferAddress();
                const u32 slot = static_cast<u32>(pBlocks->unk0c) * pBlocks->unk0f + index;
                if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
                    pCmd->SetRenderEnableConditional(1u, addr + (static_cast<u64>(slot) << kReportSlotShift));
                }
                conditional = static_cast<s32>(index);
            }
            ctx.pConditionalBlock = pBlocks;
            ctx.conditionalIndex = conditional;
        }
        ++i;

        const u32 lod = (static_cast<u32>(record.state) >> RecordState::kLodShift) & RecordState::kLodMask;
        if (item.drawer == defaults.itemDrawer) {
            DrawOcclusionHelper(item, ctx, lod, drawFlags);
        } else {
            item.DrawSelf(&ctx, lod, drawFlags);
        }
        QueryReportWrite(ctx, pBlocks, model, perView, view, shapeIndex, base);
    }
}

const JobProgramEntry* SelectMaterialBindEntry(const JobDrawContext& ctx, const JobShapeItem& item) {
    u32 slot = ctx.slotOverride;
    if (slot == JobDrawContext::kNoSlot) slot = item.passSlot[ctx.passByte];
    const s64 e = item.slotEntry[static_cast<s64>(static_cast<s8>(static_cast<u8>(slot)))];
    if (e == JobShapeItem::kNoEntry) return nullptr;
    const JobProgramEntry* pEntry =
        reinterpret_cast<const JobProgramEntry*>(item.pEntries + static_cast<s64>(item.entryStride) * e);
    if (pEntry->program == 0) return nullptr;
    return pEntry;
}

}  // namespace gsys
