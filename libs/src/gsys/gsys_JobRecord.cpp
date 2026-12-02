#include "gsys/gsys_JobRecord.h"

#include <cstdint>
#include <cstring>

#include "nvn/nvn_Enum.h"
#include "nvn/nvn_State.h"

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

inline nn::gfx::CommandBuffer* CmdOf(const JobDrawContext& ctx) {
    return ctx.pJob ? &ctx.pJob->commandBuffer : nullptr;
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
            const LodMesh& mesh = shape.pFshp->pMeshArray[lod];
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
            const LodMesh& mesh = fshp.pMeshArray[pRun->lod];
            triangles += DrawMeshSubmeshRangeTris(mesh, pCmd, pRun->first, pRun->count, 1, 1,
                                                  nn::gfx::GpuAddress{reinterpret_cast<u64>(mesh.pIndexBuffer)});
        }
        return triangles;
    }

    const s32 bound = GetRunListIntersectBound(fshp.meshCount, fshp.pMeshArray[lod].submeshCount);
    if (!(static_cast<u64>(static_cast<s64>(bound) * kRunBytes) <= static_cast<u64>(ctx.scratchSize))) return 0;
    SubmeshRun* pOut = reinterpret_cast<SubmeshRun*>(ctx.pScratch);
    IntersectSubmeshRunLists(pOut, pRuns, list.pSecondRuns);
    if (pOut->count == 0) return 0;
    for (const SubmeshRun* pRun = pOut; pRun->count != 0; ++pRun) {
        const LodMesh& mesh = fshp.pMeshArray[pRun->lod];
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
constexpr s32 kBlendMultiplyBit = 13;     // the blend targets: (DstColor, Zero)
constexpr s32 kBlendAddBit = 14;          // the blend targets: (One, One)
constexpr s32 kBlendConstantBit = 15;     // the blend targets: (ConstantColor, OneMinusConstantAlpha), the key's colour
constexpr s32 kAlphaSourceZeroBit = 16;    // target 0's source alpha factor is Zero
constexpr u64 kBlendSources = 0x1f000;
constexpr u64 kNoStateWrites = 1u << 17;   // the class bind writes nothing to the command buffer
constexpr s32 kNoColorWriteBit = 7;       // the channel mask: no colour channels (unless kColorWriteBit)
constexpr s32 kColorWriteBit = 8;
constexpr s32 kAlphaWriteBit = 9;         // the channel mask keeps alpha
constexpr s32 kNoChannelWriteBit = 11;    // the channel mask is 0
constexpr s32 kNoClassBit0Bit = 18;
constexpr u64 kNoClassBit0 = 1u << kNoClassBit0Bit;
constexpr s32 kModeBit2Bit = 22;          // JobContext::unk3a bit 2 (meaning unknown)
constexpr s32 kModeBit3Bit = 19;          // JobContext::unk3a bit 3 (meaning unknown)
constexpr s32 kModeSelect1Bit = 21;       // the mode selector is 1 whatever the pass says
constexpr s32 kContextFlag200Bit = 20;    // JobContext::flags gets 0x200 (meaning unknown)
constexpr s32 kNoViewFlag100Bit = 28;     // the view's flag 0x100 is not taken
constexpr s32 kKeepClassMaskBit = 1;      // JobContext::stateClassMask is not taken from the key
constexpr s32 kUnk6cClassMaskBit = 31;    // JobContext::unk6c takes the key's state class mask
constexpr s32 kNoFlags7cBit = 32;         // JobContext::flags stays without 0x7c
}  // namespace StateWord

/// Bits of JobPass::flags SetupJobContext reads (named by their use)
namespace SetupPassFlag {
constexpr s32 kViewFlag100Bit = 1;        // the view's flags468 bit 4 gives JobContext::flags 0x100
constexpr s32 kContextFlag200Bit = 2;     // JobContext::flags gets 0x200
constexpr s32 kBlendDefaultsBit = 3;      // the pass word gets 0x50000 (kAlphaSourceZeroBit and bit 18)
constexpr s32 kOccluderBit = 4;           // the context takes the view's occluder
constexpr s32 kContextFlag80000Bit = 8;   // JobContext::flags gets 0x80000
}  // namespace SetupPassFlag

/// JobContext::flags bits SetupJobContext sets (meanings unknown beyond their use)
namespace SetupContextFlag {
constexpr u32 kFlags7c = 0x7c;
constexpr u32 kFlag80 = 0x80;
constexpr u32 kFlag100 = 0x100;
constexpr u32 kFlag200 = 0x200;
constexpr u32 kFlag80000 = 0x80000;
}  // namespace SetupContextFlag

/// JobPassView::flags bits
constexpr u8 kViewRecorded = 1u << 0;     // set when a job selects the view
constexpr s32 kViewWordBit6Bit = 2;       // into the pass word's kReverseDepthBit
constexpr s32 kViewFlag100SourceBit = 4;  // JobPassView::flags468: with SetupPassFlag::kViewFlag100Bit

/// JobPass::queueFlags bit 2: JobContext::flags stays without 0x7c
constexpr s32 kQueueNoFlags7cBit = 2;

template <typename E>
constexpr u8 Byte(E value) {
    return static_cast<u8>(value);
}

/// A ChannelMask for each of the 8 colour targets (4 bits a target)
constexpr u64 EachTarget(u32 mask) {
    return static_cast<u64>(mask) * 0x11111111ull;
}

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

void ObserverStateClassEvent(const JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass) {
    const JobPassObserver& obs = *pass.pObserver;
    if (!obs.IsEnabled()) return;
    JobObserverEvent event{};
    event.pPass = ctx.pPass;
    event.pPass2 = nullptr;
    event.pContext = &ctx;
    event.pHolder = ctx.pJob;
    event.kind = 2;
    event.passKind = sb.passKind;
    event.pState = &sb.depthTest;

    obs.Notify(event);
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

/// The state class's blend, colour, depth, stencil and polygon state, written to the command buffer
void WriteStateClass(nvn::CommandBuffer* pCmd, const JobStateBindContext& sb) {
    nvn::BlendState blend;
    nvn::ColorState color;
    blend.SetDefaults();
    color.SetDefaults();
    for (s32 i = 0; i < 8; ++i) {
        if (((sb.blendTargets >> i) & 1u) == 0) continue;
        const JobBlendTarget& target = sb.blend[i];
        color.SetBlendEnable(i, true);
        blend.SetBlendTarget(i);
        blend.SetBlendFunc(nvn::BlendFunc(target.srcColor), nvn::BlendFunc(target.dstColor),
                           nvn::BlendFunc(target.srcAlpha), nvn::BlendFunc(target.dstAlpha));
        blend.SetBlendEquation(nvn::BlendEquation(target.colorEq), nvn::BlendEquation(target.alphaEq));
        pCmd->BindBlendState(&blend);
    }
    color.SetLogicOp(nvn::LogicOp::Copy);
    pCmd->BindColorState(&color);
    pCmd->SetBlendColor(sb.blendColor);

    nvn::ChannelMaskState channels;
    for (s32 i = 0; i < 8; ++i) {
        const u32 mask = sb.boundChannelMask >> (4 * i);
        channels.SetChannelMask(i, (mask & 1u) != 0, (mask & 2u) != 0, (mask & 4u) != 0, (mask & 8u) != 0);
    }
    pCmd->BindChannelMaskState(&channels);

    nvn::DepthStencilState depth;
    depth.SetDepthTestEnable(sb.depthTest != 0);
    depth.SetDepthWriteEnable(sb.depthWrite != 0);
    depth.SetDepthFunc(nvn::DepthFunc(sb.depthFunc));
    depth.SetStencilTestEnable(sb.stencilTest != 0);
    depth.SetStencilFunc(nvn::Face::FrontAndBack, nvn::StencilFunc(sb.stencilFunc));
    depth.SetStencilOp(nvn::Face::FrontAndBack, nvn::StencilOp(sb.stencilFail), nvn::StencilOp(sb.stencilDepthFail),
                       nvn::StencilOp(sb.stencilDepthPass));
    pCmd->BindDepthStencilState(&depth);
    if (sb.stencilTest == 1) {
        pCmd->SetStencilValueMask(nvn::Face::FrontAndBack, sb.stencilValueMask);
        pCmd->SetStencilMask(nvn::Face::FrontAndBack, 0xff);
        pCmd->SetStencilRef(nvn::Face::FrontAndBack, sb.stencilRef);
    }

    nvn::PolygonState polygon;
    polygon.SetCullFace(nvn::Face(sb.cullFace));
    polygon.SetFrontFace(nvn::FrontFace::Ccw);
    polygon.SetPolygonMode(nvn::PolygonMode(sb.polygonMode));
    polygon.SetPolygonOffsetEnables((sb.polygonOffsetEnables & 1u) != 0 ? nvn::PolygonState::PolygonOffsetEnable_All : 0u);
    pCmd->BindPolygonState(&polygon);
    pCmd->SetPolygonOffsetClamp(sb.offsetFactor, sb.offsetUnits, sb.offsetClamp);
    pCmd->SetDepthClamp(sb.depthClamp != 0);
}

void BindStateClassPlain(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                         u32 stateClass) {
    const u64 word = ctx.passWord;
    const u32 bit0Source = stateClass & ClassBit::kClassBit0Source;
    ctx.stateClass = static_cast<u8>(stateClass);
    u32 bit0 = bit0Source != 0 ? 1u : 0u;
    if ((word & StateWord::kNoClassBit0) != 0) bit0 = 0;
    const u32 bit1 = (word & StateWord::kDepthWriteBits) != 0 ? 0u : BindFlag::kClassBit1;
    ctx.flags = (bit1 | (ctx.flags & ~BindFlag::kClassBits)) | bit0;

    const bool reverseDepth = ((word >> StateWord::kReverseDepthBit) & 1u) != 0;
    nvn::DepthFunc func = reverseDepth ? nvn::DepthFunc::Gequal : nvn::DepthFunc::Lequal;
    u32 write = (stateClass & ClassBit::kNotDefaultDepthWrite) == 0 ? 1u : 0u;
    if (((stateClass >> ClassBit::kEqualDepthBit) & 1u) != 0) func = nvn::DepthFunc::Equal;
    const u8 passByte = ctx.passByte;
    const u32 channels = sb.channelMask;
    if (passByte == 5u) {
        nvn::DepthFunc with = nvn::DepthFunc::Lequal, without = nvn::DepthFunc::Less;
        if (reverseDepth) {
            with = nvn::DepthFunc::Gequal;
            without = nvn::DepthFunc::Greater;
        }
        func = channels == 0 ? without : with;
        write = 1u;
    } else {
        if (passByte == 4u) {
            func = nvn::DepthFunc::Notequal;
            write = 0u;
        }
        func = channels != 0 ? func : nvn::DepthFunc::Less;
        if (reverseDepth && channels == 0) func = nvn::DepthFunc::Greater;
    }
    if ((word & StateWord::kNoDepthTest) != 0) write = 0u;
    const u32 test = (word & StateWord::kNoDepthTest) == 0 ? 1u : 0u;
    write |= static_cast<u32>((word & StateWord::kDepthWriteOn) >> StateWord::kDepthWriteOnBit);
    sb.depthTest = static_cast<u8>(test);
    if ((word & StateWord::kNoDepthWrite) != 0) write = 0u;
    sb.depthWrite = static_cast<u8>(write);
    if (((word >> StateWord::kNoDepthTestBit) & 1u) != 0) func = nvn::DepthFunc::Always;

    const u32 clamp = static_cast<u32>((word >> StateWord::kDepthClampBit) & 1u);
    const bool blendWord = (word & StateWord::kBlendSources) != 0;
    const u8 targets = ctx.unk61;
    sb.boundChannelMask = channels;
    sb.depthFunc = Byte(func);
    sb.depthClamp = static_cast<u8>(clamp);
    const bool blend = blendWord || (stateClass & ClassBit::kBlendSources) != 0;
    sb.blendTargets = blend ? targets : 0u;
    for (s32 i = 0; i < 4; ++i) sb.blendColor[i] = sb.blendColorSource[i];

    ObserverStateClassEvent(ctx, sb, pass);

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
    if ((word & StateWord::kNoStateWrites) == 0) {
        auto* pCmd = static_cast<nvn::CommandBuffer*>(ctx.pJob->commandBuffer.GetNativeCommandBuffer());
        if (pCmd != nullptr) WriteStateClass(pCmd, sb);
    }
    sb.unk98 = -1;
}

}  // namespace

u64 SetupJobContext(JobContext& c, const JobPass& p, const RenderPassKey& k, const JobContextInputs& in) {
    u64 flags = k.passFlags;
    u32 mode = 0;
    if (((flags >> StateWord::kModeBit2Bit) & 1u) != 0) mode |= 4u;
    if (((flags >> StateWord::kModeBit3Bit) & 1u) != 0) mode |= 8u;
    const u32 select = ((flags >> StateWord::kModeSelect1Bit) & 1u) != 0 ? 1u : p.modeSelect;
    if (select == 1u) mode |= 0x10u;
    else if (select == 2u) mode |= 0x20u;
    f32 blendColor[4];
    const bool keyColor = ((flags >> StateWord::kBlendConstantBit) & 1u) != 0;
    for (s32 i = 0; i < 4; ++i) blendColor[i] = keyColor ? k.blendColor[i] : F32FromBits(p.blendColor[i]);
    if ((mode & 0x30u) == 0x20u || (mode & 0x30u) == 0x10u) flags |= 1ull << StateWord::kBlendConstantBit;
    if (((p.flags >> SetupPassFlag::kBlendDefaultsBit) & 1u) != 0)
        flags |= (1ull << StateWord::kAlphaSourceZeroBit) | (1ull << StateWord::kNoClassBit0Bit);

    const u32 vi = k.viewIndex < p.viewCount ? k.viewIndex : 0u;
    const JobPassView& view = p.pViews[vi];
    u64 word = flags;
    if (((view.flags >> kViewWordBit6Bit) & 1u) != 0) word |= 1ull << StateWord::kReverseDepthBit;
    const u64 maskWord = ((k.channelMask >> 32) & 1u) != 0 ? k.channelMask : p.channelMask;

    c.unk3a = static_cast<u8>(mode);
    c.passByte = static_cast<u8>(k.passByte);
    c.itemMask = k.itemMask;
    c.unk0c = k.unk10;
    c.pPass = &p;
    c.ppPassTextures = p.pTextures;
    c.passWord = word;
    c.unk10 = static_cast<u32>(k.unk28 >> 32);
    c.rectArea = 0;
    c.triangleCount = 0;
    c.occluderIndexThreshold = 0;
    c.polygonOffsetMode = 0;
    c.groupBits = 0;
    c.stateClass = 0;
    c.viewSlot = p.viewSlot;
    c.flags = 0;
    c.boundEnv = 0xff;
    c.unk61 = 0;
    c.slotOverride = 0xff;
    c.viewIndex = 0xff;
    c.viewLocation = c.materialLocation = c.envLocation = ~0u;
    c.passLocations[0] = c.passLocations[1] = ~0u;
    c.textureTable = c.uniformTable = c.storageTable = ~0u;
    c.materialState = -1;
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
    c.pViewBlock = nullptr;
    c.geometryMode = 0;
    c.blendColorSource[2] = c.blendColorSource[3] = 0;
    c.boundPassBlocks = 0;
    c.tableItem = 0;
    c.renderDisabled = 0;
    c.vertexState = 0;
    c.pBoundProgram = nullptr;
    c.unke0 = 0;
    c.pOccluder = nullptr;
    c.unkF2 = 0;
    c.stencilTest = 0;
    c.offsetFactor = c.offsetUnits = 0;
    c.offsetClamp = 0;
    c.polygonOffsetEnables = 0;
    c.depthClamp = 0;
    c.scratch = 0;
    c.passBlockMask = p.blocks.mask;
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
    c.cullFace = Byte(nvn::Face::Back);
    c.unk156 = 5;
    c.stencil[0] = c.stencil[1] = c.stencil[2] = c.stencil[3] = 1;
    c.polygonMode = c.polygonModeLast = Byte(nvn::PolygonMode::Fill);

    const bool reverseDepth = ((word >> StateWord::kReverseDepthBit) & 1u) != 0;
    c.depthFunc = Byte(reverseDepth ? nvn::DepthFunc::Gequal : nvn::DepthFunc::Lequal);
    c.blendTargets = 0;
    c.unkF2 = 0;

    nvn::BlendFunc src = nvn::BlendFunc::SrcAlpha;
    nvn::BlendFunc dst = nvn::BlendFunc::OneMinusSrcAlpha;
    if (((flags >> StateWord::kBlendConstantBit) & 1u) != 0) {
        src = nvn::BlendFunc::ConstantColor;
        dst = nvn::BlendFunc::OneMinusConstantAlpha;
    } else if (((flags >> StateWord::kBlendAddBit) & 1u) != 0) {
        src = nvn::BlendFunc::One;
        dst = nvn::BlendFunc::One;
    } else if (((flags >> StateWord::kBlendMultiplyBit) & 1u) != 0) {
        src = nvn::BlendFunc::DstColor;
        dst = nvn::BlendFunc::Zero;
    }
    for (s32 t = 0; t < 8; ++t) {
        c.blend[t][0] = c.blend[t][1] = Byte(src);
        c.blend[t][2] = c.blend[t][3] = Byte(dst);
        c.blend[t][4] = c.blend[t][5] = Byte(nvn::BlendEquation::Add);
    }
    const bool alphaBlend = ((flags >> StateWord::kBlendConstantBit) & 1u) == 0 &&
                            ((flags >> StateWord::kBlendAddBit) & 1u) == 0 &&
                            ((flags >> StateWord::kBlendMultiplyBit) & 1u) == 0;
    if (alphaBlend && ((flags >> StateWord::kAlphaSourceZeroBit) & 1u) != 0)
        c.blend[0][1] = Byte(nvn::BlendFunc::Zero);

    bool color = (flags & (1ull << StateWord::kNoColorWriteBit)) == 0;
    bool alpha = true;
    const u32 pb = c.passByte;
    if (pb - 1u < 2u || pb == 8u) {
        color = false;
        alpha = false;
    } else if (pb == 4u) {
        alpha = false;
    }
    if (((flags >> StateWord::kColorWriteBit) & 1u) != 0) color = true;
    if (((flags >> StateWord::kNoChannelWriteBit) & 1u) != 0) {
        color = false;
        alpha = false;
    } else if (((flags >> StateWord::kAlphaWriteBit) & 1u) != 0) {
        alpha = true;
    }
    const u64 colorChannels = EachTarget(alpha ? nvn::ChannelMask_Rgba : nvn::ChannelMask_R | nvn::ChannelMask_G | nvn::ChannelMask_B);
    const u64 alphaChannels = alpha ? EachTarget(nvn::ChannelMask_A) : 0ull;
    const u64 channel = (color ? colorChannels : alphaChannels) & maskWord;
    c.channelMask = static_cast<u32>(channel);
    c.unk74 = 1;

    u32 f = c.flags;
    if (((word >> StateWord::kNoFlags7cBit) & 1u) == 0 && ((p.queueFlags >> kQueueNoFlags7cBit) & 1u) == 0)
        f |= SetupContextFlag::kFlags7c;
    u32 g = in.flag80 ? f | SetupContextFlag::kFlag80 : f;
    c.flags = g;
    if (((word >> StateWord::kContextFlag200Bit) & 1u) != 0 || ((p.flags >> SetupPassFlag::kContextFlag200Bit) & 1u) != 0)
        c.flags = g = g | SetupContextFlag::kFlag200;
    if (((p.flags >> SetupPassFlag::kContextFlag80000Bit) & 1u) != 0) c.flags = g | SetupContextFlag::kFlag80000;

    c.stateClass = 0xff;
    if (k.viewIndex != c.viewIndex) {
        c.viewIndex = static_cast<u8>(k.viewIndex);
        JobPassView& view = p.pViews[c.viewIndex < p.viewCount ? c.viewIndex : 0u];
        view.flags |= kViewRecorded;
        c.pViewBlock = view.viewBlock;
        c.uniformTable = ~0u;
        bool bit = false;
        if (((p.flags >> SetupPassFlag::kViewFlag100Bit) & 1u) != 0) {
            const JobPassView& keyView = p.pViews[k.viewIndex < p.viewCount ? k.viewIndex : 0u];
            bit = ((keyView.flags468 >> kViewFlag100SourceBit) & 1u) != 0 &&
                  ((word >> StateWord::kNoViewFlag100Bit) & 1u) == 0;
        }
        c.flags = bit ? (c.flags | SetupContextFlag::kFlag100) : (c.flags & ~SetupContextFlag::kFlag100);
        c.pOccluder = ((p.flags >> SetupPassFlag::kOccluderBit) & 1u) != 0 ? view.pOccluder : nullptr;
        c.occluderIndexThreshold = view.occluderIndexThreshold;
    }

    const f32 w = blendColor[3];
    for (s32 i = 0; i < 3; ++i) c.blendColorSource[i] = BitsFromF32(blendColor[i] * w);
    c.blendColorSource[3] = BitsFromF32(blendColor[3]);

    if (in.pSlots) {
        // (the core index is signed in the slot's address, as the engine's smaddl; the engine reads it twice)
        const ArenaSlot& scratchSlot = in.pSlots[static_cast<s32>(in.coreIndex)];
        const ArenaSlot* pSizeSlot = in.pSlots + static_cast<s32>(in.sizeCoreIndex);
        const ArenaSlot& e = *pSizeSlot;
        const u32 nextWord = pSizeSlot[1].unk00;
        c.scratch = scratchSlot.cursor;
        c.scratchSize = nextWord + (e.unk08 - static_cast<u32>(e.cursor));
    }

    c.unk61 = static_cast<u8>(k.unk28);
    c.slotOverride = static_cast<u8>(k.slotOverride);
    c.passKind = k.passKind;
    for (s32 i = 0; i < 4; ++i) c.rect[i] = BitsFromF32(k.scissor[i]);
    const f32 x0 = k.scissor[0];
    const f32 y0 = k.scissor[1];
    const f32 x1 = k.scissor[2];
    const f32 y1 = k.scissor[3];
    if (x0 > x1 || y0 > y1) c.rectArea = 0;
    else c.rectArea = FloatToU32Trunc(y1 - y0) * FloatToU32Trunc(x1 - x0);

    c.cascade = static_cast<u8>(k.cascade);
    if (k.tableIndex != -1 && p.pTable) {
        const u32 ti = static_cast<u32>(k.tableIndex) < p.tableCount ? static_cast<u32>(k.tableIndex) : 0u;
        const JobPassTableEntry& te = p.pTable[ti];
        const u64 ii = te.count > te.index ? te.index : 0u;
        c.tableItem = te.pItems[ii];
    }

    if (((flags >> StateWord::kKeepClassMaskBit) & 1u) == 0) c.stateClassMask = k.registeredMask;
    if (((flags >> StateWord::kUnk6cClassMaskBit) & 1u) != 0) c.unk6c = k.registeredMask;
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

JobMaskResult ComputeJobMask(JobDrawContext& ctx, JobRenderPass& pass, const RenderPassKey& key, const JobDrawQueue& queue) {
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
    if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
        pCmd->SetLineWidth(pass.lineWidth);
        pCmd->SetPointSize(pass.pointSize);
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

    const u64 functionBit = key.perShapeDraw.isNoDummy() ? 1u : 0u;

    const u64 unk0cBit = key.unk0c != RenderPassKey::NoUnk0c ? JobMask::kUnk0c : 0u;

    JobMaskResult m{};
    m.drawFlags = drawFlags | gateFlags;
    u64 mask = firstViewBit | ((word >> PassWord::kMask8Shift) & JobMask::kPassBit33);
    mask |= (sel20 & 1u) ? JobMask::kSel20 : 0u;
    mask |= (sel40 & 1u) ? JobMask::kSel40 : 0u;
    mask |= ((sel80 & 1u) ? JobMask::kSel80 : 0u) | queueBit;
    m.mask = static_cast<u32>(mask | unk0cBit | functionBit);
    return m;
}

void DispatchJobRecords(JobDrawContext& ctx, const RenderPassKey& key, const JobDrawQueue& queue,
                        const JobQueueRange& range, const JobMaskResult& mask) {
    const s32 start = range.start;
    s32 count = range.count;
    const JobQueueRecord* const* ppRecords = queue.ppRecords + static_cast<s64>(start);
    if (count == JobQueueRange::kToEnd) {
        count = static_cast<s32>(static_cast<u32>(queue.recordCount) - static_cast<u32>(start));
    }
    const u32 itemMask = key.itemMask;
    if (mask.mask == JobMask::kInlineLoop) {
        if (count < 1) return;
        RunInlineRecordLoop(ctx, ppRecords, 0, static_cast<s64>(static_cast<u32>(count)), itemMask, mask.drawFlags);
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
    const nn::g3d::ShapeObj& entry = item.pModel->pShapeEntries[item.shapeIndex];
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const nn::gfx::GpuAddress ibAddr{reinterpret_cast<u64>(entry.GetResource()->pMeshArray[lod].pIndexBuffer)};
    if (((chosen >> SubmeshPathFlag::kOccluderBit) & 1u) == 0 || ctx.pOccluder == nullptr) {
        *pTriangles = DrawVisibleSubmeshRuns(pCmd, *passView.pCullVolume, entry, lod, ibAddr);
    } else {
        *pTriangles = DrawUnoccludedSubmeshRuns(pCmd, *passView.pCullVolume, *ctx.pOccluder,
                                                ctx.occluderIndexThreshold, entry, lod, ibAddr);
    }
    return true;
}

static void SetShapeGeometryMode(JobDrawContext& ctx, const JobShapeResource& shape) {
    const u8 mode = shape.geometryMode;
    if (mode == ctx.geometryMode) return;
    ctx.geometryMode = mode;
    if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->SetGeometryMode(mode);
    if (mode == GeometryMode::kMode1 || (ctx.flags & ContextFlag::kGeometryMode1) != 0) {
        ctx.flags = (ctx.flags & ~ContextFlag::kGeometryMode1) |
                    (mode == GeometryMode::kMode1 ? ContextFlag::kGeometryMode1 : 0u);
    }
}

void DrawShapeByItem(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags) {
    SetShapeGeometryMode(ctx, *item.pShape);
    if ((item.BindMaterial(&ctx) & 1u) == 0) return;
    u8 slot = ctx.slotOverride;
    if (slot == JobDrawContext::kNoSlot) slot = item.passSlot[ctx.passByte];
    ShapeDrawRecord record;
    record.pContext = &ctx;
    record.pItem = &item;
    record.pSlot = item.pShape->slots + static_cast<s8>(slot);
    record.lod = lod;
    record.drawFlags = drawFlags;
    item.pDrawFunction->invoke(record);
}

void DrawOcclusionHelper(const JobShapeItem& item, JobDrawContext& ctx, u32 lod, u32 drawFlags) {
    if (!(lod < static_cast<u32>((item.lodLimitBits >> JobShapeItem::kLodLimitShift) & JobShapeItem::kLodLimitMask))) {
        return;
    }
    SetShapeGeometryMode(ctx, *item.pShape);
    if ((item.BindMaterial(&ctx) & 1u) != 0) {
        s32 triangles = 0;
        if (DrawPathChoose(ctx, item, lod, drawFlags, &triangles)) {
            ctx.triangleCount += triangles;
        }
    }
}

void RunInlineRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s64 first, s64 end,
                         u32 itemMask, u32 drawFlags) {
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
        const u32 perView = model.GetBlocksPerView();
        const u32 shapeIndex = item.shapeIndex;
        if (pBlocks != nullptr && model.unk48 == 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->ResetCounter();
        }
        ++i;

        const u32 lod = (state >> RecordState::kLodShift) & RecordState::kLodMask;
        item.Draw(ctx, lod, drawFlags);
        QueryReportWrite(ctx, pBlocks, model, perView, view, shapeIndex, 0u);
    }
}

void RunPlainRecordLoop(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                        const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask, u32 drawFlags) {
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
            BindStateClassPlain(ctx, sb, pass, stateClass);
        }
        const JobShapeItem& item = *record.pItem;
        const JobDrawModel& model = *item.pModel;
        // (I: the engine asks for the count and drops it; with the default getter the call is folded away)
        (void)model.GetBlocksPerView();
        ++i;

        const u32 lod = (record.state >> RecordState::kLodShift) & RecordState::kLodMask;
        item.Draw(ctx, lod, drawFlags);
    }
}

void RunHelperRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                         u32 drawFlags) {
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
        // (I: this clone also inlines a second model class's count, its unkC8; that class's GetBlocksPerView)
        const u32 perView = model.GetBlocksPerView();
        const u32 base = model.pViewBlockBases[view];
        const u32 shapeIndex = item.shapeIndex;
        if (pBlocks != nullptr && model.unk48 == 0) {
            if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) pCmd->ResetCounter();
            pBlocks->unk28 = ctx.unk4c;
        }
        ++i;

        const u32 lod = (record.state >> RecordState::kLodShift) & RecordState::kLodMask;
        item.Draw(ctx, lod, drawFlags);
        QueryReportWrite(ctx, pBlocks, model, perView, view, shapeIndex, base);
    }
}

void RunGatedRecordLoop(JobDrawContext& ctx, const JobQueueRecord* const* ppRecords, s32 count, u32 itemMask,
                        u32 drawFlags) {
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
        const u32 perView = model.GetBlocksPerView();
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
        item.Draw(ctx, lod, drawFlags);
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
