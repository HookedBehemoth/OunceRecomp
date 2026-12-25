#include "gsys/gsys_JobRecord.h"

#include <cstdint>
#include <cstring>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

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
        if (NN_UTIL_HAS_ANY(list.flags, agl::lyr::CommandListFlag::HasCommands) && NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::PrecompiledLists)) {
            if (pCmd) pCmd->CallCommands(list.commandList);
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
    u32 dirty = static_cast<u32>(pBlocks->slotsPerRow) * pBlocks->row + index;
    if (!(dirty < pBlocks->dirtyCount)) dirty = 0;
    pBlocks->pDirty[static_cast<s64>(static_cast<s32>(dirty))] |= JobViewBlockList::kDirty;
    nn::gfx::CommandBuffer* pCmd = CmdOf(ctx);
    const u64 addr = pBlocks->GetBufferAddress();
    const u32 slot = static_cast<u32>(pBlocks->slotsPerRow) * pBlocks->row + index;
    if (pCmd) pCmd->ReportCounter(addr + (static_cast<u64>(slot) << kReportSlotShift));
}

// ---- Plain clone state binds ------------------------------------------------

/// Bits of JobPass::flags SetupJobContext reads (named by their use)
namespace SetupPassFlag {
constexpr s32 kViewFlag100Bit = 1;        // the view's ViewCameraViewFlag::Unk4 gives JobContextFlag::VisibleList
constexpr s32 kContextFlag200Bit = 2;     // JobContextFlag::NoCull
constexpr s32 kBlendDefaultsBit = 3;      // the pass word gets 0x50000 (kAlphaSourceZeroBit and bit 18)
constexpr s32 kOccluderBit = 4;           // the context takes the view's occluder
constexpr s32 kContextFlag80000Bit = 8;   // JobContextFlag::ClassAdjust
}  // namespace SetupPassFlag

/// JobPass::queueFlags bit 2: no list recorded ahead is called (JobContextFlag::Recorded)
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
    const JobContextFlag flags = ctx.flags;
    if (NN_UTIL_HAS_ANY(flags, JobContextFlag::NoCull)) bits |= GroupBit::kCullBits;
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
    ctx.flags = flags & ~JobContextFlag::BoundOnce;
}

/// The state class's blend, colour, depth, stencil and polygon state, written to the command buffer
void WriteStateClass(nn::gfx::CommandBuffer& cmd, const JobStateBindContext& sb) {
    NvnCommandBufferObject* pCmd = cmd.GetNativeCommandBuffer();
    nn::gfx::BlendTargetState targets[8];
    for (u8 i = 0; i < 8; ++i) {
        const JobBlendTarget& target = sb.blend[i];
        targets[i] = {i, static_cast<nn::gfx::BlendFunc>(target.srcColor), static_cast<nn::gfx::BlendFunc>(target.dstColor),
                      static_cast<nn::gfx::BlendFunc>(target.srcAlpha), static_cast<nn::gfx::BlendFunc>(target.dstAlpha),
                      static_cast<nn::gfx::BlendEquation>(target.colorEq), static_cast<nn::gfx::BlendEquation>(target.alphaEq)};
    }
    cmd.BindBlend({static_cast<u8>(sb.blendTargets), nn::gfx::LogicOp::Copy}, targets);
    cmd.SetBlendColor(sb.blendColor);
    cmd.BindChannelMasks(sb.boundChannelMask);

    const nn::gfx::StencilFaceState face = {static_cast<nn::gfx::CompareFunc>(sb.stencilFunc), static_cast<nn::gfx::StencilOp>(sb.stencilFail),
                                            static_cast<nn::gfx::StencilOp>(sb.stencilDepthFail), static_cast<nn::gfx::StencilOp>(sb.stencilDepthPass)};
    cmd.BindDepthStencilTest({sb.depthTest != 0, sb.depthWrite != 0, static_cast<nn::gfx::CompareFunc>(sb.depthFunc), sb.stencilTest != 0, face, face});
    if (sb.stencilTest == 1) {
        constexpr nn::gfx::Face bothFaces = nn::gfx::Face::FrontAndBack;
        cmd.SetStencilValueMask(bothFaces, sb.stencilValueMask);
        cmd.SetStencilMask(bothFaces, 0xff);
        cmd.SetStencilRef(bothFaces, sb.stencilRef);
    }

    cmd.BindPolygon({static_cast<nn::gfx::Face>(sb.cullFace), nn::gfx::FrontFace::Ccw, static_cast<nn::gfx::PolygonMode>(sb.polygonMode),
                     (sb.polygonOffsetEnables & 1u) != 0 ? nn::gfx::PolygonOffset::All : nn::gfx::PolygonOffset::None});
    cmd.SetPolygonOffsetClamp(sb.offsetFactor, sb.offsetUnits, sb.offsetClamp);
    cmd.SetDepthClamp(sb.depthClamp != 0);
}

void BindStateClassPlain(JobDrawContext& ctx, JobStateBindContext& sb, const JobPassBindState& pass,
                         u32 stateClass) {
    const PassWord word = ctx.passWord;
    const u32 bit0Source = stateClass & ClassBit::kClassBit0Source;
    ctx.stateClass = static_cast<u8>(stateClass);
    const bool blendClass = bit0Source != 0 && !NN_UTIL_HAS_ANY(word, PassWord::NoBlendClass);
    const bool depthWrite = !NN_UTIL_HAS_ANY(word, PassWord::DepthWrite | PassWord::NoDepthWrite);
    ctx.flags = nn::util::WithFlags(nn::util::WithFlags(ctx.flags, JobContextFlag::BlendClass, blendClass),
                                    JobContextFlag::DefaultDepthWrite, depthWrite);

    const bool reverseDepth = NN_UTIL_HAS_ANY(word, PassWord::ReverseDepth);
    nn::gfx::CompareFunc func = reverseDepth ? nn::gfx::CompareFunc::Gequal : nn::gfx::CompareFunc::Lequal;
    u32 write = (stateClass & ClassBit::kNotDefaultDepthWrite) == 0 ? 1u : 0u;
    if (((stateClass >> ClassBit::kEqualDepthBit) & 1u) != 0) func = nn::gfx::CompareFunc::Equal;
    const u8 passByte = ctx.passByte;
    const u32 channels = sb.channelMask;
    if (passByte == 5u) {
        nn::gfx::CompareFunc with = nn::gfx::CompareFunc::Lequal, without = nn::gfx::CompareFunc::Less;
        if (reverseDepth) {
            with = nn::gfx::CompareFunc::Gequal;
            without = nn::gfx::CompareFunc::Greater;
        }
        func = channels == 0 ? without : with;
        write = 1u;
    } else {
        if (passByte == 4u) {
            func = nn::gfx::CompareFunc::Notequal;
            write = 0u;
        }
        func = channels != 0 ? func : nn::gfx::CompareFunc::Less;
        if (reverseDepth && channels == 0) func = nn::gfx::CompareFunc::Greater;
    }
    if (NN_UTIL_HAS_ANY(word, PassWord::NoDepthTest)) write = 0u;
    const u32 test = !NN_UTIL_HAS_ANY(word, PassWord::NoDepthTest) ? 1u : 0u;
    write |= NN_UTIL_HAS_ANY(word, PassWord::DepthWrite) ? 1u : 0u;
    sb.depthTest = static_cast<u8>(test);
    if (NN_UTIL_HAS_ANY(word, PassWord::NoDepthWrite)) write = 0u;
    sb.depthWrite = static_cast<u8>(write);
    if (NN_UTIL_HAS_ANY(word, PassWord::NoDepthTest)) func = nn::gfx::CompareFunc::Always;

    const u32 clamp = (NN_UTIL_HAS_ANY(word, PassWord::DepthClamp) ? 1u : 0u);
    const bool blendWord = NN_UTIL_HAS_ANY(word, PassWord::BlendMask);
    const u8 targets = ctx.keyBlendTargets;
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
    if (!NN_UTIL_HAS_ANY(word, PassWord::NoStateWrites)) {
        if (NvnCommandBufferObject* pCmd = ctx.pJob->commandBuffer.GetNativeCommandBuffer()) {
            nn::gfx::CommandBuffer cmd(pCmd);
            WriteStateClass(cmd, sb);
        }
    }
    sb.unk98 = -1;
}

}  // namespace

PassWord SetupJobContext(JobContext& c, const JobPass& p, const RenderPassKey& k, const JobContextInputs& in) {
    PassWord flags = k.passFlags;
    u32 mode = 0;
    if (NN_UTIL_HAS_ANY(flags, PassWord::PassGroupUnk4)) mode |= 4u;
    if (NN_UTIL_HAS_ANY(flags, PassWord::PassGroupUnk8)) mode |= 8u;
    const u32 select = NN_UTIL_HAS_ANY(flags, PassWord::PassGroupSelect1) ? 1u : p.modeSelect;
    if (select == 1u) mode |= 0x10u;
    else if (select == 2u) mode |= 0x20u;
    f32 blendColor[4];
    const bool keyColor = NN_UTIL_HAS_ANY(flags, PassWord::BlendConstant);
    const f32 pColors[4] = {p.debugColor.x, p.debugColor.y, p.debugColor.z, p.debugColor.w};
    for (s32 i = 0; i < 4; ++i) blendColor[i] = keyColor ? k.blendColor[i] : pColors[i];
    if ((mode & 0x30u) == 0x20u || (mode & 0x30u) == 0x10u) flags = flags | PassWord::BlendConstant;
    if (((p.flags >> SetupPassFlag::kBlendDefaultsBit) & 1u) != 0)
        flags = flags | PassWord::BlendAlphaSourceZero | PassWord::NoBlendClass;

    const u32 vi = k.viewIndex < p.cameraCount ? k.viewIndex : 0u;
    const agl::ViewCamera& view = p.pCameras[vi];
    PassWord word = flags;
    if (NN_UTIL_HAS_ANY(view.flags, agl::ViewCameraFlag::ProjectionSign)) word = word | PassWord::ReverseDepth;
    const u64 maskWord = ((k.channelMask >> 32) & 1u) != 0 ? k.channelMask : p.channelMask;

    c.passGroupBits = static_cast<u8>(mode);
    c.passByte = static_cast<u8>(k.passByte);
    c.itemMask = k.itemMask;
    c.instanceMask = k.instanceMask;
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
    c.flags = JobContextFlag::None;
    c.boundEnv = 0xff;
    c.keyBlendTargets = 0;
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
    c.markedRecordMask = 0;
    c.channelMask = 0xffffffffu;
    c.unk74 = 0;
    c.conditionalIndex = -1;
    c.unk160 = -1;
    c.boundChannelMask = -1;
    c.job = in.job;
    c.pViewBlock = nullptr;
    c.geometryMode = 0;
    c.blendColorSource[2] = c.blendColorSource[3] = 0;
    c.boundPassBlocks = 0;
    c.tableItem = 0;
    c.pConditionalBlock = nullptr;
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
    c.pInlineArg = in.pInlineArg;
    c.depthTest = 1;
    c.depthWrite = 1;
    c.blendTargets = 0xff;
    c.blendColor[0] = c.blendColor[1] = c.blendColor[2] = c.blendColor[3] = 0x3f800000u;
    c.unk108 = 0;
    c.stencilRef = 0;
    c.stencilValueMask = -1;
    c.scratchSize = 0;
    c.unk174 = 0xffffffffu;
    c.cullFace = Byte(nn::gfx::Face::Back);
    c.unk156 = 5;
    c.stencil[0] = c.stencil[1] = c.stencil[2] = c.stencil[3] = 1;
    c.polygonMode = c.polygonModeLast = Byte(nn::gfx::PolygonMode::Fill);

    const bool reverseDepth = NN_UTIL_HAS_ANY(word, PassWord::ReverseDepth);
    c.depthFunc = Byte(reverseDepth ? nn::gfx::CompareFunc::Gequal : nn::gfx::CompareFunc::Lequal);
    c.blendTargets = 0;
    c.unkF2 = 0;

    nn::gfx::BlendFunc src = nn::gfx::BlendFunc::SrcAlpha;
    nn::gfx::BlendFunc dst = nn::gfx::BlendFunc::OneMinusSrcAlpha;
    if (NN_UTIL_HAS_ANY(flags, PassWord::BlendConstant)) {
        src = nn::gfx::BlendFunc::ConstantColor;
        dst = nn::gfx::BlendFunc::OneMinusConstantAlpha;
    } else if (NN_UTIL_HAS_ANY(flags, PassWord::BlendAdd)) {
        src = nn::gfx::BlendFunc::One;
        dst = nn::gfx::BlendFunc::One;
    } else if (NN_UTIL_HAS_ANY(flags, PassWord::BlendMultiply)) {
        src = nn::gfx::BlendFunc::DstColor;
        dst = nn::gfx::BlendFunc::Zero;
    }
    for (s32 t = 0; t < 8; ++t) {
        c.blend[t][0] = c.blend[t][1] = Byte(src);
        c.blend[t][2] = c.blend[t][3] = Byte(dst);
        c.blend[t][4] = c.blend[t][5] = Byte(nn::gfx::BlendEquation::Add);
    }
    const bool alphaBlend = !NN_UTIL_HAS_ANY(flags, PassWord::BlendConstant) &&
                            !NN_UTIL_HAS_ANY(flags, PassWord::BlendAdd) &&
                            !NN_UTIL_HAS_ANY(flags, PassWord::BlendMultiply);
    if (alphaBlend && NN_UTIL_HAS_ANY(flags, PassWord::BlendAlphaSourceZero))
        c.blend[0][1] = Byte(nn::gfx::BlendFunc::Zero);

    bool color = !NN_UTIL_HAS_ANY(flags, PassWord::NoColorWrite);
    bool alpha = true;
    const u32 pb = c.passByte;
    if (pb - 1u < 2u || pb == 8u) {
        color = false;
        alpha = false;
    } else if (pb == 4u) {
        alpha = false;
    }
    if (NN_UTIL_HAS_ANY(flags, PassWord::ColorWrite)) color = true;
    if (NN_UTIL_HAS_ANY(flags, PassWord::NoChannelWrite)) {
        color = false;
        alpha = false;
    } else if (NN_UTIL_HAS_ANY(flags, PassWord::AlphaWrite)) {
        alpha = true;
    }
    const u64 colorChannels = EachTarget(alpha ? nn::gfx::ChannelMask_Rgba : nn::gfx::ChannelMask_R | nn::gfx::ChannelMask_G | nn::gfx::ChannelMask_B);
    const u64 alphaChannels = alpha ? EachTarget(nn::gfx::ChannelMask_A) : 0ull;
    const u64 channel = (color ? colorChannels : alphaChannels) & maskWord;
    c.channelMask = static_cast<u32>(channel);
    c.unk74 = 1;

    JobContextFlag f = c.flags;
    if (!NN_UTIL_HAS_ANY(word, PassWord::NoContextUnk7c) && ((p.queueFlags >> kQueueNoFlags7cBit) & 1u) == 0)
        f |= JobContextFlag::Recorded;
    JobContextFlag g = in.flag80 ? f | JobContextFlag::TextureHandles : f;
    c.flags = g;
    if (NN_UTIL_HAS_ANY(word, PassWord::ContextUnk200) || ((p.flags >> SetupPassFlag::kContextFlag200Bit) & 1u) != 0)
        c.flags = g = g | JobContextFlag::NoCull;
    if (((p.flags >> SetupPassFlag::kContextFlag80000Bit) & 1u) != 0) c.flags = g | JobContextFlag::ClassAdjust;

    c.stateClass = 0xff;
    if (k.viewIndex != c.viewIndex) {
        c.viewIndex = static_cast<u8>(k.viewIndex);
        agl::ViewCamera& view = p.pCameras[c.viewIndex < p.cameraCount ? c.viewIndex : 0u];
        view.flags = view.flags | agl::ViewCameraFlag::Used;   // (the job selects the view)
        c.pViewBlock = &view.viewBlock;
        c.uniformTable = ~0u;
        bool bit = false;
        if (((p.flags >> SetupPassFlag::kViewFlag100Bit) & 1u) != 0) {
            const agl::ViewCamera& keyView = p.pCameras[k.viewIndex < p.cameraCount ? k.viewIndex : 0u];
            bit = NN_UTIL_HAS_ANY(keyView.viewFlags, agl::ViewCameraViewFlag::Unk4) &&
                  !NN_UTIL_HAS_ANY(word, PassWord::Unk28);
        }
        c.flags = bit ? (c.flags | JobContextFlag::VisibleList) : (c.flags & ~JobContextFlag::VisibleList);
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

    c.keyBlendTargets = static_cast<u8>(k.unk28);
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
    if (k.tableIndex != -1 && p.textureTables.size() > 0) {
        const ViewTextureTable& te = p.textureTables[k.tableIndex < p.textureTables.size() ? k.tableIndex : 0];
        const s32 ii = te.copy < te.copies.size() ? te.copy : 0;
        c.tableItem = reinterpret_cast<u64>(te.copies[ii]);
    }

    if (!NN_UTIL_HAS_ANY(flags, PassWord::KeepClassMask)) c.stateClassMask = k.registeredMask;
    if (NN_UTIL_HAS_ANY(flags, PassWord::MarksFirstView)) c.markedRecordMask = k.registeredMask;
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
    out.keyBlendTargets = c.keyBlendTargets;
    out.slotOverride = c.slotOverride;
    out.viewIndex = c.viewIndex;
    out.stateClassMask = c.stateClassMask;
    out.scratchSize = c.scratchSize;
}

JobMaskResult ComputeJobMask(JobDrawContext& ctx, JobRenderPass& pass, const RenderPassKey& key, const JobDrawQueue& queue) {
    const PassWord word = ctx.passWord;
    u32 drawFlags = 0;
    if (((pass.flags >> PassFlag::kNoDrawFlagsBit) & 1u) != 0) {
        drawFlags = 0;
    } else {
        const u32 occluderOnly = SubmeshPathFlag::kOccluder;
        const u32 fullJob = SubmeshPathFlag::kOccluder | SubmeshPathFlag::kSubmeshesB | SubmeshPathFlag::kSubmeshesA;
        const u32 job = NN_UTIL_HAS_ANY(word, PassWord::OccluderOnly) ? occluderOnly : fullJob;
        drawFlags = static_cast<u32>(ctx.viewIndex) == static_cast<u32>(static_cast<s32>(pass.mainViewIndex))
                        ? (job | SubmeshPathFlag::kViewList)
                        : job;
    }
    if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
        pCmd->SetLineWidth(pass.lineWidth);
        pCmd->SetPointSize(pass.pointSize);
    }

    const bool gate = NN_UTIL_HAS_ANY(word, PassWord::ClaimsFirstView);
    const u32 gateFlags = NN_UTIL_HAS_ANY(word, PassWord::ClaimsFirstView) ? SubmeshPathFlag::kGateA : 0u;
    u32 firstView = static_cast<u8>(pass.firstView);
    if (gate && firstView == JobRenderPass::kNoFirstView) {
        firstView = key.viewIndex;
        pass.firstView = static_cast<s8>(static_cast<u8>(firstView));
    }
    u64 firstViewBit = 0;
    if (static_cast<s32>(key.viewIndex) == static_cast<s32>(static_cast<s8>(static_cast<u8>(firstView)))) {
        firstViewBit = nn::util::ToUnderlying(word & PassWord::MarksFirstView) >> 30;   // (JobMask::kFirstView)
    }

    const u32 select = (pass.flags >> PassFlag::kMaskSelectBit) & 1u;
    const u32 sel40 = select & (NN_UTIL_HAS_ANY(word, PassWord::JobMaskSel40) ? 1u : 0u);
    const u32 sel20 = select & (NN_UTIL_HAS_ANY(word, PassWord::JobMaskSel20) ? 1u : 0u);
    const u32 sel80 = (NN_UTIL_HAS_ANY(word, PassWord::JobMaskSel80) ? 1u : 0u) &
                      (static_cast<u32>(pass.flags) >> PassFlag::kMaskSelect80Bit);
    ctx.flags = (ctx.flags & ~JobContextFlag::MaskSelects) | (sel40 ? JobContextFlag::CountFirst : JobContextFlag::None) |
                (sel20 ? JobContextFlag::QueryCondition : JobContextFlag::None) |
                (sel80 ? JobContextFlag::CountSecond : JobContextFlag::None);

    u64 queueBit = 0;
    if (NN_UTIL_HAS_ANY(word, PassWord::JobMaskQueue)) {
        if ((pass.queueFlags & PassQueueFlag::kForceMaskQueue) != 0) {
            queueBit = JobMask::kQueue;
        } else {
            queueBit = static_cast<u64>(queue.flags & QueueFlag::kMaskQueue) << 4;
        }
    }

    const u64 functionBit = key.perShapeDraw.isNoDummy() ? 1u : 0u;

    const u64 subIndexBit = key.subIndex != RenderPassKey::NoSubIndex ? JobMask::kSubIndex : 0u;

    JobMaskResult m{};
    m.drawFlags = drawFlags | gateFlags;
    u64 mask = firstViewBit | ((nn::util::ToUnderlying(word) >> 30) & JobMask::kPassBit33);   // (Unk33)
    mask |= (sel20 & 1u) ? JobMask::kSel20 : 0u;
    mask |= (sel40 & 1u) ? JobMask::kSel40 : 0u;
    mask |= ((sel80 & 1u) ? JobMask::kSel80 : 0u) | queueBit;
    m.mask = static_cast<u32>(mask | subIndexBit | functionBit);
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
        ctx.pPass->RunSpecialisedLoop(mask.mask, ppRecords, count, &ctx, itemMask, key.subIndex, mask.drawFlags);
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
    if (mode == GeometryMode::kMode1 || NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::GeometryMode1)) {
        ctx.flags = nn::util::WithFlags(ctx.flags, JobContextFlag::GeometryMode1, mode == GeometryMode::kMode1);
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
                stateClass |= NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::ClassAdjust) ? StateClass::kAdjust : 0u;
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
                stateClass |= NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::ClassAdjust) ? StateClass::kAdjust : 0u;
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
                stateClass |= NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::ClassAdjust) ? StateClass::kAdjust : 0u;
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
            pBlocks->slotTotal = ctx.slotTotal;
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
                stateClass |= NN_UTIL_HAS_ANY(ctx.flags, JobContextFlag::ClassAdjust) ? StateClass::kAdjust : 0u;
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
            pBlocks->slotTotal = ctx.slotTotal;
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
                const u32 slot = static_cast<u32>(pBlocks->slotsPerRow) * pBlocks->row + index;
                if (nn::gfx::CommandBuffer* pCmd = CmdOf(ctx)) {
                    pCmd->SetRenderEnableConditional(nn::gfx::ConditionalRenderMode::RenderIfNotEqual,
                                                     addr + (static_cast<u64>(slot) << kReportSlotShift));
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
