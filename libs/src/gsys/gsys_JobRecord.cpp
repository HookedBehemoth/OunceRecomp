#include "gsys/gsys_JobRecord.h"

#include <cstdint>
#include <cstring>

#include "nn/gfx/gfx_CommandBuffer.h"
#include "nn/gfx/gfx_Enum.h"

namespace gsys {

namespace {

u32 FloatToU32Trunc(f32 x) {
    if (!(x > -1.0f)) return 0u;
    if (x >= 4294967296.0f) return 0xffffffffu;
    return x < 0.0f ? 0u : static_cast<u32>(x);
}

u32 BitsFromF32(f32 f) {
    u32 u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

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

}  // namespace gsys
